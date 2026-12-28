<div align="center">
  <img src="docs/showcase/brand-icon.webp" width="112" height="112" alt="Endstone Manager Purple Core logo">
  <h1>Endstone Manager</h1>
  <h3>v2.0.0 — Ender Dragon Redesign</h3>
  <strong>Simpler by design. Native speed inside.</strong>
  <p>A native C++20 / Qt 6 Widgets desktop control center for Minecraft Bedrock servers powered by Endstone and LeviLamina — completely reimagined with a modern obsidian &amp; Endstone Purple interface.</p>
  <p>
    <a href="https://github.com/BuilderH7X/endstone-manager/releases">Download</a> ·
    <a href="docs/getting-started.md">Quick Start</a> ·
    <a href="#whats-new-in-v200--ender-dragon-redesign">What's New</a> ·
    <a href="#features">Features</a> ·
    <a href="docs/compatibility.md">Compatibility</a> ·
    <a href="https://github.com/BuilderH7X/endstone-manager/issues/new/choose">Report a bug</a>
  </p>
</div>

<p align="center">
  <a href="https://github.com/BuilderH7X/endstone-manager/releases"><img src="https://img.shields.io/github/v/release/BuilderH7X/endstone-manager?color=9D4EDD&labelColor=181D31" alt="Latest release"></a>
  <a href="https://github.com/BuilderH7X/endstone-manager/actions/workflows/windows.yml"><img src="https://img.shields.io/github/actions/workflow/status/BuilderH7X/endstone-manager/windows.yml?branch=main&label=Windows%20build&color=7B2CBF&labelColor=181D31" alt="Windows CI"></a>
  <a href="https://github.com/BuilderH7X/endstone-manager/actions/workflows/linux.yml"><img src="https://img.shields.io/github/actions/workflow/status/BuilderH7X/endstone-manager/linux.yml?branch=main&label=Linux%20build&color=7B2CBF&labelColor=181D31" alt="Linux CI"></a>
  <a href="https://github.com/BuilderH7X/endstone-manager/releases"><img src="https://img.shields.io/github/downloads/BuilderH7X/endstone-manager/total?color=9D4EDD&labelColor=181D31" alt="Downloads"></a>
  <a href="https://github.com/BuilderH7X/endstone-manager/stargazers"><img src="https://img.shields.io/github/stars/BuilderH7X/endstone-manager?color=B56BF0&labelColor=181D31" alt="GitHub stars"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/source%20license-Apache%202.0-7B2CBF?labelColor=181D31" alt="Apache 2.0 source license"></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-9D4EDD?labelColor=181D31" alt="C++20">
  <img src="https://img.shields.io/badge/UI-Qt%206-9D4EDD?labelColor=181D31" alt="Qt 6">
</p>

![Endstone Manager v2.0.0 Ender Dragon Redesign Dashboard](docs/showcase/screenshots/ender-dragon-dashboard.png)

---

## What's New in v2.0.0 — Ender Dragon Redesign

Endstone Manager **v2.0.0** is a complete visual and workflow overhaul built around speed, clarity, and unmistakable **Endstone Purple** craftsmanship:

- **Purple-Core Identity & Obsidian Glass UI:** New Endstone Purple (`#9D4EDD`) core emblem, lifted obsidian-navy surfaces, inset neon glow halos on cards, buttons, and charts, full **Light / White Theme** support, and custom vertical amethyst voxel cave sidebar artwork.
- **Redesigned Dashboard Control Center:** Two-column high-density operations layout with a hero server bar (`START` / `STOP` / `RESTART` / `FORCE STOP` + quick command input), 6 uniform KPI cards with live rings & sparklines, glowing **Performance & History** graphs with segmented pill selectors, live **Health & Alerts**, **Players** roster with uptime & persistent avatars, **Recent Activity** badges, and **Quick Actions & Tools** — all responsive across resolutions.
- **Persistent Random Player Avatars:** 17 bundled Minecraft face icons rendered inside smooth rounded purple-outlined placeholder boxes. Each player receives a random face once and keeps it permanently across rejoins and restarts.
- **Overhauled Players & Servers Views:** Live Companion player counts in **Servers** with BDS 1-active-server lock awareness; **Players** table upgraded with **`Player`**, **`Role`**, **`XUID`**, **`Ping`**, **`Coordinates`**, live **`Dimensions`** KPI, and quick moderation actions.
- **Consolidated Performance & Optimizer Center:** Single-pane Performance Overview with animated per-core CPU load bars, glowing live graphs without hover flicker, one-click **Optimize Server** modal with in-game styled chat broadcast (`tellraw @a`), **Server Tuning** with **Restart Now / Save for Next Start / Cancel**, and **Add-on Performance** filtered strictly to custom Bedrock add-ons.
- **Polished Notifications, Search & Motion:** Native Windows `windowOpacity` fade-in/out for **`Ctrl+K` Command Palette**, uncluttered **Notification Center** with **Remove recent (15m)** + Undo batch restore, and rock-solid flicker-free `ContentCard` forms in **Server Config** and **Server Tuning**.

---

| Servers | Players |
| --- | --- |
| [![Ender Dragon Redesign Servers](docs/showcase/screenshots/ender-dragon-servers.png)](docs/showcase/screenshots/ender-dragon-servers.png) | [![Ender Dragon Redesign Players](docs/showcase/screenshots/ender-dragon-players.png)](docs/showcase/screenshots/ender-dragon-players.png) |

