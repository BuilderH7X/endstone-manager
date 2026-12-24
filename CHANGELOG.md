# Changelog

## 1.6.0 — Fluent Motion, 25 VFX & Reliability

- **Fluent-Qt Tabs & Impeccable Layout Polish:** Upgraded `SectionTabs` to a rounded segmented pill track with a sliding elevated active pill and centered 3 px bottom accent capsule (`OutBack(0.45)` glide, immediate snap on dialog open, stationary hover washes with zero hitbox shift), adapted MIT-licensed Fluent-Qt motion/radius/elevation tokens in `DesignTokens.hpp`, restyled `Players` and `Diagnostics` tabs to match, removed duplicate inner headings in `ContentPage`/`WorldsPage`, aligned `ConfigurationWorkspace` reading order (`Header → Tabs → Search → Content`), fixed `Dashboard` right-edge clipping with a 3×2 Quick Actions grid below `1480 px`, and added subtle leading glow polish to `SidebarIndicator`.
- **25 Pooled Visual Effects + Live Preview:** Added `VisualEffects.{hpp,cpp}` (`VfxOverlay`) with 25 distinct, zero-idle-CPU, mouse-transparent (`WA_TransparentForMouseEvents`), reduced-motion-aware effects capped at 8 simultaneous instances, including a feathered radial `PageArrivalGlow` and soft radial `CommandPaletteAura`. Wired across clicks, tab switches, page arrivals, server lifecycle, backups/verify/restore, companion connect/drop, player join/quit/kick, theme/accent changes, add-on installs, compatibility scans, critical alerts, clipboard copy, saves, update ready, and command palette — plus a **Visual Effects Library (25 VFX)** preview stage under **Settings → Motion & Effects**.
- **Startup Update Check & Popup Dialog:** Lowered startup check delay to `1500 ms`, always runs a fresh check when `autoCheck` is enabled, immediately surfaces cached newer releases, and opens a sanitized `Update Available` dialog with **Update Now**, **Remind Me Later**, and **Skip This Version** persistence (plus empty tag fallback and deduplicated `checkFinished` signals).
- **Default Companion Install, Auto-Trust & Accurate Status:** Added `bundledCompanionPackage()` and `installBundledCompanionByDefault()`, auto-trusting matching bundled `SHA256SUMS` binaries in `inspectCompanion()`, installing bundled companions automatically on server load/creation, pre-checking Quick Setup's companion option, dynamically reporting `server.endstone` / `server.minecraft` compatibility for verified bridge (`Verified · <sdk>`) and supported Optimizer (`Compatible · <sdk>`) binaries, hiding `· vunknown` when version metadata is absent, and stopping hardcoded `0.11.17` in `UpdateRegistry`.
- **Reliability & Bug Fixes:** Fixed interrupted-fade button freeze / invisible `NotificationCenter` click-blocker and lingering `QGraphicsOpacityEffect` cleanup (`AnimationEngine`, `HideCancellationFilter`, `stopAll`, `PageTransition`/`FeedbackParticles` failsafe timers, portal `Install All` re-enable on cancel/error), capped infinite Companion reconnect loops (`12` initial / `6` post-connect attempts) with manual `Retry` (aborting stale sockets first), and ignored drag-off button releases / already-active tab clicks for VFX.

[v1.6.0 Release Notes](docs/release-notes.md)

## 1.5.0 — Community Add-On Portals (MCPEDL & CurseForge)

