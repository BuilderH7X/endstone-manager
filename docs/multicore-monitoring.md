# True Multicore Visualization & Process Controls

[`MulticoreMonitor`](../src/platform/MulticoreMonitor.hpp) exposes real hardware topology and OS per-logical-processor utilization on Windows and Linux without inventing per-thread engine claims.

## 1. Native Platform Telemetry APIs

| Platform | Topology Source | Per-Core Utilization | Process Threads, Priority & Affinity |
| --- | --- | --- | --- |
| **Windows** | `GetLogicalProcessorInformationEx` (`RelationProcessorCore`, `RelationNumaNode`, `RelationGroup`) | `NtQuerySystemInformation(SystemProcessorPerformanceInformation)` (`IdleTime`, `KernelTime`, `UserTime` deltas) | `CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD)`, `GetPriorityClass`, `GetProcessAffinityMask` |
| **Linux** | `/proc/cpuinfo` (`physical id` + `core id`) and `/sys/devices/system/node/` | `/proc/stat` `cpu0..cpuN` tick deltas | `/proc/<pid>/status` (`Threads:`), `getpriority`, `sched_getaffinity` |

First baseline snapshots never emit fabricated utilization spikes; `perCorePercent` remains empty until two monotonic tick snapshots exist (`computeCoreUtilization()`).

## 2. Interpreting Host CPU vs. Minecraft BDS Concurrency

Host per-core utilization bars show **all operating-system processes** scheduled on each logical processor. Observing busy host cores across 12 logical processors does **not** prove BDS gameplay ticks parallelize across 12 threads; BDS main world ticking remains constrained per tick while worker pools (`max-threads`) assist chunk I/O, compression, and networking. `PerformanceWorkspace` displays Host-wide CPU separately from the active server process tree's CPU and active OS thread count.

## 3. Reviewed Affinity & Priority Controls

- **No artificial core cap**: `validateAffinitySelection()` accepts any subset up to all detected logical processors (`topology.logicalProcessors`).
- **Safe priority classes only**: Exposes `BelowNormal`, `Normal (Recommended)`, `AboveNormal`, and `High (Supervised)`. Real-time scheduling priority is omitted to prevent starving OS input, disk, or network threads.
- **Explicit confirmation**: Updating live PID affinity or priority requires an active running PID and explicit confirmation dialog (`QMessageBox::question`).
