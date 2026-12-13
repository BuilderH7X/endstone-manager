# Upgrading a server to Endstone 0.11.17

Quick Setup selects Endstone 0.11.17 with Bedrock 26.70. The Windows companion in Manager 1.0.1 targets that pair. Check the actual versions in the console after startup. Keep the original launcher environment and server directory until the staged copy passes validation.

1. Record the current Endstone and Bedrock startup versions, active world and native plugin versions. Check each native plugin's support for the target pair.
2. Stop the server and wait for shutdown to finish. Create and verify a stopped-server backup. Keep a separate copy of the server directory, launcher configuration and the previous runtime.
3. Install the recommended version in a fresh directory with Quick Setup. On Linux, choose a full server path without spaces. Use the official upstream package. Review Endstone startup metadata and the Bedrock build. For manual verification, compare the official release hashes in the Optimizer runtime pin record.
4. Copy the backed-up world, authorized add-ons and compatible plugins into the staging directory. Use separate ports and an isolated allowlist during validation. Review server.properties and migrate Endstone configuration as described below.
5. Start the staging copy. Wait for **Server started.** in the console and check the world name, add-on output and telemetry. For the companion on Windows, install the verified DLL packaged with Manager 1.0.1 and check that live TPS and MSPT arrive. If the staging directory contains the older companion DLL, move that DLL into the retained backup outside the plugins directory before installing the new one.
6. When validation succeeds, update your operational configuration to use the tested installation. For rollback, stop the upgraded server, select the retained original runtime and restore the verified pre-upgrade backup into a separate directory.

## Review endstone.toml

Make edits in the staging directory. Keep an unmodified copy of your original configuration. Remove obsolete `network.ipv6` and `network.stun-servers` entries from the reviewed copy and retain unrelated keys and comments. Those keys can also appear as `ipv6` and `stun-servers` under a `[network]` table. Review the configuration against the new runtime before launch.

Leave Endgate disabled unless you have deliberately chosen a proxy setup. Preserve the upstream packet limiter and connection throttle defaults when migrating existing installations without custom policies. Check Bedrock's network properties separately.

If startup reports a TOML parse error, open the live console for the parser's line and column. Correct the staged copy and launch it again before using it with your live world. The runtime may print its console prompt before world readiness. Use the ready status to confirm startup. Issue a graceful stop through Manager and wait for the world save to complete. The Endstone-owned restart stays inside the same launcher and the Windows companion reconnects after startup.

[Endstone release](https://github.com/EndstoneMC/endstone/releases/tag/v0.11.17) · [Bedrock 26.70 changelog](https://www.minecraft.net/it-it/article/minecraft--bedrock-edition-26-70-changelog) · [Optimizer compatibility](https://github.com/BuilderH7X/endstone-optimizer/blob/main/docs/compatibility.md)

## Optional Optimizer

Manager v1.0.1 Quick Setup offers Endstone Optimizer 0.9.0. The development branch uses the public stable Optimizer 1.0.0 archives for the same verified runtime and continues to read v0.9.0 advisor exports. [Public Optimizer release](https://github.com/BuilderH7X/endstone-optimizer/releases/tag/v1.0.0)

Quick Setup offers a platform-specific package. The option verifies the archive's SHA-256 and installs the validated native plugin for the selected platform. Start the server and use `/eo advisor export`, then open **Performance → Optimizer status** to review the saved report and compatible tuning proposals. This is monitoring and advice. The supported configuration reports zero active engine modules and zero Optimizer engine workers. Manager's own monitoring works independently.
