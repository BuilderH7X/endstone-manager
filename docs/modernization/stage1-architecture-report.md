# Endstone Manager — Stage 1 Architecture Report

> **Branch:** `codex/modernization-stage1` (branched from `origin/main` @ `b22d55534e6d22668e0c3d828fd92b4aac8e566b`, stable `v1.3.1`)
> **Technology Stack:** Native C++20, Qt 6 Widgets (`6.12.1` release target, `>= 6.5` minimum), CMake, Apache-2.0
> **Separate Project:** Endstone Optimizer (`C:/Users/crash/source/endstone-optimizer`) is completely untouched.

## 1. Existing Architecture
Endstone Manager uses a clean modular native desktop structure compiled via CMake (`CMakeLists.txt`):
- **Entry & Lifecycle:** `src/main.cpp` initializes `QApplication` (`Fusion` style), `TypographyManager::instance().initialize()`, `InterfaceTranslator`, `Diagnostics`, `TopLevelWindowGuard`, and `MainWindow`.
- **Main Shell (`src/ui/MainWindow.*`):** Frameless native window (`1320×900`, min `940×620`) with custom titlebar, `Sidebar` (8 primary destinations: `Dashboard`, `Servers`, `Console`, `Players`, `Performance`, `Content`, `Configuration`, `Worlds & Backups`), compact bottom `Settings & Tools` menu, `QStackedWidget` lazy page instantiation, `PageTransition` overlay, and toast notification bar.
- **Core Services:** `ServerManager`, `ServerProcess`, `MonitoringService` (background worker sampling via `QtConcurrentRun`, bounded `7,201`-sample ring, disk scanner), `CompanionConnection`, `BedrockQuery`, `UpdateEngine` / `SelfUpdater` / `RuntimeUpdater`, `ContentInventory`, `Configuration`, `Backups`, `WorldDatabase`, `Diagnostics`, `SoundManager`.
- **Packaging:** Qt resource bundles (`interface`, `translations`, `sound_effects`, `fonts`), Windows MSVC + `windeployqt` installer/portable + `EndstoneManagerUpdater`, Linux AppImage/distribution packaging.

## 2. Existing UI Components
- **Design & Styling:** `DesignTokens.hpp`, `Theme.hpp`/`.cpp`, `resources/styles/interface.qss` (tokenized with `@BACKGROUND@`, `@CARD@`, `@ACCENT@`, etc., cached by theme key).
- **Typography:** `TypographyManager.hpp`/`.cpp` with 6 bundled SIL OFL 1.1 variable fonts (`Inter`, `Manrope`, `Outfit`, `Noto Sans`, `Noto Sans Arabic`, `JetBrains Mono`) and user-imported custom fonts (`.ttf`, `.otf`, `.ttc`, `.otc`).
- **Reusable Widgets:** `Controls.*` (`ActionButton`, `ToggleSwitch`, `StatusDot`), `WorkspaceKit.*` (`StatusBadge`, `PageHeader`, `SectionTabs`, `ContentCard`, `EmptyState`, `SettingsRow`, `ExpandableSection`, `SkeletonCard`, `InlineNotice`), `Sidebar.*`, `Artwork.*`, `PerformanceGraph.*`, `FeedbackParticles.*`, `SoundManager.*`.
- **Workspaces & Pages:** 30+ page/dialog implementations under `src/ui/pages/`.

## 3. Existing Animation Implementation (Before Stage 1)
Prior to Stage 1, motion existed via `MotionController` (preferences, quality levels `Off`/`Reduced`/`Balanced`/`Ultra`, OS reduced-motion detection on Windows, frame timing stats, adaptive fallback) and `PageTransition`, **plus isolated per-widget `QVariantAnimation`/`QPropertyAnimation` members** inside `ActionButton`, `ToggleSwitch`, `StatusDot`, `SectionTabs`, `ContentCard`, `ExpandableSection`, `SkeletonCard`, `Sidebar`, `Dashboard`, and `MainWindow`.
- **Gap:** There was **no centralized `AnimationEngine`** managing per-`(target, propertyKey)` interruption/replacement, reusable fade/slide/color/scalar/height/parallel/sequential/stagger/toast primitives, or automatic `QGraphicsOpacityEffect` attach-on-fade / detach-on-complete cleanup.

## 4. Current Font Implementation
- `Inter` (`Inter-Variable.ttf`, SIL OFL 1.1) is the default app font; `JetBrains Mono` (`JetBrainsMono-Variable.ttf`, SIL OFL 1.1) is the default console font.
- `Noto Sans` and `Noto Sans Arabic` provide multilingual fallback.
- All 6 variable fonts are embedded in the Qt `fonts` resource bundle (`CMakeLists.txt:221-229`) and attributed in `resources/fonts/ATTRIBUTION.md` + `licenses/Fonts-SIL-OFL-1.1.txt`.
- **Stage 1 check:** Confirmed `TypographyManager::applyToApplication()` runs at startup in `main.cpp:76` and sets `qApp->setFont(effectiveAppFont(prefs_))` with fallback chains for missing/invalid families.

