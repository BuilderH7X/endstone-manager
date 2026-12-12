# Build from source

Use CMake, a C++20 compiler, and Qt 6.12.1 Widgets, SVG, Concurrent, Network, and Multimedia.

## Windows x64

Install MSVC 2022, CMake, and the Qt 6.12.1 MSVC x64 kit. Set `QT_ROOT` to that kit and run:

```powershell
cmake --preset windows-msvc
cmake --build --preset windows-release --parallel
ctest --preset windows-release
```

The optional bridge has a separate clang-cl and Ninja build in [endstone-plugin](../endstone-plugin/README.md). The desktop compiler is independent of that build.

## Linux x86-64

```sh
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR"
cmake --build build/linux --parallel
ctest --test-dir build/linux -E '^phase4-monitoring$' --output-on-failure
```

The Phase 4 Job Object fixture runs on Windows. The official CI package steps verify dynamic Qt deployment and the launcher.
