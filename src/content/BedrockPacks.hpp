#pragma once

#include "server/ServerDefinition.hpp"

#include <QJsonArray>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <atomic>
#include <memory>

namespace content {
enum class PackKind { Behavior, Resource, Unsupported };
enum class Finding { Warning, Experimental, Unknown, Conflict, Missing, Incompatible, Unsupported };

struct PackIssue {
    Finding finding;
    QString code, field, message;
};

struct PackDependency {
    QString uuid, module, version;
};

struct Pack {
    PackKind kind = PackKind::Unsupported;
    QString name, description, uuid, version, minimumEngine, path, world;
    QJsonValue rawVersion;
    QJsonObject manifest;
    QStringList scripts;
    QList<PackDependency> dependencies;
    QList<PackIssue> issues;
    qint64 bytes = 0;
    qint64 installed = 0;
    QString key() const { return uuid + "/" + version; }
};

struct PackImport {
    std::shared_ptr<QTemporaryDir> staging;
    QList<Pack> packs;
    QString error, source;
    QByteArray digest;
};

struct WorldPacks {
    QJsonArray behavior, resources;
    QByteArray originalBehavior, originalResources;
    bool behaviorExists = false, resourcesExist = false;
    QString error;
};

QVersionNumber engineVersion(const QString &reported);
QString packStatus(const Pack &pack);
bool packUsable(const Pack &pack);
Pack parseManifest(const QString &directory, const QString &engine);
QStringList listWorlds(const QString &serverDirectory);
WorldPacks worldPacks(const QString &serverDirectory, const QString &world);
QList<Pack> installedPacks(const ServerDefinition &server);
PackImport inspectPacks(const QString &source, const ServerDefinition &server, const std::atomic_bool *cancel = nullptr);
void analyzePacks(QList<Pack> &packs, const QList<Pack> &installed = {});
QStringList contentConflicts(const QList<Pack> &packs, const std::atomic_bool *cancel = nullptr);
QString writeWorldPacks(const ServerDefinition &server, const QString &world, const WorldPacks &changes);
QString installPacks(const ServerDefinition &server, const PackImport &source, const QString &activateWorld = {});
QString removePack(const ServerDefinition &server, const Pack &pack);
QString activatePack(WorldPacks &world, const Pack &pack, const QList<Pack> &available, bool dependencies);
bool hasPack(const QJsonArray &entries, const Pack &pack);
void clearManifestCache();
std::pair<quint64, quint64> manifestCacheStats();
}
