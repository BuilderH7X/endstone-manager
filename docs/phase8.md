# Phase 8 backups and scheduling

## Back up a server

1. Select a registered server and open **Backups → Create backup**.
2. Choose server data, selected worlds, configuration, or custom paths. World and custom selections take one name per line.
3. Choose the compression profile and whether to verify the result. For a running server, explicitly allow a graceful stop and choose whether it should restart.
4. Review the operation in Recent Activity or Scheduler History. The manager verifies readiness and, for an already paired server, companion reconnection after a scheduled restart.

Offline is the supported consistency mode. The manager waits for graceful shutdown and uses the same server-directory lock as startup and content changes. The backup repository lock is acquired first. The scheduler reserves the server before waiting for shutdown. Disk-intensive actions run one at a time on a background worker. Microsoft documents Bedrock's save commands. Live file-list copying and save-resume recovery were outside this preview's validation. [Bedrock save command](https://learn.microsoft.com/en-us/minecraft/creator/commands/commands/save?view=minecraft-bedrock-stable)

## Repository, verification, and recovery

- Each finished backup has a versioned manifest with its complete restore inventory. Shared objects are addressed by the SHA-256 of their uncompressed bytes. Up to 1 MiB is read and encoded per chunk. Each compressed chunk carries its expected size, and decoding checks the complete file SHA-256. Identical files and unchanged files reuse verified objects. Every retained backup can reconstruct its own snapshot from the shared store without a parent backup.
- Use an existing accessible parent for a custom repository. The repository remains outside the server directory. An unavailable destination fails the operation. Published manifests are the index, so interrupted staging stays out of backup history. Retention collects unreferenced objects only after validating the remaining manifests. Keep the repository filesystem private.
- A quick check reads object headers. Full verification decodes each unique file and checks its size and SHA-256. The isolated reconstruction check materializes files in a temporary directory. These checks cover file integrity. Gameplay validation requires starting Bedrock on the restored data.
- Before applying a restore, the manager reconstructs and verifies selected content in transaction staging. Restoring a whole world replaces its folder, including deletion of files absent from that backup. Other supported data is overlaid onto the destination. The recovery journal retains replaced data until rollback or later repository maintenance. Large selections can be split by folder.
- Portable ZIP exports contain reconstructed server files, including world-local packs where selected. A backup repository and its ZIP export can contain plugin secrets, private worlds, allowlists, and permissions. The export is unencrypted. Runtime launch secrets and the manager companion DLL are excluded. Only import ZIPs you trust, especially when restoring executable plugins.

Retention supports latest, age, daily, weekly, and monthly rules along with a storage target. Latest and pinned copies are protected even when they exceed the target. Automatic pruning is opt-in per backup or through a scheduled retention task. The repository retains at least one fully verified usable backup when pruning.

## Schedule maintenance

Schedules run while Endstone Manager is open. The scheduler saves task definitions and a bounded execution history atomically and records interrupted operations on restart. Recurring schedules run at most once after a missed window, according to the task’s skip, run-once, or grace-period policy. Unstructured commands report transmission or unknown outcome. Commands with unknown results are never replayed automatically. Task definitions can contain command or announcement text. Avoid secrets in those fields.

One-time and interval triggers use UTC timestamps. Daily, weekly, and monthly triggers use a named timezone and local calendar time. A date skipped by daylight saving or absent from a month is skipped. The Qt timezone rules choose one occurrence when a local time repeats. Startup, shutdown, uptime, and sustained resource or gameplay thresholds are available as event triggers. Missing telemetry cannot satisfy an empty-player condition or a measured performance threshold.

Maintenance can warn players, stop the server, create and verify a backup, then restart and check readiness. Performance events can trigger notifications, diagnostics, announcements, or authorized backups. Configure sustained duration, hysteresis, cooldown, and a per-day cap. The manager never force-stops a server on a task timeout.

## Verification

[Backups fixture](screenshots/phase8/backups.jpg) · [Scheduler fixture](screenshots/phase8/scheduler.jpg)

Run `ctest --preset windows-release -R phase8-maintenance -V` for the repository and deterministic scheduler fixture. The opt-in `endstone-bridge` test starts Bedrock 26.65 with Endstone 0.11.16, exercises offline restoration and checks companion telemetry after scheduled restart. Run `EndstoneManager.exe --maintenance-benchmark 100` or `EndstoneManager.exe --maintenance-benchmark 1024` with a test build for synthetic backup, repeat, checksum, and reconstruction timings.

The preview includes a searchable backup list, raw manifest browser, scheduler calendar, and JSON execution-history export. Per-file change previews, a system tray, runtime tests from inside the restore wizard, and a connected Bedrock-client pass remain unverified or outside the preview implementation.

### Windows benchmark

Measured on the Phase 7 Ryzen 5 7600X and 32 GB workstation with Qt 6.8.3 and MinGW 13.1. The generated datasets used 4 MiB files containing equal amounts of deterministic pseudo-random and zero data. The repeat hashed and verified reused content. Reconstruction wrote an isolated local directory at full SHA-256 verification. Times are individual local runs.

| Dataset | Initial backup | Identical repeat | Full checksum read | Reconstruction | Initial stored size |
| --- | ---: | ---: | ---: | ---: | ---: |
| 100 MiB | 1.705 s | 2.344 s | 0.682 s | 0.873 s | 50.4 MiB |
| 1 GiB | 17.682 s | 24.333 s | 6.834 s | 8.441 s | 516.2 MiB |

Both repeats added zero content bytes. The longest sampled GUI timer gap was 18 ms in both runs. The 1 GiB sequence used 55.7 s of manager CPU time and peaked at 21.0 MiB of manager working set in the standalone benchmark. This excludes the main window and server processes. The drive model was not measured.

The matched monitored console test processed 1,004 paced lines per second and a 65,000-line burst in 752 ms, compared with 1,005 lines per second and 754 ms in the documented Phase 7 run. Burst CPU time was 922 ms and peak working set was 75.9 MiB. The five-server widget graph recorded 70.7 paints per second and an 18.24 ms p95 paint interval. These are offscreen paint measurements.

The real Endstone 0.11.16 and Bedrock 26.65 test restored an offline world and plugin configuration, restarted the server, and recovered authenticated telemetry at 20.00 TPS and 0.314 MSPT. This measurement describes the restored idle server.
