# Endstone Manager v1.5.0

**Endstone Manager v1.5.0** brings **MCPEDL Add-Ons Portal**, **CurseForge Bedrock**, and a redesigned **Extension Manager & Store** cleanly onto the v1.4.0 provider boundary (`ContentProviderBoundary.hpp`) — implemented from scratch under **Apache-2.0** with live search, sorting, quick-search tags, category filtering, multi-file pickers, remote pagination, static compatibility scanning, and transactional imports with provenance receipts.

## Highlights

- **MCPEDL Add-Ons Portal (`Content → MCPEDL`):** Live browsing and search against `https://api.mcpedl.com/api/submissions` (no API key required) with sort dropdown (`Latest Uploads`, `Most Popular (All Time)`, `Trending (This Week)`, `Top Rated (This Month)`), quick-search tag chips, category pills (`All Add-Ons`, `Add-Ons`, `Texture Packs`, `Maps & Worlds`, `Scripts`), banner thumbnails with rating/download/category overlays, **Available Files** modal with **Install All Files**, and deduplicated **Load More Add-Ons** pagination.
- **CurseForge Bedrock (`Content → CurseForge`):** Clean bring-your-own **`x-api-key`** setup panel (`Test Connection`, `Save & Connect`, `Get API Key…`, `Disconnect`), segmented sort (`Newest Uploads`, `Most Popular`, `Downloads` using API v1 `sortField=6`), category pills (`All`, `Add-Ons`, `Texture Packs`, `Worlds`, `Scripts`), author-restricted file detection (**Open on CurseForge**), multi-file modal (`/v1/mods/{id}/files?pageSize=20`), and remote pagination. No third-party API key is ever hardcoded or exported in diagnostics.
- **Extension Manager & Store (`Content → Extensions`):** Redesigned card grid for **MCPEDL Add-Ons Portal**, **CurseForge Bedrock**, and **Add-on Manager & Import Center** with live health badges (`Active Tab`, `API Key Needed`, `Disabled`, `Available`), one-click tab toggling, settings shortcuts, cache refresh, repair, sanitized diagnostics reports, and uninstall/reinstall controls.
- **Security & Safe Import Pipeline:** Strict HTTPS-only URL and redirect validation (blocking localhost, RFC1918/private IPs, embedded credentials, and fragments), legacy `edge.mcpedl.com` → `edge.forgecdn.net` HTTPS rewrite, bounded JSON/thumbnail/package download sizes with safe `QImageReader` decoding, optional SHA-256 integrity checks (verifying download integrity only, not author trust), running-server guard, confirmation dialog with optional world activation, `CompatibilityEngine::scanArchiveFile`, transactional `inspectImport`/`applyImport`, and `ProvenanceReceipt` recording.

## Important Notes

- **Bring Your Own CurseForge Key:** CurseForge API v1 requires a personal API key from `https://console.curseforge.com/`. You can also supply it via the `ENDSTONE_CURSEFORGE_API_KEY` environment variable.
- **Protected Marketplace Content:** Endstone Manager intentionally excludes protected Minecraft Marketplace bundles, third-party key databases, and DRM decryption tools.
- **Legacy Routes Preserved:** Existing `marketplace`/`levicatalogue`/`catalogue` legacy route redirects and Stage 8 migration rules remain intact; the new portals register cleanly under `contentProviders/*`.
- **License & Provenance:** All provider code, caches, and Qt 6 Widgets UI are original Apache-2.0 implementations — no GPL-3.0 code, stylesheets, icons, or bundled catalogues are included.

## Supported Platforms

- **Windows x64** — Setup installer (`EndstoneManager-1.5.0-Windows-x64-Setup.exe`) and portable ZIP (`EndstoneManager-1.5.0-Windows-x64-Portable.zip`).
- **Linux x86-64** — Portable tarball (`EndstoneManager-1.5.0-Linux-x86_64.tar.gz`) with desktop launcher script.
- **Bundled Companions:** Endstone `0.11.17` and `0.11.18` companion bridges are included inside the Windows installer, Windows portable ZIP, and Linux tarball.

Verify all downloaded files against `SHA256SUMS`.

## Known Limitations

- **CurseForge Live Verification:** CurseForge parsing, auth-required UI, BYO key validation, `.jar`/skin filtering, and external-only handling were tested with mocked API responses because no personal key is bundled or committed in CI.
- **Offscreen UI Verification:** Automated screenshots and layout verification ran under `QT_QPA_PLATFORM=offscreen`.
