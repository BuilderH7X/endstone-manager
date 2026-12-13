#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QMap>
#include <QStringList>

using ServerProperties = QMap<QString, QString>;

struct ServerDefinition {
    QString id, name, description, icon, directory, endstone, minecraft, executable, workingDirectory;
    QString runtime; // Python selected for a manager-installed environment.
    QString leviLamina;
    QString address;
    QString addressWithPort() const;
    QStringList arguments;
    QMap<QString, QString> environment;
    int port = 19132, ipv6Port = 19133;
    int startupSeconds = 180, shutdownSeconds = 45;
    bool autoRestart = false;
    int restartSeconds = 5, restartLimit = 3;
    QDateTime created, lastStarted;
    QStringList crashHistory;

    QJsonObject toJson() const;
    static ServerDefinition fromJson(const QJsonObject &object);
};

QString canonicalServerPath(const QString &path);
QString serverPathKey(const QString &path);
ServerProperties readServerProperties(const QString &directory);
QString writeServerProperties(const QString &directory, const ServerProperties &changes);
QString checkServerProperties(const ServerProperties &properties);
QString versionSummary(const ServerDefinition &server);
QString formatUptime(qint64 seconds);
