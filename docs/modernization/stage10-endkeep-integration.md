# Stage 10 — EndKeep v0.7.0 Optional Integration

## 1. Attribution & Licensing

- **Plugin:** EndKeep v0.7.0 (independent third-party Endstone plugin)
- **Attribution:** **Created and maintained by ReallocAll**
- **Official Repository:** https://github.com/ReallocAll/endkeep
- **Official v0.7.0 Release:** https://github.com/ReallocAll/endkeep/releases/tag/v0.7.0
- **License:** MIT License — Copyright (c) ReallocAll

Endstone Manager does **not** own, vendor, redistribute, or bundle EndKeep's source code, plugin assets, or wheel files. ReallocAll does not endorse Endstone Manager, and EndKeep is not an official component of Endstone itself.

## 2. UI Placement

Integrated natively into **Worlds & Backups → Backups** (`src/ui/components/EndKeepCard.{hpp,cpp}` inside `MaintenancePage`):
- Header shows `EndKeep v0.7.0 — Incremental World Backups`, `Optional · Third-Party Plugin` badge, and live compatibility/installation status badge.
- Visibly displays **Created and maintained by ReallocAll** (clickable link to the official repository) and the MIT license notice.
- Actions:
  - `Install EndKeep` (enabled only when environment is compatible and the server is stopped; requires explicit confirmation).
  - `View Release` (opens `https://github.com/ReallocAll/endkeep/releases/tag/v0.7.0`).
  - `Learn More` (opens themed dialog with manual pip instructions, compatibility table, v0.7.0 migration notes, and backup separation guidance).

## 3. Verified Official Release Assets & Checksums

Authoritative checksums fetched directly from `https://github.com/ReallocAll/endkeep/releases/download/v0.7.0/SHA256SUMS`:

| Platform / Arch | Wheel Asset | SHA-256 |
| --- | --- | --- |
| Windows x86-64 | `endstone_endkeep-0.7.0-py3-none-win_amd64.whl` | `603e150e41cdbbe829b9c4b98e1ab94dbbf7cd778c183f1e64146dfe2b39b82a` |
| Linux x86-64 (`glibc >= 2.34`) | `endstone_endkeep-0.7.0-py3-none-manylinux_2_28_x86_64.manylinux_2_34_x86_64.whl` | `5b498f244bfacc5346c11b842322daad9d0c9e7d7682f7336abb381775b9d3f4` |

## 4. Compatibility & Safety Enforcement (`src/services/EndKeepService.{hpp,cpp}`)

1. **Environment requirements:** Endstone `>=0.11,<0.12`, server Python `>=3.12,<3.16`, Windows or Linux `x86_64`, Linux `glibc >= 2.34`.
2. **Server-only Python:** Resolves `server.runtime`, Python adjacent to `server.executable`, or `.venv`/`venv` inside the server directory. Never silently falls back to system Python.
3. **Strict HTTPS origin & dual checksum verification:** Only accepts URLs under `https://github.com/ReallocAll/endkeep/releases/download/v0.7.0/`; verifies downloaded wheel SHA-256 against **both** live `SHA256SUMS` and the pinned v0.7.0 digest.
4. **Running-server guard:** Refuses automatic installation while the server is running; never forces a stop or restart.
5. **Honest activation status:** Displays `Installed — restart required` after pip installation; upgrades to `Active — verified after startup` only when the authenticated companion reports EndKeep loaded.
6. **Rollback on failure:** Runs `pip uninstall -y endstone-endkeep` on install or post-install metadata failure only if EndKeep was not previously installed (never uninstalls a working prior version on failed upgrade).
7. **Backup repository separation:** `validateRepositorySeparation()` rejects identical, parent, or nested paths between Endstone Manager's backup directory and EndKeep's repository.

## 5. EndKeep v0.7.0 Notes & Honest Scope

- EndKeep primarily backs up the active world; server settings, plugins, and other files may require separate coverage (such as Endstone Manager's own backups).
- Storage savings vary by server; EndKeep maintains repository, raw, latest-state, and work structures that can use substantial temporary disk space. Maintainer-reported benchmarks are illustrative, not guaranteed.
- v0.7.0 migrates configuration key `commands.confirm_delete` → `commands.require_confirmation`.
- Restore-on-restart in v0.7.0 is documented for native Endstone only (not LeviStone or other compatibility layers).

## 6. Verification Scope (Mocked vs. Real Runtime)

- **Verified by automated tests (`phase33-modernization-stage10`):** Compatibility matrix, URL/SHA-256 validation, tampered wheel rejection, repository separation guard, mocked `pip` install/rollback, UI rendering/attribution/MIT notice in Dark & Light themes, and independent `BackupRepository` regression.
- **Not verified in Stage 10:** Live HTTPS download & real Endstone `0.11.x` gameplay execution of `/backup help`, `/backup status`, incremental backup creation, export, and isolated restore inside a live disposable Endstone server.
