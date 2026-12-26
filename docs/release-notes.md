# Endstone Manager v1.9.2

**Endstone Manager v1.9.2** dramatically speeds up **World Preparation (Chunkize-derived pregeneration)** and pins **Endstone Optimizer v1.2.1**.

For full version history, see [CHANGELOG.md](https://github.com/BuilderH7X/endstone-manager/blob/main/CHANGELOG.md).

## What Is Faster & Better
- **Up to 10×–30× Faster World Preparation:** Replaced the overly conservative old defaults (`4×4` cells, `2` slots, `2 s` forced settle per cell) with a clean **Speed** preset menu:
  - **Balanced (Recommended):** `8×8` cells (64 chunks/cell), `8` concurrent slots, `0 s` settle, `4,096 MiB` disk budget *(new default)*.
  - **Fast / Maintenance (Max Speed):** `10×10` cells (100 chunks/cell — BDS max), `10` concurrent slots, `0 s` settle.
  - **Gentle (Low Impact):** `6×6` cells, `4` slots, `1 s` settle.
  - **Custom:** Automatically selected when you adjust any Advanced spinbox.
- **Live Speed & ETA:** The progress bar and status line now show live **`chunks/s`** and estimated time remaining (**`ETA`**) while pregenerating.
- **Endstone Optimizer v1.2.1:** Pinned the newly published `v1.2.1` Windows and Linux archives with verified SHA-256 digests. Optimizer's WorldPrep scheduler now ticks every **5 ticks (250 ms)** instead of every 20 ticks (1.0 s) and caches heavy 1 s telemetry while keeping `ChunkLoadEvent` tracking in real time.
- **Label Fix:** Fixed `active ticking areas _recovery` → `active ticking areas & recovery` in the World Preparation panel.

> **Tip for large jobs:** A 500-chunk radius covers ~791,000 chunks and can take 6–35 GB on disk. Increase **Disk MiB** under *Advanced details* (for example `32768` or `65536`) before starting a very large radius.

## Downloads & Upgrade Instructions
- **Windows x64:** Run `EndstoneManager-1.9.2-Windows-x64-Setup.exe` (upgrades cleanly from `v1.9.1` while preserving your servers and worlds) or extract `EndstoneManager-1.9.2-Windows-x64-Portable.zip`.
- **Linux x86-64:** Extract `EndstoneManager-1.9.2-Linux-x86_64.tar.gz` and launch with `./launch.sh`.
- Verify downloads using the attached `SHA256SUMS` file.

## Attribution & License
- **Endstone Manager** is licensed under the **Apache License 2.0** (`LICENSE`).
- World Preparation in Endstone Optimizer includes portions derived from **Chunkize v2.0.0** (MIT License, Copyright (c) 2026 ozz). Special thanks to **ozz (`ozorical`)** for providing Chunkize free for everyone!
