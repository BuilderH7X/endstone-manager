# Redistribution and corresponding source

Endstone Manager's original source is licensed under [Apache License 2.0](../LICENSE). The official application intentionally uses separate, replaceable Qt shared libraries and plugins. See the [copyright notice](../NOTICE), [third-party notices](../THIRD-PARTY-NOTICES.txt), and [brand terms](../BRANDING.md).

## Qt 6.12.1 and libraries shipped with Qt

The Qt libraries included in official binary packages may be used under LGPL 3.0. The package includes its LGPL and GPL texts, the supplier's SPDX reports, and `licenses/Qt-6.12.1-upstream-notices.zip` with upstream license texts and attributions. No package-level terms restrict modification of these libraries or reverse engineering to debug modifications. Keep the licensing materials if you share a package.

The source files and build scripts matching the Qt 6.12.1 libraries are available over HTTPS from the same official Qt release. Individual source archives include module attributions and embedded dependency notices.

- [Qt Base 6.12.1 source](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtbase-everywhere-src-6.12.1.tar.xz)
- [Qt SVG 6.12.1 source](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtsvg-everywhere-src-6.12.1.tar.xz)
- [Qt Multimedia 6.12.1 source](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtmultimedia-everywhere-src-6.12.1.tar.xz)
- [Qt Declarative 6.12.1 source for the Linux media backend's Qt Quick and QML libraries](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtdeclarative-everywhere-src-6.12.1.tar.xz)
- [Qt Wayland 6.12.1 source](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtwayland-everywhere-src-6.12.1.tar.xz)
- [Qt 6.12.1 provisioning and library build scripts](https://code.qt.io/cgit/qt/qt5.git/tree/coin/provisioning?h=v6.12.1)

The Linux package may include the Qt supplier's FFmpeg 9.0.2 and ICU libraries. The upstream artifacts provide these libraries' corresponding source and build instructions, including their original notices. [Qt's FFmpeg attribution](https://github.com/qt/qtmultimedia/blob/v6.12.1/src/3rdparty/ffmpeg/qt_attribution.json) · [FFmpeg 9.0.2 source](https://github.com/FFmpeg/FFmpeg/tree/n9.0.2) · [ICU release 73.2 source](https://github.com/unicode-org/icu/tree/release-73-2)

## Replace or debug the shared libraries

Extract the portable package into a writable directory. Exit Endstone Manager through its normal shutdown flow. On Windows, the launcher uses the Qt DLLs and plugin directories next to the executable. On Linux, `launch.sh` loads Qt from the sibling `lib` folder and `qt.conf` points at the sibling `plugins` folder. Replace the desired shared libraries or plugins with ABI-compatible modified versions, or point your development build at a modified Qt kit. See [building from source](building-from-source.md).

The Windows installer also installs these as independent files. You can select a writable per-user install directory or use the same process through the portable ZIP.

## Other covered components

The package's `licenses/` directory preserves upstream license texts for the desktop dependency libraries and optional companion dependencies. Code obtained dynamically through Quick Setup keeps the licenses and notices supplied with the downloads. The Bedrock Dedicated Server executable, runtime data, and game assets come from the official setup flow.
