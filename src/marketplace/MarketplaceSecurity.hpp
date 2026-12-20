#pragma once

#include "marketplace/MarketplaceModels.hpp"
#include "server/ServerDefinition.hpp"

#include <QHash>
#include <QList>
#include <QStringList>
#include <QVersionNumber>

namespace marketplace {

enum class DependencyState {
    Installed,
    Missing,
    OptionalMissing,
    VersionConflict,
    Unsupported,
    Circular
};

struct ResolvedDependency {
    QString id;
    QString name;
    QString requiredVersion;
    QString installedVersion;
    DependencyState state = DependencyState::Missing;
    bool optional = false;
    QString note;
};

bool isSafeProviderUrl(const QUrl &url);
QString redactCredentials(QString text);
QString hostPlatformTag();
QVersionNumber normalizeBedrockVersion(const QString &raw);

CompatibilityResult evaluateCompatibility(
    const MarketplaceListing &listing,
    const MarketplaceRelease *release,
    const ServerDefinition *server,
    const QStringList &installedPackageIds = {});

int selectBestCompatibleRelease(
    const MarketplaceListing &listing,
    const ServerDefinition *server,
    const QStringList &installedPackageIds = {});

QList<ResolvedDependency> resolveDependencies(
    const MarketplaceListing &listing,
    const MarketplaceRelease *release,
    const QStringList &installedPackageIds,
    const QHash<QString, MarketplaceListing> &knownCatalog = {},
    const QHash<QString, QString> &installedVersions = {});

InstalledMatch matchInstalledContent(
    const MarketplaceListing &listing,
    const ServerDefinition *server,
    const QList<ProvenanceReceipt> &receipts,
    const QHash<QString, QString> &installedPluginVersions,
    const QHash<QString, QString> &installedPackVersions,
    const QHash<QString, QString> &installedLipVersions);

} // namespace marketplace
