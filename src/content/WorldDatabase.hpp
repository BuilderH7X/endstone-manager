#pragma once

#include "server/ServerDefinition.hpp"
#include <QMap>
#include <QString>
#include <atomic>

namespace content {
struct LiveBackupEligibility {
    bool supported = false;
    QString loaderName;
    QString reason;
    QString safeAlternative;
};

LiveBackupEligibility liveBackupEligibility(const ServerDefinition &server);
QString activeWorldDatabase(const QString &server);
using SnapshotFiles = QMap<QString, qint64>;
SnapshotFiles parseDatabaseSnapshot(const QString &database, QStringView listing);
QString stageDatabaseSnapshot(const QString &server, const QString &staging, const QString &database,
                              const SnapshotFiles &files, const std::atomic_bool &cancel);
bool validWorldDatabase(const QString &directory, const QString &relative);
}
