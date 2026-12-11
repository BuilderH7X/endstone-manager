#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>

class ServerManager;

class PlayerRecords final : public QObject {
    Q_OBJECT
public:
    struct Data {
        QHash<QString, QJsonObject> history;
        QJsonArray activity, audit;
        qint64 lastObserved = 0;
    };
    explicit PlayerRecords(ServerManager &manager);
    ~PlayerRecords() override;
    const Data *data(const QString &id) const;

signals:
    void changed(const QString &id);

private:
    void attach();
    void load(const QString &id);
    void save();
    void mark(const QString &id);
    QString filePath(const QString &id) const;
    ServerManager &manager_;
    QTimer timer_;
    QHash<QString, Data> data_;
    QSet<QString> attached_, dirty_;
};
