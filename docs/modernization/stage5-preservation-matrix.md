# Endstone Manager — Stage 5/10 Preservation Matrix

| Existing System / Behavior | Preservation Mechanism | Verification | Status |
| --- | --- | --- | --- |
| `QListView#consoleOutput` virtualization | `ConsoleModel`, `ConsoleDelegate`, `QListView::Batched` (`512`) untouched; Stage 4 delegate still skips `consoleOutput` | `phase3-console`, `phase4-console-benchmark`, `phase28` | `IMPLEMENTED AND VERIFIED` |
| ANSI & Bedrock formatting | `terminalText()` / `parseLog()` untouched | `phase3-console`, `phase28` (10k ANSI+Bedrock+Arabic stream) | `IMPLEMENTED AND VERIFIED` |
| Console search, regex, filters, history, completion, pause, auto-scroll, export | Existing logic preserved; added `StatusBadge`, `Reset (N)` button, command validation state, smooth search reveal | `phase3-console`, `phase28` | `IMPLEMENTED AND VERIFIED` |
| Dialog modality, Escape, default buttons, focus restoration, `exec()` result codes | `DialogTransition` uses deferred `windowOpacity` animation via `AnimationEngine` without mutating modality or geometry | `phase28` (`confirm` reject + `modalDlg.exec() == Accepted`) | `IMPLEMENTED AND VERIFIED` |
| `Application Settings` existing tabs (`General`, `Typography`, `Motion & Effects`, `Updates`) | Added `"notifications"` tab cleanly; updated tab index dispatch in `MainWindow::openApplicationSettings()` | `phase20-stage3-updates`, `phase21`, `phase28` | `IMPLEMENTED AND VERIFIED` |
| `DashboardAlertList` Stage 2 layout & monitoring alerts | Added non-breaking `Dashboard::setExternalAlerts(...)` merging active `NotificationService` alerts | `phase25-modernization-stage2`, `MainWindow::syncDashboardAlerts()` | `IMPLEMENTED AND VERIFIED` |
| `SoundManager` preferences & audio backend | Existing sound assets/settings preserved; `NotificationService` emits `soundRequested` only when `soundEnabled && !quietMode` | `phase9-polish`, `SoundManager.cpp` | `IMPLEMENTED AND VERIFIED` |
| Zero flashing top-level popup windows | `NotificationCenter` is an anchored overlay child of `MainWindow::shell_`, not a separate OS window | `TopLevelWindowGuard` in `phase20`, `phase24..phase28` | `IMPLEMENTED AND VERIFIED` |
| Stages 1–4 design system, `AnimationEngine`, `MotionController`, `ControlFeedback` | Zero duplicate animation engines; all Stage 5 transitions route through `AnimationEngine` / `MotionController` | `phase24..phase28` | `IMPLEMENTED AND VERIFIED` |
| Arabic & mixed-script text under English locale | Unconditionally loads bundled `Noto Sans Arabic`, adds to monospace fallback, registers non-cyclic `QFont::insertSubstitutions` | `phase28` + visual check (`02`, `03`, `09`) | `IMPLEMENTED AND VERIFIED` |
| Separate `endstone-optimizer` repository | No edits outside `C:/Users/crash/source/endstone-manager` | Git workspace scope | `IMPLEMENTED AND VERIFIED` |
| Stage 6–10 items (remaining forms/wizard, Stage 7 compatibility, Stage 8 marketplace removal) | Untouched and deferred | Git diff scope | `DEFERRED TO A LATER STAGE` |
