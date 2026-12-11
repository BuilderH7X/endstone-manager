# Endstone Manager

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
- **Resource details** show session duration, weighted CPU and working-set averages, peaks, accumulated I/O, valid and incomplete sample counts, and resource alerts. **Export** writes retained history and the latest session summary to JSON or CSV. Players, TPS and MSPT display N/A. OS resource usage measures the processes and volume, with gameplay metrics requiring server-provided data.

Open **Settings → Resource monitoring** to enable sampling, choose a 0.5/1/2/5-second interval, set graph range and history retention, change CPU and memory display, control storage scans and host readings, or enable manager diagnostics. Defaults are a one-second sample, up to one hour of in-memory history, and a one-minute storage refresh. Apply settings while servers run. Sampling and recursive storage traversal use background workers. Hidden graphs stop their animations.

Alerts cover sustained normalized CPU, server working set, host memory pressure, volume space, server directory size and unavailable measurements. Defaults apply across servers. **Dashboard → Alerts** can override them for the selected server. A threshold must persist for the configured duration. A recovery margin reduces repeated alerts around the threshold, and the cooldown limits repeated toasts. Diagnostics show manager CPU, working set and private commit, batch time and delivery delay, sample skips, estimated history storage, GUI timer intervals, and console or logging drops.

## Build on Windows

1. Install [Visual Studio 2022 or Build Tools](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++** and the Windows SDK. Install [CMake 3.21 or later](https://cmake.org/download/).
2. Install [Qt 6.8 or later](https://www.qt.io/development/download) for **MSVC 2022 64-bit**. Include Qt Widgets and Qt SVG. Set `QT_ROOT` to the kit directory in PowerShell. Use your installed Qt version in the path.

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

For opt-in tests of the real distribution, configure with `-DENDSTONE_TEST_PYTHON=C:/path/to/python.exe`, rebuild, then run `ctest --preset windows-release -L endstone-online`. These tests download official packages into temporary directories. The PyPI test also downloads and runs Bedrock on test ports.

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
| `src/services/` and `src/platform/` | Endstone installer, Windows process-tree ownership, and native resource queries |
| `src/ui/` | Window, pages, reusable widgets, animations, and themes |
| `resources/` | SVG icons and Qt style sheet |
| `tests/` | UI smoke test, process fixture, and opt-in upstream integration |

See [CONTRIBUTING.md](CONTRIBUTING.md) for the fork and pull request workflow.

## Contributors

- [BuilderH7X](https://github.com/BuilderH7X) created the project concept and maintains the repository.
- Codex implemented the native preview, server management, live console, and resource monitoring, and set up the build and contribution workflow. [GitHub profile](https://github.com/codex)
