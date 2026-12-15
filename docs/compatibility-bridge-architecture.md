# Experimental LeviLamina Compatibility Bridge Architecture

## 1. Compatibility Classification Taxonomy

Endstone Manager strictly separates five distinct compatibility levels inside [`src/services/CompatibilityBridge.hpp`](../src/services/CompatibilityBridge.hpp):

| Tier | Description | Current Phase 8 Status | Safety Boundary |
| --- | --- | --- | --- |
| **C1 Source-level compatibility** | Cleanly separating business logic (`OriginalMod.hpp`) from loader/game pointers so an Apache-2.0 source adapter compiles on Endstone SDK. | **Verified** (for internal `manager_source_fixture`) | Requires manual adaptation when upstream mods use GPL-3.0 or closed-source code. |
| **C2 Recompiled plugin compatibility** | Compiling adapted C++20 code directly against Endstone `0.11.17` headers (`ENDSTONE_PLUGIN`) into a valid Windows/Linux binary. | **Verified** (`endstone_manager_source_fixture.dll`) | Unmodified upstream LeviLamina headers (`LL::mod` / `ll::memory`) are blocked without adaptation. |
| **C3 C++ API wrapper compatibility** | Experimental native host adapter (`ModLifecycleHost` + `BridgeApi.hpp`) isolating lifecycle states, configuration, logging, commands, and owner-thread tasks behind generational opaque handles and `BridgeResult` codes. | **Experimental** (`experimental-bridge` unit suite) | Excluded from ordinary stable Manager release artifacts (`ENDSTONE_EXPERIMENTAL_SOURCE_FIXTURE=OFF`). |
| **C4 Gameplay event & state translation** | Value-type snapshots (`PlayerSnapshot`, `WorldSnapshot`, `EntitySnapshot`), bounded inventory slots, priority-ordered `EventBus`, and owner-thread enforcement. | **Experimental** (`experimental-bridge` unit suite) | Direct native entity pointer aliasing across loader heaps remains forbidden. |
| **C5 Original unmodified DLL compatibility** | Loading an unmodified third-party LeviLamina `.dll` directly inside an Endstone process. | **Blocked / Disabled** | Permanently rejected by `plugins.cpp` and `CompatibilityBridge` until all 10 binary ABI gates pass. |

## 2. Repository Components

- **Static Safety Inspector ([`CompatibilityBridge.hpp`](../src/services/CompatibilityBridge.hpp), [`.cpp`](../src/services/CompatibilityBridge.cpp))**:
  - Byte-level PE64/PE32+ header, export table, and import descriptor parser (`inspectPe64Bytes()` / `inspectPe64Static()`) — never calls `LoadLibrary` or maps executable pages into Manager.
  - Enforces exact entry-point distinction (`init_endstone_plugin` vs `ll_mod_load`/`enable`/`disable`/`unload` + `ll_memory_operator_overrided`).
  - Wired into [`Plugins.cpp`](../src/content/Plugins.cpp) so unmodified LeviLamina binaries are flagged `Blocked (LeviLamina Native Binary)` and rejected before installation.
- **Experimental C3/C4 Runtime ([`endstone-plugin/experimental/`](../endstone-plugin/experimental/))**:
  - [`BridgeApi.hpp`](../endstone-plugin/experimental/BridgeApi.hpp): Cross-ABI `BridgeResult` status codes and `OpaqueHandle<Tag>` generational handles.
  - [`GameplayWrappers.hpp`](../endstone-plugin/experimental/GameplayWrappers.hpp): Immutable value snapshots and bounded `InventorySlot` / event structures.
  - [`BridgeRuntime.hpp`](../endstone-plugin/experimental/BridgeRuntime.hpp) / [`.cpp`](../endstone-plugin/experimental/BridgeRuntime.cpp): `ModLifecycleHost` state machine and declarative `HookCoordinator` (collision & BDS-version guard without memory patching).
  - [`SourceBridge.cpp`](../endstone-plugin/experimental/SourceBridge.cpp): Opt-in Endstone `0.11.17` plugin (`manager_source_fixture`, `342,016 bytes` when `ENDSTONE_EXPERIMENTAL_SOURCE_FIXTURE=ON`) exercising `OriginalMod` alongside `ModLifecycleHost`.
