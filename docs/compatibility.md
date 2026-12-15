# Platform compatibility

This table describes **Endstone Manager v1.2.0 — The Simplicity Update**. Windows x64 and Ubuntu 24.04 Linux x86-64 both ship native C++20/Qt 6 Widgets desktop binaries plus native Protocol v1/v2 Endstone `0.11.17` (`Bedrock 1.26.70.3`) companion bridges. Windows x64 additionally supports reviewed Lip `0.48.0` workflows and launches for pinned LeviLamina `26.60.14` (`Bedrock 1.26.60.6`) and the SDK-gated native LeviLamina companion transport. Unmodified third-party LeviLamina DLL loading under Endstone remains **disabled**. [Loader capability matrix](loader-capability-matrix.md) · [Final validation](v1.2.0-final-validation.md)

| Feature | Windows x64 | Linux x86-64 |
| --- | --- | --- |
| Native desktop manager | Windows 10/11 x64 Installer & Portable ZIP | Ubuntu 24.04+ x86-64 tar.gz + `.desktop` installer |
| Create or import servers | Endstone `0.11.17`, LeviLamina `26.60.14`, Vanilla BDS, Custom | Endstone `0.11.17`, Vanilla BDS, Custom (LeviLamina native unsupported) |
| Guided Setup & Network Doctor | 8-step Wizard, CGNAT/ports check, elevated `netsh` preview, DuckDNS | 8-step Wizard, CGNAT/ports check, manual firewall notes, DuckDNS |
| Endstone companion IPC (TPS/MSPT/Players/Admin) | Native Named Pipe + HMAC-SHA-256 (`endstone_manager_bridge.dll`) | Native `AF_UNIX` `0600` + `SO_PEERCRED` + HMAC (`endstone_manager_bridge.so`) |
| LeviLamina companion transport | Independent Named Pipe Protocol v2 (`levilamina-companion`, SDK-gated mod DLL) | Not supported natively (Wine emulation disabled by default) |
| Lip mod management & rollback | Reviewed dry-run, `.lip/state.json` backup, and user-confirmed apply | Not supported (LeviLamina mod ecosystem is Windows x64) |
| Console, Multicore CPU & Content cards | Yes (native PDH / `NtQuerySystemInformation` & PE64 inspection) | Yes (`/proc/stat`, `/proc/<pid>/status`, ELF64 & static inspection) |
| Live database backups | Endstone supported (`save hold/query/resume`); disabled on LeviLamina | Endstone supported (`save hold/query/resume`) |
| Staged Loader Migration | Stage isolated copy + SHA-256 receipt + rollback (downgrades blocked) | Endstone <-> Vanilla BDS staging (cross-BDS downgrades blocked) |
| Original audio & 12 languages | Qt Multimedia + synchronized 87-key 12-language catalog (incl. RTL) | Qt Multimedia + synchronized 87-key 12-language catalog (incl. RTL) |
