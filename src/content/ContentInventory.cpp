#include "content/ContentInventory.hpp"
#include "marketplace/MarketplaceCache.hpp"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QStandardPaths>
#include <QtConcurrentRun>

namespace content {

QString ContentInventoryService::defaultCacheDirectory()
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(appData.isEmpty() ? QDir::tempPath() : appData).filePath(QStringLiteral("marketplace-cache"));
}

ContentInventoryService::ContentInventoryService(QObject *parent)
    : QObject(parent)
    , cacheDir_(defaultCacheDirectory())
{
    watcherDebounce_.setSingleShot(true);
    watcherDebounce_.setInterval(500);
    connect(&watcherDebounce_, &QTimer::timeout, this, [this] {
        if (!observing_ || observedServer_.id.isEmpty())
            return;
        invalidate(observedServer_.id);
        requestRefresh(observedServer_, lastCompanionPlugins_, true);
    });
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (observing_ && !observedServer_.id.isEmpty())
            watcherDebounce_.start();
    });
}

void ContentInventoryService::setCacheDirectory(const QString &cacheDir)
{
    if (!cacheDir.isEmpty())
        cacheDir_ = cacheDir;
}

const ServerInventorySnapshot *ContentInventoryService::cached(const QString &serverId) const
{
    const auto it = snapshots_.constFind(serverId);
    if (it == snapshots_.cend() || !it->valid)
        return nullptr;
    return &it.value();
}

bool ContentInventoryService::isFresh(const QString &serverId, qint64 maxAgeMs) const
{
    const auto it = snapshots_.constFind(serverId);
    if (it == snapshots_.cend() || !it->valid)
        return false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    return (now - it->scannedAtMs) <= maxAgeMs;
}

void ContentInventoryService::invalidate(const QString &serverId)
{
    const auto it = snapshots_.find(serverId);
    if (it != snapshots_.end())
        it->valid = false;
}

void ContentInventoryService::removeServer(const QString &serverId)
{
    snapshots_.remove(serverId);
    pendingRescans_.remove(serverId);
    pendingCompanion_.remove(serverId);
}

void ContentInventoryService::setActiveObservation(bool active, const ServerDefinition &def, const QJsonArray &companionPlugins)
{
    observing_ = active;
    if (active && !def.id.isEmpty()) {
        observedServer_ = def;
        lastCompanionPlugins_ = companionPlugins;
    } else if (!active) {
        watcherDebounce_.stop();
    }
    syncWatcher();
}

void ContentInventoryService::syncWatcher()
{
    if (!watcher_.directories().isEmpty())
        watcher_.removePaths(watcher_.directories());
    if (!observing_ || observedServer_.directory.isEmpty())
        return;

    const QDir base(observedServer_.directory);
    QStringList dirs;
    for (const auto &rel : QStringList{QStringLiteral("plugins"), QStringLiteral("mods"),
                                      QStringLiteral("behavior_packs"), QStringLiteral("resource_packs"),
                                      QStringLiteral("worlds")}) {
        const QString p = base.filePath(rel);
        if (QFileInfo(p).isDir())
            dirs.append(p);
    }
    if (!dirs.isEmpty())
        watcher_.addPaths(dirs);
}

void ContentInventoryService::requestRefresh(const ServerDefinition &def,
                                             const QJsonArray &companionPlugins,
                                             bool force)
{
    if (def.id.isEmpty() || def.directory.isEmpty())
        return;

    if (!force && isFresh(def.id))
        return;

    if (scanning_.contains(def.id)) {
        if (force) {
            pendingRescans_.insert(def.id, def);
            pendingCompanion_.insert(def.id, companionPlugins);
        }
        return;
    }

    startScan(def, companionPlugins);
}

