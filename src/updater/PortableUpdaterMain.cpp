#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <signal.h>
#include <spawn.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

fs::path utf8Path(const std::string &s)
{
    if (s.empty())
        return {};
    const auto *p = reinterpret_cast<const char8_t *>(s.data());
    return fs::path(std::u8string(p, p + s.size()));
}

std::string trim(std::string s)
{
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
        ++i;
    return s.substr(i);
}

std::string jsonEscape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20) out += ' ';
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

bool isSafeSingleName(const std::string &name)
{
    if (name.empty() || name == "." || name == "..")
        return false;
    return name.find('/') == std::string::npos
        && name.find('\\') == std::string::npos
        && name.find(':') == std::string::npos;
}

bool isSafeRelativePath(const fs::path &rel)
{
    if (rel.empty() || rel.is_absolute() || rel.has_root_name() || rel.has_root_directory())
        return false;
    for (const auto &part : rel) {
        const std::string s = part.u8string().empty() ? std::string{}
            : std::string(reinterpret_cast<const char *>(part.u8string().data()), part.u8string().size());
        if (s.empty() || s == "." || s == ".." || s.find(':') != std::string::npos)
            return false;
    }
    return true;
}

bool waitForParentExit(long long pid)
{
    if (pid <= 0)
        return true;
#ifdef _WIN32
    HANDLE proc = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!proc)
        return GetLastError() == ERROR_INVALID_PARAMETER;
    const bool exited = WaitForSingleObject(proc, 30000) == WAIT_OBJECT_0;
    CloseHandle(proc);
    return exited;
#else
    for (int i = 0; i < 150; ++i) {
        if (::kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH)
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    return false;
#endif
}

bool relaunchExecutable(const fs::path &exePath)
{
#ifdef _WIN32
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exePath.wstring() + L"\"";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(exePath.wstring().c_str(), buf.data(), nullptr, nullptr, FALSE,
                        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr,
                        exePath.parent_path().wstring().c_str(), &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    pid_t pid;
    const auto exe = exePath.string();
    char *const argv[] = {const_cast<char *>(exe.c_str()), nullptr};
    return ::posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv, environ) == 0;
#endif
}

