# Content Origin Classification & Provenance (v1.2.0 Phase 3)

Implemented in [`src/content/ContentProvenance.hpp`](../src/content/ContentProvenance.hpp) and [`src/content/ContentProvenance.cpp`](../src/content/ContentProvenance.cpp), reusing Phase 2's `.endstone-manager/marketplace-provenance.json` storage ([`MarketplaceModels.cpp`](../src/marketplace/MarketplaceModels.cpp)).

## 1. Seven Origin Classifications (`ContentOrigin`)

| Classification | Default Add-ons Visibility | Protection / Behavior |
| --- | --- | --- |
| `MarketplaceInstalled` | Shown | Receipt matched to `marketplace` / provider (`levimc`, `github`, `curseforge`, `bedrinth`, etc.) |
| `ManagerInstalled` | Shown | Imported via Endstone Manager Import Center or migrated legacy `em_<uuid>_<version>` folder |
| `ManuallyInstalled` | Shown | Absent from clean BDS built-in inventory on a verified BDS version, or explicitly confirmed by user (`confirmPackOrigin`) |
| `WorldLocalCustom` | Shown | Located inside `worlds/<world>/behavior_packs` or `resource_packs` |
| `VerifiedBuiltinBds` | **Hidden** (toggle via `Show built-in Minecraft packs`) | Read-only protected section; `content::removePack()` rejects uninstall attempts |
| `UnverifiedOrigin` | Shown transparently | Used when server BDS version is unknown / outside verified `1.20.x–1.26.x` without a captured `bds-baseline.json`; never falsely hidden as built-in |
| `InvalidOrConflicting` | Shown prominently | Pack fails manifest validation, minimum engine checks, or dependency checks |

## 2. Version-Aware Clean BDS Reference Inventory (`builtinReferenceInventory`)

- Clean BDS identification **never relies on folder names alone** — custom packs named `vanilla_custom` with custom UUIDs remain visible (`ManuallyInstalled`).
- Instead, `isVerifiedBuiltinPack(pack, bedrockVersion, baseline)` requires:
  1. Global pack directory (not world-local),
  2. Verified Bedrock engine version (`1.20.0 <= version <= 1.26.999`) or a server-local clean baseline (`.endstone-manager/bds-baseline.json`), and
  3. Exact lowercase manifest UUID + `PackKind` match against 31 official clean BDS `1.20.x–1.26.x` pack identities (`vanilla` behavior `fe9f8597-...`, `vanilla` resource `0575c61f-...`, `vanilla_base` `9ae3d2cc-...`, `chemistry` behavior/resource families, `editor`, `editor-annotations`, `experimental_*`, `offhand_parity`, and `server_*_library`).
- Verified against real local clean BDS pack tree (`C:\Users\crash\source\endstone-optimizer\runs\provision`): **141/141 clean built-in packs** classified as `VerifiedBuiltinBds`, `1/1` injected custom extension classified as `ManuallyInstalled`, `0` unexpected classifications.

## 3. Combined Behavior + Resource Grouping (`groupRelatedPacks`)

- Behavior and resource packs are combined into a single logical `AddonGroup` card **only** when linked by:
  - Explicit manifest UUID dependency (`dependencies[].uuid`), OR
  - Shared installation provenance receipt (`relatedPackIds`, `installedSha256`, or same `providerKey` + `listingId`).
- Unrelated packs with similar names are intentionally kept as separate cards.

## 4. Migration, Reconciliation & Schema v2 Receipts

- Pre-provenance `em_*` folders and manually placed custom packs on verified BDS servers require zero reinstallation.
- `ProvenanceReceipt` schema v2 preserves full backwards compatibility with Phase 2 receipts and adds `installMethod`, `targetServerId`, `relatedPackIds`, plus `reconcileProvenanceReceipts()` and `removeProvenanceReceipts()` to clean up entries when packages are uninstalled or rolled back.
