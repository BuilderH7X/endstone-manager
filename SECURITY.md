# Security

Use a supported release from the official repository. Verify its SHA-256 against the published `SHA256SUMS`. A checksum establishes file integrity against that manifest. Publisher identity depends on the source of the release and any applicable signature.

Report suspected security issues privately through the [GitHub security advisory form](https://github.com/BuilderH7X/endstone-manager/security/advisories/new), when available. Keep private diagnostic data and reproduction details out of public issues. Include the application version, platform, affected feature, and a description of the behavior.

The manager runs local server binaries and authorized plugins under your account. Install components from publishers you trust. The update checker reads official GitHub Releases metadata and opens the official release page. Review the package before installing an update.
