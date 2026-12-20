#include "services/RuntimeUpdater.hpp"
#include "content/Backups.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerManager.hpp"
#include "server/ServerProcess.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/OptimizerIntegration.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace updates {
namespace {

QString trR(const char *msg)
{
    return QCoreApplication::translate("UpdateCenter", msg);
}

QByteArray toLowerHexSha(const QByteArray &in)
{
    if (in.size() == 32)
        return in.toHex().toLower();
    if (in.size() == 64)
        return in.trimmed().toLower();
    return {};
}

QString rollbackRecordPath(const QString &backupRoot, const QString &serverId)
{
    return QDir(backupRoot).filePath(QStringLiteral("runtime-rollback-%1.json").arg(serverId));
}

QString effectiveBackupRoot(const ServerDefinition &server, const QString &overrideDir)
{
    if (!overrideDir.isEmpty())
        return overrideDir;
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return content::BackupRepository::defaultDirectory(dataDir, server.id);
}

bool waitServerOffline(ServerProcess &proc, int timeoutMs = 15000)
{
    if (!proc.running() && proc.state() != ServerProcess::State::Online && proc.state() != ServerProcess::State::Starting)
        return true;
    proc.stop();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (!proc.running() && proc.state() == ServerProcess::State::Offline)
            return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 40);
    }
    return !proc.running() && proc.state() == ServerProcess::State::Offline;
}

bool waitServerOnline(ServerProcess &proc, int timeoutMs = 20000)
{
    proc.start();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (proc.state() == ServerProcess::State::Online)
            return true;
        if (proc.state() == ServerProcess::State::Crashed || proc.state() == ServerProcess::State::Error)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 40);
    }
    return proc.state() == ServerProcess::State::Online;
}

} // namespace

