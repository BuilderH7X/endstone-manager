#pragma once

#include "server/ServerDefinition.hpp"

#include <QString>
#include <QStringList>

enum class MigrationTarget {
    Endstone,
    LeviLamina,
    VanillaBds,
};

struct MigrationPlan {
    MigrationTarget target = MigrationTarget::Endstone;
    QString sourceLoader;
    QString targetLoader;
    QString sourceBedrock;
    QString targetBedrock;
    bool downgradeBlocked = false;
    bool eligible = false;
    QStringList blockers;
    QStringList incompatiblePlugins;
    QStringList compatiblePacks;
    QStringList configurationNotes;
    QString rollbackNote;
};

struct MigrationStageResult {
    bool ok = false;
    QString stagingDirectory;
    QString receiptPath;
    QStringList copiedFiles;
    QStringList skippedIncompatibleFiles;
    QString error;
};

QString migrationTargetLabel(MigrationTarget target);
MigrationPlan planLoaderMigration(const ServerDefinition &server, MigrationTarget target);
MigrationStageResult stageLoaderMigration(const ServerDefinition &server, const MigrationPlan &plan,
                                          const QString &stagingDirectory);
QString rollbackLoaderMigration(const QString &stagingDirectory);

QString loaderMigrationReport(const ServerDefinition &server);
