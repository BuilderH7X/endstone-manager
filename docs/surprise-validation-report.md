# Surprise Update development validation

## Ten managed fixture processes

The Manager window owned ten isolated synthetic processes. The offscreen fixture repeatedly changed effects settings, changed theme, navigated the Console and Dashboard, switched the selected server, and sent console traffic. The process sampler and disk log writer operated throughout each 15-minute run. CPU is Manager CPU as a share of the full runner. The longest cycle includes the workload pacing delay and Qt event-loop time.

| Runner | Navigation cycles | Initial window setup | Longest cycle | Manager working set at start and end | Mean Manager CPU |
| --- | ---: | ---: | ---: | --- | ---: |
| Linux | 3,090 | 56 ms | 361 ms | 60.8 MiB to 92.2 MiB | 11.4% |
| Windows | 2,899 | 66 ms | 383 ms | 44.2 MiB to 37.0 MiB | 11.2% |

Both runs completed with a graceful fixture shutdown. At minute 14, telemetry history occupied 7,530,880 bytes on Linux and 7,528,640 bytes on Windows. The Linux working set increased during the run. These measurements cover fifteen minutes of synthetic desktop and process activity. [Linux log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233399469) · [Windows log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233403837)

A separate 30-minute Linux run completed 6,416 cycles and shut down cleanly. Window setup took 41 ms, the longest cycle was 307 ms, and mean Manager CPU was 9.3% of runner capacity. Working set rose from 60.9 to 100.6 MiB. At minute 29 the fixture reported 15,592,640 bytes of telemetry history and a 100.6 MiB working set. History is bounded by both the configured time window (one hour by default) and 7,201 samples per server. [30-minute Linux log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240801685)

The full two-hour Linux ten-fixture run (`f4fedd2`) completed 25,817 cycles with a 41 ms initial window setup, 307 ms longest cycle, 8.8% mean Manager CPU, and clean shutdown:
- Minute 1 (`60 s`): `75.6 MiB` working set, `542,080` telemetry history bytes (`218` cycles)
- Minute 30 (`1,800 s`): `101.3 MiB` working set, `16,130,240` telemetry history bytes (`6,460` cycles — sample cap of `7,201 × 10 × 224` bytes reached)
- Minute 60 (`3,600 s`): `101.5 MiB` working set, `16,130,240` telemetry history bytes (`12,933` cycles)
- Minute 90 (`5,400 s`): `101.5 MiB` working set, `16,130,240` telemetry history bytes (`19,379` cycles)
- Minute 119 (`7,140 s`) / end: `101.7 MiB` working set, `16,130,240` telemetry history bytes (`25,817` total cycles; `+0.4 MiB` total change across the remaining 90 minutes). [2-hour Linux baseline log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49246480127)

An instrumented two-hour Linux ten-fixture run (`da54dca`) explicitly logged per-server sample count, history span, console bytes, and `/proc/self/smaps_rollup` anonymous resident memory (`25,749` total cycles, `41 ms` startup, `307 ms` longest cycle, `8.8%` CPU, zero drops):
- Minute 1 (`60 s`): `75.8 MiB` working set (`37.0 MiB` anonymous resident), `539,840` history bytes (`241` samples, `60,001 ms`), `41,936` console bytes
- Minute 30 (`1,800 s`): `101.4 MiB` working set (`62.7 MiB` anonymous resident), `16,130,240` history bytes (`7,201` samples cap reached, `1,799,999 ms`), `386,552` console bytes
- Minute 60 (`3,600 s`): `101.8 MiB` working set (`63.0 MiB` anonymous resident), `16,130,240` history bytes (`7,201` samples, `1,800,001 ms`), `743,120` console bytes
- Minute 90 (`5,400 s`): `101.8 MiB` working set (`63.1 MiB` anonymous resident), `16,130,240` history bytes (`7,201` samples, `1,800,000 ms`), `1,099,024` console bytes
- Minute 119 (`7,140 s`) / end: `101.9 MiB` working set (`63.1 MiB` anonymous resident, `+0.0 MiB` from minute 90 and `+0.1 MiB` from minute 60), `16,130,240` history bytes (`7,201` samples, `1,800,000 ms`), `1,442,624` console bytes across 10 servers. [2-hour instrumented Linux log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248736650)

## Paired Windows console benchmark

The same hosted runner executed the published v1.0.1 portable build and the v1.1.0 development build in stable, development, development, stable order. Each used the same fixture binary and monitoring workload. Both builds processed the paced 10,000-entry stream and the 65,000-entry burst. All four runs reported zero disk drops before the deliberate failure check.

| Build and run | Burst | Peak resident memory during burst | Longest event gap during burst | Search | JSON export of 50,000 entries |
| --- | ---: | ---: | ---: | ---: | ---: |
| v1.0.1 A | 851 ms | 77.3 MiB | 25 ms | 211 ms | 3,973 ms |
| Development A | 780 ms | 77.2 MiB | 22 ms | 206 ms | 1,307 ms |
| Development B | 788 ms | 76.0 MiB | 20 ms | 207 ms | 981 ms |
| v1.0.1 B | 796 ms | 76.7 MiB | 24 ms | 214 ms | 1,306 ms |

