# Smart Server Creation & Quick Setup Architecture

Endstone Manager v1.2.0 Phase 5 unifies beginner Quick Setup and full Advanced Setup inside [`ServerWizard`](../src/ui/pages/ServerWizard.hpp) backed by [`ServerInstaller`](../src/services/ServerInstaller.hpp) and Phase 4's [`ConfigSchema`](../src/content/ConfigSchema.hpp).

## 1. Wizard Flow & Non-Destructive State

| Visual Step / Section | Purpose | Key Reusable Backend |
| --- | --- | --- |
| **Step 0 — Loader & Identity** | Select Endstone, LeviLamina (Win x64), or Vanilla BDS / Custom; enter name and folder with live `QStorageInfo` disk availability and duplicate path check; opt into Optimizer / Companion / LeviLamina review plan. | `ServerManager::validateDirectory()`, `ServerInstaller` |
| **Step 1 — Runtime & Method** | Choose PyPI install, official bundle, or existing executable, plus optional Python runtime override and collapsed custom arguments. | `ServerInstaller::fetchReleases()` |
| **Step 2 — Smart Configuration (`SectionTabs`)** | Edit `Gameplay & Presets` (`survival`, `creative`, `private`, `low`, `addon`), `Network & Hosting` (`HostingMode`, `transport`, `server-public-ip`, `server-udp-ports`, `online-mode`), `Process & Env`, and live `Review Plan`. | `content::buildDefaultProperties()`, `content::checkPortConflicts()`, `network::diagnoseServerNetwork()` |
| **Step 3 — Installation Progress** | Animated progress bar, bounded 500-line install log, and lock-safe installation or reviewed Lip installation plan. | `ServerInstaller`, `LeviLaminaPlan` |
| **Step 4 — Server Ready & Quick Join** | Displays copyable `localhost:<port>` and LAN `<ipv4>:<port>` join endpoints, `Network Doctor…`, `Open server folder`, `Manage companion…`, and `Start server`. | `network::enumerateLocalAddresses()`, `manageCompanion()` |

Backward navigation preserves entered values across all steps without overwriting custom edits unless a preset is explicitly chosen.

## 2. Optional Component Safety

- **Endstone Optimizer**: Opt-in during Quick Setup; downloads via [`OptimizerIntegration`](../src/services/OptimizerIntegration.hpp) and verifies the release ZIP against its official SHA-256 checksum.
- **Bundled Companion**: Opt-in on Windows (`endstone_manager_bridge.dll`) with pipe handshake verification; server startup never depends unconditionally on companion availability.
- **LeviLamina Optional Mods**: `LeviOptimize` and `LeviAntiCheat` stay framed as reviewed `Lip` installation plans until Phase 7 interactive Lip execution.
