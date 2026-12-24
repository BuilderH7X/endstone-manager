# Endstone Manager — Stage 8/10 Modernization Report
**Stage 7 Audio Priority Fix + Legacy Marketplace & CurseForge Removal + Contributor Integration Boundary**

- **Branch:** `codex/modernization-stage8-marketplace-removal`
- **Stage 7 Baseline:** `codex/modernization-stage7-compatibility-audio` @ `408ae0cbe794976e4d98c61d387379e509d3dcb7`
  - Stage 7 Windows CI: `51438859640` (`completed | success`)
  - Stage 7 Linux CI: `51438859068` (`completed | success`)
- **Part A Audio Fix Commit (separate):** `c79210d` (`fix(audio): preserve typed sound event priority and severity`)
- **Local Clean Release Build & Tests:** `scripts/validate-local.ps1 -Clean` → **41/41 CTests passed (100%)**, `173.71 sec`, **0 new compiler warnings**, **0 stale MSB8064 warnings**
- **Binary Size Delta (Windows x64 Release):** `13,836,800` → `13,267,968` bytes (**`-568,832` bytes / `-4.1%`**)
- **Code Removed (Part B/C vs `c79210d`):** **15 files deleted**, **`43 files changed, 457 insertions(+), 8,411 deletions(-)`** (net **`-7,954` lines** before final docs)

## Status Summary
| Area | Status |
|---|---|
| Stage 7 typed sound priority & Stage 5 severity routing (`c79210d`) | `IMPLEMENTED AND VERIFIED` |
| Audio regression tests inspecting actual `SoundPlayRequest` | `IMPLEMENTED AND VERIFIED` |
| Physical speaker/headphone output playback | `IMPLEMENTED, NOT FULLY VERIFIED` (headless CI/offscreen) |
| Legacy `MarketplacePage` & `src/marketplace/*` removal | `INTENTIONALLY REMOVED` |
| Legacy `LeviCataloguePage` & `src/services/LeviCatalogue.*` removal | `INTENTIONALLY REMOVED` |
| Legacy CurseForge, MCPEDL & PlayFab provider removal | `INTENTIONALLY REMOVED` |
| Safe settings, credentials & route migration (`schemaVersion 2 → 3`) | `IMPLEMENTED AND VERIFIED` |
| Shared `net::HttpTransport` & `content::ProvenanceReceipt` extraction | `IMPLEMENTED AND VERIFIED` |
| ContentWorkspace 4-tab local redesign (`Plugins & Mods`, `Add-ons`, `Compatibility`, `Extensions`) | `IMPLEMENTED AND VERIFIED` |
| Stage 7 Compatibility Engine independence | `IMPLEMENTED AND VERIFIED` |
| Provider-independent contributor boundary (`ContentProviderBoundary.hpp` + guide) | `IMPLEMENTED AND VERIFIED` |
| Replacement Marketplace implementation | `DEFERRED TO A LATER STAGE` (separate contributor) |
| Original LeviLamina native DLL compatibility | `INTENTIONALLY NOT SUPPORTED` (remains disabled) |

## Part A — Audio Priority & Severity Routing Fix (`c79210d`)
- **Root Cause:** `SoundManager::playEvent()` discarded typed `soundEventCategory()` and `soundEventPriority()` by forwarding the asset path string into `play(const char*, bool)`. Because `CompatScanCritical` shared asset `"notifications/error"` with legacy `High` priority, critical compatibility events were downgraded to `High`. Similarly, `NotificationService::dispatchDelivery()` emitted `"notifications/error"` for critical alerts (losing `Critical` severity) and `"notifications/info"` (non-existent manifest asset; actual asset is `"notifications/notice"`).
- **Correction:**
  - Added `SoundManager::playInternal(...)` preserving explicit asset path, `SoundCategory`, `SoundPriority`, preview state, event ID, and timestamp override.
  - Updated `QtMultimediaSoundBackend` and `MockSoundBackend` so critical requests at the 4-voice cap preempt non-critical voices without overwriting another active critical voice.
  - Added service-level `alerts::AlertSoundCue` and `NotificationService::soundCueRequested(...)` (zero UI dependency), emitted once per delivered alert cue, and updated `MainWindow` to route strictly through typed `SoundEvent` values (no duplicate playback).
  - Verified in `phase30-modernization-stage7` inspecting recorded `SoundPlayRequest` fields directly (`41/41` passed).

## Part B/C — Complete Legacy Removal & Safe Migration
- Deleted 15 obsolete files (`src/marketplace/*`, `src/services/LeviCatalogue.*`, `src/ui/pages/MarketplacePage.*`, `src/ui/pages/LeviCataloguePage.*`, `tests/Phase10Marketplace.cpp`).
- Extracted `net::HttpTransport.{hpp,cpp}` (used by `UpdateEngine`) and moved `ProvenanceReceipt` persistence into `content::ContentProvenance.{hpp,cpp}`.
- Slimmed `ExtensionRegistry` to retain local `ExtensionId::AddonManager` only.
- Removed `--marketplace-test`, `--catalogue-test`, and `.github/workflows/linux.yml` `catalogue` step.
- Implemented `MainWindow::migrateObsoleteMarketplaceSettings(...)` removing only obsolete `marketplace/*`, `extensions/leviCatalogue`, and legacy provider registry keys without logging credentials or touching user servers/worlds/packs/plugins.
- Repository-wide case-insensitive audit confirmed **0** active user-facing Marketplace, LeviCatalogue, CurseForge, MCPEDL, or PlayFab integrations remain.

## Part D — Contributor Integration Boundary
- Added header-only [ContentProviderBoundary.hpp](../../src/content/ContentProviderBoundary.hpp) (`namespace content::provider`, empty `ContentProviderRegistry` with 0 built-in providers).
- Added [docs/contributing/content-provider-integration.md](../contributing/content-provider-integration.md) specifying C++20/Qt6/CMake conventions, local install & `CompatibilityEngine` handoff, async/cancellation requirements, TLS/archive/credential security, Apache-2.0 / no-GPL-copying provenance rules, and minimum testing contract.

## Screenshots Inspected
All 6 screenshots in `runs/modernization-stage8/screenshots/` (`01-content-plugins-dark.png` through `06-content-narrow.png`) passed visual inspection cleanly.

## Stop Point
Cross-platform Windows and Linux CI runs are tracked on `codex/modernization-stage8-marketplace-removal` after push. **STOPPING before Stage 9 awaiting owner authorization.**
