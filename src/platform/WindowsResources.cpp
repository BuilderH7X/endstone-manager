#include "platform/WindowsResources.hpp"

#include <QDir>
#include <algorithm>
#include <filesystem>
#include <vector>
#ifdef Q_OS_LINUX
#include <QFile>
#include <QStorageInfo>
#include <unistd.h>
namespace {
QByteArray procRead(const QString &path)
{
    QFile input(path);
    return input.open(QIODevice::ReadOnly) ? input.read(128 * 1024) : QByteArray{};
}

ProcessCounters procCounters(const QString &path, qint64 group = 0)
{
    ProcessCounters result;
    const auto stat = procRead(path + "/stat");
    const auto end = stat.lastIndexOf(')');
    if (end < 0) return result;
    const auto fields = stat.sliced(end + 2).simplified().split(' ');
    if (fields.size() < 22 || fields[0] == "Z" || (group > 0 && (fields[2].toLongLong() != group || fields[3].toLongLong() != group)))
        return result;
    const auto hz = ::sysconf(_SC_CLK_TCK);
    const auto page = ::sysconf(_SC_PAGESIZE);
    if (hz > 0) result.cpuTicks = (fields[11].toULongLong() + fields[12].toULongLong()) * 10000000ULL / quint64(hz);
    if (page > 0) result.workingSet = fields[21].toULongLong() * quint64(page);
    result.processCount = 1;
    const auto io = procRead(path + "/io");
    for (const auto &line : io.split('\n')) {
        if (line.startsWith("read_bytes:")) result.readBytes = line.sliced(11).trimmed().toULongLong();
        if (line.startsWith("write_bytes:")) result.writtenBytes = line.sliced(12).trimmed().toULongLong();
    }
    return result;
}
}
#endif

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>

namespace {
quint64 ticks(FILETIME value)
{
    return (quint64(value.dwHighDateTime) << 32) | value.dwLowDateTime;
}

bool readMemory(HANDLE process, quint64 &working, quint64 &committed)
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters), sizeof(counters)))
        return false;
    working += counters.WorkingSetSize;
    committed += counters.PrivateUsage;
    return true;
}
}
#endif

ProcessCounters JobResourceQuery::read() const
{
    ProcessCounters result;
#ifdef Q_OS_WIN
    if (!handle_) return result;
    const auto job = handle_.get();
    JOBOBJECT_BASIC_AND_IO_ACCOUNTING_INFORMATION totals{};
    if (QueryInformationJobObject(job, JobObjectBasicAndIoAccountingInformation, &totals, sizeof(totals), nullptr)) {
        result.cpuTicks = totals.BasicInfo.TotalUserTime.QuadPart + totals.BasicInfo.TotalKernelTime.QuadPart;
        result.processCount = totals.BasicInfo.ActiveProcesses;
        result.readBytes = totals.IoInfo.ReadTransferCount;
        result.writtenBytes = totals.IoInfo.WriteTransferCount;
    }
    // Aligned storage for the flexible PID list. Retry when children join during enumeration.
    std::vector<ULONG_PTR> storage(18);
    for (int attempt = 0; attempt < 6; ++attempt) {
        auto *list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST *>(storage.data());
        if (!QueryInformationJobObject(job, JobObjectBasicProcessIdList, list,
                                       static_cast<DWORD>(storage.size() * sizeof(ULONG_PTR)), nullptr)) {
            if (GetLastError() != ERROR_MORE_DATA) break;
            const auto count = qMax<std::size_t>(storage.size() * 2, std::size_t(list->NumberOfAssignedProcesses) + 2);
            if (count > 65538) break;
            storage.resize(count);
            continue;
        }
        quint64 working = 0, commit = 0;
        bool complete = list->NumberOfProcessIdsInList == list->NumberOfAssignedProcesses;
        unsigned measured = 0;
        for (DWORD i = 0; i < list->NumberOfProcessIdsInList; ++i) {
            const auto id = static_cast<DWORD>(list->ProcessIdList[i]);
            std::unique_ptr<void, decltype(&CloseHandle)> process(
                OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, id), CloseHandle);
            BOOL member = FALSE;
            DWORD exit = 0;
            if (process && IsProcessInJob(process.get(), job, &member) && member
                && GetExitCodeProcess(process.get(), &exit) && exit == STILL_ACTIVE
                && readMemory(process.get(), working, commit))
                ++measured;
            else complete = false;
        }
        result.partialMemory = !complete;
        if (complete && measured) {
            result.workingSet = working;
            result.privateCommit = commit;
        }
        return result;
    }
    result.partialMemory = true;
