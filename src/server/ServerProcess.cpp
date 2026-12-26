#include "server/ServerProcess.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/Diagnostics.hpp"
#include "services/ServerInstaller.hpp"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTime>
#include <QFile>

ServerProcess::ServerProcess(ServerDefinition definition, QObject *parent)
    : QObject(parent), definition_(std::move(definition))
{
    const auto updateQuery = [this] {
        bedrockQuery_.setEnabled(state_ == State::Online && running()
            && (!companion_.supports("players") || companion_.telemetryStale()));
    };
    connect(this, &ServerProcess::stateChanged, this, updateQuery);
    connect(&companion_, &CompanionConnection::stateChanged, this, updateQuery);
    connect(&companion_, &CompanionConnection::healthChanged, this, updateQuery);
    timeout_.setSingleShot(true);
    retry_.setSingleShot(true);
    batch_.setSingleShot(true);
    batch_.setInterval(console_.interval);
    heartbeat_.setInterval(1000);
    diskTimer_.setSingleShot(true);
    diskTimer_.setInterval(700);
    connect(&diskTimer_, &QTimer::timeout, this, &ServerProcess::flushDiskLog);
    connect(&snapshotRecovery_, &QTimer::timeout, this, [this] {
        if (resumeRetries_ >= 8) {
            endDatabaseSnapshot();
            record("MANAGER ERROR", tr("Bedrock did not confirm saving resumed. Use save resume in the server console."));
            return;
        }
        ++resumeRetries_;
        snapshotCommand("save resume");
    });
    captureTimer_.setSingleShot(true);
    connect(&captureTimer_, &QTimer::timeout, this, &ServerProcess::drainOutput);
    connect(&batch_, &QTimer::timeout, this, &ServerProcess::logsChanged);
    connect(&retry_, &QTimer::timeout, this, [this] {
        ++automaticRestarts_;
        begin();
    });
    connect(&heartbeat_, &QTimer::timeout, this, [this] {
        if (uptime() >= 300)
            attempts_ = 0;
        emit tick();
    });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
        queueOutput(process_.readAllStandardOutput(), outQueue_, outOffset_);
    });
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        queueOutput(process_.readAllStandardError(), errQueue_, errOffset_);
    });
    connect(&process_, &QProcess::started, this, [this] {
        tree_.started(process_.processId());
        process_.setProcessEnvironment({});
    });
    connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        timeout_.stop();
        pendingExit_ = {code, exit};
        queueOutput(process_.readAllStandardOutput(), outQueue_, outOffset_);
        queueOutput(process_.readAllStandardError(), errQueue_, errOffset_);
        if (!captureTimer_.isActive())
            drainOutput();
    });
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
            setState(State::Error, tr("Startup timed out before the server reported readiness. Stop or force stop the process."));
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
    case State::Starting: return detail_.isEmpty() ? tr("Starting") : detail_;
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
    return running() || pendingExit_.has_value() || state_ == State::Installing
        || state_ == State::Restarting || state_ == State::Starting;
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
#ifdef Q_OS_LINUX
    // Endstone 0.11.17 scans /proc/self/maps with a whitespace-delimited executable path.
    static const QRegularExpression whitespace(QStringLiteral(R"(\s)"));
    if (definition_.endstone == "0.11.17" && canonicalServerPath(definition_.directory).contains(whitespace))
        return reject(tr("Endstone 0.11.17 on Linux requires a server path without spaces. Choose a path such as ~/endstone-servers/bedrock."));