RuntimeUpdatePlan buildRuntimeUpdatePlan(
    const ServerDefinition &server,
    const UpstreamSnapshot &snapshot,
    UpdateChannel channel,
    const RuntimeUpdateOptions &options,
    const QString &backupRootDir)
{
    RuntimeUpdatePlan plan;
    plan.serverId = server.id;
    plan.serverName = server.name;
    plan.isLeviLamina = !server.leviLamina.isEmpty();
    plan.currentLoaderVersion = plan.isLeviLamina ? server.leviLamina : server.endstone;
    plan.currentBedrockVersion = server.minecraft;
    plan.backupLocation = effectiveBackupRoot(server, backupRootDir);
    plan.rollbackAvailable = true;

    const auto comp = resolveRuntimeCompatibility(server, snapshot, channel);
    plan.compatibilityFindings = comp.findings;
    plan.affectedPlugins = comp.affectedPlugins;
    plan.pairedUpdate = comp.pairedUpdateRequired;
    plan.worldFormatUpgradeWarning = comp.worldFormatUpgradeWarning;

    const QString targetLoader = !options.customTargetLoader.isEmpty()
        ? options.customTargetLoader
        : (!comp.latestCompatibleLoader.isEmpty() ? comp.latestCompatibleLoader : comp.latestVerifiedLoader);
    const QString targetBedrock = !options.customTargetBedrock.isEmpty()
        ? options.customTargetBedrock
        : (!comp.latestCompatibleBedrock.isEmpty() ? comp.latestCompatibleBedrock : comp.latestVerifiedBedrock);

    plan.proposedLoaderVersion = options.updateLoader && !targetLoader.isEmpty() ? targetLoader : plan.currentLoaderVersion;
    plan.proposedBedrockVersion = options.updateBedrock && !targetBedrock.isEmpty() ? targetBedrock : plan.currentBedrockVersion;

    if (options.updateBedrock && !plan.currentBedrockVersion.isEmpty()
        && compareVersions(plan.proposedBedrockVersion, plan.currentBedrockVersion) < 0
        && (plan.proposedBedrockVersion.count('.') >= 3
            || !bedrockVersionsMatch(plan.currentBedrockVersion, plan.proposedBedrockVersion))) {
        plan.blocked = true;
        plan.blockReason = trR("An update cannot downgrade a world to an older Bedrock release.");
        return plan;
    }

    // Check the proposed loader and Bedrock pairing before staging.
    if (options.updateBedrock && !options.updateLoader && !plan.currentLoaderVersion.isEmpty()
        && !bedrockVersionsMatch(plan.proposedBedrockVersion, comp.latestCompatibleBedrock)
        && compareVersions(plan.proposedBedrockVersion, comp.latestCompatibleBedrock) > 0) {
        plan.blocked = true;
        plan.blockReason = trR("Target Bedrock version %1 is newer than what %2 supports (%3).")
            .arg(plan.proposedBedrockVersion, plan.isLeviLamina ? QStringLiteral("LeviLamina") : QStringLiteral("Endstone"),
                 comp.latestCompatibleBedrock);
        return plan;
    }
    if (options.updateBedrock && !targetBedrock.isEmpty() && !comp.latestCompatibleBedrock.isEmpty()
        && compareVersions(targetBedrock, comp.latestCompatibleBedrock) > 0
        && !bedrockVersionsMatch(targetBedrock, comp.latestCompatibleBedrock)) {
        plan.blocked = true;
        plan.blockReason = trR("Cannot pair BDS %1 with Endstone %2 (max compatible BDS: %3).")
            .arg(targetBedrock, plan.proposedLoaderVersion, comp.latestCompatibleBedrock);
        return plan;
    }

    const bool loaderChanged = options.updateLoader && !plan.proposedLoaderVersion.isEmpty()
        && compareVersions(plan.currentLoaderVersion, plan.proposedLoaderVersion) != 0;
    const bool bdsChanged = options.updateBedrock && !plan.proposedBedrockVersion.isEmpty()
        && compareVersions(plan.currentBedrockVersion, plan.proposedBedrockVersion) != 0;

    if (loaderChanged) {
        plan.affectedComponents.append(plan.isLeviLamina ? QStringLiteral("LeviLamina") : QStringLiteral("Endstone"));
        plan.filesToChange.append(plan.isLeviLamina ? QStringLiteral("LeviLamina runtime binaries") : QStringLiteral("Endstone Python environment / wheel"));
    }
    if (bdsChanged) {
        plan.affectedComponents.append(QStringLiteral("Bedrock Dedicated Server"));
#ifdef Q_OS_WIN
        plan.filesToChange.append(QStringLiteral("bedrock_server.exe + bundled resource/behavior packs"));
#else
        plan.filesToChange.append(QStringLiteral("bedrock_server + bundled resource/behavior packs"));
#endif
    }

    if (!plan.isLeviLamina) {
        const auto cInst = inspectCompanion(server);
        plan.currentCompanionVersion = (cInst == CompanionInstallation::Verified)
            ? QStringLiteral("0.7.0 (%1)").arg(server.endstone)
            : companionInstallationStatus(cInst);
        if (companionSdkSupported(plan.proposedLoaderVersion))
            plan.proposedCompanionVersion = QStringLiteral("0.7.0 (%1)").arg(plan.proposedLoaderVersion);
        if (options.includeCompanion && !plan.proposedCompanionVersion.isEmpty()
            && (cInst != CompanionInstallation::Verified || loaderChanged)) {
            plan.includeCompanion = true;
            plan.affectedComponents.append(QStringLiteral("Endstone Manager Companion"));
            plan.filesToChange.append(QStringLiteral("plugins/%1").arg(QString::fromLatin1(companionFileName)));
        }

        const bool optPresent = optimizerBinaryPresent(server);
        plan.currentOptimizerVersion = optPresent ? QStringLiteral("Installed") : QStringLiteral("Not installed");
        plan.proposedOptimizerVersion = QStringLiteral("1.0.0");
        if (options.includeOptimizer) {
            plan.includeOptimizer = true;
            plan.affectedComponents.append(QStringLiteral("Endstone Optimizer"));
            plan.filesToChange.append(QStringLiteral("plugins/endstone_optimizer* (existing config preserved)"));
        }
    }

    for (const auto &r : snapshot.endstoneReleases) {
        if (compareVersions(r.version, plan.proposedLoaderVersion) == 0) {
            plan.estimatedDownloadBytes += r.asset.sizeBytes;
            break;
        }
    }

    plan.hasChanges = loaderChanged || bdsChanged || plan.includeCompanion || plan.includeOptimizer
        || !options.customTargetLoader.isEmpty() || !options.customTargetBedrock.isEmpty();
    plan.requiredDowntime = trR("Temporary graceful server stop during backup and runtime swap (~30–120s).");
    if (!plan.hasChanges)
        plan.blockReason = trR("Server runtime already matches target compatible versions.");
    return plan;
}

