#include "server/ServerProcess.hpp"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTime>
#include <QFile>

ServerProcess::ServerProcess(ServerDefinition definition, QObject *parent)
    : QObject(parent), definition_(std::move(definition))
{
    timeout_.setSingleShot(true);
    retry_.setSingleShot(true);
    batch_.setSingleShot(true);
    batch_.setInterval(35);
    heartbeat_.setInterval(1000);
    diskTimer_.setSingleShot(true);
    diskTimer_.setInterval(700);
    connect(&diskTimer_, &QTimer::timeout, this, &ServerProcess::flushDiskLog);
    connect(&batch_, &QTimer::timeout, this, &ServerProcess::logsChanged);
    connect(&retry_, &QTimer::timeout, this, &ServerProcess::begin);
    connect(&heartbeat_, &QTimer::timeout, this, [this] {
        if (uptime() >= 300)
            attempts_ = 0;
        emit tick();
    });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
        readOutput(process_.readAllStandardOutput(), stdout_, QStringLiteral("OUT"));
    });
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        readOutput(process_.readAllStandardError(), stderr_, QStringLiteral("ERR"));
    });
    connect(&process_, &QProcess::finished, this, &ServerProcess::finished);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        const auto message = process_.errorString();
        if (error == QProcess::FailedToStart) {
            cleanup();
            setState(State::Error, message);
        } else {
            record("MANAGER", message);
        }
    });
    connect(&timeout_, &QTimer::timeout, this, [this] {
        if (state_ == State::Starting) {
            setState(State::Error, tr("Startup timed out before Endstone reported readiness. Stop or force stop the process."));
        } else if (state_ == State::Stopping || state_ == State::Restarting) {
            restartAfter_ = false;
            setState(State::Error, tr("Shutdown timed out. Endstone may still be saving its world."));
            emit shutdownTimedOut();
        }
    });
}

ServerProcess::~ServerProcess()
{
    process_.disconnect(this);
    if (running()) {
        tree_.terminate();
        process_.kill();
    }
    flushDiskLog();
}

void ServerProcess::replaceDefinition(ServerDefinition definition)
{
    if (!busy() || state_ == State::Installing) {
        definition_ = std::move(definition);
        emit stateChanged();
    }
}

QString ServerProcess::status() const
{
    switch (state_) {
    case State::Offline: return tr("Offline");
    case State::Installing: return tr("Installing");
    case State::Starting: return tr("Starting");
    case State::Online: return tr("Online");
    case State::Stopping: return tr("Stopping");
    case State::Restarting: return tr("Restarting");
    case State::Crashed:
        return retry_.isActive() ? tr("Restart in %1s").arg((retry_.remainingTime() + 999) / 1000) : tr("Crashed");
    case State::Error: return tr("Error");
    }
    Q_UNREACHABLE();
}

bool ServerProcess::busy() const
{
    return running() || state_ == State::Installing || state_ == State::Restarting || state_ == State::Starting;
}

void ServerProcess::start()
{
    if (!canStart())
        return;
    retry_.stop();
    attempts_ = 0;
    begin();
}

void ServerProcess::begin()
{
    heartbeat_.stop();
    const auto reject = [this](const QString &error) { setState(State::Error, error); };
    if (launchGuard_) {
        const auto reason = launchGuard_();
        if (!reason.isEmpty())
            return reject(reason);
    }
    const QFileInfo executable(definition_.executable);
    if (!executable.isAbsolute() || !executable.isFile() || !executable.isExecutable())
        return reject(tr("Launch executable missing. Select it in the server settings."));
#ifdef Q_OS_WIN
    if (executable.suffix().compare("exe", Qt::CaseInsensitive) != 0)
        return reject(tr("Select a native executable. Configure script interpreters and arguments separately."));
#endif
    if (!QFileInfo(definition_.directory).isDir()
        || serverPathKey(definition_.workingDirectory) != serverPathKey(definition_.directory))
        return reject(tr("The server directory must exist and match the working directory."));
    directoryLock_ = std::make_unique<QLockFile>(QDir(definition_.directory).filePath(".endstone-manager.lock"));
    directoryLock_->setStaleLockTime(0);
    if (!directoryLock_->tryLock()) {
        directoryLock_.reset();
        return reject(tr("This directory is in use or cannot be locked."));
    }
    if (!tree_.prepare(process_)) {
        cleanup();
        return reject(tr("Windows could not prepare process-tree isolation."));
    }
    auto env = QProcessEnvironment::systemEnvironment();
    for (auto it = definition_.environment.cbegin(); it != definition_.environment.cend(); ++it)
        env.insert(it.key(), it.value());
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONDONTWRITEBYTECODE", "1");
    env.insert("PYTHONIOENCODING", "utf-8");
    env.remove("ENDSTONE_USE_INTERACTIVE_CONSOLE");
    process_.setProcessEnvironment(env);
    process_.setWorkingDirectory(definition_.workingDirectory);
    const auto properties = readServerProperties(definition_.directory);
    const int port = properties.value("server-port", QString::number(definition_.port)).toInt();
    const int ipv6Port = properties.value("server-portv6", QString::number(definition_.ipv6Port)).toInt();
    const auto address = properties.value("server-ip").trimmed();
    if (port != definition_.port || ipv6Port != definition_.ipv6Port || address != definition_.address) {
        definition_.address = address;
        definition_.port = port;
        definition_.ipv6Port = ipv6Port;
        emit metadataChanged();
    }
    stdout_.clear();
    stderr_.clear();
    prompt_.clear();
    promptHandled_ = false;
    userStop_ = restartAfter_ = ready_ = false;
    forceRequested_ = promptDeclined_ = false;
    setState(State::Starting);
    record("MANAGER", tr("Launching %1").arg(executable.fileName()));
    timeout_.start(definition_.startupSeconds * 1000);
    process_.start(definition_.executable, definition_.arguments);
}

