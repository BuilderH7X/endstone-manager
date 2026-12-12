# Phase 10 release verification

Endstone Manager 1.0.0 continues the native C++20 desktop and separate clang-cl Windows companion. The release workflow builds Windows Setup, Windows portable ZIP, Linux x86-64 tarball and the Windows companion ZIP. It verifies checksums before creating a GitHub draft for owner review.

## Verification

| Check | Result |
| --- | --- |
| Phase 9 baseline | Commit `e0a7b6ab969f45e062cffaefe302e7837fe30501`. 14 offline cases and 4 real integration cases passed. |
| Phase 10 Windows development build | 16 offline tests passed on the Qt 6.8.3 MinGW development kit, including ownership cleanup when the manager exits during a held save. |
| Real Windows integration | Four tests passed with Endstone 0.11.16 and Bedrock 26.65. The real bridge reported 20.00 TPS and 0.355 MSPT. |
| Live backup and restore | Bedrock confirmed and released its save hold in 2,983 ms. Three gameplay samples recorded a minimum of 20.00 TPS and a peak of 0.402 MSPT. Bedrock reopened the restored LevelDB and returned to 20.00 TPS. |
| Packaged Windows and Linux | The GitHub Actions build logs are the record for the Qt 6.12.1 release build, package smoke tests and hosted installer cycle. Independent clean-machine verification remains required before publication. |

On the same Windows workstation and Qt 6.8.3 development runtime, the median time from process launch to a visible window that responded to a Windows message was 244 ms for Phase 5, 1,098 ms for Phase 9 and 236 ms for Phase 10. Each median uses six warm launches after one excluded warm-up. Phase 10 shows the dashboard directly and discovers audio devices in a worker. Four bundled effects completed playback on the local audio device.

On the same Windows development runtime and 65,000-entry monitored console fixture, Phase 9 processed the burst in 736 ms with 77.4 MiB peak working set. The Phase 10 startup candidate took 757 ms and 78.2 MiB. The paced results were 1,003 and 1,005 rows per second, respectively. These are fixture measurements on one machine.

## Dependency and security review

Original source uses Apache 2.0 under BuilderH7X and the respective contributors where they hold rights. The package installs the full license, project and upstream notices, and the separate brand terms. Qt components are dynamically linked and replaceable. See the [notices](../THIRD-PARTY-NOTICES.txt), [redistribution and corresponding source](redistribution.md) and [brand terms](../BRANDING.md).

Official packaging targets Qt 6.12.1. The Phase 9 runtime predates published fixes in Qt SVG and Qt Network. The automated update checker bounds response size and checks tags, uses HTTPS, and opens the official GitHub release page. Application packages can be checked against the release's SHA-256 manifest. The manager's Windows job and Linux process-group supervisor remove owned server processes on abrupt manager exit, including during a save hold. Abrupt termination is a recovery fallback, and normal backup completion uses Bedrock's `save resume` before compression.

Linux has no companion build. The Windows bridge supports the exact Endstone and Bedrock versions above. Packages may be unsigned. See [compatibility](compatibility.md) and the [release notes](release-notes.md).