The 2,667 ms difference between stable export runs shows why this test does not establish a general export speedup. The comparison covers one offscreen runner and an identical synthetic console workload. [Paired benchmark log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241172063)

A follow-up paired Windows comparison (`5ed89b3`) ran both the console workload and a 3-server offscreen UI stress fixture in `stable-A`, `current-A`, `current-B`, `stable-B` order. On attempt 1, all four UI fixtures passed (47–48 ms setup, 8.0–8.2% host CPU, 50.6–50.8 MiB final working set, 129–157 ms longest cycle on v1.0.1 vs 48 ms setup, 11.5–12.2% CPU, 53.3–53.4 MiB, 139–221 ms on development), while `stable-A` console failed the disk rotation/drop assertion after a 659 ms burst (vs 653 ms on `stable-B`, 662 and 646 ms with zero drops on development). On attempt 2, all four console and UI stress runs passed:

| Build and run | Burst (65,000) | JSON export (50,000) | UI startup | UI longest cycle | UI working set | UI CPU |
| --- | ---: | ---: | ---: | ---: | --- | ---: |
| v1.0.1 A | 825 ms | 1,064 ms | 61 ms | 149 ms | 42.3 to 51.5 MiB | 11.5% |
| Development A | 843 ms | 1,074 ms | 63 ms | 171 ms | 43.3 to 54.0 MiB | 15.6% |
| Development B | 832 ms | 1,007 ms | 64 ms | 163 ms | 43.6 to 53.4 MiB | 15.5% |
| v1.0.1 B | 830 ms | 1,007 ms | 58 ms | 153 ms | 42.3 to 50.4 MiB | 11.8% |

