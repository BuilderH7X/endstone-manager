# Endstone Manager v1.3.0 — The Experience Update

## ✨ Major Highlights

Manage Minecraft Bedrock servers with a redesigned dashboard, clearer performance views, a native Updates hub, and a faster Content workspace.

![Endstone Manager dashboard with a running server](https://builderh7x.github.io/endstone-manager/assets/experience-dashboard.png)

## 🎨 Redesigned Interface

The Dashboard includes a first-run welcome screen, quick actions, server health, and a collapsible live console. Pin favorite servers and customize the active dashboard. Dark and light themes include preset accents and a custom color picker. Windows desktop validation covered five scale factors from 100% to 200%, plus Arabic right-to-left layout.

## 🔤 Typography & Custom Fonts

Choose from six bundled font families or import a local TTF, OTF, TTC, or OTC font. Preview app and console fonts in Settings. Bundled fonts load on demand.

## 🎬 Animations & Visual Effects

Choose Off, Reduced, Balanced, or Ultra, adjust motion speed, and respect the system reduced-motion setting. Navigation, dialog, and control animations can respond to a new action while a transition is in progress.

## 📊 Dashboard & Performance

Performance Overview separates Manager and server CPU and memory and keeps historical graphs and advanced diagnostics within reach. Active server telemetry retains its 250 ms cadence.

![Endstone Manager Performance Overview](https://builderh7x.github.io/endstone-manager/assets/experience-performance.png)

## 🛒 Marketplace & Extensions

Browse MCPEDL from Manager, inspect CurseForge Bedrock releases, and use PlayFab Catalog V2 with authorized credentials. The rebuilt Extensions workspace exposes controls and diagnostic details for bundled extensions.

## 📦 Add-on Management

Review Bedrock add-on compatibility separately from native plugin compatibility. An isolated BDS 1.26.70.3 test processed 20 packages, recorded 12 successful package activations, and confirmed seven behavior packs in the runtime pack stack. The test verified clean shutdown and rollback.

## 🔄 Complete Updates System

Settings → Updates brings together version checks, update review, Release History, and What's New. Supported Manager packages use checksum-verified update downloads. Paired runtime updates include backup and rollback workflows.

## 🖥️ Server Management

Configuration makes Save & Apply, Save & Restart, and Discard explicit and preserves unknown properties. The Windows setup wizard can review and apply a firewall rule scoped to the selected server executable and UDP ports.

## ⚡ Performance Improvements

In the matched Windows 11 desktop tests, Manager's working set fell from 118.1 MiB in the Stage 6 candidate to 93.8 and 83.5 MiB in the two Stage 6.1 trials (20.6–29.3%). In the matched steady idle trial, Manager CPU fell from 1.56% of one logical core in v1.2.0 to 0.39% in v1.3.0. These figures measure Manager desktop resource usage. [Benchmark method and results](https://github.com/BuilderH7X/endstone-manager/blob/main/docs/v1.3.0-benchmarks.md)

## 🐛 Bug Fixes

Fixed transient windows during navigation, improved light-theme sidebar contrast, moved repeated Content inventory scans off the UI thread, and corrected false incompatibility badges for Bedrock packs.

## 🔒 Security & Reliability

Update packages are checked against SHA256SUMS. Package review guards against traversal, update notes are sanitized before display, and diagnostic exports redact provider credentials.

## ⚠️ Known Limitations

- Some Marketplace provider labels clip at 1280 × 820.
- Script API execution remains unverified in the tested pack corpus. The test confirmed pack stack registration.
- CurseForge and PlayFab require authorized credentials.
- Original LeviLamina DLLs cannot run on Endstone. Live LeviLamina database save holds remain disabled.
- The packaged Endstone companion requires Endstone 0.11.17 and Minecraft 26.70.
- Use the system package manager for Linux system-managed installations.

## 📥 Downloads & Installation

Choose the Windows x64 installer, Windows x64 portable ZIP, or Linux x86-64 portable tarball from the release assets. Windows and Linux Endstone companions are separate downloads. Verify your download against `SHA256SUMS` and stop managed servers before an upgrade. [Installation guide](https://github.com/BuilderH7X/endstone-manager/blob/main/docs/installation.md)

## 🔗 Full Changelog

[Read the full changelog](https://github.com/BuilderH7X/endstone-manager/blob/main/CHANGELOG.md) · [Stage 6.1 verification](https://github.com/BuilderH7X/endstone-manager/blob/main/docs/v1.3.0-stage6.1-final-polish.md)
