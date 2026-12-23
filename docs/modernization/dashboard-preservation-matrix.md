# Endstone Manager — Dashboard Feature-Preservation Matrix

> Purpose: Guarantee Stage 2's complete Dashboard redesign preserves **100%** of existing capabilities, data sources, user actions, and preferences in `src/ui/pages/Dashboard.hpp` / `Dashboard.cpp`.

## 1. Visual Sections & Cards
| Component | Member | Displayed Data | Preserved in Stage 2? |
| --- | --- | --- | :---: |
| Hero banner | `hero_`, `customizeBtn_` | Artwork backdrop, title, subtitle, layout Customize menu | Yes |
| Onboarding welcome card | `welcomeCard_` | Shown when no server selected; Create / Import / Servers / Setup Guide | Yes |
| Primary server card | `serverCard_`, `serverIcon_`, `name_`, `address_`, `copyAddress_`, `versions_`, `status_`, `dot_`, `healthBadge_` | Server icon, name, address+port+copy, versions, live status dot, health badge | Yes |
| Server controls | `actions_[0..4]` | Start, Stop, Restart, Force Stop (danger border), Open Console | Yes |
| 6 Metric cards | `metricCards_[0..5]` | `[0]` Online Players, `[1]` CPU %, `[2]` Memory (+ `meters_[0..1]`), `[3]` TPS, `[4]` MSPT, `[5]` Uptime | Yes |
| Telemetry notice | `telemetryNotice_` | LeviLamina note / Companion unavailable warning + Settings & Retry actions | Yes |
| Quick actions bar | `quickActionsBar_`, `quickButtons_` | Players, Console, Configuration, Content, Worlds & Backups, Performance | Yes |
| Performance graph | `performance_`, `graph_`, `metric_`, `range_`, `sampleStatus_` | Metric selector (CPU, RAM, TPS, MSPT, etc.), time range selector (`60/300/900/3600 s`), live chart | Yes |
| Resource details drawer | `details_`, `more_`, `resourceDetails_`, `hostDetails_`, `storageDetails_`, `healthDetails_` | Expanded resource, host, storage, and health diagnostics | Yes |
| Side panels / activity | `sidePanels_`, `activityPanel_`, `healthSummary_`, `recentActivity_`, `maintenanceSummary_` | Health summary alerts, bounded session+content activity log, maintenance summary | Yes |
| Gameplay strip | `gameplayStatus_`, `gameplayValues_` | Live/stale timestamp, TPS/Avg/Low, MSPT/Avg/Peak, Tick usage %, Avg ping ms | Yes |
| Live Console preview | `consoleSection_`, `console_`, `clearPreview_`, `exportConsole_`, `openConfig_`, `openContent_`, `moreMenuButton_` | Collapsible live console + Clear, Export logs, Config, Content, More menu | Yes |

## 2. Signals & Data Flow
| Source | Signal | Slot / Effect |
| --- | --- | --- |
| `MonitoringService` | `sampled()` | `requestRender()` (`renderTimer_` coalesced at `50 ms` after Stage 1) |
| `MonitoringService` | `gameplaySampled(id)` | `requestRender()` if active server matches |
| `MonitoringService` | `storageChanged()` | `updateStorage()` |
| `MonitoringService` | `preferencesChanged()` | Syncs `range_` combo + `updateResources(true)` |
| `MonitoringService` | `advisory(message)` | Appends to `activity()` if matching active server |
| `ServerProcess` | `stateChanged()` | Records activity + `updateStatus()` + `updateResources()` |
| `ServerProcess` | `tick()` | `updateMetrics()` |
| `ServerProcess` | `metadataChanged()` | `updateStatus()` |
| `CompanionConnection` | `stateChanged()`, `healthChanged()` | `updateMetrics()` |
| `CompanionConnection` | `playerCountChanged()` | `updatePlayerCount()` |
| `CompanionConnection` | `playerEvent(event)` | `activity()` + **`updatePlayerCount()` (Stage 1 fix!)** |
| `BedrockQuery` | `changed()` | `updatePlayerCount()` |

## 3. Configuration Keys (`QSettings`)
- `dashboard/showMetrics` (bool, default `true`)
- `dashboard/showQuickActions` (bool, default `true`)
- `dashboard/showGraph` (bool, default `true`)
- `dashboard/showActivity` (bool, default `true`)
- `dashboard/showConsole` (bool, default `true`)
- `appearance/artwork`, `appearance/banner`, `appearance/lowResource`

## 4. Previously Reported Bugs — Root Cause & Stage 1 Status
| # | Reported Bug | Root Cause | Stage 1 Action |
| --- | --- | --- | --- |
| 1 | Online Players did not update live on console joins | `playerEvent` did not call `updatePlayerCount()`, and `updatePlayerCount()` suppressed `companion().onlinePlayers()` whenever `gameplayHistory.empty()` | **FIXED IN STAGE 1** (`Dashboard.cpp`) |
| 2 | TPS / MSPT cards did not consistently refresh | `renderTimer_` coalescing delay (`100 ms`) + missed `gameplayHistory` edge when companion telemetry arrived before first history row | **Tuned to `50 ms` in Stage 1**; further event-driven polish in Stage 2 |
| 3 | Dashboard statistics refreshed too slowly | `renderTimer_` at `100 ms` + default telemetry cadence | `renderTimer_` tightened to `50 ms`; sampling cadence tuning preserved in Settings |
| 4 | Light-grey flash on dark-theme transitions/dialogs | `Theme::apply()` updated only `root->setPalette(palette)`, leaving `QApplication::palette()` at Fusion `#F0F0F0` | **FIXED IN STAGE 1** (`Theme.cpp` syncs `QApplication::setPalette`) |
| 5 | Transition flicker | `PageTransition` used `Qt::WA_NoSystemBackground` without painting background fill during slide-out | **FIXED IN STAGE 1** (`PageTransition.cpp` fills window background behind sliding outgoing frame) |