| Performance & Live Cores | Server Config |
| --- | --- |
| [![Ender Dragon Redesign Performance](docs/showcase/screenshots/ender-dragon-performance.png)](docs/showcase/screenshots/ender-dragon-performance.png) | [![Ender Dragon Redesign Server Config](docs/showcase/screenshots/ender-dragon-config.png)](docs/showcase/screenshots/ender-dragon-config.png) |

---

## Download and Start

1. Download the latest Windows x64 installer/portable ZIP, Linux x86-64 tarball, or companion bundle from [Releases](https://github.com/BuilderH7X/endstone-manager/releases) and verify `SHA256SUMS`.
2. Launch Endstone Manager and run the **Create Server Wizard** or import an existing Endstone / LeviLamina server directory.
3. Run **Network Doctor** to inspect CGNAT, ports, firewall plans, and domain configuration.

[Installation and upgrades](docs/installation.md) · [Platform compatibility](docs/compatibility.md) · [Building from source](docs/building-from-source.md)

---

## Features

| Workspace | Capabilities |
| --- | --- |
| **Dashboard & Servers** | Hero controls, quick commands, 6 glowing KPI cards, live health & alerts, BDS 1-active-server lock banner, live Companion player counts, staged loader migration with SHA-256 receipts |
| **Players** | Live `Player`, `Role`, `XUID`, `Ping`, `Coordinates`, live `Dimensions` KPI, 17 persistent random purple-framed Minecraft face avatars, allowlist/ban/op/announce controls & audit export |
| **Live Console** | High-throughput zero-drop console rendering, loader/player/gamerule `CommandSchema` autocomplete, instant search & export |
| **Performance & Optimizer** | Glowing TPS/MSPT/CPU/RAM/I/O graphs, animated per-core CPU utilization, custom Bedrock add-on profiling, World Preparation, Server Tuning presets with restart prompt |
| **Plugins & Add-ons** | Local plugin/mod/add-on cards, static **Compatibility Intelligence Engine**, MCPEDL & CurseForge Bedrock portals, transactional imports with provenance |
| **Server Config** | Searchable typed controls (`General`, `Gameplay`, `Network`, `Game Rules`, `Advanced` raw editor) with flicker-free cards and dirty-state tracking |
| **World & Backups** | Active-world Endstone live LevelDB snapshots, optional **EndKeep v0.7.0** integration, schedules, restore verification & export |
| **Settings & Updates** | Simplified **General**, **Appearance** (Dark/Light, accents, typography, bundled fonts), **Notifications**, **Sound**, **Motion**, and unified **Updates** hub |

---

## Optional Backup Plugin: EndKeep v0.7.0

Endstone Manager's **World & Backups** tab offers an optional recommendation and opt-in installer for **EndKeep v0.7.0**, created and maintained by **ReallocAll** ([Official Repository](https://github.com/ReallocAll/endkeep) · [MIT License](https://github.com/ReallocAll/endkeep/releases/tag/v0.7.0)). Installation is strictly opt-in, verifies SHA-256 digests, and keeps EndKeep's repository separate from Manager backups.

> 💜 **Thank you, ReallocAll!** Special thanks for creating, maintaining, and sharing **EndKeep** free and open-source with the Endstone server community — it makes safe, incremental live-world backups effortless for everyone.

---

## Compatibility & Security

- **Runtime Support:** Verified on **Endstone `0.11.18` / Bedrock Dedicated Server `1.26.71.1`** (and `0.11.17` / `1.26.70.3`) with bundled Protocol v1/v2 HMAC-SHA-256 Companion IPC (Windows Named Pipes & Linux `AF_UNIX` `0600` + `SO_PEERCRED`).
- **Endstone Optimizer Integration:** Live monitoring, hardware-aware autotuning, add-on profiling, and World Preparation powered by **Endstone Optimizer `v1.2.1`**.
- **Security:** Strictly local IPC, SHA-256 verified downloads and companion DLLs, explicit confirmation gates for destructive server/player actions, and zero telemetry collection.

---

## Release History

- **v2.0.0 — Ender Dragon Redesign** — Complete purple-core UI/UX overhaul, glowing charts, persistent player avatars, responsive Dashboard, streamlined Performance & Notifications. [Releases](https://github.com/BuilderH7X/endstone-manager/releases)
- **v1.9.3 — More Simpler, More Better!** — Simplified Settings, Backups, Scheduler, Optimizer Center, Poppins default typography, and Endweave/Companion reliability improvements.
- **v1.8.0** — RK4 spring-physics motion engine, Backups overhaul, Companion auto-connect, and Optimizer v1.1.0 integration.
- **v1.6.0** — Fluent Motion tokens, 25 click-safe VFX, startup update checker, and auto-trusted bundled Companions.
- **v1.5.0** — Community Add-On Portals (MCPEDL & CurseForge Bedrock).
- **v1.4.0** — 10-stage native C++20/Qt 6 modernization release & optional EndKeep v0.7.0 integration.
- **v1.3.x / v1.2.0** — Experience & Simplicity foundational releases.

Full history in [CHANGELOG.md](CHANGELOG.md).

---

## Documentation & License

- [Getting Started](docs/getting-started.md) · [Compatibility](docs/compatibility.md) · [Building from Source](docs/building-from-source.md) · [Known Limitations](docs/v1.2.0-known-limitations.md)
- [Contributing](CONTRIBUTING.md) · [Security Policy](SECURITY.md) · [Changelog](CHANGELOG.md)

Maintained by **BuilderH7X** and contributors. [Apache 2.0 source license](LICENSE) · [Third-party notices](THIRD-PARTY-NOTICES.txt) · [Brand terms](BRANDING.md)
