# Lip Integration & Reviewed Mod Operations

## 1. Safety-First Package Workflow (`src/services/LipManager.{hpp,cpp}`)

Phase 7 integrates reviewed Lip package management into [`ContentPage`](../src/ui/pages/ContentPage.cpp) without running blind shell commands:

1. **Strict Specifier Validation (`validateLipPackageSpec()`)**:
   - Rejects shell metacharacters, path traversal segments (`..`), whitespace injection, malformed URLs, or empty specifiers before constructing any `lip` invocation.
2. **Core Package Protection (`isProtectedCoreLipPackage()`)**:
   - Prevents accidental uninstallation of core runtime dependencies (such as LeviLamina itself) through normal mod removal actions.
3. **Dry-Run Preview (`previewLipOperation()`)**:
   - Resolves `lip` dry-run changes first and surfaces affected packages, target server directory, and exact action summary to the user.
4. **Confirmed Execution & Backup (`executeLipPlan()`)**:
   - Backs up `.lip/state.json` prior to executing `lip install` / `update` / `uninstall` so users can safely roll back metadata if an upstream operation fails.
5. **Local State Inspection (`listInstalledLipPackages()`)**:
   - Reads `.lip/state.json` directly on disk to reflect installed mod versions and origins cleanly alongside content cards.

## 2. Curated LeviLamina Mods (`curatedLeviLaminaMods()`)

| Package | Upstream Version | Loader Target | Important Scope / Compatibility Notes |
| --- | --- | --- | --- |
| `LeviOptimize` | `0.18.0` | LeviLamina (`Windows x64`, `BDS 1.26.60.x`) | Native engine patch mod (GPL-3.0); mutually exclusive hook risks must be reviewed against other native patch mods. |
| `LeviAntiCheat` | `0.18.0` | LeviLamina (`Windows x64`, `BDS 1.26.60.x`) | Closed-source upstream anticheat mod; Endstone Manager relies strictly on published catalogue/package metadata. |
| `LeviStone` | `v0.11.15-post.1` | LeviLamina (`Windows x64`) | **Python-only Endstone plugin adapter**: supports Python Endstone plugins on LeviLamina; native C++ Endstone DLL plugins are **not** supported. |

## 3. UI & Verification

- Wired reviewed `LipManager` dry-run preview + confirmed install/apply actions into [`ContentPage.cpp`](../src/ui/pages/ContentPage.cpp).
- Verified by [`tests/Phase15CompanionLip.cpp`](../tests/Phase15CompanionLip.cpp) (`phase15-companion-lip`: `0.02–0.04 s` across Local, Windows CI, and Linux CI) and existing `--lip-changes-test` CI checks.
