# Sound Effects System — Design Specification

## 1. Overview
Stage 7 refactors the existing centralized `SoundManager` (`src/ui/components/SoundManager.{hpp,cpp}`) into a typed, testable, non-blocking audio subsystem while preserving all existing public entry points (`play(const char*, bool)`, `feedback(QWidget*, const char*)`, `settings()`, `reload()`, `toggleMute()`, `available()`).

## 2. Backend Abstraction (`ISoundBackend`)
- `QtMultimediaSoundBackend` (compiled when `ENDSTONE_HAS_MULTIMEDIA` is defined):
  - Asynchronous default output device discovery via `QtConcurrent::run(&QMediaDevices::defaultAudioOutput)`.
  - Hot-swap monitoring via `QMediaDevices::audioOutputsChanged`.
  - Bounded LRU voice cache (`kMaxCachedVoices = 20`) and simultaneous voice limit (`kMaxSimultaneousVoices = 4`) with `Critical` priority preemption.
  - Skips device initialization safely in `Diagnostics::safeMode()` or `offscreen` platform sessions.
- `NullSoundBackend`: Clean fallback when Qt Multimedia is unavailable.
- `MockSoundBackend`: Deterministic test backend supporting simulated availability, backend failures, asset verification, active voice count saturation, and call recording.

## 3. Typed Events, Categories & Policy
- **10 Categories (`SoundCategory`):** `Interface`, `Navigation`, `Dialogs`, `Success`, `WarningsErrors`, `ServerLifecycle`, `Alerts`, `BackgroundOps`, `Compatibility`, `Players`.
- **4 Priorities (`SoundPriority`):** `Low` (80 ms cooldown), `Normal` (120 ms), `High` (600 ms), `Critical` (1000 ms, allowed past normal voice cap).
- **53 Typed Events (`SoundEvent`):** Every event maps deterministically to one of the 54 original procedural WAV assets listed in `resources/audio/manifest.json` (verified by automated test).
- **Playback Guards:** Master enable, mute (`Ctrl+Shift+M`), `"silent"` pack, quiet mode (Do Not Disturb), quiet hours schedule, minimized-window suppression (unless `playWhenMinimized`), per-category enable, effective volume (`master * category / 10000`, ×0.65 for Minimal pack), global 65 ms UI rate limit, and per-asset cooldown. `preview=true` intentionally bypasses mute, quiet mode, and cooldown for testing.

## 4. Settings Persistence (`SoundSettings`)
- Schema version `2`, stored under `QSettings` group `audio`.
- Legacy v1 settings are migrated cleanly (`volume == 0` maps to `categoryEnabled = false` with default slider volume preserved).
- Hover sounds (`hoverEnabled`) default to **off (`false`)**.
- `Players` category defaults to **off (`false`)** to avoid join/leave noise.

## 5. Audio Asset Provenance & Licensing
- All 54 bundled `.wav` files under `resources/audio/` are original synthesized 24 kHz mono 16-bit PCM clips generated procedurally by `tools/generate_sounds.py` with zero third-party samples.
- See `resources/audio/ATTRIBUTION.md` and `resources/audio/manifest.json`.

## 6. Settings UI (`SoundSettingsPage`)
- Integrated into **Settings & Tools → Application Settings → Sound & Audio** (`"audio"` tab).
- Displays live backend/device status badge, master enable/mute/volume/preview, sound pack selector (`Endstone`, `Minimal`, `Voxel`, `Silent`), quiet mode & schedule, minimized playback, hover toggle (off by default), independent per-category toggle/volume/test controls, bundled clip tester, and **Restore Audio Defaults**.
- Legacy `SoundManager::settings()` modal dialog remains preserved and updated to the v2 settings model.

## 7. Known Limitations
- Automated testing verifies policy, routing, volume scaling, cooldowns, voice caps, persistence, and error handling via `MockSoundBackend`; physical speaker/headphone output is not exercised in headless CI/offscreen environments.
