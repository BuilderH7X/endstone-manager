#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <atomic>

namespace content {
struct ArchiveLimits {
    int entries = 12000;
    qint64 fileBytes = 256LL * 1024 * 1024;
    qint64 totalBytes = 1024LL * 1024 * 1024;
    int nesting = 2;
};

bool safeRelativePath(const QString &path);
bool ordinaryFilePath(const QString &path);
bool pathWithoutLinks(const QString &root, const QString &relative);
bool windowsX64Image(const QString &path, bool library);
bool copyTree(const QString &source, const QString &destination, QString &error,
              const std::atomic_bool *cancel = nullptr, bool pack = false);
QString extractPacks(const QString &archive, const QString &staging, const ArchiveLimits &limits = {},
                     const std::atomic_bool *cancel = nullptr);
QString extractZip(const QString &archive, const QString &emptyDirectory, const ArchiveLimits &limits,
                   const std::atomic_bool *cancel = nullptr);
QStringList zipContents(const QString &archive, QString &error, const ArchiveLimits &limits);
QString writeZip(const QString &output, const QString &root, const QStringList &paths,
                 const std::atomic_bool *cancel = nullptr);
QByteArray wheelMetadata(const QString &archive, QString &error);
QByteArray sha256File(const QString &path, qint64 maxBytes = 1024LL * 1024 * 1024);
}
