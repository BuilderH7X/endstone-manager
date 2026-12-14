#pragma once

#include "content/BedrockPacks.hpp"

namespace content {
struct BedrockWorld {
    QString directory, name, gameMode, difficulty, warning;
    QDateTime modified;
    quint64 size = 0;
    bool active = false;
    int behaviors = 0, resources = 0, snapshots = 0;
};

enum class WorldAction { Import, Export, Duplicate, Rename, Activate, Snapshot, Restore, Remove, ConfigureNew };
bool isBedrockWorldDirectory(const QString &directory);
QList<BedrockWorld> discoverWorlds(const ServerDefinition &server, const std::atomic_bool *cancel = nullptr);
QStringList worldSnapshots(const ServerDefinition &server, const QString &name);
QStringList worldPackWarnings(const ServerDefinition &server, const QString &name, bool localOnly = false);
QString changeWorld(const ServerDefinition &server, WorldAction action, const QString &name, const QString &target = {},
                   const ServerProperties &generation = {}, const std::atomic_bool *cancel = nullptr);
}
