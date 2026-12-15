#include "services/UpdateRegistry.hpp"
#include "content/BedrockPacks.hpp"
#include "content/Plugins.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/OptimizerIntegration.hpp"
#include "services/ServerInstaller.hpp"

#include <QCoreApplication>
#include <QVersionNumber>

namespace {
QString trU(const char *msg)
{
    return QCoreApplication::translate("UpdateCenter", msg);
}

bool versionNewer(const QString &installed, const QString &candidate)
{
    if (installed.isEmpty() || candidate.isEmpty()) return false;
    const auto a = QVersionNumber::fromString(installed);
    const auto b = QVersionNumber::fromString(candidate);
    return !a.isNull() && !b.isNull() && QVersionNumber::compare(a, b) < 0;
}
} // namespace

QString updateCategoryLabel(UpdateCategory category)
{
    switch (category) {
    case UpdateCategory::EndstoneManager: return trU("Endstone Manager");
    case UpdateCategory::EndstoneRuntime: return trU("Endstone Runtime");
    case UpdateCategory::LeviLaminaRuntime: return trU("LeviLamina Runtime");
    case UpdateCategory::BedrockServer: return trU("Bedrock Server");
    case UpdateCategory::CompanionPackage: return trU("Companion Bridge");
    case UpdateCategory::EndstoneOptimizer: return trU("Endstone Optimizer");
    case UpdateCategory::LipMod: return trU("Lip Mod");
    case UpdateCategory::Plugin: return trU("Plugin");
    case UpdateCategory::MarketplaceAddon: return trU("Marketplace Add-on");
    }
    return {};
}

