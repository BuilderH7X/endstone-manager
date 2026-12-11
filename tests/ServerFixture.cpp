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
        std::cout << "received: " << command << '\n' << std::flush;
    }
    return 0;
}
