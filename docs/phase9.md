# Phase 9 diagnostics, effects and audit

## Diagnostics and recovery

Open the Diagnostics Center with **F12** or from **Settings**. Search and filter recent events, pause the view, open event details, or export a local support ZIP. The ZIP lets you select application information and sanitized manager events. The application captures fixed Qt warning summaries so private data in third-party messages stays out of diagnostic files.

The application-data `diagnostics` directory holds rotating JSON Lines files. Defaults are 10 MiB per file, 100 MiB total and 14 days of retention. The `diagnostics/fileMiB`, `diagnostics/totalMiB`, `diagnostics/retentionDays` and `diagnostics/eventLoopWarningMs` application settings control those limits and the GUI delay threshold.

Enable **Developer Mode** in Settings to include extra timings for interface transitions. The Diagnostics Center also offers a 15-minute tracing session. An unclean desktop shutdown leaves a marker that the next session detects. Use the existing Backup and Scheduler views to inspect operations that were interrupted. Launch with `--safe-mode` to suspend automatically scheduled maintenance, audio and optional visual effects for that session.

## Audio and effects

Open **Settings → Audio and sound effects** for the sound pack, volume, playback previews and quiet hours. **Ctrl+Shift+M** toggles mute. The default Endstone pack uses original mono PCM clips. Minimal lowers volume and uses a simpler interface tone. Voxel uses a textured interface tone. Silent mutes playback. The sound library is generated offline and bundled with the app. [Sound inventory and generation](../resources/audio/ATTRIBUTION.md)

Select Minimal, Balanced, Cinematic or Extreme in the effects profile. The profile controls lifecycle particle density, with a maximum of 48 particles. Reduced motion and low-resource mode take precedence. Page transition captures are capped at 4.5 million physical pixels. Qt Multimedia builds on Windows and Linux use the platform audio output when available. Builds without the module can still run every server-management feature.

## Source audit

- The Phase 8 source already bypasses the server-relative path check for external imports. Phase 9 adds external file and folder regression coverage and rejects imports that overlap the server tree.
- Permanent removal stages the directory first, commits the registry change before deleting files and restores the original directory when the registry write fails. A deletion failure reports the staging path.
- Offline operations recognize Bedrock and Endstone processes on Linux and Endstone executable images inside Windows server folders. External Windows Python launchers and arbitrary wrappers still depend on the desktop-managed lock or a detectable Bedrock child.
- Port preflight uses configured IP addresses. Gameplay alert enablement, sustained duration and cooldown follow each server's resource override. Memory diagnostics count both resource and gameplay histories.
- Companion setup can recover a missing verification record when the bundled DLL matches a trusted release hash. The server wizard uses the explicitly saved server ID. World archive export requires a new target path.
- Manager-owned runtime directories can still accumulate after upgrades or abandoned installations. Runtime validation has a port handoff while the Bedrock child binds its own sockets.

[GitHub issue #1](https://github.com/BuilderH7X/endstone-manager/issues/1)

## Live world database backups

In **Scheduler → Create task**, choose **Back up active world database**. The same scope is available under **Backups → Create backup → Active world database**. A running server uses Bedrock's `save hold`, `save query` and `save resume` commands. The manager copies each reported LevelDB file to its reported byte length, waits for saving to resume, and then compresses, deduplicates and optionally verifies the copy using the existing repository. Scheduled database backups keep the current Bedrock session running. [Bedrock save command](https://learn.microsoft.com/en-us/minecraft/creator/commands/commands/save?view=minecraft-bedrock-stable)

The backup inventory contains `worlds/<active-world>/db/`. Full server and full-world backups include additional data and remain available offline. Restore a database backup into its existing world while Bedrock is stopped. Restoring replaces the entire `db` directory and preserves the world's existing `level.dat`, configuration and pack references. The previous database remains in the recovery journal.

The Backups and Scheduler pages show capture and repository progress. Task history records the hold duration, minimum TPS, peak MSPT and sample count when the companion supplies telemetry during the operation. The Diagnostics Center records the capture, resume and repository phases. If Bedrock ends the session or fails to confirm resumption, the manager records the failed attempt.