void ContentInventoryService::startScan(const ServerDefinition &def, const QJsonArray &companionPlugins)
{
    const quint64 gen = ++nextGeneration_;
    ++totalScanCount_;
    scanning_.insert(def.id);
    emit snapshotStarted(def.id);

    const QString cache = cacheDir_;
    const QString serverId = def.id;

    auto *watcher = new QFutureWatcher<ServerInventorySnapshot>(this);
    connect(watcher, &QFutureWatcher<ServerInventorySnapshot>::finished, this, [this, watcher, serverId] {
        const ServerInventorySnapshot result = watcher->result();
        watcher->deleteLater();
        scanning_.remove(serverId);

        auto &slot = snapshots_[serverId];
        if (result.generation >= slot.generation)
            slot = result;

        emit snapshotReady(serverId, result.generation);

        if (pendingRescans_.contains(serverId)) {
            const ServerDefinition nextDef = pendingRescans_.take(serverId);
            const QJsonArray nextCompanion = pendingCompanion_.take(serverId);
            startScan(nextDef, nextCompanion);
        }
    });
    watcher->setFuture(QtConcurrent::run([def, companionPlugins, cache, gen] {
        return scanServerBlocking(def, companionPlugins, cache, gen);
    }));
}

ServerInventorySnapshot ContentInventoryService::scanServerBlocking(const ServerDefinition &def,
                                                                      const QJsonArray &companionPlugins,
                                                                      const QString &cacheDir,
                                                                      quint64 generation)
{
    ServerInventorySnapshot out;
    out.serverId = def.id;
    out.serverDirectory = def.directory;
    out.generation = generation;

    if (!def.directory.isEmpty()) {
        out.plugins = installedPlugins(def, companionPlugins);
        for (const auto &p : out.plugins) {
            out.pluginConfigFiles.insert(p.path, detectPluginConfigFiles(def, p));
        }

        out.packs = installedPacks(def);
        out.worlds = listWorlds(def.directory);
        for (const auto &w : out.worlds)
            out.worldsData.insert(w, worldPacks(def.directory, w));

        reconcileProvenanceReceipts(def, out.packs, out.plugins);
        out.receipts = marketplace::loadProvenanceReceipts(def.directory);
        out.classifiedPacks = classifyPacks(def, out.packs, out.receipts, out.worldsData);
        out.addonGroups = groupRelatedPacks(out.classifiedPacks);

        for (const auto &r : out.receipts) {
            if (!r.listingId.isEmpty()) out.installedPackageIds.append(r.listingId);
            if (!r.manifestUuid.isEmpty()) out.installedPackageIds.append(r.manifestUuid);
            if (!r.packageId.isEmpty()) out.installedPackageIds.append(r.packageId);
        }
        for (const auto &p : out.plugins) {
            const QString idKey = (p.packageId.isEmpty() ? p.name : p.packageId).toCaseFolded();
            if (!idKey.isEmpty()) {
                out.pluginVersions.insert(idKey, p.version);
                out.lipVersions.insert(idKey, p.version);
                out.installedPackageIds.append(p.packageId.isEmpty() ? p.name : p.packageId);
            }
        }
        for (const auto &pk : out.packs) {
            if (!pk.uuid.isEmpty()) {
                out.packVersions.insert(pk.uuid.toCaseFolded(), pk.version);
                out.installedPackageIds.append(pk.uuid);
            }
        }
    }

    if (!cacheDir.isEmpty()) {
        marketplace::MetadataCache mc(cacheDir);
        for (const auto pid : {marketplace::ProviderId::GitHubReleases,
                               marketplace::ProviderId::LeviMc,
                               marketplace::ProviderId::CurseForge,
                               marketplace::ProviderId::Bedrinth}) {
            const auto cached = mc.load(pid);
            for (const auto &l : cached.listings) {
                if (!l.id.isEmpty()) out.marketCatalog.insert(l.id.toCaseFolded(), l);
                if (!l.manifestUuid.isEmpty()) out.marketCatalog.insert(l.manifestUuid.toCaseFolded(), l);
                if (!l.lipPackageId.isEmpty()) out.marketCatalog.insert(l.lipPackageId.toCaseFolded(), l);
                if (!l.canonicalSlug.isEmpty()) out.marketCatalog.insert(l.canonicalSlug.toCaseFolded(), l);
            }
        }
    }

    out.scannedAtMs = QDateTime::currentMSecsSinceEpoch();
    out.valid = true;
    return out;
}

} // namespace content