## 5. Theme Architecture & Visual Inconsistencies Found
- **Root cause of light-grey flash on Dark theme:** `Theme::apply(QWidget *root)` in `src/ui/themes/Theme.cpp:161-177` calls `root->setPalette(palette)` **only on `MainWindow`**, leaving `QApplication::palette()` at Fusion's default light-grey `#F0F0F0`! Newly constructed `QDialog`, `QMenu`, `QToolTip`, and popup widgets briefly display `#F0F0F0` before QSS polishing finishes.
- **Missing semantic tokens:** `Theme` lacked centralized `secondaryBackground`, `elevatedSurface`, `separator`, `success`, `secondaryAccent`, `pressed`, `focus`, `disabled`, `graphPrimary`, `graphSecondary`, `graphGrid`.
- **Missing component/motion profile tokens:** `DesignTokens.hpp` lacked `design::components` (heights, border widths, sidebar widths) and `design::motion::Profile` factories.
- **PageTransition backing surface:** `PageTransition` used `Qt::WA_NoSystemBackground` and slid the outgoing pixmap horizontally without filling background underneath, risking transient background exposure.
- **Hardcoded colors/radii in places:** `StatusBadge::applyStyle()`, `InlineNotice::setAppearance()`, and `Dashboard` progress bars rebuild inline QSS strings rather than drawing from semantic tokens.

## 6. Existing Performance Characteristics
- `Theme::apply()` caches compiled QSS (up to 16 entries) keyed by theme + typography signature — fast after initial hit.
- `MonitoringService` runs process sampling off the GUI thread via `QtConcurrentRun` with bounded `7,201`-sample ring buffer.
- `ActionButton`, `ToggleSwitch`, `Sidebar` use custom `paintEvent` instead of per-frame QSS replacement — good baseline pattern to extend to `ContentCard` and other widgets.
- Baseline build/test results and Stage 1 before/after measurements are recorded in the Stage 1 Final Report.

## 7. Current Monitoring Update Architecture
- `MonitoringService` emits `sampled()`, `gameplaySampled(id)`, `storageChanged()`, `preferencesChanged()`, `advisory(text)`.
- `ServerProcess` emits `stateChanged()`, `tick()`, `metadataChanged()`, and relays `CompanionConnection::playerCountChanged`, `CompanionConnection::playerEvent`, and `BedrockQuery::changed`.
- **Stage 1 bug fixes in `Dashboard.cpp`:**
  1. `CompanionConnection::playerEvent` updated `activity()` only — **not `updatePlayerCount()`**.
  2. `Dashboard::updatePlayerCount()` dropped live `companion().onlinePlayers()` whenever `data->gameplayHistory.empty()` (lines 769–770).
  3. `renderTimer_` coalesced at `100 ms` (tightened to `50 ms` for snappier telemetry delivery without polling).

## 8. Existing Bugs Identified
1. Light-grey Fusion `#F0F0F0` flash on newly opened dark-theme dialogs/menus/tooltips (`Theme::apply` missing `QApplication::setPalette`).
2. `Online Players` not updating immediately on `playerEvent` or before first `gameplayHistory` entry.
3. Missing centralized `AnimationEngine` interruption/replacement for concurrent property animations.
4. `ContentCard` lacked smooth hover color transition; `ExpandableSection` duplicated height-animation logic.
5. `PageTransition` used un-filled backing surface during slide-out.

## 9. Components Suitable for Reuse
`DesignTokens.hpp`, `Theme`, `TypographyManager`, `MotionController`, `PageTransition`, `ActionButton`, `ToggleSwitch`, `StatusDot`, `SectionTabs`, `ContentCard`, `ExpandableSection`, `SkeletonCard`, `InlineNotice`, `Sidebar`, `PerformanceGraph`, `MonitoringService`, `Diagnostics`, `TopLevelWindowGuard`.

## 10. Components Needing Enhancement / Later Replacement
- **Stage 2:** `Dashboard` layout & cards (feature-preservation matrix ready).
- **Stage 3–6:** Application-wide rollout of `AnimationEngine` across all screens/tables/dialogs/console/settings.
- **Stage 7:** Content compatibility diagnostics upgrade (`BedrockPacks`, `Plugins`, `DependencyGraph`, `ContentInventory`).
- **Stage 8:** Safe removal of existing CurseForge & Marketplace implementation (`src/marketplace/*`, `MarketplacePage`, `LeviCataloguePage`).

## 11. Risks & Dependencies
- Qt6 `QGraphicsOpacityEffect` allocates offscreen surfaces if left attached — mitigated in `AnimationEngine::fade` by clearing `setGraphicsEffect(nullptr)` on completion at opacity `>= 0.999`.
- High-frequency console logs and large tables must never animate per-row/per-line.
- All new tokens/animations must preserve existing Phase 1–23 automated tests and Windows/Linux packaging.

## 12. Recommended Modernization Architecture
```text
DesignTokens.hpp  ──►  Theme (dark/light/7 presets + QApplication::setPalette sync)
       │
       ▼
TypographyManager (Inter default + JetBrains Mono console + OFL fallbacks + custom import)
       │
       ▼
MotionController (preferences, quality, OS reduced-motion, adaptive frame telemetry)
       │
       ▼
AnimationEngine (per-(target, key) lifecycle, fade/slide/scalar/color/height/groups/stagger/dialog/toast)
       │
       ▼
Controls / WorkspaceKit / Sidebar / PageTransition / Pages (Stages 2–6 rollout)
```
