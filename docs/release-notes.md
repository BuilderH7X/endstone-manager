# Endstone Manager 1.0.0

![Endstone Manager](https://raw.githubusercontent.com/BuilderH7X/endstone-manager/v1.0.0/docs/showcase/hero.webp)

Endstone Manager is a native C++20 and Qt 6 desktop manager for Minecraft Bedrock servers powered by Endstone.

| Platform | Asset |
| --- | --- |
| Windows x64 | EndstoneManager-1.0.0-Windows-x64-Setup.exe |
| Windows x64 portable | EndstoneManager-1.0.0-Windows-x64-Portable.zip |
| Linux x86-64 portable | EndstoneManager-1.0.0-Linux-x86_64.tar.gz |
| Windows companion | EndstoneManager-Bridge-Endstone-0.11.16-Windows-x64.zip |

Windows packages are unsigned unless a verified signature is present on the specific artifact. Verify downloads using the SHA-256 values in the attached manifest.

## What’s inside

- Create or import a server, run Quick Setup, and manage it from a native desktop workspace.
- Review console output, CPU and RAM, and gameplay telemetry when the Windows companion is available.
- Manage plugins, add-ons, worlds, files, schedules, and offline server backups.
- Back up the active world database while Bedrock is running. Database-only restores require the existing world's metadata and an offline server.
- Review structured events in the F12 Diagnostics Center and export a local support ZIP.

The Windows companion targets Endstone 0.11.16 and Bedrock 26.65. Linux supports server management with a local runtime and the packaged desktop client.

## Install or upgrade

Run Setup or extract the Windows ZIP. On Linux, extract the archive and launch `./launch.sh`. Use `./install-desktop.sh` to register the launcher in your application menu. Close the prior version before replacing any program files. Existing server folders, backups, schedules, and settings stay in their current locations.

[Installation and upgrade guide](https://github.com/BuilderH7X/endstone-manager/blob/v1.0.0/docs/installation.md) · [Compatibility](https://github.com/BuilderH7X/endstone-manager/blob/v1.0.0/docs/compatibility.md) · [Development history and benchmarks](https://github.com/BuilderH7X/endstone-manager/blob/v1.0.0/docs/development-history.md)

Maintained by BuilderH7X and contributors. Original source is licensed under Apache 2.0. See the license and third-party notices included with the packages.
