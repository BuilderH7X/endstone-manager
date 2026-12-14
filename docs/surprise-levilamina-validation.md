# Native LeviLamina validation

The project owner authorized a disposable Windows test after accepting the Minecraft EULA and Microsoft Privacy Statement. The fixture used Lip 0.48.0, LeviLamina 26.60.14 and Bedrock Dedicated Server 1.26.60.6, build 52886189 and protocol 2225. Installation used a new workspace outside OneDrive. The server bound to loopback with online authentication, an empty allowlist and LAN discovery disabled.

The original Bedrock executable backup, native loader, runtime data and setup helpers matched their reviewed SHA-256 values. Two launches reported a ready world, answered the `list` command, stopped with exit code zero and left a Bedrock database for the next launch. The native startup wording was added to Manager's loader-aware readiness handling. Hosted validation of Manager's setup and lifecycle is tracked separately. [Manager runtime check](https://github.com/BuilderH7X/endstone-manager/actions/runs/49244345933)

## Individual native mods

| Test | Verified observation | Native entry SHA-256 |
| --- | --- | --- |
| LeviOptimize 0.18.0 | Lip planned only LeviOptimize, installed it, and native logs recorded load, enablement and disable on stop. The server answered `list` and saved the disposable world. | `7d8ba5dc325611e7f226a3c2c237b9130aea928de2e5681a6ea843fdafd8cb8c` |
| LeviAntiCheat 0.18.0 | After removing LeviOptimize, Lip installed only LeviAntiCheat. It loaded on a fresh disposable world, ran its enable lifecycle, answered `list` and disabled at shutdown. | `8a3ca82338bfe6864f75ca43847a085a6600a94f217ce455a11a2a2c2c9836bc` |

These observations establish native startup and shutdown for each pinned mod on its own. Simultaneous loading, connected-player behavior, optimization gains and original mod DLL compatibility through Endstone's experimental bridge remain unverified. [Native LeviLamina setup](https://levimc.org/lip/guides/running_server.html) · [LeviOptimize](https://levimc.org/mods/github.com/LiteLDev/LeviOptimize/) · [LeviAntiCheat](https://levimc.org/mods/github.com/LiteLDev/LeviAntiCheat/)

