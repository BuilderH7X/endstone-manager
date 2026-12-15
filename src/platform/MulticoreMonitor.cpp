#include "platform/MulticoreMonitor.hpp"

#include <QCoreApplication>
#include <QThread>
#include <algorithm>
#include <memory>
#include <vector>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#elif defined(Q_OS_LINUX)
#include <QDir>
#include <QFile>
#include <QSet>
#include <cerrno>
#include <cstring>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace platform {

#ifdef Q_OS_WIN
namespace {
struct WinSystemProcPerfInfo {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER Reserved1[2];
    ULONG Reserved2;
};

std::optional<ProcessPriority> mapWinPriority(DWORD cls)
{
    if (cls == BELOW_NORMAL_PRIORITY_CLASS) return ProcessPriority::BelowNormal;
    if (cls == NORMAL_PRIORITY_CLASS) return ProcessPriority::Normal;
    if (cls == ABOVE_NORMAL_PRIORITY_CLASS) return ProcessPriority::AboveNormal;
    if (cls == HIGH_PRIORITY_CLASS) return ProcessPriority::High;
    return std::nullopt;
}

int countProcessThreads(DWORD targetPid)
{
    if (targetPid == 0) return -1;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    std::unique_ptr<void, decltype(&CloseHandle)> guard(snap, CloseHandle);
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    int threads = 0;
    if (Thread32First(snap, &entry)) {
        do {
            if (entry.th32OwnerProcessID == targetPid)
                ++threads;
        } while (Thread32Next(snap, &entry));
    }
    return threads;
}
} // namespace
#elif defined(Q_OS_LINUX)
namespace {
QByteArray readProcBytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(256 * 1024) : QByteArray{};
}
} // namespace
#endif

HostTopology queryHostTopology()
{
    HostTopology result;
#ifdef Q_OS_WIN
    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &len);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && len > 0) {
        std::vector<BYTE> buffer(len);
        if (GetLogicalProcessorInformationEx(RelationAll,
                reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &len)) {
            unsigned phys = 0;
            unsigned groups = 0;
            unsigned numa = 0;
            QList<QPair<int, KAFFINITY>> numaMasks;
            DWORD offset = 0;
            while (offset < len) {
                auto *info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
                if (info->Size == 0) break;
                if (info->Relationship == RelationProcessorCore) {
                    ++phys;
                } else if (info->Relationship == RelationNumaNode) {
                    ++numa;
                    numaMasks.append({int(info->NumaNode.NodeNumber), info->NumaNode.GroupMask.Mask});
                } else if (info->Relationship == RelationGroup) {
                    groups = qMax<unsigned>(groups, info->Group.ActiveGroupCount);
                    for (WORD g = 0; g < info->Group.ActiveGroupCount; ++g) {
                        const int active = info->Group.GroupInfo[g].ActiveProcessorCount;
                        for (int c = 0; c < active; ++c) {
                            LogicalCoreTopology core;
                            core.coreIndex = int(result.cores.size());
                            core.groupIndex = g;
                            const KAFFINITY bit = (KAFFINITY(1) << c);
                            for (const auto &nm : numaMasks) {
                                if ((nm.second & bit) != 0) {
                                    core.numaNode = nm.first;
                                    break;
                                }
                            }
                            result.cores.append(core);
                        }
                    }
                }
                offset += info->Size;
            }
            // Populate NUMA node IDs in case RelationNumaNode appeared after RelationGroup.
            for (int i = 0; i < result.cores.size(); ++i) {
                const KAFFINITY bit = (KAFFINITY(1) << (i % 64));
                for (const auto &nm : numaMasks) {
                    if ((nm.second & bit) != 0) {
                        result.cores[i].numaNode = nm.first;
                        break;
                    }
                }
            }
            result.physicalCores = phys;
            result.numaNodes = qMax<unsigned>(1, numa);
            result.processorGroups = qMax<unsigned>(1, groups);
        }
    }
    const int ideal = qMax(1, QThread::idealThreadCount());
    result.logicalProcessors = result.cores.isEmpty() ? unsigned(ideal) : unsigned(result.cores.size());
    if (result.physicalCores == 0)
        result.physicalCores = result.logicalProcessors;
    while (result.cores.size() < int(result.logicalProcessors)) {
        result.cores.append({int(result.cores.size()), 0, 0});
    }
