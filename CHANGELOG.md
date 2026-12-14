# Changelog

## 1.1.0 development

- Added the Optimization Center with saved advisor comparison, add-on inspection and Windows pack archive processing.
- Added the Extensions and Import centers, the LeviMC Catalogue, the verified content download queue and an Update Center.
- Added connection preflight, game-rule editing with server readback, package dependency review and twelve navigation languages.
- Set 250 ms as the default for new telemetry settings. Existing intervals carry forward.
- Fixed offline backup type selection and verified restoration of a live Endstone database backup.
- Added an experimental Overworld preparation interface. Original LeviLamina mod binary compatibility remains unverified.

[Development and verification checklist](docs/surprise-update-checklist.md)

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
