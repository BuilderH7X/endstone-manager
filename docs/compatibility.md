# Platform compatibility

The table describes the Endstone Manager v1.1.0 release target. Windows x64 supports Endstone 0.11.17 (Bedrock 1.26.70.3) and reviewed Lip setup for LeviLamina 26.60.14 (Bedrock 1.26.60.6), plus an opt-in experimental C++ source adapter for Endstone. Original LeviLamina DLL loading under Endstone remains disabled. Endstone world preparation is experimental. [Verification boundaries](surprise-compatibility-evidence.md) · [Development checklist](surprise-update-checklist.md)

| Feature | Windows x64 | Linux x86-64 |
| --- | --- | --- |
| Native desktop manager | Windows 10/11 x64 package | Ubuntu 24.04 x86-64 tested package |
| Create or import servers | Yes (Endstone and reviewed LeviLamina 26.60.14) | Yes, with a supported local launcher or Python |
| Quick Setup | Windows portable Endstone setup and reviewed Lip LeviLamina plan | Use a supported 64-bit Python or existing runtime |
| Real TPS, MSPT, player counts and moderation | Windows companion with Endstone 0.11.17 and Bedrock 26.70 | Windows companion required |
| Console, CPU/RAM monitoring, files, worlds and backups | Yes | Yes |
| Live database backups | Yes, on a manager-controlled Endstone Bedrock process (disabled on LeviLamina) | Yes, on a manager-controlled Bedrock process |
| Original audio | Qt Multimedia and an audio output device | Qt Multimedia and a working system audio service |
| Installer | Per-user Inno Setup | Portable archive with desktop launcher registration |

For Endstone 0.11.17 on Linux, choose a server directory whose full path contains no spaces. The loader reads its mapped executable path through `/proc/self/maps`. Linux companions, macOS, and other CPU architectures are outside the supported release package matrix. Real-player multiplayer actions on Endstone passed a local two-join acceptance test on Windows; Resource Pack client rendering and connected-player LeviLamina behavior remain outside verified coverage. See [verification boundaries](surprise-compatibility-evidence.md) and the [Phase 9 notes](phase9.md).
