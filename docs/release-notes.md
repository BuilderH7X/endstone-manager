# Endstone Manager v1.4.0

**Endstone Manager v1.4.0** brings together the completed 10-stage native C++20 / Qt 6 Widgets modernization: a redesigned interface, unified animation and sound systems, faster content scanning and console rendering, a Server Health Report, a keyboard-first Command Palette, and an optional recommendation for the independent **EndKeep v0.7.0** backup plugin.

## Highlights

- **Cohesive Modern Interface:** Consistent semantic design tokens, Dark and Light themes, bundled SIL OFL fonts (bold **Inter** default, **JetBrains Mono** console, and **Noto Sans Arabic** RTL fallback), and unified native animations with reduced-motion support.
- **Redesigned Dashboard & Live Monitoring:** Interactive KPI cards, reconciled online player roster, TPS/MSPT/CPU/RAM graphs, a live **Backup Readiness** indicator, and a one-click **Server Health Report** with sanitized JSON/Markdown export.
- **Measurably Faster:** Up to **2.37× faster** repeat compatibility scans, **20.5% faster** console row layout and painting, and **21.2% faster** startup in matched local Release benchmarks.
- **Keyboard-First Navigation:** Press **`Ctrl+K`** to open the lazy-loaded **Command Palette** to jump to any workspace, switch servers, run lifecycle actions, toggle Dark/Light theme, or open the Health Report.
- **Compatibility Intelligence & Clean Extension Boundary:** Built-in static analysis for Bedrock manifests, Endstone plugins, dependencies, conflicts, and world references — alongside a clean contributor-ready extension boundary.
- **Optional EndKeep v0.7.0 Recommendation:** Discover and optionally install the independent **EndKeep v0.7.0** incremental world backup plugin from **Worlds & Backups → Backups**.

## Dashboard and Monitoring

- Live server status, uptime, CPU, RAM, TPS, MSPT, and online player KPIs with equality-guarded repaints to avoid unnecessary redraws.
- Reconciled online player counts and roster updates using consistent staleness checks and safe count clamping.
- **Backup Readiness** badge in the Dashboard hero (`Fresh`, `Aging`, `Stale`, `No backups`, `Verify failed`, or `Unavailable`) powered by a 30-second mtime-cached lookup. Clicking the badge jumps straight to **Worlds & Backups**.
- **Server Health Report** combining live telemetry, active alerts, compatibility status, and backup readiness into a 0–100 health score with prioritized remediation hints. All exported JSON and Markdown reports pass through hardened credential redaction (`password=`, `passwd=`, `secret=`, `token=`, `api_key=`, Bearer headers, and URL query tokens).

## Performance

Measured on the same Windows host (`AMD Ryzen 5 7600X`, `31.1 GB RAM`, MSVC v143, Qt 6.12.1 Release, `QT_QPA_PLATFORM=offscreen`) comparing Stage 8 (`b6beb8b`) to Stage 9/10:

| Workload | Stage 8 | v1.4.0 Baseline | Delta |
| --- | ---: | ---: | ---: |
| Compatibility scan — 10 packs (warm median) | 12.23 ms | **5.97 ms** | **-51.2% (2.05×)** |
| Compatibility scan — 50 packs (warm median) | 53.66 ms | **22.85 ms** | **-57.4% (2.35×)** |
| Compatibility scan — 150 packs (warm median) | 159.50 ms | **67.26 ms** | **-57.8% (2.37×)** |
| Console `parseLog` (10,000 mixed lines) | 42.13 ms | **37.08 ms** | **-12.0% (1.14×)** |
| Console `terminalText` (5,000 mixed lines) | 2.45 ms | **1.97 ms** | **-19.3% (1.24×)** |
| Console row `sizeHint` + `paint` (500 calls) | 62.48 ms | **49.65 ms** | **-20.5% (1.26×)** |
| Startup and initial window show | 184.33 ms | **145.31 ms** | **-21.2%** |
| Navigation (20 switches, max) | 57.41 ms | **52.04 ms** | **-9.4%** |

## User Experience

