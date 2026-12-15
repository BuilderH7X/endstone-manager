#pragma once

#include "server/ServerDefinition.hpp"
#include "services/LipManager.hpp"

#include <QList>
#include <QString>
#include <QStringList>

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
};

struct UpdateEntry {
    UpdateCategory category = UpdateCategory::Plugin;
    QString categoryLabel;
    QString itemName;
    QString installedVersion;
    QString availableVersion;
    QString compatibility;
    QString changelogSummary;
    qint64 downloadBytes = 0;
    bool checksumAvailable = false;
    QStringList dependencies;
    bool restartRequired = true;
    bool requiresReview = true;
    bool updateAvailable = false;
};

QString updateCategoryLabel(UpdateCategory category);
QList<UpdateEntry> inspectServerUpdates(
    const ServerDefinition &server,
    const QList<LipInstalledPackage> &lipPackages = {},
    const QString &remoteManagerVersion = {});
