# Compatibility Intelligence — Validation Matrix

All checks below are executed automatically by `phase30-modernization-stage7` (`tests/Phase30ModernizationStage7.cpp`).

| Scenario | Fixture / Input | Expected Code / Result | Verification Status |
|---|---|---|---|
| Valid Bedrock BP & RP | Well-formed `manifest.json` (`format_version: 2`, matching `min_engine_version`) | `Compatible`, `StaticVerified` | Automated Test Passed |
| Malformed JSON manifest | `{ not valid json` in `behavior_packs/bad_json/manifest.json` | `MANIFEST_MALFORMED_JSON` | Automated Test Passed |
| Invalid header UUID | `"uuid": "not-a-uuid"` | `MANIFEST_HEADER_INVALID` | Automated Test Passed |
| Folder vs module type mismatch | `resources` module inside `behavior_packs/` | `PACK_FOLDER_TYPE_MISMATCH` | Automated Test Passed |
| Server Bedrock version too old | `min_engine_version: [1, 99, 0]` vs server `1.21.50` | `RUNTIME_ENGINE_TOO_OLD` (`Critical`) | Automated Test Passed |
| Unknown server Bedrock version | Empty `server.minecraft` | `ENGINE_UNKNOWN`, `Unknown` status | Automated Test Passed |
| Experimental Script API | `@minecraft/server` `1.12.0-beta` | `SCRIPT_EXPERIMENTAL_API` (`Warning`) | Automated Test Passed |
| Internal Script API | `@minecraft/server` `1.0.0-internal` | `SCRIPT_INTERNAL_MODULE` (`Error`) | Automated Test Passed |
| Missing required dependency | Dependency UUID not installed | `DEP_MISSING` (`Critical`) | Automated Test Passed |
| Dependency version mismatch | Requires `2.0.0`, installed `1.0.0` | `DEP_VERSION_MISMATCH` (`Error`) | Automated Test Passed |
| Circular dependency (A ↔ B) | `CycleA` ↔ `CycleB` mutual UUID deps | `DEP_CYCLE` (`Error`) | Automated Test Passed |
| Duplicate pack UUID + version | Two packs sharing header UUID & version | `CONFLICT_DUPLICATE_UUID` (`Error`) | Automated Test Passed |
| Duplicate module UUID | Two packs sharing module UUID | `CONFLICT_DUPLICATE_MODULE_UUID` (`Error`) | Automated Test Passed |
| World references missing pack | `world_behavior_packs.json` referencing uninstalled UUID | `WORLD_REF_MISSING_PACK` (`Error`) | Automated Test Passed |
| Malformed world pack config | `{ broken` in `world_behavior_packs.json` | `WORLD_CONFIG_MALFORMED` (`Critical`) | Automated Test Passed |
| Archive path traversal | Real ZIP containing `../evil.json` | `ARCHIVE_PATH_TRAVERSAL` (`Critical`) | Automated Test Passed |
| Archive absolute path | Patched real ZIP containing `/etc/passwd` | `ARCHIVE_PATH_TRAVERSAL` (`Critical`) | Automated Test Passed |
| Archive directory depth limit | Real ZIP nested 19 levels deep (> 16) | `ARCHIVE_DEPTH_LIMIT` (`Critical`) | Automated Test Passed |
| Archive entry count limit | Real ZIP with 3 entries under limit `2` | `ARCHIVE_ENTRY_LIMIT` (`Critical`) | Automated Test Passed |
| Corrupt archive | Non-ZIP bytes with `.mcpack` extension | `ARCHIVE_CORRUPT` (`Critical`) | Automated Test Passed |
| Blocking cancellation | `std::atomic_bool cancelled{true}` | `report.cancelled == true` | Automated Test Passed |
| Async service completion | `CompatibilityService::requestScan(...)` | Emits `scanFinished`, caches report | Automated Test Passed |
| Stage 5 alert raise | Sync report with warning/critical issues | Active `AlertCategory::Content` alerts raised | Automated Test Passed |
| Stage 5 alert deduplication | Sync identical report twice | Active alert count unchanged | Automated Test Passed |
| Stage 5 alert auto-resolve | Sync clean report for same `serverId` | Active compatibility alerts resolved | Automated Test Passed |
| JSON & Markdown export | `toJson()`, `toMarkdown()` | Item count matches; disclaimer & codes present | Automated Test Passed |
| Live runtime gameplay compatibility | Real BDS execution with active players | Not claimed by static engine | Runtime Unverified |
