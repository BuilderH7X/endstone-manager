# Install Endstone Manager

Get packages from [GitHub Releases](https://github.com/BuilderH7X/endstone-manager/releases). Use the asset for your platform. Retain the supplied license and notice files.

## Windows x64

- **Installer.** Run the Setup asset. Select a per-user installation path and optionally create a desktop shortcut.
- **Portable ZIP.** Extract the whole archive and run `EndstoneManager.exe` from the extracted folder. Settings still use the standard user-data directories.

Official builds use Qt 6.12.1 and the supported Microsoft runtime in the package. If a release is unsigned, Windows may show its publisher as unknown. Confirm that you downloaded it from the official repository and verify its checksum.

## Linux x86-64

Extract the `.tar.gz` into a writable folder and run `./launch.sh`. Run `./install-desktop.sh` from the same folder to register a per-user desktop launcher. Keep the extracted folder in place after registration.

The packaged build is tested on Ubuntu 24.04 x86-64. Normal graphical sessions require X11/XWayland or compatible Qt Wayland support, a supported graphics stack, and system audio services for sound. Install missing libraries through your distribution. See [platform details](compatibility.md).

On a minimal Ubuntu 24.04 desktop installation, install `libva2`, `libva-drm2`, `libva-x11-2`, `libxcb-cursor0` and `libpulse0` using APT.

See the [runtime upgrade guide](runtime-upgrade-0.11.17.md) for Quick Setup, companion installation, optional Optimizer installation, and rollback.

## Upgrade and uninstall

Close Endstone Manager through its interface before replacing program files. Keep your existing application-data directory and server directories. The Windows uninstaller removes the installed program files and shortcuts. Servers, worlds, backups, schedules, and settings are stored independently and remain available after reinstalling.
