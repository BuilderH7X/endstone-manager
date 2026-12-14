# Surprise Update development validation

## Ten managed fixture processes

The Manager window owned ten isolated synthetic processes. The offscreen fixture repeatedly changed effects settings, changed theme, navigated the Console and Dashboard, switched the selected server, and sent console traffic. The process sampler and disk log writer operated throughout each 15-minute run. CPU is Manager CPU as a share of the full runner. The longest cycle includes the workload pacing delay and Qt event-loop time.

| Runner | Navigation cycles | Initial window setup | Longest cycle | Manager working set at start and end | Mean Manager CPU |
| --- | ---: | ---: | ---: | --- | ---: |
| Linux | 3,090 | 56 ms | 361 ms | 60.8 MiB to 92.2 MiB | 11.4% |
| Windows | 2,899 | 66 ms | 383 ms | 44.2 MiB to 37.0 MiB | 11.2% |

Both runs completed with a graceful fixture shutdown. At minute 14, telemetry history occupied 7,530,880 bytes on Linux and 7,528,640 bytes on Windows. The Linux working set increased during the run. These measurements cover fifteen minutes of synthetic desktop and process activity. [Linux log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233399469) · [Windows log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233403837)

## Paired Windows console benchmark

The same hosted runner executed the published v1.0.1 portable build and the v1.1.0 development build in stable, development, development, stable order. Each used the same fixture binary and monitoring workload. Both builds processed the paced 10,000-entry stream and the 65,000-entry burst. All four runs reported zero disk drops before the deliberate failure check.

| Build and run | Burst | Peak resident memory during burst | Longest event gap during burst | Search | JSON export of 50,000 entries |
| --- | ---: | ---: | ---: | ---: | ---: |
| v1.0.1 A | 851 ms | 77.3 MiB | 25 ms | 211 ms | 3,973 ms |
| Development A | 780 ms | 77.2 MiB | 22 ms | 206 ms | 1,307 ms |
| Development B | 788 ms | 76.0 MiB | 20 ms | 207 ms | 981 ms |
| v1.0.1 B | 796 ms | 76.7 MiB | 24 ms | 214 ms | 1,306 ms |

The 2,667 ms difference between stable export runs shows why this test does not establish a general export speedup. The comparison covers one offscreen runner and an identical synthetic console workload. [Paired benchmark log](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241172063)

## First v1.1.0 candidate

The initial candidate built a Windows x64 installer, Windows portable ZIP, Linux x86-64 archive and Windows Endstone companion. After downloading the artifacts, every file matched the candidate checksum manifest. A separately extracted Windows portable copy also passed its release, translation and companion protocol checks with the development Qt path cleared. The Windows portable executable reported version 1.1.0 and was unsigned. This artifact corresponds to commit `541a51e`. [Initial candidate build](https://github.com/BuilderH7X/endstone-manager/actions/runs/49233883230)

## Additional release checks

- The Windows installer upgraded the pinned public v1.0.1 installation to v1.1.0 and preserved the external server fixture through setup and uninstall. [Upgrade test](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240650189)
- [Disposable native Windows LeviLamina setup and launch](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241047584)
- [Paired console workload on the same Windows runner](https://github.com/BuilderH7X/endstone-manager/actions/runs/49241172063)
- [Real Endstone soak on Linux](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240791362)
- [Real Endstone and companion soak on Windows](https://github.com/BuilderH7X/endstone-manager/actions/runs/49240796577)

