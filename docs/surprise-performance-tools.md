# Surprise Update performance tools

Open **Server Performance → Optimization Center**. Select a managed server to see process readings and an available Endstone Optimizer advisor export. For real Endstone 0.11.17 and Bedrock 1.26.70.3, export a report from the running server. Review proposed properties and back up the world before saving changes offline. Manager checks the original property values before applying the reviewed plan. The config transaction retains a rollback copy.

## Add-on Performance Advisor

Select an authorized loose pack folder. To include live evidence from a previous capture, select the optional local Optimizer profiler report. The Toolkit associates profile rows by pack UUID. Review static findings independently of measured evidence and check equivalent behavior in an isolated world. The Toolkit comes from the published Optimizer v1.0.0 archive and Manager verifies its SHA-256 before launch.

Ubuntu 24.04 requires the optional LLVM runtime packages `libc++1-18` and `libc++abi1-18` for this Toolkit. Keep the system packages and Manager runtime separate. [Linux Toolkit runtime test](https://github.com/BuilderH7X/endstone-manager/actions/runs/49232095018)

## Pack optimization on Windows

1. Select **Optimize loose packs** and choose a directory containing one or more loose pack folders.
2. Choose the verified Windows Bedrock Dedicated Server 1.26.70.3 executable. The Toolkit checks the exact executable hash.
3. Enter a new workspace name and review the confirmation. The result shows file counts and sizes for the source and output.
4. Review the files under `output` and the SHA-256 inventory in `result.json`. Test the copies in an isolated world before installing.

BRARCHIVE requires Bedrock clients 1.26.40 or newer. The Windows test validates archive output and compares source hashes. Connected-client archive delivery remains a separate release check. [Official pack optimization guide](https://learn.microsoft.com/en-us/minecraft/creator/documents/bedrockserver/pack-optimization?view=minecraft-bedrock-stable) · [Windows archive verification](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230350854)

## World preparation

Save the experimental plan while the server is offline. The active world name comes from server properties and the seed must match the world. Configure the origin in chunk coordinates and set bounds for CPU, MSPT, disk headroom and target count. Start the server during a maintenance window with a verified offline backup and no players. Use **World preparation controls** to review status and explicitly confirm starting or resuming.

Optimizer observes when the selected Overworld targets are loaded. This observation leaves durable generation unverified. Consult the Optimizer recovery instructions if the server stopped unexpectedly. [Optimizer world preparation and recovery](https://github.com/BuilderH7X/endstone-optimizer/blob/v1.0.0/docs/world-pregeneration.md) · [Manager Linux status test](https://github.com/BuilderH7X/endstone-manager/actions/runs/49231201369)

## Report comparison

Select baseline and current advisor JSON exports from equivalent isolated workloads. Manager shows which recorded conditions differ. For matching metadata, review the available sampled MSPT, working set, private commit and callback time. Use the same runtime, world, pack versions and workload when looking for a performance change. [Hosted comparison test](https://github.com/BuilderH7X/endstone-manager/actions/runs/49230748210)

