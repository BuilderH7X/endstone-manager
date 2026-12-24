# Stage 8 Legacy Marketplace, LeviCatalogue & CurseForge Removal Audit

## 1. Summary Metrics
- **Branch:** `codex/modernization-stage8-marketplace-removal`
- **Part A Audio Fix Commit:** `c79210d` (`fix(audio): preserve typed sound event priority and severity`)
- **Files Deleted:** 15 obsolete legacy source, header, and test files
- **Lines Removed (vs `c79210d`):** `8,411 deletions(-)` / `457 insertions(+)` (net `-7,954` lines before Stage 8 docs & final tests)
- **Active Marketplace / LeviCatalogue / CurseForge Runtime Code Remaining:** **0**

## 2. Removed Files (15)
| Path | Category |
|---|---|
| `src/marketplace/MarketplaceModels.hpp` / `.cpp` | Legacy marketplace data models (provenance receipts extracted to `content::ContentProvenance`) |
| `src/marketplace/MarketplaceCache.hpp` / `.cpp` | Legacy metadata & thumbnail disk cache |
| `src/marketplace/MarketplaceSecurity.hpp` / `.cpp` | Legacy provider compatibility & URL checks (`redactCredentials` extracted to `net::HttpTransport`) |
| `src/marketplace/MarketplaceProviders.hpp` / `.cpp` | CurseForge, MCPEDL, PlayFab V2, LeviMC, GitHub Releases, and Bedrinth provider clients |
| `src/services/LeviCatalogue.hpp` / `.cpp` | Legacy LeviMC catalogue fetcher & thumbnail cache |
| `src/ui/pages/MarketplacePage.hpp` / `.cpp` | Legacy storefront UI |
| `src/ui/pages/LeviCataloguePage.hpp` / `.cpp` | Legacy LeviMC catalogue UI |
| `tests/Phase10Marketplace.cpp` | Obsolete marketplace test suite (replaced by `tests/Phase31ModernizationStage8.cpp`) |

## 3. Build, CI & UI Cleanup
- `CMakeLists.txt`: removed all 15 deleted files and `phase10-marketplace`; added `HttpTransport.{hpp,cpp}`, `ContentProviderBoundary.hpp`, and `phase31-modernization-stage8`.
- `src/main.cpp`: removed `--catalogue-test` and `--marketplace-test`; added `--modernization-stage8-test`.
- `.github/workflows/linux.yml`: removed obsolete `catalogue` workflow_dispatch input and `Verify official LeviMC catalogue` step.
- `src/ui/Language.cpp`: removed `"Marketplace"`, `"MarketplaceSecurity"`, and `"MarketplaceProviders"` translation scopes.
- `src/services/ExtensionRegistry.{hpp,cpp}`: removed 6 legacy storefront extensions (`MinecraftMarketplace`, `CurseForge`, `Mcpedl`, `LeviMc`, `GitHubReleases`, `BedrinthLip`); retained local `ExtensionId::AddonManager`.
- `src/ui/pages/ContentWorkspace.{hpp,cpp}`: removed `Marketplace` tab, `marketplaceHost_`, `marketplace_`, `catalogue_`, and loader marketplace notice; redesigned around 4 local tabs (**Plugins & Mods**, **Add-ons**, **Compatibility**, **Extensions**) plus header **Import Content**.
- `src/ui/pages/ContentPage.{hpp,cpp}`: removed `openMarketplace`, `marketCatalogIndex_`, `MetadataCache`; changed empty-state CTA to **Import Content**.
- `src/services/UpdateRegistry.cpp`: replaced `"Refresh Marketplace"` labels with `"Manual check"` / `"Local content"`.

## 4. Shared Functionality Preserved (Extracted Without Coupling)
- **`src/services/HttpTransport.{hpp,cpp}` (`namespace net`):** `HttpRequest`, `HttpResponse`, `HttpCallback`, `AsyncHttpTransport`, `redactCredentials(...)` — consumed by `UpdateEngine` (Manager & runtime updates).
- **`src/content/ContentProvenance.{hpp,cpp}` (`namespace content`):** `ProvenanceReceipt`, `loadProvenanceReceipts`, `recordProvenanceReceipt`, `removeProvenanceReceipts` — consumed by `BedrockPacks`, `Plugins`, `ContentInventory`, `ContentPage`, and `UpdateRegistry`.
- **`src/services/LeviLaminaPlan.{hpp,cpp}`:** Preserved independently of removed `LeviCataloguePage`.
- **`src/content/CompatibilityEngine.{hpp,cpp}`:** Runs 100% independently of any marketplace provider.
- **Original LeviLamina native DLL compatibility:** Remains disabled.

## 5. Settings, Credentials & Route Migration (`schemaVersion 2 → 3`)
Implemented in `MainWindow::migrateObsoleteMarketplaceSettings(QSettings &settings)`:
- Removes `marketplace` group (including `auth/curseforgeKey`, `auth/playfabEntityToken`, `auth/playfabEndpoint`, `providers/*`, `filters/*`, `offlineMode`).
- Removes `extensions/leviCatalogue` and `extensions/registry/{curseforge,mcpedl,marketplace,levimc,github,bedrinth}`.
- Rewrites `ui/lastSection` from `"marketplace"`/`"levicatalogue"`/`"catalogue"` → `"plugins"`.
- Never logs API keys or tokens; never deletes user servers, installed packs/plugins, worlds, backups, or unrelated settings.

## 6. Classification of Remaining Textual Matches
Repository-wide case-insensitive search (`MarketplacePage|LeviCataloguePage|LeviCatalogue|CurseForge|CurseForgeClient|mcpedl|PlayFab|playfabapi|curseforge.com`) returned **0 active storefront/client hits**:
- `src/content/ContentProvenance.cpp:33` — classifies historical user receipt provenance read from disk (`isMarketplaceProviderKey`).
- `src/ui/MainWindow.cpp:85,119,137–141` — legacy page-index comment, route redirect, and settings migration cleanup.
- `tests/Phase31ModernizationStage8.cpp` — automated tests verifying migration cleanup and removal of `marketplacePage`.
- Historical stage docs under `docs/` — preserved unchanged as project history.
