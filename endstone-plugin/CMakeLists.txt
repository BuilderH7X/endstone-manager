cmake_minimum_required(VERSION 3.25)
project(EndstoneManagerBridge VERSION 0.7.0 LANGUAGES CXX)

if(WIN32)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang"
       OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" OR NOT CMAKE_GENERATOR MATCHES "^Ninja")
        message(FATAL_ERROR "The Windows Endstone bridge requires Windows x64, Ninja, and clang-cl.")
    endif()
    set(CMAKE_LINKER_TYPE LLD)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(ENDSTONE_RUNTIME_SDK "0.11.17" CACHE STRING "Endstone companion ABI")
if(ENDSTONE_RUNTIME_SDK STREQUAL "0.11.17")
    set(ENDSTONE_SDK_REV 8504e04d2660d616a33fbe0730419e357f27d840)
    set(ENDSTONE_BEDROCK "26.70")
elseif(ENDSTONE_RUNTIME_SDK STREQUAL "0.11.18")
    set(ENDSTONE_SDK_REV d90d27a2add4991c5fd24c6440bf80f3bedc92e5)
    set(ENDSTONE_BEDROCK "26.71")
else()
    message(FATAL_ERROR "Unsupported Endstone companion ABI")
endif()
string(REPLACE "." "_" ENDSTONE_SDK_MARKER "${ENDSTONE_RUNTIME_SDK}")

find_package(Threads REQUIRED)
include(FetchContent)
FetchContent_Declare(expected-lite
    GIT_REPOSITORY https://github.com/martinmoene/expected-lite.git
    GIT_TAG 182165b584dad130afaf4bcd25b8629799baea38)
FetchContent_Declare(endstone
    GIT_REPOSITORY https://github.com/EndstoneMC/endstone.git
    GIT_TAG ${ENDSTONE_SDK_REV}
    GIT_SUBMODULES "")
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG 55f93686c01528224f448c19128836e7df245f72)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(endstone json)

configure_file(src/Version.hpp.in generated/Version.hpp @ONLY)

add_library(bridge_transport OBJECT src/Pipe.cpp)
target_include_directories(bridge_transport PUBLIC src ../shared "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(bridge_transport PUBLIC nlohmann_json::nlohmann_json Threads::Threads)
if(WIN32)
    target_compile_definitions(bridge_transport PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(bridge_transport PUBLIC bcrypt advapi32)
else()
    target_compile_options(bridge_transport PUBLIC -fPIC -stdlib=libc++)
    target_link_options(bridge_transport PUBLIC -stdlib=libc++)
endif()

endstone_add_plugin(manager_bridge src/BridgePlugin.cpp)
target_include_directories(manager_bridge PRIVATE ../shared "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(WIN32)
    target_compile_options(manager_bridge PRIVATE /W4 /utf-8)
else()
    target_compile_options(manager_bridge PRIVATE -Wall -Wextra -Wpedantic)
endif()
target_link_libraries(manager_bridge PRIVATE bridge_transport)

option(ENDSTONE_EXPERIMENTAL_SOURCE_FIXTURE "Build the isolated source adapter fixture" OFF)
if(ENDSTONE_EXPERIMENTAL_SOURCE_FIXTURE AND WIN32)
    endstone_add_plugin(manager_source_fixture experimental/SourceBridge.cpp experimental/BridgeRuntime.cpp)
    target_include_directories(manager_source_fixture PRIVATE experimental)
    target_compile_options(manager_source_fixture PRIVATE /W4 /utf-8)
endif()

include(CTest)
if(BUILD_TESTING)
    endstone_add_plugin(phase6_fixture tests/ContentPlugin.cpp)
    add_executable(BridgePipeTest tests/PipeTest.cpp)
    target_link_libraries(BridgePipeTest PRIVATE bridge_transport)
    add_test(NAME companion-pipe COMMAND BridgePipeTest)
    set_tests_properties(companion-pipe PROPERTIES TIMEOUT 30)

    add_executable(ExperimentalBridgeTest experimental/BridgeUnitTest.cpp experimental/BridgeRuntime.cpp)
    target_include_directories(ExperimentalBridgeTest PRIVATE experimental)
    if(WIN32)
        target_compile_options(ExperimentalBridgeTest PRIVATE /W4 /utf-8)
    else()
        target_compile_options(ExperimentalBridgeTest PRIVATE -Wall -Wextra -Wpedantic -stdlib=libc++)
        target_link_options(ExperimentalBridgeTest PRIVATE -stdlib=libc++)
    endif()
    add_test(NAME experimental-bridge COMMAND ExperimentalBridgeTest)
    set_tests_properties(experimental-bridge PROPERTIES TIMEOUT 30)
endif()
