# Compatibility Bridge Allocator, ABI & Hook Analysis

## 1. Runtime Alignment (`evaluateRuntimeAlignment()`)

As of Endstone `0.11.17` and LeviLamina `26.60.14`, no common upstream Bedrock Dedicated Server runtime exists:

| Dimension | Endstone `0.11.17` | LeviLamina `26.60.14` | Alignment Result |
| --- | --- | --- | --- |
| **Bedrock Runtime** | `1.26.70.3` (`26.70`) | `1.26.60.6` (`26.60`) | **Mismatched BDS version** (cross-loader world move would be an unsafe downgrade). |
| **Loader Entry Point** | `init_endstone_plugin` | `ll_mod_load`, `ll_mod_enable`, `ll_mod_disable`, `ll_mod_unload` | **Incompatible entry-point contract**. |
| **Allocator Boundary** | Host & plugin standard MSVC/libc++ heaps | Unified `ll_memory_operator_overrided` cross-module contract | **Unbridged allocator mismatch**; cross-module `free`/`delete` corrupts heap metadata. |
| **C++ STL & Exception ABI** | MSVC / `libc++` per-target; host SDK types | Direct STL returns (`std::string`, `std::vector`, shared pointers) + SEH/C++ exceptions | Cross-DLL STL layouts and unwinding tables cannot cross loader ABIs safely. |
| **Native Hooks & Symbols** | Official Endstone C++ event callbacks & scheduler | Runtime-specific BDS PDB symbol resolution + native function detours | Hook tables cannot be safely shared or cleanly unloaded inside Endstone. |

## 2. Ten Mandatory Gates for C5 Unmodified DLL Support (`evaluateOriginalDllGates()`)

Unmodified LeviLamina `.dll` execution on Endstone stays strictly **disabled** unless every one of the following gates evaluates `true`:

1. `runtime_alignment` — Exact matching BDS runtime build.
2. `entry_point` — Verified `init_endstone_plugin` or proven host loader contract.
3. `dependencies` — Validated native DLL imports without direct unisolated `LeviLamina.dll` dependency.
4. `allocator` — Safe cross-module allocation/deallocation isolation (`!ll_memory_operator_overrided` conflict).
5. `lifecycle` — Proven repeatable load/enable/disable/unload behavior.
6. `native_api` — Verified C++ STL/CRT/vtable layout compatibility (currently **blocked**).
7. `hooks` — Verified hook ownership, priority coordination, and clean unhook without memory corruption.
8. `controlled_test` — Passing isolated disposable BDS runtime test.
9. `shutdown` — Clean server shutdown with zero dangling threads or detours.
10. `security` — Read-only static verification without OS protection or entitlement bypasses.

Even when a hypothetical future BDS release aligns on version string (`1.26.70.3` vs `1.26.70.3`), gates `2–9` still block unmodified LeviLamina `.dll` loading until genuine binary ABI mediation is proven.