#ifdef _WIN32
DWORD runInstaller(const fs::path &installer, const fs::path &target, const std::string &launchExe)
{
    // Wait briefly after process termination so Windows finishes releasing DLL/EXE handles.
    if (!launchExe.empty()) {
        const fs::path exePath = target / utf8Path(launchExe);
        for (int attempt = 0; attempt < 20; ++attempt) {
            HANDLE h = CreateFileW(exePath.wstring().c_str(), GENERIC_WRITE, 0, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                CloseHandle(h);
                break;
            }
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND || err == ERROR_ACCESS_DENIED)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
    }
    // Run Inno Setup completely silently so the user never has to interact with the Setup wizard.
    const std::wstring parameters =
        L"/VERYSILENT /SUPPRESSMSGBOXES /SP- /NOCLOSEAPPLICATIONS /NORESTART /DIR=\""
        + target.wstring() + L"\"";
    const std::wstring executable = installer.wstring();
    const std::wstring directory = installer.parent_path().wstring();
    SHELLEXECUTEINFOW launch{};
    launch.cbSize = sizeof(launch);
    launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    launch.lpFile = executable.c_str();
    launch.lpParameters = parameters.c_str();
    launch.lpDirectory = directory.c_str();
    launch.nShow = SW_HIDE;
    if (!ShellExecuteExW(&launch))
        return GetLastError();
    if (!launch.hProcess)
        return ERROR_INSTALL_FAILURE;
    DWORD result = ERROR_INSTALL_FAILURE;
    if (WaitForSingleObject(launch.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(launch.hProcess, &result);
    CloseHandle(launch.hProcess);
    return result;
}
#endif

void writeResultFile(
    const fs::path &resultPath,
    bool succeeded,
    bool rolledBack,
    const std::string &prevVer,
    const std::string &newVer,
    const std::string &error)
{
    if (resultPath.empty())
        return;
    std::error_code ec;
    if (!resultPath.parent_path().empty())
        fs::create_directories(resultPath.parent_path(), ec);
    std::ofstream out(resultPath, std::ios::binary | std::ios::trunc);
    if (!out)
        return;
    out << "{\n"
        << "  \"succeeded\": " << (succeeded ? "true" : "false") << ",\n"
        << "  \"rolledBack\": " << (rolledBack ? "true" : "false") << ",\n"
        << "  \"previousVersion\": \"" << jsonEscape(prevVer) << "\",\n"
        << "  \"newVersion\": \"" << jsonEscape(newVer) << "\",\n"
        << "  \"error\": \"" << jsonEscape(error) << "\"\n"
        << "}\n";
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::cerr << "Usage: EndstoneManagerUpdater --apply <manifest> [--no-relaunch]\n";
        return 2;
    }

    fs::path manifestPath;
    bool cliNoRelaunch = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--apply" && i + 1 < argc)
            manifestPath = utf8Path(argv[++i]);
        else if (arg == "--no-relaunch")
            cliNoRelaunch = true;
    }

    if (manifestPath.empty())
        return 2;

    std::ifstream in(manifestPath, std::ios::binary);
    if (!in) {
        std::cerr << "Cannot open update manifest.\n";
        return 3;
    }

    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#')
            continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }

    const fs::path targetDir = utf8Path(kv["targetDir"]);
    const fs::path stageDir = utf8Path(kv["stageDir"]);
    const fs::path rollbackDir = utf8Path(kv["rollbackDir"]);
    const fs::path resultPath = utf8Path(kv["resultPath"]);
    const fs::path installer = utf8Path(kv["installerPath"]);
    const fs::path workspace = utf8Path(kv["workspaceDir"]);
    const std::string launchExe = kv["launchExe"];
    const std::string prevVer = kv["previousVersion"];
    const std::string newVer = kv["newVersion"];
    const std::string simulateFail = kv["simulateFailRelPath"];
    const bool relaunch = !cliNoRelaunch && (kv["relaunch"] == "1" || kv["relaunch"] == "true");
    long long parentPid = 0;
    try {
        if (!kv["parentPid"].empty())
            parentPid = std::stoll(kv["parentPid"]);
    } catch (...) {
        parentPid = 0;
    }

    const auto failEarly = [&](const std::string &msg) -> int {
        writeResultFile(resultPath, false, false, prevVer, newVer, msg);
        return 4;
    };

    if (targetDir.empty() || !isSafeSingleName(launchExe))
        return failEarly("Invalid update paths.");

    std::error_code ec;
    if (!fs::is_directory(targetDir, ec))
        return failEarly("Target installation directory is missing.");
    if (!waitForParentExit(parentPid))
        return failEarly("Manager did not close. Installation was cancelled.");

    if (!installer.empty()) {
#ifdef _WIN32
        if (!fs::is_regular_file(installer, ec))
            return failEarly("The verified Windows installer is missing.");
        const DWORD result = runInstaller(installer, targetDir, launchExe);
        if (!workspace.empty())
            fs::remove_all(workspace, ec);
        const auto error = result ? "Windows Setup exited with code " + std::to_string(result) + "." : std::string{};
        writeResultFile(resultPath, result == 0, false, prevVer, newVer, error);
        if (relaunch && !relaunchExecutable(targetDir / utf8Path(launchExe)))
            return failEarly("Could not restart Manager. Open it from its installation folder.");
        return result == 0 ? 0 : 5;
#else
        return failEarly("Windows Setup cannot run on this platform.");
#endif
    }
    if (stageDir.empty() || rollbackDir.empty() || !fs::is_directory(stageDir, ec))
        return failEarly("Staging directory is missing.");
    if (fs::equivalent(targetDir, stageDir, ec))
        return failEarly("Staging directory must not equal target directory.");

    const fs::path stagedLaunch = stageDir / utf8Path(launchExe);
    if (!fs::exists(stagedLaunch, ec) || !fs::is_regular_file(stagedLaunch, ec))
        return failEarly("Staged executable is missing.");

    struct FileOp {
        fs::path rel;
        bool hadExisting = false;
    };
    std::vector<fs::path> stagedRelFiles;

    for (fs::recursive_directory_iterator it(stageDir, fs::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec)) {
        const auto sym = fs::symlink_status(it->path(), ec);
        if (ec || sym.type() == fs::file_type::symlink)
            return failEarly("Rejected symlink inside update stage.");
        if (!it->is_regular_file(ec))
            continue;
        const fs::path rel = fs::relative(it->path(), stageDir, ec);
        if (ec || !isSafeRelativePath(rel))
            return failEarly("Unsafe relative path in update stage.");
        stagedRelFiles.push_back(rel);
    }
    if (stagedRelFiles.empty())
        return failEarly("Update staging directory contained no files.");

    fs::create_directories(rollbackDir, ec);
    if (ec)
        return failEarly("Could not prepare rollback directory.");

    std::vector<FileOp> appliedOps;
    std::string failureMsg;

    const auto rollbackAll = [&]() -> bool {
        bool allRestored = true;
        for (auto it = appliedOps.rbegin(); it != appliedOps.rend(); ++it) {
            const fs::path dst = targetDir / it->rel;
            const fs::path bak = rollbackDir / it->rel;
            std::error_code rec;
            fs::remove(dst, rec);
            if (it->hadExisting && fs::exists(bak, rec)) {
                fs::create_directories(dst.parent_path(), rec);
                fs::rename(bak, dst, rec);
                if (rec) {
                    fs::copy_file(bak, dst, fs::copy_options::overwrite_existing, rec);
                    if (rec)
                        allRestored = false;
                }
            }
        }
        return allRestored;
    };

    for (const auto &rel : stagedRelFiles) {
        const std::string relStr = std::string(reinterpret_cast<const char *>(rel.generic_u8string().data()),
                                             rel.generic_u8string().size());
        if (!simulateFail.empty() && relStr == simulateFail) {
            failureMsg = "Simulated write failure at " + relStr;
            break;
        }

        const fs::path src = stageDir / rel;
        const fs::path dst = targetDir / rel;
        const fs::path bak = rollbackDir / rel;

        const auto dstSym = fs::symlink_status(dst, ec);
        if (!ec && dstSym.type() == fs::file_type::symlink) {
            failureMsg = "Refused to overwrite symbolic link: " + relStr;
            break;
        }

        bool movedExisting = false;
        if (fs::exists(dst, ec)) {
            fs::create_directories(bak.parent_path(), ec);
            for (int attempt = 0; attempt < 15; ++attempt) {
                fs::rename(dst, bak, ec);
                if (!ec) {
                    movedExisting = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(150));
            }
            if (!movedExisting) {
                failureMsg = "Could not move locked file during update: " + relStr + " (" + ec.message() + ")";
                break;
            }
        }

        fs::create_directories(dst.parent_path(), ec);
        fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            appliedOps.push_back({rel, movedExisting});
            failureMsg = "Could not install updated file: " + relStr + " (" + ec.message() + ")";
            break;
        }
        appliedOps.push_back({rel, movedExisting});
    }

    if (!workspace.empty())
        fs::remove_all(workspace, ec);
    const auto exe = targetDir / utf8Path(launchExe);
    if (failureMsg.empty()) {
        writeResultFile(resultPath, true, false, prevVer, newVer, {});
        if (!relaunch || relaunchExecutable(exe)) {
            fs::remove_all(rollbackDir, ec);
            return 0;
        }
        failureMsg = "The updated application could not be restarted.";
    }
    const bool restored = rollbackAll();
    writeResultFile(resultPath, false, restored, prevVer, newVer,
        restored ? failureMsg : failureMsg + " Recovery files are available in the application's update backup directory.");
    if (restored) {
        fs::remove_all(rollbackDir, ec);
        if (relaunch) relaunchExecutable(exe);
    }
    return restored ? 5 : 6;
}
