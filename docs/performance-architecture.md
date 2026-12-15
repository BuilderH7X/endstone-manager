# Server Performance Monitoring & Rendering Architecture

Endstone Manager v1.2.0 Phase 6 revamps [`PerformanceWorkspace`](../src/ui/pages/PerformanceWorkspace.hpp) while preserving the single simplified sidebar destination (`Performance`) with five internal sections: `Overview`, `Live Metrics`, `Multicore`, `Optimization`, and `Benchmarks`.

## 1. Clear Attribution: Manager vs. Server Process

Every Overview tile and health notice distinguishes **server process resource consumption** (`MonitoringService::ServerData`, OS process-tree / Linux `/proc` accounting) from **Manager GUI resource consumption** (`MonitoringService::diagnostics()`). When a server is offline, gameplay telemetry stays empty (`—`) and never fabricates placeholder TPS or MSPT curves.

## 2. Independent Sampling & Render Cadence

- **Backend sampling**: [`MonitoringService`](../src/monitoring/MonitoringService.hpp) retains the default `250 ms` timer (`telemetry::defaultIntervalMs`) with configurable `50 ms`–`5000 ms` intervals, bounded per-server history (`historySampleLimit = 7201` samples, 60-minute window), and bounded lag incidents (`maxLagIncidentsPerServer = 200`).
- **UI render cadence**: [`ServerPerformance`](../src/ui/pages/ServerPerformance.cpp) exposes a separate GUI render debounce (`250 ms`, `500 ms`, `1,000 ms`) so display repaint frequency never slows actual backend sample collection.
- **Zero hidden-page wakeups**: Both Overview refreshes and the `1,000 ms` [`MulticoreMonitor`](../src/platform/MulticoreMonitor.hpp) timer only run when [`PerformanceWorkspace`](../src/ui/pages/PerformanceWorkspace.cpp) is visible and the corresponding tab is active (`multicoreTimerActiveForTesting()` verified in `phase14-performance`).

## 3. Native Graph Capabilities (`PerformanceGraph`)

- Renders strictly recorded timestamped samples (`Point`) without fake interpolation.
- Supports lag-incident markers (`setLagMarkers()`), `1.0x–8.0x` mouse-wheel zoom (`double-click` resets), session-restart separators, min/avg/max footer readout, hover tooltips (`HH:mm:ss.zzz · Session`), and raw CSV export (`exportCsv()`).

## 4. Honest Engine Stage Availability (`LagIncidents`)

`inspectEngineStageAvailability()` classifies pipeline visibility honestly:
- **Main tick (`MSPT` / `TPS`)**: Measured when Companion pipe telemetry is connected.
- **Process & Worker OS CPU / Storage I/O**: Measured via OS job/process accounting when the server is running.
- **Chunk / Entity / Add-on sub-stages**: Marked `Unavailable` live unless an exported Endstone Optimizer profiling capture provides sampled evidence; internal timings are never guessed from total OS CPU.
