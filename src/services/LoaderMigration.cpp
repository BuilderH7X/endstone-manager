#include "services/LoaderMigration.hpp"
#include "services/ServerInstaller.hpp"
#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("LoaderMigration", text);
}

bool copyDirectorySafe(const QString &srcDir, const QString &dstDir, const QString &rootBoundary,
                       QStringList &copied, QString &error)
{
    if (!QDir().mkpath(dstDir)) {
        error = tr("Could not create staging directory %1.").arg(dstDir);
        return false;
    }
    QDir src(srcDir);
    const auto entries = src.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const auto &info : entries) {
        const QString rel = QDir(rootBoundary).relativeFilePath(info.absoluteFilePath());
        if (!content::pathWithoutLinks(rootBoundary, rel)) continue;
        const QString dstPath = QDir(dstDir).filePath(info.fileName());
        if (info.isDir()) {
            if (!copyDirectorySafe(info.absoluteFilePath(), dstPath, rootBoundary, copied, error))
                return false;
        } else {
            QFile::remove(dstPath);
            if (!QFile::copy(info.absoluteFilePath(), dstPath)) {
                error = tr("Failed to stage file %1.").arg(rel);
                return false;
            }
            copied.append(rel);
        }
    }
    return true;
}
} // namespace

QString migrationTargetLabel(MigrationTarget target)
{
    switch (target) {
    case MigrationTarget::Endstone: return tr("Endstone");
    case MigrationTarget::LeviLamina: return tr("LeviLamina (Windows x64)");
    case MigrationTarget::VanillaBds: return tr("Vanilla BDS");
    }
    return {};
}

MigrationPlan planLoaderMigration(const ServerDefinition &server, MigrationTarget target)
{
    MigrationPlan plan;
    plan.target = target;
    const auto recommended = ServerInstaller::recommendedRelease();
    plan.sourceLoader = !server.leviLamina.isEmpty() ? QStringLiteral("LeviLamina ") + server.leviLamina
        : !server.endstone.isEmpty() ? QStringLiteral("Endstone ") + server.endstone
        : QStringLiteral("Vanilla / Unknown");
    plan.sourceBedrock = server.minecraft;

    switch (target) {
    case MigrationTarget::Endstone:
        plan.targetLoader = QStringLiteral("Endstone ") + recommended.version;
        plan.targetBedrock = recommended.minecraft;
        break;
    case MigrationTarget::LeviLamina:
        plan.targetLoader = QStringLiteral("LeviLamina 26.60.14 (Windows x64)");
        plan.targetBedrock = QStringLiteral("1.26.60.6");
        break;
    case MigrationTarget::VanillaBds:
        plan.targetLoader = QStringLiteral("Vanilla BDS");
        plan.targetBedrock = !server.minecraft.isEmpty() ? server.minecraft : recommended.minecraft;
        break;
    }

    const auto srcVer = content::engineVersion(plan.sourceBedrock);
    const auto dstVer = content::engineVersion(plan.targetBedrock);
    if (srcVer.isNull()) {
        plan.blockers.append(tr("Source Bedrock version is unknown; verify runtime build before migrating worlds."));
    } else if (!dstVer.isNull() && srcVer > dstVer) {
        plan.downgradeBlocked = true;
        plan.blockers.append(tr("Blocked: target Bedrock %1 is older than source Bedrock %2 (world downgrade risk).")
                                 .arg(plan.targetBedrock, plan.sourceBedrock));
    }

#ifndef Q_OS_WIN
    if (target == MigrationTarget::LeviLamina)
        plan.blockers.append(tr("LeviLamina native runtime requires Windows x64."));
#endif

    const auto plugins = content::installedPlugins(server, {});
    for (const auto &plugin : plugins) {
        if (target == MigrationTarget::VanillaBds
            || (target == MigrationTarget::Endstone && !server.leviLamina.isEmpty())
            || (target == MigrationTarget::LeviLamina && server.leviLamina.isEmpty())) {
            plan.incompatiblePlugins.append(QStringLiteral("%1 (%2)").arg(plugin.name, plugin.type));
        }
    }

    auto targetPreview = server;
    targetPreview.minecraft = plan.targetBedrock;
    const auto packs = content::installedPacks(targetPreview);
    for (const auto &pack : packs)
        plan.compatiblePacks.append(QStringLiteral("%1 %2 · %3").arg(pack.name, pack.version, content::packStatus(pack)));

    const auto props = content::pathWithoutLinks(server.directory, "server.properties")
        ? readServerProperties(server.directory) : ServerProperties{};
    for (const auto &key : {QStringLiteral("transport"), QStringLiteral("server-port"),
                            QStringLiteral("online-mode"), QStringLiteral("allow-list")}) {
        if (props.contains(key))
            plan.configurationNotes.append(QStringLiteral("%1=%2").arg(key, props.value(key).left(120)));
    }

    plan.rollbackNote = tr("Source directory stays unmodified. Validate staged target in an isolated folder and roll back by deleting the staged copy or restarting the original server.");
    plan.eligible = !plan.downgradeBlocked && !server.directory.isEmpty() && QFileInfo(server.directory).isDir();
#ifndef Q_OS_WIN
    if (target == MigrationTarget::LeviLamina) plan.eligible = false;
#endif
    return plan;
}

