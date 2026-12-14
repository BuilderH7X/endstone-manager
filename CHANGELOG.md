# Changelog

## 1.1.0 — The Surprise Update

- Added the Performance Optimization Center with schema-checked Optimizer v1.0.0 advisor report viewing/comparison, CPU topology and backup-backed hardware autotuning, add-on source inspection, Windows BRARCHIVE pack optimization, and experimental Overworld preparation controls.
- Added the Extensions and Import centers, the LeviMC Catalogue with bounded 7-day offline caching (and up to 16 thumbnails), the verified asynchronous HTTPS download queue with HTTP range pause/resume, and the Update Center.
- Added Windows x64 Lip 0.48.0 Quick Setup and managed launches for pinned LeviLamina 26.60.14 (Bedrock 1.26.60.6), while keeping original LeviLamina DLL compatibility on Endstone disabled and keeping the opt-in C++ source adapter experimental.
- Added read-only connection preflight, five confirmed-runtime game-rule controls with session readback, package dependency trees, sanitized F12 diagnostic exports, and twelve navigation languages (including Arabic RTL).
- Set 250 ms as the default telemetry sampling interval for new settings (`1,000 ms` minimum while minimized; existing intervals preserved), improved transition rendering to eliminate light-grey flashes, and verified two-pass authenticated Bedrock player join/quit tracking on Windows.
- Fixed offline backup type selection and verified restoration of a live Endstone database backup (live save holds remain disabled on LeviLamina).

[Verification checklist](docs/surprise-update-checklist.md) · [Validation report](docs/surprise-validation-report.md)

## 1.0.1

- Updated Quick Setup and the bundled Windows companion for Endstone 0.11.17 and Bedrock 26.70.
- Track world readiness separately from runtime initialization. Preserve the owned launcher during its built-in restart and diagnose invalid Endstone TOML.
- Added optional SHA-256 verified Optimizer installation and a read-only view of local advisor reports.
- Documented staged runtime upgrade, backup and rollback. The broader Surprise Update remains on the [backlog](docs/surprise-update-backlog.md).

## 1.0.0

- Original obsidian and emerald branding, Windows installer and portable packages, and a Linux desktop launcher.
- First-launch setup, About, and optional update notifications from official GitHub Releases.
- Release documentation, dependency notices, and a product showcase.

## Earlier development

- **Phase 9** added diagnostics, sound effects, visual effects, and live database backups.
- **Phase 8** added backups, recovery, retention, and scheduled maintenance.
- **Phase 7** introduced the redesigned workspace, original artwork, and native world and file management.
- **Phase 6** added plugin and add-on management and compatibility analysis.
- **Phase 5** added the native Windows companion and player management.
- **Phase 4** introduced resource monitoring and the dashboard.
- **Phase 3** added the native live console and log tools.
- **Phase 2** added server lifecycle management.
- **Phase 1** introduced the native Windows desktop workspace.

See the [commit history](https://github.com/BuilderH7X/endstone-manager/commits/main/) and [previous previews](https://github.com/BuilderH7X/endstone-manager/releases).
