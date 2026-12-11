cmake_minimum_required(VERSION 3.29)
project(EndstoneManagerBridge VERSION 0.5.0 LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang"
   OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" OR NOT CMAKE_GENERATOR MATCHES "^Ninja")
    message(FATAL_ERROR "The Endstone 0.11.16 bridge requires Windows x64, Ninja, and clang-cl.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_LINKER_TYPE LLD)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
include(FetchContent)
FetchContent_Declare(expected-lite
    GIT_REPOSITORY https://github.com/martinmoene/expected-lite.git
    GIT_TAG 182165b584dad130afaf4bcd25b8629799baea38)
FetchContent_Declare(endstone
    URL https://codeload.github.com/EndstoneMC/endstone/tar.gz/refs/tags/v0.11.16
    URL_HASH SHA256=8441b2aafd289111a4002b50f49472adbc67250785f374bf3903eaa980295b3c)
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG 55f93686c01528224f448c19128836e7df245f72)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(endstone json)
configure_file(src/Version.hpp.in generated/Version.hpp @ONLY)
add_library(bridge_transport OBJECT src/Pipe.cpp)
target_include_directories(bridge_transport PUBLIC src ../shared)
target_compile_definitions(bridge_transport PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_link_libraries(bridge_transport PUBLIC nlohmann_json::nlohmann_json bcrypt advapi32)
endstone_add_plugin(manager_bridge src/BridgePlugin.cpp)
target_include_directories(manager_bridge PRIVATE ../shared "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_options(manager_bridge PRIVATE /W4 /utf-8)
target_link_libraries(manager_bridge PRIVATE bridge_transport)

include(CTest)
if(BUILD_TESTING)
    endstone_add_plugin(phase6_fixture tests/ContentPlugin.cpp)
    add_executable(BridgePipeTest tests/PipeTest.cpp)
    target_link_libraries(BridgePipeTest PRIVATE bridge_transport)
    add_test(NAME companion-pipe COMMAND BridgePipeTest)
    set_tests_properties(companion-pipe PROPERTIES TIMEOUT 30)
endif()
