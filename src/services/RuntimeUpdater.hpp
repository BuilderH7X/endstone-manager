#pragma once

#include "server/ServerDefinition.hpp"
#include "services/UpdateEngine.hpp"

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>

class ServerManager;

namespace updates {

struct RuntimeUpdateOptions {
    bool updateLoader = true;
    bool updateBedrock = true;
    bool includeCompanion = true;
    bool includeOptimizer = false;
    QString customTargetLoader;
    QString customTargetBedrock;
};

struct RuntimeUpdatePlan {
    QString serverId;
    QString serverName;
    bool isLeviLamina = false;
    bool pairedUpdate = false;
    bool hasChanges = false;
    bool blocked = false;
    QString blockReason;

    QString currentLoaderVersion;
    QString currentBedrockVersion;
    QString proposedLoaderVersion;
    QString proposedBedrockVersion;
    QString currentCompanionVersion;
    QString proposedCompanionVersion;
    QString currentOptimizerVersion;
    QString proposedOptimizerVersion;

    bool includeCompanion = false;
    bool includeOptimizer = false;
    bool worldFormatUpgradeWarning = false;

    qint64 estimatedDownloadBytes = 0;
    QStringList compatibilityFindings;
    QStringList affectedComponents;
    QStringList affectedPlugins;
    QStringList filesToChange;
    QString backupLocation;
    QString requiredDowntime;
    bool rollbackAvailable = true;
};

struct RuntimeUpdateArtifacts {
    /// Reviewed local staged files. A runtime version change also requires a staged replacement launcher.
    QString stagedLoaderArchive;
    QByteArray expectedLoaderSha256;
    QString stagedBdsArchive;
    QByteArray expectedBdsSha256;
    QString stagedCompanionPath;
    QByteArray expectedCompanionSha256;
    QByteArray optimizerArchiveBytes;
    QByteArray optimizerChecksumsBytes;
    QString replacementExecutable; // Used for deterministic local fixture runtime updates
    QStringList replacementArguments;
};

struct RuntimeUpdateOutcome {
    bool ok = false;
    bool backupVerified = false;
    bool startupVerified = false;
    bool companionVerified = false;
    bool optimizerVerified = false;
    QString backupId;
    QString error;
    QString detail;
    QString detectedLoaderVersion;
    QString detectedBedrockVersion;
};

struct RuntimeRollbackRecord {
    bool present = false;
    QString serverId;
    QString backupId;
    QString previousEndstone;
    QString previousMinecraft;
    QString previousLeviLamina;
    QString previousExecutable;
    QStringList previousArguments;
    QString targetBedrock;
    bool worldFormatUpgradeWarning = false;
    QDateTime timestampUtc;
};

RuntimeUpdatePlan buildRuntimeUpdatePlan(
    const ServerDefinition &server,
    const UpstreamSnapshot &snapshot,
    UpdateChannel channel,
    const RuntimeUpdateOptions &options = {},
    const QString &backupRootDir = {});

RuntimeRollbackRecord loadRuntimeRollbackRecord(const QString &serverId, const QString &backupRootDir = {});

RuntimeUpdateOutcome applyRuntimeUpdatePlan(
    ServerManager &manager,
    const QString &serverId,
    const RuntimeUpdatePlan &plan,
    const RuntimeUpdateArtifacts &artifacts,
    bool userApproved,
    bool startAndVerifyAfterUpdate = false,
    const QString &backupRootDir = {});

/// Stages real Endstone (pip/uv upgrade in server venv) and official BDS updates automatically
/// while strictly preserving worlds/, plugins/, and server configuration files.
RuntimeUpdateOutcome stageAndApplyRuntimeUpdate(
    ServerManager &manager,
    const QString &serverId,
    const RuntimeUpdatePlan &plan,
    const UpstreamSnapshot &snapshot,
    bool userApproved,
    bool startAndVerifyAfterUpdate = false,
    const QString &backupRootDir = {});

RuntimeUpdateOutcome rollbackRuntimeUpdate(
    ServerManager &manager,
    const QString &serverId,
    bool confirmWorldRevert,
    const QString &backupRootDir = {});

} // namespace updates
