#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

int main(int argc, char **argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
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
    std::cout << "[12:00:00 INFO]: This server is running Endstone version: 0.11.16 (Minecraft: 26.60)\n"
              << "[12:00:00 INFO]: Server star" << std::flush;
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    std::cout << "ted.\r\n" << std::flush;
    std::cerr << "fixture stderr\n";
    std::string command;
    while (std::getline(std::cin, command)) {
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
