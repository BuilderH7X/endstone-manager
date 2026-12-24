# Stage 9 — Before vs. After Benchmark Results

All measurements were collected on the exact same host (AMD Ryzen 5 7600X 6C/12T, 31.1 GB RAM, Windows 11 Pro 10.0.26300, MSVC v143, Qt 6.12.1 Release, `QT_QPA_PLATFORM=offscreen`).

Raw evidence files:
- Stage 8 baseline: `runs/modernization-stage9/baseline-stage8.json` (`2026-12-24T15:42:26Z`)
- Stage 9 final run: `runs/modernization-stage9/results-stage9.json` (`2026-12-24T15:58:47Z`)

## 1. B1 — Compatibility Engine Scaling (`scanServerBlocking`)

| Corpus | Metric | Stage 8 (ms) | Stage 9 (ms) | Delta | Speedup | Parity (items / issues) |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| 10 packs | Cold scan | 16.16 | 16.88 | +4.5% | 0.96× | 10 / 1 (exact) |
| 10 packs | **Warm median** | **12.23** | **5.97** | **-51.2%** | **2.05×** | 10 / 1 (exact) |
| 10 packs | Warm p95 | 12.62 | 7.65 | -39.4% | 1.65× | — |
| 50 packs | Cold scan | 55.01 | 58.02 | +5.5% | 0.95× | 50 / 13 (exact) |
| 50 packs | **Warm median** | **53.66** | **22.85** | **-57.4%** | **2.35×** | 50 / 13 (exact) |
| 50 packs | Warm p95 | 59.32 | 23.45 | -60.5% | 2.53× | — |
| 150 packs | Cold scan | 160.58 | 168.29 | +4.8% | 0.95× | 150 / 43 (exact) |
| 150 packs | **Warm median** | **159.50** | **67.26** | **-57.8%** | **2.37×** | 150 / 43 (exact) |
| 150 packs | Warm p95 | 165.44 | 69.01 | -58.3% | 2.40× | — |

> Cold scans reflect first-time filesystem read + hash index construction + cache population; warm repeat scans benefit directly from the 512-entry LRU manifest parse cache and $O(1)$ hash indexes. File-modification cache invalidation is verified automatically by `phase32-modernization-stage9`.

## 2. B2 — Console Parsing & Rendering

| Metric | Stage 8 (ms) | Stage 9 (ms) | Delta | Speedup |
| --- | ---: | ---: | ---: | ---: |
| `parseLog` (10,000 mixed lines) | 42.13 | **37.08** | **-12.0%** | **1.14×** |
| `terminalText` (5,000 mixed lines) | 2.45 | **1.97** | **-19.3%** | **1.24×** |
| `ConsoleDelegate` (500 `sizeHint` + `paint`) | 62.48 | **49.65** | **-20.5%** | **1.26×** |

## 3. B3 — Dashboard Update Burst

| Metric | Stage 8 (ms) | Stage 9 (ms) | Note |
| --- | ---: | ---: | --- |
| 200 back-to-back updates | 0.11 | 0.47 | Stage 9 loop also exercises 200 `setBackupReadiness()` calls (sub-0.5 ms total). |

## 4. B4 — Startup, Navigation & Memory

| Metric | Stage 8 | Stage 9 | Delta |
| --- | ---: | ---: | ---: |
| `startupAndShowMs` | 184.33 ms | **145.31 ms** | **-21.2%** |
| `navigation20` median | 7.64 ms | 8.00 ms | +0.36 ms |
| `navigation20` p95 | 51.31 ms | **51.21 ms** | -0.2% |
| `navigation20` max | 57.41 ms | **52.04 ms** | **-9.4%** |
| `navigation20` mean | 14.48 ms | **14.23 ms** | **-1.8%** |
| `workingSetStartMiB` | 22.36 MiB | 22.39 MiB | +0.03 MiB |
| `workingSetAfterNavMiB` | 74.89 MiB | 76.69 MiB | +1.80 MiB |
| `workingSetEndMiB` | 52.32 MiB | 58.39 MiB | +6.07 MiB |

> Note: `startupAndShowMs` improved noticeably due to keeping `CommandPalette` lazy and eliminating redundant initial icon/stylesheet work, though single-run cold numbers carry normal OS scheduler jitter. Working set increased modestly (+1.80 MiB after navigation) with the new Backup Readiness badge and Health Report dialog assets.

## 5. B5 — Audio Dispatch Overhead (`MockSoundBackend`)

| Metric | Stage 8 (ms) | Stage 9 (ms) | Delta |
| --- | ---: | ---: | ---: |
| 500 `SoundManager::playEvent` dispatches | 0.14 | **0.12** | **-10.6%** |
