#pragma once

#include "platform/ProcessTree.hpp"
#include "platform/WindowsResources.hpp"
#include "server/ServerDefinition.hpp"
#include "server/BedrockQuery.hpp"
#include "console/ConsolePreferences.hpp"
#include "console/LogEntry.hpp"
#include "console/LogWriter.hpp"
#include "ipc/CompanionConnection.hpp"
#include "ipc/OptimizerConnection.hpp"

#include <QElapsedTimer>
#include <QLockFile>
#include <QProcess>
#include <QTimer>
#include <deque>
#include <memory>
#include <optional>

class ServerProcess final : public QObject {
    Q_OBJECT
public:
    enum class State { Offline, Installing, Starting, Online, Stopping, Restarting, Crashed, Error };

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
    bool canStop() const { return state_ == State::Online || state_ == State::Starting || (launcherRestart_ && !userStop_); }
    bool canRestart() const { return state_ == State::Online || state_ == State::Crashed; }
    bool promptPending() const { return !prompt_.isEmpty(); }
    QString prompt() const { return prompt_; }
    bool retryPending() const { return retry_.isActive(); }
    quint64 automaticRestarts() const { return automaticRestarts_; }
    const std::deque<LogPtr> &logs() const { return logs_; }
    quint64 sequence() const { return sequence_; }
    quint64 session() const { return session_; }
    CompanionConnection &companion() { return companion_; }
    OptimizerConnection &optimizer() { return optimizer_; }
    BedrockQuery &bedrockQuery() { return bedrockQuery_; }
    qint64 sessionDurationMs() const { return sessionClock_.isValid() ? sessionClock_.elapsed() : lastSessionMs_; }
    JobResourceQuery resourceQuery() const { return tree_.resourceQuery(); }
    quint64 evicted() const { return evicted_; }
    quint64 warnings() const { return warnings_; }
    quint64 errors() const { return errors_; }
    quint64 captureDrops() const { return captureDrops_; }
    qsizetype logBytes() const { return logBytes_; }
    LogWriter::Status diskStatus() const { return writer_.status(); }
    QString logDirectory() const;
    void setConsolePreferences(const ConsolePreferences &preferences);

    void start();
    void stop();
    void restart();
    void forceStop();
    void cancelRetry();
    void answerPrompt(bool accepted);
    bool submitCommand(QString command, bool echoCommand = true);
    bool beginDatabaseSnapshot();
    void endDatabaseSnapshot();
    void recoverDatabaseSaving();
    bool snapshotCommand(const QString &command);
    static QString bedrockMessage(QString text);
    quint64 snapshotLineDrops() const { return snapshotLineDrops_; }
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
    void queueOutput(QByteArray bytes, QByteArray &queue, qsizetype &offset);
    void drainOutput();
    void handleLine(QString line, const QString &source);
    void inspectPrompt(const QByteArray &pending);
    void finished(int code, QProcess::ExitStatus exit);
    void scheduleRetry();
    bool sendLine(const QString &line);
    void gracefulStop(bool restartAfter);
    void cleanup();
    void flushDiskLog();

    ServerDefinition definition_;
    ProcessTree tree_;
    QProcess process_;
    std::unique_ptr<QLockFile> directoryLock_;
    QTimer timeout_, retry_, heartbeat_, batch_, diskTimer_, captureTimer_, snapshotRecovery_;
    CompanionConnection companion_;
    OptimizerConnection optimizer_;
    BedrockQuery bedrockQuery_;
    QElapsedTimer onlineSince_;
    std::deque<LogPtr> logs_;
    ConsolePreferences console_ = ConsolePreferences::load();
    LogWriter writer_;
    qsizetype logBytes_ = 0;
    QByteArray stdout_, stderr_;
    QByteArray outQueue_, errQueue_;
    qsizetype outOffset_ = 0, errOffset_ = 0;
    std::optional<std::pair<int, QProcess::ExitStatus>> pendingExit_;
    QByteArray diskBuffer_;
    QDate diskDate_;
    quint64 diskEntries_ = 0;
    QString detail_, prompt_, startupFailure_;
    quint64 snapshotLineDrops_ = 0;
    int resumeRetries_ = 0;
    bool snapshotActive_ = false;
    State state_ = State::Offline;
    bool userStop_ = false, restartAfter_ = false, ready_ = false, promptHandled_ = false;
    bool forceRequested_ = false, promptDeclined_ = false, launcherRestart_ = false;
    int attempts_ = 0, exitCode_ = 0;
    quint64 sequence_ = 0, session_ = 0, evicted_ = 0;
    quint64 warnings_ = 0, errors_ = 0;
    quint64 captureDrops_ = 0, reportedCaptureDrops_ = 0;
    quint64 automaticRestarts_ = 0;
    QElapsedTimer sessionClock_;
    qint64 lastSessionMs_ = 0;
    std::function<QString()> launchGuard_;
};
