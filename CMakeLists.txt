cmake_minimum_required(VERSION 3.21)
project(EndstoneManager VERSION 0.3.0 LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Concurrent Network Widgets Svg)
qt_standard_project_setup()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

qt_add_executable(EndstoneManager WIN32
    src/main.cpp
    src/console/ConsolePreferences.cpp
    src/console/LogEntry.cpp
    src/console/LogExport.cpp
    src/console/LogQuery.cpp
    src/console/LogWriter.cpp
    src/platform/ProcessTree.cpp
    src/server/ServerDefinition.cpp
    src/server/ServerManager.cpp
    src/server/ServerManager.hpp
    src/server/ServerProcess.cpp
    src/server/ServerProcess.hpp
    src/services/ServerInstaller.cpp
    src/services/ServerInstaller.hpp
    src/ui/MainWindow.cpp
    src/ui/animations/PageTransition.cpp
    src/ui/components/Controls.cpp
    src/ui/components/PerformanceGraph.cpp
    src/ui/components/Sidebar.cpp
    src/ui/pages/Dashboard.cpp
    src/ui/pages/ConsolePage.cpp
    src/ui/pages/ConsoleSettings.cpp
    src/ui/pages/ConsoleView.cpp
    src/ui/pages/Servers.cpp
    src/ui/pages/ServerWizard.cpp
    src/ui/pages/Settings.cpp
    src/ui/themes/Theme.cpp
)
target_include_directories(EndstoneManager PRIVATE src)
target_link_libraries(EndstoneManager PRIVATE Qt6::Concurrent Qt6::Network Qt6::Widgets Qt6::Svg)
target_compile_definitions(EndstoneManager PRIVATE ENDSTONE_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(EndstoneManager PRIVATE /W4 /utf-8)
else()
    target_compile_options(EndstoneManager PRIVATE -Wall -Wextra -Wpedantic)
endif()

qt_add_resources(EndstoneManager "interface"
    PREFIX "/"
    BASE resources
    FILES resources/styles/interface.qss resources/icons/interface.svg
)

include(CTest)
if(BUILD_TESTING)
    add_executable(EndstoneServerFixture tests/ServerFixture.cpp)
    target_sources(EndstoneManager PRIVATE tests/Phase1Smoke.cpp tests/Phase2Integration.cpp tests/Phase3Console.cpp)
    if(WIN32)
        target_link_libraries(EndstoneManager PRIVATE psapi)
    endif()
    target_compile_definitions(EndstoneManager PRIVATE ENDSTONE_SMOKE_TEST)
    add_test(NAME phase1-smoke COMMAND EndstoneManager --smoke-test $<TARGET_FILE:EndstoneServerFixture>)
    add_test(NAME phase2-process COMMAND EndstoneManager --process-test $<TARGET_FILE:EndstoneServerFixture>)
    add_test(NAME phase3-console COMMAND EndstoneManager --console-test $<TARGET_FILE:EndstoneServerFixture>)
    set_tests_properties(phase1-smoke phase2-process phase3-console PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 65)
    add_test(NAME phase3-benchmark COMMAND EndstoneManager --console-test $<TARGET_FILE:EndstoneServerFixture> --benchmark)
    set_tests_properties(phase3-benchmark PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "benchmark" RUN_SERIAL ON TIMEOUT 100)
    set(ENDSTONE_TEST_PYTHON "" CACHE FILEPATH "Python for opt-in official Endstone integration tests")
    if(ENDSTONE_TEST_PYTHON)
        add_test(NAME endstone-pip COMMAND EndstoneManager --endstone-test "${ENDSTONE_TEST_PYTHON}" --bedrock)
        add_test(NAME endstone-bundle COMMAND EndstoneManager --endstone-test "${ENDSTONE_TEST_PYTHON}" --bundle)
        set_tests_properties(endstone-pip endstone-bundle PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "endstone-online" RUN_SERIAL ON TIMEOUT 550)
    endif()
endif()
