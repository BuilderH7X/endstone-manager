# Endstone Manager v1.8.0

**Endstone Manager v1.8.0** delivers an **all-new RK4 spring-physics animation and transition system**, fixes **companion connection exhaustion & `"Bridge DLL Installed (Offline)"`** with automatic companion install and activation on server start, fixes **plugins that could not be disabled or deleted**, fixes **BDS and Endstone in-app updating**, **overhauls the Backups tab**, fixes **EndKeep installation with consistent `"Already Installed"` states everywhere**, updates the **Companion to `0.8.0`**, and integrates **Endstone Optimizer `v1.1.0`**.

## Highlights

- **All-New Animations & Transitions:**
  - Added a velocity-preserving RK4 damped spring physics solver (`AnimationEngine::animateSpring`, `choreographedEntrance`, and `animateCounter`) with zero idle CPU once settled.
  - Added three selectable page transitions under **Settings → Motion & Effects**: **`Depth Parallax`** (default), **`Fluid Curtain`**, and **`Spatial Slide`**.
  - Added four spring feel presets: **`Crisp`**, **`Fluid`**, **`Playful`**, and **`Instant`**.
  - Upgraded `SectionTabs` active pill tracking to elastic spring physics with subtle mid-flight stretch.
- **Companion Auto-Install, Auto-Connect & Bridge Status Fixes:**
  - Automatically installs the matching bundled Companion DLL inside `ServerProcess::start()` when missing.
  - Increases initial startup retry grace (`24` initial / `8` reconnect attempts) and resets retry exhaustion immediately when the server reports `Online`.
  - Fixes the double-period `..` warning banner typo on the Dashboard.
  - Replaces the misleading `"Bridge DLL Installed (Offline)"` label with accurate live states (`Companion Connected`, `Companion Connecting…`, `Companion Offline (Click Retry)`, `Bridge DLL Ready (Server Offline)`).
- **Plugin Disable & Delete Fixes:**
  - Journal-removes stale destination collisions when re-disabling or re-enabling plugins.
  - Fixes subdirectory key normalization and clears Windows read-only attributes before moves/deletes.
  - Adds Python pip-uninstall fallback for runtime-only plugins and clear file-lock guidance when a server is running.
- **Real BDS & Endstone Runtime Updating:**
  - Replaces the empty artifact placeholder in the Updates dialog with real `stageAndApplyRuntimeUpdate()` execution: stops the server, creates & verifies a backup, upgrades Endstone in the server's dedicated Python venv (`pip`/`uv`), downloads and SHA-256-verifies official Microsoft BDS archives while strictly preserving `worlds/`, `plugins/`, and configs, syncs the Companion DLL, and optionally starts and verifies the server.
- **Backups Tab Overhaul:**
  - Redesigned the Backups tab with a modern Hero Banner card, live integrity status badge, primary **Create Backup** CTA, 4-tile animated stat grid (`Total Backups`, `Stored Data`, `Latest Backup`, `Integrity Verified`), smooth progress card, styled history table with search, and integrated `EndKeepCard`.
- **EndKeep Fix & Consistent `"Already Installed"` States:**
  - Broadened `resolveServerPython()` detection (including `Scripts/`/`bin/` parent venv layouts), added case-insensitive HTTPS validation, `User-Agent` header, and `ensurepip`/`uv` fallback in `EndKeepService`.
  - Displays disabled **`Already Installed`** buttons consistently across EndKeep, Companion, Optimizer, Updates, and Add-on Portals.
- **Companion `0.8.0` & Endstone Optimizer `v1.1.0`:**
  - Bumped Companion to `0.8.0` (`0.11.17` / `0.11.18` dual-SDK support).
  - Updated Endstone Optimizer integration to the newly published **`v1.1.0`** release (with verified Windows & Linux SHA-256 digests and support for both Endstone `0.11.17` and `0.11.18`).

## Supported Platforms

- **Windows x64** — Setup installer (`EndstoneManager-1.8.0-Windows-x64-Setup.exe`) and portable ZIP (`EndstoneManager-1.8.0-Windows-x64-Portable.zip`).
- **Linux x86-64** — Portable tarball (`EndstoneManager-1.8.0-Linux-x86_64.tar.gz`) with desktop launcher script.
- **Bundled Companions:** Endstone `0.11.17` and `0.11.18` companion bridges (`0.8.0`) are included inside all official packages.

Verify all downloaded files against `SHA256SUMS`.