void ServerProcess::stop()
{
    cancelRetry();
    if (canStop() || (running() && state_ == State::Error))
        gracefulStop(false);
    else if (state_ == State::Restarting) {
        restartAfter_ = false;
        if (!running())
            setState(State::Offline);
    }
}

void ServerProcess::restart()
{
    if (state_ == State::Crashed)
        start();
    else if (state_ == State::Online)
        gracefulStop(true);
}

void ServerProcess::gracefulStop(bool restartAfter)
{
    userStop_ = true;
    restartAfter_ = restartAfter;
    setState(restartAfter ? State::Restarting : State::Stopping);
    if (promptPending())
        answerPrompt(false);
    if (ready_)
        sendLine(QStringLiteral("stop"));
    timeout_.start(definition_.shutdownSeconds * 1000);
}

void ServerProcess::forceStop()
{
    cancelRetry();
    if (!running())
        return;
    userStop_ = true;
    restartAfter_ = false;
    timeout_.stop();
    prompt_.clear();
    forceRequested_ = true;
    setState(State::Stopping, tr("Force stop requested."));
    tree_.terminate();
    process_.kill();
}

void ServerProcess::cancelRetry()
{
    if (retry_.isActive()) {
        retry_.stop();
        heartbeat_.stop();
        record("MANAGER", tr("Automatic restart cancelled."));
        emit stateChanged();
    }
}

void ServerProcess::answerPrompt(bool accepted)
{
    if (!promptPending() || !running())
        return;
    prompt_.clear();
    if (!accepted) {
        userStop_ = true;
        promptDeclined_ = true;
    }
    sendLine(accepted ? QStringLiteral("y") : QStringLiteral("n"));
    if (state_ == State::Starting)
        timeout_.start(definition_.startupSeconds * 1000);
    emit stateChanged();
}

void ServerProcess::submitCommand(QString command)
{
    command = command.trimmed();
    if (state_ != State::Online || command.isEmpty() || command.contains('\n') || command.contains('\r'))
        return;
    record("CMD", command);
    if (command.compare("stop", Qt::CaseInsensitive) == 0 || command.compare("/stop", Qt::CaseInsensitive) == 0)
        stop();
    else if (command.compare("restart", Qt::CaseInsensitive) == 0 || command.compare("/restart", Qt::CaseInsensitive) == 0)
        restart();
    else
        sendLine(command);
}

void ServerProcess::sendLine(const QString &line)
{
    if (process_.write((line + '\n').toUtf8()) < 0)
        record("MANAGER", tr("Could not write to server input."));
}

void ServerProcess::setInstalling(bool installing)
{
    if ((installing && canStart()) || (!installing && state_ == State::Installing)) {
        cancelRetry();
        setState(installing ? State::Installing : State::Offline);
    }
}

void ServerProcess::record(const QString &level, const QString &message)
{
    if (logs_.size() == 600)
        logs_.pop_front();
    logs_.push_back({++sequence_, QTime::currentTime().toString("HH:mm:ss"), level, message.left(8192)});
    if (level != "CMD" && directoryLock_ && diskBuffer_.size() < 256 * 1024) {
        const auto &entry = logs_.back();
        diskBuffer_.append(QStringLiteral("[%1] [%2] %3\n").arg(entry.timestamp, level, entry.message).toUtf8());
        if (!diskTimer_.isActive())
            diskTimer_.start();
    }
    if (!batch_.isActive())
        batch_.start();
}

void ServerProcess::flushDiskLog()
{
    if (diskBuffer_.isEmpty())
        return;
    const QString path = QDir(definition_.directory).filePath(".endstone-manager-console.log");
    const QFileInfo current(path);
    QFile file(path);
    if (!current.isSymLink() && (!current.exists() || current.isFile())
        && file.open(QIODevice::WriteOnly | (current.size() > 5 * 1024 * 1024 ? QIODevice::Truncate : QIODevice::Append)))
        file.write(diskBuffer_);
    diskBuffer_.clear();
}

