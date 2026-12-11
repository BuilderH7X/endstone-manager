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

The registry lives in Qt's per-user application-data path with the isolated runtimes. Each managed server keeps a bounded `.endstone-manager-console.log` in its own folder. Explicitly chosen custom launchers need to forward input and output and keep the launching process alive for the session. Older or localized launchers may report readiness or prompts differently. Resource monitoring and the advanced console are later phases.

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

The default CTest suite uses Qt's offscreen platform and temporary files. It checks the UI, server creation and import, process readiness, graceful and forced shutdown, restart limits, duplicate paths, port conflicts and persistence. Set `BUILD_TESTING=OFF` to omit test entry points and the fixture.

For opt-in tests of the real distribution, configure with `-DENDSTONE_TEST_PYTHON=C:/path/to/python.exe`, rebuild, then run `ctest --preset windows-release -L endstone-online`. These tests download official packages into temporary directories. The PyPI test also downloads and runs Bedrock on test ports.

## Source layout

| Path | Contents |
| --- | --- |
| `src/server/` | Instance configuration, JSON registry, process state, recovery, and logs |
| `src/services/` and `src/platform/` | Endstone installer and Windows process-tree ownership |
| `src/ui/` | Window, pages, reusable widgets, animations, and themes |
| `resources/` | SVG icons and Qt style sheet |
| `tests/` | UI smoke test, process fixture, and opt-in upstream integration |

See [CONTRIBUTING.md](CONTRIBUTING.md) for the fork and pull request workflow.

## Contributors

- [BuilderH7X](https://github.com/BuilderH7X) created the project concept and maintains the repository.
- [Codex](https://github.com/codex) implemented the Phase 1 preview and set up the build and contribution workflow.
