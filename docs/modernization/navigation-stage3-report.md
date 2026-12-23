# Endstone Manager — Stage 3/10 Navigation, Sidebar & Shell Report

**Branch:** `codex/modernization-stage3-navigation`  
**Base Commit (Stage 2):** `f7b1a64`  
**Architecture:** Native C++20, Qt 6 Widgets (`6.12.1` release target), CMake, Apache-2.0

---

## 1. Previous Navigation Architecture
- `Sidebar` (`src/ui/components/Sidebar.cpp`) owned two standalone `QPropertyAnimation` members (`widthAnimation_`, `indicatorAnimation_`) and applied per-theme `setStyleSheet(...)` to a plain `QWidget` selection indicator.
- `NavigationButton` owned its own `QVariantAnimation hoverAnim_`, jumped abruptly between expanded/collapsed text modes without label opacity fading, and changed text color instantaneously without animation.
- `SectionTabs` (`src/ui/components/WorkspaceKit.cpp`) owned a raw `QPropertyAnimation indicatorAnim_` and applied `setStyleSheet(...)` on every tab switch.
- Workspace tabs (`PerformanceWorkspace`, `ContentWorkspace`, `ConfigurationWorkspace`, `WorldsWorkspace`, and `Application Settings`) switched `QStackedWidget` pages abruptly with zero transition.

## 2. New Navigation Architecture
- All navigation animations route exclusively through Stage 1's centralized `AnimationEngine` and `MotionController` using new `design::motion` profiles in [DesignTokens.hpp](file:///C:/Users/crash/source/endstone-manager/src/ui/themes/DesignTokens.hpp): `navigationHover()`, `sidebarToggle()`, `tabIndicator()`, and `workspaceTab()`.
- Zero duplicate animation frameworks, zero per-frame stylesheet recalculation, and zero per-frame icon asset reloads.

## 3. Sidebar Expand/Collapse Implementation
- Width transitions (`220 px` ↔ `62 px`) run via `AnimationEngine::animateScalar(this, "sidebarWidth", ...)` with mid-flight interruption and reversal from the exact current width.
- `syncCollapseControls()` hides expanded header/server-text labels during collapse to guarantee zero clipping mid-flight, preserves tooltips when collapsed, persists `sidebar/compact` with `QSettings::sync()`, and cancels cleanly on `hideEvent`.

## 4. Navigation Button Animations
- Hover (`"navHover"`), press (`"navPress"`), and active/inactive text color (`"navText"`) animate via `AnimationEngine` using semantic `Theme` tokens (`hover`, `pressed`, `focus`, `accent`, `text`, `muted`) and `design::components::focusRingWidth`.
- `setExpandProgress(double t)` smoothly slides icon X from centered `(width - 20)/2` to expanded edge position (`10 px`, RTL-aware) and smoothly fades label opacity across `[0.35, 1.0]`.
- Icon pixmaps rebuild only when `selected` or `theme` changes.

## 5. Active Navigation Indicator
- Replaced stylesheet `QWidget` with custom-painted `SidebarIndicator` (`sidebarSelectionIndicator`, `WA_TransparentForMouseEvents`), rendering a rounded selection surface (`theme_.selection` / horizontal gradient) plus a crisp `3 px` leading-edge `theme_.accent` pill bar (RTL-aware).
- Geometry moves smoothly via `AnimationEngine::animateScalar(indicator_, "indicatorGeo", ...)` and settles to exact `activeBtn->geometry()`.

## 6. SectionTabs Animation
- Replaced stylesheet `QWidget` with custom-painted `TabIndicatorBar` drawing a rounded `theme_.accent` pill.
- Replaced raw `QPropertyAnimation` with `AnimationEngine::animateScalar(indicator_, "tabIndicatorGeo", ...)` supporting variable tab widths, dynamic `setTabVisible`, resizes, rapid switching, RTL, and `hideEvent` cancellation.

