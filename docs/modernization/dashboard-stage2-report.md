# Endstone Manager — Stage 2/10 Dashboard Redesign Report

**Branch:** `codex/modernization-stage2-dashboard`  
**Base Commit (Stage 1):** `6d374ee`  
**Architecture:** Native C++20, Qt 6 Widgets (`6.12.1` release target), CMake, Apache-2.0

---

## 1. Architecture Before and After
- **Before (Stage 1):** Fixed non-scrolling `QVBoxLayout` with an `86 px` hero banner, 6 plain `QFrame` metric cards (`metricCards_[0..5]`), a separate `quickActionsBar_` spanning full width, a 3:1 `overviewGrid_` with a plain-text `QLabel` for health/alerts and recent activity, and no dedicated player roster widget.
- **After (Stage 2):** Single scoped `QScrollArea` (`dashboardScroll` / `dashboardScrollContent`, zero nested scrollbars) hosting:
  1. Compact `68 px` header (`hero_`) with live freshness badge (`dashboardFreshnessBadge`) and `Customize` menu (6 section toggles + `Restore default layout` with `QSettings::sync()`).
  2. Onboarding `welcomeCard_` (when no server is selected).
  3. Responsive `serverCard_` (`QGridLayout`: 1-row wide, 2-row compact) with server icon, name, live status dot, address + copy button, versions, and lifecycle controls (`Start`, `Stop`, `Restart`, `Force stop`).
  4. Inline `telemetryNotice_` for LeviLamina info or Companion unavailable/stale warnings.
  5. Adaptive 6-card `DashboardKpiCard` grid (`>= 1060 px`: 6 cols; `>= 680 px`: 3 cols; `< 680 px`: 2 cols) with custom-painted rounded cards, zero-QSS hover color transitions, value-change border pulse (never altering displayed numbers), animated progress bars, and keyboard/click navigation.
  6. Adaptive 2-column operations grid (`>= 960 px`: `3:2`; `< 960 px`: stacked 1 col):
     - **Left:** `Performance & History` (`PerformanceGraph` using `theme_.graphGrid`, `graphPrimary`, `graphSecondary`, real `data->incidents` lag markers, 10 metrics, 5 time ranges, animated `Resource details` drawer, `Scan storage`, `Alerts`, `Export`) + responsive `Quick Actions` grid (`6/3/2` cols).
     - **Right:** `DashboardAlertList` (Stage 5-ready, deduplicated), `DashboardPlayerRoster` (live player chips + honest state summaries), and `DashboardActivityFeed` (bounded chronological events with click routing).
  7. Collapsible `Live Console Preview` (`ExpandableSection` + `ConsolePanel`) with responsive `6/3/2` toolbar and full `More` menu.

## 2. Design Decisions
- Every widget is parented on construction to avoid parentless native HWNDs (`TopLevelWindowGuard` clean).
- Scoped `QScrollArea#dashboardScroll` CSS prevents unintended cascade onto child cards; `DashboardKpiCard`, `DashboardAlertList`, `DashboardPlayerRoster`, and `DashboardActivityFeed` use explicit `paintEvent` drawing `design::radius::lg` rounded cards with `theme_.card` and `theme_.border` for identical crisp rendering in both Dark and Light themes.
- Initial entrance animations are deferred by one event-loop tick (`QTimer::singleShot(0, ...)`) and gated on finalized geometry (`height() >= 76`) to prevent frame-0 layout squishing.
- All 4 pre-existing MSVC `C4458` warnings in `Dashboard.cpp` were eliminated by renaming local `data` pointers to `serverData`.

