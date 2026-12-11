# Endstone Manager

Endstone Manager is a native C++20 and Qt 6 Widgets desktop app for managing local Minecraft Bedrock servers powered by Endstone. The initial target is 64-bit Windows 10 and Windows 11.

## Phase 2 server management

Create or import Endstone servers from **Servers**. The dashboard and console follow the selected server. Running instances remain independent when you change selection. CPU, RAM, player counts, TPS, and MSPT need later monitoring or player integration and display as unavailable.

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

The registry lives in Qt's per-user application-data path with the isolated runtimes. Explicitly chosen custom launchers need to forward input and output and keep the launching process alive for the session. Older or localized launchers may report readiness or prompts differently. Resource monitoring is a later phase.

## Phase 3 live console

Select a server in **Console** to view its live logs and send commands. Each server keeps its own retained output, position, filters, search, unread count, and command history. **Pause** freezes the visible list while capture and disk logging continue. **Clear** clears the visible view. Earlier entries remain available to **Export → All retained logs** until the buffer evicts them.

- Use the severity and category filters together. Open **Search** for case, whole-word and regular-expression options, source, plugin, or time range. Search applies to retained logs and highlights matches in displayed rows.
- **Enter** sends commands. **Tab** completes a suggestion. **Up/Down** navigate history. Commands go through the selected Endstone process. The manager asks before sending commands such as `stop`, `kill`, and `clear`. The suggestion list uses [documented Bedrock commands](https://learn.microsoft.com/en-us/minecraft/creator/commands/commands?view=minecraft-bedrock-stable) and recent commands.
- Open **Shortcuts** for quick commands. Use **Actions → Edit command shortcuts** to edit, reorder, or assign icons. **Ctrl+F** opens search, **Ctrl+L** clears the view, **Ctrl+Shift+S** exports, **F11** toggles full screen, and **Ctrl+Plus/Minus/0** adjusts or resets the font.
- **Settings → Console settings** controls appearance, log limits, update interval, history, and disk logging. Defaults retain up to 50,000 entries or about 48 MiB of log records per server. Manager-captured logs rotate by date and size under `.endstone-manager-logs` in each server directory, or under a custom directory. Previous Phase 2 text logs stay in their original location.
- Export retained, filtered, selected, or session logs to TXT, LOG, JSON, or CSV. **Archived log file** copies an existing manager archive in its original format.

The view supports common ANSI styles and recognized Bedrock formatting. Unknown output remains readable. Extremely long lines are split at UTF-8 boundaries, with a shorter preview in the live list. Double-click a row to select its full text. Captured raw text preserves formatting within each entry. It is decoded as UTF-8 and does not preserve original line delimiters byte for byte. History excludes recognized credentials, and the manager redacts its own echo of those commands. Plugins and servers can still emit sensitive data in their output.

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

The default CTest suite uses Qt's offscreen platform and temporary files. It checks UI navigation, server lifecycle, console parsing, pause and search, command entry, disk rotation, and exports. Run `ctest --preset windows-release -L benchmark -V` for the paced and burst workload. Set `BUILD_TESTING=OFF` to omit test entry points and the fixture.

For opt-in tests of the real distribution, configure with `-DENDSTONE_TEST_PYTHON=C:/path/to/python.exe`, rebuild, then run `ctest --preset windows-release -L endstone-online`. These tests download official packages into temporary directories. The PyPI test also downloads and runs Bedrock on test ports.

### Console benchmark

Windows x64, Ryzen 5 7600X (6 cores, 12 threads), 32 GB RAM, MinGW 13.1 and Qt 6.8.3 Release. The console used Qt's offscreen platform, a 1240 × 760 window, UTF-8 fixture lines of about 130 bytes, the default 50,000-entry/48 MiB buffer, and disk logging with 1 MiB rotation.

| Workload | End-to-end time | Rate | Manager CPU time | Working set at end | Longest GUI event gap |
| --- | ---: | ---: | ---: | ---: | ---: |
| 10,000 paced lines | 9.97 s | 1,003 lines/s | 391 ms | 37.7 MiB | 18 ms |
| 65,000-line burst | 728 ms | 89,286 lines/s | 875 ms | 66.9 MiB | 22 ms |

The final marker reached the live view in both workloads. Viewport paint took about 2.2 ms in a sampled grab. Peak working set was 76.2 MiB. After the burst, command round-trip took 25 ms, search took 182 ms including its debounce, and exporting 50,000 rows to JSON took 662 ms. The ring evicted 25,025 older entries. Capture and disk logged zero drops before the intentional write-failure test. These are local measurements. Animation frame rates and remote or slow-storage performance were outside this benchmark.

## Source layout

| Path | Contents |
| --- | --- |
| `src/server/` | Instance configuration, JSON registry, process state, recovery, and logs |
| `src/console/` | Structured logs, search, disk writer, export, and preferences |
| `src/services/` and `src/platform/` | Endstone installer and Windows process-tree ownership |
| `src/ui/` | Window, pages, reusable widgets, animations, and themes |
| `resources/` | SVG icons and Qt style sheet |
| `tests/` | UI smoke test, process fixture, and opt-in upstream integration |

See [CONTRIBUTING.md](CONTRIBUTING.md) for the fork and pull request workflow.

## Contributors

- [BuilderH7X](https://github.com/BuilderH7X) created the project concept and maintains the repository.
- Codex implemented the native preview, server management, and live console, and set up the build and contribution workflow. [GitHub profile](https://github.com/codex)
