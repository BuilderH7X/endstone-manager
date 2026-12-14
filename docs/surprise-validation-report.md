# Surprise Update development validation

## Ten managed fixture processes

The Manager window owned ten isolated synthetic processes. The offscreen fixture repeatedly changed effects settings, changed theme, navigated the Console and Dashboard, switched the selected server, and sent console traffic. The process sampler and disk log writer operated throughout each 15-minute run. CPU is Manager CPU as a share of the full runner. The longest cycle includes the workload pacing delay and Qt event-loop time.

| Runner | Navigation cycles | Initial window setup | Longest cycle | Manager working set at start and end | Mean Manager CPU |
| --- | ---: | ---: | ---: | --- | ---: |
| Linux | 3,090 | 56 ms | 361 ms | 60.8 MiB to 92.2 MiB | 11.4% |
| Windows | 2,899 | 66 ms | 383 ms | 44.2 MiB to 37.0 MiB | 11.2% |

Both runs completed with a graceful fixture shutdown. At minute 14, telemetry history occupied 7,530,880 bytes on Linux and 7,528,640 bytes on Windows. The Linux working set increased during the run. These measurements cover fifteen minutes of synthetic desktop and process activity. [Linux log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233399469) · [Windows log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233403837)

A separate 30-minute Linux run completed 6,416 cycles and shut down cleanly. Window setup took 41 ms, the longest cycle was 307 ms, and mean Manager CPU was 9.3% of runner capacity. Working set rose from 60.9 to 100.6 MiB. At minute 29 the fixture reported 15,592,640 bytes of telemetry history and a 100.6 MiB working set. History is bounded by both the configured time window (one hour by default) and 7,201 samples per server. At the default 250 ms interval the sample cap can take effect after about 30 minutes, depending on actual delivery cadence. A longer run is needed to see whether resident memory levels off after old samples are evicted. [30-minute Linux log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240801685)

## Paired Windows console benchmark

The same hosted runner executed the published v1.0.1 portable build and the v1.1.0 development build in stable, development, development, stable order. Each used the same fixture binary and monitoring workload. Both builds processed the paced 10,000-entry stream and the 65,000-entry burst. All four runs reported zero disk drops before the deliberate failure check.

| Build and run | Burst | Peak resident memory during burst | Longest event gap during burst | Search | JSON export of 50,000 entries |
| --- | ---: | ---: | ---: | ---: | ---: |
| v1.0.1 A | 851 ms | 77.3 MiB | 25 ms | 211 ms | 3,973 ms |
| Development A | 780 ms | 77.2 MiB | 22 ms | 206 ms | 1,307 ms |
| Development B | 788 ms | 76.0 MiB | 20 ms | 207 ms | 981 ms |
| v1.0.1 B | 796 ms | 76.7 MiB | 24 ms | 214 ms | 1,306 ms |

The 2,667 ms difference between stable export runs shows why this test does not establish a general export speedup. The comparison covers one offscreen runner and an identical synthetic console workload. [Paired benchmark log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241172063)

## Real 15-minute Endstone soaks

Manager sent a console `list` command every 15 seconds to the same idle Endstone session and checked that process telemetry continued without sample drops. Linux completed all 60 intervals. The reported server working set went from 631.0 to 632.0 MiB and Manager from 63.4 to 63.6 MiB. [Linux log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240791362)

The Windows companion reported 20.00 TPS at all 15 one-minute readings and MSPT ranged from 0.129 to 0.224. Server private commit went from 418.1 to 418.8 MiB, while the resident working set fell from 437.3 to 52.6 MiB. Manager working set went from 54.2 to 16.4 MiB. These runs used an idle world with zero connected players. [Windows log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240796577)

## First v1.1.0 candidate

The initial candidate built a Windows x64 installer, Windows portable ZIP, Linux x86-64 archive and Windows Endstone companion. After downloading the artifacts, every file matched the candidate checksum manifest. A separately extracted Windows portable copy also passed its release, translation and companion protocol checks with the development Qt path cleared. The Windows portable executable reported version 1.1.0 and was unsigned. This artifact corresponds to commit `541a51e`. [Initial candidate build](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233883230)

The updated candidate at `f4fedd2` passed Windows installer and Linux portable package verification. All five downloaded files independently matched the candidate SHA-256 manifest. The same source commit passed standalone Windows and Linux CI. [Candidate artifacts](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245630095) · [Windows CI](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245560551) · [Linux CI](https://github.com/BuilderH7X/endstone-manager/actions/runs/49245560540)

The checksum-verified Windows portable candidate passed the theme and transition tests on the native Windows Qt backend at scale factors 1, 1.25, and 2. The Windows audio backend reported completed playback for the click, online, offline, and warning clips in 405, 747, 547, and 305 ms respectively. These timings include media preparation. The fixture checked playback completion and widget pixels programmatically.

## Additional release checks

- The Windows installer upgraded the pinned public v1.0.1 installation to v1.1.0 and preserved the external server fixture through setup and uninstall. [Upgrade test](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240650189)
- The shared download queue passed the pause/resume and SHA-256 verification against a published archive on both platforms. Windows also imported a real Bedrock world, verified the original archive digest and activated and reopened the imported copy. [Linux run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241380113) · [Windows run](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241384723)

- Windows disposable tests verified the pinned LeviLamina runtime and individual native load and shutdown of LeviOptimize and LeviAntiCheat. [Native setup review and runtime evidence](surprise-levilamina-validation.md)