#endif
    if (!definition_.leviLamina.isEmpty()) {
#ifdef Q_OS_WIN
        const auto prepared = QDir(definition_.directory).filePath("bedrock_server_mod.exe");
        if (serverPathKey(prepared) != serverPathKey(executable.absoluteFilePath())
            || ServerInstaller::leviLaminaVersion(definition_.directory) != definition_.leviLamina)
            return reject(tr("The imported LeviLamina files or version changed. Check the Lip installation and edit the server to refresh it."));
#else
        return reject(tr("This LeviLamina installation requires native Windows x64."));
#endif
    }
    directoryLock_ = std::make_unique<QLockFile>(QDir(definition_.directory).filePath(".endstone-manager.lock"));
    directoryLock_->setStaleLockTime(0);
    if (!directoryLock_->tryLock()) {
        directoryLock_.reset();
        return reject(tr("This directory is in use or cannot be locked."));
    }
    if (!tree_.prepare(process_)) {
        cleanup();
        return reject(tr("Could not prepare process-tree isolation."));
    }
    auto env = QProcessEnvironment::systemEnvironment();
    for (auto it = definition_.environment.cbegin(); it != definition_.environment.cend(); ++it)
        env.insert(it.key(), it.value());
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONDONTWRITEBYTECODE", "1");
    env.insert("PYTHONIOENCODING", "utf-8");
    env.remove("ENDSTONE_USE_INTERACTIVE_CONSOLE");
    // Auto-install or repair the bundled Companion DLL right before launching Endstone so it is active immediately.
    if (const QString autoCompErr = installBundledCompanionLocked(definition_); !autoCompErr.isEmpty())
        record("MANAGER", tr("Companion auto-install note: %1").arg(autoCompErr));
    companion_.prepare(env, definition_);
    optimizer_.prepare(env, definition_);
    process_.setProcessEnvironment(env);
    process_.setWorkingDirectory(definition_.workingDirectory);
    const auto properties = readServerProperties(definition_.directory);
    const int port = properties.value("server-port", QString::number(definition_.port)).toInt();
    const int ipv6Port = properties.value("server-portv6", QString::number(definition_.ipv6Port)).toInt();
    const auto address = properties.value("server-ip").trimmed();
    const bool modernBedrock = !definition_.leviLamina.isEmpty() || companionSdkSupported(definition_.endstone);
    const bool bedrock = modernBedrock || !definition_.endstone.isEmpty()
        || executable.completeBaseName() == "bedrock_server";
    const auto defaultTransport = modernBedrock ? QStringLiteral("nethernet") : QString{};
    bedrockQuery_.configure(address, bedrock ? port : 0, bedrock ? ipv6Port : 0,
        properties.value("transport", defaultTransport).trimmed().toLower());
    if (port != definition_.port || ipv6Port != definition_.ipv6Port || address != definition_.address) {
        definition_.address = address;
        definition_.port = port;
        definition_.ipv6Port = ipv6Port;
        emit metadataChanged();
    }
    stdout_.clear();
    stderr_.clear();
    outQueue_.clear();
    errQueue_.clear();
    outOffset_ = errOffset_ = 0;
    ++session_;
    sessionClock_.start();
    prompt_.clear();
    promptHandled_ = false;
    userStop_ = restartAfter_ = ready_ = launcherRestart_ = false;
    startupFailure_.clear();
    forceRequested_ = promptDeclined_ = false;
    setState(State::Starting);
    record("MANAGER", tr("Launching %1").arg(executable.fileName()));
    timeout_.start(definition_.startupSeconds * 1000);
    tree_.startServer(process_, definition_.executable, definition_.arguments);
}

