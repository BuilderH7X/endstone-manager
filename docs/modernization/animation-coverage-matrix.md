# Endstone Manager — Global Animation Coverage Matrix

> Status labels: `IMPLEMENTED AND VERIFIED` · `EXISTING (PRE-STAGE 1)` · `PLANNED` · `DEFERRED (OUT OF SCOPE)`

| Category | Component | File Path | Required Animation | Planned Stage | Stage 1 Status | Test Status |
| --- | --- | --- | --- | :---: | --- | --- |
| **6.1 Shell** | `MainWindow` startup / appearance | `src/ui/MainWindow.cpp` | Fade/settle, zero grey flash | 1 / 3 | `IMPLEMENTED AND VERIFIED` (palette sync) | `phase24` |
| **6.1 Shell** | `PageTransition` | `src/ui/animations/PageTransition.cpp` | Slide + fade, safe cancel, background fill | 1 / 3 | `IMPLEMENTED AND VERIFIED` | `phase24` |
| **6.1 Shell** | `Sidebar` collapse/expand | `src/ui/components/Sidebar.cpp` | Width transition (`AnimationEngine`), smooth icon centering & label fade, mid-flight interrupt | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase1`, `phase21`, `phase26` |
| **6.1 Shell** | `Sidebar` active indicator (`SidebarIndicator`) | `src/ui/components/Sidebar.cpp` | Custom-painted pill + `3 px` edge bar, RTL-aware, animated geometry | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase1`, `phase21`, `phase26` |
| **6.2 Navigation** | `NavigationButton` hover/press/focus/text | `src/ui/components/Sidebar.cpp` | `navHover`, `navPress`, `navText` interpolation, semantic `focus` ring, expand opacity | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase21`, `phase26` |
| **6.2 Navigation** | `SectionTabs` active bar (`TabIndicatorBar`) | `src/ui/components/WorkspaceKit.cpp` | Custom-painted pill, animated `tabIndicatorGeo`, dynamic visibility & RTL | 3 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase1`, `phase21`, `phase26` |
| **6.2 Navigation** | Workspace tab content swap | `src/ui/animations/PageTransition.cpp`, `*Workspace.cpp`, `MainWindow.cpp` | Interrupt-safe directional crossfade via `PageTransition::transitionTo` | 3 | `IMPLEMENTED AND VERIFIED` (`PageTransition`) | `phase26` |
| **6.3 Controls** | `ActionButton` | `src/ui/components/Controls.cpp` | Hover color, press ripple, loading spinner | 1 / 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.3 Controls** | `ToggleSwitch` | `src/ui/components/Controls.cpp` | Thumb slide + hover tint | 4 | `EXISTING (PRE-STAGE 1)` | `phase21` |
| **6.3 Controls** | `QToolButton` / `iconButton` | `src/ui/components/Controls.cpp` | Hover/press/focus color | 4 | `PLANNED` | — |
| **6.3 Controls** | `QLineEdit` / search inputs | `resources/styles/interface.qss` | Focus border transition | 4 | `PLANNED` | — |
| **6.3 Controls** | `QComboBox` / dropdowns | `src/ui/components/*` | Popup open/hover feedback | 4 | `PLANNED` | — |
| **6.3 Controls** | `QCheckBox` / `QRadioButton` / `QSlider` | `src/ui/pages/*` | Check/thumb transitions | 4 | `PLANNED` | — |
| **6.4 Cards** | `ContentCard` | `src/ui/components/WorkspaceKit.cpp` | Staggered entrance + hover border/surface color | 1 / 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.4 Cards** | `ExpandableSection` | `src/ui/components/WorkspaceKit.cpp` | Height expand/collapse + safe interrupt | 1 / 4 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.4 Cards** | Dashboard KPI cards (`DashboardKpiCard`) | `src/ui/components/DashboardWidgets.cpp` | Deferred staggered entrance, zero-QSS hover bg/border, value-change border pulse, animated progress bar, focus ring | 2 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase25` |
| **6.4 Cards** | Dashboard Alert / Player / Activity cards | `src/ui/components/DashboardWidgets.cpp` | Rounded card `paintEvent`, new-alert fade (`AnimationEngine::fade`), signature-diffed updates | 2 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase25` |
| **6.4 Cards** | Dashboard Resource details drawer | `src/ui/pages/Dashboard.cpp` | Animated height expand/collapse (`AnimationEngine::animateHeight`) | 2 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase25` |
| **6.4 Cards** | `StatusBadge` / `StatusDot` | `WorkspaceKit.cpp`, `Controls.cpp` | Pulse / tone transition | 4 | `EXISTING (PRE-STAGE 1)` | `phase21` |
| **6.5 Tables/Lists** | `Players` table | `src/ui/pages/Players.cpp` | Selection highlight, empty-state fade | 4 / 6 | `PLANNED` | — |
| **6.5 Tables/Lists** | `Servers` list/cards | `src/ui/pages/Servers.cpp` | Selection/hover/entrance (bounded) | 4 / 6 | `PLANNED` | — |
| **6.5 Tables/Lists** | `Files` browser | `src/ui/pages/Files.cpp` | Selection/loading feedback | 6 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `MainWindow::confirm` dialog | `src/ui/MainWindow.cpp` | Slide settle, dark palette frame 0 | 1 / 5 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.6 Dialogs/Popups** | `Application Settings` dialog | `src/ui/MainWindow.cpp` | Open settle + tab crossfade | 5 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `WhatsNewDialog` / `ReleaseInfo` | `src/ui/pages/WhatsNewDialog.cpp` | Open/close settle | 5 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `NetworkDoctorDialog` | `src/ui/pages/NetworkDoctorDialog.cpp` | Open/scan progress | 5 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `DiagnosticsCenter` | `src/ui/pages/DiagnosticsCenter.cpp` | Open/tab transition | 5 | `PLANNED` | — |
| **6.6 Dialogs/Popups** | `QMenu` / context menus | `MainWindow.cpp`, `Dashboard.cpp` | Palette sync (no grey flash), hover polish | 1 / 5 | `IMPLEMENTED AND VERIFIED` (palette sync) | `phase24` |
| **6.7 Dashboard/Stats** | Counters & progress bars (CPU/RAM/MSPT) | `src/ui/pages/Dashboard.cpp`, `DashboardWidgets.cpp` | Smooth numeric interpolation + `AnimationEngine::animateScalar` bar fill | 2 | `IMPLEMENTED AND VERIFIED` | `phase4`, `phase25` |
| **6.7 Dashboard/Stats** | Online Players / TPS / MSPT | `src/ui/pages/Dashboard.cpp` | Event-driven update (`snapshotChanged`, `playerEvent`, `playerCountChanged`, `BedrockQuery::changed`) + subtle border pulse | 1 / 2 | `IMPLEMENTED AND VERIFIED` | `phase24`, `phase25` |
| **6.7 Dashboard/Stats** | `PerformanceGraph` | `src/ui/components/PerformanceGraph.cpp` | Semantic graph tokens (`graphGrid`/`graphPrimary`/`graphSecondary`), lag incident markers, smooth metric/range switch | 2 / 6 | `IMPLEMENTED AND VERIFIED` | `phase14`, `phase25` |
| **6.8 Console/Logs** | `ConsoleView` / `ConsolePage` | `src/ui/pages/ConsoleView.cpp` | Command submit feedback, search highlight (virtualized) | 5 | `PLANNED` | — |
| **6.9 Forms/Settings** | `ConfigurationWorkspace` | `src/ui/pages/ConfigurationWorkspace.cpp` | Validation/save feedback, section expand | 6 | `PLANNED` | — |
| **6.9 Forms/Settings** | `TypographySettingsPage` | `src/ui/pages/TypographySettingsPage.cpp` | Live preview transition | 6 | `PLANNED` | — |
| **6.9 Forms/Settings** | `MotionSettingsPage` | `src/ui/pages/MotionSettingsPage.cpp` | Live preview animation | 6 | `PLANNED` | — |
| **6.9 Forms/Settings** | `MonitoringSettings` / `CompanionSettings` | `src/ui/pages/*Settings.cpp` | Focus/save feedback | 6 | `PLANNED` | — |
| **6.10 Notifications** | Toast bar | `src/ui/MainWindow.cpp` | Slide enter/exit via `AnimationEngine::animateToast` | 1 / 5 | `IMPLEMENTED AND VERIFIED` (`AnimationEngine`) | `phase24` |
| **6.10 Notifications** | `InlineNotice` | `src/ui/components/WorkspaceKit.cpp` | Tone transition / fade | 5 | `PLANNED` | — |
| **6.10 Notifications** | `FeedbackParticles` | `src/ui/animations/FeedbackParticles.cpp` | Success/error bursts | 5 | `EXISTING (PRE-STAGE 1)` | `phase21` |
| **6.11 Loading/Empty** | `SkeletonCard` | `src/ui/components/WorkspaceKit.cpp` | Shimmer pulse (stopped when hidden) | 1 | `EXISTING (PRE-STAGE 1)` | `phase21` |
| **6.11 Loading/Empty** | `EmptyState` | `src/ui/components/WorkspaceKit.cpp` | Fade-in appearance | 5 | `PLANNED` | — |
| **6.12 Other** | `ContentWorkspace` / `ContentPage` | `src/ui/pages/Content*.cpp` | Card entrance/filter transition | 6 / 7 | `PLANNED` | — |
| **6.12 Other** | `MarketplacePage` / `LeviCataloguePage` | `src/ui/pages/*` | **Do not animate — scheduled for Stage 8 removal** | 8 | `DEFERRED (OUT OF SCOPE)` | — |
| **6.12 Other** | `WorldsWorkspace` / `MaintenancePage` | `src/ui/pages/Worlds*.cpp` | Backup progress / restore feedback | 6 | `PLANNED` | — |
| **6.12 Other** | `ServerWizard` | `src/ui/pages/ServerWizard.cpp` | Step slide transitions | 6 | `PLANNED` | — |
| **6.12 Other** | `UpdatesPage` / `DownloadQueue` | `src/ui/pages/UpdatesPage.cpp` | Card status & progress bar smoothing | 6 | `PLANNED` | — |
| **6.12 Other** | `OptimizationPage` / `PerformanceWorkspace` | `src/ui/pages/Performance*.cpp` | Card entrance & metric switch | 6 | `PLANNED` | — |
