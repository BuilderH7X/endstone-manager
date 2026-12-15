# Native LeviLamina Companion (`levilamina-companion/`)

## 1. Architecture Summary

The native Windows LeviLamina companion module lives under [`levilamina-companion/`](../levilamina-companion/) inside the Apache-2.0 Endstone Manager repository:

- [`levilamina-companion/manifest.json`](../levilamina-companion/manifest.json): LeviLamina native mod manifest (`endstone-manager-companion`, `0.7.0`, `type: native`, entry `endstone_manager_levi_companion.dll`).
- [`levilamina-companion/src/LeviBridgeTransport.hpp`](../levilamina-companion/src/LeviBridgeTransport.hpp) / [`.cpp`](../levilamina-companion/src/LeviBridgeTransport.cpp): Independent Named Pipe (`PIPE_REJECT_REMOTE_CLIENTS`) + owner-only SDDL (`D:P(A;;GA;;;<UserSID>)`) + Protocol v2 HMAC-SHA-256 server declaring `loader: "levilamina"` and `companionVersion: "1.2.0"`.
- [`levilamina-companion/src/LeviBridgeMod.cpp`](../levilamina-companion/src/LeviBridgeMod.cpp): SDK-gated mod lifecycle entry (`LEVILAMINA_SDK_DIR`) implementing load/enable/disable/unload and telemetry publishing.
- [`levilamina-companion/tests/LeviBridgeTest.cpp`](../levilamina-companion/tests/LeviBridgeTest.cpp): CTest `levi-companion-pipe` validating Protocol v2 handshake, `loader=levilamina` identity, and metric honesty.

## 2. Metric Honesty Policy

When native BDS/LeviLamina engine tick hooks are unavailable in the transport fixture or when the host mod has not bound a verified tick timing hook:

- `tps`, `mspt`, `tickUsage`, and unmeasured stage durations are emitted as JSON `null` (`N/A` in the Manager UI).
- The companion never injects `20.0` TPS or `0.0` MSPT placeholders.

## 3. Build & Verification

- **SDK-Free Transport Gate**: Built and tested independently via `cmake -S levilamina-companion -B build/levi-companion`.
  - **Local Clean MSVC (`build/levi-companion`)**: `1/1 levi-companion-pipe` passed (`8.77 s`).
  - **Windows CI ([`49457089716`](https://github.com/BuilderH7X/endstone-manager/actions/runs/49457089716), `companion` job [`152244717048`](https://github.com/BuilderH7X/endstone-manager/actions/runs/49457089716))**: `1/1 levi-companion-pipe` passed (`0.13 s`).
- **Full Mod DLL Target**: Gated on `-DLEVILAMINA_SDK_DIR=<path>` to keep repository builds self-contained when the LeviLamina SDK headers are not pre-installed.