QList<UpdateEntry> inspectServerUpdates(
    const ServerDefinition &server,
    const QList<LipInstalledPackage> &lipPackages,
    const QString &remoteManagerVersion)
{
    QList<UpdateEntry> out;
    const auto managerInstalled = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral(ENDSTONE_VERSION) : QCoreApplication::applicationVersion();
    const auto recommended = ServerInstaller::recommendedRelease();

    // 1. Endstone Manager application
    {
        UpdateEntry e;
        e.category = UpdateCategory::EndstoneManager;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("Endstone Manager");
        e.installedVersion = managerInstalled;
        e.availableVersion = remoteManagerVersion.isEmpty() ? managerInstalled : remoteManagerVersion;
        e.updateAvailable = versionNewer(e.installedVersion, e.availableVersion);
        e.compatibility = trU("Apache-2.0 native Qt 6 release");
        e.changelogSummary = e.updateAvailable
            ? trU("Newer verified GitHub release available; inspect release notes before updating.")
            : trU("Check online GitHub Releases for newer packages.");
        e.checksumAvailable = true;
        e.restartRequired = true;
        out.append(e);
    }

    // 2. Bedrock Dedicated Server
    {
        UpdateEntry e;
        e.category = UpdateCategory::BedrockServer;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("Bedrock Dedicated Server");
        e.installedVersion = server.minecraft.isEmpty() ? trU("Unknown") : server.minecraft;
        e.availableVersion = !server.leviLamina.isEmpty() ? QStringLiteral("1.26.60.6") : recommended.minecraft;
        e.updateAvailable = !server.minecraft.isEmpty() && versionNewer(server.minecraft, e.availableVersion);
        e.compatibility = !server.leviLamina.isEmpty()
            ? trU("Pinned to LeviLamina 26.60.14 runtime")
            : trU("Matched to verified Endstone %1").arg(recommended.version);
        e.changelogSummary = trU("Back up worlds before upgrading Bedrock binaries.");
        out.append(e);
    }

    // 3. Loader runtime (Endstone or LeviLamina)
    if (!server.leviLamina.isEmpty()) {
        UpdateEntry e;
        e.category = UpdateCategory::LeviLaminaRuntime;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("LeviLamina");
        e.installedVersion = server.leviLamina;
        e.availableVersion = QStringLiteral("26.60.14");
        e.updateAvailable = versionNewer(e.installedVersion, e.availableVersion);
        e.compatibility = trU("Windows x64 native runtime");
        e.changelogSummary = trU("Review LeviLamina & Lip dependencies before applying updates.");
        e.checksumAvailable = false;
        out.append(e);
    } else {
        UpdateEntry e;
        e.category = UpdateCategory::EndstoneRuntime;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("Endstone");
        e.installedVersion = server.endstone.isEmpty() ? trU("Unavailable") : server.endstone;
        e.availableVersion = recommended.version;
        e.updateAvailable = !server.endstone.isEmpty() && versionNewer(server.endstone, e.availableVersion);
        e.compatibility = trU("Tested with Bedrock %1").arg(recommended.minecraft);
        e.changelogSummary = trU("Reviewed pip/bundle runtime update; stop server first.");
        e.checksumAvailable = true;
        out.append(e);
    }

    // 4. Companion package (Windows & Linux)
    if (server.leviLamina.isEmpty()) {
        const auto comp = inspectCompanion(server);
        const bool compVerified = (comp == CompanionInstallation::Verified);
        UpdateEntry e;
        e.category = UpdateCategory::CompanionPackage;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("Endstone Manager Companion");
        e.installedVersion = compVerified
            ? QStringLiteral("0.7.0 (%1)").arg(QString::fromLatin1(companionSdk))
            : companionInstallationStatus(comp);
        e.availableVersion = QStringLiteral("0.7.0 (%1)").arg(QString::fromLatin1(companionSdk));
        e.updateAvailable = !compVerified;
        e.compatibility = companionInstallationStatus(comp);
        e.changelogSummary = trU("Provides Protocol v1/v2 IPC telemetry, player admin, and command metadata.");
        e.checksumAvailable = true;
        out.append(e);

        // 5. Endstone Optimizer
        UpdateEntry opt;
        opt.category = UpdateCategory::EndstoneOptimizer;
        opt.categoryLabel = updateCategoryLabel(opt.category);
        opt.itemName = QStringLiteral("Endstone Optimizer");
        opt.installedVersion = optimizerBinaryPresent(server) ? trU("Present") : trU("Not installed");
        opt.availableVersion = QStringLiteral("v1.0.0");
        opt.updateAvailable = !optimizerBinaryPresent(server);
        opt.compatibility = optimizerRuntimeSupported(server)
            ? trU("Compatible with Endstone 0.11.17 / BDS 26.70")
            : trU("Requires Endstone 0.11.17 / BDS 26.70");
        opt.changelogSummary = trU("Official companion C++ optimization & telemetry plugin (GitHub SHA-256 verified).");
        opt.checksumAvailable = true;
        out.append(opt);
    }

    // 6. Lip Mods
    for (const auto &lip : lipPackages) {
        UpdateEntry e;
        e.category = UpdateCategory::LipMod;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = lip.spec;
        e.installedVersion = lip.version;
        e.availableVersion = trU("Review via Lip dry-run");
        e.compatibility = lip.lockedCore ? trU("Core protected package") : trU("LeviLamina Lip package");
        e.changelogSummary = trU("Preview upstream Lip changes before updating.");
        out.append(e);
    }

    // 7. Installed Plugins / Mods
    const auto plugins = content::installedPlugins(server, {});
    for (const auto &p : plugins) {
        UpdateEntry e;
        e.category = UpdateCategory::Plugin;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = p.name;
        e.installedVersion = p.version.isEmpty() ? trU("Unknown") : p.version;
        e.availableVersion = p.source.isEmpty() ? trU("Manual check") : trU("Check provider");
        e.compatibility = p.error.isEmpty() ? p.compatibility : p.error;
        e.changelogSummary = p.description.left(120);
        e.dependencies = p.requiresPlugins;
        e.downloadBytes = p.size;
        out.append(e);
    }

    // 8. Marketplace receipts / Add-ons
    if (!server.directory.isEmpty()) {
        const auto receipts = marketplace::loadProvenanceReceipts(server.directory);
        for (const auto &r : receipts) {
            UpdateEntry e;
            e.category = UpdateCategory::MarketplaceAddon;
            e.categoryLabel = updateCategoryLabel(e.category);
            e.itemName = r.title.isEmpty() ? r.manifestUuid : r.title;
            e.installedVersion = r.version.isEmpty() ? trU("Installed") : r.version;
            e.availableVersion = r.providerKey == "github" || r.providerKey == "levimc"
                ? trU("Refresh Marketplace") : trU("Manual provider check");
            e.compatibility = r.providerKey;
            e.changelogSummary = trU("Receipt SHA-256 verified (%1)").arg(QString::fromLatin1(r.installedSha256.left(12)));
            e.checksumAvailable = !r.installedSha256.isEmpty();
            out.append(e);
        }
    }

    return out;
}
