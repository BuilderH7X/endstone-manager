#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <deque>

class DemoServer final : public QObject {
    Q_OBJECT

public:
    enum class State { Online, Starting, Stopping, Offline };
    struct Sample { double cpu; double memory; };
    struct Log { QString timestamp; QString level; QString message; };

    explicit DemoServer(QObject *parent = nullptr);
    State state() const { return state_; }
    QString status() const;
    int players() const { return state_ == State::Online ? 8 : 0; }
    int uptime() const { return uptime_; }
    const std::deque<Sample> &samples() const { return samples_; }
    const std::deque<Log> &logs() const { return logs_; }
    void start();
    void stop();
    void restart();
    void forceStop();
    void submitCommand(QString command);

signals:
    void stateChanged();
    void metricsChanged();
    void logAdded();

private:
    void setState(State state);
    void finishTransition();
    void updateMetrics();
    void appendLog(const QString &level, const QString &message);
    State state_ = State::Online;
    int uptime_ = 16338;
    int tick_ = 0;
    bool restarting_ = false;
    QTimer heartbeat_;
    QTimer transition_;
    std::deque<Sample> samples_;
    std::deque<Log> logs_;
};
