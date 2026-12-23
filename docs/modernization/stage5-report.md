# Endstone Manager — Stage 5/10 Technical Report
## Dialog & Console Experience, Centralized Alert Engine & Host Notification System

**Branch:** `codex/modernization-stage5-notifications`  
**Base Commit (Stage 4):** `7900db6`  
**Architecture:** Native C++20, Qt 6 Widgets (`6.12.1`), CMake, Apache-2.0

## Summary
Stage 5 delivered three core product pillars plus a regression fix:
1. **Centralized Alert Engine & Host Notification System:** `alerts::NotificationService` wired to real `ServerManager`/`ServerProcess`, `CompanionConnection`, `BedrockQuery`, `MonitoringService`, and `Maintenance` signals, paired with `IDesktopNotifier` (`NativeDesktopNotifier` for Windows `QSystemTrayIcon` + Linux `notify-send`/tray fallback with 3-strike 60 s backoff, plus `MockDesktopNotifier`).
2. **Notification Center UI & Settings:** `NotificationBellButton` with unread pill in the title bar, non-top-level anchored `NotificationCenter` overlay inside `MainWindow::shell_`, filters/actions/bounded atomic persistence, and `Application Settings → Alerts & Notifications` (`NotificationSettingsPage`).
3. **Dialog Transitions & Console Polish:** Reusable `DialogTransition` (`AnimationEngine` deferred `windowOpacity` open settle) wired into `confirm`, `Application Settings`, `DiagnosticsCenter`, `NetworkDoctorDialog`, `WhatsNewDialog`, `ReleaseInfo`, and `SoundManager`; `EmptyState` fade-in; Console `StatusBadge`, `Reset (N)` filter control, command validation feedback, and smooth search reveal while keeping `QListView#consoleOutput` virtualization untouched.
4. **Arabic Font Fallback Fix:** Unconditionally registers bundled `Noto Sans Arabic`, includes it in monospace fallback, registers non-cyclic `QFont::insertSubstitutions` for `Inter` and `JetBrains Mono`, and ensures bare `QLineEdit` vertical padding accommodates Arabic ascenders.

## Verified Metrics (`QT_QPA_PLATFORM=offscreen`, Windows x64 Release)
- **Full CTest Suite (`scripts/validate-local.ps1`):** **`39/39` passed (`100%`, `161.60 s`)**, zero new compiler warnings.
  - `phase20-stage3-updates`: `Passed` (`2.43 s`)
  - `phase28-modernization-stage5`: `Passed` (`2.99 s`)
- **Stage 5 Benchmark & Runtime Line:**
  `Modernization Stage 5 PASSED | console10k=40ms | search10k=23ms (200 hits) | ws=65.8 MiB | commit=42.0 MiB | animSamples=240 | median=16.07ms | p95=17.12ms | max=435.75ms | arabicLoaded=1`
  - 10,000-line ANSI + Bedrock + Arabic log parse: **`40 ms`**
  - 10,000-line `LogQuery` search (`200` hits): **`23 ms`**
  - Working set: **`65.8 MiB`** (`commit=42.0 MiB`)
  - Animation pacing (`240` samples, offscreen): **`median=16.07 ms`**, **`p95=17.12 ms`**, `max=435.75 ms` (includes initial window/font/dialog cold-frame spike; not a physical compositor measurement)

## Bugs Caught & Fixed During Verification
1. **Self-referential `QFont::insertSubstitutions` cycle:** Stripped primary family before inserting substitutions and always registered `Inter` / `JetBrains Mono` fallbacks.
2. **`DialogTransition` `QEvent::Show` hang:** Deferred `playOpen()` via `QTimer::singleShot(0, ...)` — resolved hangs in both `phase20-stage3-updates` and `phase28-modernization-stage5`.
3. **NotificationCenter clipping & toast overlap:** Widened panel to `490 px`, placed timestamp above card action row, and shifted `MainWindow::toastPosition()` left of an open panel.
4. **Bare `QLineEdit` Arabic ascender clipping:** Added `min-height: 28px; padding: 3px 4px;` in `resources/styles/interface.qss`.

## Visual Evidence
All 10 PNG screenshots captured under `runs/modernization-stage5/screenshots/` (excluded from Git) and visually inspected:
- `01-notif-center-empty-dark.png`, `02-notif-center-populated-dark.png`, `03-notif-center-critical-light.png`
- `04-notif-settings-dark.png`, `05-dialog-confirm-dark.png`, `06-dialog-diagnostics-dark.png`
- `07-console-live-dark.png`, `08-console-search-filtered-dark.png`, `09-arabic-fallback-english-ui.png`, `10-console-reduced-motion-dark.png`

## Honest Limitations
- Automated tests ran under `QT_QPA_PLATFORM=offscreen`; real Windows Action Center / Linux daemon popups were not triggered in a physical desktop session.
- `NativeDesktopNotifier` accurately returns `delivered=false` (`in-app fallback`) in headless/offscreen mode; Linux `notify-send` detached launches do not provide persistent click-back callbacks (tray fallback does).
- Virtualized `QListView#consoleOutput` log rows are intentionally NOT individually animated to protect throughput.
- Remaining pages (`ServerWizard`, form save/preview feedback) belong to Stage 6; compatibility engine to Stage 7; Marketplace/CurseForge removal to Stage 8.
