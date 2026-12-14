# Marketplace Providers & Capability Matrix (v1.2.0 Phase 2)

Every provider adapter in [`src/marketplace/MarketplaceProviders.cpp`](../src/marketplace/MarketplaceProviders.cpp) reports its honest capabilities via `ProviderCapabilities` and degrades independently if offline, unauthenticated, rate-limited, or upstream-restricted.

## 1. Capability Matrix

| Provider | Key | Default Enabled | Search & Filters | Categories | Release Details | Direct Download | Conditional HTTP (`ETag`) | Auth Required | Fallback / Notes |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| **LeviMC Catalogue** | `levimc` | Yes | Yes | Yes | Yes | No (`LipPlanOnly` / external) | Yes (`If-None-Match`) | No | Queries `https://levimc.org/api/v4/mods/` and `/mods/<id>/index.json`; preserves offline cache (`LeviCatalogue`). Full in-UI `lip` execution deferred to Phase 7. |
| **GitHub Releases** | `github` | Yes | Yes | Yes | Yes | Yes (non-source release assets) | No | Optional (user PAT improves rate limits) | Default curated slug: `BuilderH7X/endstone-optimizer`; users can add any valid `<owner>/<repo>` or URL. Separates release assets from source tarballs/zips. |
| **CurseForge (Bedrock)** | `curseforge` | Opt-in | Yes | Yes | Yes | Partial (respects author distribution flag) | No | Yes (`x-api-key`) | Scoped strictly to `gameId=78022` (Minecraft Bedrock). Never ships an embedded key; reports `ProviderStatus::AuthRequired` until user supplies a personal key, and falls back to `ExternalBrowserOnly` when `downloadUrl` is omitted. |
| **Bedrinth / Lip Registry** | `bedrinth` | Opt-in | Yes | Yes | Yes | Partial / `LipPlanOnly` | Yes (`If-None-Match`) | No | Queries the public LeviMC v4 REST index (`levimc.org/api/v4/mods/`) used by Bedrinth/Lip ecosystems; opt-in by default so mods do not appear duplicated alongside LeviMC Catalogue. |
| **MCPEDL Directory** | `mcpedl` | Yes (portal) | No | No | Portal card | No (`ExternalBrowserOnly`) | No | No | **Upstream limitation**: MCPEDL provides no official public API and its Terms of Service prohibit automated scraping. Honestly reports `ProviderStatus::UnsupportedApi`, opens official `mcpedl.com` in the user's browser, and hands manual downloads to Import Content. |
| **Minecraft Marketplace** | `official` | Yes (portal) | No | No | Portal card | No (`ExternalBrowserOnly`) | No | Official portal only | **Scope & DRM boundary**: Protected paid store packages are never decrypted or bypassed. Provides official portal access plus plain authorized export import through Import Content. |

## 2. Live Read-Only Provider Checks (Executed on Phase 2 Build)

Ran `EndstoneManager.exe --marketplace-test --live` against real upstream endpoints (Windows, Qt `offscreen`):

- **GitHub Releases (`BuilderH7X/endstone-optimizer`)**: `ProviderStatus::Ready` (`0`), returned `1` normalized repository listing with releases (`v1.0.0`, `v0.9.0`, `v0.8.0`).
  - Live asset verification (`BuilderH7X/endstone-optimizer` `v1.0.0`): verified `endstone-optimizer-v1.0.0-windows-x64.zip` (`692,365` bytes) downloaded via HTTPS matches GitHub API `assets[].digest` (`sha256:c8032ea0929241ce39c71424131c1998c17c99c47aac2ce728fc2349f5607571`).
- **LeviMC Catalogue (`https://levimc.org/api/v4/mods/`)**: `ProviderStatus::Ready` (`0`), returned **`148` live mod listings**. Also verified on Linux CI (`49351625260`, step *Verify official LeviMC catalogue*).
- **CurseForge**: Exercised in deterministic local fixtures (`gameId=78022` Bedrock parser, `AuthRequired` when empty, `InvalidAuth` / `RateLimited` HTTP `429` handling, restricted-distribution `ExternalBrowserOnly` fallback); live CurseForge queries require a user-supplied personal API key at runtime.

## 3. Offline Caching & Conditional Refresh

- Each provider persists its own namespace inside `<cacheDirectory>/marketplace/<providerKey>.json`.
- LeviMC and Bedrinth send `If-None-Match` when a cached `ETag` is present and refresh cache timestamps cleanly on HTTP `304 Not Modified`.
- When a provider fails with timeout, `5xx`, or `429`, valid cached entries are retained with `fromCache = true` and surfaced cleanly via `InlineNotice` without hiding other working providers.
- Corrupted cache JSON files are safely ignored (`corrupt = true`) rather than crashing parsing.
