# Endstone Manager v1.6.0

**Endstone Manager v1.6.0** refines motion, layout, and day-to-day reliability across the desktop app: **Fluent-Qt-inspired segmented pill tabs** with smooth sliding indicators, theme-preserving **Impeccable** layout cleanup, **25 pooled visual effects** with a live preview stage, an automatic **startup update popup dialog**, **default bundled Companion installation** with SHA-256 auto-trust, accurate **Bridge / Optimizer** compatibility badges, capped **Companion reconnect retries**, and fixes for interrupted-fade button freezes and Dashboard clipping.

## Highlights

- **Fluent-Qt Tabs & Impeccable Layout Polish:** Segmented rounded tab tracks with a sliding elevated active pill, centered 3 px bottom accent capsule (`OutBack(0.45)`), stationary hover washes (no hitbox jitter), immediate tab pill placement on dialog open, rounded `Players` / `Diagnostics` tabs, removed duplicate subheadings in **Content** and **Worlds**, consistent **Header → Tabs → Search → Content** ordering in **Configuration**, and a 3×2 **Quick Actions** grid on **Dashboard** fixing right-edge clipping at `1320×860`.
- **25 Pooled Visual Effects (`Settings → Motion & Effects`):** Zero-idle-CPU, click-through (`WA_TransparentForMouseEvents`), reduced-motion-aware overlay capped at 8 simultaneous effects, wired across server lifecycle, backups/verify/restore, companion link/drop, player events, tabs, pages, theme/accent switches, add-on installs, compatibility scans, critical alerts, clipboard copy, saves, updates, and command palette (with a soft radial `CommandPaletteAura` halo and feathered `PageArrivalGlow`). Includes a built-in **Visual Effects Library (25 VFX)** preview stage.
- **Startup Update Check & Popup Dialog:** Checks for updates `1.5 s` after launch whenever auto-check is enabled, surfaces cached newer releases immediately, and pops out a sanitized **Update Available** dialog with **Update Now**, **Remind Me Later**, and **Skip This Version**.
- **Default Companion Install & Accurate Status:** Automatically installs official SHA-256-verified bundled Companion bridges on compatible Endstone servers (and pre-checks Quick Setup's companion option), auto-trusts existing `plugins/` binaries matching bundled `SHA256SUMS`, updates `UpdateRegistry` to use the server's Endstone SDK, and displays concise `Verified · <sdk>` / `Compatible · <sdk>` badges with full runtime/BDS info in the card description instead of stale `Requires Runtime Verification` labels.
- **Key Bug Fixes:**
  - Eliminated invisible `NotificationCenter` click-blocking and lingering `QGraphicsOpacityEffect` traps when animations are interrupted or hidden mid-fade, plus failsafe cleanup timers on `PageTransition`/`FeedbackParticles` and `Install All` recovery on cancel/error.
  - Capped infinite Companion `Reconnecting` loops (`12` initial / `6` reconnect attempts) with a clear stopped state and clean manual `Retry` (aborting stale sockets first).
  - Omitted `· vunknown` on plugins/packs lacking version metadata, fixed drag-off button release ripples, and deduplicated startup update check signals.

## Supported Platforms

- **Windows x64** — Setup installer (`EndstoneManager-1.6.0-Windows-x64-Setup.exe`) and portable ZIP (`EndstoneManager-1.6.0-Windows-x64-Portable.zip`).
- **Linux x86-64** — Portable tarball (`EndstoneManager-1.6.0-Linux-x86_64.tar.gz`) with desktop launcher script.
- **Bundled Companions:** Endstone `0.11.17` and `0.11.18` companion bridges are included inside the Windows installer, Windows portable ZIP, and Linux tarball.

Verify all downloaded files against `SHA256SUMS`.

## Third-Party Attributions

- Design token values (motion durations, corner radii, elevation shadows) adapted from **Fluent-Qt** (`calvinhxx/Fluent-Qt`, MIT License).
- Layout/usability/motion craft principles informed by **Impeccable** (`pbakaus/impeccable`, Apache-2.0).
- See `THIRD-PARTY-NOTICES.txt` for full notices.
- Protected Minecraft Marketplace bundles and DRM decryption remain excluded.
