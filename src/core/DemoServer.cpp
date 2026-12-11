#include "core/DemoServer.hpp"

#include <QTime>
#include <cmath>

namespace {
DemoServer::Sample previewSample(int tick)
{
    return {12.0 + 5.0 * std::sin(tick * 0.38) + 2.8 * std::sin(tick * 1.47),
            1.8 + 0.13 * std::sin(tick * 0.12) + 0.027 * std::sin(tick * 0.7)};
}
}

DemoServer::DemoServer(QObject *parent) : QObject(parent)
{
    for (int i = -59; i <= 0; ++i)
        samples_.push_back(previewSample(i));
    logs_ = {{"11:17:01", "INFO", "Endstone initialized."},
             {"11:17:02", "INFO", "Loading plugins..."},
             {"11:17:03", "INFO", "Server started."},
             {"11:17:05", "INFO", "Player connected."}};
    transition_.setSingleShot(true);
    transition_.setInterval(850);
    connect(&transition_, &QTimer::timeout, this, &DemoServer::finishTransition);
    connect(&heartbeat_, &QTimer::timeout, this, &DemoServer::updateMetrics);
    heartbeat_.start(1000);
}

QString DemoServer::status() const
{
    switch (state_) {
    case State::Online: return tr("Online");
    case State::Starting: return tr("Starting");
    case State::Stopping: return tr("Stopping");
    case State::Offline: return tr("Offline");
    }
    Q_UNREACHABLE();
}

void DemoServer::start()
{
    if (state_ != State::Offline)
        return;
    setState(State::Starting);
    appendLog("INFO", tr("Starting the demo server..."));
    transition_.start();
}

void DemoServer::stop()
{
    if (state_ != State::Online)
        return;
    setState(State::Stopping);
    appendLog("INFO", tr("Stopping the demo server..."));
    transition_.start();
}

void DemoServer::restart()
{
    if (state_ != State::Online)
        return;
    restarting_ = true;
    stop();
}

void DemoServer::forceStop()
{
    if (state_ == State::Offline)
        return;
    transition_.stop();
    restarting_ = false;
    setState(State::Offline);
    appendLog("WARN", tr("Demo server force-stopped."));
}

void DemoServer::submitCommand(QString command)
{
    command = command.trimmed();
    if (command.isEmpty() || state_ != State::Online)
        return;
    appendLog("CMD", command);
    appendLog("INFO", tr("Demo command captured."));
}

void DemoServer::setState(State state)
{
    state_ = state;
    if (state == State::Offline)
        uptime_ = 0;
    emit stateChanged();
    emit metricsChanged();
}

void DemoServer::finishTransition()
{
    if (state_ == State::Starting) {
        setState(State::Online);
        appendLog("INFO", tr("Demo server started."));
    } else if (state_ == State::Stopping) {
        setState(State::Offline);
        appendLog("INFO", tr("Demo server stopped."));
        if (restarting_) {
            restarting_ = false;
            start();
        }
    }
}

void DemoServer::updateMetrics()
{
    const bool online = state_ == State::Online;
    if (online)
        ++uptime_;
    ++tick_;
    samples_.pop_front();
    samples_.push_back(online ? previewSample(tick_) : Sample{0, 0});
    emit metricsChanged();
}

void DemoServer::appendLog(const QString &level, const QString &message)
{
    if (logs_.size() == 500)
        logs_.pop_front();
    logs_.push_back({QTime::currentTime().toString("HH:mm:ss"), level, message});
    emit logAdded();
}
