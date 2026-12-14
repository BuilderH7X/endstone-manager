# Unified Content Inventory & Card UI Architecture (v1.2.0 Phase 3)

Endstone Manager v1.2.0 Phase 3 replaces the legacy table-first plugin/mod and add-on views inside `ContentWorkspace` with a responsive **native Qt 6 Widgets / C++20 card storefront** matching Phase 2 Marketplace patterns while keeping the eight-page navigation unchanged.

## 1. Old vs. New Interface

| Area | Before (Phase 1 / Phase 2) | After (Phase 3) |
| --- | --- | --- |
| **Plugins & Mods** | Single `QTableView` + bottom plain-text box | Responsive paginated `ContentCard` grid (`<= 24` card widgets/page by default), optional `Compact table` toggle, runtime loaded vs. disk-enabled badges, Optimizer/Companion action shortcuts, contextual config editor (`detectPluginConfigFiles` + `editPluginConfigFile`), unified Detail panel, and bulk operations |
| **Add-ons** | Flat `QTableView` listing 140+ built-in BDS packs alongside custom add-ons | Classified, grouped card grid (`AddonGroup`), hiding verified built-in BDS packs by default behind **`Show built-in Minecraft packs`**, transparent `Unverified origin` group with **`Confirm as custom`**, combined BP+RP cards, per-world status & multi-world badges, and Move Up / Move Down + drag pack ordering |
| **Dependencies** | Modal `QTreeWidget` dialog only | Native C++20 `DependencyGraphWidget` (`QPainter` three-tier graph of reverse dependents, selected item, and required/optional/missing/conflict/circular dependencies) embedded cleanly in Detail view with plain-text fallback |
| **Extensions** | Basic extension status text | Clarifies loaded-in-workspace vs. unloaded-when-disabled resource state without adding sidebar entries |

## 2. World Activation & Contextual Editing

- **World Selector Without Side Effects**: Selecting a world in `Add-ons` filters active/inactive status badges (`worldPacks`) and previews per-world state without modifying `server.properties` (`level-name`) or mutating another world.
- **Pack Ordering (`worldEditor`)**: Retains drag-and-drop and adds explicit **Move Up**, **Move Down**, **Deactivate**, **Activate installed pack**, **Restore original**, dependency validation (`writeWorldPacks`), world backup, and restart-required notice.
- **Contextual Plugin/Mod Configuration**: Detects safe `.toml`, `.yaml`, `.yml`, `.json`, `.properties`, `.ini`, `.cfg`, `.txt` files under `plugins/`, `config/`, and `mods/` via `detectPluginConfigFiles()`, validates syntax with `content::validateConfig()`, prompts on unsaved edits, and saves atomically via `content::Transaction` (`editPluginConfigFile`).

## 3. Bounded Card Performance & Real-Time Refresh

- Cards instantiate lazily at **at most 24 widgets per page**, preventing multi-thousand-widget stalls even when benchmarking `10,000` normalized inventory records.
- `QFileSystemWatcher` observes `plugins/`, `mods/` or `behavior_packs/`, `resource_packs/`, `worlds/` **only while `ContentPage` is visible**, coalesces rapid filesystem bursts (`500 ms` debounce), and tags async `QtConcurrent::run` scans with monotonic `scanGeneration_` + `serverId` so server switches discard stale results cleanly.