void ServerProcess::stop()
{
    cancelRetry();
    if (launcherRestart_ && running()) {
        userStop_ = true;
        setState(State::Stopping, tr("Waiting for the restarted world before stopping."));
    } else if (canStop() || (running() && state_ == State::Error))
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

bool ServerProcess::submitCommand(QString command, bool echoCommand)
{
    command = command.trimmed();
    if (command.startsWith('/'))
        command.remove(0, 1);
    static const QRegularExpression separator(QStringLiteral("\\s+"));
    const auto verb = command.section(separator, 0, 0).section(':', -1).toLower();
    static const QRegularExpression unsafe(QStringLiteral(R"([\x00-\x08\x0a-\x1f\x7f\x{2028}\x{2029}])"));
    if (state_ != State::Online || command.isEmpty() || command.size() > 4096 || command.contains(unsafe))
        return false;
    if (snapshotActive_) {
        if (snapshotRecovery_.isActive() && command.compare("save resume", Qt::CaseInsensitive) == 0)
            return snapshotCommand("save resume");
        if (verb == "save" || verb == "restart")
            return false;
    }
    if (process_.bytesToWrite() > 65536) {
        record("MANAGER ERROR", tr("Server input is busy. Try again after it catches up."));
        return false;
    }
    const QString echo = !echoCommand || sensitiveCommand(command) ? tr("[Command text omitted]") : command;
    if (command.compare("stop", Qt::CaseInsensitive) == 0) {
        record("CMD", echo);
        stop();
    } else if (verb == "restart" && command.section(separator, 1).isEmpty()) {
        if (companionSdkSupported(definition_.endstone)) {
            if (!sendLine(command)) return false;
            launcherRestart_ = true;
            ready_ = false;
            startupFailure_.clear();
            onlineSince_.invalidate();
            heartbeat_.stop();
            timeout_.start((definition_.startupSeconds + definition_.shutdownSeconds) * 1000);
            setState(State::Restarting, tr("Endstone is restarting its own server process."));
        } else {
            restart();
        }
        record("CMD", echo);
    } else {
        if (!sendLine(command))
            return false;
        record("CMD", echo);
    }
    return true;
}

bool ServerProcess::beginDatabaseSnapshot()
{
    if (!definition_.leviLamina.isEmpty() || snapshotActive_ || state_ != State::Online
        || process_.bytesToWrite() > 65536 || !sendLine("save hold"))
        return false;
    snapshotActive_ = true;
    snapshotLineDrops_ = 0;
    return true;
}

void ServerProcess::endDatabaseSnapshot()
{
    snapshotRecovery_.stop();
    snapshotActive_ = false;
}

QString ServerProcess::bedrockMessage(QString text)
{
    static const QRegularExpression headers(QStringLiteral(R"(^(?:\[(?:[\d. /:-]+\s+)?(?:INFO|WARN(?:ING)?|ERROR)\]:?\s*)+)"));
    return text.trimmed().remove(headers);
}

void ServerProcess::recoverDatabaseSaving()
{
    if (!snapshotActive_ || !running()) return;
    resumeRetries_ = 0;
    snapshotRecovery_.start(2000);
}

bool ServerProcess::snapshotCommand(const QString &command)
{
    return snapshotActive_ && running() && process_.bytesToWrite() <= 65536
        && ((state_ == State::Online && command == "save query") || command == "save resume") && sendLine(command);
}

bool ServerProcess::sendLine(const QString &line)
{
    const auto bytes = (line + '\n').toUtf8();
    if (process_.write(bytes) == bytes.size())
        return true;
    record("MANAGER ERROR", tr("Could not write to server input."));
    return false;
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
    auto entry = std::make_shared<LogEntry>(parseLog(++sequence_, session_, definition_.id, level, message));
    warnings_ += entry->level == LogLevel::Warning;
    errors_ += entry->level == LogLevel::Error || entry->level == LogLevel::Fatal;
    logBytes_ += entry->memoryCost();
    logs_.push_back(entry);
    const qsizetype maxBytes = qsizetype(console_.memoryMiB) * 1024 * 1024;
    while (logs_.size() > static_cast<std::size_t>(console_.entries) || logBytes_ > maxBytes) {
        logBytes_ -= logs_.front()->memoryCost();
        logs_.pop_front();
        ++evicted_;
    }
    if (console_.disk && !definition_.id.isEmpty()) {
        if (!diskBuffer_.isEmpty() && (diskBuffer_.size() >= 128 * 1024 || diskDate_ != entry->time.date()))
            flushDiskLog();
        diskDate_ = entry->time.date();
        diskBuffer_.append(console_.diskRaw ? entry->raw.toUtf8()
            : QStringLiteral("[%1] [%2] [%3] %4").arg(entry->time.toString("HH:mm:ss.zzz"),
                levelName(entry->level), entry->source, entry->message).toUtf8());
        diskBuffer_.append('\n');
        ++diskEntries_;
        if (!diskTimer_.isActive())
            diskTimer_.start();
    }
    if (!batch_.isActive())
        batch_.start();
}

void ServerProcess::setConsolePreferences(const ConsolePreferences &preferences)
{
    flushDiskLog();
    console_ = preferences;
    batch_.setInterval(console_.interval);
    const qsizetype maxBytes = qsizetype(console_.memoryMiB) * 1024 * 1024;
    while (logs_.size() > static_cast<std::size_t>(console_.entries) || logBytes_ > maxBytes) {
        logBytes_ -= logs_.front()->memoryCost();
        logs_.pop_front();
        ++evicted_;
    }
    emit logsChanged();
}

QString ServerProcess::logDirectory() const
{
    const QString id = QString::fromLatin1(definition_.id.toUtf8().toHex());
    const auto root = console_.diskDirectory.isEmpty()
        ? QDir(definition_.directory).filePath(".endstone-manager-logs") : console_.diskDirectory;
    return QDir(root).filePath(id);
}

void ServerProcess::flushDiskLog()
{
    if (diskBuffer_.isEmpty())
        return;
    writer_.enqueue(logDirectory(), diskDate_, std::move(diskBuffer_), diskEntries_,
                    qint64(console_.rotateMiB) * 1024 * 1024, console_.retentionDays);
    diskBuffer_.clear();
    diskEntries_ = 0;
}

void ServerProcess::queueOutput(QByteArray bytes, QByteArray &queue, qsizetype &offset)
{
    if (bytes.isEmpty())
        return;
    constexpr qsizetype limit = 16 * 1024 * 1024;
    if (offset > 0 && (offset > queue.size() / 2 || queue.size() + bytes.size() > limit)) {
        queue.remove(0, offset);
        offset = 0;
    }
    if (const auto available = qMax(qsizetype(0), limit - queue.size()); bytes.size() > available) {
        // Keep the prefix through its last complete line and report overflow.
        const auto boundary = bytes.lastIndexOf('\n', available - 1);
        const auto keep = available > 0 && boundary >= 0 ? boundary + 1 : 0;
        captureDrops_ += qMax(qsizetype(1), QByteArrayView(bytes).sliced(keep).count('\n'));
        bytes.truncate(keep);
    }
    queue.append(bytes);
    if (!captureTimer_.isActive())
        captureTimer_.start(0);
}

void ServerProcess::drainOutput()
{
    const auto drain = [this](QByteArray &queue, qsizetype &offset, QByteArray &partial, const QString &source) {
        constexpr qsizetype slice = 48 * 1024;
        const auto length = qMin(slice, queue.size() - offset);
        if (length > 0)
            readOutput(queue.mid(offset, length), partial, source);
        offset += length;
        if (offset == queue.size()) {
            queue.clear();
            offset = 0;
        }
    };
    drain(outQueue_, outOffset_, stdout_, "OUT");
    drain(errQueue_, errOffset_, stderr_, "ERR");
    if (reportedCaptureDrops_ != captureDrops_) {
        record("MANAGER ERROR", tr("Capture backlog overflowed. At least %1 entries were skipped.")
            .arg(captureDrops_ - reportedCaptureDrops_));
        reportedCaptureDrops_ = captureDrops_;
    }
    if (!outQueue_.isEmpty() || !errQueue_.isEmpty()) {
        captureTimer_.start(0);
    } else if (pendingExit_) {
        const auto [code, exit] = *pendingExit_;
        pendingExit_.reset();
        finished(code, exit);
    }
}

void ServerProcess::readOutput(QByteArray bytes, QByteArray &pending, const QString &source)
{
    pending.append(bytes);
    const qsizetype limit = snapshotActive_ ? 4 * 1024 * 1024 : 32768;
    qsizetype offset = 0, cursor = 0;
    while (cursor < pending.size()) {
        const char byte = pending.at(cursor);
        if (byte == '\n' || (byte == '\r' && cursor + 1 < pending.size())) {
            if (cursor > offset) {
                if (state_ == State::Starting || state_ == State::Stopping)
                    inspectPrompt(pending.mid(offset, cursor - offset));
                handleLine(QString::fromUtf8(pending.constData() + offset, cursor - offset), source);
            }
            cursor += byte == '\r' && pending.at(cursor + 1) == '\n' ? 2 : 1;
            offset = cursor;
        } else if (cursor - offset >= limit && (static_cast<unsigned char>(byte) & 0xc0) != 0x80) {
            if (snapshotActive_) ++snapshotLineDrops_;
            handleLine(QString::fromUtf8(pending.constData() + offset, cursor - offset), source);
            offset = cursor;
        } else {
            ++cursor;
        }
    }
    pending.remove(0, offset);
    if (state_ == State::Starting || state_ == State::Stopping)
        inspectPrompt(pending);
}

void ServerProcess::handleLine(QString line, const QString &source)
{
    static const QRegularExpression version(QStringLiteral(
        R"(This server is running Endstone version: ([^\s]+) \(Minecraft: ([^)]+)\))"));
    static const QRegularExpression readiness(QStringLiteral(
        R"(^\[(?:\d{4}-\d{2}-\d{2} )?\d{2}:\d{2}:\d{2}(?::\d+)? INFO\]:?\s*Server started\.$)"));
    static const QRegularExpression leviReadiness(QStringLiteral(
        R"levi(^\d{2}:\d{2}:\d{2}\.\d{3} IFO \[Server\] Server started in \(\d+(?:\.\d+)?s\)! For help, type "help" or "\?"$)levi"));
    if (line.isEmpty())
        return;
    if (snapshotRecovery_.isActive()) {
        const auto response = bedrockMessage(line);
        if (response == "Changes to the world are resumed." || response == "Changes to the level are resumed.") {
            endDatabaseSnapshot();
            Diagnostics::record(Diagnostics::Level::Notice, Diagnostics::Area::Maintenance, "BACKUP-007",
                                "Bedrock confirmed world saving resumed during automatic recovery.");
        }
    }
    record(source, line);
    if (ready_ && line.contains(QStringLiteral("Player ")))
        bedrockQuery_.observeConsoleLine(terminalText(line, false, false).text.trimmed());
    if (ready_ && !line.contains(QStringLiteral("Endstone version:")))
        return;
    line = terminalText(line, false, false).text.trimmed();
    if (!ready_ && (line.startsWith(QStringLiteral("tomlkit.exceptions."))
                    || line.contains(QStringLiteral("Failed to parse config file:"))))
        startupFailure_ = tr("Endstone could not parse endstone.toml. Review the parse error in the console and validate a corrected copy before restarting.");
    const auto versions = version.match(line);
    if (versions.hasMatch() && definition_.leviLamina.isEmpty()) {
        definition_.endstone = versions.captured(1);
        definition_.minecraft = versions.captured(2);
        emit metadataChanged();
        if (state_ == State::Starting || launcherRestart_) setState(state_, tr("Runtime initialized"));
    }
    if (!userStop_ && (state_ == State::Starting || launcherRestart_)
        && bedrockMessage(line).startsWith(QStringLiteral("Opening level '")))
        setState(state_, tr("Loading world"));
    const bool nativeReady = !definition_.leviLamina.isEmpty() && source == "OUT" && leviReadiness.match(line).hasMatch();
    if (!ready_ && (state_ == State::Starting || state_ == State::Stopping || state_ == State::Error || launcherRestart_)
        && (nativeReady || line == "Server started." || readiness.match(line).hasMatch())) {
        ready_ = true;
        launcherRestart_ = false;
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
        companion_.notifyServerOnline();
        optimizer_.notifyServerOnline();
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
    } else if (!startupFailure_.isEmpty()) {
        setState(State::Error, startupFailure_);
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
    endDatabaseSnapshot();
    bedrockQuery_.setEnabled(false);
    companion_.stop();
    optimizer_.stop();
    process_.setProcessEnvironment({});
    if (sessionClock_.isValid()) {
        lastSessionMs_ = sessionClock_.elapsed();
        sessionClock_.invalidate();
    }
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
    if (Diagnostics::safeMode() || !definition_.autoRestart || attempts_ >= definition_.restartLimit)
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
    if (state == State::Crashed)
        Diagnostics::record(Diagnostics::Level::Error, Diagnostics::Area::Server, "SRV-001",
                            "A server process exited unexpectedly. Review its live console.");
    else if (state == State::Error)
        Diagnostics::record(Diagnostics::Level::Error, Diagnostics::Area::Server, "SRV-002",
                            "A server operation failed. Review the Manager entries in its console.");
    state_ = state;
    detail_ = detail;
    if (!detail.isEmpty())
        record(state == State::Error || state == State::Crashed ? "MANAGER ERROR" : "MANAGER", detail);
    emit stateChanged();
}