- **MCPEDL Add-Ons Portal (`Content → MCPEDL`):** Original Apache-2.0 client for `https://api.mcpedl.com/api/submissions` with live search, sorting (`latest`, `popular`, `popular-week`, `popular-month`), quick-search chips, client-side category filtering (`All Add-Ons`, `Add-Ons`, `Texture Packs`, `Maps & Worlds`, `Scripts`), cached banner thumbnails with category/rating/download overlays, multi-file **Available Files** modal with **Install All Files**, legacy `edge.mcpedl.com` → `edge.forgecdn.net` HTTPS rewrite, and deduplicated **Load More Add-Ons** pagination.
- **CurseForge Bedrock (`Content → CurseForge`):** Original Apache-2.0 CurseForge API v1 client (`gameId=78022`, `classId` `4984`/`6929`/`6913`/`6940`, skins/`.jar` excluded, `sortField=6` for TotalDownloads) with inline BYO `x-api-key` setup panel (`Test Connection`, `Save & Connect`, `Get API Key…`, `Disconnect`), `ENDSTONE_CURSEFORGE_API_KEY` env fallback, external-browser fallback for author-restricted downloads, `/v1/mods/{id}/files?pageSize=20` file picker, and remote pagination. No API keys are hardcoded or exported in diagnostics.
- **Extension Manager & Store (`Content → Extensions`):** Redesigned responsive card grid managing MCPEDL, CurseForge Bedrock, and Add-on Manager & Import Center with dynamic tab visibility, health badges (`Active Tab`, `API Key Needed`, `Disabled`, `Available`), cache refresh, repair, sanitized diagnostics, and install/uninstall controls.
- **Safety & Import Pipeline:** Strict HTTPS-only URL & redirect guards (blocking localhost, private IPs, userinfo, and fragments), bounded metadata/thumbnail/package caches and downloads, optional SHA-256 verification, running-server guard, confirmation dialog with optional world activation, `CompatibilityEngine::scanArchiveFile`, transactional `inspectImport`/`applyImport`, and `ProvenanceReceipt` recording.

[v1.5.0 Release Notes](docs/release-notes.md)

## 1.4.0 — Modernization Release

