# Endstone Manager — Endstone Optimizer v1.2.0 Integration

This document describes how **Endstone Manager** integrates with the separate **Endstone Optimizer v1.2.0** plugin over the local authenticated `eo-manager-ipc/v1` protocol. Both repositories remain completely independent: Manager runs cleanly without Optimizer, and Optimizer runs standalone without Manager.

## 1. Architecture & Lifecycle

- **Transport:** OS-native local IPC only (zero TCP listeners, zero firewall prompts).
  - **Windows:** Named Pipe with current-user DACL and `PIPE_REJECT_REMOTE_CLIENTS`.
  - **Linux:** Unix domain socket (`AF_UNIX`) created with mode `0600` under `/tmp/eo-ipc-...`.
- **Framing:** 4-byte big-endian length prefix + UTF-8 JSON payload (maximum frame size `1 MiB`).
- **Client implementation:** `src/ipc/OptimizerConnection.hpp` / `src/ipc/OptimizerConnection.cpp` (native Qt 6 `QLocalSocket`, `QMessageAuthenticationCode` HMAC-SHA256 mutual challenge-response, heartbeat timers, request correlation, timeouts, automatic reconnect & resync, and explicit `offline` / `auth_failed` / `incompatible_protocol` states).
- **Process wiring:** `src/server/ServerProcess.hpp` / `src/server/ServerProcess.cpp` calls `prepare`, `notifyServerOnline`, and `stop` on the per-server `optimizer_` connection using ephemeral `EO_MANAGER_IPC_*` environment variables.
- **Standalone compatibility:** `src/services/OptimizerIntegration.cpp` recognizes versions `1.2.0`, `1.1.0`, `1.0.0`, and `0.9.0` and surfaces live IPC status. The opt-in download checksum constant intentionally remains pinned to the publicly published **`v1.1.0`** archive until **`v1.2.0`** is officially published.

## 2. Security & Authentication (`eo-manager-ipc/v1`)

- Mutual challenge-response authentication using **RFC 2104 HMAC-SHA256** with a per-session ephemeral secret passed via environment variables (never written to logs or world files).
- Constant-time proof comparison on the server side (`ManagerIpcServer`).
- Protocol mismatch (`incompatible_protocol`) and auth failure (`auth_failed`) fail closed with actionable status messages surfaced in Manager UI.
- Bounded rate limiting (`60 req/s`), bounded request/event queues (`32` / `64`), and strictly allow-listed typed actions (no arbitrary shell or raw console passthrough).
- Authoritative validation remains inside Optimizer on the BDS primary server thread.

## 3. 10-Section Native Qt 6 Widgets Administration Center

`src/ui/pages/OptimizationPage.hpp` / `src/ui/pages/OptimizationPage.cpp` organizes Optimizer v1.2.0 controls and telemetry into 10 native Qt 6 Widgets sections while preserving existing legacy controls and `optimizationAdvisorReport`:

1. **Overview** — Connection state, TPS/MSPT/CPU/RSS snapshot, active capabilities, Gate A (`Unsupported`) & Gate B (`OPEN`) status badges, and quick refresh.
2. **Add-ons** — Unified plugin/pack inventory, dependency audit, metadata/dependency cache stats, profiler mode (`off` / `basic` / `detailed` / `adaptive`), hotspots, and policy overrides.
3. **Workload** — Entity inventory, category/dimension breakdown, spatial hotspot dismissal, governor mode (`disabled` / `monitoring` / `advisory` / `adaptive`), and incident lifecycle.
4. **Autotuning** — Hardware/storage profile, supported property registry, profile selection (`conservative` / `balanced` / `performance` / `custom`), before/after preview, confirm-gated apply & rollback, and fail-closed `automatic` mode notice.
5. **Diagnostics** — OS-reported process metrics, diagnostic incidents, and opt-in native boundary observer status.
6. **Workers** — Internal Optimizer-owned bounded `WorkerPool` status, budget, queue depth/backpressure, and mode toggle (distinct from BDS engine threads).
7. **World Prep** — Chunkize-derived outward spiral world planner, plan preview, confirm-gated `start` / `pause` / `resume` / `cancel`, live progress/throughput/ETA, retry queue, recovery evaluation/clear, `last_async_error` warning banner, operation history, and Chunkize MIT attribution to **ozz (`ozorical`)**.
8. **Reports** — Trigger and inspect bounded JSON report exports under `<server>/plugins/optimizer/reports/`.
9. **Capabilities** — Full 12-item capability matrix and runtime SHA-256 fingerprint details.
10. **Config** — Read/update supported bounded Optimizer configuration keys with explicit server-side validation.