MigrationStageResult stageLoaderMigration(const ServerDefinition &server, const MigrationPlan &plan,
                                          const QString &stagingDirectory)
{
    MigrationStageResult result;
    result.stagingDirectory = QDir::cleanPath(stagingDirectory);
    if (plan.downgradeBlocked || !plan.eligible) {
        result.error = plan.blockers.isEmpty() ? tr("Migration plan is not eligible.") : plan.blockers.join(' ');
        return result;
    }
    const QString srcClean = QDir::cleanPath(QFileInfo(server.directory).absoluteFilePath());
    const QString dstClean = QDir::cleanPath(QFileInfo(stagingDirectory).absoluteFilePath());
    if (dstClean.isEmpty() || dstClean == srcClean || dstClean.startsWith(srcClean + '/')) {
        result.error = tr("Staging directory must be a separate isolated directory outside the live source server.");
        return result;
    }
    if (!QDir().mkpath(dstClean)) {
        result.error = tr("Could not create staging directory.");
        return result;
    }

    QString copyErr;
    for (const auto &cfg : {QStringLiteral("server.properties"), QStringLiteral("allowlist.json"), QStringLiteral("permissions.json")}) {
        const QString srcCfg = QDir(srcClean).filePath(cfg);
        if (content::pathWithoutLinks(server.directory, cfg) && QFileInfo(srcCfg).isFile()) {
            const QString dstCfg = QDir(dstClean).filePath(cfg);
            QFile::remove(dstCfg);
            if (!QFile::copy(srcCfg, dstCfg)) {
                result.error = tr("Failed to stage configuration file %1.").arg(cfg);
                return result;
            }
            result.copiedFiles.append(cfg);
        }
    }
    if (content::pathWithoutLinks(server.directory, "worlds") && QFileInfo(QDir(srcClean).filePath("worlds")).isDir()) {
        if (!copyDirectorySafe(QDir(srcClean).filePath("worlds"), QDir(dstClean).filePath("worlds"),
                               srcClean, result.copiedFiles, copyErr)) {
            result.error = copyErr;
            return result;
        }
    }
    for (const auto &incompatible : plan.incompatiblePlugins)
        result.skippedIncompatibleFiles.append(incompatible);

    QJsonObject hashes;
    for (const auto &rel : result.copiedFiles) {
        const auto bytes = content::boundedRead(QDir(dstClean).filePath(rel), 16 * 1024 * 1024);
        if (!bytes.isEmpty())
            hashes.insert(rel, QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
    }

    const QString metaDir = QDir(dstClean).filePath(".endstone-manager-migration");
    if (!QDir().mkpath(metaDir)) {
        result.error = tr("Could not create migration metadata directory.");
        return result;
    }
    result.receiptPath = QDir(metaDir).filePath("receipt.json");
    const QByteArray payload = QJsonDocument(QJsonObject{
        {"schemaVersion", 1},
        {"createdAtUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"sourceDirectory", srcClean},
        {"sourceLoader", plan.sourceLoader},
        {"targetLoader", plan.targetLoader},
        {"sourceBedrock", plan.sourceBedrock},
        {"targetBedrock", plan.targetBedrock},
        {"copiedFiles", QJsonArray::fromStringList(result.copiedFiles)},
        {"skippedIncompatiblePlugins", QJsonArray::fromStringList(result.skippedIncompatibleFiles)},
        {"sha256", hashes}
    }).toJson(QJsonDocument::Indented);
    if (!content::saveBytes(result.receiptPath, payload)) {
        result.error = tr("Failed to write migration receipt.");
        return result;
    }
    result.ok = true;
    return result;
}

QString rollbackLoaderMigration(const QString &stagingDirectory)
{
    if (stagingDirectory.isEmpty())
        return tr("Staging directory is required.");
    const QString clean = QDir::cleanPath(stagingDirectory);
    if (!content::pathWithoutLinks(clean, ".endstone-manager-migration/receipt.json"))
        return tr("Staging directory does not contain a valid migration receipt; refusing destructive rollback.");
    QDir dir(clean);
    if (!dir.removeRecursively())
        return tr("Failed to clean staged migration directory.");
    return {};
}

QString loaderMigrationReport(const ServerDefinition &server)
{
    const bool fromLevi = !server.leviLamina.isEmpty();
    if (!fromLevi && server.endstone.isEmpty())
        return tr("The source loader is unknown. Verify and register its runtime before planning a migration.");
    const auto endstone = ServerInstaller::recommendedRelease();
    const auto targetLoader = fromLevi ? tr("Endstone %1").arg(endstone.version) : tr("LeviLamina 26.60.14 (Windows x64)");
    auto target = server;
    target.minecraft = fromLevi ? endstone.minecraft : QStringLiteral("1.26.60.6");
    const auto sourceVersion = content::engineVersion(server.minecraft);
    const auto targetVersion = content::engineVersion(target.minecraft);
    QStringList summary{tr("Source: %1").arg(versionSummary(server)), tr("Target: %1 · Bedrock %2").arg(targetLoader, target.minecraft)};
    if (sourceVersion.isNull())
        summary.append(tr("Verify the source Bedrock build before moving any world."));
    else if (sourceVersion > targetVersion)
        summary.append(tr("Blocked: the target is older than the source Bedrock version. Keep the source world and backups."));
    else
        summary.append(tr("Worlds still require verification in a separate target directory."));
#ifndef Q_OS_WIN
    if (!fromLevi) summary.append(tr("The reviewed LeviLamina build requires Windows x64."));
#endif
    summary.append(tr("\nPlugins and mods"));
    const auto plugins = content::installedPlugins(server, {});
    for (const auto &plugin : plugins.first(qMin<qsizetype>(plugins.size(), 40))) {
        summary.append(tr("%1 %2 · %3").arg(plugin.name, plugin.version, plugin.type));
        if (!plugin.requiresPlugins.isEmpty())
            summary.append(tr("  Dependencies: %1").arg(plugin.requiresPlugins.join(", ")));
    }
    if (plugins.size() > 40) summary.append(tr("Showing 40 of %1 installed packages.").arg(plugins.size()));
    if (plugins.isEmpty()) summary.append(tr("No source plugin or mod manifests were found."));
    summary.append(tr("Stage target-compatible packages individually. Native extensions need their loader's ABI."));

    summary.append(tr("\nAdd-ons and worlds"));
    const auto packs = content::installedPacks(target);
    for (const auto &pack : packs.first(qMin<qsizetype>(packs.size(), 40))) {
        summary.append(tr("%1 %2 · target manifest check: %3").arg(pack.name, pack.version, content::packStatus(pack)));
        if (!pack.scripts.isEmpty())
            summary.append(tr("  Script API behavior requires a runtime test."));
    }
    if (packs.size() > 40) summary.append(tr("Showing 40 of %1 add-on manifests.").arg(packs.size()));
    summary.append(tr("World directories found: %1").arg(content::listWorlds(server.directory).size()));

    summary.append(tr("\nConfiguration"));
    const auto properties = content::pathWithoutLinks(server.directory, "server.properties") ? readServerProperties(server.directory) : ServerProperties{};
    for (const auto &key : {QStringLiteral("transport"), QStringLiteral("server-port"), QStringLiteral("server-portv6"),
                            QStringLiteral("online-mode"), QStringLiteral("allow-list"), QStringLiteral("max-players")}) {
        if (properties.contains(key)) summary.append(key + '=' + properties.value(key).left(120));
    }
    summary.append(tr("Review these settings for the target. Keep loader-specific configurations with their original runtime."));
    summary.append(tr("\nRollback"));
    summary.append(tr("Create and verify a full backup while the source is stopped. Restore a copy into a separate target directory. "
                      "Validate startup, content and shutdown there before switching. For rollback, start the original runtime with its preserved world."));
    return summary.join('\n');
}
