# Endstone Manager 1.1.0 implementation checklist

Baseline is Manager v1.0.1 at 12fcad1b876e2d0a0974b8420fb59592f08efee7. Optimizer v1.0.0 is public at 62e3e2bc31b2306793d98ee9eb5b7fc2d3eaea17. Both public platform archives and SHA-256 checksums were independently downloaded and verified. [Optimizer release](https://github.com/BuilderH7X/endstone-optimizer/releases/tag/v1.0.0)

Evidence records confirmed behavior. Pending rows cover the remaining brief, including platform tests and any blocked experimental capabilities.

## Foundation

| Brief item | Status |
| --- | --- |
| 1. Project information | Baseline recorded |
| 2. Mandatory prerequisite | Public Optimizer verified |
| 3. Current runtime and compatibility | Endstone 0.11.17 inspected. Recheck before release. |
| 4. STRICT C++ ONLY REQUIREMENT | C++20 and Qt 6 Widgets baseline |
| 5. Mandatory high-performance requirements | Benchmark targets recorded |
| 6. Implementation strategy | Stages and checklist recorded |

## Stage A CORE FIXES, TELEMETRY AND PERFORMANCE

[Stage A validation and exact measurements](surprise-stage-a-validation.md)

| Brief item | Status |
| --- | --- |
| 7. Fix animation flickering | Page and wizard transitions preserve the themed surface. Confirmation fades affect dialog content. Automated offscreen coverage added. Native desktop verification pending. |
| 8. Automatic companion detection | Missing, untrusted, damaged, unsupported runtime, and unsafe destinations are distinguished. Live states include stale telemetry and bad authentication. |
| 9. Faster actual telemetry sampling | Seven OS cadence settings measured on both platforms and seven native companion intervals measured on Windows. New settings default to 250 ms. Further multi-server soak testing pending. |
| 10. Smooth real-time performance graphs | View updates are batched apart from sampling. Charts retain timestamps and extrema. The Performance page can pause and resume its display. Export and range controls are preserved. |
| 11. Instant player count updates | Dashboard consumes authenticated join and leave deltas and reconciles them with snapshots. Duplicate, stale, kick and truncated-roster cases have regression coverage. Real Windows Endstone acceptance verified `0 → 1 → 0` live counts across two authenticated joins and quits ([candidate 49248971554](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248971554)). |
| 12. Companion-free network fallback | Dashboard supports local NetherNet and legacy RakNet status. Console presence messages can refresh an authoritative reply. Companion-free NetherNet passed on real Windows and Linux servers. Real-player companion observation passed on Windows ([validation report](surprise-validation-report.md)). |
| 13. Companion connection repair | Connection retry is available for pending reconnect or stale telemetry. Reconnect, restart recovery, and live direct messaging passed in Windows Endstone tests and hosted CI. |
| 14. Server lifecycle regression fixes | Windows verified approved live backup, offline restore, automatic reconnect, and the original Endstone launcher restart. Exact Stage A runtime checks are in progress. |

## Stage B NATIVE LEVILAMINA SUPPORT

| Brief item | Status |
| --- | --- |
| 15. Add LeviLamina as a fully supported server loader | The import wizard identifies and registers the Windows x64 layout. The pinned native runtime passed two managed launches with console commands, graceful stop and database reopen. Connected-player verification remains open. [Windows evidence](surprise-levilamina-validation.md) |
| 16. Loader-aware Quick Setup | Windows Quick Setup previews a pinned Lip plan and stages installation after explicit terms acceptance. The hosted fixture installed the reviewed Windows runtime through the same Manager setup code. [Windows install run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49244345933) |
| 17. Optional Endstone Optimizer installation | Stable package selection and legacy report reading passed on Windows and Linux with and without Optimizer. The verified selection is on Manager main. The package page installs or updates pinned v1.0.0. Real Windows and Linux tests upgraded 0.9.0 and removed 1.0.0 while retaining the configuration and report directory. |
| 18. Optional LeviOptimize installation | Windows server 0.18.0 passed reviewed Lip installation, native enable and disable, and clean shutdown in isolation. Conflict and performance checks remain open. [Runtime evidence](surprise-levilamina-validation.md) |
| 19. Optional LeviAntiCheat installation | Windows server 0.18.0 passed reviewed Lip installation, native enable and disable, and clean shutdown in isolation. Connected-player behavior, configuration and updates remain open. [Runtime evidence](surprise-levilamina-validation.md) |
| 20. Optional LeviStone support | Upstream v0.11.15-post.1 documents Python plugins on LeviLamina. Live verification pending. |
| 21. Unified plugin and mod management | Loader-aware Windows mod inventory checks manifest paths, native architecture and Lip package ownership. Runtime state and mutation workflows pending. |
| 22. Lip integration and dependency resolution | Hosted Manager verified the Lip preview and real Windows setup. Installed Windows mods expose update and removal previews. Native Lip installation and removal were tested with disposable workspaces. Manager-driven mod changes remain open. [Setup and mod evidence](surprise-levilamina-validation.md) |
| 23. Native LeviLamina telemetry companion | Pending |
| 24. Loader migration | Read-only report compares available loader, Bedrock generation, content and configuration. The current Endstone-to-LeviLamina target is a downgrade. Staged migration and recovery verification pending. |

## Stage C EXPERIMENTAL LEVILAMINA COMPATIBILITY BRIDGE

| Brief item | Status |
| --- | --- |
| 25. Major experimental feature | Pending |
| 26. Research actual compatibility barriers | Pinned loader API, allocator, lifecycle, thread ownership and runtime differences reviewed. See [bridge feasibility](surprise-bridge-feasibility.md). |
| 27. Compatibility bridge development stages | Opt-in original C++ source fixture (`ManagerSourceFixture v0.1.0`) passed configuration, lifecycle, reload cycles, and console dispatch on real Windows Endstone ([initial run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49204720650), [rerun](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248602807)). LeviLamina-side source adapter and gameplay translation remain pending. |
| 28. LeviOptimize and LeviAntiCheat bridge testing | Exact packages inventoried. Current Endstone and LeviLamina builds target different Bedrock releases. Binary runtime tests remain blocked/disabled. |
| 29. Bridge safety and completion gate | Original LeviLamina DLLs remain disabled by default and rejected before plugin installation. Genuine x64 `LeviLamina.dll` and `LeviAntiCheat.dll` failed entry-point inspection before any files were written (`b4e2240` Windows `--content-test`). |

## Stage D EXTENSIONS AND CONTENT ECOSYSTEM

| Brief item | Status |
| --- | --- |
| 30. Study useful features from the existing LeviLamina Server Manager | Reviewed extension, import and dependency review concepts. See [content ecosystem notes](surprise-content-ecosystem.md). |
| 31. Modular Extensions Center | Import Center is a reviewed built-in extension with a versioned in-process interface and persisted install, enable, disable and remove controls. Bundled updates follow Manager releases. |
| 32. Integrated content stores | LeviMC public Windows server catalogue supports search, categories, provider links, detected installed mods and declared release candidates. Other providers and native downloads remain pending. |
| 33. Official Marketplace support | Import Center links to the official Marketplace and Microsoft’s documented world-export workflow. Authorized plain exports use the existing review and copied import. Protected packages remain unavailable. |
| 34. Universal Import Center | Native file selection and drag/drop route reviewed Bedrock packs, worlds and Endstone binaries to the corresponding offline importer. LeviLamina packages route to Lip. |
| 35. Authorized world template import | The Windows runtime test imported a real Bedrock `.mcworld` as a separate copy, verified the source archive hash and active world selection, then explicitly activated and reopened the imported world. [Windows import run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241384723) |
| 36. Native download manager | Import Center offers an asynchronous HTTPS queue with real progress, rate, ETA when known, cancellation, retry, bounded recent results and optional SHA-256 validation. One transfer runs at a time. Providers with a strong ETag and byte ranges can pause and resume within the current session. Endstone plugin releases use this queue before the existing package-review workflow. Windows and Linux verified official release downloads, resumed them using HTTP byte ranges, and checked the full SHA-256. [Linux download run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241380113) |
| 37. Offline catalog cache | LeviMC metadata has one bounded seven-day offline cache with timestamp and manual clearing. Selected LeviMC thumbnails use a separate seven-day cache capped at sixteen images. Download, offline reuse and clearing passed against an official catalogue image. [Linux catalogue run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49242495998) Multi-provider caching remains pending. |
| 38. Unified Update Center | Settings shows the current Manager, server runtime, companion and native package inventory. Official Manager release checks show notes and download sizes. Links open the existing reviewed setup, plugin, mod and extension workflows. A unified remote update comparison for all components remains pending. |

## Stage E PERFORMANCE OPTIMIZATION CENTER

[Performance tools and verification](surprise-performance-tools.md)

| Brief item | Status |
| --- | --- |
| 39. Dedicated Performance Optimization Center | Native page shows live process readings and schema-checked saved optimizer evidence. Missing values are identified as unavailable. |
| 40. Endstone Optimizer integration | Local advisor export, refresh, version and topology summary, and reviewed profile changes are implemented. Add-on inspection, Windows pack archiving and experimental world preparation use the published Optimizer toolkit and commands. |
| 41. Multicore Performance Center | The Performance Center displays recorded physical and logical CPU topology, startup affinity, NUMA, processor groups and worker evidence. Unavailable readings are explicit. Engine stage instrumentation remains pending. |
| 42. Hardware Autotuner | Shows original and proposed values from the supported v1.0.0 advisor report. Offline apply checks original settings and journals a rollback copy. |
| 43. Performance profiles | Safe, Balanced and Extreme can be selected explicitly and stored offline in the existing Optimizer configuration. |
| 44. Add-on Performance Advisor UI | Optional loose-pack inspection uses the SHA-256-pinned native Optimizer v1.0.0 Toolkit and displays its static findings and verification hints. Windows Manager runtime verification passed against the pinned Toolkit. Linux needs the LLVM 18 C++ runtime libraries (`libc++1-18` and `libc++abi1-18` on Ubuntu 24.04). The interface also accepts an optional local profile and shows evidence matched by pack UUID. [Windows runtime run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49209673241) |
| 45. Official Pack Optimizer UI | Windows uses the verified Toolkit to create BRARCHIVE copies in a new workspace after compatibility review. The result displays original and output counts, sizes and the SHA-256 inventory. A real Windows Manager runtime created the archive and verified original source preservation. [Windows pack run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230350854) |
| 46. World preparation and pregeneration UI | Experimental controls edit the active Overworld plan offline, review the exact seed, region and guard limits, and request start, pause, resume, cancel and status from the running Optimizer. Progress reports loaded targets observed. The Manager UI read live status on Linux. An expanded fixture confirmed start, pause, resume, cancellation and cleanup. [Linux runtime run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49232233284) |
| 47. LeviOptimize integration | The Performance Center shows the installed mod’s declared version, dependencies and file validation alongside loader and process metrics. Live native module state remains unverified. |
| 48. Native hook conflict detection | Shows Optimizer-owned hook evidence and unavailable third-party overlap. The mod inventory reports known loader, architecture and dependency concerns. Runtime hook ownership between third-party mods remains unverified. Individual native loads for LeviOptimize and LeviAntiCheat passed on their pinned LeviLamina runtime. [Native mod evidence](surprise-levilamina-validation.md) |
| 49. Benchmark Center | The Performance Center compares saved advisor exports through the pinned Toolkit. It identifies incompatible metadata and compares available MSPT, working set, private commit and callback measurements. The native toolkit checked a four-millisecond difference in a synthetic report pair. Isolated workload orchestration and the full loader benchmark matrix remain pending. [Linux comparison test](https://github.com/BuilderH7X/endstone-manager/actions/runs/49231201369) |

## Stage F SERVER MANAGEMENT AND USER EXPERIENCE

| Brief item | Status |
| --- | --- |
| 50. Advanced connection preflight | Read-only wizard checks configured ports, local endpoints, runtime paths, OneDrive, auth, companion and pack references. Windows adds firewall profiles, Minecraft loopback exemptions and the VC++ runtime registry. |
| 51. Advanced player administration | Existing authenticated Endstone companion exposes verified loader capabilities, current and known players, moderation, allowlist, operator actions and audit. Windows Endstone acceptance verified allowlist add/remove, live join/quit tracking, and direct messaging with an authenticated client. Full in-UI kick/ban/op clicks and native LeviLamina administration remain pending. |
| 52. Loader-aware command autocomplete | Adds verified Bedrock 26.70.3 syntax for supported game rules and player actions, live companion player suggestions, and declared usage for loaded plug-ins. Additional loader metadata remains pending. |
| 53. Graphical gamerule editor | Configuration includes five searchable native controls, bounded numeric input, explicit confirmation, and session-scoped readback. Local disposable Windows BDS confirmed Boolean and numeric writes and restoration. An official Linux Endstone 0.11.17 runtime fixture read, changed and restored daylight and spawn radius. [Linux runtime run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49209040939) |
| 54. Dependency graph | Add-ons, Endstone Plugins and LeviLamina Mods show declared direct and reverse edges, version constraints, installed providers and known conflicts. Endstone removal or disable confirmation includes known dependent plugins. |
| 55. Multilingual support | Twelve language choices with bundled Qt translator support, localized navigation, English fallback and Arabic layout direction. All catalogues loaded with English fallback in the 18-test Linux suite. Full page, helper and documentation translation remains pending. [Linux test run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49209040939) |
| 56. Advanced diagnostics | F12 adds the active loader, runtime, companion and backup status, plus filtered setup, download and extension events. Local support ZIPs contain bounded event codes and timings with no free-text messages or configuration. |
| 57. Backup and recovery improvements | Preserves the explicitly selected offline backup type. Live save holds are disabled for LeviLamina. Windows released the save hold after 2,983 ms and reopened the database after offline restore. The isolated backup captured 29 samples at a minimum 20 TPS and peak 0.637 MSPT. The runtime migration rehearsal remains pending. [Windows backup run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230350854) |

## Stage G VISUAL POLISH, TESTING AND RELEASE

| Brief item | Status |
| --- | --- |
| 58. UI improvements | Offscreen checks cover the new navigation, Console, Dashboard and feature pages. Updated Windows showcase captures (`5ed89b3`, [showcase run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49249216631)) are included in docs and website. Physical desktop review remains open. |
| 59. Animations, VFX and SFX | Linux offscreen and Windows native-backend theme and transition checks passed at 100%, 125% and 200% scale. Qt's Windows audio backend reported completed playback for four representative clips. Visual desktop review remains open. [Validation report](surprise-validation-report.md) |
| 60. Native performance architecture | Manager remains a C++20 Qt Widgets application. Process sampling, storage scans and disk logging use background workers with bounded queues and caches. Longer memory verification remains open. [Validation report](surprise-validation-report.md) |
| 61. Windows and Linux compatibility | Both platforms passed builds and real Endstone 0.11.17 start, console, restart and backup checks. The native companion and verified LeviLamina runtime target Windows x64. [Runtime compatibility](surprise-compatibility-evidence.md) |
| 62. Security requirements | CI covers local companion authentication and malformed message handling, reviewed package hashes, unsafe path rejection, foreign x64 DLL rejection without loading, and disposal of test worlds. Full release review remains open. [Release checklist](surprise-release-drafts.md) |
| 63. Comprehensive testing | Paired Windows and Linux CI, real Endstone, managed LeviLamina, package integrity, archive import, restore, connected-player acceptance, and foreign DLL non-loading checks have passing evidence. Connected-client LeviLamina behavior and multi-hour loads remain open. [Validation report](surprise-validation-report.md) |
| 64. Performance benchmark matrix | Paired Windows console and 3-server UI stress comparisons ran twice at `5ed89b3` ([rerun](https://github.com/BuilderH7X/endstone-manager/actions/runs/49249182314)). Attempt 1 had a partial failure on `stable-A` disk rotation/drop; Attempt 2 passed all four console (825–830 ms stable vs 832–843 ms dev) and UI stress runs (58–61 ms / 11.5–11.8% CPU stable vs 63–64 ms / 15.5–15.6% CPU dev). Cold/warm startup matrix remains separate. [Validation report](surprise-validation-report.md) |
| 65. Long-duration stability | 15-minute Windows/Linux and 30-minute Linux offscreen UI ten-fixture soaks passed, and both 30-minute real idle Endstone soaks passed on Linux ([49245690134](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245690134)) and Windows ([49245685058](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245685058)). Two-hour Linux UI soaks (`49246480127`, `49248736650`) are running for final sample-cap/memory verification. [Soak measurements](surprise-validation-report.md) |
| 66. Experimental features policy | The compatibility evidence records verified, experimental, unsupported and unavailable capabilities, with links to the measured runtime checks. [Verification boundaries](surprise-compatibility-evidence.md) |
| 67. Documentation | The development checklist, runtime guides, performance workflows, feature boundaries, compatibility matrix, release notes, and launch drafts are updated for v1.1.0. Final asset SHA-256 verification follows release publication. |
| 68. GitHub Pages redesign | Responsive Surprise Update page presents measured results, runtime evidence, downloads, and real v1.1.0 Optimization Center and Extensions screenshots (`5ed89b3`). Public Pages deployment occurs on `main` merge. |
| 69. README and launch materials | README, changelog, compatibility, release notes, contribution, and security pages are updated for v1.1.0. GitHub, Discord, and social announcements are prepared for publication. [Launch drafts](surprise-release-drafts.md) |
| 70. Release packaging | Candidate `f4fedd2` ([49245630095](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245630095)) and `2a97a7a` ([49248971554](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248971554)) passed Windows installer, Windows portable, Linux portable, and companion SHA-256 verification. Final release packaging targets the exact release commit. |
| 71. Clean-install verification | Windows portable candidates passed independent release, translation, companion protocol, connected-player, and foreign-DLL rejection checks. The Windows installer verified in-place upgrade from SHA-256-pinned v1.0.1, launched v1.1.0, and preserved external data through uninstall. [Validation report](surprise-validation-report.md) |
| 72. Final acceptance gate | Pending |
| 73. Official v1.1.0 publication | Pending |
| 74. Final completion report | Pending |
| 75. Final objective | Pending |