Console burst throughput (77,106–78,788 rows/s, zero disk drops) and JSON export times are essentially equal between v1.0.1 and v1.1.0. On the short 3-server UI stress fixture, development used higher CPU (15.5–15.6% vs 11.5–11.8%) and slightly higher working set (53.4–54.0 vs 50.4–51.5 MiB), consistent with changing the default sampling interval for new configurations from 1,000 ms (`Qt::CoarseTimer`) to 250 ms (`Qt::PreciseTimer`) and compositing translucent outgoing frames to eliminate light-grey page-transition flashes. Do not extrapolate this short synthetic stress test into an across-the-board speedup claim. [Paired benchmark rerun](https://github.com/BuilderH7X/endstone-manager/actions/runs/49249182314)

After targeted optimizations in `f3f7d82` (`Theme::apply` palette/stylesheet dirty guards, `Sidebar` `NavigationButton` icon/text dirty checks, and `MonitoringService` sample move / lazy alert label evaluation), a matched Windows comparison ran console workloads plus both default-interval (`1,000 ms` v1.0.1 vs `250 ms` v1.1.0) and matched `1,000 ms` 3-server UI stress fixtures:

| Workload and build | Burst / Cycles | Startup / Search | Peak / Working set | Longest gap / cycle | Export / UI CPU |
| --- | ---: | ---: | --- | ---: | ---: |
| Console v1.0.1 (A / B) | 559 / 554 ms | 201 / 200 ms | 77.0 / 77.5 MiB peak | 23 / 29 ms | 665 / 1,002 ms |
| Console v1.1.0 (A / B) | 549 / 632 ms | 211 / 208 ms | 76.2 / 76.5 MiB peak | 21 / 28 ms | 682 / 916 ms |
| UI default v1.0.1 (`1,000 ms`) | 20 / 21 cycles | 46 / 41 ms | 42.2→52.0 / 42.1→51.4 MiB | 130 / 128 ms | 9.0% / 7.8% |
| UI default v1.1.0 (`250 ms`) | 22 / 22 cycles | 59 / 77 ms | 43.0→53.3 / 43.1→53.6 MiB | 147 / 136 ms | 6.8% / 7.4% |
| UI matched v1.0.1 (`1,000 ms`) | 21 / 20 cycles | 40 / 40 ms | 42.4→51.1 / 42.4→50.7 MiB | 126 / 152 ms | 7.6% / 8.4% |
| UI matched v1.1.0 (`1,000 ms`) | 25 / 25 cycles | 44 / 45 ms | 43.1→53.7 / 43.0→53.4 MiB | 119 / 116 ms | 7.7% / 8.0% |

Zero disk drops occurred across all four console runs. With the `f3f7d82` optimizations, v1.1.0 matched v1.0.1 UI CPU at `1,000 ms` (`7.7–8.0%` vs `7.6–8.4%`) and also ran cleanly at its `250 ms` default (`6.8–7.4%`), confirming the `250 ms` default overhead is acceptable. [Matched paired benchmark](https://github.com/BuilderH7X/endstone-manager/actions/runs/49257134239)

## Real 15-minute and 30-minute Endstone soaks

Manager sent a console `list` command every 15 seconds to the same idle Endstone session and checked that process telemetry continued without sample drops. Linux completed all 60 intervals in 15 minutes. The reported server working set went from 631.0 to 632.0 MiB and Manager from 63.4 to 63.6 MiB. [Linux 15-minute log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240791362)

The 15-minute Windows companion run reported 20.00 TPS at all 15 one-minute readings and MSPT ranged from 0.129 to 0.224. Server private commit went from 418.1 to 418.8 MiB, while the resident working set fell from 437.3 to 52.6 MiB. Manager working set went from 54.2 to 16.4 MiB. These runs used an idle world with zero connected players. [Windows 15-minute log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240796577)

Extended 30-minute real idle Endstone soaks at commit `f4fedd2` also passed on both platforms:
- **Linux 30-minute soak:** Server working set stayed steady from 622.3 to 623.5 MiB and Manager from 45.1 to 47.3 MiB, at 0.0–1.0% CPU (gameplay readings unavailable on Linux). [Linux 30-minute log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245690134)
- **Windows 30-minute soak:** Companion reported 20.00 TPS at every minute reading with 0.055–0.440 MSPT, server private commit 415.3 to 417.2 MiB (working set 434.9 to 52.7 MiB), Manager 30.7 to 16.4 MiB, and 0.0% CPU share, followed by post-restore recovery at 20.00 TPS and 0.461 MSPT. [Windows 30-minute log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245685058)

Both two-hour Linux UI stability runs (`49246480127` baseline and `49248736650` instrumented) completed cleanly and confirmed flat memory retention after sample capacity (`7,201` samples per server, `16,130,240` history bytes) was reached.

## Connected-player, source adapter, and foreign-DLL checks

- **Connected-player acceptance (`2a97a7a`):** Using the SHA-256-verified Windows portable and companion candidate packages ([build 49248971554](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248971554)) on Windows Endstone 0.11.17 / Bedrock 1.26.70.3, an authenticated local Bedrock client completed two consecutive join and disconnect cycles against a disposable allowlisted server. Manager verified live `0 → 1 → 0` player counts, stable player identity, authenticated companion direct-message responses on both joins, temporary allowlist cleanup, and clean server shutdown (exit code 0).
- **Foreign native DLL rejection (`3e13c99`):** Using the Windows portable artifact from [build 49250018165](https://github.com/BuilderH7X/endstone-manager/actions/runs/49250018165) (`b4e2240`), `EndstoneManager.exe --content-test` rejected genuine Windows x64 `LeviAntiCheat.dll` (`8a3ca82338bfe6864f75ca43847a085a6600a94f217ce455a11a2a2c2c9836bc`) and `LeviLamina.dll` (`d43e65b2d8a5b116cbc73a538ac10f4969fd3a208a32a02dbcba5aa9cab50c1e`) before writing any plugin files or loading the binaries into Endstone (both exited 0).
- **Opt-in C++ source adapter (`99573e3`):** A Windows CI rerun verified `ManagerSourceFixture v0.1.0` load, enable, disable, and reload cycles alongside `ManagerBridge v0.6.0` and `Phase6Python v1.0.0` on real Endstone 0.11.17. [Source adapter rerun](https://github.com/BuilderH7X/endstone-manager/actions/runs/49248602807)

## First v1.1.0 candidate

The initial candidate built a Windows x64 installer, Windows portable ZIP, Linux x86-64 archive and Windows Endstone companion. After downloading the artifacts, every file matched the candidate checksum manifest. A separately extracted Windows portable copy also passed its release, translation and companion protocol checks with the development Qt path cleared. The Windows portable executable reported version 1.1.0 and was unsigned. This artifact corresponds to commit `541a51e`. [Initial candidate build](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233883230)

The updated candidate at `f4fedd2` passed Windows installer and Linux portable package verification. All five downloaded files independently matched the candidate SHA-256 manifest. The same source commit passed standalone Windows and Linux CI. [Candidate artifacts](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245630095) · [Windows CI](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245560551) · [Linux CI](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245560540)

The checksum-verified Windows portable candidate passed the theme and transition tests on the native Windows Qt backend at scale factors 1, 1.25, and 2. The Windows audio backend reported completed playback for the click, online, offline, and warning clips in 405, 747, 547, and 305 ms respectively. These timings include media preparation. The fixture checked playback completion and widget pixels programmatically.

## Additional release checks

- The Windows installer upgraded the pinned public v1.0.1 installation to v1.1.0 and preserved the external server fixture through setup and uninstall. [Upgrade test](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240650189)
- The shared download queue passed the pause/resume and SHA-256 verification against a published archive on both platforms. Windows also imported a real Bedrock world, verified the original archive digest and activated and reopened the imported copy. [Linux run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241380113) · [Windows run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241384723)

- Windows disposable tests verified the pinned LeviLamina runtime and individual native load and shutdown of LeviOptimize and LeviAntiCheat. [Native setup review and runtime evidence](surprise-levilamina-validation.md)

