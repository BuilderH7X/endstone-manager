<div align="center">
  <img src="docs/showcase/brand-icon.webp" width="100" height="100" alt="Endstone Manager logo">
  <h1>Endstone Manager</h1>
  <strong>Your server. Your world. Your control.</strong>
  <p>A native desktop manager for Minecraft Bedrock servers powered by Endstone.</p>
  <p><a href="https://github.com/BuilderH7X/endstone-manager/releases">Download</a> · <a href="docs/getting-started.md">Quick Start</a> · <a href="#what-you-can-do">Features</a> · <a href="https://github.com/BuilderH7X/endstone-manager/issues/new/choose">Report a bug</a></p>
</div>

[![Latest release](https://img.shields.io/github/v/release/BuilderH7X/endstone-manager)](https://github.com/BuilderH7X/endstone-manager/releases)
[![Windows CI](https://github.com/BuilderH7X/endstone-manager/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/BuilderH7X/endstone-manager/actions/workflows/windows.yml)
[![Linux CI](https://github.com/BuilderH7X/endstone-manager/actions/workflows/linux.yml/badge.svg?branch=main)](https://github.com/BuilderH7X/endstone-manager/actions/workflows/linux.yml)
[![Downloads](https://img.shields.io/github/downloads/BuilderH7X/endstone-manager/total)](https://github.com/BuilderH7X/endstone-manager/releases)
[![GitHub stars](https://img.shields.io/github/stars/BuilderH7X/endstone-manager)](https://github.com/BuilderH7X/endstone-manager/stargazers)
[![Apache 2.0 source code](https://img.shields.io/badge/source%20license-Apache%202.0-blue)](LICENSE)
![C++20](https://img.shields.io/badge/C%2B%2B-20-0B1117)
![Qt 6](https://img.shields.io/badge/UI-Qt%206-247D43)

![Endstone Manager brand with the actual Bedrock telemetry dashboard](docs/showcase/hero.webp)

## 1.1.0 — The Surprise Update

Endstone Manager v1.1.0 adds a Performance Optimization Center (with optional SHA-256-verified Endstone Optimizer v1.0.0 integration), an Update Center, modular Extensions and Import Centers, LeviMC Catalogue browsing, read-only connection preflight, game-rule controls with readback, dependency review, twelve navigation languages, and reviewed Windows x64 LeviLamina setup alongside Endstone 0.11.17. See the [Surprise Update checklist](docs/surprise-update-checklist.md), [validation report](docs/surprise-validation-report.md), and [compatibility boundaries](docs/surprise-compatibility-evidence.md).

## Download and start

1. Choose a Windows x64 installer, Windows portable ZIP, or Linux x86-64 archive from [Releases](https://github.com/BuilderH7X/endstone-manager/releases).
2. Launch Endstone Manager and choose **Quick Setup** or **Import server** on the Servers page.
3. Start the server and use **Console** to watch for readiness. Configure regular backups on the **Scheduler** page.

[Installation and upgrades](docs/installation.md) · [Platform compatibility](docs/compatibility.md) · [Building from source](docs/building-from-source.md)

## What you can do

| Area | Capabilities |
| --- | --- |
| Servers and console | Create and import servers, manage multiple instances, start and restart, search live output, and export logs |
| Monitoring and players | View CPU and RAM, and pair the supported Windows companion for real TPS, MSPT, player counts and moderation |
| Plugins and worlds | Manage native and Python plugins, inspect add-on compatibility, switch worlds, and browse or edit files |
| Backups and automation | Back up a running world’s database, verify and restore snapshots, schedule work and apply retention policies |
| Interface and diagnostics | Use light or dark themes, reduced motion, original sounds and effects, and the F12 Diagnostics Center |

| Live console | Live database backup |
| --- | --- |
| [![Console fixture](docs/showcase/screenshots/console.webp)](docs/showcase/screenshots/console.webp) | [![Backup progress fixture](docs/showcase/screenshots/backup.webp)](docs/showcase/screenshots/backup.webp) |

The dashboard above shows real Endstone and Bedrock telemetry. The console and backup images use controlled fixtures. [Screenshots and demonstrations](docs/showcase/README.md)

## Compatibility, performance, and privacy

Quick Setup and the Windows companion target Endstone 0.11.17 and Bedrock 26.70. Endstone Manager v1.1.0 integrates the optional Optimizer v1.0.0. See the [runtime upgrade guide](docs/runtime-upgrade-0.11.17.md). Linux supports desktop and console management with a local runtime. See the [compatibility table](docs/compatibility.md) for feature coverage.

The Phase 9 monitored Windows fixture processed a 65,000-entry burst in 736 ms. See the [verification notes](docs/phase10.md#verification) for measurement conditions and release-specific results.

Server data and support archives stay local unless you export or share them. Quick Setup uses upstream downloads and update checks read official GitHub Releases metadata. [Security policy](SECURITY.md) · [Diagnostics and backups](docs/phase9.md)

## Documentation and community

- [Getting started](docs/getting-started.md) · [Worlds and file management](docs/phase7.md) · [Backups and schedules](docs/phase8.md)
- [Support](SUPPORT.md) · [Contributing](CONTRIBUTING.md) · [Code of conduct](CODE_OF_CONDUCT.md)
- [Changelog](CHANGELOG.md) · [Development history](docs/development-history.md)

Future work includes a Linux companion, a native LeviLamina telemetry companion, additional Endstone versions, more backup destinations, and future in-repo C++20 LeviLamina compatibility bridge development once common-runtime ABI compatibility is established.

Maintained by BuilderH7X and contributors. [Apache 2.0 source license](LICENSE) · [Third-party notices](THIRD-PARTY-NOTICES.txt) · [Brand and asset terms](BRANDING.md)