RuntimeRollbackRecord loadRuntimeRollbackRecord(const QString &serverId, const QString &backupRootDir)
{
    RuntimeRollbackRecord rec;
    if (backupRootDir.isEmpty() || serverId.isEmpty())
        return rec;
    const QString path = rollbackRecordPath(backupRootDir, serverId);
    const QByteArray bytes = content::boundedRead(path, 65536);
    if (bytes.isEmpty())
        return rec;
    const auto o = QJsonDocument::fromJson(bytes).object();
    if (o.isEmpty())
        return rec;

    rec.present = true;
    rec.serverId = o.value(QStringLiteral("serverId")).toString();
    rec.backupId = o.value(QStringLiteral("backupId")).toString();
    rec.previousEndstone = o.value(QStringLiteral("previousEndstone")).toString();
    rec.previousMinecraft = o.value(QStringLiteral("previousMinecraft")).toString();
    rec.previousLeviLamina = o.value(QStringLiteral("previousLeviLamina")).toString();
    rec.previousExecutable = o.value(QStringLiteral("previousExecutable")).toString();
    for (const auto &v : o.value(QStringLiteral("previousArguments")).toArray())
        rec.previousArguments.append(v.toString());
    rec.targetBedrock = o.value(QStringLiteral("targetBedrock")).toString();
    rec.worldFormatUpgradeWarning = o.value(QStringLiteral("worldFormatUpgradeWarning")).toBool(false);
    rec.timestampUtc = QDateTime::fromString(o.value(QStringLiteral("timestampUtc")).toString(), Qt::ISODate).toUTC();
    return rec;
}

