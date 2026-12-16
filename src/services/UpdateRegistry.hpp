#pragma once

#include "server/ServerDefinition.hpp"
#include "services/LipManager.hpp"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

enum class UpdateCategory {
    EndstoneManager,
    EndstoneRuntime,
    LeviLaminaRuntime,
    BedrockServer,
    CompanionPackage,
    EndstoneOptimizer,
    LipMod,
    Plugin,
    MarketplaceAddon,
    BundledExtension,
};

enum class UpdateStatus {
    Checking,
    UpToDate,
    UpdateAvailable,
    Downloading,
    Verifying,
    ReadyToInstall,
    Installing,
    RestartRequired,
    IncompatibleUpdate,
    UpdateFailed,
    Offline,
    VersionUnknown,
    NotInstalled,
};

struct UpdateEntry {
    UpdateCategory category = UpdateCategory::Plugin;
    QString categoryLabel;
    QString itemName;
    QString installedVersion;
    QString availableVersion;
    QString latestUpstreamVersion;
    QString latestCompatibleVersion;
    QString latestVerifiedVersion;
    QString compatibility;
    QString changelogSummary;
    QString releaseNotesMarkdown;
    QString releaseDate;
    QDateTime lastChecked;
    UpdateStatus status = UpdateStatus::VersionUnknown;
    QString statusReason;
    QUrl releaseUrl;
    QString assetName;
    QUrl assetUrl;
    QByteArray expectedSha256;
    QUrl checksumUrl;
    qint64 downloadBytes = 0;
    bool checksumAvailable = false;
    bool prerelease = false;
    bool rollbackAvailable = false;
    QStringList dependencies;
    bool restartRequired = true;
    bool requiresReview = true;
    bool updateAvailable = false;
    QString serverId;
    QString serverName;
};

QString updateCategoryLabel(UpdateCategory category);
QString updateStatusLabel(UpdateStatus status);
QList<UpdateEntry> inspectServerUpdates(
    const ServerDefinition &server,
    const QList<LipInstalledPackage> &lipPackages = {},
    const QString &remoteManagerVersion = {});
