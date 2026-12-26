# Endstone Manager v1.10.0 — More Simpler, More Better!

**Endstone Manager v1.10.0** focuses on making every workspace calmer, simpler, cleaner, and more reliable.

For full version history, see [CHANGELOG.md](https://github.com/BuilderH7X/endstone-manager/blob/main/CHANGELOG.md).

## Visual & Design Refresh
- **Poppins Default Font:** Bundled **Poppins Regular & Bold** (SIL OFL 1.1) as the new default application font (all previous bundled fonts remain selectable under *Settings → Typography*).
- **Animated Checkmark Boxes:** Checkboxes now smoothly animate a crisp checkmark stroke instead of only showing a solid filled square.
- **Slider Glow Fix:** Clamped the slider thumb glow cleanly inside its track bounds so it never overlaps nearby controls.
- **Dashboard CPU Card Fix:** Removed the stray green line above healthy KPI cards and matched the CPU progress bar color to its green/amber/red status tone.
- **Notification Center Close Animation:** Tuned the panel's slide+fade closing animation so it glides smoothly out.

## Simpler Workspaces & Fewer Buttons
- **Dashboard:** Removed the duplicate small **Online Players** KPI card (players already have their dedicated card on the right).
- **Worlds:** Simplified the action bar to 5 clean buttons: **World Options**, **Manage World Pack**, **Use Backup**, **Export World**, and **More Actions…**.
- **Backups & Recovery:** Streamlined Backups actions into **Restore / Verify…** + **More ▾**, showed actual stored backups directly inside the **Recovery** tab, and detected/labeled **EndKeep** backups (`Made with EndKeep`).
- **Scheduler:** Replaced the crowded button row with **Create task**, **Edit**, **Run now**, and **More ▾**.
- **Performance & Configuration:** Removed the **Benchmarks** tab and merged Configuration's performance settings into a simplified **Server Tuning** tab inside **Performance**.
- **Optimizer Center & Settings:** Tucked secondary actions into compact **More ▾** menus and removed redundant shortcut buttons inside **Settings → General**.

## Content, Companion, Updates & Network Doctor
- **Network Doctor:** Replaced DuckDNS and removed DuckDNS auth tokens in favor of a simple **Domain Name** field.
- **Companion Card in Content:** Added **Turn On/Off**, **Settings…**, and **Retry** directly on the Manager Companion card in **Content → Plugins & Mods**.
- **GitHub Mod Icons:** Plugin and mod cards now load smooth rounded GitHub avatars when a repository source is known (falling back cleanly offline).
- **Updates Tab Fixes:** Fixed **Endstone Optimizer** showing twice, stopped checking add-ons for updates, and added GitHub release update checks for installed mods/plugins including **EndWeave** and **EndKeep**.
- **IPC & Telemetry Stability:** Increased Companion & Optimizer IPC timeouts (`30 s`) and reconnect tolerance (`30` retries) so busy BDS saves, backups, or pregeneration no longer drop healthy connections.

## Downloads & Upgrade Instructions
- **Windows x64:** Run `EndstoneManager-1.10.0-Windows-x64-Setup.exe` (upgrades cleanly from `v1.9.2` while preserving servers and worlds) or extract `EndstoneManager-1.10.0-Windows-x64-Portable.zip`.
- **Linux x86-64:** Extract `EndstoneManager-1.10.0-Linux-x86_64.tar.gz` and launch with `./launch.sh`.
- Verify downloads using the attached `SHA256SUMS` file.

## Attribution & License
- **Endstone Manager** is licensed under the **Apache License 2.0** (`LICENSE`).
- Bundled fonts (including **Poppins**) are licensed under the **SIL Open Font License 1.1** (`resources/fonts/ATTRIBUTION.md`).
- World Preparation in Endstone Optimizer includes portions derived from **Chunkize v2.0.0** (MIT License, Copyright (c) 2026 ozz). Special thanks to **ozz (`ozorical`)** for providing Chunkize free for everyone!
