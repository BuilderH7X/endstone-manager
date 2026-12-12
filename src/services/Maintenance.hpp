#pragma once

#include "content/Backups.hpp"
#include "content/WorldDatabase.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QTimeZone>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

class ServerManager;
class ServerProcess;
class MonitoringService;

class Maintenance final : public QObject {
    Q_OBJECT
public:
    Maintenance(ServerManager &servers, MonitoringService &monitor);
    ~Maintenance() override;

    static QDateTime nextOccurrence(const QJsonObject &task, const QDateTime &after);
    QJsonArray tasks() const { return tasks_; }
    QJsonArray history() const { return history_; }
    bool busy() const { return !active_.isEmpty(); }
    bool paused() const { return paused_; }
    void setPaused(bool value);
    QString repository(const QString &server) const;
    QString setRepository(const QString &server, const QString &path);
    content::BackupRetention retention(const QString &server) const;
    QString setRetention(const QString &server, const content::BackupRetention &value);
    QString saveTask(QJsonObject task);
    QString removeTask(const QString &id);
    QString runTask(const QString &id);
    QString runManual(QJsonObject task);
    void cancel(const QString &server);
    QPair<int, QString> databaseProgress(const QString &server) const;
    void advance(const QDateTime &now);
    QString summary(const QString &server) const;

signals:
    void changed();
    void event(const QString &server, const QString &message);
    void operationFeedback(const QString &server, const QString &action, bool started, bool succeeded);
    void databaseProgressChanged(const QString &server, int percent);

private:
    enum class Step { Announcing, Stopping, Working, Starting, Sending, Holding, Copying, Resuming };
    struct Run {
        QJsonObject task;
        QString execution, backupId;
        Step step = Step::Working;
        QElapsedTimer timer;
        std::shared_ptr<std::atomic_bool> cancel = std::make_shared<std::atomic_bool>(false);
        int command = 0;
        bool wasOnline = false, disk = false, reserved = false;
        bool companion = false;
        QString database, snapshotError;
        std::shared_ptr<QTemporaryDir> snapshot;
        quint64 saveSession = 0, saveSequence = 0, consoleDrops = 0, resumeSequence = 0;
        qint64 saveDeadline = 0, holdMs = -1;
        int percent = -1, samples = 0;
        std::optional<double> minTps, peakMspt;
        QString snapshotStatus;
        bool resumeSent = false;
        bool sawHold = false, sawReady = false;
    };
    struct Threshold { qint64 since = -1, fired = -1; bool latched = false; };
    QString persist() const;
    QString invoke(const QJsonObject &task, const QDateTime &scheduled, bool manual);
    void work(const QString &server);
    void tickSnapshot(ServerProcess &server, const std::shared_ptr<Run> &run);
    void resumeSnapshot(ServerProcess &server, const std::shared_ptr<Run> &run, const QString &error);
    void snapshotProgress(const QString &server, Run &run, int percent, const QString &text,
                          const char *code, const char *diagnostic);
    void start(const QString &server);
    void finish(const QString &server, const QString &status, const QString &detail = {});
    void tickRuns();
    bool ready(const QJsonObject &task, ServerProcess &server) const;
    bool triggered(const QJsonObject &task, ServerProcess &server);
    void attach();

    ServerManager &servers_;
    MonitoringService &monitor_;
    QString config_;
    QJsonArray tasks_, history_;
    QJsonObject repositories_;
    QHash<QString, std::shared_ptr<Run>> active_;
    QHash<QString, Threshold> thresholds_;
    QHash<QString, QPair<quint64, int>> observed_;
    QSet<QString> attached_;
    QTimer clock_;
    int diskJobs_ = 0;
    bool paused_ = false;
};
