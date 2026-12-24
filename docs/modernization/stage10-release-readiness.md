# Stage 10 — Release Readiness & Packaging Audit

## 1. Packaging & Installer Checklist

- [x] **No EndKeep bundling:** Checked `CMakeLists.txt`, `installer/EndstoneManager.iss`, and `installer/copy-notices.ps1` — no EndKeep source, wheel, or assets are packaged.
- [x] **No removed Marketplace assets:** Stage 8 removed all 15 legacy Marketplace/LeviCatalogue/CurseForge files; Stage 10 reintroduces none.
- [x] **Fonts packaged:** All 6 SIL OFL variable fonts (`Inter`, `Manrope`, `Outfit`, `Noto Sans`, `Noto Sans Arabic`, `JetBrains Mono`) are embedded via Qt resources (`fonts`).
- [x] **Audio assets packaged:** `resources/audio/*.wav` and `manifest.json` are embedded via Qt resources (`sound_effects`).
- [x] **User data preserved on upgrade/uninstall:** `installer/EndstoneManager.iss` writes only to `{app}` (`{localappdata}\Programs\Endstone Manager`) and does not delete `%LOCALAPPDATA%\EndstoneManager`, server worlds, or backup repositories on uninstall.
- [x] **Notices & attribution:** `installer/copy-notices.ps1` copies `LICENSE`, `NOTICE`, `BRANDING.md`, `THIRD-PARTY-NOTICES.txt`, `CHANGELOG.md`, `README.md`, and font/audio/artwork attributions.
- [x] **Git hygiene:** `main`, release tags, Stages 1–9 branches, `src/content/ContentProviderBoundary.hpp`, and `endstone-optimizer` untouched.

## 2. Release Gate Status

- **Do NOT merge, tag, or publish automatically.** Branch `codex/modernization-stage10-finalization` awaits explicit owner approval.
- **Known pre-release limitations (documented honestly):**
  - Offscreen automated tests (`QT_QPA_PLATFORM=offscreen`) do not measure physical GPU/DWM composition frame times or real audio hardware output latency.
  - EndKeep v0.7.0 installation/rollback was verified via deterministic mocks and checksum tests; live runtime `/backup` command verification against a real Endstone `0.11.x` server remains recommended prior to marketing live auto-install as field-tested.
  - Original LeviLamina third-party DLL compatibility bridge remains intentionally disabled/deferred.
