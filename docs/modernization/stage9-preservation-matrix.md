# Stage 9 — Feature Preservation Matrix

| Area / Stage | Capability | Status in Stage 9 | Verification |
| --- | --- | --- | --- |
| Core / Stages 1–6 | Native C++20 / Qt 6 Widgets / CMake, Windows & Linux | Preserved | Release build + 42 CTests + Win/Linux CI |
| Stage 1 | Design tokens, `AnimationEngine`, bundled Inter / JetBrains Mono | Preserved | `phase24-modernization-stage1` + screenshots |
| Stage 2 | Redesigned Dashboard, KPI cards, live graphs, player roster, activity feed | Preserved & Optimized | `phase25-modernization-stage2`, `phase32-modernization-stage9` |
| Stage 3 | Sidebar, section tabs, `PageTransition`, responsive collapse | Preserved | `phase26-modernization-stage3` + `dashboard-narrow.png` |
| Stage 4 | Animated controls, `ActionButton`, `StatusBadge`, focus rings | Preserved | `phase27-modernization-stage4` |
| Stage 5 | Dialogs, Console, `NotificationService`, `NotificationCenter`, desktop notifier | Preserved | `phase28-modernization-stage5` |
| Stage 6 | Remaining animation coverage & `MotionController` profiles | Preserved | `phase29-modernization-stage6` |
| Stage 7 | `CompatibilityEngine`, `CompatibilityPage`, refactored `SoundManager`, `SoundSettingsPage` | Preserved & Optimized | `phase30-modernization-stage7` + verdict parity check |
| Stage 8 | Audio priority fix (`c79210d`), legacy Marketplace/CurseForge removal, `ContentProviderBoundary.hpp` | Preserved Untouched | `phase31-modernization-stage8` |
| Stage 9 | Manifest parse cache + $O(N)$ CompatibilityEngine indexing | **New** | `phase32-modernization-stage9` (`2.09×–2.45×` warm speedup) |
| Stage 9 | `ConsoleDelegate` LRU style cache + `LogEntry` fast-paths | **New** | `phase32-modernization-stage9` (`-17.2%` paint/sizeHint) |
| Stage 9 | Dashboard repaint guards & player-count reconciliation | **New** | `phase32-modernization-stage9` |
| Stage 9 | `net::redactCredentials` key-value secret redaction | **Hardened** | `phase32-modernization-stage9` |
| Stage 9 | `ServerHealthSnapshot` + Health Report dialog + sanitized JSON/Markdown export | **New** | `phase32-modernization-stage9` + screenshots |
| Stage 9 | Dashboard Backup Readiness badge (mtime-cached, clickable to Worlds & Backups) | **New** | `phase32-modernization-stage9` + screenshots |
| Stage 9 | Lazy `Ctrl+K` `CommandPalette` overlay (workspaces, servers, actions) | **New** | `phase32-modernization-stage9` + screenshots |
| Boundaries | `endstone-optimizer`, `main`, release tags, Stages 1–8 branches | Untouched | `git status` / `git diff` |
| Marketplace | Replacement Marketplace implementation | Intentionally Not Implemented | Contributor boundary preserved |
