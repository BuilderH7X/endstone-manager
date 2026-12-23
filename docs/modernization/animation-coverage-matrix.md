# Endstone Manager — Global Animation Coverage Matrix

> Status labels: `IMPLEMENTED AND VERIFIED` · `EXISTING (PRE-STAGE 1)` · `PLANNED` · `DEFERRED (OUT OF SCOPE)`

| Category | Component | File Path | Required Animation | Planned Stage | Current Status | Test Status |
| --- | --- | --- | --- | :---: | --- | --- |
| **6.1 Shell** | `MainWindow` startup / appearance | `src/ui/MainWindow.cpp` | Fade/settle, zero grey flash | 1 / 3 | `IMPLEMENTED AND VERIFIED` (palette sync) | `phase24` |
| **6.1 Shell** | `PageTransition` | `src/ui/animations/PageTransition.cpp` | Slide + fade, safe cancel, background fill | 1 / 3 | `IMPLEMENTED AND VERIFIED` | `phase24`, `phase26` |
| **6.1 Shell** | `Sidebar` collapse/expand | `src/ui/components/Sidebar.cpp` | Width transition (`AnimationEngine`), smooth icon centering & label fade, mid-flight interrupt | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase1`, `phase21`, `phase26` |
| **6.1 Shell** | `Sidebar` active indicator (`SidebarIndicator`) | `src/ui/components/Sidebar.cpp` | Custom-painted pill + `3 px` edge bar, RTL-aware, animated geometry | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase1`, `phase21`, `phase26` |
| **6.2 Navigation** | `NavigationButton` hover/press/focus/text | `src/ui/components/Sidebar.cpp` | `navHover`, `navPress`, `navText` interpolation, semantic `focus` ring, expand opacity | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase21`, `phase26` |
| **6.2 Navigation** | `SectionTabs` active bar (`TabIndicatorBar`) | `src/ui/components/WorkspaceKit.cpp` | Custom-painted pill, animated `tabIndicatorGeo`, dynamic visibility & RTL | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase1`, `phase21`, `phase26` |
| **6.2 Navigation** | Workspace tab content swap | `src/ui/animations/PageTransition.cpp`, `*Workspace.cpp`, `MainWindow.cpp` | Interrupt-safe directional crossfade via `PageTransition::transitionTo` | 3 | `IMPLEMENTED AND VERIFIED` (`PageTransition`) | `phase26` |
| **6.3 Controls** | `ActionButton` | `src/ui/components/Controls.cpp` | Semantic variants (`Primary`/`Secondary`/`Destructive`/`Success`/`Subtle`), hover color, press mix (`btnPress`), ripple, loading spinner | 1 / 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24`, `phase27` |
| **6.3 Controls** | `ToggleSwitch` | `src/ui/components/Controls.cpp` | `AnimationEngine` thumb slide (`toggleThumb`), hover tint (`toggleHover`), press stretch (`togglePress`), focus ring | 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase21`, `phase27` |
| **6.3 Controls** | `IconButton` / `iconButton()` | `src/ui/components/Controls.cpp` | Custom-painted rounded hover/press (`iconHover`, `iconPress`), solid focus ring, `closeButton` error hover | 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase27` |
| **6.3 Controls** | `QLineEdit` / search inputs | `resources/styles/interface.qss`, `ControlFeedback.cpp` | App-font rendering (monospace preserved on `#consoleCommand`), solid `1.5 px` `@FOCUS@` ring, `[validationState]` borders | 4 | `IMPLEMENTED AND VERIFIED` (QSS + helper) | `phase27` |
| **6.3 Controls** | `QComboBox` / `QSpinBox` / `QDoubleSpinBox` | `resources/styles/interface.qss`, `ControlFeedback.cpp` | Hover border, solid `1.5 px` `@FOCUS@` ring, `[validationState]` borders, themed popup list | 4 | `IMPLEMENTED AND VERIFIED` (QSS) | `phase27` |
| **6.3 Controls** | `QCheckBox` / `QRadioButton` / `QSlider` | `resources/styles/interface.qss` | Accent hover/checked indicators, solid `1.5 px` `@FOCUS@` ring, disabled tokens | 4 | `IMPLEMENTED AND VERIFIED` (QSS) | `phase27` |
| **6.3 Controls** | `QProgressBar` (determinate & indeterminate) | `src/ui/components/ControlFeedback.cpp` | `SmoothProgressFilter` (`AnimationEngine` `"progress"`), logical `value()` unchanged, native indeterminate pass-through, auto-wired in `enhanceTree()` | 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase27` |
| **6.4 Cards** | `ContentCard` | `src/ui/components/WorkspaceKit.cpp` | Staggered entrance + hover border/surface color | 1 / 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.4 Cards** | `ExpandableSection` | `src/ui/components/WorkspaceKit.cpp` | Height expand/collapse + safe interrupt | 1 / 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.4 Cards** | Dashboard KPI cards (`DashboardKpiCard`) | `src/ui/components/DashboardWidgets.cpp` | Deferred staggered entrance, zero-QSS hover bg/border, value-change border pulse, animated progress bar, focus ring | 2 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase25` |
| **6.4 Cards** | Dashboard Alert / Player / Activity cards | `src/ui/components/DashboardWidgets.cpp` | Rounded card `paintEvent`, new-alert fade (`AnimationEngine::fade`), signature-diffed updates | 2 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase25` |
| **6.4 Cards** | Dashboard Resource details drawer | `src/ui/pages/Dashboard.cpp` | Animated height expand/collapse (`AnimationEngine::animateHeight`) | 2 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase25` |
| **6.4 Cards** | `StatusBadge` / `StatusDot` | `WorkspaceKit.cpp`, `Controls.cpp` | Custom-painted pill (`badgeColor`) & dot (`dotColor`) color transitions via `AnimationEngine` | 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase21`, `phase27` |
| **6.5 Tables/Lists** | `QTableWidget` / `QTableView` (`Players`, `Configuration`, etc.) | `src/ui/components/ControlFeedback.cpp` | Shared `InteractiveItemDelegate`: hover tint, selected surface, RTL-aware `3 px` leading accent pill, focus outline | 4 / 6 | `IMPLEMENTED AND VERIFIED` (delegate) | `phase27` |
| **6.5 Tables/Lists** | `QTreeWidget` / `QListWidget` (`Files`, `Worlds`, etc.) | `src/ui/components/ControlFeedback.cpp` | Shared `InteractiveItemDelegate` (skips `consoleOutput` and specialized delegates) | 4 / 6 | `IMPLEMENTED AND VERIFIED` (delegate) | `phase27` |
| **6.6 Dialogs/Popups** | `MainWindow::confirm` dialog | `src/ui/MainWindow.cpp` | Slide settle, dark palette frame 0 | 1 / 5 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.6 Dialogs/Popups** | `Application Settings` dialog | `src/ui/MainWindow.cpp` | Tab crossfade done in Stage 3; open settle in Stage 5 | 5 | `PLANNED` | `phase26` (tabs) |
| **6.6 Dialogs/Popups** | `WhatsNewDialog` / `ReleaseInfo` | `src/ui/pages/WhatsNewDialog.cpp` | Open/close settle | 5 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `NetworkDoctorDialog` | `src/ui/pages/NetworkDoctorDialog.cpp` | Open/scan progress | 5 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `DiagnosticsCenter` | `src/ui/pages/DiagnosticsCenter.cpp` | Open/tab transition | 5 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `QMenu` / context menus | `MainWindow.cpp`, `Dashboard.cpp` | Palette sync (no grey flash), hover polish | 1 / 5 | `IMPLEMENTED AND VERIFIED` (palette sync) | `phase24` |
| **6.7 Dashboard/Stats** | Counters & progress bars (CPU/RAM/MSPT) | `src/ui/pages/Dashboard.cpp`, `DashboardWidgets.cpp` | Smooth numeric interpolation + `AnimationEngine::animateScalar` bar fill | 2 | `IMPLEMENTED AND VERIFIED` | `phase4`, `phase25` |
| **6.7 Dashboard/Stats** | Online Players / TPS / MSPT | `src/ui/pages/Dashboard.cpp` | Event-driven update + subtle border pulse | 1 / 2 | `IMPLEMENTED AND VERIFIED` | `phase24`, `phase25` |
| **6.7 Dashboard/Stats** | `PerformanceGraph` | `src/ui/components/PerformanceGraph.cpp` | Semantic graph tokens, lag incident markers, smooth metric/range switch | 2 / 6 | `IMPLEMENTED AND VERIFIED` | `phase14`, `phase25` |
| **6.8 Console/Logs** | `ConsoleView` / `ConsolePage` | `src/ui/pages/ConsoleView.cpp` | Command submit feedback, search highlight (virtualized; `consoleOutput` delegate skipped) | 5 | `PLANNED` | `phase3`, `phase4` |
| **6.9 Forms/Settings** | `ConfigurationWorkspace` | `src/ui/pages/ConfigurationWorkspace.cpp` | Controls styled + validation QSS ready; section save feedback in Stage 6 | 4 / 6 | `PLANNED` (save flow) | `phase27` (controls) |
| **6.9 Forms/Settings** | `TypographySettingsPage` | `src/ui/pages/TypographySettingsPage.cpp` | Switches upgraded in Stage 4; live preview transition in Stage 6 | 4 / 6 | `PLANNED` (preview) | `phase27` (switches) |
| **6.9 Forms/Settings** | `MotionSettingsPage` | `src/ui/pages/MotionSettingsPage.cpp` | Switches/sliders upgraded in Stage 4; live preview animation in Stage 6 | 4 / 6 | `PLANNED` (preview) | `phase27` (controls) |
| **6.9 Forms/Settings** | `MonitoringSettings` / `CompanionSettings` | `src/ui/pages/*Settings.cpp` | Controls styled in Stage 4; save feedback in Stage 6 | 6 | `PLANNED` | — |
| **6.10 Notifications** | Toast bar | `src/ui/MainWindow.cpp` | Slide enter/exit via `AnimationEngine::animateToast` | 1 / 5 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.10 Notifications** | `InlineNotice` | `src/ui/components/WorkspaceKit.cpp` | Subtle fade (`0.72 → 1.0`) on content/tone change via `AnimationEngine::fade` | 4 / 5 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase27` |
| **6.10 Notifications** | `FeedbackParticles` | `src/ui/animations/FeedbackParticles.cpp` | Success/error bursts | 5 | `EXISTING (PRE-STAGE 1)` | `phase21` |
| **6.11 Loading/Empty** | `SkeletonCard` | `src/ui/components/WorkspaceKit.cpp` | Shimmer pulse (stopped when hidden) | 1 | `EXISTING (PRE-STAGE 1)` | `phase21` |
| **6.11 Loading/Empty** | `EmptyState` | `src/ui/components/WorkspaceKit.cpp` | Fade-in appearance | 5 | `PLANNED` | — |
| **6.12 Other** | `ContentWorkspace` / `ContentPage` | `src/ui/pages/Content*.cpp` | Card entrance/filter transition | 6 / 7 | `PLANNED` | — |
| **6.12 Other** | `MarketplacePage` / `LeviCataloguePage` | `src/ui/pages/*` | **Do not animate — scheduled for Stage 8 removal** | 8 | `DEFERRED (OUT OF SCOPE)` | — |
| **6.12 Other** | `WorldsWorkspace` / `MaintenancePage` | `src/ui/pages/Worlds*.cpp` | Backup progress smoothing auto-wired in Stage 4; restore feedback in Stage 6 | 4 / 6 | `PLANNED` (restore) | `phase27` (bars) |
| **6.12 Other** | `ServerWizard` | `src/ui/pages/ServerWizard.cpp` | Progress bar smoothing auto-wired; step slide transitions in Stage 6 | 4 / 6 | `PLANNED` (steps) | `phase27` (bars) |
| **6.12 Other** | `UpdatesPage` / `DownloadQueue` | `src/ui/pages/UpdatesPage.cpp` | Progress bar smoothing auto-wired; card status in Stage 6 | 4 / 6 | `PLANNED` (cards) | `phase27` (bars) |
| **6.12 Other** | `OptimizationPage` / `PerformanceWorkspace` | `src/ui/pages/Performance*.cpp` | Card entrance & metric switch | 6 | `PLANNED` | — |
