# Advanced Player Administration, Command Autocomplete & Hook Diagnostics

## 1. Player Administration (`src/ui/pages/Players.cpp`)

`PlayersPage` and `PlayerRecords` expose:

- **Online Players**, **Known Player History**, **Bans**, **Allowlist**, **Join/Leave Events**, **Opt-in Chat**, and **Administrative Audit Trail** (`Export audit log…` JSON save via `QSaveFile`).
- **Authenticated Companion Actions**: `message`, `broadcast`, `kick`, `ban` (with optional `0–8760` hours duration), `unban`, `grantOp`, `removeOp`, `allowAdd`, `allowRemove`, `allowOn`, `allowOff`, `refresh`.
- **Confirmation Safeguards**: Destructive or privilege-changing actions (`ban`, `unban`, `kick`, `grantOp`, `removeOp`, allowlist mutations) require an explicit `QMessageBox::question` confirmation naming both server and target player, and only enable when the connected companion advertises support.

## 2. Loader-Aware Console Autocomplete (`CommandSchema.{hpp,cpp}` & `ConsolePage.cpp`)

`suggestConsoleCommands()` combines without fabricating unsupported syntax:

- Verified dedicated server commands (`difficulty`, `help`, `list`, `say`, `save hold/query/resume`, `stop`, `time`, `weather`).
- Loader-specific commands (`plugins`, `version` for Endstone; `ll version`, `ll list` for LeviLamina).
- Complete Bedrock Game Rules (`gameruleDefinitions`, boolean `true`/`false` vs numeric bounds) when supported by the runtime.
- Live online player gamertags for targeted commands (`kick`, `op`, `deop`, `ban`, `tell`) validated against safe gamertag regex.
- Companion-reported plugin commands and aliases (`companion.commands()`) with permission hints and HTML-escaped tooltip descriptions.
- Recent safe command history (excluding lines containing secret markers).

## 3. Runtime Hook & Conflict Diagnostics (`HookDiagnostics.{hpp,cpp}`)

`diagnoseHookConflicts()` surfaces:

- Binary initialization/loading errors (`PluginInfo::error`) and blocked foreign LeviLamina DLLs on Endstone (`Blocked (LeviLamina Native Binary)`).
- Duplicate normalized plugin identities across files (`pluginIdentity(name)`).
- Coexistence warnings for native hook mods (`LeviOptimize` + `LeviAntiCheat` native tick/movement/entity hooks, or foreign native binaries alongside `Endstone Optimizer`).
- **Explicit Visibility Honesty**: Sets `hookTableLiveVisibility = false` (`visibilityLimitation`) noting that upstream loaders do not expose a live internal memory-hook table, avoiding fabricated runtime hook claims.
