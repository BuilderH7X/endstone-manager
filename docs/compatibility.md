# Platform compatibility

The table describes the public stable release. The v1.1.0 development branch adds reviewed Windows LeviLamina setup and an original experimental C++ source adapter. Official Lip plan verification and a real Windows Endstone fixture have passed. Full native LeviLamina launch and original third-party binary bridge compatibility remain unverified. Endstone world preparation is experimental. [Development verification](surprise-update-checklist.md)

| Feature | Windows x64 | Linux x86-64 |
| --- | --- | --- |
| Native desktop manager | Windows 10/11 x64 package | Ubuntu 24.04 x86-64 tested package |
| Create or import servers | Yes | Yes, with a supported local launcher or Python |
| Quick Setup | Windows portable runtime setup and official Bedrock download | Use a supported 64-bit Python or existing runtime |
| Real TPS, MSPT, player counts and moderation | Windows companion with Endstone 0.11.17 and Bedrock 26.70 | Windows companion required |
| Console, CPU/RAM monitoring, files, worlds and backups | Yes | Yes |
| Live database backups | Yes, on a manager-controlled Bedrock process | Yes, on a manager-controlled Bedrock process |
| Original audio | Qt Multimedia and an audio output device | Qt Multimedia and a working system audio service |
| Installer | Per-user Inno Setup | Portable archive with desktop launcher registration |

For Endstone 0.11.17 on Linux, choose a server directory whose full path contains no spaces. The loader reads its mapped executable path through /proc/self/maps. Linux companions, macOS, and other CPU architectures are outside the supported release package matrix. Real-player multiplayer actions and Resource Pack rendering depend on a connected Bedrock client. See the [Phase 9 notes](phase9.md) for the compatibility audit.
