cmake_minimum_required(VERSION 3.25)
project(EndstoneManagerLeviCompanion VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
include(FetchContent)
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG 55f93686c01528224f448c19128836e7df245f72)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(json)

add_library(levi_bridge_transport STATIC src/LeviBridgeTransport.cpp)
target_include_directories(levi_bridge_transport PUBLIC src ../shared)
target_link_libraries(levi_bridge_transport PUBLIC nlohmann_json::nlohmann_json Threads::Threads)
if(WIN32)
    target_compile_definitions(levi_bridge_transport PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(levi_bridge_transport PUBLIC bcrypt advapi32)
    target_compile_options(levi_bridge_transport PRIVATE /W4 /utf-8)
else()
    target_compile_options(levi_bridge_transport PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Full native LeviLamina DLL target is enabled when a local LeviLamina SDK tree is supplied.
set(LEVILAMINA_SDK_DIR "" CACHE PATH "Path to matching LeviLamina C++ SDK for bedrock_server_mod")
if(WIN32 AND LEVILAMINA_SDK_DIR AND EXISTS "${LEVILAMINA_SDK_DIR}/include/ll/api/mod/NativeMod.h")
    add_library(endstone_manager_levi_companion SHARED src/LeviBridgeMod.cpp)
    target_include_directories(endstone_manager_levi_companion PRIVATE src ../shared "${LEVILAMINA_SDK_DIR}/include")
    target_link_directories(endstone_manager_levi_companion PRIVATE "${LEVILAMINA_SDK_DIR}/lib")
    target_link_libraries(endstone_manager_levi_companion PRIVATE levi_bridge_transport LeviLamina bedrock_server_mod)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(LeviBridgeTest tests/LeviBridgeTest.cpp)
    target_link_libraries(LeviBridgeTest PRIVATE levi_bridge_transport)
    add_test(NAME levi-companion-pipe COMMAND LeviBridgeTest)
    set_tests_properties(levi-companion-pipe PROPERTIES TIMEOUT 30)
endif()
