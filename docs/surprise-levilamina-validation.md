# LeviLamina Windows setup validation

The first target is LeviLamina 26.60.14 for Windows x64. Its server manifest requires Bedrock package 1.26.60 and runtime data 26.60.6-server.21. Its server archive SHA-256 matched GitHub's asset digest, `9558594fa190cd97bdc064123f936921e3ecedf26fc637b050171e2c3bf15a7a`. The mod manifest reports `LeviLamina.dll` as its preload entry. Lip installs it under `mods/LeviLamina` and the server hook prepares `bedrock_server_mod.exe`. [Release](https://github.com/LiteLDev/LeviLamina/releases/tag/v26.60.14) · [Pinned Lip manifest](https://github.com/LiteLDev/LeviLamina/blob/v26.60.14/lip.toml)

The hosted Manager preview verified Lip 0.48.0 and resolved Mojang Bedrock 1.26.60.6, runtime data 26.60.6-server.21, CrashLogger 1.4.0, levilamina-loc 1.7.0, PeEditor 3.9.3 and PreLoader 1.16.8. The `--dry-run` ended without installing files. The import wizard can identify and register the prepared Windows executable, storing its manifest version with the server. The authorized local install and launch are documented below. [Hosted Manager preview](https://github.com/BuilderH7X/endstone-manager/actions/runs/49202451031) · [Lip setup](https://levimc.org/lip/cli/commands/setup.html)

Linux and macOS setups in the upstream guide use Wine to run the Windows server. The first Manager runtime test targets Windows x64. [Upstream installation guide](https://levimc.org/LeviLamina/install/)

## Optional mods

LeviOptimize 0.18.0 and LeviAntiCheat 0.18.0 both declare a Windows x64 server dependency on LeviLamina 26.60.*. Both downloaded ZIPs matched the release SHA-256 digests and contain native mod manifests. Lip resolved 26.60.14 as the shared dependency and rejected the combined install dry run because the workspace has no installed game. The packaged LeviOptimize README still names LeviLamina 26.51.x and gives a different manual server destination. Use the pinned release package manifest for dependency and placement review. Individual disposable runtime checks follow below. [LeviOptimize release](https://github.com/LiteLDev/LeviOptimize/releases/tag/v0.18.0) · [LeviOptimize manifest](https://github.com/LiteLDev/LeviOptimize/blob/v0.18.0/tooth.json) · [LeviAntiCheat release](https://github.com/LiteLDev/LeviAntiCheat/releases/tag/v0.18.0) · [LeviAntiCheat manifest](https://github.com/LiteLDev/LeviAntiCheat/blob/v0.18.0/tooth.json)

LeviStone v0.11.15-post.1 lists Endstone 0.11.15 and LeviLamina 26.60.4 through versions below 26.70.0. It runs Endstone Python plugins under LeviLamina and creates a `plugins` link to `mods`. The upstream FAQ excludes native Endstone plugins. This does not qualify Optimizer or the proposed reverse-direction bridge. [LeviStone release](https://github.com/LiteLDev/LeviStone/releases/tag/v0.11.15-post.1) · [LeviStone capabilities](https://levimc.org/faq/server/mods/levistone/)

## Setup review

The resolved server dependencies for CrashLogger, levilamina-loc, PeEditor, PreLoader and runtime data declare file placement without install hooks in their pinned manifests. The reviewed LeviLamina loader hook runs PeEditor to prepare the patched server. Lip's dedicated game setup resolved the official Bedrock archive directly in the dry run. Manager rechecks the reviewed plan before installation, requires terms acceptance, validates the expected installed binaries and promotes a verified staging directory into the selected folder. The hosted runtime check below exercises Manager setup and lifecycle. Update and rollback coverage remains open. [Lip workspace operations](https://levimc.org/lip/reference/cli.html) · [Lip setup](https://levimc.org/lip/reference/commands/setup.html)

## Authorized disposable Windows runtime

The project owner authorized a disposable Windows test after accepting the Minecraft EULA and Microsoft Privacy Statement. The fixture used Lip 0.48.0, LeviLamina 26.60.14 and Bedrock Dedicated Server 1.26.60.6, build 52886189 and protocol 2225. Installation used a new workspace outside OneDrive. The server bound to loopback with online authentication, an empty allowlist and LAN discovery disabled.

The original Bedrock executable backup, native loader, runtime data and setup helpers matched their reviewed SHA-256 values. Two local launches reported a ready world, answered the `list` command, stopped with exit code zero and left a Bedrock database for the next launch.

The hosted Manager check initially timed out because the native loader reports readiness in a different format. After the parser recognized the observed LeviLamina message, the hosted Windows fixture installed the runtime through Manager and passed two managed launches, console replies, graceful stops and world database checks. [Initial runtime check](https://github.com/BuilderH7X/endstone-manager/actions/runs/49243694498) · [Passing Manager runtime check](https://github.com/BuilderH7X/endstone-manager/actions/runs/49244345933)

### Individual native mods

| Test | Verified observation | Native entry SHA-256 |
| --- | --- | --- |
| LeviOptimize 0.18.0 | Lip planned only LeviOptimize, installed it, and native logs recorded load, enablement and disable on stop. The server answered `list` and saved the disposable world. | `7d8ba5dc325611e7f226a3c2c237b9130aea928de2e5681a6ea843fdafd8cb8c` |
| LeviAntiCheat 0.18.0 | After removing LeviOptimize, Lip installed only LeviAntiCheat. It loaded on a fresh disposable world, ran its enable lifecycle, answered `list` and disabled at shutdown. | `8a3ca82338bfe6864f75ca43847a085a6600a94f217ce455a11a2a2c2c9836bc` |

These observations establish native startup and shutdown for each pinned mod on its own. Simultaneous loading, connected-player behavior, optimization gains and original mod DLL compatibility through Endstone's experimental bridge remain unverified. [Native LeviLamina setup](https://levimc.org/lip/guides/running_server.html) · [LeviOptimize](https://levimc.org/mods/github.com/LiteLDev/LeviOptimize/) · [LeviAntiCheat](https://levimc.org/mods/github.com/LiteLDev/LeviAntiCheat/)
