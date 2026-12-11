#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QLockFile>
#include <QString>
#include <memory>

namespace content {
std::unique_ptr<QLockFile> lockOfflineDirectory(const QString &root);
bool saveBytes(const QString &file, const QByteArray &bytes);
QByteArray boundedRead(const QString &file, qint64 limit);

// All mutations go through the same offline lock used by the normal server launcher.
class Transaction {
public:
    explicit Transaction(const QString &root, const QString &description);
    ~Transaction();
    QString error() const { return error_; }
    QString directory() const { return directory_; }
    QString relative(const QString &path) const;
    bool replaceFile(const QString &relativePath, const QByteArray &bytes);
    bool replaceFromStage(const QString &source, const QString &destination);
    bool remove(const QString &path);
    bool move(const QString &source, const QString &destination);
    QString commit();
    QString backupWorld(const QString &relativeWorld);

    static QString recover(const QString &root);
    static bool needsRecovery(const QString &root);
    static QString rollbackLatest(const QString &root);
    static QJsonArray history(const QString &root);

private:
    bool append(const QString &from, const QString &to);
    QString root_, directory_, error_;
    QJsonObject journal_;
    QJsonArray moves_;
    std::unique_ptr<QLockFile> lock_;
    bool started_ = false;
};
}
