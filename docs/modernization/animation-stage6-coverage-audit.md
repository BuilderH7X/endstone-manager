# Endstone Manager — Stage 6/10 Animation Coverage Audit

**Branch:** `codex/modernization-stage6-coverage`  
**Base Commit (Stage 5):** `1003769`  
**Classification:** `Fully covered` · `Partially covered` · `Intentionally non-animated` · `Deferred`

| Page / Component | Source File | Existing Coverage (Stages 1–5) | Stage 6 Migration | Reduced-Motion | Final Status |
| --- | --- | --- | --- | --- | --- |
| `MainWindow` shell & `PageTransition` | `src/ui/MainWindow.cpp`, `PageTransition.cpp` | Palette sync, crossfade slide, safe cancel | Preserved untouched | Yes (`Off`/`Reduced`) | **Fully covered** |
| `Sidebar` & `SectionTabs` | `src/ui/components/Sidebar.cpp`, `WorkspaceKit.cpp` | `AnimationEngine` width, pill indicator, hover/press/text, RTL | Preserved untouched | Yes | **Fully covered** |
| `Dashboard` & `DashboardWidgets` | `src/ui/pages/Dashboard.cpp`, `DashboardWidgets.cpp` | KPI entrances, hover/pulse, alert list, activity feed, drawer | Preserved untouched | Yes | **Fully covered** |
| `ActionButton`, `IconButton`, `ToggleSwitch`, `StatusBadge`, `StatusDot`, `InlineNotice` | `src/ui/components/Controls.cpp`, `WorkspaceKit.cpp` | Full `AnimationEngine` migration + `ControlFeedback` delegate/progress | Preserved untouched | Yes | **Fully covered** |
| `NotificationBellButton` & `NotificationCenter` | `src/ui/components/NotificationCenter.cpp` | Hover/press/pulse, overlay slide/fade, animate-only-new cards | Preserved untouched | Yes | **Fully covered** |
| `DialogTransition` (app dialogs) | `src/ui/animations/DialogTransition.cpp` | `confirm`, `Application Settings`, `DiagnosticsCenter`, `NetworkDoctorDialog`, `WhatsNewDialog`, `ReleaseInfo`, `SoundManager` | Extended to `ServerWizard`, 5 `ConfigurationWorkspace` dialogs, and 4 `UpdatesPage` dialogs | Yes | **Fully covered** |
| `ConfigurationWorkspace` | `src/ui/pages/ConfigurationWorkspace.cpp` | Tab `PageTransition`, `InlineNotice` fade, control focus/hover | `dirtyBar_` fade entrance on hidden→visible, `setValidationState` on property/raw errors, `reviewSaveBtn_->setLoading(true/false)`, `DialogTransition` on all 5 dialogs | Yes | **Fully covered** |
| `TypographySettingsPage` | `src/ui/pages/TypographySettingsPage.cpp` | Switches & button feedback | Mixed English+Arabic live preview + subtle `AnimationEngine::fade` on preview card change (no font reloads) | Yes | **Fully covered** |
| `MotionSettingsPage` | `src/ui/pages/MotionSettingsPage.cpp` | Switches, slider, live stats, preview widgets | Immediate stop of preview animations when `Off`/disabled; live pulse when active | Yes | **Fully covered** |
| `ServerWizard` | `src/ui/pages/ServerWizard.cpp` | Main `steps_` `PageTransition` | `DialogTransition::attach`, `PageTransition::transitionTo` on `configSubStack_`, replaced raw `QVariantAnimation` with `controls::attachSmoothProgress`, `setValidationState` on `name_`/`directory_` (+ `QWidget#confirmation` QSS validation borders) | Yes | **Fully covered** |
| `UpdatesPage` | `src/ui/pages/UpdatesPage.cpp` | Buttons, badges, `InlineNotice` | `PageTransition::transitionTo` on all 4 tabs, replaced raw `QPropertyAnimation` with `controls::attachSmoothProgress`, `DialogTransition` on all 4 update dialogs | Yes | **Fully covered** |
| `ServersPage` (`ServerCard`) | `src/ui/pages/Servers.cpp` | Raw `QPropertyAnimation` for entrance/retire | Migrated to `AnimationEngine::slide` & `AnimationEngine::animateHeight`; removed `#include <QPropertyAnimation>` | Yes | **Fully covered** |
| `PlayersPage` | `src/ui/pages/Players.cpp` | Raw `QPropertyAnimation` on tab switch | Migrated to `AnimationEngine::slide`; removed `#include <QPropertyAnimation>` | Yes | **Fully covered** |
| `WorldsWorkspace` / `WorldsPage` | `src/ui/pages/WorldsWorkspace.cpp`, `Worlds.cpp` | Tab `PageTransition`, `InteractiveItemDelegate` | Added subtle `AnimationEngine::fade` on world preview & summary when selection changes | Yes | **Fully covered** |
| `PerformanceWorkspace` | `src/ui/pages/PerformanceWorkspace.cpp` | Tab `PageTransition`, `InlineNotice` fade, `PerformanceGraph` tokens | Fixed Light-mode `ContentCard` sync (`performanceOverviewGraphCard->setAppearance(theme)`) | Yes | **Fully covered** |
| `ContentWorkspace` / `ContentPage` | `src/ui/pages/ContentWorkspace.cpp`, `ContentPage.cpp` | Tab `PageTransition`, loading skeletons, `InteractiveItemDelegate` | Preserved; compatibility diagnostics deferred to Stage 7 | Yes | **Partially covered** (Stage 7) |
| `ConsolePage` (`QListView#consoleOutput`) | `src/ui/pages/ConsolePage.cpp`, `ConsoleView.cpp` | `StatusBadge`, `Reset (N)`, validation state, search fade | Virtualized log rows intentionally excluded for 10k-line throughput | Yes | **Intentionally non-animated** (rows) |
| `MarketplacePage` / `LeviCataloguePage` | `src/ui/pages/MarketplacePage.cpp`, `LeviCataloguePage.cpp` | Existing Stage 1–4 controls only | Not redesigned or animated — scheduled for removal in Stage 8 | N/A | **Deferred** (Stage 8) |
| `Files` browser | `src/ui/pages/Files.cpp` | `InteractiveItemDelegate` | Keep heavy directory tables lightweight | Yes | **Intentionally non-animated** (rows) |
| `EmptyState` & `SkeletonCard` | `src/ui/components/WorkspaceKit.cpp` | `EmptyState` fade, `SkeletonCard` shimmer (stops when hidden) | Preserved untouched | Yes | **Fully covered** |
