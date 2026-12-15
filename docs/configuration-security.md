# Configuration Security, Atomic Writes & Port Validation (v1.2.0 Phase 4)

## 1. Input & Path Safety (`Configuration.cpp`)

- **Canonical Path & Symlink Guards**: `readConfig()` and `commitConfig()` reject non-permitted relative paths, `../` traversals, `.local/` internals, symlinks/reparse points (`pathWithoutLinks()`), and symlinked `server.properties` targets.
- **Encoding & Size Limits**: Enforces `2 MiB` read/validation cap (`configLimit`), rejects invalid UTF-8 sequences via `QStringDecoder::Utf8`, and rejects embedded NUL (`\0`) bytes and multi-line injection in property values.
- **Format & Schema Checks**: Validates JSON (`QJsonDocument`), YAML (`YAML::LoadAll`), TOML (`toml::parse`), INI/`properties` (`name=value` lines), and typed `server.properties` bounds (`server-port`, `server-portv6`, `view-distance`, `tick-distance`, `max-threads`, `compression-threshold`, `level-name` safe single directory name, literal IPs for `server-ip`/`server-public-ip`, and `server-udp-ports` syntax).
- **Duplicate Key Handling**: `findDuplicateKeys()` flags duplicate active keys explicitly and `deduplicateKeys()` lets users pick the intended value while preserving comments, unknown keys, BOM, and CRLF/LF endings.

## 2. Sensitive Data Protection

- `isSensitiveKeyName()` and `maskedPreview()` redact lines matching `password`, `passcode`, `secret`, `token`, `api_key`, or `credential` across Raw `Copy masked`, Change Review diffs, exported partial configs (by default), and revision history metadata (`config-history.json` stores key names/timestamps only, never raw secret values).
- `planImportProperties()` skips sensitive keys and target-specific network/identity keys (`server-ip`, `server-public-ip`, `level-name`, `server-port`, `server-portv6`) unless explicitly overridden in review, and warns on loader or BDS version mismatch.
- `online-mode`: Turning off Xbox Live authentication triggers an explicit security confirmation warning and preserves the constraint against combining `online-mode=false` with `allow-list=true`.

## 3. Atomic Transactions & Rollback

- [`commitConfig()`](../src/content/Configuration.cpp) stages writes through [`content::Transaction`](../src/content/ContentTransaction.hpp) under an offline directory lock (`lockOfflineDirectory`), verifies that `server.properties` on disk matches `originalFile().original` (rejecting silent overwrites on concurrent external modification), backs up the previous file, commits atomically, records a bounded revision entry (`recordConfigRevision()`), and supports full restore via `Transaction::rollbackLatest()` or the History dialog.

## 4. UDP Port & NetherNet Conflict Validation

- [`checkPortConflicts()`](../src/content/ConfigSchema.cpp) distinguishes `ConfirmedActive` (running managed servers, same-server `server-port == server-portv6`, or real failed `QUdpSocket::bind` UDP probes) from `PotentialOffline` (offline registered servers sharing a port or missing `server-public-ip` in explicit external NetherNet hosting mode).
- UDP socket probing binds real UDP sockets (`AnyIPv4`/`AnyIPv6`, never confusing TCP port status with UDP availability) only when requested or saving, avoiding passive UI stalls and never terminating external processes.
