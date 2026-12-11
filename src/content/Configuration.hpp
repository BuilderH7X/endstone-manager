#pragma once

#include "server/ServerDefinition.hpp"

namespace content {
struct ConfigFile {
    QByteArray original;
    bool exists = false;
    QString error;
};

ConfigFile readConfig(const QString &root, const QString &relative, bool allowMissing = false);
ServerProperties properties(const QByteArray &data);
QByteArray patchProperties(const QByteArray &data, const ServerProperties &changes);
QString validateConfig(const QString &relative, const QByteArray &data);
QString commitConfig(const ServerDefinition &server, const QString &relative,
                     const ConfigFile &original, const QByteArray &updated);
QString maskedPreview(const QByteArray &data);
}
