#pragma once

#include "server/ServerDefinition.hpp"

#include <QList>
#include <QMap>
#include <QStringList>

namespace content {
struct ConfigFile {
    QByteArray original;
    bool exists = false;
    QString error;
};

struct DuplicateKeyFinding {
    QString key;
    QList<int> lineNumbers;
    QStringList values;
};

ConfigFile readConfig(const QString &root, const QString &relative, bool allowMissing = false);
ServerProperties properties(const QByteArray &data);
QList<DuplicateKeyFinding> findDuplicateKeys(const QByteArray &data);
QByteArray deduplicateKeys(const QByteArray &data, const QMap<QString, QString> &resolvedValues);
QByteArray patchProperties(const QByteArray &data, const ServerProperties &changes);
QString validateConfig(const QString &relative, const QByteArray &data);
QString commitConfig(const ServerDefinition &server, const QString &relative,
                     const ConfigFile &original, const QByteArray &updated);
QString maskedPreview(const QByteArray &data);
bool isValidUdpPortSpec(const QString &spec);
bool isValidLiteralIp(const QString &value);
}
