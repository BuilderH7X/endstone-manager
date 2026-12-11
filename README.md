# Endstone Manager

Endstone Manager is a native C++20 and Qt 6 Widgets desktop app for managing local Minecraft Bedrock servers powered by Endstone. The initial target is 64-bit Windows 10 and Windows 11.

## Phase 1 preview

The dashboard uses demo data. It simulates server controls, a 60-second CPU and RAM graph, uptime, and console activity. The Console and Settings pages work in the preview. The other navigation entries describe their planned features.

The app uses a custom title bar, animated navigation, and a dark theme by default. Open **Settings** for a light theme or reduced motion. These preferences are saved locally.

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

The CTest smoke test uses Qt's offscreen platform and temporary settings. It covers all navigation entries, animated and immediate sidebar resizing, saved appearance settings, simulated lifecycle controls and console commands. Set `BUILD_TESTING=OFF` at configure time for a build without the test entry point.

## Source layout

| Path | Contents |
| --- | --- |
| `src/core/` | Demo server state, metrics, and log buffer |
| `src/ui/` | Window, pages, reusable widgets, animations, and themes |
| `resources/` | SVG icons and Qt style sheet |
| `tests/` | Phase 1 smoke test |

The remaining service directories are reserved for later phases. Real Endstone installation and process management begin in Phase 2. Follow the [official Endstone documentation](https://endstone.dev/) and [upstream repository](https://github.com/EndstoneMC/endstone) for integration work.

See [CONTRIBUTING.md](CONTRIBUTING.md) for the fork and pull request workflow.

## Contributors

- [BuilderH7X](https://github.com/BuilderH7X) created the project concept and maintains the repository.
- [Codex](https://github.com/codex) implemented the Phase 1 preview and set up the build and contribution workflow.
