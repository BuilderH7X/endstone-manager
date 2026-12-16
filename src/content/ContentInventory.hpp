#pragma once

#include "content/BedrockPacks.hpp"
#include "content/ContentProvenance.hpp"
#include "content/Plugins.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "server/ServerDefinition.hpp"

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

namespace content {

struct ServerInventorySnapshot {
    QString serverId;
    QString serverDirectory;
    quint64 generation = 0;
    qint64 scannedAtMs = 0;
    bool valid = false;

    QList<PluginInfo> plugins;
    QHash<QString, QStringList> pluginConfigFiles; // keyed by plugin.path
    QList<Pack> packs;
    QList<ClassifiedPack> classifiedPacks;
    QList<AddonGroup> addonGroups;
    QStringList worlds;
    QHash<QString, WorldPacks> worldsData;
    QList<marketplace::ProvenanceReceipt> receipts;
    QHash<QString, marketplace::MarketplaceListing> marketCatalog;

    QStringList installedPackageIds;
    QHash<QString, QString> pluginVersions;
    QHash<QString, QString> packVersions;
    QHash<QString, QString> lipVersions;
};

class ContentInventoryService final : public QObject {
    Q_OBJECT
public:
    explicit ContentInventoryService(QObject *parent = nullptr);

    static QString defaultCacheDirectory();
    void setCacheDirectory(const QString &cacheDir);
    QString cacheDirectory() const { return cacheDir_; }

    const ServerInventorySnapshot *cached(const QString &serverId) const;
    bool isFresh(const QString &serverId, qint64 maxAgeMs = 30000) const;
    bool isScanning(const QString &serverId) const { return scanning_.contains(serverId); }

    void requestRefresh(const ServerDefinition &def,
                        const QJsonArray &companionPlugins = {},
                        bool force = false);
    void invalidate(const QString &serverId);
    void removeServer(const QString &serverId);

    void setActiveObservation(bool active, const ServerDefinition &def = {}, const QJsonArray &companionPlugins = {});

    int totalScanCount() const { return totalScanCount_; }

    static ServerInventorySnapshot scanServerBlocking(const ServerDefinition &def,
                                                      const QJsonArray &companionPlugins,
                                                      const QString &cacheDir,
                                                      quint64 generation);

signals:
    void snapshotStarted(const QString &serverId);
    void snapshotReady(const QString &serverId, quint64 generation);

private:
    void startScan(const ServerDefinition &def, const QJsonArray &companionPlugins);
    void syncWatcher();

    QString cacheDir_;
    quint64 nextGeneration_ = 0;
    int totalScanCount_ = 0;
    bool observing_ = false;
    ServerDefinition observedServer_;
    QJsonArray lastCompanionPlugins_;

    QHash<QString, ServerInventorySnapshot> snapshots_;
    QSet<QString> scanning_;
    QHash<QString, ServerDefinition> pendingRescans_;
    QHash<QString, QJsonArray> pendingCompanion_;

    QFileSystemWatcher watcher_;
    QTimer watcherDebounce_;
};

} // namespace content
