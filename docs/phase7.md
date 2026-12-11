# Phase 7 verification

The Phase 7 dashboard is based on the concept supplied by the project owner. The banner, server overview, six measurements, performance and health panels, recent activity, and console are functional Qt widgets. The dashboard also supports a narrow layout and a collapsed sidebar.

[Dashboard fixture](screenshots/phase7/dashboard.jpg) · [Files fixture](screenshots/phase7/files.jpg) · [Worlds fixture](screenshots/phase7/worlds.jpg)

## Capture the application

Set `ENDSTONE_TEST_SCREENSHOTS` to an existing output directory and run the Windows desktop tests `phase1-smoke` and `phase7-workspace`. They produce offline, no-server, online lifecycle fixture, light theme, compact sidebar, compact layout, Console, Servers, Players, Plugins, Add-ons, Server Performance, Configuration, Worlds, Files, and Settings captures. The fixture's online status comes from the test server process. The fixture supplies no game telemetry.

Run the opt-in `endstone-bridge` test with the same output directory to capture the dashboard with authentic TPS and MSPT from Endstone 0.11.16 and Bedrock 26.65. Keep that capture local if its console shows server-specific information.

## Local Windows measurements

Measured with the same MinGW 13.1, Qt 6.8.3, Ryzen 5 7600X, and 32 GB workstation used in Phase 6. These are individual offscreen runs.

| Measurement | Phase 6 reference | Phase 7 run |
| --- | ---: | ---: |
| Paced console | 1,005 lines/s | 1,005 lines/s |
| Monitored 65,000-line burst | 713 ms | 754 ms |
| Manager CPU time during the burst | 750 ms | 969 ms |
| Peak working set during the burst | 76.2 MiB | 77.2 MiB |
| Five-server graph paint rate | 68.7 paints/s | 70.3 paints/s |
| Five-server graph interval, p95 | 18.86 ms | 17.67 ms |

The 1,800-entry directory listing took 0.48–2.02 seconds on a worker, and decoding and resizing the high-DPI hero image took 12–16 ms. The local artwork bundle occupies about 607 KiB compressed. The benchmark's paint rate measures Qt widget repaints. It does not measure display presentation.

On the real Windows server, the companion reported 20.00 TPS and 0.456 MSPT. During an idle window with the companion, the manager used a 47.4 MiB working set and 0.065% of host CPU capacity. The controlled world snapshot and archive round trip took 139 ms. Bedrock started again on the imported world. The separate Quick Setup integration downloaded portable Python and Endstone, approved the Bedrock download prompt in the fixture, and reached online status with authentication enabled.

## Scope

World discovery verifies the Bedrock save header and LevelDB directory structure. Details identify the active server's configured mode and difficulty when available. World artwork is decorative. File previews and editors are deliberately bounded. The manager preserves the original text until a validated save is committed. The recovery journal retains replaced files and removed worlds.

Only offscreen paint measurements are available here. Presented FPS, live multiplayer interactions, Bedrock client MCWORLD import, and rendered Resource Pack behavior require separate verification.