## 7. Workspace Tab & Main Page Transitions
- Extended [PageTransition.hpp](file:///C:/Users/crash/source/endstone-manager/src/ui/animations/PageTransition.hpp) / [PageTransition.cpp](file:///C:/Users/crash/source/endstone-manager/src/ui/animations/PageTransition.cpp) with directional `distancePx` / `scope` support and a reusable `PageTransition::transitionTo(QStackedWidget *, QWidget *, ...)` helper (keeping `Qt::WA_NoSystemBackground` for true cross-dissolve, zero opaque curtains, and 4.5M pixel safety cap).
- Wired `PageTransition::transitionTo` into `PerformanceWorkspace`, `ContentWorkspace`, `ConfigurationWorkspace`, `WorldsWorkspace`, and `MainWindow`'s `Application Settings` dialog stack.

## 8. Accessibility & Reduced-Motion Support
- Preserves keyboard navigation (Up/Down in `Sidebar`, Left/Right in `SectionTabs` including RTL, `Ctrl+1..8` page shortcuts, `F12` Diagnostics, `Ctrl+,` Settings).
- Visible focus rings via `theme_.focus` and `design::components::focusRingWidth`.
- Non-color active state cues (leading `3 px` accent pill bar + `setChecked(true)` + underline bar on `SectionTabs`).
- Full `MotionQuality::Off` and `MotionQuality::Reduced` support (instant snaps under `Off`, zero horizontal slide offset under `Reduced`).

## 9. Performance, Frame Pacing & Memory (`QT_QPA_PLATFORM=offscreen`, Windows x64 Release)
- Local CTest suite (`scripts/validate-local.ps1`): **`37/37` passed (`100%`, `192.11 s`)**.
- Stage 3 test metrics line:
  `Modernization Stage 3 PASSED | navCycle=891ms | ws=67.6 MiB | commit=44.7 MiB | animSamples=240 | median=16.07ms | p95=16.51ms | max=64.56ms | appFont=Inter`
  - Rapid 7-page interrupted navigation cycle: `891 ms` (including `7 × 45 ms` switch pacing + `280 ms` settle).
  - Frame pacing across `240` samples: **`median=16.07 ms`**, **`p95=16.51 ms`**, `max=64.56 ms`.
  - Working set after navigating all major workspaces: **`67.6 MiB`** (`commit=44.7 MiB`), only `+2.7 MiB` vs Stage 1 baseline (`64.9 MiB`).

## 10. Visual Validation
Inspected all 8 PNG screenshots in `runs/modernization-stage3/screenshots/`:
- `01-sidebar-expanded-dark.png`, `02-content-sectiontabs-dark.png`, `03-sidebar-collapsing-dark.png`, `04-sidebar-collapsed-dark.png`, `05-performance-tabs-dark.png`, `06-performance-tabs-light.png`, `07-narrow-760-dark.png`, `08-reduced-motion-config-dark.png`.
- Zero clipping, zero overlap, zero grey flashes, crisp `SidebarIndicator` and `TabIndicatorBar` in both Dark and Light themes.

## 11. Known Limitations
- Offscreen Qt rendering was used for automated tests and screenshots; physical desktop compositor frame pacing and live video recording of transitions were not executed in this environment.
- Stage 3 focused strictly on shell/navigation; remaining individual controls (`QComboBox`, `QLineEdit`, `QCheckBox`, `QTableWidget`, `ToggleSwitch`, etc.) remain scoped for Stage 4.
- `MainWindow::navigate` still uses its dedicated `transition_` child on `pageHost` (`pageTransition` object name preserved for `Phase1Smoke`).

## 12. Recommended Stage 4 Scope
Migrate application-wide interactive controls and reusable components (`ToggleSwitch`, `iconButton`, `QLineEdit`, `QComboBox`, `QCheckBox`, `QRadioButton`, `QSlider`, `StatusBadge`, tables/lists, tooltips) onto `AnimationEngine` and semantic `Theme` tokens.
