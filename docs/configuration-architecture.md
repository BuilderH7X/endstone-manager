# Configuration Architecture & Phase 5 Reuse Interfaces (v1.2.0 Phase 4)

## 1. Navigation & Section Structure

Endstone Manager preserves the eight primary sidebar destinations introduced in Phase 1 while transforming [`ConfigurationWorkspace`](../src/ui/pages/ConfigurationWorkspace.hpp) into a lazy, interactive native C++20 / Qt 6 Widgets settings workspace with six internal sections:

1. **General** (`general`): Core identity, player capacity, default & forced game modes, difficulty, safe `level-name` world selector with `Worlds…` shortcut, new-world-only `level-seed` explanation, permission level, and `allow-list` with `Players…` shortcut.
2. **Gameplay** (`gameplay`): `allow-cheats` (with achievement impact note), `view-distance`, `tick-distance`, `player-idle-timeout`, `texturepack-required`, plus collapsible `ExpandableSection` for `server-authoritative-movement`, `server-authoritative-block-breaking`, `correct-player-movement`, `chat-restriction`, and `disable-player-interaction`.
3. **Network** (`network`): Live loader + BDS version summary, UDP port & NetherNet conflict diagnostics banner (`networkConflictNotice_`), `server-port`, `server-portv6`, `online-mode` (confirmation prompt when disabling), `enable-lan-visibility`, `transport`, explicit external-hosting toggle (`configExternalHostingCheck`), `server-public-ip`, and expandable `server-ip` / `server-udp-ports`.
4. **Performance** (`performance`): Reviewed presets (`Low-resource`, `Balanced`, `High-capacity`, plus `Optimizer Advisor` when `latestOptimizerAdvisor()` finds a report), `max-threads` (with honest scaling note), `view-distance`, `tick-distance`, `compression-threshold`, `compression-algorithm`, and expandable diagnostic logging options.
5. **Game Rules** (`gamerules`): Redesigned [`GamerulesPage`](../src/ui/pages/GamerulesPage.hpp) supporting 15 Bedrock Edition rules, category filtering, explicit `Offline` / `Unsupported` / `Unknown` / `Pending` / `Confirmed` / `Applied` / `Failed` states, server/session identity guards, and live readback verification on running Endstone servers.
6. **Advanced** (`advanced`): Synchronized inline `RawCodeEditor` (`PropertiesHighlighter` + custom line-number gutter + Find/Replace + cursor coordinates + `Copy masked` + duplicate-key detection notice) alongside contextual plugin config deep-links via [`ConfigurationPage`](../src/ui/pages/ConfigurationPage.hpp).

## 2. Synchronized Structured & Raw Draft (`ConfigDraft`)

- Structured controls and raw text share one per-server [`ConfigDraft`](../src/content/ConfigSchema.hpp) stored in `drafts_[serverId]`:
  - Changing any structured widget calls `ConfigDraft::setProperty()`, which updates only changed keys in `rawBytes_` via [`patchProperties()`](../src/content/Configuration.cpp), preserving comments, blank lines, unknown properties, UTF-8 BOM, and CRLF/LF line endings.
  - Editing raw text calls `ConfigDraft::setRawBytes()`. Valid changes synchronize structured widgets immediately; temporarily invalid raw syntax preserves the user's raw text and displays `rawParseError()` without wiping structured state.
  - Switching servers saves the previous server's draft in memory, rewires the visible-only `QFileSystemWatcher`, and isolates dirty state per server. `MainWindow::closeEvent()` calls `ConfigurationWorkspace::confirmBeforeClose()`.

## 3. External Edits, Restart Tracking & Bounded Revision History

- **Visible-Only External Modification Detection**: When visible, `ConfigurationWorkspace` watches `server.properties` (`450 ms` coalesce timer); when hidden, watching stops (`hideEvent`). If disk bytes change outside Manager while a dirty draft exists, an `InlineNotice` offers `Reload from disk` or `Keep draft` without losing unsaved edits.
- **Restart-Required Tracking**: Saving against an online server records affected keys in `pendingRestartChanges_` and shows a persistent `InlineNotice` with `Restart server now…` (displaying known online player count from `CompanionConnection::onlinePlayers()`) until restart occurs.
- **Revision History**: [`recordConfigRevision()`](../src/content/ConfigSchema.cpp) stores bounded snapshots (capped at `25` entries) under `<serverDir>/.endstone-manager/config-history.json` + `config-revisions/` without storing raw credentials in metadata.

## 4. Reusable Interfaces Exposed for Phase 5 (Server Creation & Quick Setup)

Phase 5 (`ServerWizard`) can reuse these native APIs from [`ConfigSchema.hpp`](../src/content/ConfigSchema.hpp) before server creation without duplicating validation or `server.properties` builders:

- `serverPropertySchemaForVersion(bdsVersion, loader)` / `serverPropertySchema(def)` — metadata, descriptions, bounds, defaults, and loader/version compatibility.
- `buildDefaultProperties(def, presetId)` — clean initial `ServerProperties` map honoring selected ports and optional preset/Optimizer tuning.
- `performancePresets(def)` — `Low-resource`, `Balanced`, `High-capacity`, and `Optimizer Advisor` presets.
- `validatePropertyValue(spec, value)` and `validateConfig("server.properties", bytes)` — single validation path for wizard controls and disk saves.
- `checkPortConflicts(target, props, allServers, externalHosting, probeSockets)` — IPv4/IPv6 uniqueness, running vs. offline server conflict classification, `server-udp-ports` range overlaps, UDP socket bind probing, and external NetherNet `server-public-ip` readiness checks.
- *(Note: automatic firewall rule creation, public IP discovery, and DDNS assistants remain intentionally deferred to Phase 5.)*
