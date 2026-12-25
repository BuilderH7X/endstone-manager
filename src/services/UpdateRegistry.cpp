#include "services/UpdateRegistry.hpp"
#include "content/BedrockPacks.hpp"
#include "content/Plugins.hpp"
#include "content/ContentProvenance.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/ExtensionRegistry.hpp"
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
    case UpdateCategory::BundledExtension: return trU("Bundled Extension");
    }
    return {};
}

QString updateStatusLabel(UpdateStatus status)
{
    switch (status) {
    case UpdateStatus::Checking: return trU("Checking");
    case UpdateStatus::UpToDate: return trU("Up to date");
    case UpdateStatus::UpdateAvailable: return trU("Update available");
    case UpdateStatus::Downloading: return trU("Downloading");
    case UpdateStatus::Verifying: return trU("Verifying");
    case UpdateStatus::ReadyToInstall: return trU("Ready to install");
    case UpdateStatus::Installing: return trU("Installing");
    case UpdateStatus::RestartRequired: return trU("Restart required");
    case UpdateStatus::IncompatibleUpdate: return trU("Incompatible update");
    case UpdateStatus::UpdateFailed: return trU("Update failed");
    case UpdateStatus::Offline: return trU("Offline");
    case UpdateStatus::VersionUnknown: return trU("Version unknown");
    case UpdateStatus::NotInstalled: return trU("Not installed");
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
        e.latestVerifiedVersion = managerInstalled;
        e.availableVersion = remoteManagerVersion.isEmpty() ? QStringLiteral("Unchecked") : remoteManagerVersion;
        e.latestUpstreamVersion = remoteManagerVersion;
        e.latestCompatibleVersion = remoteManagerVersion;
        e.updateAvailable = !remoteManagerVersion.isEmpty() && versionNewer(e.installedVersion, e.availableVersion);
        e.status = remoteManagerVersion.isEmpty()
            ? UpdateStatus::VersionUnknown
            : (e.updateAvailable ? UpdateStatus::UpdateAvailable : UpdateStatus::UpToDate);
        e.statusReason = remoteManagerVersion.isEmpty()
            ? trU("Remote upstream releases have not been fetched yet.")
            : (e.updateAvailable ? trU("Newer official release available.") : trU("Matches upstream release."));
        e.compatibility = trU("Apache-2.0 native Qt 6 release");
        e.changelogSummary = e.updateAvailable
            ? trU("Newer verified GitHub release available; inspect release notes before updating.")
            : trU("Check online GitHub Releases for newer packages.");
        e.releaseUrl = QUrl(QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases"));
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
        const QString pinnedTarget = !server.leviLamina.isEmpty() ? QStringLiteral("1.26.60.6") : recommended.minecraft;
        e.latestVerifiedVersion = pinnedTarget;
        e.latestCompatibleVersion = pinnedTarget;
        e.availableVersion = pinnedTarget;
        e.updateAvailable = !server.minecraft.isEmpty() && versionNewer(server.minecraft, pinnedTarget);
        e.status = server.minecraft.isEmpty() ? UpdateStatus::VersionUnknown : UpdateStatus::VersionUnknown;
        e.statusReason = trU("Refresh upstream Microsoft BDS links to discover newer server builds.");
        e.compatibility = !server.leviLamina.isEmpty()
            ? trU("Pinned reference: LeviLamina 26.60.14 runtime")
            : trU("Verified reference: Endstone %1 (%2)").arg(recommended.version, recommended.minecraft);
        e.changelogSummary = trU("Back up worlds before upgrading Bedrock binaries.");
        e.serverId = server.id;
        e.serverName = server.name;
        out.append(e);
    }

    // 3. Loader runtime (Endstone or LeviLamina)
    if (!server.leviLamina.isEmpty()) {
        UpdateEntry e;
        e.category = UpdateCategory::LeviLaminaRuntime;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("LeviLamina");
        e.installedVersion = server.leviLamina;
        e.latestVerifiedVersion = QStringLiteral("26.60.14");
        e.latestCompatibleVersion = QStringLiteral("26.60.14");
        e.availableVersion = QStringLiteral("26.60.14");
        e.updateAvailable = versionNewer(e.installedVersion, e.availableVersion);
        e.status = UpdateStatus::VersionUnknown;
        e.statusReason = trU("Check LiteLDev/LeviLamina releases for upstream builds.");
        e.compatibility = trU("Windows x64 native runtime");
        e.changelogSummary = trU("Review LeviLamina & Lip dependencies before applying updates.");
        e.checksumAvailable = false;
        e.serverId = server.id;
        e.serverName = server.name;
        out.append(e);
    } else {
        UpdateEntry e;
        e.category = UpdateCategory::EndstoneRuntime;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("Endstone");
        e.installedVersion = server.endstone.isEmpty() ? trU("Not installed") : server.endstone;
        e.latestVerifiedVersion = recommended.version;
        e.latestCompatibleVersion = recommended.version;
        e.availableVersion = recommended.version;
        e.updateAvailable = !server.endstone.isEmpty() && versionNewer(server.endstone, recommended.version);
        e.status = server.endstone.isEmpty() ? UpdateStatus::NotInstalled : UpdateStatus::VersionUnknown;
        e.statusReason = trU("Check EndstoneMC GitHub & PyPI upstream for newer releases.");
        e.compatibility = trU("Verified reference: Bedrock %1").arg(recommended.minecraft);
        e.changelogSummary = trU("Reviewed pip/bundle runtime update; stop server and verify backup first.");
        e.checksumAvailable = true;
        e.serverId = server.id;
        e.serverName = server.name;
        out.append(e);
    }

    // 4. Companion package (Windows & Linux)
    if (server.leviLamina.isEmpty()) {
        const auto comp = inspectCompanion(server);
        const bool compVerified = (comp == CompanionInstallation::Verified);
        const QString compTargetSdk = companionSdkSupported(server.endstone)
            ? server.endstone : QString::fromLatin1(companionSdk);
        UpdateEntry e;
        e.category = UpdateCategory::CompanionPackage;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = QStringLiteral("Endstone Manager Companion");
        e.installedVersion = compVerified
            ? QStringLiteral("0.8.0 (%1)").arg(compTargetSdk)
            : companionInstallationStatus(comp);
        e.latestVerifiedVersion = QStringLiteral("0.8.0 (%1)").arg(compTargetSdk);
        e.latestCompatibleVersion = e.latestVerifiedVersion;
        e.availableVersion = e.latestVerifiedVersion;
        e.updateAvailable = !compVerified;
        e.status = comp == CompanionInstallation::Missing
            ? UpdateStatus::NotInstalled
            : (compVerified ? UpdateStatus::UpToDate : UpdateStatus::UpdateAvailable);
        e.compatibility = companionInstallationStatus(comp);
        e.changelogSummary = trU("Provides Protocol v1/v2 IPC telemetry, player admin, and command metadata.");
        e.checksumAvailable = true;
        e.serverId = server.id;
        e.serverName = server.name;
        out.append(e);

        // 5. Endstone Optimizer
        UpdateEntry opt;
        opt.category = UpdateCategory::EndstoneOptimizer;
        opt.categoryLabel = updateCategoryLabel(opt.category);
        opt.itemName = QStringLiteral("Endstone Optimizer");
        const bool present = optimizerBinaryPresent(server);
        const bool optCompat = optimizerRuntimeSupported(server);
        opt.installedVersion = present ? (optCompat ? QStringLiteral("1.1.0") : trU("Installed")) : trU("Not installed");
        opt.latestVerifiedVersion = QStringLiteral("1.1.0");
        opt.latestCompatibleVersion = optCompat ? QStringLiteral("1.1.0") : QString{};
        opt.availableVersion = QStringLiteral("v1.1.0");
        opt.updateAvailable = !present && optCompat;
        opt.status = present ? (optCompat ? UpdateStatus::UpToDate : UpdateStatus::VersionUnknown) : UpdateStatus::NotInstalled;
        opt.compatibility = optimizerRuntimeSupported(server)
            ? trU("Compatible with Endstone 0.11.17 (26.70) / 0.11.18 (26.71)")
            : trU("Requires Endstone 0.11.17 (26.70) or 0.11.18 (26.71)");
        opt.changelogSummary = trU("Official companion C++ optimization & telemetry plugin (GitHub SHA-256 verified).");
        opt.checksumAvailable = true;
        opt.serverId = server.id;
        opt.serverName = server.name;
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
        e.status = UpdateStatus::VersionUnknown;
        e.compatibility = lip.lockedCore ? trU("Core protected package") : trU("LeviLamina Lip package");
        e.changelogSummary = trU("Preview upstream Lip changes before updating.");
        e.serverId = server.id;
        e.serverName = server.name;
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
        e.availableVersion = p.source.isEmpty() ? trU("Manual check") : trU("Local content");
        e.status = UpdateStatus::VersionUnknown;
        e.compatibility = p.error.isEmpty() ? p.compatibility : p.error;
        e.changelogSummary = p.description.left(120);
        e.dependencies = p.requiresPlugins;
        e.downloadBytes = p.size;
        e.serverId = server.id;
        e.serverName = server.name;
        out.append(e);
    }

    // 8. Local content provenance receipts / Add-ons
    if (!server.directory.isEmpty()) {
        const auto receipts = content::loadProvenanceReceipts(server.directory);
        for (const auto &r : receipts) {
            UpdateEntry e;
            e.category = UpdateCategory::MarketplaceAddon;
            e.categoryLabel = updateCategoryLabel(e.category);
            e.itemName = r.title.isEmpty() ? r.manifestUuid : r.title;
            e.installedVersion = r.version.isEmpty() ? trU("Installed") : r.version;
            e.availableVersion = trU("Manual check");
            e.status = UpdateStatus::VersionUnknown;
            e.compatibility = r.providerKey;
            e.changelogSummary = trU("Receipt SHA-256 verified (%1)").arg(QString::fromLatin1(r.installedSha256.left(12)));
            e.checksumAvailable = !r.installedSha256.isEmpty();
            e.serverId = server.id;
            e.serverName = server.name;
            out.append(e);
        }
    }

    // 9. Bundled Extensions
    for (const auto &desc : extensions::ExtensionRegistry::allDescriptors()) {
        const auto st = extensions::ExtensionRegistry::evaluateState(desc.id);
        UpdateEntry e;
        e.category = UpdateCategory::BundledExtension;
        e.categoryLabel = updateCategoryLabel(e.category);
        e.itemName = desc.title;
        e.installedVersion = desc.version;
        e.latestVerifiedVersion = desc.version;
        e.latestCompatibleVersion = desc.version;
        e.availableVersion = trU("Bundled with Manager");
        e.status = st.enabled ? UpdateStatus::UpToDate : UpdateStatus::NotInstalled;
        e.compatibility = desc.capabilitySummary;
        e.changelogSummary = st.statusText.isEmpty() ? desc.summary : st.statusText;
        e.restartRequired = false;
        e.requiresReview = false;
        out.append(e);
    }

    return out;
}
