# Native Benchmark Center & Controlled Comparison

[`BenchmarkCenter`](../src/services/BenchmarkCenter.hpp) enables reproducible comparison between Baseline and Candidate server configurations without mutating production servers.

## 1. Captured Context & Aggregated Metrics

`buildReportFromTelemetry()` records real session-scoped samples across configurable windows (`measureSeconds`), computing:
- `avgTps` and `p5Tps` (5th percentile TPS low)
- `avgMspt` and `p95Mspt` (95th percentile MSPT tail)
- `avgCpu`, `peakCpu`, `avgWorkingSetBytes`, `peakWorkingSetBytes`
- Exact test context: `loader`, `runtimeVersion`, `bedrockVersion`, `worldName`, `viewDistance`, `tickDistance`, `maxThreads`, `logicalProcessors`, `workloadNotes`, and `disposableServerConfirmed`.

## 2. Attribution Safeguards (`compareBenchmarkReports`)

To ensure comparisons remain scientifically honest:
- Side-by-side deltas (`Avg TPS`, `Avg MSPT` + `%`, `Avg CPU`, `Avg RAM`) automatically check whether **loader**, **runtime / Bedrock version**, **world**, `view-distance`, `tick-distance`, or `max-threads` changed between Baseline and Candidate.
- Any mismatch surfaces explicit **Attribution & Controls Warnings** in both the UI notice banner (`PerformanceWorkspace`) and exported Markdown reports (`exportBenchmarkMarkdown()`), preventing stock runtime improvements or lowered view-distance from being miscredited to an add-on or plugin.
- Live captures require explicit confirmation of a disposable / non-production server (`#benchmarkDisposableCheck`).