#elif defined(Q_OS_LINUX)
    const int logical = qMax(1, int(::sysconf(_SC_NPROCESSORS_ONLN)));
    result.logicalProcessors = unsigned(logical);
    QSet<QString> physicalIds;
    const auto cpuInfo = QString::fromUtf8(readProcBytes(QStringLiteral("/proc/cpuinfo")));
    QString physId = QStringLiteral("0");
    QString coreId = QStringLiteral("0");
    for (const QString &line : cpuInfo.split('\n')) {
        if (line.startsWith(QLatin1String("physical id"))) {
            physId = line.section(':', 1).trimmed();
        } else if (line.startsWith(QLatin1String("core id"))) {
            coreId = line.section(':', 1).trimmed();
            physicalIds.insert(physId + ':' + coreId);
        }
    }
    result.physicalCores = physicalIds.isEmpty() ? unsigned(logical) : unsigned(physicalIds.size());
    const QDir nodeDir(QStringLiteral("/sys/devices/system/node"));
    const QStringList nodes = nodeDir.entryList({QStringLiteral("node[0-9]*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    result.numaNodes = nodes.isEmpty() ? 1U : unsigned(nodes.size());
    result.processorGroups = 1;
    for (int i = 0; i < logical; ++i)
        result.cores.append({i, 0, 0});
#else
    const unsigned logical = unsigned(qMax(1, QThread::idealThreadCount()));
    result.logicalProcessors = logical;
    result.physicalCores = logical;
    for (int i = 0; i < int(logical); ++i)
        result.cores.append({i, 0, 0});
#endif
    return result;
}

CoreTickSnapshot readCoreTicksSnapshot(qint64 monotonicMs)
{
    CoreTickSnapshot snap;
    snap.monotonicMs = monotonicMs;
#ifdef Q_OS_WIN
    using NtQueryFn = LONG (WINAPI *)(ULONG, PVOID, ULONG, PULONG);
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto *ntQuery = ntdll ? reinterpret_cast<NtQueryFn>(GetProcAddress(ntdll, "NtQuerySystemInformation")) : nullptr;
    SYSTEM_INFO sysInfo{};
    GetSystemInfo(&sysInfo);
    const int cpuCount = qBound(1, int(sysInfo.dwNumberOfProcessors), 64);
    if (ntQuery) {
        std::vector<WinSystemProcPerfInfo> perf(std::size_t(cpuCount) * 2);
        ULONG retLen = 0;
        constexpr ULONG SystemProcessorPerformanceInformation = 8;
        const LONG status = ntQuery(SystemProcessorPerformanceInformation,
                                    perf.data(),
                                    static_cast<ULONG>(perf.size() * sizeof(WinSystemProcPerfInfo)),
                                    &retLen);
        if (status >= 0 && retLen >= sizeof(WinSystemProcPerfInfo)) {
            const int reported = qMin(cpuCount, int(retLen / sizeof(WinSystemProcPerfInfo)));
            for (int i = 0; i < reported; ++i) {
                const quint64 idle = static_cast<quint64>(perf[std::size_t(i)].IdleTime.QuadPart);
                const quint64 total = static_cast<quint64>(perf[std::size_t(i)].KernelTime.QuadPart)
                                    + static_cast<quint64>(perf[std::size_t(i)].UserTime.QuadPart);
                snap.idleTicks.append(idle);
                snap.totalTicks.append(total);
            }
        }
    }
#elif defined(Q_OS_LINUX)
    const auto stat = QString::fromUtf8(readProcBytes(QStringLiteral("/proc/stat")));
    for (const QString &line : stat.split('\n')) {
        if (!line.startsWith(QLatin1String("cpu"))) continue;
        if (line.size() < 4 || !line[3].isDigit()) continue;
        const QStringList parts = line.simplified().split(' ');
        if (parts.size() < 5) continue;
        quint64 total = 0;
        for (int i = 1; i < parts.size(); ++i)
            total += parts[i].toULongLong();
        const quint64 idle = parts[4].toULongLong() + (parts.size() > 5 ? parts[5].toULongLong() : 0ULL);
        snap.idleTicks.append(idle);
        snap.totalTicks.append(total);
    }
#endif
    return snap;
}

CoreUtilizationSample computeCoreUtilization(const CoreTickSnapshot &previous,
                                             const CoreTickSnapshot &current,
                                             std::optional<double> serverProcessCpuPercent,
                                             qint64 serverPid,
                                             const HostTopology &topology)
{
    CoreUtilizationSample sample;
    sample.timestamp = QDateTime::currentDateTimeUtc();
    sample.monotonicMs = current.monotonicMs;
    sample.serverProcessCpuPercent = serverProcessCpuPercent;

    // Only compute real delta utilization when two valid snapshots exist; never fabricate first-read spikes.
    const int count = qMin(previous.idleTicks.size(), current.idleTicks.size());
    if (previous.monotonicMs >= 0 && current.monotonicMs > previous.monotonicMs && count > 0
        && previous.totalTicks.size() == previous.idleTicks.size()
        && current.totalTicks.size() == current.idleTicks.size()) {
        double sum = 0.0;
        int validCores = 0;
        for (int i = 0; i < count; ++i) {
            const quint64 dTotal = current.totalTicks[i] >= previous.totalTicks[i]
                ? current.totalTicks[i] - previous.totalTicks[i] : 0;
            const quint64 dIdle = current.idleTicks[i] >= previous.idleTicks[i]
                ? current.idleTicks[i] - previous.idleTicks[i] : 0;
            double pct = 0.0;
            if (dTotal > 0) {
                const quint64 dBusy = dTotal >= dIdle ? (dTotal - dIdle) : 0;
                pct = std::clamp(double(dBusy) * 100.0 / double(dTotal), 0.0, 100.0);
                ++validCores;
            }
            sample.perCorePercent.append(pct);
            sum += pct;
        }
        if (validCores > 0)
            sample.hostTotalPercent = sum / double(count);
        else
            sample.partial = true;
    } else {
        sample.partial = true;
    }

    if (serverPid > 0) {
#ifdef Q_OS_WIN
        const DWORD pid = static_cast<DWORD>(serverPid);
        const int tCount = countProcessThreads(pid);
        if (tCount >= 0) sample.serverThreadCount = tCount;
        std::unique_ptr<void, decltype(&CloseHandle)> hProc(
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid), CloseHandle);
        if (hProc) {
            sample.currentPriority = mapWinPriority(GetPriorityClass(hProc.get()));
            DWORD_PTR procMask = 0, sysMask = 0;
            if (GetProcessAffinityMask(hProc.get(), &procMask, &sysMask)) {
                const int limit = qMin<int>(64, int(qMax(1U, topology.logicalProcessors)));
                for (int bit = 0; bit < limit; ++bit) {
                    if ((procMask & (DWORD_PTR(1) << bit)) != 0)
                        sample.currentAffinityCores.append(bit);
                }
            }
        }
#elif defined(Q_OS_LINUX)
        const QString statusPath = QStringLiteral("/proc/%1/status").arg(serverPid);
        const auto status = QString::fromUtf8(readProcBytes(statusPath));
        for (const QString &line : status.split('\n')) {
            if (line.startsWith(QLatin1String("Threads:"))) {
                bool ok = false;
                const int t = line.section(':', 1).trimmed().toInt(&ok);
                if (ok && t >= 0) sample.serverThreadCount = t;
                break;
            }
        }
        errno = 0;
        const int niceVal = ::getpriority(PRIO_PROCESS, id_t(serverPid));
        if (errno == 0) {
            if (niceVal >= 5) sample.currentPriority = ProcessPriority::BelowNormal;
            else if (niceVal <= -10) sample.currentPriority = ProcessPriority::High;
            else if (niceVal <= -5) sample.currentPriority = ProcessPriority::AboveNormal;
            else sample.currentPriority = ProcessPriority::Normal;
        }
        cpu_set_t set;
        CPU_ZERO(&set);
        if (::sched_getaffinity(pid_t(serverPid), sizeof(set), &set) == 0) {
            const int limit = qMin<int>(CPU_SETSIZE, int(qMax(1U, topology.logicalProcessors)));
            for (int c = 0; c < limit; ++c) {
                if (CPU_ISSET(c, &set))
                    sample.currentAffinityCores.append(c);
            }
        }
#else
        Q_UNUSED(topology);
#endif
    }

    return sample;
}

QString processPriorityLabel(ProcessPriority priority)
{
    switch (priority) {
    case ProcessPriority::BelowNormal: return QCoreApplication::translate("MulticoreMonitor", "Below normal");
    case ProcessPriority::Normal: return QCoreApplication::translate("MulticoreMonitor", "Normal (Recommended)");
    case ProcessPriority::AboveNormal: return QCoreApplication::translate("MulticoreMonitor", "Above normal");
    case ProcessPriority::High: return QCoreApplication::translate("MulticoreMonitor", "High (Supervised)");
    }
    return QCoreApplication::translate("MulticoreMonitor", "Normal (Recommended)");
}

bool validateAffinitySelection(const QList<int> &logicalCores, const HostTopology &topology, QString *error)
{
    if (logicalCores.isEmpty()) {
        if (error) *error = QCoreApplication::translate("MulticoreMonitor", "Select at least one logical processor.");
        return false;
    }
    const int limit = int(qMax(1U, topology.logicalProcessors));
    for (int core : logicalCores) {
        if (core < 0 || core >= limit) {
            if (error) {
                *error = QCoreApplication::translate("MulticoreMonitor",
                    "Logical processor %1 is outside host range (0–%2).").arg(core).arg(limit - 1);
            }
            return false;
        }
    }
    return true;
}

QString applyServerAffinityAndPriority(qint64 pid, const QList<int> &logicalCores, ProcessPriority priority)
{
    if (pid <= 0)
        return QCoreApplication::translate("MulticoreMonitor", "Server process is not running.");
    const HostTopology topology = queryHostTopology();
    QString err;
    if (!validateAffinitySelection(logicalCores, topology, &err))
        return err;

#ifdef Q_OS_WIN
    DWORD_PTR targetMask = 0;
    for (int core : logicalCores) {
        if (core >= 0 && core < 64)
            targetMask |= (DWORD_PTR(1) << core);
    }
    if (targetMask == 0)
        return QCoreApplication::translate("MulticoreMonitor", "No valid logical processors selected for the active group.");

    std::unique_ptr<void, decltype(&CloseHandle)> hProc(
        OpenProcess(PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid)),
        CloseHandle);
    if (!hProc)
        return QCoreApplication::translate("MulticoreMonitor", "Could not open target process for affinity/priority update (error %1).").arg(GetLastError());

    DWORD_PTR curProc = 0, sysMask = 0;
    if (GetProcessAffinityMask(hProc.get(), &curProc, &sysMask))
        targetMask &= sysMask;
    if (targetMask == 0)
        return QCoreApplication::translate("MulticoreMonitor", "Selected cores are outside the OS allowed processor mask.");

    if (!SetProcessAffinityMask(hProc.get(), targetMask))
        return QCoreApplication::translate("MulticoreMonitor", "SetProcessAffinityMask failed (error %1).").arg(GetLastError());

    DWORD winCls = NORMAL_PRIORITY_CLASS;
    switch (priority) {
    case ProcessPriority::BelowNormal: winCls = BELOW_NORMAL_PRIORITY_CLASS; break;
    case ProcessPriority::Normal: winCls = NORMAL_PRIORITY_CLASS; break;
    case ProcessPriority::AboveNormal: winCls = ABOVE_NORMAL_PRIORITY_CLASS; break;
    case ProcessPriority::High: winCls = HIGH_PRIORITY_CLASS; break;
    }
    if (!SetPriorityClass(hProc.get(), winCls))
        return QCoreApplication::translate("MulticoreMonitor", "SetPriorityClass failed (error %1).").arg(GetLastError());
    return {};
#elif defined(Q_OS_LINUX)
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int core : logicalCores) {
        if (core >= 0 && core < CPU_SETSIZE)
            CPU_SET(core, &set);
    }
    if (::sched_setaffinity(pid_t(pid), sizeof(set), &set) != 0)
        return QCoreApplication::translate("MulticoreMonitor", "sched_setaffinity failed: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
    int niceVal = 0;
    switch (priority) {
    case ProcessPriority::BelowNormal: niceVal = 5; break;
    case ProcessPriority::Normal: niceVal = 0; break;
    case ProcessPriority::AboveNormal: niceVal = -5; break;
    case ProcessPriority::High: niceVal = -10; break;
    }
    if (::setpriority(PRIO_PROCESS, id_t(pid), niceVal) != 0) {
        // Non-root Linux processes often cannot lower nice value below 0; affinity already succeeded.
        if (niceVal < 0) {
            return QCoreApplication::translate("MulticoreMonitor",
                "Affinity updated cleanly; negative nice priority (%1) requires CAP_SYS_NICE/root (%2).")
                .arg(niceVal).arg(QString::fromLocal8Bit(std::strerror(errno)));
        }
        return QCoreApplication::translate("MulticoreMonitor", "setpriority failed: %1")
            .arg(QString::fromLocal8Bit(std::strerror(errno)));
    }
    return {};
#else
    Q_UNUSED(priority);
    return QCoreApplication::translate("MulticoreMonitor", "Affinity/priority controls are unavailable on this platform.");
#endif
}

QString buildHardwareThreadRecommendation(const HostTopology &topology)
{
    const unsigned logical = qMax(1U, topology.logicalProcessors);
    const unsigned phys = qMax(1U, topology.physicalCores);
    // BDS uses max-threads=0 for automatic worker sizing or bounded worker pools for chunk/network/compression tasks.
    const unsigned suggestedWorkers = logical >= 4 ? qMin(logical, qMax(4U, phys)) : logical;
    return QCoreApplication::translate("MulticoreMonitor",
        "Host detects %1 physical core(s) / %2 logical thread(s) across %3 NUMA node(s) and %4 group(s).\n"
        "Recommended BDS worker pool (max-threads): 0 (auto) or %5 for dedicated chunk/network worker pools.\n"
        "Important: Main world gameplay ticking in Bedrock Dedicated Server remains single-threaded per tick; "
        "adding threads improves chunk I/O, compression and background tasks rather than linear TPS scaling.")
        .arg(phys).arg(logical).arg(topology.numaNodes).arg(topology.processorGroups).arg(suggestedWorkers);
}

} // namespace platform
