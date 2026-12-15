# Safe Loader Migration (`src/services/LoaderMigration.{hpp,cpp}`)

## 1. Architecture & Safety Guarantees

Endstone Manager provides both human-readable migration guidance (`loaderMigrationReport()`) and structured isolated staging + rollback (`planLoaderMigration()`, `stageLoaderMigration()`, `rollbackLoaderMigration()`) across:

- **Endstone** (`recommendedRelease()`, e.g., `0.11.17` / BDS `1.26.70.3`)
- **LeviLamina** (`26.60.14` / BDS `1.26.60.6`, Windows x64)
- **Vanilla BDS** (preserves active server BDS build by default)

## 2. Safeguards Enforced Before Any File Copy

1. **Bedrock Downgrade Protection (`downgradeBlocked`)**:
   - Compares normalized Bedrock engine versions (`content::engineVersion`). Moving a newer world onto an older BDS target (such as `Endstone 1.26.70.3 -> LeviLamina 1.26.60.6`) is marked `downgradeBlocked = true` and `eligible = false` and rejected cleanly.
2. **Platform Enforcement**:
   - Migrating to native LeviLamina is rejected on non-Windows hosts (`UnsupportedNative`).
3. **Never Convert Native Binaries Blindly**:
   - Scans installed plugins/mods (`content::installedPlugins`) and records cross-loader binaries (`Endstone Python wheel` / `.dll` / `.so` or `LeviLamina native mod`) inside `MigrationPlan::incompatiblePlugins` and `MigrationStageResult::skippedIncompatibleFiles` rather than blind-copying them into an incompatible loader directory.
4. **Isolated Staging + SHA-256 Receipt + Safe Rollback**:
   - `stageLoaderMigration()` rejects staging inside `server.directory` itself, copies `server.properties`, `allowlist.json`, `permissions.json`, and symlink-safe `worlds/`, computes SHA-256 checksums for every staged file, and writes `.endstone-manager-migration/receipt.json`.
   - The original source server remains **completely unmodified**, allowing safe isolated boot verification and instant `rollbackLoaderMigration()` cleanup (refusing to remove directories lacking `.endstone-manager-migration/receipt.json`).
