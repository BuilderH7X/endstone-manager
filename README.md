# Endstone Manager

## Quick server setup

1. Open **Servers → Create server**. Keep the suggested name and folder or choose your own.
2. Click **Download and set up**. The app verifies and installs portable x86-64 CPython in its own runtime directory, creates an isolated environment, and installs Endstone 0.11.16 and its Python dependencies. Windows users can opt in to the official companion for live telemetry.
3. Click **Finish setup and start**. Approve the official Bedrock Dedicated Server download when Endstone prompts. Download and startup progress appear in the console.

Use **Advanced setup** for a different release, Python installation, launcher, or server configuration. Use **Import server** to register an existing instance. The portable runtime uses the operating system's `tar` and checksum-pinned packages from [Python Build Standalone](https://github.com/astral-sh/python-build-standalone/releases/tag/20261124).

Endstone Manager is a native C++20 and Qt 6 Widgets desktop app for managing local Minecraft Bedrock servers powered by Endstone. The initial target is 64-bit Windows 10 and Windows 11.

## Phase 2 server management

Create or import Endstone servers from **Servers**. The dashboard and console follow the selected server. Running instances remain independent when you change selection.

The app uses a custom title bar, animated navigation, and a dark theme by default. Open **Settings** for a light theme or reduced motion. These preferences are saved locally.

### Install or import a server

1. Open **Servers → Create server**. Choose a new or empty directory, enter a name, and configure the Bedrock ports, world, and game settings.
2. Select **Install from PyPI**, **Install official Windows bundle**, or **Existing executable**. PyPI and bundle installs use a dedicated virtual environment and require regular 64-bit CPython 3.11 or newer. Use Python 3.13 for the tested Windows bundle. The manager downloads releases over HTTPS, verifies the bundle SHA-256, and installs its wheel along with its PyPI dependencies. The version picker supports the tested Endstone 0.11 launcher family from 0.11.15.
3. Select **Start server**. On the first start, approve the download of Bedrock Dedicated Server when Endstone prompts. Approve the same prompt if a later Endstone update needs a new Bedrock binary. Windows may separately present an elevation prompt from upstream Endstone for Minecraft client loopback access.
4. To import an existing instance, select the folder containing `server.properties` and review the discovered worlds, plugins, scripts, and logs. Select the installed Endstone CLI or supply an executable and one argument per line. An Endstone CLI managed directly uses `--server-folder . --no-interactive`. If choosing its virtual environment's Python, prefix the same arguments with `-m` and `endstone` on separate lines. Imports leave the original files intact.

