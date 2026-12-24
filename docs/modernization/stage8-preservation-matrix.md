# Stage 8 Preservation Matrix

Verifies that all unrelated features remain intact after the Stage 7 audio priority fix and Stage 8 legacy Marketplace / LeviCatalogue / CurseForge removal.

| Subsystem / Feature | Status | Evidence |
|---|---|---|
| Stage 7 typed sound priority & Stage 5 severity routing | `IMPLEMENTED AND VERIFIED` | Separate commit `c79210d`, `phase30-modernization-stage7` |
| Sound & Audio Settings UI (`SoundSettingsPage`) | `IMPLEMENTED AND VERIFIED` | `phase30-modernization-stage7`, preserved untouched |
| Physical audio hardware playback | `IMPLEMENTED, NOT FULLY VERIFIED` | Headless CI / offscreen environment |
| Compatibility Intelligence Engine (`CompatibilityEngine`) | `IMPLEMENTED AND VERIFIED` | Runs independently with 0 marketplace providers (`phase30` & `phase31`) |
| Compatibility UI tab (`CompatibilityPage`) | `IMPLEMENTED AND VERIFIED` | Screenshot `03-content-compat-dark.png` + `phase31-modernization-stage8` |
| Local Plugins & Mods management (`ContentPage`) | `IMPLEMENTED AND VERIFIED` | Preserved; empty-state CTA now routes to local Import |
| Local Bedrock Add-ons management (`ContentPage`) | `IMPLEMENTED AND VERIFIED` | Preserved with grouping, provenance & world activation |
| Add-on Manager & Import Center (`ImportPage`, `ExtensionRegistry`) | `IMPLEMENTED AND VERIFIED` | Retained as the single built-in local extension |
| Content provenance receipts (`ContentProvenance`) | `IMPLEMENTED AND VERIFIED` | Moved cleanly out of `marketplace/` into `content/` (`phase11-content-management`) |
| Shared async HTTP transport & secret redaction (`HttpTransport`) | `IMPLEMENTED AND VERIFIED` | Moved cleanly to `services/HttpTransport.{hpp,cpp}` (`phase20-stage3-updates`) |
| Server management, Dashboard, Performance, Console | `IMPLEMENTED AND VERIFIED` | `phase1`–`phase5`, `phase24`–`phase29` |
| Configuration, Worlds, Backups, Scheduler, Updates | `IMPLEMENTED AND VERIFIED` | `phase7`, `phase8`, `phase12`, `phase20`, `live-database-backup` |
| Stages 1–6 Design, Typography, Motion & Notifications | `IMPLEMENTED AND VERIFIED` | `phase24`–`phase29` |
| LeviLamina runtime support & setup plan (`LeviLaminaPlan`) | `IMPLEMENTED AND VERIFIED` | Preserved independently of removed `LeviCataloguePage` |
| Original LeviLamina native DLL compatibility | `INTENTIONALLY NOT SUPPORTED` | Remains disabled as required |
| Legacy `MarketplacePage`, `LeviCataloguePage`, CurseForge | `INTENTIONALLY REMOVED` | Deleted in Stage 8 (15 files removed) |
| Replacement Marketplace | `DEFERRED TO A LATER STAGE` | Separate contributor via `ContentProviderBoundary.hpp` |
| `endstone-optimizer` repository & `main` branch | Untouched | Never modified |
