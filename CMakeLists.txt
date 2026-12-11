cmake_minimum_required(VERSION 3.21)
project(EndstoneManager VERSION 0.1.0 LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg)
qt_standard_project_setup()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

qt_add_executable(EndstoneManager WIN32
    src/main.cpp
    src/core/DemoServer.cpp
    src/core/DemoServer.hpp
    src/ui/MainWindow.cpp
    src/ui/animations/PageTransition.cpp
    src/ui/components/Controls.cpp
    src/ui/components/PerformanceGraph.cpp
    src/ui/components/Sidebar.cpp
    src/ui/pages/Dashboard.cpp
    src/ui/pages/Settings.cpp
    src/ui/themes/Theme.cpp
)
target_include_directories(EndstoneManager PRIVATE src)
target_link_libraries(EndstoneManager PRIVATE Qt6::Widgets Qt6::Svg)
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
    target_sources(EndstoneManager PRIVATE tests/Phase1Smoke.cpp)
    target_compile_definitions(EndstoneManager PRIVATE ENDSTONE_SMOKE_TEST)
    add_test(NAME phase1-smoke COMMAND EndstoneManager --smoke-test)
    set_tests_properties(phase1-smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
endif()
