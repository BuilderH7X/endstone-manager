# Endstone Manager — Stage 5/10 Alert Engine & Host Notification Architecture

**Branch:** `codex/modernization-stage5-notifications`  
**Base Commit (Stage 4):** `7900db6`  
**Technology:** Native C++20, Qt 6 Widgets (`6.12.1`), CMake, Apache-2.0

## 1. Overview
Stage 5 introduces a centralized, event-driven host alert and notification subsystem decoupled from individual pages and widgets:
- **Platform Delivery Abstraction:** [DesktopNotifier.hpp](file:///C:/Users/crash/source/endstone-manager/src/services/DesktopNotifier.hpp) / [DesktopNotifier.cpp](file:///C:/Users/crash/source/endstone-manager/src/services/DesktopNotifier.cpp)
- **Centralized Alert Engine:** [NotificationService.hpp](file:///C:/Users/crash/source/endstone-manager/src/services/NotificationService.hpp) / [NotificationService.cpp](file:///C:/Users/crash/source/endstone-manager/src/services/NotificationService.cpp)
- **In-App Notification Center & Bell:** [NotificationCenter.hpp](file:///C:/Users/crash/source/endstone-manager/src/ui/components/NotificationCenter.hpp) / [NotificationCenter.cpp](file:///C:/Users/crash/source/endstone-manager/src/ui/components/NotificationCenter.cpp)
- **Settings & Rule Threshold UI:** [NotificationSettingsPage.hpp](file:///C:/Users/crash/source/endstone-manager/src/ui/pages/NotificationSettingsPage.hpp) / [NotificationSettingsPage.cpp](file:///C:/Users/crash/source/endstone-manager/src/ui/pages/NotificationSettingsPage.cpp)

## 2. Alert Data Model (`alerts::AlertRecord`)
Strongly typed C++ structs/enums:
- `AlertCategory`: `ServerLifecycle`, `Monitoring`, `Performance`, `Resources`, `Players`, `Backups`, `Content`.
- `AlertSeverity`: `Info`, `Success`, `Warning`, `Critical`.
- `AlertState`: `Active`, `Resolved`.
- `AlertTarget`: `None`, `Dashboard`, `Console`, `Performance`, `Players`, `Backups`, `Configuration`, `Diagnostics`, `Settings`.
- Fields: stable UUID `id`, `dedupKey`, `category`, `severity`, `source`, `title`, `description`, `firstSeenUtc`, `lastSeenUtc`, `resolvedAtUtc`, `state`, `occurrenceCount`, `acknowledged`, `read`, `serverId`, `serverName`, `relatedEventId`, `target`, `targetSection`, `recoveryMessage`, `desktopDelivered`, `lastDeliveryBackend`, `lastDeliveryError`.

## 3. Rule Engine (`alerts::AlertRule`)
Configurable thresholds evaluated with sustained duration, hysteresis, cooldowns, and repeat reminders:
- Trigger and recovery thresholds are stored separately (e.g., `tpsWarning = 18.0`, `tpsCritical = 15.0`, `tpsRecovery = 19.0`; `msptWarning = 40.0`, `msptCritical = 50.0`, `msptRecovery = 32.0`; `cpuWarningPercent = 85.0`, `cpuRecoveryPercent = 70.0`; `processMemoryMiB = 4096`, `processMemoryRecoveryMiB = 3584`; `diskFreeGiB = 5.0`, `diskRecoveryGiB = 7.0`).
- `NotificationPreferences::validated()` clamps out-of-range or inverted values safely.
- Persisted under `QSettings` group `notifications/` with atomic `sync()`.

## 4. Deduplication, Cooldowns, Hysteresis & Recovery
- **Deduplication:** Repeated events matching an active `dedupKey` update `lastSeenUtc`, `description`, and `occurrenceCount++` rather than appending duplicate alerts.
- **Cooldowns & Repeat Reminders:** Non-persistent events honor per-event cooldowns; persistent conditions re-deliver only after `repeatIntervalSeconds`.
- **Hysteresis Dead-Band:** Readings between trigger and recovery thresholds preserve active alerts without flapping and reset un-triggered sustained timers.
- **Recovery Notifications:** Resolving an active latched condition emits a configurable `Success` recovery entry when `categoryRecovery[cat]` is enabled.
- **Acknowledgement vs Resolution:** `acknowledge(id)` sets `acknowledged = true` and `read = true` without marking an active fault `Resolved`. `clearResolved()` / `removeResolved()` never discard `Active` alerts.

## 5. Persistence & Bounded History
- Stored in `AppDataLocation/notifications-history.json` (`version: 1`) using debounced (`2 s`) atomic `QSaveFile` commits plus destructor flush.
- Bounded by `maxHistory` (default `200`, clamped `20..2000`) and `retentionDays` (default `14`, clamped `1..90`). Pruning evicts old `Resolved` records first to preserve `Active` alerts.
- Corrupted JSON is safely ignored with a diagnostic record (`NOTIF-004`).

## 6. Native Desktop Notification Abstraction
- **`IDesktopNotifier`:** Non-blocking GUI-thread contract returning truthful `DeliveryResult{delivered, backend, reason}` and emitting `activated(alertId, target, section)`.
- **Windows (`NativeDesktopNotifier`):** Lazy `QSystemTrayIcon` using bundled `:/branding/icon_64.png`, gated by `isSystemTrayAvailable() && supportsMessages()`. Compatible with installed and portable distributions; `messageClicked` routes navigation back into `MainWindow`.
- **Linux (`NativeDesktopNotifier`):** Non-blocking `QProcess::startDetached("notify-send", ...)` when `DISPLAY`/`WAYLAND_DISPLAY` and `notify-send` are available (`--app-name=Endstone Manager`, `--urgency=low|normal|critical`, `--expire-time=...`), falling back to `QSystemTrayIcon::showMessage` if available.
- **Failure Handling & Backoff:** After 3 consecutive failures, enters a 60 s backoff and logs `NOTIF-001` via `Diagnostics`. In-app history and Notification Center are never lost on OS delivery failure.
- **Deterministic Testing:** `MockDesktopNotifier` simulates success, failure, unavailability, and activation without touching the user's real OS notification center.

## 7. Optional Sounds & Quiet Mode
- `soundEnabled` defaults to `false` (conservative default).
- When enabled and not in `quietMode`, dispatches existing `SoundManager` effects (`server/recovery`, `notifications/error`, `notifications/warning`, `notifications/info`) gated by the same cooldown/dedup pipeline.
- Quiet mode keeps recording history while suppressing desktop popups and sounds.

## 8. Limitations & Environment Honesty
- Automated verification ran under `QT_QPA_PLATFORM=offscreen`, where `NativeDesktopNotifier` honestly returns `delivered=false` (`in-app fallback`). Real OS Action Center / desktop daemon popups require a physical desktop session.
- Linux `notify-send` does not provide persistent click-back activation callbacks across detached launches; tray fallback supports `messageClicked`.
- Windows `QSystemTrayIcon` works in both portable and installed modes without MSIX/AUMID registration, though rich WinRT toast action buttons are deferred.
