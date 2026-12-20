#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <cerrno>
#include <csignal>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

int main(int argc, char **argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "resource-child") {
        constexpr size_t size = 48 * 1024 * 1024;
#ifdef _WIN32
        auto *memory = static_cast<volatile unsigned char *>(
            VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#else
        auto *memory = static_cast<volatile unsigned char *>(std::malloc(size));
#endif
        if (!memory)
            return 2;
        for (size_t page = 0; page < size; page += 4096)
            memory[page] = 3;
        for (;;) {
            const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(10);
            do {
                memory[0] = static_cast<unsigned char>(memory[0] + 1);
            } while (std::chrono::steady_clock::now() < until);
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }
#ifdef _WIN32
    HANDLE child = nullptr;
#elif defined(__linux__)
    pid_t child = 0;
#endif
    if (mode == "prompt") {
        std::cout << "Would you like to down" << std::flush;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::cout << "load it now? [Y/n]: " << std::flush;
        std::string answer;
        if (!std::getline(std::cin, answer) || answer != "y")
            return 1;
        std::cout << '\n';
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(160));
    if (mode == "levilamina") {
        std::cout << "11:25:49.579 IFO [Server] Version: 1.26.60.6(ProtocolVersion 2225) with LeviLamina-26.60.14\n"
                  << "11:25:51.116 IFO [Server] Server started in (1.8s)! For help, type \"help\" or \"?\"\n" << std::flush;
    } else {
        std::cout << "[12:00:00 INFO]: This server is running Endstone version: 0.11.16 (Minecraft: 26.60)\n"
                  << "[12:00:00 INFO]: Server star" << std::flush;
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        std::cout << "ted.\r\n" << std::flush;
    }
    std::cerr << "fixture stderr\n";
    std::string command;
    bool held = false;
    bool badSnapshot = false;
    while (std::getline(std::cin, command)) {
        if (mode == "live-database") {
            if (command == "bad snapshot") {
                badSnapshot = true;
                continue;
            }
            if (command == "save hold") {
                std::cout << (held ? "A previous save has not been completed.\n" : "Saving...\n") << std::flush;
                held = true;
                continue;
            }
            if (command == "save query" && held) {
                std::cout << "Data saved. Files are now ready to be copied.\n"
                          << "Fixture world/db/CURRENT:16, Fixture world/db/MANIFEST-000001:8, "
                          << "Fixture world/db/000001.log:" << (badSnapshot ? 900 : 6)
                          << ", Fixture world/level.dat:8\n" << std::flush;
                continue;
            }
            if (command == "save resume" && held) {
                held = false;
                std::cout << "Changes to the world are resumed.\n" << std::flush;
                continue;
            }
        }
#ifdef _WIN32
        if (command == "spawn-child" && !child) {
            std::wstring path(32768, L'\0');
            path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
            auto args = L"\"" + path + L"\" resource-child";
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION info{};
            if (CreateProcessW(path.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                               nullptr, nullptr, &startup, &info)) {
                child = info.hProcess;
                CloseHandle(info.hThread);
            }
            continue;
        }
        if (command == "kill-child" && child) {
            TerminateProcess(child, 0);
            CloseHandle(child);
            child = nullptr;
            continue;
        }
#elif defined(__linux__)
        if (command == "spawn-child" && !child) {
            const auto parent = getpid();
            const auto pid = fork();
            if (pid == 0) {
                if (prctl(PR_SET_PDEATHSIG, SIGTERM) == 0 && getppid() == parent)
                    execlp(argv[0], argv[0], "resource-child", static_cast<char *>(nullptr));
                _exit(2);
            }
            if (pid > 0) child = pid;
            continue;
        }
        if (command == "kill-child" && child) {
            kill(child, SIGTERM);
            while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
            child = 0;
            continue;
        }
#endif
        if (command == "stop" && mode != "ignore-stop")
            return 0;
        if (command == "crash")
            return 42;
        if (command == "format-test") {
            std::cout << "[12:00:00 WARN]: [Fixture] \x1b[3" << std::flush;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            std::cout << "1mSnow \xe2\x98" << std::flush;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            std::cout << "\x83\x1b[0m\rProgress 99%\r\n"
                      << "[12:00:00 INFO]: <Steve> \xc2\xa7" "aHello\nUnknown marker\n"
                      << std::string(90000, 'x') << " tail-marker\n" << std::flush;
            std::cerr << "[12:00:01 ERROR]: test stderr\n";
            continue;
        }
        if (command.starts_with("surge ")) {
            const auto count = std::atoi(command.c_str() + 6);
            const auto batch = command.ends_with(" paced") ? 100 : 1000;
            const auto started = std::chrono::steady_clock::now();
            for (int i = 0; i < count; ++i) {
                std::cout << "[12:00:00 INFO]: [Fixture] bench " << i
                          << " Terrain tick: player crossed a boundary \xe2\x98\x83. Coordinates and runtime details represent a typical plugin log.\n";
                if ((i + 1) % batch == 0) {
                    std::cout.flush();
                    if (batch == 100 && i + 1 < count)
                        std::this_thread::sleep_until(started + std::chrono::milliseconds(i + 1));
                }
            }
            std::cout << "surge done " << count << '\n' << std::flush;
            continue;
        }
        std::cout << "received: " << command << '\n' << std::flush;
    }
    return 0;
}
