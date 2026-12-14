# Content Management Security, Dependencies & Rollback (v1.2.0 Phase 3)

## 1. Built-In & Protected Runtime Safeguards

- **Protected Built-in BDS Packs**: `content::removePack()` loads any server baseline and calls `isVerifiedBuiltinPack()`. Removal attempts on official BDS `behavior_packs` or `resource_packs` abort with an error before creating a destructive transaction or deleting any files.
- **Protected Manager Companion**: `endstone_manager_bridge.dll` cannot be disabled or uninstalled from `ContentPage` or `changePlugin()`. Bulk selection excludes `protectedPlugin` and `protectedBuiltin` entries automatically and displays companion status as **Companion Connected** vs. **Bridge DLL Installed (Offline)** only according to actual `CompanionConnection::state()`.
- **Loader Separation**: Native LeviLamina DLL mods remain strictly separated from Endstone servers; raw PE/ELF checks reject incompatible foreign DLLs (`Phase6Content`), and Lip CLI execution remains guarded for Phase 7.

## 2. Contextual Plugin/Mod Config Safety (`isSafePluginConfigPath`, `editPluginConfigFile`)

- Strictly rejects `../`, symlinks/reparse points (`pathWithoutLinks`), dotfiles, binary extensions (`.dll`, `.so`, `.exe`, `.whl`), and paths outside `plugins/`, `config/`, or `mods/`.
- Validates edited `.toml` (`toml++`), `.yaml`/`.yml` (`yaml-cpp`), `.json` (`QJsonDocument`), `.properties`, `.ini`, `.cfg` content via `content::validateConfig()` BEFORE committing via `content::Transaction` (`replaceFile`), leaving atomic rollback snapshots available if needed.

## 3. Dependency Graph & Transactional Rollback (`DependencyGraph`, `ContentTransaction`)

- `buildPluginDependencyGraph()` and `buildPackDependencyGraph()` inspect forward transitive dependencies (`depth <= 3`), cycle paths (`GraphRelationState::Circular`), missing/optional packages, version conflicts, and **reverse dependents** (`tier = -1`) so disabling or removing a shared dependency warns clearly which active packages depend on it.
- Multi-world pack activation refuses to remove dependencies still required by another pack in the target world, backs up the target world cleanly before editing `world_behavior_packs.json` / `world_resource_packs.json`, and supports atomic single-operation rollback (`Transaction::rollbackLatest`).
- Bulk operations display an explicit review dialog listing affected packages and report partial per-item errors honestly instead of claiming atomic multi-package rollback across separate items.
