# Stage 9 — High-Value Feature Prioritization Audit

## 1. Existing Capability Check (Avoiding Duplication)

Before selecting Stage 9 features, the repository was audited to avoid duplicating features already delivered in Stages 1–8:

- `ConsolePage` already includes a persistent command shortcut bar (`shortcutBar_`).
- `DiagnosticsCenter` already provides live event filtering and a diagnostic support bundle export.
- `ContentWorkspace` provides clean local Plugins/Mods, Add-ons, Compatibility, and Extensions management with legacy marketplace routes cleanly removed in Stage 8.
- `NotificationService` provides centralized rule evaluation, desktop delivery, history, and Stage 7 compatibility alerts.

## 2. Candidate Scoring Matrix

Scored 1–5 on **User Value**, **Workflow Impact**, **Engineering Risk** (5 = lowest risk), and **Performance Safety** (5 = zero/negligible overhead). Max total: 20.

| Candidate | User Value | Workflow Impact | Low Risk | Perf Safety | Total | Decision |
| --- | :---: | :---: | :---: | :---: | :---: | --- |
| **Unified Server Health Report & Sanitized Export** (`ServerHealthSnapshot`) | 5 | 5 | 5 | 5 | **20** | **Selected (Feature 1)** |
| **Dashboard Backup Readiness & Freshness Indicator** | 5 | 4 | 5 | 5 | **19** | **Selected (Feature 2)** |
| **Keyboard-First Command Palette (`Ctrl+K`)** | 5 | 5 | 4 | 5 | **19** | **Selected (Feature 3)** |
| Duplicate Console Shortcut Bar | 2 | 1 | 5 | 5 | 13 | Rejected (already exists) |
| Replacement Marketplace Provider | — | — | — | — | — | Out of scope (Stage 8 contributor boundary) |
| LeviLamina DLL Binary Bridge | 3 | 2 | 1 | 2 | 8 | Deferred (ABI compatibility unresolved) |
| Live Gameplay TPS Engine Hooks | 4 | 3 | 1 | 2 | 10 | Out of scope (belongs in Endstone Optimizer) |

## 3. Selected Features

### Feature 1 — Unified Server Health Report & Sanitized Troubleshooting Export
- Files: `src/services/ServerHealthSnapshot.{hpp,cpp}`, wired via `Dashboard` **Health Report** button and `MainWindow::openHealthReport()`.
- Aggregates live server state, process CPU/RAM, TPS/MSPT, lag incident count, online players, active Stage 5 alert counts, optional Stage 7 compatibility counts, and backup readiness into a deterministic `0–100` score and prioritized remediation list.
- Sanitizes **all** exported text in both `toJson()` and `toMarkdown()` via `net::redactCredentials(...)`.

### Feature 2 — Dashboard Backup Readiness & Freshness Indicator
- Files: `src/services/ServerHealthSnapshot.{hpp,cpp}`, `src/ui/pages/Dashboard.{hpp,cpp}`, `src/ui/MainWindow.cpp`.
- Classifies the server's `BackupRepository` manifests into `Fresh` (< 24 h), `Aging` (24 h–7 d), `Stale` (> 7 d), `No backups`, `Verify failed`, or `Unavailable` using directory-mtime + count caching (30 s TTL) so repeated refreshes never stall the UI.
- Clicking the hero badge navigates directly to `Worlds & Backups`.

### Feature 3 — Keyboard-First Command Palette (`Ctrl+K`)
- Files: `src/ui/components/CommandPalette.{hpp,cpp}`, `src/ui/MainWindow.{hpp,cpp}`.
- Lazily constructed on first `Ctrl+K` invocation (zero startup cost, zero background timers).
- Provides real-time token filtering across all workspaces/sections, configured servers, safe server lifecycle actions (Start/Stop/Restart), Health Report, Diagnostics Center, Settings, Theme toggle, and Audio Mute.
- Full keyboard navigation (`Up`/`Down`/`Enter`/`Esc`) with Dark and Light theme support.