See the [official Endstone installation guide](https://endstone.dev/latest/getting-started/installation/), [startup guide](https://endstone.dev/latest/getting-started/start-your-server/), and [release notes](https://github.com/EndstoneMC/endstone/releases).

### Manage running servers

- Select an instance to use its dashboard and console. You can start, stop, or restart any server from its card.
- **Edit** changes launch arguments, environment variables, timeouts, crash recovery and server properties while offline. **More → Update Endstone** stages a new isolated runtime. Before startup, the manager checks port availability and looks for existing Windows Bedrock processes using the same directory.
- Automatic recovery is opt-in. It retries with increasing delays up to the configured limit. **More → Cancel automatic restart** cancels a pending retry. Five minutes online resets the retry count.
- **Stop** sends the server's save-and-exit command. If shutdown times out, keep waiting or confirm **Force stop**. Force stop can lose data. On close, confirm **Stop all and exit** to wait for every managed process to exit.
- **Duplicate configuration** creates settings in a separate empty directory. **Remove from manager** keeps the files. Permanent deletion requires confirmation and applies to the entire registered server directory.

The registry lives in Qt's per-user application-data path with the isolated runtimes. Explicitly chosen custom launchers need to forward input and output and keep the launching process alive for the session. Older or localized launchers may report readiness or prompts differently.

## Phase 3 live console

Select a server in **Console** to view its live logs and send commands. Each server keeps its own retained output, position, filters, search, unread count, and command history. **Pause** freezes the visible list while capture and disk logging continue. **Clear** clears the visible view. Earlier entries remain available to **Export → All retained logs** until the buffer evicts them.

- Use the severity and category filters together. Open **Search** for case, whole-word and regular-expression options, source, plugin, or time range. Search applies to retained logs and highlights matches in displayed rows.
- **Enter** sends commands. **Tab** completes a suggestion. **Up/Down** navigate history. Commands go through the selected Endstone process. The manager asks before sending commands such as `stop`, `kill`, and `clear`. The suggestion list uses [documented Bedrock commands](https://learn.microsoft.com/en-us/minecraft/creator/commands/commands?view=minecraft-bedrock-stable) and recent commands.
- Open **Shortcuts** for quick commands. Use **Actions → Edit command shortcuts** to edit, reorder, or assign icons. **Ctrl+F** opens search, **Ctrl+L** clears the view, **Ctrl+Shift+S** exports, **F11** toggles full screen, and **Ctrl+Plus/Minus/0** adjusts or resets the font.
- **Settings → Console settings** controls appearance, log limits, update interval, history, and disk logging. Defaults retain up to 50,000 entries or about 48 MiB of log records per server. Manager-captured logs rotate by date and size under `.endstone-manager-logs` in each server directory, or under a custom directory. Previous Phase 2 text logs stay in their original location.
- Export retained, filtered, selected, or session logs to TXT, LOG, JSON, or CSV. **Archived log file** copies an existing manager archive in its original format.

The view supports common ANSI styles and recognized Bedrock formatting. Unknown output remains readable. Extremely long lines are split at UTF-8 boundaries, with a shorter preview in the live list. Double-click a row to select its full text. Captured raw text preserves formatting within each entry. It is decoded as UTF-8 and does not preserve original line delimiters byte for byte. History excludes recognized credentials, and the manager redacts its own echo of those commands. Plugins and servers can still emit sensitive data in their output.

## Phase 4 resource monitoring

Endstone Manager v0.4.0 measures the running server, its launcher, and other processes in the server's Windows Job Object. The Dashboard shows live CPU, memory, uptime and process health. Server cards show CPU, RAM, process count and recent resource alerts without drawing extra graphs.

- **CPU** uses the change in kernel and user time for the entire job over a monotonic wall-clock interval. Host-normalized CPU divides by the number of logical processors, so one fully occupied logical processor on a 12-thread host contributes about 8.3%. Per-core mode shows the equivalent as 100%. The first sample, a counter reset, and long sampling gaps leave the rate unavailable. Job accounting retains CPU and I/O from children that exit between samples. [Windows Job Objects](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects)
- **RAM** shows the sum of each active process's working set or private commit. The working set consists of resident pages, including shared pages that can be counted in more than one process. Private commit measures committed private virtual memory. Task Manager groups, default memory columns, and polling times can produce different results. The manager checks that each opened PID belongs to the same job before reading it. If a member cannot be read, the combined memory value is unavailable. [Windows process memory counters](https://learn.microsoft.com/en-us/windows/win32/api/psapi/ns-psapi-process_memory_counters_ex)
- **Host** readings show physical memory, available memory, logical CPU count, and CPU busy time. Whole-host CPU is unavailable on systems with multiple Windows processor groups. Process I/O shows the job's read and write transfer rates, which can include cached and non-disk I/O. [Windows system times](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getsystemtimes)
- **Graphs** show the last 60 seconds, 5 minutes, 15 minutes, or 1 hour. History stays in memory, separately for each server, with up to 7,201 samples per instance. Missing measurements leave gaps, and dashed markers identify restart boundaries. Hover shows a retained sample's timestamp and values. Downsampling preserves spikes, and the memory axis adds headroom as usage grows.
- **Storage** scans the selected or running servers in the background. It measures logical file sizes and reports separate world, plugin and manager log totals. A custom log directory outside the server folder is reported separately from the server total. Junctions and symbolic links are skipped. Interrupted scans or unreadable paths can yield partial results. The dashboard also reports space available to the current user on the server volume. [Windows reparse points](https://learn.microsoft.com/en-us/windows/win32/fileio/reparse-points)
- **Resource details** show session duration, weighted CPU and working-set averages, peaks, accumulated I/O, valid and incomplete sample counts, and resource alerts. **Export** writes retained history and the latest session summary to JSON or CSV. Gameplay counters display N/A when server telemetry is unavailable.

Open **Settings → Resource monitoring** to enable sampling, choose a 0.5/1/2/5-second interval, set graph range and history retention, change CPU and memory display, control storage scans and host readings, or enable manager diagnostics. Defaults are a one-second sample, up to one hour of in-memory history, and a one-minute storage refresh. Apply settings while servers run. Sampling and recursive storage traversal use background workers. Hidden graphs stop their animations.

Alerts cover sustained normalized CPU, server working set, host memory pressure, volume space, server directory size and unavailable measurements. Defaults apply across servers. **Dashboard → Alerts** can override them for the selected server. A threshold must persist for the configured duration. A recovery margin reduces repeated alerts around the threshold, and the cooldown limits repeated toasts. Diagnostics show manager CPU, working set and private commit, batch time and delivery delay, sample skips, estimated history storage, GUI timer intervals, and console or logging drops.

## Phase 5 companion and player management

For Windows x64, Endstone Manager v0.5.0 supports an optional native companion built against Endstone **0.11.16** for Bedrock **26.65**. Use the existing server wizard or **Servers → More → Manage companion** to install a verified build on a stopped server. The desktop validates the DLL name, architecture, SDK marker and trusted SHA-256. Installations in existing server folders require explicit approval. [Companion build and installation guide](endstone-plugin/README.md)

- **Server Performance** shows current and average TPS and MSPT, tick usage, online player count, capacity and average ping. Add TPS, MSPT or player count to the graph using its metric picker. The MSPT graph marks the 50 ms budget for a 20 TPS target. Session statistics include minimum observed TPS and peak observed MSPT. Sustained TPS or MSPT threshold breaches produce advisory alerts. Missing or stale telemetry is identified in the dashboard.
- **Players** shows online players, persistent observed history, bans, saved allowlist entries, activity and administrative audit. It uses stable IDs for online actions. Supported actions include private message, kick, temporary or permanent ban, unban, granting and removing online operator status, announcements and documented Bedrock allowlist commands. Saved allowlist entries come from a read-only view of Bedrock’s persisted file. Operator persistence follows the server API.
- **Plugins and Console** show structured plugin information and use commands declared by loaded plugins for completion alongside the documented fallback list. Exact command argument schemas depend on what the plugin publishes.
- **Local trust** uses an authenticated Windows named pipe restricted to the current user. A fresh launch key and mutual nonces bind the handshake to the server and launch. Player IP addresses and skins are excluded. History and audit are bounded local files under the manager’s data directory. Audit excludes private message bodies, and a timed-out action can have an unknown outcome. Users with equivalent filesystem access can alter local auditing. [Protocol specification](endstone-plugin/PROTOCOL.md)

Open **Settings → Companion settings** to change connection behavior, telemetry cadence, history retention, audit logging, and lag thresholds. Player worlds, live coordinates, and saved chat are opt-in. Coordinates are shown live and are excluded from persisted history. Settings marked for the next launch apply when a managed server restarts. The unpaired desktop continues to support the process lifecycle, console and Phase 4 resource monitoring.

### Phase 5 verification and measurements

The Windows Release desktop used Qt 6.8.3 and MinGW 13.1. The separate x64 DLL used clang-cl 21.1.8, the MSVC 14.44 runtime headers and Windows SDK 22621. All 11 desktop tests and the native named-pipe suite passed. The real integration used Endstone 0.11.16 and Bedrock 26.65 with online authentication enabled. It verified loading, mutual authentication, gameplay telemetry rendered on the dashboard, a structured broadcast, console use after disconnect, a new authenticated session after restart, and offline DLL removal.

| Measurement | Result |
| --- | ---: |
| Endstone average TPS without / with DLL | 20.00 / 20.00 TPS |
| Endstone average MSPT without / with DLL | 0.37 / 0.35 ms |
| Manager CPU share without / with DLL | 0.022% / 0.043% |
| Manager working set without / with DLL | 39.1 / 39.5 MiB |
| Measured bridge callback average / p95 | 2.68 / 1.80 µs |
| Idle telemetry sample size and observed rate | 529 bytes, 0.83 snapshots/s |
| Real broadcast request round trip | 94 ms |
| Synthetic 100-player payload over a separate authenticated pipe | 5,518 bytes, 30.12 ms |
| Synthetic 100-player model incremental update and search | 0.589 ms and 0.438 ms |
| Offscreen dashboard with five fixture servers | 68.1 paints/s, 17.72 ms p95 |

Matched console repeats with resource monitoring enabled reached 1,005 paced lines/s in Phase 5 and 1,004 lines/s in the local Phase 4 rerun. The 65,000-line burst took 674–709 ms in Phase 5 and 649–700 ms in Phase 4. Peak working sets were 75.9 MiB and 75.5–75.8 MiB respectively. Both versions recorded zero capture and logging drops. The initial full-suite Phase 5 burst took 861 ms. The matched repeats used both executables serially after the online integration workloads.

These are local idle and fixture measurements. The paired and unpaired process readings used six-second windows. The first unpaired run also loaded a fresh world. A real Bedrock client was unavailable, so live join, quit, kick, ban, and operator behavior with connected players remains unverified. A synthetic player list measures model and pipe handling. Display presentation and long-running, populated-server behavior require separate measurements.

## Phase 6 content management and performance

**Plugins** lists packages on disk and merges authenticated metadata when a running companion reports it. Import a native DLL or an Endstone Python wheel, review compatibility and SHA-256, then approve installation. The repository picker uses a public GitHub repository’s releases or a direct HTTPS package address. To update an installed package, select it and choose **Update from file** or **Update from release**. Enable, disable, update, and remove packages while the server is stopped. Updates preserve disabled status. Configuration and plugin data remain in their directories. Endstone’s own loader handles Python wheels and their dependencies in the server environment on launch. Native DLL headers and exports provide static evidence. SDK and ABI compatibility require a successful load by the target runtime. [Endstone plugin documentation](https://endstone.dev/v0.11/tutorials/create-your-first-plugin/)

**Add-ons** accepts MCPACK, MCADDON, ZIP, and unpacked folders. It analyzes stable format-2 manifests for pack type, UUIDs, versions, engine requirements, dependency versions and script entry points. **Checks Passed** refers to the implemented static checks. **Unknown**, **Unsupported**, and other classifications explain the available evidence. An optional deeper scan finds overlapping content paths and identifiers. Such overlaps can be intentional overrides. The Script API catalog, checked December 11, 2026, covers the documented stable `@minecraft/server` 2.11.0 API for Bedrock 26.60–26.65. Other mappings are reported as unknown, and beta requirements are flagged for runtime verification. [Manifest reference](https://learn.microsoft.com/en-us/minecraft/creator/reference/content/addonsreference/packmanifest) · [Script API versioning](https://learn.microsoft.com/en-us/minecraft/creator/documents/scripting/versioning) · [Bedrock 26.60 changes](https://feedback.minecraft.net/hc/en-us/articles/49852828563853-Minecraft-Bedrock-Edition-26-60-Changelog)

1. Stop the selected server and import a package. Review the report and choose **Install only** or an existing world.
2. Use **World pack order** to activate dependencies, deactivate entries or drag rows into the desired file order. Existing reference fields are retained. Check the pending list before saving. World activation and order changes require a consistent offline world backup.
3. Use **Validate a world copy** to inspect startup and content messages from a temporary world running on separate ports. Approval covers execution of the selected world’s scripts. Review the runtime log for content warnings and failures.

The archive reader stages extraction away from the server, checks traversal, reparse points, unsafe Windows paths and collisions, and bounds nesting and expansion. Offline operations use the server lock and save a journal before moving affected paths. **Rollback latest change** restores files and references. A pack reinstall or activation rollback does not undo gameplay changes to a world. The world snapshot is retained in the transaction directory.

**Server Performance** charts real TPS and MSPT with 20 TPS and 50 ms references, sampled p95 and p99 MSPT, and process measurements. Capture a baseline and an after window on the same server. The comparison records world, pack versions, plugins, distances, player counts and workload notes. Export JSON for context and samples, or CSV for the summary. Differences describe the whole server across the recorded conditions.

**Configuration** offers grouped Bedrock server properties, advanced text editing, and plugin configuration files with JSON, YAML, TOML, INI and properties validation. Review the before and after text before saving. The transaction verifies that the original file has not changed since it was opened. Changes take effect after the next server start. [Bedrock server properties](https://learn.microsoft.com/en-us/minecraft/creator/documents/bedrockserver/server-properties)

## Linux x86-64 preview

The preview targets Ubuntu 24.04 x86-64. Extract the Linux archive into a directory and run `./launch.sh`. The package bundles Qt and uses the system display libraries. It supports local Endstone launcher processes, console and configuration, Bedrock add-on files, platform-matched Python wheels and Linux ELF plugin packages. Process monitoring uses Linux process groups and `/proc`. The authenticated gameplay companion and official Windows bundle are available on Windows. Equivalent Linux gameplay telemetry is unavailable in the first preview.

To build on Linux with a Qt 6.8.3 development kit, set `CMAKE_PREFIX_PATH` to the Qt directory. Run `cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release`, `cmake --build build/linux`, and `ctest --test-dir build/linux -E '^phase4-monitoring$' --output-on-failure`. The Windows-specific Job Object fixture remains in the Windows suite. The next public Linux release is planned for the completion of the project’s phases.

## Phase 7 workspace and visual design

The Dashboard groups the server controls, six measured metrics, performance charts, health, activity, and console around an original voxel banner. The sidebar can switch the selected server. Settings controls artwork, accents, gradients, and reduced motion. Low-resource mode disables decorative artwork and animation. See [artwork attribution](resources/artwork/ATTRIBUTION.md) and the [visual verification guide](docs/phase7.md).

**Files** browses ordinary files under the selected server root. The table filters and sorts directory entries, and the preview handles bounded text, raster images, restricted SVG, and ZIP indexes. Select one or more files and open **Actions** to copy, move, rename, export, compress, extract, or remove them. Mutations require an offline server. The Files page excludes runtime binaries, credentials, and world databases. Use **Configuration**, **Plugins**, **Add-ons**, or **Worlds** for their managed data.

**Worlds** discovers generated Bedrock worlds by their saved world structure. Configure a new world and start Bedrock to generate its data. Existing worlds can be imported from a directory, ZIP, or MCWORLD, then duplicated, activated, exported, or restored from a safety snapshot. Exports include world-local pack files. The export review identifies referenced packs supplied by the server separately. Destructive changes use the offline recovery journal. Automated backup schedules and retention are outside this phase.

The desktop test `phase7-workspace` uses temporary directories for Unicode filenames, a 1,800-file listing, editor validation, cancellation, world archive round trips, snapshots, and the native layouts. The opt-in test `endstone-quick-setup` downloads the pinned portable runtime and starts a real Bedrock session using online authentication.

## Phase 8 backups and scheduler

Use **Backups** to create and verify offline server, world, configuration, or custom backups. Each backup can be reconstructed from its manifest and shared content objects. Verified data can be restored through the recovery journal or transferred in a self-contained ZIP of server files.

Use **Scheduler** for recurring backups, maintenance, commands, restarts, and telemetry-based advisories. Keep Endstone Manager open while schedules need to run. Review consistency, recovery, privacy, and testing details in the [Phase 8 guide](docs/phase8.md).

Phase 9 adds an **F12 Diagnostics Center**, local support ZIP export, visual effects profiles and original sound effects. See the [Phase 9 guide](docs/phase9.md) for settings, Safe Mode and the source audit.

## Build on Windows

1. Install [Visual Studio 2022 or Build Tools](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++** and the Windows SDK. Install [CMake 3.21 or later](https://cmake.org/download/).
2. Install [Qt 6.8 or later](https://www.qt.io/development/download) for **MSVC 2022 64-bit**. Include Qt Widgets, Qt SVG and Qt Multimedia for sound effects. Set `QT_ROOT` to the kit directory in PowerShell. Use your installed Qt version in the path.

   ```powershell
   $env:QT_ROOT = 'C:\Qt\6.8.3\msvc2022_64'
   $env:Path = "$env:QT_ROOT\bin;$env:Path"
   ```

3. From the repository root, build and run the smoke test.

   ```powershell
   cmake --preset windows-msvc
   cmake --build --preset windows-release
   ctest --preset windows-release
   .\build\msvc\Release\EndstoneManager.exe
   ```

The default CTest suite uses Qt's offscreen platform and temporary files. It checks UI navigation, server lifecycle, console parsing, pause and search, command entry, disk rotation, exports, and resource monitoring. Run `ctest --preset windows-release -L benchmark -V` for matched console workloads with monitoring disabled and enabled. Run `ctest --preset windows-release -R phase4-monitoring -V` for process-tree, storage, alert, and animation checks. To exercise the Windows Qt backend in a desktop session, set `QT_QPA_PLATFORM=windows` and pass `--monitor-test` followed by the absolute path to the built fixture executable. Set `BUILD_TESTING=OFF` to omit test entry points and the fixture.

Phase 6 pins miniz 3.1.2 for ZIP, yaml-cpp 0.8.0 for YAML, and toml++ 3.4.0 for TOML. CMake verifies the source archive hashes at configure time. Use `ctest --preset windows-release -R phase6-content -V` for synthetic package, world activation, rollback, configuration, and inventory checks.

On the Windows Phase 6 test machine, the monitored console sustained 1,005 paced lines/s and reached the final marker of a 65,000-line burst in 713 ms, with 750 ms of manager CPU time and a 76.2 MiB peak working set. A synthetic nested two-pack import preview took 24 ms including extraction and compatibility analysis, and a 500-manifest inventory and analysis pass took 551 ms. One five-server offscreen graph run recorded 68.7 widget paints/s and an 18.86 ms p95 interval. These are individual fixture runs.

On Endstone 0.11.16 and Bedrock 26.65, the server enabled the original native DLL and Python wheel, and the controlled Behavior Pack initialized its Script API code with the companion active. Paired six-second idle profiles recorded 20.00 TPS and 0.45 ms MSPT before activating the add-on, then 20.00 TPS and 0.62 ms MSPT with it active. The manager used up to 42.6 MiB of working set and 0.108% of host CPU capacity in the idle profiles. This startup fixture does not establish add-on impact under load. Resource Pack rendering and player interactions require a Bedrock client. The first preview uses manual update checks, lists dependency diagnostics in the package report, and covers a limited Script API catalog.

For opt-in tests of the real distribution, configure with `-DENDSTONE_TEST_PYTHON=C:/path/to/python.exe`, rebuild, then run `ctest --preset windows-release -L endstone-online`. These tests download official packages into temporary directories. The PyPI test also downloads and runs Bedrock on test ports.

To verify the native DLL in an online-authenticated Bedrock server, also set `-DENDSTONE_TEST_COMPANION=C:/path/to/endstone_manager_bridge.dll` and run `ctest --preset windows-release -L companion -V`. The protocol and player-model tests also run in the ordinary desktop suite without a game install. Use a short Windows temporary directory for the upstream Bedrock archive.

### Console benchmark

Windows x64, Ryzen 5 7600X (6 cores, 12 threads), 32 GB RAM, MinGW 13.1 and Qt 6.8.3 Release. The console used Qt's offscreen platform, a 1240 × 760 window, UTF-8 fixture lines of about 130 bytes, the default 50,000-entry/48 MiB buffer, and disk logging with 1 MiB rotation.

| Workload | End-to-end time | Rate | Manager CPU time | Working set at end | Longest GUI event gap |
| --- | ---: | ---: | ---: | ---: | ---: |
| 10,000 paced lines | 9.97 s | 1,003 lines/s | 391 ms | 37.7 MiB | 18 ms |
| 65,000-line burst | 728 ms | 89,286 lines/s | 875 ms | 66.9 MiB | 22 ms |

The final marker reached the live view in both Phase 3 workloads. Viewport paint took about 2.2 ms in a sampled grab. The ring evicted 25,025 older entries. The table below compares the matching Phase 4 runs on the same machine, Qt release, compiler, and workloads.

| Metric | Phase 3 baseline | Phase 4 disabled | Phase 4 enabled |
| --- | ---: | ---: | ---: |
| Paced throughput | 1,003 lines/s | 1,004 lines/s | 1,004 lines/s |
| Burst to live view | 728 ms | 797 ms | 730 ms |
| Manager CPU time during burst | 875 ms | 906 ms | 859 ms |
| Peak working set | 76.2 MiB | 75.0 MiB | 77.4 MiB |
| Longest event gap during burst | 22 ms | 27 ms | 22 ms |
| Command round-trip | 25 ms | 49 ms | 23 ms |
| Search including debounce | 182 ms | 183 ms | 184 ms |
| JSON export of 50,000 rows | 662 ms | 687 ms | 527 ms |
| Capture and disk drops before intentional failure | 0 | 0 | 0 |

These are individual runs. Short burst, command, and export timings vary with scheduling and filesystem activity. A separate 3.1-second idle test with one server and a 500 ms sample cadence observed manager CPU of 0.0% with monitoring disabled and 0.1% enabled, and working sets of 19.8 MiB and 20.0 MiB.

The real integration test used Endstone 0.11.16 and Bedrock 26.65. It verified the `list` command, monitored startup, separate restart sessions, graceful and force shutdown, and official Windows bundle installation. One startup sample included five job members, 498.9 MiB of summed working set, 752.5 MiB of private commit, and 12.1% of host CPU capacity.

### Animation measurements

The fixture counts Qt `QEvent::Paint` events and timestamps them with `QElapsedTimer`. Each server-count run alternates graph metrics, ranges and window sizes, switches servers and themes, and exercises sidebar and page transitions. The five-server workload sends a 65,000-line burst while the dashboard animates. Paint intervals include gaps between animation segments. These are widget repaint measurements. Display presentation and dropped compositor frames require display-level instrumentation.

| Running servers | Median sampling batch | Graph paints/s | Graph median / p95 / longest interval | Sidebar paints/s | Page transition paints/s |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 | 0.087 ms | 66.1 | 15.51 / 16.69 / 31.03 ms | 63.2 | 58.1 |
| 3 | 0.148 ms | 64.8 | 15.52 / 16.83 / 31.98 ms | 61.8 | 57.5 |
| 5 | 0.268 ms | 66.6 | 15.14 / 18.14 / 31.21 ms | 63.2 | 56.9 |

The offscreen five-server run observed a 33 ms worst interval on the 16 ms GUI timer. The Windows backend recorded 61.2 page-transition paints/s with a 16.62 ms p95. The session exposed the page transition window only. The optional `--soak` run kept five servers active for an additional 76 seconds. At steady state, five one-minute histories occupied approximately 125 kB of sample storage, and the manager working set remained 67.9 MiB over the final 15 seconds.

## Source layout

| Path | Contents |
| --- | --- |
| `src/server/` | Instance configuration, JSON registry, process state, recovery, and logs |
| `src/console/` | Structured logs, search, disk writer, export, and preferences |
| `src/monitoring/` | Sampling, per-server history, session statistics, preferences, and alert state |
| `src/services/` and `src/platform/` | Endstone installer, process-tree ownership, and Windows and Linux resource queries |
| `src/content/` | Package inspection, plugin and pack management, configuration validation, and rollback |
| `src/ui/` | Window, pages, reusable widgets, animations, and themes |
| `resources/` | SVG icons and Qt style sheet |
| `tests/` | UI smoke test, process fixture, and opt-in upstream integration |

See [CONTRIBUTING.md](CONTRIBUTING.md) for the fork and pull request workflow.

## Contributors

- [BuilderH7X](https://github.com/BuilderH7X) created the project concept and maintains the repository.
- Codex implemented the native preview, server management, live console, and resource monitoring, and set up the build and contribution workflow. [GitHub profile](https://github.com/codex)
