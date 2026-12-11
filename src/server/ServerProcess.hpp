#pragma once

#include "platform/ProcessTree.hpp"
#include "server/ServerDefinition.hpp"

#include <QElapsedTimer>
#include <QLockFile>
#include <QProcess>
#include <QTimer>
#include <deque>
#include <memory>

class ServerProcess final : public QObject {
    Q_OBJECT
public:
    enum class State { Offline, Installing, Starting, Online, Stopping, Restarting, Crashed, Error };
    struct Log { quint64 sequence; QString timestamp, level, message; };

    explicit ServerProcess(ServerDefinition definition, QObject *parent = nullptr);
    ~ServerProcess() override;
    const ServerDefinition &definition() const { return definition_; }
    void replaceDefinition(ServerDefinition definition);
    State state() const { return state_; }
    QString status() const;
    QString detail() const { return detail_; }
    qint64 uptime() const { return onlineSince_.isValid() ? onlineSince_.elapsed() / 1000 : 0; }
    qint64 pid() const { return process_.processId(); }
    int exitCode() const { return exitCode_; }
    bool running() const { return process_.state() != QProcess::NotRunning; }
    bool busy() const;
    bool canStart() const { return !busy(); }
    bool canStop() const { return state_ == State::Online || state_ == State::Starting; }
    bool canRestart() const { return state_ == State::Online || state_ == State::Crashed; }
    bool promptPending() const { return !prompt_.isEmpty(); }
    QString prompt() const { return prompt_; }
    bool retryPending() const { return retry_.isActive(); }
    const std::deque<Log> &logs() const { return logs_; }

    void start();
    void stop();
    void restart();
    void forceStop();
    void cancelRetry();
    void answerPrompt(bool accepted);
    void submitCommand(QString command);
    void setInstalling(bool installing);
    void record(const QString &level, const QString &message);
    void setLaunchGuard(std::function<QString()> guard) { launchGuard_ = std::move(guard); }

signals:
    void stateChanged();
    void tick();
    void logsChanged();
    void metadataChanged();
    void decisionRequired();
    void shutdownTimedOut();

private:
    void begin();
    void setState(State state, const QString &detail = {});
    void readOutput(QByteArray bytes, QByteArray &pending, const QString &source);
    void handleLine(QString line, const QString &source);
    void inspectPrompt(const QByteArray &pending);
    void finished(int code, QProcess::ExitStatus exit);
    void scheduleRetry();
    void sendLine(const QString &line);
    void gracefulStop(bool restartAfter);
    void cleanup();
    void flushDiskLog();

    ServerDefinition definition_;
    ProcessTree tree_;
    QProcess process_;
    std::unique_ptr<QLockFile> directoryLock_;
    QTimer timeout_, retry_, heartbeat_, batch_, diskTimer_;
    QElapsedTimer onlineSince_;
    std::deque<Log> logs_;
    QByteArray stdout_, stderr_;
    QByteArray diskBuffer_;
    QString detail_, prompt_;
    State state_ = State::Offline;
    bool userStop_ = false, restartAfter_ = false, ready_ = false, promptHandled_ = false;
    bool forceRequested_ = false, promptDeclined_ = false;
    int attempts_ = 0, exitCode_ = 0;
    quint64 sequence_ = 0;
    std::function<QString()> launchGuard_;
};
