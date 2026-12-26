# Endstone Manager v1.9.0

**Endstone Manager v1.9.0** delivers **full Endstone Optimizer v1.2.0 integration**, a **simplified 7-tab Optimizer Center**, a **redesigned clutter-free Notifications panel** with **Remove recent + Undo**, **smooth transitions and progressive disclosure**, and a **completely remade 48 kHz sound-effect library** with major playback reliability fixes.

For the full plain-language breakdown of every improvement, see [docs/v1.9.0-public-improvements.md](https://github.com/BuilderH7X/endstone-manager/blob/main/docs/v1.9.0-public-improvements.md).

## What Is New
- **Endstone Optimizer v1.2.0 Integration:** Pinned directly to the official published `v1.2.0` Windows and Linux release archives with verified SHA-256 digests and live mutual HMAC-SHA256 local IPC (`eo-manager-ipc/v1`).
- **Simplified 7-Tab Optimizer Center:** Streamlined the 10 technical sections into **Overview**, **Add-on Performance**, **Server Workload**, **Optimization**, **World Preparation**, **Diagnostics & Reports**, and **Advanced Settings** — keeping 100% of controls accessible.
- **Beginner-Friendly Overview & Progressive Disclosure:** Clear **Server Optimization Health** badge, 8 plain-language summary cards (never showing fake `0` for unavailable data), helpful tooltips (e.g. `p95`), capability explanations, and collapsible JSON/advanced sections.
- **Redesigned Notifications Panel:** Calm layout, 5-pill filter bar (`All`, `Unread`, `Active`, `Important`, `Resolved`), click-to-read cards with compact `×` dismiss, **Remove recent** button that deletes only the newest visible notification, and a 7-second inline **Undo** bar.
- **Remade 48 kHz Sound-Effect Library:** 58 brand-new, original procedural 48 kHz PCM sounds with warm, soft, tactile cues (including dedicated World Preparation and Update Available sounds).
- **Audio Reliability & Quick Settings:** Fixed the schema v3 bug that silenced core UI/navigation/dialog sounds, restored debounced interaction hooks, moved `QMediaDevices` init to the main thread with a 2-voice pool and 15 preloaded cues, and added quick grouped audio toggles.

## What Is Better
- **Post-Reconnect IPC UI Fix:** Reconnecting IPC immediately clears cached offline banners and refreshes `Add-ons`, `Workload`, `Autotuning`, and `Diagnostics` with live post-reconnect data.
- **World Preparation Polish:** Animated progress bar, plain-language pause reasons, live ticking-areas table, start/pause/completion sound cues, and thank-you attribution to **ozz (`ozorical`)** for Chunkize (MIT License).
- **Smooth Motion:** Tab fade transitions, collapsible technical sections, animated card/Undo entrances, and reduced-motion support via `AnimationEngine`.

## Honest Limitations
- **Gate A (`bedrock_engine_multithreading`):** Remains **`Unsupported`**. The internal `WorkerPool` handles Optimizer background work only — not proprietary BDS engine multithreading.
- **Gate B (`durable_generation_verified`):** Remains **`OPEN` (`null`)**. BDS does not expose proof of durable LevelDB chunk flushes.

## Tested Runtimes
- **Endstone `0.11.17` / BDS `1.26.70.3`** and **Endstone `0.11.18` / BDS `1.26.71.1`** (Windows x64 & Linux x86-64).

## Downloads & Upgrade Instructions
- **Windows x64:** Run `EndstoneManager-1.9.0-Windows-x64-Setup.exe` (upgrades cleanly from `v1.8.0` while preserving servers and worlds) or extract `EndstoneManager-1.9.0-Windows-x64-Portable.zip`.
- **Linux x86-64:** Extract `EndstoneManager-1.9.0-Linux-x86_64.tar.gz` and launch with `./launch.sh`.
- Verify downloads using the attached `SHA256SUMS` file.

## Attribution & License
- **Endstone Manager** is licensed under the **Apache License 2.0** (`LICENSE`).
- World Preparation in Endstone Optimizer includes portions derived from **Chunkize v2.0.0** (MIT License, Copyright (c) 2026 ozz). Special thanks to **ozz (`ozorical`)** for providing Chunkize free for everyone!
