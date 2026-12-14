#include "services/LoaderMigration.hpp"
#include "services/ServerInstaller.hpp"
#include "content/BedrockPacks.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"

#include <QCoreApplication>

namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("LoaderMigration", text);
}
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
