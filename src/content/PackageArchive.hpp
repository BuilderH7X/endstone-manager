#pragma once

#include <QByteArray>
#include <QString>
#include <atomic>

namespace content {
struct ArchiveLimits {
    int entries = 12000;
    qint64 fileBytes = 256LL * 1024 * 1024;
    qint64 totalBytes = 1024LL * 1024 * 1024;
    int nesting = 2;
};

bool safeRelativePath(const QString &path);
bool pathWithoutLinks(const QString &root, const QString &relative);
bool copyTree(const QString &source, const QString &destination, QString &error,
              const std::atomic_bool *cancel = nullptr, bool pack = false);
QString extractPacks(const QString &archive, const QString &staging, const ArchiveLimits &limits = {},
                     const std::atomic_bool *cancel = nullptr);
QByteArray wheelMetadata(const QString &archive, QString &error);
QByteArray sha256File(const QString &path, qint64 maxBytes = 1024LL * 1024 * 1024);
}
