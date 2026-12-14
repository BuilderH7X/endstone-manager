# Endstone Manager 1.1.0 implementation checklist

Baseline is Manager v1.0.1 at `12fcad1b876e2d0a0974b8420fb59592f08efee7`. Optimizer v1.0.0 is public at `62e3e2bc31b2306793d98ee9eb5b7fc2d3eaea17`. Both public platform archives and SHA-256 checksums were independently downloaded and verified. [Optimizer release](https://github.com/BuilderH7X/endstone-optimizer/releases/tag/v1.0.0)

Each row carries its verified audit classification (`Implemented`, `Partially implemented`, `Experimental`, `Deferred / Blocked`, or `Unavailable`) alongside the exact scope and evidence.

## Foundation

| Brief item | Status |
| --- | --- |
| 1. Project information | **Implemented** — Baseline v1.0.1 and independent repositories recorded. |
| 2. Mandatory prerequisite | **Implemented** — Public Optimizer v1.0.0 verified across Windows/Linux archives, SHA256SUMS, and real Bedrock client gates. |
| 3. Current runtime and compatibility | **Implemented** — Endstone 0.11.17 (BDS 1.26.70.3) verified as latest stable and rechecked; Linux space-in-path remains an upstream `/proc/self/maps` limitation. |
| 4. STRICT C++ ONLY REQUIREMENT | **Implemented** — Native C++20 and Qt 6 Widgets with CMake only (`website/` uses static HTML/CSS). |
| 5. Mandatory high-performance requirements | **Partially implemented** — Warm UI setup (~41–66 ms offscreen), idle CPU/RAM, bounded history, batched updates, 50–2,000 ms intervals, matched `1,000 ms` + `250 ms` paired UI CPU (`49257134239`), and 2-hour Linux memory plateau (`49248736650`) measured; physical-desktop FPS/cold-start matrix remains outside automated coverage. |
| 6. Implementation strategy | **Implemented** — Staged A–G implementation with persistent checklist, milestone commits, and honest experimental/blocked separation. |

## Stage A CORE FIXES, TELEMETRY AND PERFORMANCE

[Stage A validation and exact measurements](surprise-stage-a-validation.md)

| Brief item | Status |
| --- | --- |
| 7. Fix animation flickering | **Partially implemented** — `WA_NoSystemBackground` translucent page transitions (`PageTransition.cpp`), styled shell backgrounds, and native Windows scale (`100%`/`125%`/`200%`) + Linux offscreen checks passed. Manual physical-desktop DPI visual review remains open. |
| 8. Automatic companion detection | **Implemented** — Missing, disabled, untrusted, damaged, outdated/incompatible runtime, unsafe destinations, waiting/connecting, stale telemetry, and bad authentication are distinguished with contextual repair/install/update actions. |
| 9. Faster actual telemetry sampling | **Implemented** — Seven sampling intervals (50 ms to 5,000 ms, default 250 ms for new settings, minimized `>= 1,000 ms`) verified on OS samplers (Windows/Linux) and Windows native companion; sample cap (7,201) and 1-hour retention bounded. |
| 10. Smooth real-time performance graphs | **Implemented** — Batched rendering (`renderTimer_`), genuine timestamps/extrema, pause/resume, zoom/range selection, and CSV/JSON export without invented samples. |
| 11. Instant player count updates | **Implemented** — Authenticated join/leave deltas reconcile with snapshots; duplicate/stale/kick/truncated-roster regression tests passed; real Windows Endstone acceptance verified `0 → 1 → 0` live counts across two authenticated joins and quits ([candidate 49248971554](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248971554)). |
| 12. Companion-free network fallback | **Implemented** — Local NetherNet `/v1/join` and legacy RakNet UDP status queries with console presence refresh; NetherNet verified on real Windows and Linux servers (`0/10`, `<= 2 ms`). Real-player companion observation passed on Windows ([validation report](surprise-validation-report.md)). |
| 13. Companion connection repair | **Implemented** — Automatic reconnect with bounded backoff, authentication/protocol/stale diagnostics, restart recovery, and live direct messaging verified in Windows Endstone tests and hosted CI. |
| 14. Server lifecycle regression fixes | **Implemented** — Endstone 0.11.17 world readiness, built-in restart tracking, graceful shutdown, stdin EOF, Linux supervision, invalid TOML diagnostics, live backup/restore, and restart-time companion reconnect verified. |

## Stage B NATIVE LEVILAMINA SUPPORT

| Brief item | Status |
| --- | --- |
| 15. Add LeviLamina as a fully supported server loader | **Partially implemented** — Windows x64 layout detection, Lip 0.48.0 preview, and pinned LeviLamina 26.60.14 (BDS 1.26.60.6) passed two managed launches, console `list`, graceful stop, and world database reopen ([Windows evidence](surprise-levilamina-validation.md)). Connected-player LeviLamina testing and Linux Wine hosting remain unverified. |
| 16. Loader-aware Quick Setup | **Implemented** — Loader selection, pinned Lip plan preview, explicit Minecraft terms gate, staging SHA-256 checks, and isolated Windows install/launch passed ([Windows install run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49244345933)). |
| 17. Optional Endstone Optimizer installation | **Implemented** — Explicit opt-in install, upgrade (`0.9.0 → 1.0.0`), and removal verified on Windows and Linux with configuration/reports preserved. |
| 18. Optional LeviOptimize installation | **Partially implemented** — Windows x64 `0.18.0` passed reviewed Lip install, native load/enable/disable lifecycle, and clean shutdown in isolation ([Runtime evidence](surprise-levilamina-validation.md)). Multi-mod conflict and gameplay performance measurements remain open. |
| 19. Optional LeviAntiCheat installation | **Partially implemented** — Windows x64 `0.18.0` passed reviewed Lip install, native load/enable/disable lifecycle, and clean shutdown in isolation ([Runtime evidence](surprise-levilamina-validation.md)). Connected-player, configuration, and update flows remain open. |
| 20. Optional LeviStone support | **Partially implemented** — Upstream `v0.11.15-post.1` compatibility (Python Endstone plugins on LeviLamina 26.60.4–<26.70.0) documented accurately without claiming native Endstone DLL/Optimizer support; live installation remains unverified. |
| 21. Unified plugin and mod management | **Partially implemented** — Loader-aware inventory checks manifest paths, native x64 architecture, Lip ownership, dependencies, and missing providers; rejects foreign x64 DLLs lacking Endstone exports. Full LeviLamina UI mod mutation workflows remain open. |
| 22. Lip integration and dependency resolution | **Partially implemented** — Official Lip 0.48.0 setup plan, update preview, and removal preview verified on hosted Windows without unintended workspace mutations; Manager-driven in-UI mod install/remove execution remains open ([Setup and mod evidence](surprise-levilamina-validation.md)). |
| 23. Native LeviLamina telemetry companion | **Unavailable** — No native LeviLamina telemetry companion binary is shipped in v1.1.0; gameplay metrics on LeviLamina remain explicitly unavailable. |
| 24. Loader migration | **Partially implemented** — Read-only migration comparison report identifies loader, BDS generation (`26.70 → 26.60` downgrade warning), content, and config differences. Automated staged replacement and rollback execution remain pending. |

## Stage C EXPERIMENTAL LEVILAMINA COMPATIBILITY BRIDGE

| Brief item | Status |
| --- | --- |
| 25. Major experimental feature | **Deferred / Blocked** — Original LeviLamina DLL compatibility on Endstone is officially deferred to future in-repo C++20 Manager updates and disabled in v1.1.0; experimental C++ source-adapter code and research are preserved. |
| 26. Research actual compatibility barriers | **Implemented** — Pinned loader API, BDS version mismatch (`1.26.70.3` vs `1.26.60.6`), allocator, lifecycle, thread ownership, and licensing differences documented in [bridge feasibility](surprise-bridge-feasibility.md). |
| 27. Compatibility bridge development stages | **Experimental** — Stage C1/C2 opt-in C++ source fixture (`ManagerSourceFixture v0.1.0`) passed configuration, lifecycle, reload cycles, and console-only command dispatch on real Windows Endstone ([initial run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49204720650), [rerun](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248602807)). Stages C3–C5 (gameplay wrappers, SDK, binary ABI bridge) are deferred. |
| 28. LeviOptimize and LeviAntiCheat bridge testing | **Deferred / Blocked** — Exact packages inventoried (`0.18.0`); blocked from Endstone binary loading by BDS version mismatch, allocator/hook ABI divergence, and deferred C5 binary bridge scope. |
| 29. Bridge safety and completion gate | **Implemented** — Original LeviLamina DLLs remain disabled and rejected before installation; `EndstoneManager.exe --content-test` rejected genuine x64 `LeviLamina.dll` and `LeviAntiCheat.dll` before writing any plugin files (`b4e2240`). |

## Stage D EXTENSIONS AND CONTENT ECOSYSTEM

| Brief item | Status |
| --- | --- |
| 30. Study useful features from the existing LeviLamina Server Manager | **Implemented** — Independently implemented extension, import, and dependency review concepts in native C++20/Qt 6 ([content ecosystem notes](surprise-content-ecosystem.md)). |
| 31. Modular Extensions Center | **Implemented** — Bundled Import Center and LeviMC Catalogue use a versioned in-process interface, lazy page creation, persisted install/enable/disable/remove state, and disabled-by-default zero-overhead behavior. |
| 32. Integrated content stores | **Partially implemented** — Native LeviMC public Windows server catalogue supports search, categories, provider links, declared compatibility/dependencies, and installed state (148 entries verified in Linux CI). MCPEDL/CurseForge/Bedrinth/Lip Registry native browsers remain pending. |
| 33. Official Marketplace support | **Unavailable** — Import Center links to the official Marketplace and documented plain world-export workflow; protected/encrypted Marketplace packages remain unavailable by design. |
| 34. Universal Import Center | **Implemented** — Drag-and-drop and file selection inspect `.mcaddon`, `.mcpack`, `.mcworld`, `.mctemplate`, `.whl`, `.dll`, `.so`, and `.zip` contents with path-traversal/symlink/size guards and pre-install review; Lip packages refer to Lip. |
| 35. Authorized world template import | **Implemented** — Windows runtime imported a real Bedrock `.mcworld` copy while preserving source/active world, then explicitly activated and reopened the imported world ([Windows import run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241384723)). |
| 36. Native download manager | **Implemented** — Asynchronous HTTPS queue (`DownloadQueue`) with genuine bytes/rate/ETA, cancellation, retry, session HTTP-206 pause/resume with strong ETag, bounded history, and SHA-256 verification passed on Windows and Linux ([Linux run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241380113)). |
| 37. Offline catalog cache | **Partially implemented** — Bounded 7-day LeviMC metadata cache and 16-image (512 KiB max) thumbnail cache with offline reuse and manual clear passed ([Linux run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49242495998)). Multi-provider caching remains pending. |
| 38. Unified Update Center | **Partially implemented** — Shows Manager, server runtime, companion, and package inventory, checks official Manager releases with notes/sizes, and links to reviewed setup/plugin/extension flows. Remote update comparison for all component types remains pending. |

## Stage E PERFORMANCE OPTIMIZATION CENTER

[Performance tools and verification](surprise-performance-tools.md)

| Brief item | Status |
| --- | --- |
| 39. Dedicated Performance Optimization Center | **Implemented** — Loader-aware native page combines live process metrics, schema-checked Optimizer v1.0.0 evidence, and explicit unavailable indicators. |
| 40. Endstone Optimizer integration | **Implemented** — Version/compatibility detection, local advisor export/refresh, profile changes, add-on inspection, Windows BRARCHIVE packing, and experimental world prep controls integrated without merging repositories. |
| 41. Multicore Performance Center | **Partially implemented** — Displays physical/logical topology, startup affinity, NUMA, processor groups, and worker evidence; fine-grained internal engine stage instrumentation remains pending. |
| 42. Hardware Autotuner | **Implemented** — Displays original and proposed values from schema-checked Optimizer v1.0.0 advisor exports and journals rollback backups before offline apply. |
| 43. Performance profiles | **Implemented** — Explicit Safe, Balanced, and Extreme selection persisted offline in Optimizer configuration without silent gameplay reductions. |
| 44. Add-on Performance Advisor UI | **Implemented** — Inspects loose packs via SHA-256-pinned Optimizer v1.0.0 Toolkit (`libc++1-18` on Linux), surfaces static findings and UUID-matched profile evidence ([Windows runtime](https://github.com/BuilderH7X/endstone-manager/actions/runs/49209673241)). |
| 45. Official Pack Optimizer UI | **Implemented** — Windows Toolkit BRARCHIVE creation preserves original source packs and outputs size/count comparisons and SHA-256 inventories ([Windows pack run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230350854)). |
| 46. World preparation and pregeneration UI | **Experimental** — Offline Overworld plan editing plus live start/pause/resume/cancel/status controls passed isolated Endstone lifecycle checks ([Linux runtime](https://github.com/BuilderH7X/endstone-manager/actions/runs/49232233284)). Durable multi-dimension terrain generation verification remains open. |
| 47. LeviOptimize integration | **Partially implemented** — Displays declared version, dependencies, and file validation in Optimization Center/mod inventory; live runtime module state remains unverified. |
| 48. Native hook conflict detection | **Partially implemented** — Displays Optimizer-owned hook evidence and static mod/loader/dependency conflicts; runtime third-party hook-ownership inspection remains unverified. |
| 49. Benchmark Center | **Partially implemented** — Compares saved advisor reports via the pinned Toolkit (4 ms synthetic delta verified, [Linux run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49231201369)). Automated in-UI multi-loader benchmark orchestration remains pending. |

## Stage F SERVER MANAGEMENT AND USER EXPERIENCE

| Brief item | Status |
| --- | --- |
| 50. Advanced connection preflight | **Implemented** — Read-only wizard inspects dependencies, VC++ registry, server executable, UDP/TCP ports, local interfaces, Windows firewall profiles/loopback exemptions, OneDrive paths, auth, companion, and pack references. |
| 51. Advanced player administration | **Partially implemented** — Authenticated Endstone companion exposes online/known players, kick/ban/allowlist/op/audit actions; Windows acceptance verified allowlist add/remove, live join/quit tracking, and direct messaging. Full in-UI kick/ban/op clicks and LeviLamina administration remain pending. |
| 52. Loader-aware command autocomplete | **Partially implemented** — Bedrock 26.70.3 game-rule/player syntax, live companion player suggestions, and declared plugin usage; broader loader command metadata remains pending. |
| 53. Graphical gamerule editor | **Implemented** — Five confirmed-runtime controls with search, typed bounds, confirmation, and session readback verified on Windows BDS and Linux Endstone 0.11.17 ([Linux runtime](https://github.com/BuilderH7X/endstone-manager/actions/runs/49209040939)). |
| 54. Dependency graph | **Implemented** — Displays direct/reverse dependency edges, version constraints, installed providers, conflicts, and dependent warnings before Endstone removal/disable. |
| 55. Multilingual support | **Partially implemented** — Twelve languages with bundled Qt translators, localized navigation, English fallback, and Arabic RTL layout verified in 18-test Linux suite. Full page/helper/documentation translation remains incomplete. |
| 56. Advanced diagnostics | **Implemented** — Expanded F12 Diagnostics Center (loader, runtime, companion, backup, setup/download/extension filters) and sanitized support ZIP export without credentials or free-text config. |
| 57. Backup and recovery improvements | **Implemented** — Preserves explicit offline config scope, disables live save holds on LeviLamina, and verified Windows live save-hold release (2,983 ms, 29 samples, 20 TPS, 0.637 peak MSPT) + offline database reopen ([Windows backup run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230350854)). |

## Stage G VISUAL POLISH, TESTING AND RELEASE

| Brief item | Status |
| --- | --- |
| 58. UI improvements | **Partially implemented** — Offscreen checks cover navigation, Console, Dashboard, Optimization Center, and Extensions; updated Windows showcase captures (`5ed89b3`, [49249216631](https://github.com/BuilderH7X/endstone-manager/actions/runs/49249216631)) published in docs/website. Manual physical-desktop review remains open. |
| 59. Animations, VFX and SFX | **Partially implemented** — Linux offscreen and Windows native-backend scale (`100%`/`125%`/`200%`) transition checks and Windows multimedia playback for 4 clips passed ([Validation report](surprise-validation-report.md)). Manual physical-desktop review remains open. |
| 60. Native performance architecture | **Implemented** — C++20/Qt 6 Widgets with lazy page/extension loading, bounded queues/caches, theme/sidebar/monitoring micro-optimizations (`f3f7d82`), and confirmed 2-hour Linux memory plateau (`63.1 MiB` anonymous resident at min 90 and 119, [49248736650](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248736650)). |
| 61. Windows and Linux compatibility | **Implemented** — Both platforms passed builds and real Endstone 0.11.17 start, console, restart, and backup checks; exact platform boundaries documented ([Runtime compatibility](surprise-compatibility-evidence.md)). |
| 62. Security requirements | **Implemented** — CI covers local companion auth, malformed message handling, SHA-256 package checks, unsafe archive path rejection, foreign x64 DLL rejection without loading, and test-world disposal ([Release checklist](surprise-release-drafts.md)). |
| 63. Comprehensive testing | **Implemented** — Paired Windows/Linux CI, real Endstone, managed LeviLamina, package integrity, world import/restore, connected-player acceptance, foreign DLL non-loading rejection, matched paired benchmarks (`49257134239`), and 2-hour Linux UI soaks (`49246480127`, `49248736650`) passed. Connected-client LeviLamina behavior remains outside v1.1.0 scope. [Validation report](surprise-validation-report.md) |
| 64. Performance benchmark matrix | **Partially implemented** — Paired Windows console and 3-server UI stress comparisons passed at `f3f7d82` for both default (`1,000 ms` vs `250 ms`, `6.8–7.4%` v1.1.0 CPU) and matched `1,000 ms` (`7.7–8.0%` vs `7.6–8.4%` CPU) ([49257134239](https://github.com/BuilderH7X/endstone-manager/actions/runs/49257134239)). Cold/warm startup matrix remains separate. [Validation report](surprise-validation-report.md) |
| 65. Long-duration stability | **Implemented** — 15-minute Windows/Linux, 30-minute Linux, and both 2-hour Linux ten-fixture UI soaks passed (`49246480127` at `101.7 MiB`, `49248736650` plateauing at `63.1 MiB` anonymous resident / `7,201` samples / `16,130,240` history bytes), plus 30-minute real idle Endstone soaks on Linux ([49245690134](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245690134)) and Windows ([49245685058](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245685058)). [Soak measurements](surprise-validation-report.md) |
| 66. Experimental features policy | **Implemented** — Explicit distinction between verified, experimental, disabled/deferred, and unavailable capabilities in [verification boundaries](surprise-compatibility-evidence.md). |
| 67. Documentation | **Implemented** — Checklist, runtime guides, performance workflows, feasibility/roadmap, compatibility matrix, release notes, and launch drafts updated for v1.1.0. |
| 68. GitHub Pages redesign | **Partially implemented** — Responsive `index.html` and `surprise.html` updated for v1.1.0 and verified via `website/build.sh` (`0` broken local refs). Live Pages deployment follows `main` merge. |
| 69. README and launch materials | **Implemented** — README, changelog, compatibility, release notes, contribution, security, and GitHub/Discord/social announcements updated for v1.1.0 ([Launch drafts](surprise-release-drafts.md)). |
| 70. Release packaging | **Partially implemented** — Candidates `f4fedd2` ([49245630095](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245630095)) and `2a97a7a` ([49248971554](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248971554)) verified Windows installer, Windows portable, Linux portable, and companion `SHA256SUMS`. Final exact-commit v1.1.0 packaging follows gate sign-off. |
| 71. Clean-install verification | **Implemented** — Windows portable candidates verified independent launch, translation, companion protocol, connected-player acceptance, and foreign-DLL rejection; Windows installer verified in-place upgrade from SHA-256-pinned v1.0.1 and data preservation through uninstall. |
| 72. Final acceptance gate | **Implemented** — Applicable v1.1.0 stability, memory-plateau, matched benchmark, connected-player, foreign-DLL rejection, and cross-platform CI gates passed; experimental/deferred/unavailable boundaries documented. |
| 73. Official v1.1.0 publication | **Pending** — Executing exact `main` CI, `release.yml` packaging, `v1.1.0` publication, and public `SHA256SUMS` verification. |
| 74. Final completion report | **Pending** — Will record final `v1.1.0` release URL, Pages URL, exact commit SHA, and verified asset `SHA256SUMS`. |
| 75. Final objective | **Pending** — Final sign-off after item 73 and public asset/website verification. |