void ServerProcess::readOutput(QByteArray bytes, QByteArray &pending, const QString &source)
{
    pending.append(bytes);
    qsizetype offset = 0;
    for (auto end = pending.indexOf('\n', offset); end >= 0; end = pending.indexOf('\n', offset)) {
        inspectPrompt(pending.mid(offset, end - offset));
        handleLine(QString::fromUtf8(pending.constData() + offset, qMin(end - offset, qsizetype(8192))), source);
        offset = end + 1;
    }
    pending.remove(0, offset);
    inspectPrompt(pending);
    if (pending.size() > 65536) {
        handleLine(QString::fromUtf8(pending.left(8192)), source);
        pending.clear();
    }
}

void ServerProcess::handleLine(QString line, const QString &source)
{
    static const QRegularExpression ansi(QStringLiteral("\\x1b\\[[0-?]*[ -/]*[@-~]"));
    static const QRegularExpression version(QStringLiteral(
        R"(This server is running Endstone version: ([^\s]+) \(Minecraft: ([^)]+)\))"));
    static const QRegularExpression readiness(QStringLiteral(
        R"(^\[(?:\d{4}-\d{2}-\d{2} )?\d{2}:\d{2}:\d{2}(?::\d+)? INFO\]:?\s*Server started\.$)"));
    line.remove(ansi);
    line = line.trimmed();
    if (line.isEmpty())
        return;
    record(source, line);
    const auto versions = version.match(line);
    if (versions.hasMatch()) {
        definition_.endstone = versions.captured(1);
        definition_.minecraft = versions.captured(2);
        emit metadataChanged();
    }
    if (!ready_ && (state_ == State::Starting || state_ == State::Stopping || state_ == State::Error)
        && (line == "Server started." || readiness.match(line).hasMatch())) {
        ready_ = true;
        if (userStop_) {
            sendLine(QStringLiteral("stop"));
            return;
        }
        timeout_.stop();
        onlineSince_.start();
        heartbeat_.start();
        definition_.lastStarted = QDateTime::currentDateTimeUtc();
        emit metadataChanged();
        setState(State::Online);
    }
}

void ServerProcess::inspectPrompt(const QByteArray &pending)
{
    if (promptHandled_ || ready_ || !pending.contains("[Y/n]"))
        return;
    if (!pending.contains("Would you like to download it now?")
        && !pending.contains("Would you like to update to")
        && !pending.contains("Would you like to install v"))
        return;
    promptHandled_ = true;
    prompt_ = QString::fromUtf8(pending).trimmed();
    record("MANAGER", prompt_);
    if (userStop_) {
        answerPrompt(false);
    } else {
        timeout_.stop();
        emit decisionRequired();
    }
}

void ServerProcess::finished(int code, QProcess::ExitStatus exit)
{
    readOutput(process_.readAllStandardOutput(), stdout_, "OUT");
    readOutput(process_.readAllStandardError(), stderr_, "ERR");
    handleLine(QString::fromUtf8(stdout_), "OUT");
    handleLine(QString::fromUtf8(stderr_), "ERR");
    exitCode_ = code;
    record("MANAGER", tr("Process exited with code %1.").arg(code));
    cleanup();
    if (restartAfter_ && exit == QProcess::NormalExit && code == 0) {
        restartAfter_ = false;
        QTimer::singleShot(0, this, [this] { if (state_ == State::Restarting) begin(); });
    } else if (userStop_) {
        restartAfter_ = false;
        if ((exit == QProcess::NormalExit && code == 0) || forceRequested_ || promptDeclined_)
            setState(State::Offline);
        else
            setState(State::Error, tr("Server exited with code %1 during shutdown. Check that the world saved.").arg(code));
    } else {
        const QString detail = tr("Unexpected %1 exit (%2). See the server console.")
            .arg(ready_ ? tr("server") : tr("startup")).arg(code);
        definition_.crashHistory.append(QDateTime::currentDateTimeUtc().toString(Qt::ISODate) + " " + detail);
        while (definition_.crashHistory.size() > 25)
            definition_.crashHistory.removeFirst();
        emit metadataChanged();
        setState(State::Crashed, detail);
        scheduleRetry();
    }
}

void ServerProcess::cleanup()
{
    diskTimer_.stop();
    flushDiskLog();
    timeout_.stop();
    heartbeat_.stop();
    prompt_.clear();
    onlineSince_.invalidate();
    tree_.release();
    directoryLock_.reset();
}

void ServerProcess::scheduleRetry()
{
    if (!definition_.autoRestart || attempts_ >= definition_.restartLimit)
        return;
    const int delay = qMin(300, definition_.restartSeconds * (1 << attempts_));
    ++attempts_;
    retry_.start(delay * 1000);
    heartbeat_.start();
    record("MANAGER", tr("Retry %1 of %2 in %3s.").arg(attempts_).arg(definition_.restartLimit).arg(delay));
    emit stateChanged();
}

void ServerProcess::setState(State state, const QString &detail)
{
    state_ = state;
    detail_ = detail;
    if (!detail.isEmpty())
        record("MANAGER", detail);
    emit stateChanged();
}
