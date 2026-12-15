# Telemetry Verification & Sampling Cadence Evidence

Endstone Manager maintains true timestamped telemetry sampling across configurable intervals while decoupling GUI repaint frequency.

## 1. Cadence & Bounded Retention Verification

- **Sampling Cadence (`phase4-cadence`)**:
  - `50 ms`, `100 ms`, `250 ms` (default), `500 ms`, `1,000 ms`, `2,000 ms`, and `5,000 ms` intervals are verified in CTest against `EndstoneServerFixture` on both Windows and Linux.
  - Default `250 ms` cadence measures ~12 actual samples per `3.1 s` window at `0.0%` Manager CPU (`17.5–21.2 MiB` working set on Windows; `1.6%` CPU / `29.7 MiB` on Linux).
- **Bounded Memory & Ring Limits**:
  - Process & gameplay telemetry histories cap at `MonitoringService::historySampleLimit = 7201` samples (and 60-minute age floor).
  - Lag incidents cap at `monitoring::maxLagIncidentsPerServer = 200` entries via `appendBoundedIncident()`.
- **World Preparation Durability Rule ([`WorldPreparation.cpp`](../src/ui/pages/WorldPreparation.cpp))**:
  - Supported preparation targets `Overworld` cleanly while marking `Nether` and `The End` unavailable until reopen-verified; live loaded-target progress explicitly warns that durable chunk generation requires shutdown and world reopen verification rather than counting transient chunk loads alone.

## 2. Automated Verification (`phase14-performance`)

`tests/Phase14Performance.cpp` validates:
1. Genuine host topology counts and empty per-core baseline prior to two OS snapshots.
2. Full-core affinity validation without artificial caps, invalid PID/core rejection, and absence of Realtime priority.
3. `200`-entry FIFO incident eviction and unavailable internal engine stage honesty.
4. `PerformanceGraph` lag markers and exact 10-row CSV export without synthetic sample creation.
5. `BenchmarkCenter` JSON roundtrip and attribution warnings when `viewDistance` / loader / disposable status changes.
6. Zero background `MulticoreMonitor` timer activity while `PerformanceWorkspace` is hidden or on non-Multicore tabs.