RuntimeUpdateOutcome applyRuntimeUpdatePlan(
    ServerManager &manager,
    const QString &serverId,
    const RuntimeUpdatePlan &plan,
    const RuntimeUpdateArtifacts &artifacts,
    bool userApproved,
    bool startAndVerifyAfterUpdate,
    const QString &backupRootDir)
{
    RuntimeUpdateOutcome outcome;
    if (!userApproved) {
        outcome.error = trR("Explicit user approval is required before modifying server runtimes.");
        return outcome;
    }
    if (plan.blocked) {
        outcome.error = plan.blockReason;
        return outcome;
    }

    ServerProcess *proc = manager.find(serverId);
    if (!proc) {
        outcome.error = trR("Selected server is no longer registered.");
        return outcome;
    }
    const auto &current = proc->definition();
    const auto currentLoader = plan.isLeviLamina ? current.leviLamina : current.endstone;
    if (currentLoader != plan.currentLoaderVersion || current.minecraft != plan.currentBedrockVersion) {
        outcome.error = trR("The registered runtime changed after review. Review a new plan before applying it.");
        return outcome;
    }
    const bool runtimeChanges = plan.proposedLoaderVersion != currentLoader
        || plan.proposedBedrockVersion != current.minecraft;
    if (runtimeChanges && (artifacts.replacementExecutable.isEmpty()
        || !QFileInfo(artifacts.replacementExecutable).isExecutable())) {
        outcome.error = trR("No verified replacement runtime is staged. Review the plan and install a compatible runtime through setup.");
        return outcome;
    }
    if (!manager.reserveMaintenance(serverId)) {
        outcome.error = trR("Another maintenance or update task is already running on %1.").arg(proc->definition().name);
        return outcome;
    }
    struct Guard {
        ServerManager &m;
        QString id;
        bool active = true;
        void release()
        {
            if (active) {
                active = false;
                m.releaseMaintenance(id);
            }
        }
        ~Guard() { release(); }
    } guard{manager, serverId};

    const ServerDefinition oldDef = proc->definition();
    const QString bRoot = effectiveBackupRoot(oldDef, backupRootDir);
    UpdateHistoryStore history;

    if (!waitServerOffline(*proc, 15000)) {
        outcome.error = trR("Could not stop running server cleanly before runtime update.");
        return outcome;
    }

    // 1. Full pre-update verified backup
    content::BackupRepository repo(bRoot);
    content::BackupRequest breq;
    breq.kind = content::BackupKind::Server;
    breq.trigger = QStringLiteral("RuntimeUpdate");
    breq.description = trR("Pre-update snapshot before %1 -> %2 / BDS %3")
        .arg(oldDef.endstone, plan.proposedLoaderVersion, plan.proposedBedrockVersion);
    const auto bres = repo.create(oldDef, breq);
    if (!bres.error.isEmpty() || bres.id.isEmpty()) {
        outcome.error = trR("Pre-update backup failed: %1").arg(bres.error);
        return outcome;
    }
    const QString vErr = repo.verify(bres.id, content::BackupCheck::Full);
    if (!vErr.isEmpty()) {
        outcome.error = trR("Pre-update backup integrity verification failed: %1").arg(vErr);
        return outcome;
    }
    outcome.backupVerified = true;
    outcome.backupId = bres.id;

    // 2. Verify any staged archives if supplied
    if (!artifacts.stagedLoaderArchive.isEmpty()) {
        if (!artifacts.expectedLoaderSha256.isEmpty()
            && toLowerHexSha(content::sha256File(artifacts.stagedLoaderArchive)) != toLowerHexSha(artifacts.expectedLoaderSha256)) {
            outcome.error = trR("Staged loader package failed SHA-256 verification.");
            return outcome;
        }
        QDir stageDir(QDir(bRoot).filePath(QStringLiteral("stage-loader")));
        stageDir.removeRecursively();
        QDir().mkpath(stageDir.absolutePath());
        const content::ArchiveLimits limits{12000, 256LL * 1024 * 1024, 512LL * 1024 * 1024, 2};
        const QString exErr = content::extractZip(artifacts.stagedLoaderArchive, stageDir.absolutePath(), limits);
        if (!exErr.isEmpty()) {
            outcome.error = trR("Staged loader archive extraction failed: %1").arg(exErr);
            return outcome;
        }
    }

    if (!artifacts.stagedBdsArchive.isEmpty()) {
        if (!artifacts.expectedBdsSha256.isEmpty()
            && toLowerHexSha(content::sha256File(artifacts.stagedBdsArchive)) != toLowerHexSha(artifacts.expectedBdsSha256)) {
            outcome.error = trR("Staged Bedrock server package failed SHA-256 verification.");
            return outcome;
        }
    }

    if (!artifacts.stagedCompanionPath.isEmpty()) {
        const QString compErr = installCompanion(*proc, artifacts.stagedCompanionPath, artifacts.expectedCompanionSha256);
        if (!compErr.isEmpty()) {
            outcome.error = trR("Companion update failed: %1").arg(compErr);
            return outcome;
        }
        outcome.companionVerified = (inspectCompanion(proc->definition()) == CompanionInstallation::Verified);
    }

    if (!artifacts.optimizerArchiveBytes.isEmpty()) {
        const QString optErr = installOptimizerArchive(
            proc->definition(), artifacts.optimizerArchiveBytes, artifacts.optimizerChecksumsBytes,
            QStringLiteral("RuntimeUpdate"), true);
        if (!optErr.isEmpty()) {
            outcome.error = trR("Optimizer update failed: %1").arg(optErr);
            return outcome;
        }
        outcome.optimizerVerified = optimizerBinaryPresent(proc->definition());
    }

    // 3. Apply updated definition cleanly (worlds, configs, plugins remain untouched on disk)
    ServerDefinition updatedDef = oldDef;
    if (plan.isLeviLamina)
        updatedDef.leviLamina = plan.proposedLoaderVersion;
    else
        updatedDef.endstone = plan.proposedLoaderVersion;
    updatedDef.minecraft = plan.proposedBedrockVersion;
    if (!artifacts.replacementExecutable.isEmpty())
        updatedDef.executable = artifacts.replacementExecutable;
    if (!artifacts.replacementArguments.isEmpty())
        updatedDef.arguments = artifacts.replacementArguments;

    guard.release();
    const QString storeErr = manager.store(updatedDef);
    if (!storeErr.isEmpty()) {
        outcome.error = trR("Could not save updated server definition: %1").arg(storeErr);
        return outcome;
    }

    // Persist rollback record
    QJsonObject rbObj;
    rbObj.insert(QStringLiteral("serverId"), oldDef.id);
    rbObj.insert(QStringLiteral("backupId"), bres.id);
    rbObj.insert(QStringLiteral("previousEndstone"), oldDef.endstone);
    rbObj.insert(QStringLiteral("previousMinecraft"), oldDef.minecraft);
    rbObj.insert(QStringLiteral("previousLeviLamina"), oldDef.leviLamina);
    rbObj.insert(QStringLiteral("previousExecutable"), oldDef.executable);
    QJsonArray argArr;
    for (const auto &a : oldDef.arguments)
        argArr.append(a);
    rbObj.insert(QStringLiteral("previousArguments"), argArr);
    rbObj.insert(QStringLiteral("targetBedrock"), updatedDef.minecraft);
    rbObj.insert(QStringLiteral("worldFormatUpgradeWarning"), plan.worldFormatUpgradeWarning);
    rbObj.insert(QStringLiteral("timestampUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    content::saveBytes(rollbackRecordPath(bRoot, oldDef.id), QJsonDocument(rbObj).toJson(QJsonDocument::Compact));

    outcome.detectedLoaderVersion = plan.isLeviLamina ? updatedDef.leviLamina : updatedDef.endstone;
    outcome.detectedBedrockVersion = updatedDef.minecraft;

    // 4. Optional post-update live verification
    if (startAndVerifyAfterUpdate) {
        const bool online = waitServerOnline(*proc, 20000);
        const ServerDefinition liveDef = proc->definition();
        outcome.detectedLoaderVersion = plan.isLeviLamina ? liveDef.leviLamina : liveDef.endstone;
        outcome.detectedBedrockVersion = liveDef.minecraft;
        if (!online || outcome.detectedLoaderVersion != plan.proposedLoaderVersion
            || !bedrockVersionsMatch(outcome.detectedBedrockVersion, plan.proposedBedrockVersion)) {
            waitServerOffline(*proc, 10000);
            outcome.error = trR("The server did not confirm the reviewed runtime after startup. Backup %1 is preserved for rollback.").arg(bres.id);
            UpdateHistoryEntry he;
            he.component = trR("Server Runtime");
            he.serverId = oldDef.id;
            he.serverName = oldDef.name;
            he.previousVersion = QStringLiteral("%1 / %2").arg(oldDef.endstone, oldDef.minecraft);
            he.newVersion = QStringLiteral("%1 / %2").arg(updatedDef.endstone, updatedDef.minecraft);
            he.result = QStringLiteral("Failed");
            he.backupId = bres.id;
            he.rollbackStatus = QStringLiteral("Available");
            he.detail = outcome.error;
            history.append(he);
            return outcome;
        }
        outcome.startupVerified = true;
        if (inspectCompanion(liveDef) == CompanionInstallation::Verified)
            outcome.companionVerified = true;
        if (optimizerBinaryPresent(liveDef))
            outcome.optimizerVerified = true;
        waitServerOffline(*proc, 10000);
    }

    UpdateHistoryEntry he;
    he.component = trR("Server Runtime");
    he.serverId = oldDef.id;
    he.serverName = oldDef.name;
    he.previousVersion = QStringLiteral("%1 / %2").arg(oldDef.endstone, oldDef.minecraft);
    he.newVersion = QStringLiteral("%1 / %2").arg(updatedDef.endstone, updatedDef.minecraft);
    he.result = QStringLiteral("Succeeded");
    he.backupId = bres.id;
    he.rollbackStatus = QStringLiteral("Available");
    he.detail = outcome.startupVerified
        ? trR("Pre-update backup verified and updated server startup verified.")
        : trR("Pre-update backup verified and runtime updated.");
    history.append(he);

    outcome.ok = true;
    outcome.detail = he.detail;
    return outcome;
}

RuntimeUpdateOutcome rollbackRuntimeUpdate(
    ServerManager &manager,
    const QString &serverId,
    bool confirmWorldRevert,
    const QString &backupRootDir)
{
    RuntimeUpdateOutcome outcome;
    ServerProcess *proc = manager.find(serverId);
    if (!proc) {
        outcome.error = trR("Selected server is no longer registered.");
        return outcome;
    }

    const QString bRoot = effectiveBackupRoot(proc->definition(), backupRootDir);
    const RuntimeRollbackRecord rec = loadRuntimeRollbackRecord(serverId, bRoot);
    if (!rec.present || rec.backupId.isEmpty()) {
        outcome.error = trR("No pre-update rollback snapshot exists for %1.").arg(proc->definition().name);
        return outcome;
    }
    if (rec.worldFormatUpgradeWarning && !confirmWorldRevert) {
        outcome.error = trR("Reverting BDS from %1 to %2 requires restoring the pre-update world backup, which discards world changes saved since the upgrade. Confirm world snapshot restoration to proceed.")
            .arg(rec.targetBedrock, rec.previousMinecraft);
        return outcome;
    }

    if (!manager.reserveMaintenance(serverId)) {
        outcome.error = trR("Another maintenance operation is in progress on %1.").arg(proc->definition().name);
        return outcome;
    }
    struct Guard {
        ServerManager &m;
        QString id;
        bool active = true;
        void release()
        {
            if (active) {
                active = false;
                m.releaseMaintenance(id);
            }
        }
        ~Guard() { release(); }
    } guard{manager, serverId};

    if (!waitServerOffline(*proc, 15000)) {
        outcome.error = trR("Stop the server before rolling back runtime and worlds.");
        return outcome;
    }

    content::BackupRepository repo(bRoot);
    const QString verifyErr = repo.verify(rec.backupId, content::BackupCheck::Full);
    if (!verifyErr.isEmpty()) {
        outcome.error = trR("Rollback snapshot %1 failed integrity verification: %2").arg(rec.backupId, verifyErr);
        return outcome;
    }

    const QString restoreErr = repo.restore(rec.backupId, proc->definition());
    if (!restoreErr.isEmpty()) {
        outcome.error = trR("Backup restoration failed: %1").arg(restoreErr);
        return outcome;
    }

    ServerDefinition restoredDef = proc->definition();
    restoredDef.endstone = rec.previousEndstone;
    restoredDef.minecraft = rec.previousMinecraft;
    restoredDef.leviLamina = rec.previousLeviLamina;
    if (!rec.previousExecutable.isEmpty())
        restoredDef.executable = rec.previousExecutable;
    if (!rec.previousArguments.isEmpty())
        restoredDef.arguments = rec.previousArguments;
    guard.release();
    const QString storeErr = manager.store(restoredDef);
    if (!storeErr.isEmpty()) {
        outcome.error = trR("Restored files, but failed to save server definition: %1").arg(storeErr);
        return outcome;
    }

    QFile::remove(rollbackRecordPath(bRoot, serverId));

    UpdateHistoryStore history;
    UpdateHistoryEntry he;
    he.component = trR("Server Runtime Rollback");
    he.serverId = restoredDef.id;
    he.serverName = restoredDef.name;
    he.previousVersion = rec.targetBedrock;
    he.newVersion = QStringLiteral("%1 / %2").arg(restoredDef.endstone, restoredDef.minecraft);
    he.result = QStringLiteral("RolledBack");
    he.backupId = rec.backupId;
    he.rollbackStatus = QStringLiteral("Restored");
    he.detail = trR("Restored verified pre-update snapshot.");
    history.append(he);

    outcome.ok = true;
    outcome.backupVerified = true;
    outcome.backupId = rec.backupId;
    outcome.detectedLoaderVersion = restoredDef.leviLamina.isEmpty() ? restoredDef.endstone : restoredDef.leviLamina;
    outcome.detectedBedrockVersion = restoredDef.minecraft;
    outcome.detail = he.detail;
    return outcome;
}

} // namespace updates
