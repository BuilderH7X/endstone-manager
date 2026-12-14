# Surprise Update Stage A validation

The active Endstone test matrix is Endstone 0.11.17 and Bedrock Dedicated Server 1.26.70.3. Manager's stable Optimizer installer is already on main. The Stage A branch carries the sampling, display, connection and discovery changes.

## Windows gameplay telemetry

A Windows x64 test with the actual Manager companion at 100 ms reported 15 distinct snapshots spanning 1,400 ms. Over a separate six-second idle window, the fixture processed 9.97 snapshots/s. The compact snapshot was 548 bytes, with an 11.21 µs mean sampling callback and a 25.80 µs p95. The Manager's mean CPU was 0.195% of total host capacity without the DLL and 0.260% with it, in two short runs. Working sets were 27.6 MiB and 43.3 MiB respectively. These runs measure a whole Manager process with different amounts of initialization, so the working-set difference cannot be attributed to cadence alone. An idle run with the controlled add-on received 4.65 snapshots/s. Engine readings come from Endstone's own rolling measurements. [Windows runtime evidence](https://github.com/BuilderH7X/endstone-manager/actions/runs/49170986838)

The same run verified that a live database backup held and resumed saving in 2,994 ms, with 30 gameplay samples during the operation. The lowest sampled rate was 20 TPS and peak sampled tick time was 0.351 MSPT. It reopened the backup database after offline restore and restored telemetry after a restart through the original launcher. [Live backup and restart evidence](https://github.com/BuilderH7X/endstone-manager/actions/runs/49170986838)

The default for new resource and companion settings is 250 ms. Existing explicit settings are retained. The resource sampler slows to at least 1,000 ms while minimized. A hosted Ubuntu 24.04 test sampled one managed idle process from the real OS. Manager CPU is expressed as a share of one logical core. Working set was 28.9 MiB at each setting. Each setting ran once. [Linux resource sampling run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49173674515)

| Requested interval | Actual samples | Window | Manager CPU |
| ---: | ---: | ---: | ---: |
| 50 ms | 61 | 3,103 ms | 7.4% |
| 100 ms | 31 | 3,108 ms | 4.2% |
| 250 ms | 12 | 3,112 ms | 1.9% |
| 500 ms | 5 | 3,106 ms | 1.0% |
| 1,000 ms | 3 | 3,104 ms | 0.6% |
| 2,000 ms | 2 | 4,412 ms | 0.7% |
| 5,000 ms | 2 | 10,414 ms | 0.4% |

The 250 ms setting delivered roughly four process readings per second at 1.9% of one logical core on this runner.

The Windows resource run, also with one idle managed process, measured a 17.4 MiB Manager working set at each interval. CPU values of 0.0% are below the displayed resolution. Short Windows CPU samples showed scheduler noise, especially at the longer intervals. [Windows resource sampling run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49173674496)

| Requested interval | Actual samples | Window | Manager CPU per logical core |
| ---: | ---: | ---: | ---: |
| 50 ms | 62 | 3,111 ms | 0.0% |
| 100 ms | 31 | 3,117 ms | 0.0% |
| 250 ms | 12 | 3,120 ms | 0.0% |
| 500 ms | 6 | 3,104 ms | 0.5% |
| 1,000 ms | 3 | 3,116 ms | 0.0% |
| 2,000 ms | 2 | 4,416 ms | 1.1% |
| 5,000 ms | 2 | 10,413 ms | 1.7% |

A separate full Windows companion run verified these timestamp counts through a series of controlled restarts. Each setting ran once. Windows companion CPU percentages below are shares of total host capacity. The 250 ms setting received four snapshots per second and used 0.130% Manager CPU, compared with 0.065% at 1,000 ms. The fixture also verified companion-free NetherNet at 0 of 10 players and a 2 ms loopback round trip. [Full Windows runtime and cadence run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49173600053)

| Companion interval | Distinct snapshots | Nominal minimum window | Manager CPU |
| ---: | ---: | ---: | ---: |
| 50 ms | 117 | 6.0 s | 0.260% |
| 100 ms | 61 | 6.0 s | 0.195% |
| 250 ms | 24 | 6.0 s | 0.130% |
| 500 ms | 11 | 6.0 s | 0.195% |
| 1,000 ms | 6 | 6.0 s | 0.065% |
| 2,000 ms | 3 | 6.4 s | 0.122% |
| 5,000 ms | 3 | 15.4 s | 0.076% |

## Companion-free status

The first Linux probes did not return a usable RakNet advertisement on Bedrock 1.26.70.3, with LAN visibility either disabled or enabled. Modern Bedrock provides status information through its NetherNet signaling endpoint. Manager probes only the local address of the managed server and keeps the legacy RakNet parser for servers that advertise over it. Manager does not change the game transport, install a companion, or infer player identities from discovery. Console observations can refresh a query and only the confirmed reply changes the count. The query RTT describes the local status request. TPS, MSPT and individual player latency require their own sources. [RakNet with LAN visibility disabled](https://github.com/BuilderH7X/endstone-manager/actions/runs/49172050284) · [Retest with LAN visibility enabled](https://github.com/BuilderH7X/endstone-manager/actions/runs/49172813425) · [NetherNet protocol evidence](https://github.com/py-mine/mcstatus/issues/1220)

The real Linux NetherNet runtime returned 0 of 10 online players in under the 1 ms reporting resolution on loopback, using Endstone 0.11.17 and Bedrock 1.26.70.3. The same test installed Optimizer v1.0.0, completed its advisor export, restarted the fixture, forced shutdown, and reported malformed runtime configuration. [Linux runtime and packaging](https://github.com/BuilderH7X/endstone-manager/actions/runs/49173474711)

## Optimizer package lifecycle

Real Windows and Linux server tests used the published native packages to upgrade Optimizer 0.9.0 to 1.0.0, load the stable version, and export an advisor report. The removal check removed the binary and retained the existing data marker and reports directory. [Windows runtime](https://github.com/BuilderH7X/endstone-manager/actions/runs/49204088786) · [Linux runtime](https://github.com/BuilderH7X/endstone-manager/actions/runs/49204088878)

## Visual verification

Dark and light page-transition tests exercise fast replay and resize with the Qt offscreen backend. Manual flicker checks on a physical Windows desktop across DPI settings are pending. [Windows offscreen at 100%, 125%, and 200%](https://github.com/BuilderH7X/endstone-manager/actions/runs/49173841866) · [Linux offscreen at 100%, 125%, and 200%](https://github.com/BuilderH7X/endstone-manager/actions/runs/49173841841)
