<div align="center">
  <img src="docs/showcase/brand-icon.webp" width="100" height="100" alt="Endstone Manager logo">
  <h1>Endstone Manager</h1>
  <strong>Simpler by design. Native speed inside.</strong>
  <p>A native C++20 / Qt 6 Widgets desktop manager for Minecraft Bedrock servers powered by Endstone and LeviLamina.</p>
  <p><a href="https://github.com/BuilderH7X/endstone-manager/releases">Download</a> · <a href="docs/getting-started.md">Quick Start</a> · <a href="#what-you-can-do">Features</a> · <a href="docs/compatibility.md">Compatibility</a> · <a href="https://github.com/BuilderH7X/endstone-manager/issues/new/choose">Report a bug</a></p>
</div>

[![Latest release](https://img.shields.io/github/v/release/BuilderH7X/endstone-manager)](https://github.com/BuilderH7X/endstone-manager/releases)
[![Windows CI](https://github.com/BuilderH7X/endstone-manager/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/BuilderH7X/endstone-manager/actions/workflows/windows.yml)
[![Linux CI](https://github.com/BuilderH7X/endstone-manager/actions/workflows/linux.yml/badge.svg?branch=main)](https://github.com/BuilderH7X/endstone-manager/actions/workflows/linux.yml)
[![Downloads](https://img.shields.io/github/downloads/BuilderH7X/endstone-manager/total)](https://github.com/BuilderH7X/endstone-manager/releases)
[![GitHub stars](https://img.shields.io/github/stars/BuilderH7X/endstone-manager)](https://github.com/BuilderH7X/endstone-manager/stargazers)
[![Apache 2.0 source code](https://img.shields.io/badge/source%20license-Apache%202.0-blue)](LICENSE)
![C++20](https://img.shields.io/badge/C%2B%2B-20-0B1117)
![Qt 6](https://img.shields.io/badge/UI-Qt%206-247D43)

![Endstone Manager v1.2.0 simplified workspace](docs/showcase/screenshots/simplicity-dashboard.png)

## Modernization Program (Stages 1–10) *(Branch: `codex/modernization-stage10-finalization`)*

Endstone Manager has completed its 10-stage native C++20 / Qt 6 Widgets modernization:

- **Design System & Motion:** Centralized semantic tokens, bundled SIL OFL fonts (`Inter`, `Manrope`, `Outfit`, `Noto Sans`, `Noto Sans Arabic`, `JetBrains Mono`), shared `AnimationEngine` / `MotionController` with reduced-motion support, and consistent Dark/Light theming.
- **Dashboard & Live Monitoring:** Interactive KPI cards, reconciled online player roster, TPS/MSPT/CPU/RAM graphs, Backup Readiness badge (mtime-cached, clickable to Worlds & Backups), and unified **Server Health Report** with sanitized JSON/Markdown export.
- **Fast Console & Navigation:** Lazy keyboard-first **Command Palette** (`Ctrl+K`), bounded LRU ANSI/Bedrock style cache in `ConsoleDelegate` (**-20.5%** paint/sizeHint vs Stage 8), and marker fast-paths in `parseLog` (**-12.0%**).
- **Compatibility Intelligence & Audio:** Static manifest/plugin/dependency/conflict scanner with 512-entry LRU manifest parse cache (**2.05×–2.37×** warm speedup) and typed, priority-aware application-wide sound effects. Static compatibility checks cannot guarantee live runtime gameplay behavior.
- **Clean Content Boundary:** Legacy Marketplace, LeviCatalogue, CurseForge, MCPEDL, and PlayFab providers remain removed; future contributors can extend via the provider-independent boundary documented in [docs/contributing/content-provider-integration.md](docs/contributing/content-provider-integration.md).

## Optional Backup Plugin: EndKeep v0.7.0

Endstone Manager's **Worlds & Backups → Backups** tab offers an optional recommendation and opt-in installer for **EndKeep v0.7.0**, an independent third-party Endstone plugin providing incremental active-world backups, scheduled recovery points, verification, and export.

- **Created and maintained by ReallocAll** — [Official Repository](https://github.com/ReallocAll/endkeep) · [v0.7.0 Release](https://github.com/ReallocAll/endkeep/releases/tag/v0.7.0)
- **License:** MIT License — Copyright (c) ReallocAll. EndKeep is not owned by, vendored into, or bundled with Endstone Manager.
- **Compatibility:** Endstone `>=0.11,<0.12`, server Python `>=3.12,<3.16`, Windows or Linux `x86_64` (Linux requires `glibc >= 2.34`).
- **Safety & Separation:** Installation is strictly opt-in, requires a stopped server, verifies downloaded wheels against both official `SHA256SUMS` and pinned SHA-256 digests, installs only into the server's dedicated Python interpreter, and rolls back newly installed failures. Keep EndKeep's repository separate from Endstone Manager's backup directory. EndKeep primarily backs up the active world; storage savings vary by server and temporary repository data applies. In v0.7.0, restore-on-restart is documented for native Endstone only, and config key `commands.confirm_delete` migrated to `commands.require_confirmation`.

## 1.3.1 — Quality of Life Update *(Current Public Stable)*

The patch separates keyboard focus from workspace selection, shows animated download progress and verifies packages in Settings → Updates, and adds a separate Companion for Endstone 0.11.18 / Bedrock 1.26.71.1. [Download v1.3.1](https://github.com/BuilderH7X/endstone-manager/releases/tag/v1.3.1) · [Release notes](docs/v1.3.1-release-notes.md) · [Validation results](docs/v1.3.1-validation.md)

## 1.3.0 — The Experience Update

> See [v1.3.0 Release Notes](docs/v1.3.0-release-notes.md), [Benchmarks](docs/v1.3.0-benchmarks.md), [Security Audit](docs/v1.3.0-security-audit.md), and [Compatibility Verification](docs/v1.3.0-compatibility-verification.md).

**Endstone Manager v1.3.0** adds instant glitch-free tab switching, asynchronous Content scanning, native MCPEDL/CurseForge/PlayFab Catalog V2 Marketplace integrations, a permanent **Settings → Updates** hub with safe rollback, bold **Inter** typography with 6 on-demand offline SIL OFL 1.1 fonts and local `.ttf`/`.otf` importing, a unified native motion engine, redesigned Dashboard & Performance Overview, explicit Windows Firewall UDP setup, lazy-loaded lean memory (`83.5 MiB` warm WS / `0.39%` single-core idle CPU), real BDS `1.26.70.3` 20-package add-on activation verification, and verified **100%–200% DPI** scaling.

## 1.2.0 — The Simplicity Update

**Endstone Manager v1.2.0** transforms the desktop workspace around **eight simplified destinations** (`Dashboard`, `Servers`, `Console`, `Players`, `Performance`, `Content`, `Configuration`, `Worlds & Backups`) with native C++20/Qt 6 performance optimizations, card-based Marketplace & content management, typed server configuration & Network Doctor, cross-platform Protocol v1/v2 Endstone companions (`Windows` Named Pipes & `Linux` `AF_UNIX`), reviewed Lip integration, and twelve synchronized languages. See the [v1.2.0 roadmap](docs/v1.2.0-roadmap.md), [final validation](docs/v1.2.0-final-validation.md), and [security audit](docs/v1.2.0-security-audit.md).

## Download and start

1. Download the Windows x64 installer/portable ZIP, Linux x86-64 tarball, or standalone companion bundles from [Releases](https://github.com/BuilderH7X/endstone-manager/releases) and verify `SHA256SUMS`.
2. Launch Endstone Manager and run the 8-step **Create Server Wizard** (**Quick Setup** or **Advanced Setup**) or import an existing server directory.
3. Run **Network Doctor** to inspect CGNAT, ports, firewall plans, NetherNet public IP fields, and DuckDNS updates.

[Installation and upgrades](docs/installation.md) · [Platform compatibility](docs/compatibility.md) · [Building from source](docs/building-from-source.md)

## What you can do

| Workspace | Capabilities |
| --- | --- |
| **Dashboard & Servers** | Quick status, join-address copy, offline empty-state onboarding, 8-step wizard, staged loader migration (`Endstone` / `LeviLamina` / `Vanilla BDS`) with SHA-256 receipts & rollback |
| **Content & Compatibility** | Local plugin/mod/add-on cards, static **Compatibility Intelligence Engine** (manifests, dependencies, conflicts, world refs, JSON/Markdown export), clean contributor extension boundary |
| **Configuration & Game Rules** | Searchable typed controls (`General`, `Gameplay`, `Network` + NetherNet, `Performance` presets, `Game Rules`, `Advanced` raw editor) without manual syntax editing |
| **Performance & Multicore** | Live `250 ms` TPS/MSPT, Server vs. Manager attribution tiles, Windows/Linux per-core CPU deltas, bounded Lag Incidents, zoomable CSV charts, Benchmark Center |
| **Console & Players** | `125,969 rows/s` zero-drop console burst, loader/player/gamerule `CommandSchema` autocomplete, confirmation-gated player admin & audit exports |
| **Worlds, Backups & Updates** | Active-world Endstone live LevelDB snapshot backups (LeviLamina live DB backup safely guarded off), schedules, restore verification, 9-category Unified Update Center |

| Native Marketplace cards | Visual Server Configuration |
| --- | --- |
| [![Marketplace cards](docs/showcase/screenshots/simplicity-marketplace.png)](docs/showcase/screenshots/simplicity-marketplace.png) | [![Configuration workspace](docs/showcase/screenshots/simplicity-configuration.png)](docs/showcase/screenshots/simplicity-configuration.png) |

| Cross-platform Multicore telemetry | Network Doctor diagnostics |
| --- | --- |
| [![Multicore telemetry](docs/showcase/screenshots/simplicity-multicore.png)](docs/showcase/screenshots/simplicity-multicore.png) | [![Network Doctor](docs/showcase/screenshots/simplicity-network-doctor.png)](docs/showcase/screenshots/simplicity-network-doctor.png) |

## Compatibility, optimization & security

- **Endstone Companion (Windows & Linux):** Verified for Endstone `0.11.17` / Bedrock `1.26.70.3` over Protocol v1/v2 HMAC-SHA-256 IPC (Windows SDDL Named Pipes and Linux `AF_UNIX` `0600` + `SO_PEERCRED` built with Clang `libc++`).
- **LeviLamina & Compatibility Research:** Native Windows `26.60.14` setup & reviewed Lip workflows (`LeviOptimize`, `LeviAntiCheat`, `LeviStone` Python-only disclaimer) plus native `levilamina-companion` transport (`LEVILAMINA_SDK_DIR` gated for full DLL). Unmodified third-party LeviLamina DLL execution inside Endstone stays **strictly disabled** ([compatibility bridge docs](docs/v1.2.0-phase8.md)).
- **Phase 10 Whole-App Optimization:** Local matched benchmarks reduced 3-server interactive working set from `59.1–59.8 MiB` to `54.0–54.3 MiB`, `1,000 ms` startup from `51 ms` to `45 ms`, and `250 ms` CPU from `3.5%` to `2.8%` while processing `65,000` console burst lines in `516 ms` (`0` drops).

## Documentation & license

- [v1.2.0 Roadmap](docs/v1.2.0-roadmap.md) · [Validation History](docs/v1.2.0-validation.md) · [Deferred Requirements Audit](docs/v1.2.0-deferred-requirements-audit.md) · [Known Limitations](docs/v1.2.0-known-limitations.md)
- [Getting Started](docs/getting-started.md) · [Contributing](CONTRIBUTING.md) · [Security Policy](SECURITY.md) · [Changelog](CHANGELOG.md)

Maintained by BuilderH7X and contributors. [Apache 2.0 source license](LICENSE) · [Third-party notices](THIRD-PARTY-NOTICES.txt) · [Brand terms](BRANDING.md)
