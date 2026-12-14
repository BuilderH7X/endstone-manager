#pragma once

#include "server/ServerDefinition.hpp"

#include <QJsonArray>
#include <QVersionNumber>

namespace content {
struct PluginInfo {
    QString path, name, version, description, author, api, source, type, compatibility, status;
    QByteArray hash;
    QStringList requiresPlugins, optionalPlugins, packages, imports, warnings;
    QString error, packageId;
    qint64 size = 0;
    bool disabled = false, protectedPlugin = false;
};

PluginInfo inspectPlugin(const QString &path, const ServerDefinition &server, bool hash = true);
QList<PluginInfo> installedPlugins(const ServerDefinition &server, const QJsonArray &loaded);
QString installPlugin(const ServerDefinition &server, const PluginInfo &preview, const QString &replace, const QString &source);
QString changePlugin(const ServerDefinition &server, const PluginInfo &plugin, bool remove);
}
