# Endstone Manager v1.7.2

**Endstone Manager v1.7.2** brings **glowing LeviLamina-style toggle switches**, **smooth unhurried tab & card animations** (zero purple glint and completely silent UI clicks), a **dedicated inline `Settings` sidebar tab**, a **redesigned `Multicore` view**, a **full-width `Worlds` detail panel & `World Options` modal**, and **window-wide drag-and-drop content auto-detection**.

## Highlights

- **Glowing LeviLamina-Style `ToggleSwitch` & Dropdown Polish:**
  - Redesigned `ToggleSwitch` pills (`46×26`) with soft accent outer halos, gradient active tracks, pure-white shadowed thumbs with press stretch, and smooth `280ms` ease-out transitions.
  - Polished rounded dropdown popups (`QComboBox QAbstractItemView`) with comfortable item padding and crisp hover/selected states.
- **Smooth, Unhurried Animations (Zero Purple Glint):**
  - Switched page transitions and card entrances to an unhurried `cubic-bezier(0.16, 1, 0.3, 1)` curve (`360ms` page glide, `420ms` staggered card rise + fade-in settle).
  - Removed the purple sheen edge across tab transitions completely.
- **Silent UI Interactions:**
  - Silenced all button, toggle, tab, hover, expand/collapse, and dialog click/beep sounds (migrating `SoundSettings` to schema v3) while preserving real server lifecycle and alert audio cues.
- **Dedicated Inline `Settings` Sidebar Tab:**
  - Added `Settings` directly beneath `Worlds & Backups` in the sidebar, hosting `General & Appearance`, `Typography`, `Motion & Effects`, `Alerts & Notifications`, `Sound & Audio`, and `Updates` inline with zero bottom-left menu popup.
- **Redesigned `Multicore` Performance Tab:**
  - Added a 4-card KPI strip (`Host CPU`, `CPU Topology`, `Server Process`, `Priority & Affinity`), taller `Core 0..N` cards with gradient load bars, and a clean 2-column `Process Affinity & Priority` card with an `All cores` button.
- **Redesigned `Worlds` Panel & LeviLamina-Style `World Options` Modal:**
  - Replaced the cramped world summary with a full-width rounded hero banner (`WorldBanner`), 2×3 stat tile grid (`Storage`, `Behavior Packs`, `Resource Packs`, `Safety Snapshots`, `Game Mode`, `Difficulty`), side-by-side `World Folder` / `Last Modified` metadata card, and a bottom-anchored 2×3 action deck.
  - Added the 4-tab **World Options** modal (`Gameplay`, `Generation`, `Network`, `Mechanics`) with `Players Sleeping %` slider + presets, clickable `ToggleSwitch` rule cards, selectable `World Type` and `Transport` cards, atomic offline `server.properties` commits, and live `gamerule` application when running.
- **Window-Wide Drag-and-Drop Auto-Detection:**
  - Drop `.mcaddon`, `.mcpack`, `.mcworld`, `.mctemplate`, `.zip`, `.whl`, `.dll`, `.so`, or unpacked pack/world folders anywhere onto the window to auto-detect content type and route straight to `Content → Import`.
- **Cleaner UI (No Static Educational Banners):**
  - Removed static info boxes across Dashboard, Compatibility, Worlds Recovery, Multicore, Benchmarks, and Updates (showing only real errors, offline states, and required warnings).
- **Fixes:**
  - Fixed an unparented notice widget in `WorldsWorkspace` that caused a teardown crash on exit (`phase8-maintenance`).

## Supported Platforms

- **Windows x64** — Setup installer (`EndstoneManager-1.7.2-Windows-x64-Setup.exe`) and portable ZIP (`EndstoneManager-1.7.2-Windows-x64-Portable.zip`).
- **Linux x86-64** — Portable tarball (`EndstoneManager-1.7.2-Linux-x86_64.tar.gz`) with desktop launcher script.
- **Bundled Companions:** Endstone `0.11.17` and `0.11.18` companion bridges are included inside all official packages.

Verify all downloaded files against `SHA256SUMS`.

## Third-Party Attributions

- Design token values adapted from **Fluent-Qt** (`calvinhxx/Fluent-Qt`, MIT License).
- Layout and usability craft principles informed by **Impeccable** (`pbakaus/impeccable`, Apache-2.0).
- See `THIRD-PARTY-NOTICES.txt` for full notices.
