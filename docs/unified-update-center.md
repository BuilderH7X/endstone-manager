# Unified Update Center (`UpdateRegistry.{hpp,cpp}` & `UpdateCenter.cpp`)

## 1. Tracked Update Categories (`enum class UpdateCategory`)

| Category | Inspection Basis | Automatic Execution? |
| --- | --- | --- |
| **Endstone Manager** (`EndstoneManager`) | Running app version vs verified GitHub Release tag | Manual download / verified release review |
| **Endstone Runtime** (`EndstoneRuntime`) | Registered server `endstone` version vs tested setup target | Requires stopped server + explicit review |
| **LeviLamina Runtime** (`LeviLaminaRuntime`) | Registered `leviLamina` version vs pinned Windows target (`26.60.14`) | Requires Lip workflow + review |
| **Bedrock Server** (`BedrockServer`) | Server `minecraft` build vs loader-pinned BDS build | World backup warning + explicit review |
| **Companion Bridge** (`CompanionPackage`) | `inspectCompanion(server)` on **both Windows and Linux** (`endstone_manager_bridge.dll` / `.so`) | Checksum-verified install/update |
| **Endstone Optimizer** (`EndstoneOptimizer`) | `optimizerBinaryPresent()` + `optimizerRuntimeSupported()` (`0.11.17 / 26.70`) | SHA-256 verified install dialog |
| **Lip Mods** (`LipMod`) | `.lip/state.json` packages (`listInstalledLipPackages()`) | Dry-run preview + confirmed apply (`LipManager`) |
| **Plugins & Mods** (`Plugin`) | `content::installedPlugins()` versions, dependencies, sizes | Per-card provider check / import |
| **Marketplace Add-ons** (`MarketplaceAddon`) | Provenance receipts (`loadProvenanceReceipts()`) with SHA-256 | Marketplace refresh / provider portal |

## 2. User Workflow (`showUpdateCenter()`)

- Accessible from **Settings & Tools** (`Update Center`).
- Displays a sortable, filterable 6-column table (`Component`, `Category`, `Installed`, `Available / Target`, `Compatibility`, `Notes`) alongside category filter dropdown and asynchronous inspection so the UI thread stays responsive.
- Enforces `requiresReview = true` across all entries: incompatible runtime updates are never auto-installed over live worlds.