`src/ui/pages/WorldPreparation.cpp` also supports **v1.2.0 `schema_version: 2` (`chunkize_world_preparation`)** console fallback parsing, Chunkize attribution, and explicit Gate B durability notices when IPC is unavailable.

## 4. Packaging & Companion Relationship

- **Separate lifecycles:** Endstone Optimizer is **not** bundled into the Endstone Manager build or repository. Manager installs Optimizer only as an opt-in download of the official platform archive with SHA-256 verification while the server is stopped.
- **Companion independence:** The existing Manager companion plugin continues to provide general server telemetry independently of Optimizer IPC. Neither plugin replaces or depends on the other.

## 5. Gate Honesty & Known Limitations

- **Gate A = `Unsupported` (`bedrock_engine_multithreading: false`):** No supported Endstone API exposes Bedrock engine multithreading. Manager badges clearly label Optimizer's `WorkerPool` as internal Optimizer-owned parallel processing only.
- **Gate B = `OPEN` (`durable_generation_verified: null`):** World preparation reports loaded/ticked chunks and stops at `save_requested`; Manager never displays `"100% Durable"` or `"Persisted"` guarantees for unverified BDS chunk writes.
- **v1.2.0 archive not yet published:** `OptimizerIntegration.cpp` keeps the `v1.1.0` download URL/SHA-256 until an official `v1.2.0` GitHub Release is published.
- **Third-party attribution:** Outward spiral planning, exclusion trimming, and adaptive governor concepts in Optimizer's World Preparation subsystem are derived from **Chunkize v2.0.0** (MIT License, Copyright (c) 2026 ozz / `ozorical`, commit `15aa3b39076f1dfda2408cfdb0156698270747f6`). See `THIRD-PARTY-NOTICES.txt`.

## 6. Live User-Participated Bedrock Validation

Verified end-to-end with real Bedrock player **`BuilderH7X`** against disposable `BDS 1.26.70.3` / `Endstone 0.11.17` / `Optimizer v1.2.0`:

- Start while player online rejected (`23:54:41`).
- Empty start ran `eo_prep0..3` with zero slot collisions (`17/35 cells`, `272 chunks`, `340.3 chunks/min`).
- **Join #1 (`23:56:12`):** Same-second removal of both ticking areas, `state: "paused"`, `pause_reason: "player_online"`, `user_paused: false`, `retry_queue: 2`.
- **Leave #1 (`23:57:23`):** Auto-resumed after 5 s delay, advanced to `29/35 cells` (`464/536 chunks`), `retry_queue: 0`.
- **Manual Pause (`23:57:24`):** `pause_reason: "user_paused"`, `user_paused: true`, `retry_queue: 2`.
- **Join #2 (`23:57:45`) & Leave #2 (`23:58:01`) → `23:58:45` (+44 s):** Manual pause preserved (`active_slots: 0`).
- **Cancel (`23:58:48`):** Clean cancel, history saved (`completed_cells: 29`), marker cleared, graceful shutdown.

## 7. Automated Test Coverage

- **`tests/Phase36OptimizerIntegration.cpp`** (`--optimizer-integration-test` / CTest `phase36-optimizer-integration`) verifies `OptimizerConnection` state/auth/protocol behavior, 10-section `OptimizationPage` rendering, Gate A/Gate B badges, Chunkize attribution, and `WorldPreparation` v1.2.0 fallback.
- Full Manager suite verified locally via `scripts/validate-local.ps1` (**Qt 6.12.1 MSVC Release**): **46 / 46 (100%) CTests passed**.

## 8. Troubleshooting

| Symptom | Likely Cause | Action |
| --- | --- | --- |
| `offline` badge on Optimization page | Optimizer `< 1.2.0`, plugin disabled, or server stopped | Confirm Optimizer `v1.2.0` is installed and running; Manager falls back cleanly to console/report mode. |
| `auth_failed` state | Mismatched or stale session secret | Restart the managed server from Manager to rotate ephemeral `EO_MANAGER_IPC_*` credentials. |
| `incompatible_protocol` | Protocol version mismatch between Manager & Optimizer | Update Manager and Optimizer to matching `eo-manager-ipc/v1` versions. |
| Start rejected: `pregeneration-active` marker exists | Previous run ended abnormally | Open **World Prep → Recovery**, inspect saved state, then explicitly clear or resume recovery. |
| Non-null `last_async_error` warning | Asynchronous progress persistence write error | Check disk free space and write permissions in `<server>/plugins/optimizer/`. |