## 3. Data-Source Mapping & Live Update Flow
| Metric / Section | Authoritative Source | Signal(s) | Staleness / Disconnect Handling |
| --- | --- | --- | --- |
| Server state & uptime | `ServerProcess` | `stateChanged`, `metadataChanged`, `tick` | Live state color; `—` when offline |
| Online players KPI | `CompanionConnection::onlinePlayers()` → fallback `BedrockQuery::latest()` | `playerEvent`, `playerCountChanged`, `snapshotChanged`, `BedrockQuery::changed` | 16 s gameplay staleness guard; 6 s Bedrock query TTL; `N/A` if neither available |
| Player roster chips | `CompanionConnection::snapshot().value("players")` | `snapshotChanged`, `playerCountChanged`, `playerEvent` | Distinguishes `Offline`, `0 players online`, `Bedrock query only`, and `Player monitoring disconnected` |
| TPS & MSPT KPIs | `MonitoringService::ServerData::gameplayHistory` | `gameplaySampled(id)`, `sampled()` (50 ms coalesced) | Requires `supports("telemetry")` and `< 16 s` freshness |
| CPU & RAM KPIs | `MonitoringService::ServerData::latest()`, `host().physical` | `sampled()` (50 ms coalesced) | Shows `N/A` when offline or monitoring disabled; animated bar + counter interpolation |
| Chart & lag markers | `MonitoringService::ServerData::history`, `gameplayHistory`, `incidents` | `sampled()`, `gameplaySampled(id)` | Preserves gaps and session restart boundaries; dotted markers from real `incidents` |
| Alerts & Health | `ServerProcess`, `MonitoringService::ServerData::recentAlerts` / `pressure()`, `CompanionConnection` | `stateChanged`, `sampled()`, `gameplaySampled(id)` | Deduplicated by ID + content signature; no fabricated alerts |
| Recent Activity | `sessionEvents_` (max 12) + `content::Transaction::history()` (max 5) | `stateChanged`, `playerEvent`, `advisory`, `showEvent` | Bounded to 8 rendered rows; signature-diffed |

## 4. Animation Integration
All animations route through Stage 1's `AnimationEngine` and `MotionController`:
- `DashboardKpiCard`: zero-QSS hover background/border (`animateColor`), value-change border pulse (`animateColor`), progress bar smoothing (`animateScalar`).
- `Dashboard::playInitialEntrance()`: deferred `staggeredEntrance` across the 6 KPI cards (once per show/server switch, never on metric refresh).
- `DashboardAlertList`: `fade` entrance only for genuinely new alert IDs.
- `Dashboard` Resource details drawer: `animateHeight` expand/collapse with clean `QWIDGETSIZE_MAX` restoration.
- All animations honor `MotionQuality::Off` / `Reduced` and stop cleanly on `hideEvent`.

## 5. Stage 5 Centralized Alert & Notification Integration Contract
`DashboardAlertItem` (`src/ui/components/DashboardWidgets.hpp`) exposes a decoupled value struct:
`{ id, severity, category, title, description, timestamp, active, actionLabel, onAction }`
In Stage 5, the centralized Alert/Notification Service can supply deduplicated, cooldown-managed alert items directly to `DashboardAlertList::setAlerts(...)` without coupling alert evaluation, OS notification delivery, or history persistence to Dashboard widgets.

## 6. Measured Results (`QT_QPA_PLATFORM=offscreen`, Windows x64 Release)
- Local CTest suite (`scripts/validate-local.ps1`): **`36/36` passed (`100%`, `152.07 s`)**, including `phase25-modernization-stage2` (`2.43 s`).
- Stage 2 test harness line:
  `Modernization Stage 2 PASSED | open=294ms | stress200=254ms | ws=133.9 MiB | commit=113.3 MiB | animSamples=109 | median=16.03ms | p95=48.64ms | max=101.41ms | appFont=Inter`
  - **Note:** `ws=133.9 MiB`, `p95=48.64ms`, and `max=101.41ms` were recorded in the combined test process after constructing two `MainWindow` instances, one standalone `Dashboard`, theme switches (Dark → Light → Dark), window resizes, and 200 back-to-back activity events. Compare cautiously against Stage 1's single-window baseline (`ws=64.9 MiB`, `commit=42.7 MiB`, `median=15.99ms`, `p95=17.18ms`).

## 7. Known Limitations
- Live player-joined/disconnected and TPS/MSPT verification against an authenticated physical Endstone/BDS server was not executed in this automated run.
- Physical desktop DWM/compositor frame pacing and native high-DPI scaling beyond automated offscreen checks were not measured in Stage 2.
- `DashboardActivityFeed` rebuilds up to 8 compact rows when the signature changes (measured `254 ms` including `60 ms` event pump for 200 consecutive inserts in `stress200`). Row pooling can be considered in Stage 9 if ever needed under heavy burst load.
