# Surprise Update Stage A validation

The active Endstone test matrix is Endstone 0.11.17 and Bedrock Dedicated Server 1.26.70.3. Manager's stable Optimizer installer is already on main. The Stage A branch carries the sampling, display, connection and discovery changes.

## Windows gameplay telemetry

A Windows x64 test with the actual Manager companion at 100 ms reported 15 distinct snapshots spanning 1,400 ms. Over a separate six-second idle window, the fixture processed 9.97 snapshots/s. The compact snapshot was 548 bytes, with an 11.21 µs mean sampling callback and a 25.80 µs p95. The Manager's mean CPU was 0.195% of total host capacity without the DLL and 0.260% with it, in two short runs. Working sets were 27.6 MiB and 43.3 MiB respectively. These runs measure a whole Manager process with different amounts of initialization, so the working-set difference cannot be attributed to cadence alone. An idle run with the controlled add-on received 4.65 snapshots/s. Engine readings come from Endstone's own rolling measurements. [Windows runtime evidence](https://github.com/BuilderH7X/endstone-manager/actions/runs/49170986838)

The same run verified that a live database backup held and resumed saving in 2,994 ms, with 30 gameplay samples during the operation. The lowest sampled rate was 20 TPS and peak sampled tick time was 0.351 MSPT. It reopened the backup database after offline restore and restored telemetry after a restart through the original launcher. [Live backup and restart evidence](https://github.com/BuilderH7X/endstone-manager/actions/runs/49170986838)

Both sampler defaults are still 1,000 ms. The full 50 through 5,000 ms resource and companion matrices have dedicated test paths. Publish measurements and choose defaults after checking Windows, Linux, and the faster companion settings.

## Companion-free status

The first Linux probes did not return a usable RakNet advertisement on Bedrock 1.26.70.3, with LAN visibility either disabled or enabled. Modern Bedrock provides status information through its NetherNet signaling endpoint. Manager probes only the local address of the managed server and keeps the legacy RakNet parser for servers that advertise over it. Manager does not change the game transport, install a companion, or infer player identities from discovery. Console observations can refresh a query and only the confirmed reply changes the count. The query RTT describes the local status request. TPS, MSPT and individual player latency require their own sources. [RakNet with LAN visibility disabled](https://github.com/BuilderH7X/endstone-manager/actions/runs/49172050284) · [Retest with LAN visibility enabled](https://github.com/BuilderH7X/endstone-manager/actions/runs/49172813425) · [NetherNet protocol evidence](https://github.com/py-mine/mcstatus/issues/1220)

The real Linux NetherNet runtime returned 0 of 10 online players in under the 1 ms reporting resolution on loopback, using Endstone 0.11.17 and Bedrock 1.26.70.3. The same test installed Optimizer v1.0.0, completed its advisor export, restarted the fixture, forced shutdown, and reported malformed runtime configuration. [Linux runtime and packaging](https://github.com/BuilderH7X/endstone-manager/actions/runs/49173474711)

## Visual verification

Dark and light page-transition tests exercise fast replay and resize with the Qt offscreen backend. Manual flicker checks on a physical Windows desktop across DPI settings are pending. [Windows offscreen](https://github.com/BuilderH7X/endstone-manager/actions/runs/49170761196) · [Linux offscreen](https://github.com/BuilderH7X/endstone-manager/actions/runs/49170761134)