- **Design System, Typography & Animations (Stages 1, 3, 4, 6):** Unified semantic design tokens, Dark/Light theme synchronization, bundled SIL OFL fonts (`Inter`, `Manrope`, `Outfit`, `Noto Sans`, `Noto Sans Arabic`, `JetBrains Mono`), shared `AnimationEngine`/`MotionController` with reduced-motion support, and smooth sidebar/tab/control/dialog transitions.
- **Dashboard, Monitoring & Health Report (Stages 2, 9):** Redesigned KPI cards and player roster with reconciled online player tracking and staleness guards, mtime-cached **Backup Readiness** hero badge, and **Server Health Report** with 0–100 health score and credential-redacted JSON/Markdown export (`net::redactCredentials` hardened for key-value secrets).
- **Performance & Navigation (Stage 9):** Added a 512-entry LRU manifest parse cache and $O(1)$ hash indexes in `CompatibilityEngine` (**2.05×–2.37×** warm speedup), bounded LRU ANSI/Bedrock style cache and fast-paths in `ConsoleDelegate`/`LogEntry` (**-20.5%** paint/sizeHint, **-12.0%** parse), and lazy **`Ctrl+K` Command Palette**.
- **Dialogs, Alerts, Compatibility & Audio (Stages 5, 7, 8):** Centralized `NotificationService`/`NotificationCenter` with desktop notifications, static **Compatibility Intelligence Engine**, typed priority/severity-preserving **Sound Effects System**, and Stage 8 removal of legacy Marketplace/LeviCatalogue/CurseForge providers in favor of a clean contributor boundary.
- **Stage 10 Integration & Optional EndKeep v0.7.0:** Fixed Dark/Light theme propagation from `WorldsWorkspace` to `MaintenancePage` (Backups & Scheduler) and added an optional, opt-in recommendation card for **EndKeep v0.7.0** (independent third-party Endstone plugin, **Created and maintained by ReallocAll**, MIT License, https://github.com/ReallocAll/endkeep · https://github.com/ReallocAll/endkeep/releases/tag/v0.7.0) with strict HTTPS origin, dual SHA-256 verification, server-only Python detection, running-server guard, rollback on fresh-install failure, and recursive backup repository separation.

[v1.4.0 Release Notes](docs/release-notes.md) · [Stage 10 Report](docs/modernization/stage10-report.md) · [Stage 9 Benchmarks](docs/modernization/stage9-benchmark-results.md)

## 1.3.1 — Quality of Life Update

- Keep the sidebar highlight aligned with the selected destination on startup and after layout changes. Preserve distinct focus and hover visuals, and reject invalid subsection routes before switching content.
- Route application update actions to Settings → Updates. Show animated progress, support cancellation and retry, and verify the matching package before requesting installation and restart.
- Add a Companion for Endstone 0.11.18 / BDS 1.26.71.1 alongside the Endstone 0.11.17 / BDS 1.26.70.3 package. Endstone Optimizer keeps its existing supported pairing.

[Patch release notes](docs/v1.3.1-release-notes.md) · [Updater verification](docs/v1.3.1-updater-verification.md) · [Runtime compatibility](docs/v1.3.1-runtime-compatibility.md)

## 1.3.0 — The Experience Update

- **Navigation & Content Speed:** Fixed transient flashing windows during tab switching and moved Content scanning onto shared asynchronous background snapshots.
- **Dashboard, Performance & UI Redesign:** Added a first-time Welcome view, Quick Actions strip, explicit Health badge, collapsible Live Console Preview, and persisted `Customize` menu; simplified Performance Overview with a 6-card KPI strip (explicit Server vs. Manager CPU/RAM), embedded Live–24h graph, and collapsible `Advanced Diagnostics`; fixed Light-mode sidebar `Active Server` contrast; added favorite server pinning with unsaved-edit switch guard; clarified Configuration save/discard actions; and added an explicit Windows Firewall UDP helper to the Server Creation Wizard.
- **Design System, Bold Typography & Native Animations:** Rebuilt Dark (obsidian neutral) & Light themes with Endstone Purple default + 7 accent presets and contrast-guarded custom color picking; bundled 6 offline SIL OFL 1.1 fonts (bold Inter default + JetBrains Mono console) with local `.ttf`/`.otf`/`.ttc`/`.otc` importing and live previews; added unified native animations with `Off`/`Reduced`/`Balanced`/`Ultra` tiers, speed scaling, OS reduced-motion awareness, adaptive performance safeguard, and zero `QGraphicsOpacityEffect` surfaces.
- **Updates Hub (`Settings → Updates`):** Added live upstream checks for Endstone Manager, Endstone (GitHub & PyPI), Microsoft Bedrock Dedicated Server, LeviLamina, Companion Bridge, and Endstone Optimizer, plus safe Manager self-updates (`EndstoneManagerUpdater`), paired server runtime upgrades with verified backups/rollback, Release History, and a sanitized What's New dialog.
- **Native Marketplace & Compatibility Repair:** Added native MCPEDL catalog browsing and direct downloads, improved CurseForge Bedrock class filtering (`4984`/`6913`/`6929`/`6940`) and file selection, added PlayFab Catalog V2 support, rebuilt the 7-card Extensions hub with sanitized diagnostics, and fixed false incompatible badges on Bedrock add-ons.
- **Memory & Idle CPU Optimization:** Switched bundled variable fonts to on-demand loading (reducing desktop RSS by `33.9–39.0 MiB`), capped hero/sidebar backdrop decode sizes, skipped hidden Dashboard detail formatting and duplicate QSS reparsing, and relaxed idle polling to `1000 ms` coarse timers only when no servers are running (keeping exact `250 ms` precision telemetry whenever a server runs) — achieving **`83.5 MiB` warm WS** and **`0.39%` single-core (`0.03%` host) steady idle CPU**.
- **Release Verification:** Passed `34/34` CTest + `2/2` companion tests, physical Windows desktop multi-DPI sweep (`100%–200%`), **real Bedrock Dedicated Server `1.26.70.3` 20-package add-on activation & rollback**, live Endstone `0.11.16` companion version-guard boot, matched startup/idle benchmarks vs. `v1.2.0`/`v1.1.0`, and security/privacy audit.

[v1.3.0 Release Notes](docs/v1.3.0-release-notes.md) · [Final Polish](docs/v1.3.0-stage6.1-final-polish.md) · [Benchmarks](docs/v1.3.0-benchmarks.md) · [Security Audit](docs/v1.3.0-security-audit.md) · [Compatibility Verification](docs/v1.3.0-compatibility-verification.md)

## 1.2.0 — The Simplicity Update

- **Phase 1 (Navigation & Visual System):** Consolidated sidebar into 8 primary destinations (`Dashboard`, `Servers`, `Console`, `Players`, `Performance`, `Content`, `Configuration`, `Worlds & Backups`) plus compact `Settings & Tools` menu, `WorkspaceKit` reusable cards/headers/tabs, legacy preference migration, and compact icon / Arabic RTL modes.
- **Phase 2 & 3 (Unified Marketplace & Content Cards):** Built native multi-provider Marketplace (`LeviMC`, `GitHub Releases`, `CurseForge`, `Bedrinth`, external `MCPEDL` portal), responsive plugin/mod/add-on cards, contextual plugin config editor, `SHA-256` provenance receipts, and built-in BDS pack filtering with `manifestHashes` & modified-vanilla-UUID detection.
- **Phase 4 & 5 (Interactive Configuration & Smart Setup / Network Doctor):** Added version-aware `ConfigSchema`, typed Configuration editor (`General`, `Gameplay`, `Network` + NetherNet fields, `Performance` presets, `Game Rules`, `Advanced`), 8-step `ServerWizard` (`Quick Setup` & `Advanced Setup`), and `NetworkDoctor` (RFC 1918/CGNAT classification, TCP/UDP port conflicts, elevated firewall plan preview, DuckDNS HTTPS integration).
- **Phase 6 (Performance & Multicore Revamp):** Added native Windows & Linux `MulticoreMonitor`, bounded 200-entry `LagIncidents`, Server vs. Manager attribution tiles, zoomable CSV-export charts, `WorldPreparation` dimension gating (`Overworld` supported; `Nether`/`The End` disabled), and `BenchmarkCenter`.
- **Phase 7 & 8 (Cross-Platform Companions, Lip & Compatibility Research):** Delivered Protocol v1/v2 HMAC IPC (`shared/companion/{Frame,Sha256}.hpp`), native Linux Endstone companion (`AF_UNIX` + `SO_PEERCRED` + Clang/`libc++`), native Windows LeviLamina companion transport (`levilamina-companion/`), reviewed `LipManager` dry-run/apply/rollback, `LoaderCapabilities` matrix, and Phase 8 C1–C5 compatibility bridge research + static PE64 inspector keeping unmodified third-party LeviLamina DLL execution disabled on Endstone.
- **Phase 9 & 10 (Advanced Management, Localization & Whole-App Optimization):** Delivered staged `LoaderMigration` & receipt-verified rollback, formal LeviLamina live DB backup guard, 9-category `UpdateRegistry`/`UpdateCenter`, `CommandSchema`, static `HookDiagnostics`, synchronized 87-key 12-language localization, Linux `1080 px` header layout polish, cached QSS compilation, single-pass `MainWindow` startup, bounded `ArtworkBackdrop` decoding, and updated GitHub Pages (`simplicity.html`).

[Roadmap](docs/v1.2.0-roadmap.md) · [Final validation](docs/v1.2.0-final-validation.md)

## 1.1.0 — The Surprise Update

- Added the Performance Optimization Center with schema-checked Optimizer v1.0.0 advisor report viewing/comparison, CPU topology and backup-backed hardware autotuning, add-on source inspection, Windows BRARCHIVE pack optimization, and experimental Overworld preparation controls.
- Added the Extensions and Import centers, the LeviMC Catalogue with bounded 7-day offline caching (and up to 16 thumbnails), the verified asynchronous HTTPS download queue with HTTP range pause/resume, and the Update Center.
- Added Windows x64 Lip 0.48.0 Quick Setup and managed launches for pinned LeviLamina 26.60.14 (Bedrock 1.26.60.6), while keeping original LeviLamina DLL compatibility on Endstone disabled and keeping the opt-in C++ source adapter experimental.
- Added read-only connection preflight, five confirmed-runtime game-rule controls with session readback, package dependency trees, sanitized F12 diagnostic exports, and twelve navigation languages (including Arabic RTL).
- Set 250 ms as the default telemetry sampling interval for new settings (`1,000 ms` minimum while minimized; existing intervals preserved), improved transition rendering to eliminate light-grey flashes, and verified two-pass authenticated Bedrock player join/quit tracking on Windows.
- Fixed offline backup type selection and verified restoration of a live Endstone database backup (live save holds remain disabled on LeviLamina).

[Verification checklist](docs/surprise-update-checklist.md) · [Validation report](docs/surprise-validation-report.md)

## 1.0.1

- Updated Quick Setup and the bundled Windows companion for Endstone 0.11.17 and Bedrock 26.70.
- Track world readiness separately from runtime initialization. Preserve the owned launcher during its built-in restart and diagnose invalid Endstone TOML.
- Added optional SHA-256 verified Optimizer installation and a read-only view of local advisor reports.
- Documented staged runtime upgrade, backup and rollback.

## 1.0.0

- Original obsidian and emerald branding, Windows installer and portable packages, and a Linux desktop launcher.
- First-launch setup, About, and optional update notifications from official GitHub Releases.
