# Stage 9 — Performance Audit

## 1. Scope

Audited hot paths across Endstone Manager on branch
`codex/modernization-stage9-features-performance` (branched from verified Stage 8
commit `b6beb8bc55887b001ab266cef04ac19ecfe6ebf8`) to identify genuine,
measurable bottlenecks prior to applying targeted optimizations.

## 2. Confirmed Bottlenecks & Implemented Fixes

### 2.1 Compatibility Engine & Manifest Parsing (`CompatibilityEngine.cpp`, `BedrockPacks.cpp`)
- **Problem:** Repeated $O(N^2)$ linear scans over `report.items` during duplicate UUID detection, duplicate module UUID detection, conflicting dependency constraint checks, world reference version/activation matching, duplicate plugin ID detection, plugin dependency graph checks, and circular dependency display/reporting. Every repeat scan also re-read and re-parsed every `manifest.json` from disk.
- **Fix:**
  - Built $O(1)$ hash indexes once per scan (`itemIndexById`, `itemIndicesByUuid`, `itemIndicesByUuidVer`).
  - Added a bounded (512-entry), mutex-protected LRU manifest parse cache in `BedrockPacks.cpp` (`parseManifest()`), keyed on canonical `manifest.json` path + target engine version and strictly invalidated whenever `fileSize`, `lastModifiedMSecs`, or `metadataChangeTimeMSecs` changes. Packs declaring `script` modules are excluded from caching because external `.js` entry files can change independently of `manifest.json`.
  - Exposed `clearCacheForTesting()` and `cacheStatsForTesting()` to verify cache hits and disk-edit invalidation.
- **Measured Result:** Warm repeat scans improved **2.09×–2.45×** (`10 packs`: `12.23 → 5.86 ms`; `50 packs`: `53.66 → 22.30 ms`; `150 packs`: `159.50 → 65.14 ms`) with exact verdict parity (`1`, `13`, `43` issues).

### 2.2 Console Parsing & Rendering (`LogEntry.cpp`, `ConsoleView.{hpp,cpp}`, `ConsolePage.cpp`)
- **Problem:**
  - `terminalText()` allocated/queried a `QMap<QChar, QColor>` for Bedrock material color codes and ran full style-tracking loops even on plain log lines without control/section characters.
  - `parseLog()` executed regex checks even when marker characters (`[`, `<`, `P`) were absent.
  - `ConsoleDelegate::paint()` and `sizeHint()` re-parsed ANSI/Bedrock sequences (up to 2,048 chars per row) and constructed a fresh `QFontMetrics(consoleFont)` on every single paint/layout call.
  - `ConsolePage::updateStatus()` called `stateBadge_->setAppearance(theme_)` on every 1-second tick.
- **Fix:**
  - Replaced `QMap` with inline `bedrockMaterialColor()` `switch` and `hexNibble()` helper; added lossless `needsTerminalParse()` fast-path in `terminalText()`.
  - Added marker fast-paths in `parseLog()`.
  - Added a bounded (512-entry) LRU `StyledLog` cache + cached `QFontMetrics` line height inside `ConsoleDelegate`, cleared on `reloadPreferences()`.
  - Removed redundant per-tick `stateBadge_->setAppearance(theme_)` in `ConsolePage::updateStatus()`.
- **Measured Result:** `parse10kMs`: `42.13 → 39.22 ms` (`-6.9%`); `terminalText5kMs`: `2.45 → 2.08 ms` (`-14.8%`); `delegate500SizeHintPaintMs`: `62.48 → 51.72 ms` (`-17.2%`).

### 2.3 Dashboard Live-Update & Repaint Guards (`Dashboard.{hpp,cpp}`, `DashboardWidgets.cpp`)
- **Problem:**
  - `Dashboard::updateStatus()` unconditionally called `status_->setStyleSheet(...)` (triggering Qt stylesheet repolish), set unchanged text/tooltips, and reloaded the server icon pixmap on every status update.
  - `DashboardKpiCard::setValue()` / `setProgress()`, `DashboardAlertList::setStatusFooter()`, and `DashboardPlayerRoster::setRoster()` applied redundant widget updates even when values had not changed.
  - `updatePlayerCount()` and `updatePlayerRoster()` differed slightly in staleness checks and did not reconcile `players` array size vs `onlinePlayers()`.
- **Fix:**
  - Cached `lastStatusColor_` and `lastServerIconKey_`, and added equality guards on status/name/address/version labels and tooltips.
  - Added equality guards across `DashboardKpiCard`, `DashboardAlertList`, and `DashboardPlayerRoster`.
  - Unified `!companion.telemetryStale()` checks, clamped player counts to `>= 0`, and reconciled `qMax(reported, arrCount)` cleanly.

### 2.4 Security Hardening Discovered by Stage 9 Testing (`HttpTransport.cpp`)
- **Problem:** `net::redactCredentials()` redacted URL query tokens and `Authorization: Bearer` headers but missed standalone `password=`, `passwd=`, `secret=`, `token=`, and `api_key=` key-value pairs in exported text.
- **Fix:** Added a case-insensitive key-value secret redaction pattern (`kvSecrets`) in `src/services/HttpTransport.cpp`, protecting `ServerHealthSnapshot` exports and every other caller of `net::redactCredentials()`.

## 3. Non-Goals & Deferred Items
- No speculative thread-pool rewrites or changes to working `MonitoringService` sampling semantics.
- No changes to `ContentProviderBoundary.hpp` or Endstone Optimizer.
- Physical GPU frame timing and real audio hardware output latency remain outside offscreen CI measurement.
