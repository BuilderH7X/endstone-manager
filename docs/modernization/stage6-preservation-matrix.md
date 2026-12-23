# Endstone Manager — Stage 6/10 Preservation Matrix

| System / Workflow | Preservation Guarantee | Automated Verification | Status |
| --- | --- | --- | --- |
| `ConfigurationWorkspace` draft/save semantics | `reviewSaveBtn_->setLoading(true)` cleared on both error & success; real atomic `commitConfig()` unchanged; zero fake success | `phase12-configuration`, `phase29` (dirty -> invalid -> valid -> real disk write) | `IMPLEMENTED AND VERIFIED` |
| `TypographySettingsPage` fonts & Arabic fallback | `Inter`, `JetBrains Mono`, `Noto Sans Arabic` preserved; preview fade does not reload fonts | `phase21`, `phase28`, `phase29` | `IMPLEMENTED AND VERIFIED` |
| `MotionSettingsPage` `Off` / `Reduced` | Preview animations stop immediately when motion is disabled or `Off` | `phase21`, `phase29` (`Balanced -> Off -> Balanced`) | `IMPLEMENTED AND VERIFIED` |
| `ServerWizard` validation & async install | Direction-aware `PageTransition` & `SmoothProgressFilter` never alter validation results or real `ServerInstaller::progress` values | `phase13-setup-network`, `phase29` (empty-name validation + clear on edit + clean reject) | `IMPLEMENTED AND VERIFIED` |
| `UpdatesPage` real download progress & checksums | `SmoothProgressFilter` intercepts `Paint` only; `progress->value()` unchanged; `SelfUpdateController` untouched | `phase20-stage3-updates`, `phase29` | `IMPLEMENTED AND VERIFIED` |
| `ServersPage` & `PlayersPage` card/tab behavior | Migrated raw `QPropertyAnimation` to `AnimationEngine` preserving `deleteLater()` on retire & tab refresh | `phase2-process`, `phase5-player-model`, `phase29` | `IMPLEMENTED AND VERIFIED` |
| `WorldsPage` world safety | World preview fade never delays switching or bypasses destructive confirmations | `phase7-workspace`, `phase29` | `IMPLEMENTED AND VERIFIED` |
| `PerformanceWorkspace` honest telemetry & Light theme | Fixed Light-mode `performanceOverviewGraphCard` background sync; no fabricated samples | `phase14-performance`, `phase29`, `11-performance-light.png` | `IMPLEMENTED AND VERIFIED` |
| Stages 1–5 suites & `TopLevelWindowGuard` | All 39 prior tests pass with zero unexpected top-level windows | `scripts/validate-local.ps1` (`40/40`) | `IMPLEMENTED AND VERIFIED` |
| Separate `endstone-optimizer` repository | Untouched | Git workspace scope | `IMPLEMENTED AND VERIFIED` |
| Stage 7 compatibility / Stage 8 Marketplace removal | Untouched and deferred | Git diff scope | `DEFERRED TO A LATER STAGE` |