#elif defined(Q_OS_LINUX)
    if (!group_) return result;
    result.processCount = 0;
    bool io = true;
    for (const auto &pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool numeric = false;
        pid.toLongLong(&numeric);
        if (!numeric) continue;
        const auto sample = procCounters("/proc/" + pid, group_);
        if (!sample.processCount) continue;
        ++*result.processCount;
        result.cpuTicks = result.cpuTicks.value_or(0) + sample.cpuTicks.value_or(0);
        result.workingSet = result.workingSet.value_or(0) + sample.workingSet.value_or(0);
        io = io && sample.readBytes && sample.writtenBytes;
        if (io) {
            result.readBytes = result.readBytes.value_or(0) + *sample.readBytes;
            result.writtenBytes = result.writtenBytes.value_or(0) + *sample.writtenBytes;
        }
    }
    if (!io) {
        result.readBytes.reset();
        result.writtenBytes.reset();
    }
#endif
    return result;
}

HostCounters readHostResources()
{
    HostCounters result;
#ifdef Q_OS_WIN
    result.processors = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        result.physical = memory.ullTotalPhys;
        result.available = memory.ullAvailPhys;
    }
    FILETIME idle{}, kernel{}, user{};
    if (GetActiveProcessorGroupCount() == 1 && GetSystemTimes(&idle, &kernel, &user)) {
        const auto total = ticks(kernel) + ticks(user);
        if (total >= ticks(idle)) {
            result.totalTicks = total;
            result.busyTicks = total - ticks(idle);
        }
    }
#elif defined(Q_OS_LINUX)
    const auto cpus = ::sysconf(_SC_NPROCESSORS_ONLN);
    if (cpus > 0) result.processors = unsigned(cpus);
    const auto stat = procRead("/proc/stat").split('\n').value(0).simplified().split(' ');
    if (stat.size() >= 9 && stat[0] == "cpu") {
        quint64 sum = 0;
        for (int field = 1; field <= 8; ++field) sum += stat[field].toULongLong();
        const auto idle = stat[4].toULongLong() + stat[5].toULongLong();
        if (sum >= idle) { result.totalTicks = sum; result.busyTicks = sum - idle; }
    }
    for (const auto &line : procRead("/proc/meminfo").split('\n')) {
        if (line.startsWith("MemTotal:")) result.physical = line.simplified().split(' ').value(1).toULongLong() * 1024;
        if (line.startsWith("MemAvailable:")) result.available = line.simplified().split(' ').value(1).toULongLong() * 1024;
    }
#endif
    return result;
}

ProcessCounters readManagerResources()
{
    ProcessCounters result;
#ifdef Q_OS_WIN
    const auto process = GetCurrentProcess();
    quint64 working = 0, committed = 0;
    if (readMemory(process, working, committed)) {
        result.workingSet = working;
        result.privateCommit = committed;
    }
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(process, &created, &exited, &kernel, &user))
        result.cpuTicks = ticks(kernel) + ticks(user);
#elif defined(Q_OS_LINUX)
    result = procCounters("/proc/self");
#endif
    return result;
}

