# Sound Effects System — Coverage Matrix

All event mappings below are verified against `resources/audio/manifest.json` (54 bundled original procedural WAV assets) by `phase30-modernization-stage7`.

| Category | Default Enabled | Default Vol | Triggered Events / Assets | Wired Source |
|---|---|---|---|---|
| Interface (`ui`) | Yes | 45% | `ui/click`, `ui/click_soft`, `ui/toggle_on`, `ui/toggle_off`, `ui/copy`, `ui/press` (hover off by default) | `SoundManager::eventFilter`, `CompatibilityPage` copy button |
| Navigation (`navigation`) | Yes | 50% | `ui/navigation`, `ui/tab`, `ui/expand`, `ui/collapse` | `SoundManager::eventFilter` (`*Nav`, `*Tab`, `sidebarToggle`) |
| Dialogs (`dialogs`) | Yes | 45% | `ui/dialog_open`, `ui/dialog_close`, `ui/accept`, `ui/cancel` | `SoundManager::eventFilter` (`QDialog` show), feedback API |
| Success (`success`) | Yes | 65% | `content/saved`, `files/saved`, `notifications/success`, `notifications/recovery` | `CompatibilityService::scanFinished` (clean), `NotificationService::soundRequested`, `CompatibilityPage` export |
| Warnings & errors (`warnings`) | Yes | 85% | `ui/invalid`, `content/warning`, `backups/failed`, `notifications/warning`, `notifications/error`, `notifications/critical`, `notifications/performance` | `CompatibilityService::scanFinished`, `NotificationService::soundRequested`, `MonitoringService::advisory`, `Maintenance::operationFeedback` |
| Server lifecycle (`server`) | Yes | 90% | `server/start`, `server/progress`, `server/online`, `server/restart`, `server/shutdown`, `server/offline`, `server/crash`, `server/failure`, `server/recovery`, `server/connected`, `server/disconnected` | `MainWindow::lifecycleFeedback`, `MainWindow::observeCompanion` |
| Alerts (`alerts`) | Yes | 70% | `notifications/notice` | `NotificationService::soundRequested` |
| Background ops (`backups`) | Yes | 75% | `files/change`, `files/archive`, `files/world_switch`, `backups/start`, `backups/completed`, `backups/verified`, `backups/restore`, `backups/task` | `Maintenance::operationFeedback`, `SoundManager::feedback` |
| Compatibility (`compatibility`) | Yes | 65% | `content/install`, `content/remove`, `content/scan` | `CompatibilityService::scanStarted` |
| Players (`players`) | No | 40% | `players/join`, `players/leave`, `players/moderation` | `MainWindow::observeCompanion` |

## Sound Pack Variants
- `endstone`: Full bundled tonal palette.
- `minimal`: Maps `ui` events to `variants/minimal` at 0.65× volume.
- `voxel`: Maps `ui` events to `variants/voxel`.
- `silent`: Suppresses all non-preview playback.

## Policy Verification Summary
- Hover sounds default OFF: **PASS**
- Master volume × category volume scaling: **PASS**
- Cooldown / burst deduplication: **PASS**
- Mute / quiet mode suppression + preview bypass: **PASS**
- Category-independent disable: **PASS**
- Simultaneous voice cap (4) drops `Normal`, permits `Critical`: **PASS**
- Missing asset / unavailable device / backend error fallback: **PASS**
- Persistence round-trip & restore defaults: **PASS**
- Safe shutdown (`stopAll()`): **PASS**
