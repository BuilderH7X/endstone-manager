# LeviLamina Windows setup validation

The first target is LeviLamina 26.60.14 for Windows x64. Its server manifest requires Bedrock package 1.26.60 and runtime data 26.60.6-server.21. Its server archive SHA-256 matched GitHub's asset digest, `9558594fa190cd97bdc064123f936921e3ecedf26fc637b050171e2c3bf15a7a`. The mod manifest reports `LeviLamina.dll` as its preload entry. Lip installs it under `mods/LeviLamina` and the server hook prepares `bedrock_server_mod.exe`. [Release](https://github.com/LiteLDev/LeviLamina/releases/tag/v26.60.14) · [Pinned Lip manifest](https://github.com/LiteLDev/LeviLamina/blob/v26.60.14/lip.toml)

A disposable Windows run with Lip 0.48.0 resolved Mojang Bedrock 1.26.60.6, runtime data 26.60.6-server.21, CrashLogger 1.4.0, levilamina-loc 1.7.0, PeEditor 3.9.3 and PreLoader 1.16.8. The `--dry-run` ended without installing files. The import wizard can now identify the expected local layout and display its manifest version. That file inspection establishes the reported layout and version. An actual install and managed launch remain to be verified. [Lip setup](https://levimc.org/lip/cli/commands/setup.html)

Linux and macOS setups in the upstream guide use Wine to run the Windows server. The first Manager runtime test targets Windows x64. [Upstream installation guide](https://levimc.org/LeviLamina/install/)
