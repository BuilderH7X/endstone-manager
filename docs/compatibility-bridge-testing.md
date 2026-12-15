# Experimental Compatibility Bridge Testing

## 1. Test Suites

1. **Manager Static Safety & Gate Suite (`phase16-compatibility-bridge` — [`tests/Phase16CompatibilityBridge.cpp`](../tests/Phase16CompatibilityBridge.cpp))**:
   - Constructs valid minimal in-memory PE32+ x64 `.dll` images containing:
     - LeviLamina exports (`ll_mod_load`, `ll_mod_enable`, `ll_mod_disable`, `ll_mod_unload`, `ll_memory_operator_overrided`) + `LeviLamina.dll` import.
     - Endstone export (`init_endstone_plugin`) + `KERNEL32.dll` import.
   - Asserts zero `LoadLibrary` calls, accurate export/import detection, strict rejection (`installableOnEndstone == false`, `C5 == Blocked`) for foreign LeviLamina `.dll` candidates, runtime mismatch + hypothetical same-BDS ABI blocking, and exact classification of `manager_source_fixture`, `LeviOptimize 0.18.0`, and `LeviAntiCheat 0.18.0`.
2. **Native C++20 Experimental C3/C4 Unit Suite (`experimental-bridge` — [`endstone-plugin/experimental/BridgeUnitTest.cpp`](../endstone-plugin/experimental/BridgeUnitTest.cpp))**:
   - Compiled natively on BOTH Windows (`clang-cl` + MSVC STL) and Linux Ubuntu 24.04 (`clang++` + `libc++`).
   - Exercises:
     - Three full `load -> enable -> disable -> unload` cycles verifying automatic clearing of scheduled tasks, commands, subscriptions, and registered hooks on `disable`.
     - Generational handle invalidation (`StaleHandle`) after player despawn, world unload, and entity removal.
     - Bounded inventory slot range checking (`OutOfBounds` on slot `-1` or count `> maxStack`).
     - Priority-ordered `PlayerChatEventData` dispatch (`Highest -> Normal -> Low`) and cancellation propagation.
     - Cross-thread rejection (`WrongThread` from `std::async`).
     - `HookCoordinator` rejection of mismatched BDS version (`UnsupportedVersion`) and exclusive symbol collisions (`Conflict`).
3. **Opt-In Endstone SDK Fixture Build (`endstone-source-adapter-test` — [`SourceBridge.cpp`](../endstone-plugin/experimental/SourceBridge.cpp))**:
   - Compiled with `-DENDSTONE_EXPERIMENTAL_SOURCE_FIXTURE=ON` on Windows CI (`49463132533`), linking `BridgeRuntime.cpp` + `OriginalMod.hpp` against Endstone `0.11.17` (`endstone_manager_source_fixture.dll`, `342,016 bytes`), kept separate from release packages (`OFF` by default).
