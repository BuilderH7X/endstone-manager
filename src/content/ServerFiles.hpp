#pragma once

#include "server/ServerDefinition.hpp"

#include <QFileInfo>
#include <atomic>

namespace content {
enum class FileAction { CreateFile, CreateFolder, Copy, Move, Rename, Duplicate, Remove, Import, Export, Compress, Extract };

bool fileAccess(const ServerDefinition &server, const QString &relative);
QFileInfoList serverFiles(const ServerDefinition &server, const QString &directory);
bool textFile(const QString &path);
QString editServerFile(const ServerDefinition &server, const QString &path, const QByteArray &original,
                       const QByteArray &updated, bool saveAs = false);
QString changeServerFiles(const ServerDefinition &server, FileAction action, const QStringList &paths,
                          const QString &destination, const std::atomic_bool *cancel = nullptr);
}
