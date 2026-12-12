#pragma once

#include "server/ServerProcess.hpp"

#include <QHash>
#include <QSet>

class ServerManager final : public QObject {
    Q_OBJECT
public:
    explicit ServerManager(QString dataDirectory = {}, QObject *parent = nullptr);
    QList<ServerProcess *> servers() const { return servers_.values(); }
    ServerProcess *find(const QString &id) const { return servers_.value(id); }
    ServerProcess *active() const { return find(activeId_); }
    void select(const QString &id);
    QString validateDirectory(const QString &directory, const QString &exceptId = {}) const;
    QString store(ServerDefinition definition, QString *savedId = nullptr);
    QString remove(const QString &id);
    QString error() const { return error_; }
    QString dataDirectory() const { return directory_; }
    bool busy() const;
    bool reserveMaintenance(const QString &id);
    void releaseMaintenance(const QString &id);
    bool maintenanceReserved(const QString &id) const { return maintenance_.contains(id); }
    void stopAll();
    static bool directoryInUse(const QString &directory);

signals:
    void changed();
    void activeChanged();
    void activityChanged();
    void gameplayChanged(ServerProcess *server);
    void message(const QString &text);
    void decisionRequired(ServerProcess *server);
    void shutdownTimedOut(ServerProcess *server);

private:
    void attach(ServerDefinition definition);
    QString write() const;
    QString launchError(const ServerProcess &server) const;
    QHash<QString, ServerProcess *> servers_;
    QSet<QString> maintenance_;
    QString directory_, activeId_, error_;
    std::unique_ptr<QLockFile> lock_;
};
