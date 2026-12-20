# Endstone Manager v1.3.1 — Quality of Life Update

v1.3.1 makes workspace navigation clearer, brings application downloads into the native Updates dialog, and adds support for the latest reviewed Endstone and Bedrock pair. [Download v1.3.1](https://github.com/BuilderH7X/endstone-manager/releases/tag/v1.3.1)

- **Clearer navigation.** The sidebar highlight follows the selected destination on startup and when the workspace layout changes. Selection, pointer hover and keyboard focus have distinct visual states. An invalid subsection link leaves the current workspace in place.
- **Native updates.** Open **Settings → Updates** or choose **Check for Updates** in About. Manager selects the package for your installation, shows animated progress with received bytes, speed and estimated time, and verifies SHA-256 before enabling **Install & Restart**. You can cancel a download and start it again. **Manual Download** remains available.
- **Two supported runtime pairs.** Endstone 0.11.18 with Bedrock Dedicated Server 1.26.71.1 has its own Companion. Installations using Endstone 0.11.17 with BDS 1.26.70.3 retain their matching Companion and their existing Optimizer compatibility.

![The native updater downloading a controlled newer-version package](images/v1.3.1/updater-downloading.png)

System-managed Linux installations update through their package manager. Manager downloads retry from the beginning. SHA-256 checks file integrity against the official GitHub release manifest. Builds remain unsigned. Installing an update requires approval and a clean shutdown of running servers.

[Runtime compatibility](v1.3.1-runtime-compatibility.md) · [Updater verification](v1.3.1-updater-verification.md) · [Validation results](v1.3.1-validation.md)
