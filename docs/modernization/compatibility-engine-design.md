# Compatibility Intelligence Engine — Design Specification

## 1. Purpose & Scope
The Stage 7 Compatibility Intelligence Engine (`content::compat`) provides native C++20 / Qt 6 Widgets static analysis for Bedrock Dedicated Server and Endstone server content. It operates strictly on local installed content and explicitly selected archive files without executing untrusted content or depending on Marketplace, LeviMC, or CurseForge APIs.

## 2. Architecture
- **Core engine:** `src/content/CompatibilityEngine.{hpp,cpp}`
  - Reuses existing `content::BedrockPacks`, `content::Plugins`, and `content::PackageArchive` parsers and helpers (`installedPacks`, `installedPlugins`, `listWorlds`, `worldPacks`, `contentConflicts`, `engineVersion`, `pluginIdentity`, `pluginDependencies`, `safeRelativePath`).
  - Exposes `scanServerBlocking(...)` for deterministic synchronous/test execution and `scanArchiveFile(...)` for direct untrusted ZIP inspection via `miniz`.
  - Exposes `CompatibilityService` (`QObject`) using `QtConcurrent::run` and `QFutureWatcher<CompatibilityReport>` with a shared `std::atomic_bool` cancellation token.
- **UI workspace:** `src/ui/pages/CompatibilityPage.{hpp,cpp}`
  - Integrated into `ContentWorkspace` as the **Compatibility** tab (`"compatibility"`), sitting beside **Marketplace**, **Plugins & Mods**, **Add-ons**, and **Extensions**.
  - Separates **Items Scanned** from **Total Issues** in the KPI summary strip, displays an explicit static-vs-runtime disclosure banner, provides live search/type/status/severity filters, master-detail diagnostics inspection, and JSON/Markdown report export.
- **Alert engine integration:** `src/services/NotificationService.{hpp,cpp}` & `src/services/DesktopNotifier.hpp`
  - Adds `AlertTarget::Content` and `NotificationService::syncCompatibilityReport(...)`.
  - Raises deduplicated `AlertCategory::Content` alerts (`compat:<serverId>:<issueId>`) capped at 12 individual issues per sync, and automatically resolves previously active compatibility alerts when a clean rescan confirms the issue is gone.
- **Audio integration:** `MainWindow.cpp` connects `scanStarted` → `SoundEvent::CompatScanStart` and `scanFinished` → `CompatScanCritical` / `CompatScanWarning` / `CompatScanClean`.

## 3. Data Model & Honest Classification
- `ContentKind`: `BehaviorPack`, `ResourcePack`, `WorldPack`, `EndstonePlugin`, `LeviLaminaMod`, `ArchivePackage`, `Unknown`.
- `CompatibilityStatus`: `Compatible`, `CompatibleWithWarnings`, `PotentiallyIncompatible`, `Incompatible`, `Unknown`, `NotScanned`.
- `IssueSeverity`: `Info`, `Notice`, `Warning`, `Error`, `Critical`.
- `VerificationConfidence`: `StaticVerified`, `StaticHeuristic`, `Incomplete`, `RuntimeUnverified`.
- Every `CompatibilityReport` carries `ScanCoverageSummary::runtimeDisclaimer` explaining that static checks cannot prove gameplay behavior or detect arbitrary script runtime bugs.

## 4. Static Analysis Passes
1. **Manifest & Structural Validation:** `format_version`, `header.uuid`, `header.version`, `modules`, folder-vs-module type mismatch, malformed JSON, missing `min_engine_version`, missing JS script entry.
2. **Runtime Version Compatibility:** `min_engine_version` vs `server.minecraft` (`RUNTIME_ENGINE_TOO_OLD`, `RUNTIME_ENGINE_LEGACY`, `ENGINE_UNKNOWN`), Script API checks (`-internal` → error/incompatible, `-beta` → warning/experimental).
3. **Conflict Detection:** Duplicate header UUID/version (`CONFLICT_DUPLICATE_UUID`), duplicate module UUID across packs (`CONFLICT_DUPLICATE_MODULE_UUID`), duplicate normalized plugin ID (`CONFLICT_DUPLICATE_PLUGIN_ID`), and bounded file/identifier overlap detection (`CONFLICT_FILE_OVERLAP`).
4. **Dependency Graph & Cycle Detection:** Missing required dependency (`DEP_MISSING`), missing optional dependency (`DEP_OPTIONAL_MISSING`), version constraint mismatch (`DEP_VERSION_MISMATCH`), conflicting constraints on a shared UUID (`DEP_CONFLICTING_CONSTRAINTS`), and DFS cycle detection across installed packs and plugins (`DEP_CYCLE`).
5. **World Activation Integrity:** Validates `worlds/<world>/world_behavior_packs.json` and `world_resource_packs.json` for malformed JSON (`WORLD_CONFIG_MALFORMED`), missing referenced packs (`WORLD_REF_MISSING_PACK`), and version mismatches (`WORLD_REF_VERSION_MISMATCH`).
6. **Plugin & Mod Checks:** Reuses `installedPlugins(...)`, detects loader mismatch (`LOADER_MISMATCH_LEVILAMINA`, `LOADER_MISMATCH_ENDSTONE`), invalid plugin packages (`PLUGIN_INVALID`), and plugin warnings (`PLUGIN_WARNING`). Original LeviLamina native DLL compatibility remains explicitly disabled.

## 5. Security Limits (`ScanLimits`)
Untrusted archive inspection (`scanArchiveFile`) enforces strict bounds and never extracts or executes files:
- `maxArchiveEntries`: 10,000
- `maxArchiveEntryBytes`: 64 MiB
- `maxArchiveTotalBytes`: 256 MiB
- `maxJsonBytes`: 2 MiB
- `maxDirectoryDepth`: 16
- `maxScannedItems`: 4,000
- Rejects `..` traversal, `.` segments, leading `/` or `\`, drive-letter paths (`C:`), NUL bytes, reserved Windows names, and corrupt headers/entries.

## 6. Concurrency & Stale-Result Protection
- `CompatibilityService::requestScan(...)` deduplicates concurrent scans for the same server unless `force=true`.
- Switching servers or forcing a rescan sets `cancelToken_->store(true)`, increments `activeGeneration_`, and rejects any late result whose `scanGeneration != activeGeneration_` or `serverId != activeServerId_`.
- Destructor cancels and waits cleanly for the active future before returning.

## 7. Known Limitations
- Static analysis verifies metadata and structure only; it does not boot BDS or execute JavaScript/Python plugin code.
- File-overlap checks are bounded (up to 25 reported overlaps) to keep large packs fast.
- Full runtime gameplay activation testing requires a live Bedrock Dedicated Server instance with a real world fixture.
