# Endstone Manager v1.7.0

**Endstone Manager v1.7.0** brings **LeviLamina-grade (and smoother) animations & transitions** natively to Qt 6, a **seamless, dynamic, auto in-app updater** (no Setup wizard window required!), and **dramatically faster parallel CI builds** with MSVC `/MP`, Qt caching, and Linux `ccache`.

## Highlights

- **LeviLamina-Grade Motion & Transitions (Obsidian/Purple Theme Preserved):**
  - **Cinematic `PageTransition`:** Outgoing frame scales down (`1.0 → 0.974`), glides diagonally, fades cleanly, and sweeps a soft accent-tinted shimmer edge across the cut (gracefully degrades to clean fade under Reduced Motion).
  - **Spring Card Stagger Across Every Page & Tab:** Shared `PageTransition::scheduleCardSettle()` lifts and settles non-nested top-level cards with `OutBack` spring overshoot (`cardEntranceMs = 340`, `cardEntranceStaggerMs = 36`, up to 10 cards per switch).
  - **Tactile Controls & Live Glows:** Painted `0.962×` (`ActionButton`) / `0.92×` (`IconButton`) press bounce with fixed hitboxes (zero edge flicker), accent hover glow rims and diagonal sheen sweeps, `180°` hover / `+180°` press icon spin on refresh/restart buttons, glowing `TabIndicatorBar` bloom with `OutBack(0.65)` spring pill, dual expanding `StatusDot` pulse beacons when running, and subtle `135°` surface gradients on `ContentCard`.
- **Seamless Dynamic In-App Auto-Updater (Zero Setup Window):**
  - **One-Click Update Inside the Popup Dialog:** Clicking **Update Now** in the startup **Update Available** dialog now downloads, fetches `SHA256SUMS`, verifies integrity, stages, and restarts **directly inside the dialog** with a live animated progress bar, transfer speed, ETA, cancel support, and a brief auto-restart countdown — no detour to Settings → Updates and no Setup wizard window.
  - **Silent Headless Windows Installer Upgrades:** `EndstoneManagerUpdater` now runs Windows Setup updates with `/VERYSILENT /SUPPRESSMSGBOXES /SP- /NOCLOSEAPPLICATIONS /NORESTART` (`SW_HIDE`) and waits for locked EXE handles to release before updating and auto-relaunching.
  - **Real Background Auto-Download:** Enabling **Automatically download future updates in the background** (either in the popup or in **Settings → Updates**) silently pre-downloads and SHA-256 verifies new official releases so you can apply them in one click (`Restart to Install`).
  - **Safe Server Handling & Quick Settings Button:** Never kills live Minecraft servers without explicit approval (offers **Stop Servers & Restart** when servers are running). Added a one-click **Update & Restart** button alongside the manual **Download Update** review flow in **Settings → Updates**.
- **Faster Windows & Linux CI:**
  - Enabled MSVC `/MP` parallel compilation in `CMakeLists.txt`.
  - Decoupled Windows `build` and `companion` jobs to run **in parallel**, added a lightweight `package` job, cached the Qt `6.12.1` MSVC kit via `actions/cache@v4`, and trimmed duplicate `benchmark`/`cadence` runs on non-dispatch builds.
  - Added Linux `ccache`, switched hardcoded `--parallel 3` to full `--parallel`, and trimmed non-dispatch `benchmark`/`cadence` runs.

## Supported Platforms

- **Windows x64** — Setup installer (`EndstoneManager-1.7.0-Windows-x64-Setup.exe`) and portable ZIP (`EndstoneManager-1.7.0-Windows-x64-Portable.zip`).
- **Linux x86-64** — Portable tarball (`EndstoneManager-1.7.0-Linux-x86_64.tar.gz`) with desktop launcher script.
- **Bundled Companions:** Endstone `0.11.17` and `0.11.18` companion bridges are included inside all official packages.

Verify all downloaded files against `SHA256SUMS`.

## Third-Party Attributions

- Design token values (motion durations, corner radii, elevation shadows) adapted from **Fluent-Qt** (`calvinhxx/Fluent-Qt`, MIT License).
- Layout/usability/motion craft principles informed by **Impeccable** (`pbakaus/impeccable`, Apache-2.0).
- Motion choreography inspiration drawn from modern launcher UX (`LeviLamina_Server_Manager`); all Qt 6 implementation code is original under Apache-2.0.
- See `THIRD-PARTY-NOTICES.txt` for full notices.
- Protected Minecraft Marketplace bundles and DRM decryption remain excluded.
