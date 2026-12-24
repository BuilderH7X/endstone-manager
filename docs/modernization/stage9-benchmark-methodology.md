# Stage 9 — Benchmark Methodology

## 1. Purpose

This document defines the reproducible benchmark harness implemented in
[`tests/Phase32ModernizationStage9.cpp`](../../tests/Phase32ModernizationStage9.cpp)
to compare **Stage 8** (`b6beb8bc55887b001ab266cef04ac19ecfe6ebf8`) against
**Stage 9** (`codex/modernization-stage9-features-performance`) under identical
build configuration, hardware, and synthetic inputs.

## 2. Host & Build Environment

| Property | Value |
| --- | --- |
| Operating System | Windows 11 Pro (10.0.26300) |
| CPU | AMD Ryzen 5 7600X (6C / 12T) |
| RAM | 31.1 GB |
| Compiler | MSVC v143 (VS 2022 Build Tools) |
| Qt Version | Qt 6.12.1 (`msvc2022_64`) |
| Build Mode | Release (`windows-msvc` / `windows-release`) |
| Qt Platform | `QT_QPA_PLATFORM=offscreen` |
| Subprocess Wait | `Start-Process -Wait -PassThru` with `Qt6/bin` on `PATH` |

## 3. Benchmark Suites (B1–B5)

### B1 — Compatibility Engine Scaling (`content::compat::scanServerBlocking`)
- Deterministic valid Bedrock pack corpora generated in isolated `QTemporaryDir` directories:
  - **Small:** 10 packs (5 behavior, 5 resource)
  - **Medium:** 50 packs (25 behavior, 25 resource)
  - **Large:** 150 packs (75 behavior, 75 resource)
- Includes inter-pack UUID dependencies, intentional missing dependencies (every 5th item starting at index 4), shared asset texture paths, and world activation references in `worlds/SurvivalWorld/world_*_packs.json`.
- **Cold run:** 1 initial scan immediately after corpus creation (cache cleared before suite start).
- **Warm runs:** 7 repeats (10 & 50 packs) / 5 repeats (150 packs), reporting `median`, `p95`, `max`, and `mean` in milliseconds.
- **Correctness gate:** Exact parity check on item count and issue count (`10 → 1`, `50 → 13`, `150 → 43`). Stage 9 additionally validates manifest cache hit increments and invalidation after modifying `bp_000/manifest.json` on disk.

### B2 — Console Parsing & Rendering (`parseLog`, `terminalText`, `ConsoleDelegate`)
- 10,000 deterministic mixed log lines cycling across 5 formats: plain `[INFO]`, plugin `[WARN]`, ANSI SGR colored, Bedrock `§` + material code colored, and `<Player>` chat lines.
- **parse10kMs:** Wall-clock time to run `parseLog()` on all 10,000 lines and construct `LogEntry` objects.
- **terminalText5kMs:** Wall-clock time to run `terminalText(line, true, true)` on the first 5,000 lines.
- **delegate500SizeHintPaintMs:** 10 viewport passes over 50 rows (500 `sizeHint()` + `paint()` calls) onto an offscreen `1024×32` `QImage` using `JetBrains Mono` 10 pt.

### B3 — Dashboard Update Burst
- 200 back-to-back updates to the live `Dashboard` widget (`setMaintenanceSummary`, `setBackupReadiness` in Stage 9, and `activity`), followed by a single `processEvents()` flush.

### B4 — Startup, Navigation & Working Set
- Cold `MainWindow` construction, `resize(1280, 800)`, `show()`, and an 80 ms event pump (`startupAndShowMs`).
- 20 sequential `navigate()` transitions across `Console`, `Content`, `Configuration`, `Performance`, `Worlds`, `Players`, `Servers`, and `Dashboard`, reporting `median`, `p95`, `max`, and `mean`.
- Process working set sampled via `GetProcessMemoryInfo` (Windows) / `/proc/self/statm` (Linux) at start, after navigation, and after teardown.

### B5 — Audio Dispatch Overhead
- 500 `SoundManager::playEvent(SoundEvent::UiClick, true, ...)` calls routed through `MockSoundBackend` with 200 ms synthetic clock steps to measure pure dispatch overhead without hardware audio latency.

## 4. Limitations & Honesty Notes
- All UI benchmarks execute under `QT_QPA_PLATFORM=offscreen`; physical GPU/DWM composition frame times and real audio hardware output latency are **not** measured by this harness.
- Single-run cold timings reflect filesystem cache warmth on the host SSD; warm medians and p95 values are the primary comparison metrics.
- No benchmark numbers are fabricated or adjusted; raw outputs are stored locally under `runs/modernization-stage9/baseline-stage8.json` and `runs/modernization-stage9/results-stage9.json`.