DiskUsage scanServerStorage(const QString &directory, const QString &logDirectory,
                            const std::atomic_bool &cancel, std::atomic_uint &visited)
{
    namespace fs = std::filesystem;
    DiskUsage result;
    const auto path = [](const QString &name) {
#ifdef Q_OS_WIN
        return fs::path(QDir::toNativeSeparators(name).toStdWString());
#else
        return fs::path(name.toStdString());
#endif
    };
    const auto reparse = [](const fs::path &item) {
#ifdef Q_OS_WIN
        const DWORD attributes = GetFileAttributesW(item.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
        std::error_code error;
        return fs::is_symlink(item, error);
#endif
    };
    const auto name = [](const fs::path &item) {
#ifdef Q_OS_WIN
        return QString::fromStdWString(item.filename().wstring());
#else
        return QString::fromStdString(item.filename().string());
#endif
    };
    const auto rank = [&](const QString &item, quint64 bytes) {
        const auto at = std::lower_bound(result.largest.begin(), result.largest.end(), bytes,
            [](const auto &entry, quint64 size) { return entry.second > size; });
        if (at == result.largest.end() && result.largest.size() == 8) return;
        result.largest.insert(at, {item, bytes});
        if (result.largest.size() > 8) result.largest.removeLast();
    };
    const auto scan = [&](auto &&self, const fs::path &root, unsigned depth, bool report) -> std::optional<quint64> {
        if (cancel.load(std::memory_order_relaxed)) return {};
        if (depth > 128 || reparse(root)) { result.partial = true; return {}; }
        std::error_code error;
        if (!fs::is_directory(root, error)) {
            if (error == std::errc::no_such_file_or_directory || !error) return 0;
            result.partial = true;
            return {};
        }
        fs::directory_iterator iterator(root, error);
        if (error) { result.partial = true; return {}; }
        quint64 size = 0;
        for (const fs::directory_iterator end; iterator != end && !cancel.load(std::memory_order_relaxed);
             iterator.increment(error)) {
            if (error) break;
            const auto entry = *iterator;
            ++visited;
            if (reparse(entry.path())) continue;
            std::error_code entryError;
            const auto type = entry.symlink_status(entryError).type();
            quint64 itemSize = 0;
            if (type == fs::file_type::directory) {
                const auto child = self(self, entry.path(), depth + 1, report);
                if (child) itemSize = *child;
            } else if (type == fs::file_type::regular) {
                const auto length = entry.file_size(entryError);
                if (!entryError) itemSize = length;
            }
            size += itemSize;
            if (report && depth == 0) {
                const auto item = name(entry.path());
                rank(item, itemSize);
                const auto key = item.toLower();
                if (key == "worlds") result.worlds = itemSize;
                else if (key == "plugins") result.plugins = itemSize;
                else if (key == "behavior_packs") result.behaviorPacks = itemSize;
                else if (key == "resource_packs") result.resourcePacks = itemSize;
                else if (key == "backups" || key == ".endstone-manager-content")
                    result.backups = result.backups.value_or(0) + itemSize;
                else result.other = result.other.value_or(0) + itemSize;
            }
            if (entryError) result.partial = true;
        }
        if (error) result.partial = true;
        return size;
    };
    const auto root = path(directory);
    std::error_code error;
    if (!reparse(root) && fs::is_directory(root, error)) {
        result.worlds = result.plugins = result.behaviorPacks = result.resourcePacks = result.backups = result.other = 0;
        result.total = scan(scan, root, 0, true);
        if (!logDirectory.isEmpty()) result.logs = scan(scan, path(logDirectory), 0, false);
    } else result.partial = true;
#ifdef Q_OS_WIN
    ULARGE_INTEGER available{}, capacity{};
    if (!cancel.load() && GetDiskFreeSpaceExW(root.c_str(), &available, &capacity, nullptr)) {
        result.available = available.QuadPart;
        result.capacity = capacity.QuadPart;
    }
#elif defined(Q_OS_LINUX)
    const QStorageInfo storage(directory);
    if (!cancel.load() && storage.isReady() && storage.bytesAvailable() >= 0 && storage.bytesTotal() >= 0) {
        result.available = quint64(storage.bytesAvailable());
        result.capacity = quint64(storage.bytesTotal());
    }
#endif
    result.time = QDateTime::currentDateTime();
    return cancel.load() ? DiskUsage{} : result;
}
