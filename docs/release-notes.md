# Endstone Manager v2.0.0 — Ender Dragon Redesign

**Endstone Manager v2.0.0** introduces the **Ender Dragon Redesign**: a refreshed **Endstone Purple** visual identity, responsive high-density server workspaces, persistent Minecraft player avatars, glowing live telemetry, and smoother everyday workflows across Windows and Linux.

For full version history, see [CHANGELOG.md](https://github.com/BuilderH7X/endstone-manager/blob/main/CHANGELOG.md).

## Visual Identity & Branding
- **Endstone Purple Core Emblem:** Refreshed the 3D C-cube app icon across all desktop, tray, and web assets with the new **Endstone Purple (`#9D4EDD`)** core.
- **Amethyst Voxel Cave Sidebar:** Added custom voxel cave sidebar artwork with crisp `v2.0.0 - Ender Dragon Redesign` branding and no cluttered user-account footer.
- **Revamped README & Live Screenshots:** Updated the repository homepage with live in-app screenshots captured against a running Bedrock server and recolored all 8 repository badges to match the Endstone Purple theme.

## Redesigned Workspaces & Live Telemetry
- **Responsive Dashboard:** Uniform KPI cards with multi-layer inset neon glow halos, fixed `TPS & MSPT` label rendering, live recent activity badges, responsive multi-resolution layout breakpoints, and clean **White / Light Theme** rendering without stray dark spots.
- **17 Persistent Random Player Face Avatars:** Every player is assigned one of 17 bundled Minecraft face icons stored persistently in settings, displayed cleanly inside smooth rounded purple-outlined frames across both **Players** and **Dashboard**.
- **Overhauled Players & Live Servers:** Updated the **Players** table columns (`Player`, `Role`, `XUID`, `Ping`, `Coordinates`) with a live `Dimensions` KPI, and connected **Servers** cards directly to live Companion and Bedrock query player counts.
- **Glowing, Flicker-Free Performance:** Upgraded live graphs with multi-layer neon glow strokes and flicker-free tooltips, added animated logical core utilization bars, and eliminated card hover flicker across **Server Config** and **Server Tuning**.
- **Optimize Server & Server Tuning Workflows:** Clicking **Optimize Server** shows a preview dialog and broadcasts a styled in-game `tellraw @a` notice when proceeding. Saving **Server Tuning** presents a 3-option prompt (**Restart Now**, **Save for Next Start**, or **Cancel**).
- **Custom Add-ons Filtering:** **Add-on Performance** now filters strictly to custom installed Bedrock add-ons, excluding built-in vanilla/chemistry packs and internal plugins/mods.

## Shell, Notifications & Quality of Life
- **Notification Center Layout & Undo:** Widened and reorganized the panel to eliminate overlapping controls and updated **Remove recent (15m)** to clear notifications from the last 15 minutes with batch **Undo**.
- **Command Palette (`Ctrl+K`) Transitions:** Switched to native window-opacity fade-in and fade-out animations on Windows.
- **Full Title-Bar Dragging:** Dragging anywhere across the top title bar now moves the frameless window smoothly across monitors, with double-click maximize support.

## Separate Plugin Note — Endstone Optimizer v1.2.1
- **Endstone Optimizer v1.2.1** Linux x86-64 was separately recompiled on Ubuntu 20.04 for **`GLIBC 2.31` compatibility** (`GLIBC_2.30` max symbol requirement) and verified with standalone `/eo` commands outside Manager. See the [Endstone Optimizer releases](https://github.com/BuilderH7X/endstone-optimizer/releases) page for details.

## Downloads & Upgrade Instructions
- **Windows x64:** Run `EndstoneManager-2.0.0-Windows-x64-Setup.exe` (upgrades cleanly from `v1.9.3` while preserving servers and worlds) or extract `EndstoneManager-2.0.0-Windows-x64-Portable.zip`.
- **Linux x86-64:** Extract `EndstoneManager-2.0.0-Linux-x86_64.tar.gz` and launch with `./launch.sh`.
- Verify downloads using the attached `SHA256SUMS` file.

## Attribution, Thank-You & License
- **Endstone Manager** is licensed under the **Apache License 2.0** (`LICENSE`).
- Special thank-you to **ReallocAll** for creating and maintaining **EndKeep v0.7.0** (MIT License) — optional opt-in backup plugin integration supported in **World & Backups**.
- World Preparation in **Endstone Optimizer** includes portions derived from **Chunkize** (MIT License, Copyright (c) 2026 ozz). Special thanks to **ozz (`ozorical`)** for providing Chunkize free for everyone!
- Bundled fonts (including **Poppins** and **JetBrains Mono**) are licensed under the **SIL Open Font License 1.1** (`resources/fonts/ATTRIBUTION.md`).