- **Application-Wide Animations & Controls:** Shared `AnimationEngine` and `MotionController` driving sidebar indicators, tab transitions, dialogs, hover/focus feedback, progress bars, and notification transitions while honoring reduced-motion preferences.
- **Typed Sound Effects System:** 10 sound categories and 53 typed events with preserved priority and severity routing (including Critical alert preemption), configurable cooldowns, muted/quiet hours, and graceful fallback when audio backends are unavailable.
- **Theme Consistency Fix:** Dark and Light theme changes now propagate cleanly into **Worlds & Backups → Backups** and **Scheduled tasks**.
- **Command Palette (`Ctrl+K`):** Zero startup cost (lazily initialized on first press), real-time token filtering, full keyboard navigation (`↑`/`↓`/`Enter`/`Esc`).

## Compatibility and Content

- **Static Compatibility Intelligence Engine:** Checks Bedrock pack manifests, Endstone plugin metadata, dependency graphs, duplicate UUID/ID conflicts, file overlaps, and world activation references with bounded archive limits and cancellation. Exports findings in JSON and Markdown and integrates with the Notification Center.
- **Removed Legacy Marketplace:** Legacy Marketplace, LeviCatalogue, CurseForge, MCPEDL, and PlayFab providers remain removed. A replacement Marketplace is **not** included in v1.4.0; future contributors can extend content sources cleanly through the documented provider-independent boundary (`docs/contributing/content-provider-integration.md`).
- **Important Note:** Static compatibility analysis checks manifests, versions, dependencies, and conflicts — it cannot guarantee runtime gameplay behavior without testing in a disposable world.

## Backup Improvements & Optional EndKeep v0.7.0

Endstone Manager's built-in backup creation, verification, retention, scheduling, and recovery workflows remain fully intact and independent.

In **Worlds & Backups → Backups**, v1.4.0 also adds an optional recommendation card for **EndKeep v0.7.0**, an independent third-party Endstone plugin for incremental active-world backups, scheduled recovery points, verification, and export:

- **EndKeep was created and is maintained by ReallocAll.**
- **Official Repository:** https://github.com/ReallocAll/endkeep
- **Official v0.7.0 Release:** https://github.com/ReallocAll/endkeep/releases/tag/v0.7.0
- **License:** MIT License — Copyright (c) ReallocAll (independent third-party plugin; EndKeep is not owned by, vendored into, or bundled with Endstone Manager).
- **Compatibility:** Endstone `>=0.11,<0.12`, server Python `>=3.12,<3.16`, Windows or Linux `x86_64` (Linux requires `glibc >= 2.34`).
- **Safety Guarantees:** Strictly opt-in, refuses installation while the server is running, installs only into the server's dedicated Python interpreter (never silently falling back to system Python), verifies official HTTPS wheels against both live `SHA256SUMS` and pinned SHA-256 digests, rolls back failed fresh installs without uninstalling prior working versions on failed upgrades, and keeps EndKeep's repository separate from Endstone Manager's backup directory.
- **Notes:** EndKeep primarily backs up the active world; server settings and plugins may need separate coverage. Storage savings vary by server and temporary repository data applies. In v0.7.0, restore-on-restart is documented for native Endstone only (not LeviStone), and config key `commands.confirm_delete` migrated to `commands.require_confirmation`.

## Supported Platforms

- **Windows x64** — Setup installer (`EndstoneManager-1.4.0-Windows-x64-Setup.exe`) and portable ZIP (`EndstoneManager-1.4.0-Windows-x64-Portable.zip`).
- **Linux x86-64** — Portable tarball (`EndstoneManager-1.4.0-Linux-x86_64.tar.gz`) with desktop launcher script.
- **Bundled Companions:** Endstone `0.11.17` and `0.11.18` companion bridges are **already included** inside the standard Windows installer, Windows portable ZIP, and Linux tarball — no separate bridge download is needed.

Verify all downloaded files against `SHA256SUMS`.

## Known Limitations

- **EndKeep Live Runtime:** EndKeep v0.7.0 compatibility checks, URL/SHA-256 validation, repository separation, and install/rollback flows were verified via automated tests and mocked command runners — live `/backup help`, `/backup status`, incremental backup creation, export, and restore inside a running Endstone `0.11.x` server were **not** exercised in this release cycle.
- **Offscreen Testing Scope:** Automated UI benchmarks and screenshots ran under `QT_QPA_PLATFORM=offscreen`. Physical audio hardware output playback and live GPU/DWM compositor frame times were not measured by CI.
- **LeviLamina Support:** Full LeviLamina compatibility management and unmodified third-party LeviLamina DLL execution inside Endstone remain disabled and are planned for a future update.
- **No Built-In Marketplace:** Legacy Marketplace providers were intentionally removed in Stage 8; no replacement Marketplace is shipped in v1.4.0.
