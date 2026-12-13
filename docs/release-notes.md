# Endstone Manager 1.0.1

This compatibility patch updates Quick Setup and the Windows telemetry companion for **Endstone 0.11.17 and Bedrock 26.70**. Manager waits for the world-ready marker, tracks Endstone's built-in restart through the existing launcher, and provides a diagnostic when the server rejects invalid TOML.

- Windows builds include the matching native companion for authenticated local live telemetry.
- The Linux x86-64 package supports desktop and console management on Ubuntu 24.04. Use a server path without spaces with Endstone 0.11.17.
- Quick Setup can optionally install the checksum-verified Endstone Optimizer 0.9.0 plugin. The Performance page can display a locally exported advisor report.
- Existing installations should validate the upgrade in a separate server directory and retain a verified pre-upgrade backup.

Verify your platform asset against `SHA256SUMS`. See the [runtime migration guide](https://github.com/BuilderH7X/endstone-manager/blob/v1.0.1/docs/runtime-upgrade-0.11.17.md) and the [platform matrix](https://github.com/BuilderH7X/endstone-manager/blob/v1.0.1/docs/compatibility.md). The full Surprise Update remains a separate milestone.
