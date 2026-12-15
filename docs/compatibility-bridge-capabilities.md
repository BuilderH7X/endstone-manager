# Compatibility Bridge Capabilities & Package Research

## 1. Capability Matrix

| Capability | Category | Status | Scope / Verification Evidence |
| --- | --- | --- | --- |
| Read-only PE64 export/import classifier | Static safety (`CompatibilityBridge`) | **Verified** | Detects `init_endstone_plugin` vs `ll_mod_load` / `ll_memory_operator_overrided` / `LeviLamina.dll` without calling `LoadLibrary`. |
| `manager_source_fixture` plugin | C1 / C2 Source & Recompiled Adapter | **Verified (CI-only fixture)** | Compiles against Endstone `0.11.17` (`clang-cl`) via opt-in `ENDSTONE_EXPERIMENTAL_SOURCE_FIXTURE=ON`; excluded from stable release archives. |
| `ModLifecycleHost` + `BridgeApi` | C3 C++ API Wrapper | **Experimental** | Repeatable load/enable/disable/unload cycles, config, commands, structured logs, owner-thread check, scheduler auto-cancel. |
| Snapshot & `EventBus` wrappers | C4 Gameplay Translation | **Experimental** | Generational `PlayerHandle`/`WorldHandle`/`EntityHandle`, stale-handle rejection, bounded `InventorySlot`, priority-ordered `EventBus`. |
| Declarative `HookCoordinator` | Hook Coordination Research | **Experimental** | Enforces exact BDS version matching, exclusive symbol conflict detection, and disable-time hook cleanup without binary patching. |
| Unmodified LeviLamina `.dll` loading | C5 Original Binary Compatibility | **Blocked / Disabled** | Rejected before installation (`plugins.cpp` + `CompatibilityBridge`). |
| **LeviOptimize `0.18.0`** on Endstone | Upstream Package Assessment | **Blocked** | GPL-3.0 license + native engine detours + `LeviLamina.dll` + BDS `1.26.60.x` target; install only on LeviLamina servers via reviewed Lip workflow. |
| **LeviAntiCheat `0.18.0`** on Endstone | Upstream Package Assessment | **Unavailable / Blocked** | Closed-source distribution (metadata-only review); C1 source adaptation unavailable, C5 binary ABI blocked. |

## 2. License Boundary Policy

- **Endstone & Endstone Manager**: `Apache-2.0`.
- **LeviLamina**: `LGPL-3.0`.
- **LeviOptimize**: `GPL-3.0` — kept strictly outside the Endstone Manager source tree and never linked into Manager binaries.
- **LeviAntiCheat**: Proprietary / closed-source — inspected strictly from public catalogue/manifest metadata with no reverse-engineering or binary redistribution.
