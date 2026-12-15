# Marketplace Security & Compatibility Controls (v1.2.0 Phase 2)

Endstone Manager treats all remote marketplace metadata, thumbnails, release archives, and external links as **untrusted input**.

## 1. Network, URL & Credential Safety (`MarketplaceSecurity.cpp`)

- **Strict HTTPS URL & SSRF Guard (`isSafeProviderUrl`)**:
  - Rejects non-HTTPS schemes, empty hosts, and URLs containing embedded `userInfo()` (`https://user:pass@...`).
  - Blocks loopback hosts (`localhost`, `127.0.0.1`, `::1`, `.local`) and private IPv4/IPv6 ranges (`RFC 1918`, link-local `169.254.0.0/16`, CG-NAT `100.64.0.0/10`, ULA `fc00::/7`) for initial requests and `finalUrl` redirect destinations in `MarketplaceService::defaultHttpGet()` and `ThumbnailCache::fetch()`.
- **Bounded Responses & Images**:
  - API responses are capped (`maxApiBytes = 4 MiB`); HTTP redirects follow `NoLessSafeRedirectPolicy` and re-check `isSafeProviderUrl(resp.finalUrl)`.
  - `ThumbnailCache` caps compressed downloads at `1 MiB` (configurable `64 KiB..4 MiB`), safely decodes images via `QImageReader` scaled to `maxEdge = 256` with allocation limits, suppresses duplicate concurrent URL fetches, and enforces bounded memory (`QCache`) and disk (`32 MiB` default) eviction.
- **Zero Credential Leakage**:
  - Personal API keys (`curseForgeApiKey`, `githubToken`) are stored strictly in user preferences, never committed to code or written into public provider cache files (`MetadataCache`).
  - `redactCredentials()` scrubs `Authorization: Bearer ...`, `x-api-key`, and query-string secrets (`token=`, `key=`, `api_key=`, `access_token=`) before surfacing any error string to UI banners or diagnostics.
- **Safe Text Rendering**:
  - Descriptions and release changelogs render in `QPlainTextEdit` with `setPlainText(...)` and `QLabel` with `Qt::PlainText`; untrusted HTML or JavaScript is never executed.

## 2. Archive, Loader & Binary Protection

- **Traversal, Symlink & Bomb Guards**:
  - Downloads are extracted/inspected solely via `content::extractZip`, `content::inspectImport`, and `content::inspectPlugin`, which reject `../` path traversal, absolute entry paths, symlinks/reparse points, and oversized archives.
- **Integrity Distinction**:
  - Publisher-provided digests (such as GitHub release `assets[].digest` SHA-256) are passed to `queuePluginDownload()` and enforced strictly against the downloaded payload.
  - When a provider omits a checksum, the UI explicitly labels `"Publisher SHA-256 not provided"` and distinguishes locally computed hashes from publisher-verified digests.
- **Loader & Architecture Compatibility (`evaluateCompatibility`)**:
  - Never treats an unknown compatibility state as confirmed compatible (`CompatibilityStatus::UnknownCompatibility` blocks automatic installation without manual review).
  - Never treats native **LeviLamina** DLL mods as compatible with **Endstone** or plain **Bedrock Dedicated Server** (`CompatibilityStatus::Incompatible`), preserving Phase 8's foreign-DLL load guard.
  - Verifies host platform compatibility (`win-x64` / `linux-x64`), required dependencies, and circular dependency cycles (`DependencyState::Circular`) before staging changes.
- **DRM & Entitlement Compliance**:
  - Does not decrypt, unpack, or circumvent Microsoft / Minecraft Marketplace paid entitlements, nor bypass CAPTCHA or download gates on third-party websites.

## 3. Verified Security & Rollback Checks (`Phase10Marketplace.cpp` + `Phase6Content.cpp`)

| Threat / Condition | Test Coverage | Result |
| --- | --- | --- |
| ZIP `../evil.txt` traversal | `Phase10Marketplace.cpp` step 7 + `Phase6Content.cpp` | Rejected with error; target directory clean |
| LeviLamina mod targeting Endstone server | `Phase10Marketplace.cpp` step 5 | `CompatibilityStatus::Incompatible` |
| Foreign native DLL plugin import | `Phase6Content.cpp` | Rejected safely |
| Unknown loader/version metadata | `Phase10Marketplace.cpp` step 5 | `UnknownCompatibility` (not promoted to `Compatible`) |
| Circular dependency graph (`A -> B -> A`) | `Phase10Marketplace.cpp` step 5 | Detected as `DependencyState::Circular` |
| Private IP / `http://` / embedded credentials URLs | `Phase10Marketplace.cpp` step 4 | Rejected by `isSafeProviderUrl`; tokens scrubbed by `redactCredentials` |
| Real `.mcpack` install + provenance + rollback | `Phase10Marketplace.cpp` step 7 | Pack installed, `ProvenanceReceipt` saved/reloaded, `Transaction::rollbackLatest` restored empty pack list |
