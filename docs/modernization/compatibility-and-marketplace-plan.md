# Endstone Manager — Content Compatibility Plan & Marketplace Removal Audit

## Part A: Mods, Plugins & Add-ons Compatibility Plan (Stage 7)

### Existing Reusable Services
- `src/content/BedrockPacks.*` — manifest parsing and pack inspection.
- `src/content/Plugins.*` — plugin archive/manifest handling.
- `src/content/ContentInventory.*` — asynchronous debounced inventory scanner.
- `src/content/ContentProvenance.*` — installation origin tracking.
- `src/content/DependencyGraph.*` — UUID/version dependency resolution and cycle checks.
- `src/content/ImportReview.*` & `PackageArchive.*` — safe archive validation & transactional install (`ContentTransaction.*`).

### Target 6-State Compatibility Model (Never Conflate Unknown with Incompatible)
| State | Meaning | Actionable Guidance |
| --- | --- | --- |
| `ConfirmedCompatible` | Manifest, runtime API, Bedrock version, and dependencies verified compatible | Ready to install/activate |
| `ConfirmedIncompatible` | Explicit hard mismatch (wrong loader, unsupported API major, invalid engine range) | Block unsafe activation; explain exact version mismatch |
| `PotentiallyIncompatible` | Minor version drift, missing metadata, or experimental API flags | Allow informed user override with backup prompt |
| `MissingDependency` | Required pack/plugin/module UUID absent or version unsatisfied | Show missing UUID + version range |
| `InvalidContent` | Corrupted ZIP, malformed JSON, missing `manifest.json`, path traversal | Reject safely before writing to server |
| `UnknownCompatibility` | Insufficient metadata to prove either compatibility or incompatibility | **Label honestly as Unknown — never Incompatible** |

All compatibility checks run asynchronously off the GUI thread using `ContentInventory`, preserving fast navigation.

---

## Part B: Existing CurseForge & Marketplace Removal Plan (Stage 8 — DO NOT DELETE IN STAGE 1)

### Files Scheduled for Removal / Refactor in Stage 8
| Category | Files | Action in Stage 8 |
| --- | --- | --- |
| Marketplace core | `src/marketplace/MarketplaceModels.{hpp,cpp}` | Remove (or extract neutral installed-item DTOs into `src/content/`) |
| Marketplace cache | `src/marketplace/MarketplaceCache.{hpp,cpp}` | Remove |
| Marketplace security | `src/marketplace/MarketplaceSecurity.{hpp,cpp}` | Audit: keep any reusable archive/URL validators in `src/content/` |
| Marketplace providers | `src/marketplace/MarketplaceProviders.{hpp,cpp}` | Remove (contains CurseForge / PlayFab / MCPEDL provider code) |
| Marketplace UI | `src/ui/pages/MarketplacePage.{hpp,cpp}` | Remove |
| Levi catalogue UI/service | `src/ui/pages/LeviCataloguePage.{hpp,cpp}`, `src/services/LeviCatalogue.{hpp,cpp}` | Remove if superseded by contributor provider interface; preserve `LipManager` if independent |
| Integration points | `src/ui/pages/ContentWorkspace.cpp`, `src/ui/pages/ContentPage.cpp`, `src/ui/MainWindow.cpp` | Remove old Marketplace tab/routes; expose clean neutral `IContentProvider` boundary for incoming contributor |
| Tests | `tests/Phase10Marketplace.cpp` | Replace with clean-room provider-interface contract tests |

### Shared Content Code That MUST Be Preserved
- `ContentInventory.*`, `ContentProvenance.*`, `ContentTransaction.*`, `BedrockPacks.*`, `Plugins.*`, `ImportReview.*`, `PackageArchive.*`, `DependencyGraph.*`, `ImportPage.*`, `DownloadQueue.*`, `Downloads.*`, `ExtensionRegistry.*`.

### Clean-Room Contributor Boundary
The new Marketplace implementation will be written independently (Apache-2.0, native C++20/Qt6 Widgets) by the joining contributor — zero GPL-3.0 code, zero bundled assets, zero reused credentials or private API data from external reference repositories.

---

## Part C: Future Capabilities Roadmap (Stage 9 Evaluation)
| Feature | Target Stage | Primary Reuse |
| --- | :---: | --- |
| Server Health Center | 9 | `MonitoringService`, `Diagnostics`, `LagIncidents` |
| Crash Analyzer | 9 | `LogQuery`, `ServerProcess`, `Diagnostics` |
| Plugin Dependency Visualizer | 7 / 9 | `DependencyGraph`, `ContentInventory` |
| Configuration Profiles | 9 | `Configuration`, `ConfigSchema`, `ContentTransaction` |
| Resource Usage History | 9 | `MonitoringService`, `PerformanceGraph` |
| Automated Diagnostics | 9 | `Diagnostics`, `NetworkDoctor`, `ConnectionPreflight` |
| Backup Scheduler | 9 | `Maintenance`, `Backups`, `WorldDatabase` |
| Startup Diagnostics | 9 | `ServerProcess`, `Diagnostics` |
| Notification Center | 5 / 9 | `AnimationEngine::animateToast`, `MonitoringService::advisory` |
| Customizable Dashboard | 2 / 9 | `Dashboard` layout prefs (`QSettings` `dashboard/*`) |
