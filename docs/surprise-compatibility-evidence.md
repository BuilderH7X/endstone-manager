# Surprise Update verification boundaries

| Capability | Status | Evidence |
| --- | --- | --- |
| Endstone 0.11.17 with Bedrock 1.26.70.3 | Verified Windows and Linux | Managed runtime, requested game-rule values and verified configuration changes. [Windows runtime](https://github.com/BuilderH7X/endstone-manager/actions/runs/49232238141) · [Linux runtime](https://github.com/BuilderH7X/endstone-manager/actions/runs/49232233284) |
| Endstone Manager companion | Verified on Windows x64 | The native companion reports actual gameplay readings. Linux process management and local player-count discovery have their own verification. [Telemetry tests](surprise-stage-a-validation.md) |
| LeviLamina installation workflow | Windows x64 native fixture verified | Pinned Lip installed the exact server through Manager. Two managed launches answered the console, saved and reopened the disposable world, and stopped gracefully. [Native runtime evidence](surprise-levilamina-validation.md) |
| Original C++ source adapter | Experimental | One original fixture ran on Windows Endstone with its configuration, console-only command and graceful shutdown. [Fixture run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49204720650) |
| Original LeviLamina DLLs in Endstone | Disabled | The examined builds target different Bedrock versions and have different loader and lifecycle contracts. Windows package review requires the exported Endstone entry point before installation. The experimental source fixture uses its own Endstone adapter. [Technical findings](surprise-bridge-feasibility.md) |
| Live database backup on LeviLamina | Unavailable | Perform a database backup while the server is stopped. Windows Endstone has a verified live backup and reopen result. [Endstone backup run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230350854) |
| World preparation | Experimental | The isolated Endstone fixture verified live status, start, pause, resume and cleanup. Optimizer reports observed loaded targets. Durable terrain generation remains unverified. [Runtime evidence](https://github.com/BuilderH7X/endstone-manager/actions/runs/49232233284) |
| Windows BRARCHIVE conversion | Verified for one original pack | A disposable pack passed original hash and archive output checks. Connected-client delivery remains unverified. [Archive verification](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230350854) |
| Protected Marketplace exports | Unavailable | Browse the official provider or import an authorized plain package through the local review flow. [Content workflows](surprise-content-ecosystem.md) |

