# Bedrock `server.properties` & Game Rules Schema Reference (v1.2.0 Phase 4)

All schema entries are defined in [`src/content/ConfigSchema.cpp`](../src/content/ConfigSchema.cpp) and verified against Bedrock Dedicated Server `1.20.x–1.26.x` behavior (`version.txt` / runtime logs) without inventing unsupported keys.

## 1. Supported `server.properties` Schema

| Category | Key | Type / Bounds / Allowed Values | Notes & Version Gating |
| --- | --- | --- | --- |
| **General** | `server-name` | String (default `Dedicated Server`) | Shown in Bedrock server list; restart required |
| **General** | `max-players` | Integer `1..65535` (default `10`) | Memory/CPU/bandwidth trade-off noted |
| **General** | `gamemode` | `survival`, `creative`, `adventure` | Default player game mode |
| **General** | `force-gamemode` | Boolean (`false` / `true`) | Resets joining players to `gamemode` |
| **General** | `difficulty` | `peaceful`, `easy`, `normal`, `hard` | World difficulty |
| **General** | `level-name` | DirectoryName (default `Bedrock level`) | Validated single safe directory under `worlds/` |
| **General** | `level-seed` | OptionalString | **New worlds only** — never regenerates existing chunks |
| **General** | `default-player-permission-level` | `visitor`, `member`, `operator` | Security-sensitive default permission |
| **General** | `allow-list` | Boolean (`false` / `true`) | Requires `online-mode=true` (`checkServerProperties`) |
| **Gameplay** | `allow-cheats` | Boolean (`false` / `true`) | Disables Bedrock achievements when enabled |
| **Gameplay** | `view-distance` | Integer `5..128` (default `32`) | Chunk view radius |
| **Gameplay** | `tick-distance` | Integer `4..12` (default `4`) | Simulation distance in chunks |
| **Gameplay** | `player-idle-timeout` | Integer `0..1440` (default `30`) | Idle kick minutes (`0` = disabled) |
| **Gameplay** | `texturepack-required` | Boolean (`false` / `true`) | Forces pack acceptance on join |
| **Gameplay (Adv.)** | `server-authoritative-movement` | `client-auth`, `server-auth`, `server-auth-with-rewind` | Security-sensitive movement validation |
| **Gameplay (Adv.)** | `server-authoritative-block-breaking` | Boolean (`false` / `true`) | Server block-break validation |
| **Gameplay (Adv.)** | `correct-player-movement` | Boolean (`false` / `true`) | Client rubberband correction |
| **Gameplay (Adv.)** | `chat-restriction` | `None`, `Dropped`, `Disabled` | `BDS >= 1.20.0` |
| **Gameplay (Adv.)** | `disable-player-interaction` | Boolean (`false` / `true`) | Read-only interaction mode |
| **Network** | `server-port` | Port `1..65535` (default `19132`) | Primary IPv4 UDP port |
| **Network** | `server-portv6` | Port `1..65535` (default `19133`) | IPv6 UDP port; must differ from `server-port` |
| **Network** | `online-mode` | Boolean (`true` / `false`, default `true`) | Explicit security confirmation when disabling |
| **Network** | `enable-lan-visibility` | Boolean (`true` / `false`) | LAN broadcast visibility |
| **Network** | `transport` | `raknet`, `nethernet` | `BDS >= 1.21.50` |
| **Network (Adv.)** | `server-ip` | Literal IP address or blank | Optional local bind interface IP (not public NAT IP) |
| **Network** | `server-public-ip` | Literal IPv4/IPv6 address or blank | `BDS >= 1.21.50` NetherNet advertised IP; **rejects hostnames (e.g. DuckDNS)**. Blank is valid for LAN-only; explicit external NetherNet hosting warns when blank (addresses real-world external failure where localhost worked) |
| **Network (Adv.)** | `server-udp-ports` | UDP port/range list (`19132`, `19132-19134`) | `BDS >= 1.21.50` ICE UDP port range syntax validated |
| **Performance** | `max-threads` | Integer `0..1024` (default `8`) | Worker pool limit (`0` = BDS automatic) |
| **Performance** | `compression-threshold` | Integer `0..65535` (default `1`) | Min packet bytes before compression |
| **Performance** | `compression-algorithm` | `zlib`, `snappy` | `BDS >= 1.20.0` packet codec |
| **Performance (Adv.)** | `content-log-file-enabled`, `content-log-console-output-enabled`, `emit-server-telemetry` | Boolean (`false` / `true`) | Logging & Bedrock telemetry |

## 2. Verified Bedrock Edition Game Rules (`Gamerules.hpp`)

Strictly Bedrock-supported rules (no Java-only rules):
- `keepinventory`, `domobspawning`, `mobgriefing`, `dodaylightcycle`, `doweathercycle`, `pvp`, `dofiretick`, `naturalregeneration`, `domobloot`, `falldamage`, `firedamage`, `drowningdamage`, `showcoordinates`, `spawnradius` (`0..128`), `randomtickspeed` (`0..4096`).
- Runtime support: live `gamerule` command query & readback verification enabled on Endstone servers (`leviLamina.isEmpty() && !endstone.isEmpty()`); offline servers and LeviLamina/vanilla BDS clearly display unavailability without mutating LevelDB or silently queuing commands.
