#pragma once

#include "server/ServerDefinition.hpp"

#include <QJsonArray>
#include <atomic>
#include <functional>

namespace content {
enum class BackupKind { Server, World, Configuration, Custom, Database };
enum class BackupCheck { Quick, Full, RecoverFiles };

struct BackupRequest {
    BackupKind kind = BackupKind::Server;
    QStringList selections;
    QString description, trigger = "Manual";
    int compression = 3;
    bool logs = false;
    bool liveSnapshot = false;
};

struct BackupResult {
    QString id, error;
};

struct BackupRetention {
    int latest = 7, days = 0, daily = 7, weekly = 4, monthly = 3;
    qint64 maxBytes = 0;
};

class BackupRepository {
public:
    using Progress = std::function<void(const QString &)>;
    explicit BackupRepository(QString directory);
    QString directory() const { return directory_; }
    static QString defaultDirectory(const QString &managerData, const QString &serverId);
    QJsonArray backups(const QString &serverId, QString *error = nullptr) const;
    QJsonObject manifest(const QString &id, QString &error) const;
    BackupResult create(const ServerDefinition &server, const BackupRequest &request,
                        const std::atomic_bool *cancel = nullptr, const Progress &progress = {}) const;
    QString verify(const QString &id, BackupCheck mode, const std::atomic_bool *cancel = nullptr) const;
    QString restore(const QString &id, const ServerDefinition &server, const QStringList &paths = {},
                    const std::atomic_bool *cancel = nullptr, const Progress &progress = {}) const;
    QString exportData(const QString &id, const QString &destination, const QStringList &paths = {},
                       const std::atomic_bool *cancel = nullptr) const;
    BackupResult importData(const ServerDefinition &server, const QString &source,
                           const std::atomic_bool *cancel = nullptr) const;
    QString update(const QString &id, const QString &description, bool pinned) const;
    QString remove(const QString &id) const;
    QStringList retention(const QString &serverId, const BackupRetention &policy, bool apply, QString &error) const;

private:
    QString directory_;
};
}
