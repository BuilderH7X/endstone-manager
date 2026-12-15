# Marketplace Architecture (v1.2.0 Phase 2)

Endstone Manager v1.2.0 Phase 2 implements an original, native **C++20 / Qt 6 Widgets / Qt Network / Qt JSON** Marketplace inside the unified **Content** workspace (`Content -> Marketplace`), preserving Phase 1's eight-destination sidebar.

## 1. Design Principles & Inspiration

- **Visual & Workflow Inspiration**: Studied [`yosifdheef313/LeviLamina_Server_Manager`](https://github.com/yosifdheef313/LeviLamina_Server_Manager) for storefront hierarchy, responsive card density, provider separation, content detail views, and beginner-friendly install flows.
- **License & Clean-Room Boundary**: Endstone Manager is licensed under **Apache-2.0**. All code under `src/marketplace/` and `src/ui/pages/MarketplacePage.*` is independently written in native C++20 and Qt 6 Widgets; zero GPL-3.0 source code, assets, protected Marketplace decryption tooling, entitlement bypasses, or third-party runtime binaries were copied.

## 2. Core Native Modules (`src/marketplace/`)

| Module | Responsibility |
| --- | --- |
| [`MarketplaceModels.hpp`](../src/marketplace/MarketplaceModels.hpp), [`MarketplaceModels.cpp`](../src/marketplace/MarketplaceModels.cpp) | Normalized domain types (`ProviderId`, `ContentKind`, `ContentCategory`, `CompatibilityStatus`, `DownloadMode`, `ProviderStatus`, `SortOrder`, `ProviderCapabilities`, `MarketplaceDependency`, `MarketplaceRelease`, `MarketplaceListing`, `ProviderStateInfo`, `ProvenanceReceipt`, `CompatibilityResult`, `InstalledMatch`), JSON serialization, and atomic server-local provenance storage (`.endstone-manager/marketplace-provenance.json`). |
| [`MarketplaceCache.hpp`](../src/marketplace/MarketplaceCache.hpp), [`MarketplaceCache.cpp`](../src/marketplace/MarketplaceCache.cpp) | Multi-provider `MetadataCache` (separate JSON namespaces, configurable disk budget defaulting to `64 MiB` and expiry defaulting to `7` days bounded `1..90`, `ETag` / `Last-Modified` metadata, atomic save, corruption handling, offline fallback) and bounded `ThumbnailCache` (`QCache` memory cap, `32 MiB` default disk cap, `1 MiB` default compressed limit, `maxEdge = 256` safe decode via `QImageReader`, deduplicated pending callback queues, up to `4` concurrent fetches). |
| [`MarketplaceSecurity.hpp`](../src/marketplace/MarketplaceSecurity.hpp), [`MarketplaceSecurity.cpp`](../src/marketplace/MarketplaceSecurity.cpp) | URL & redirect validation (`isSafeProviderUrl`), credential redaction (`redactCredentials`), host platform tagging (`hostPlatformTag`), loader/version/OS compatibility evaluation (`evaluateCompatibility`), dependency resolution including cycle detection (`resolveDependencies`), and installed-content / provenance matching (`matchInstalledContent`). |
| [`MarketplaceProviders.hpp`](../src/marketplace/MarketplaceProviders.hpp), [`MarketplaceProviders.cpp`](../src/marketplace/MarketplaceProviders.cpp) | `MarketplaceProvider` interface, native provider adapters (LeviMC, GitHub Releases, CurseForge, Bedrinth/Lip, MCPEDL portal, Official Minecraft Marketplace portal), `AsyncHttpTransport` seam for deterministic offline testing, and `MarketplaceService` async coordinator with `generation_` monotonic cancellation. |

## 3. Storefront UI (`src/ui/pages/MarketplacePage.*`) & Workspace Integration

- **Lazy Host**: [`ContentWorkspace`](../src/ui/pages/ContentWorkspace.cpp) lazily constructs `MarketplacePage` inside the `"marketplace"` tab only when opened. Disabling the **LeviMC Catalogue** extension toggles `ProviderId::LeviMc` cleanly without touching unrelated providers or spawning new sidebar destinations.
- **Paginated & Responsive Card Grid**:
  - `MarketplacePage` filters/sorts normalized `MarketplaceListing` collections through `MarketplaceService::filterAndSort` and renders at most **24 card widgets per page** (`QGridLayout` with `responsiveColumns()`, `minimumHeight(188)`, `Expanding`/`Minimum` size policy, and explicit `cardsHost_` minimum-height synchronization for LTR and Arabic RTL scrolling).
  - Switching between Search/Grid and Detail (`QStackedWidget`) preserves filters and scroll context without discarding provider state.
- **Asynchronous Cancellation & Rate Limiting**:
  - Search queries are debounced (`220 ms`), and `MarketplaceService::search()` increments `generation_`, calling `cancelAll()` on in-flight replies so superseded responses are dropped without overwriting newer results.
  - Per-provider errors are isolated in `ProviderStateInfo` (`states_`) so a single provider timeout or HTTP `429` leaves remaining providers operational.

## 4. Reviewed Installation & Provenance Pipeline

1. **Pre-flight & Confirmation**: Selecting **Download & Install** / **Download & Update** evaluates `evaluateCompatibility()`, resolves dependencies via `resolveDependencies()`, pins the active server identity (`serverId`, directory, loader), and prompts the user with version, publisher SHA-256 status, and target server summary.
2. **Server-Pinned Queueing**: `queuePluginDownload()` downloads through [`DownloadQueue`](../src/ui/pages/DownloadQueue.cpp) into an isolated staging directory; publisher SHA-256 digests are enforced when provided, while locally calculated SHA-256 hashes are labeled as unverified when no publisher checksum exists.
3. **Inspection, Transaction & Rollback**: Staging routes through [`content::inspectImport`](../src/content/ImportReview.cpp) / [`content::applyImport`](../src/content/ImportReview.cpp) or [`content::inspectPlugin`](../src/content/Plugins.cpp) / [`content::installPlugin`](../src/content/Plugins.cpp) wrapped in [`content::Transaction`](../src/content/ContentTransaction.cpp), preserving rollback snapshots even if the user changes the active server tab mid-download.
4. **Provenance Tracking**: Successful installations record a `ProvenanceReceipt` under `<serverDir>/.endstone-manager/marketplace-provenance.json` (provider key, listing ID, manifest UUID / package ID, installed SHA-256, timestamp) for Phase 3 card inventory and update detection.
