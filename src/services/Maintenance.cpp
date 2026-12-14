#include "services/Maintenance.hpp"
#include "services/Diagnostics.hpp"
#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"
#include "console/LogExport.hpp"
#include "server/ServerManager.hpp"
#include "monitoring/MonitoringService.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QUuid>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace {
constexpr int historyLimit = 500;
const QStringList actions{"backup","verify","retention","restore","start","stop","restart","command",
    "announce","compatibility","diagnostic","exportLogs","maintenance","notify","exportBackup","importBackup","recoverRestore"};
QString identifier() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString string(const QJsonObject &o, const char *key) { return o.value(QLatin1String(key)).toString(); }
QDateTime utc(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::UTC); }
bool diskAction(const QString &action)
{
    return action == "backup" || action == "verify" || action == "retention" || action == "restore"
        || action == "maintenance" || action == "exportBackup" || action == "importBackup" || action == "recoverRestore" || action == "exportLogs"
        || action == "diagnostic" || action == "compatibility";
}
}

Maintenance::Maintenance(ServerManager &servers, MonitoringService &monitor)
    : servers_(servers), monitor_(monitor), config_(QDir(servers.dataDirectory()).filePath("maintenance.json"))
{
    const auto saved = QJsonDocument::fromJson(content::boundedRead(config_, 8 * 1024 * 1024)).object();
    if (saved.value("schema").toInt() == 1) {
        tasks_ = saved.value("tasks").toArray();
        history_ = saved.value("history").toArray();
        repositories_ = saved.value("repositories").toObject();
        paused_ = saved.value("paused").toBool();
        bool dirty = false;
        for (qsizetype i = 0; i < history_.size(); ++i) {
            auto row = history_[i].toObject();
            if (string(row, "status") != "Running") continue;
            row.insert("status", string(row, "action") == "command" ? "Outcome unknown" : "Interrupted");
            row.insert("detail", "The manager closed before the operation recorded a result.");
            row.insert("completed", QDateTime::currentMSecsSinceEpoch());
            history_[i] = row;
            dirty = true;
        }
        if (dirty) persist();
    } else if (QFileInfo::exists(config_)) {
        paused_ = true;
        config_.clear();
    }
    connect(&clock_, &QTimer::timeout, this, [this] { advance(QDateTime::currentDateTimeUtc()); });
    connect(&servers_, &ServerManager::changed, this, &Maintenance::attach);
    connect(&monitor_, &MonitoringService::gameplaySampled, this, [this](const QString &id) {
        const auto run = active_.value(id);
        const auto *data = run && run->percent >= 0 ? monitor_.data(id) : nullptr;
        if (!data || data->gameplayHistory.empty()) return;
        const auto &sample = data->gameplayHistory.back();
        const auto *server = servers_.find(id);
        if (!server || sample.session != server->session() || !sample.gameplay
            || !sample.gameplay->tps || !sample.gameplay->mspt) return;
        ++run->samples;
        run->minTps = qMin(run->minTps.value_or(*sample.gameplay->tps), *sample.gameplay->tps);
        run->peakMspt = qMax(run->peakMspt.value_or(*sample.gameplay->mspt), *sample.gameplay->mspt);
        emit databaseProgressChanged(id, run->percent);
    });
    attach();
    clock_.start(1000);
}

Maintenance::~Maintenance()
{
    for (auto it = active_.cbegin(); it != active_.cend(); ++it) {
        const auto &run = it.value();
        run->cancel->store(true);
        if (auto *server = servers_.find(it.key()); server && run->saveSession && server->session() == run->saveSession) {
            server->snapshotCommand("save resume");
            server->endDatabaseSnapshot();
        }
    }
}

QDateTime Maintenance::nextOccurrence(const QJsonObject &task, const QDateTime &after)
{
    const auto trigger = string(task, "trigger");
    const auto anchor = utc(task.value("anchor").toInteger());
    if (trigger == "once") return anchor > after ? anchor : QDateTime{};
    if (trigger == "interval") {
        const qint64 interval = qBound(1, task.value("minutes").toInt(60), 525600) * 60000LL;
        if (anchor > after) return anchor;
        return anchor.addMSecs((anchor.msecsTo(after) / interval + 1) * interval);
    }
    if (trigger != "daily" && trigger != "weekly" && trigger != "monthly") return {};
    const QTimeZone zone(string(task, "zone").toUtf8());
    const auto start = after.toTimeZone(zone);
    const auto when = QTime::fromString(string(task, "time"), "HH:mm");
    if (!zone.isValid() || !when.isValid()) return {};
    const auto weekdays = task.value("weekdays").toArray();
    for (int i = 0; i <= 370; ++i) {
        const auto date = start.date().addDays(i);
        if (trigger == "weekly" && !weekdays.contains(date.dayOfWeek())) continue;
        if (trigger == "monthly" && date.day() != task.value("day").toInt(1)) continue;
        const QDateTime candidate(date, when, zone);
        if (candidate.isValid() && candidate.time() == when && candidate.date() == date && candidate > after)
            return candidate.toUTC();
    }
    return {};
}

QString Maintenance::persist() const
{
    if (config_.isEmpty()) return tr("The schedule store is unreadable.");
    const auto data = QJsonDocument(QJsonObject{{"schema",1},{"tasks",tasks_},{"history",history_},
        {"repositories",repositories_},{"paused",paused_}}).toJson(QJsonDocument::Compact);
    return content::saveBytes(config_, data) ? QString{} : tr("Could not write the schedule and operation history.");
}

void Maintenance::setPaused(bool value)
{
    const bool previous = paused_;
    paused_ = value;
    if (!persist().isEmpty()) paused_ = previous;
    emit changed();
}

QString Maintenance::repository(const QString &server) const
{
    return repositories_.value(server).toObject().value("path").toString(
        content::BackupRepository::defaultDirectory(servers_.dataDirectory(), server));
}

QString Maintenance::setRepository(const QString &server, const QString &path)
{
    if (!servers_.find(server) || active_.contains(server)) return tr("Stop the active operation before changing its repository.");
    if (!path.isEmpty() && !QDir::isAbsolutePath(path)) return tr("Choose an absolute repository path.");
    const auto previous = repositories_;
    auto settings = repositories_.value(server).toObject();
    if (path.isEmpty()) settings.remove("path");
    else settings.insert("path", QDir::cleanPath(path));
    repositories_[server] = settings;
    const auto error = persist();
    if (!error.isEmpty()) repositories_ = previous;
    else emit changed();
    return error;
}

content::BackupRetention Maintenance::retention(const QString &server) const
{
    const auto policy = repositories_.value(server).toObject();
    return {policy.value("latest").toInt(7),policy.value("days").toInt(),policy.value("daily").toInt(7),
        policy.value("weekly").toInt(4),policy.value("monthly").toInt(3),policy.value("maxBytes").toInteger()};
}

QString Maintenance::setRetention(const QString &server, const content::BackupRetention &value)
{
    if (!servers_.find(server)) return tr("Select a server.");
    const auto previous = repositories_;
    auto policy = repositories_.value(server).toObject();
    policy.insert("latest", value.latest);
    policy.insert("days", value.days);
    policy.insert("daily", value.daily);
    policy.insert("weekly", value.weekly);
    policy.insert("monthly", value.monthly);
    policy.insert("maxBytes", value.maxBytes);
    repositories_[server] = policy;
    const auto error = persist();
    if (!error.isEmpty()) repositories_ = previous;
    else emit changed();
    return error;
}

QString Maintenance::saveTask(QJsonObject task)
{
    if (!servers_.find(string(task,"server")) || !actions.contains(string(task,"action")) || string(task,"name").trimmed().isEmpty())
        return tr("Choose a name, action, and server.");
    if (string(task,"action") == "restore" || string(task,"action") == "exportBackup"
        || string(task,"action") == "importBackup" || string(task,"action") == "recoverRestore")
        return tr("Restore and portable transfer require a manual operation.");
    const auto trigger = string(task,"trigger");
    if (trigger == "performance" && !QStringList{"notify","diagnostic","backup","announce"}.contains(string(task,"action")))
        return tr("Performance triggers support advisories, diagnostics, announcements, and safe backups.");
    if (!QStringList{"manual","startup","shutdown","uptime","performance","once","interval","daily","weekly","monthly"}.contains(trigger))
        return tr("Choose a valid schedule trigger.");
    const auto existing = tasks_;
    const auto id = string(task,"id");
    qsizetype index = -1;
    for (qsizetype i = 0; i < tasks_.size(); ++i) if (string(tasks_[i].toObject(),"id") == id) { index = i; break; }
    if (index < 0 && tasks_.size() >= 500) return tr("The task limit is 500.");
    if (task.value("anchor").toInteger() <= 0) task.insert("anchor", QDateTime::currentMSecsSinceEpoch());
    if (index < 0) task.insert("id", identifier());
    task.insert("next", nextOccurrence(task, QDateTime::currentDateTimeUtc().addSecs(-1)).toMSecsSinceEpoch());
    if (index >= 0) tasks_[index] = task;
    else tasks_.append(task);
    const auto error = persist();
    if (!error.isEmpty()) tasks_ = existing;
    else emit changed();
    return error;
}

QString Maintenance::removeTask(const QString &id)
{
    for (const auto &run : std::as_const(active_))
        if (string(run->task,"id") == id) return tr("Finish or cancel the task first.");
    const auto previous = tasks_;
    for (qsizetype i = 0; i < tasks_.size(); ++i)
        if (string(tasks_[i].toObject(),"id") == id) { tasks_.removeAt(i); break; }
    const auto error = persist();
    if (!error.isEmpty()) tasks_ = previous;
    else emit changed();
    return error;
}

QString Maintenance::runTask(const QString &id)
{
    for (const auto &item : tasks_) if (string(item.toObject(),"id") == id) return runManual(item.toObject());
    return tr("Task no longer exists.");
}

QString Maintenance::runManual(QJsonObject task)
{
    if (!task.contains("id")) task.insert("id", identifier());
    return invoke(task, QDateTime::currentDateTimeUtc(), true);
}

bool Maintenance::ready(const QJsonObject &task, ServerProcess &server) const
{
    const auto condition = string(task,"condition");
    if (condition == "offline") return !server.busy();
    if (condition == "online") return server.state() == ServerProcess::State::Online;
    if (condition == "empty" || condition == "players") {
        const auto *data = monitor_.data(server.definition().id);
        const auto *sample = data && !data->gameplayHistory.empty() ? &data->gameplayHistory.back() : nullptr;
        return server.companion().supports("telemetry") && sample && sample->session == server.session()
            && monitor_.now() - sample->monotonicMs < 16000 && sample->gameplay && sample->gameplay->players
            && *sample->gameplay->players <= (condition == "empty" ? 0 : task.value("playerLimit").toInt());
    }
    if (condition == "companion") return server.companion().supports("telemetry");
    if (condition == "healthy") {
        const auto *data = monitor_.data(server.definition().id);
        return data && data->latest() && monitor_.now() - data->latest()->monotonicMs < 16000 && !data->pressure();
    }
    return true;
}

void Maintenance::attach()
{
    for (auto *server : servers_.servers()) {
        const auto id = server->definition().id;
        if (attached_.contains(id)) continue;
        attached_.insert(id);
        observed_[id] = {server->session(), int(server->state())};
        connect(server, &ServerProcess::stateChanged, this, [this,server,id] {
            const auto previous = observed_.value(id);
            observed_[id] = {server->session(), int(server->state())};
            if (paused_ || Diagnostics::safeMode() || active_.contains(id)) return;
            const auto trigger = server->state() == ServerProcess::State::Online && previous.second != int(ServerProcess::State::Online)
                ? QStringLiteral("startup") : server->state() == ServerProcess::State::Offline
                && previous.second == int(ServerProcess::State::Stopping) ? QStringLiteral("shutdown") : QString{};
            if (trigger.isEmpty()) return;
            const auto snapshot = tasks_;
            for (const auto &item : snapshot) {
                const auto task = item.toObject();
                if (task.value("enabled").toBool() && string(task,"server") == id && string(task,"trigger") == trigger)
                    invoke(task, QDateTime::currentDateTimeUtc(), false);
            }
        });
    }
}

bool Maintenance::triggered(const QJsonObject &task, ServerProcess &server)
{
    const auto trigger = string(task,"trigger");
    auto &state = thresholds_[string(task,"id")];
    if (trigger == "uptime") {
        if (!server.running()) { state.latched = false; return false; }
        if (state.latched || server.uptime() < task.value("duration").toInt(3600)) return false;
        state.latched = true;
        return true;
    }
    if (trigger != "performance") return false;
    const auto *data = monitor_.data(server.definition().id);
    const auto metric = string(task,"metric");
    std::optional<double> value;
    if (data && server.state() == ServerProcess::State::Online) {
        const auto *sample = data->latest();
        if (sample && sample->session == server.session() && monitor_.now() - sample->monotonicMs < 10000) {
            if (metric == "cpu") value = sample->cpu;
            if (metric == "memory" && sample->process.workingSet) value = *sample->process.workingSet / (1024.0 * 1024);
        }
        if (metric == "storage" && data->disk.available && data->diskAt >= 0
            && monitor_.now() - data->diskAt < monitor_.preferences().diskSeconds * 2000LL)
            value = *data->disk.available / (1024.0 * 1024 * 1024);
        if (!data->gameplayHistory.empty() && server.companion().supports("telemetry")) {
            const auto &game = data->gameplayHistory.back();
            if (game.gameplay && game.session == server.session() && monitor_.now() - game.monotonicMs < 16000) {
                if (metric == "tps") value = game.gameplay->tps;
                if (metric == "mspt") value = game.gameplay->mspt;
            }
        }
    }
    if (!value) { state.since = -1; return false; }
    const auto now = monitor_.now();
    const auto limit = task.value("threshold").toDouble(15);
    const auto hysteresis = task.value("hysteresis").toDouble(1);
    const bool lower = metric == "tps" || metric == "storage";
    const bool crossed = lower ? *value < limit : *value > limit;
    if (!crossed) {
        state.since = -1;
        if (lower ? *value >= limit + hysteresis : *value <= limit - hysteresis) state.latched = false;
        return false;
    }
    if (state.since < 0) state.since = now;
    if (state.latched || now - state.since < qMax(5,task.value("duration").toInt(120)) * 1000LL
        || (state.fired >= 0 && now - state.fired < qMax(30,task.value("cooldown").toInt(900)) * 1000LL)) return false;
    const auto wall = QDateTime::currentDateTimeUtc();
    const auto today = wall.date().startOfDay(QTimeZone::UTC).toMSecsSinceEpoch();
    const auto recent = std::count_if(history_.cbegin(),history_.cend(),[&](const auto &entry) {
        const auto previous = entry.toObject();
        return string(previous,"task") == string(task,"id") && previous.value("started").toInteger() >= today;
    });
    if (recent >= qBound(1,task.value("dailyLimit").toInt(4),24)) return false;
    state.latched = true;
    state.fired = now;
    return true;
}

void Maintenance::advance(const QDateTime &now)
{
    tickRuns();
    if (paused_ || Diagnostics::safeMode()) return;
    for (qsizetype i = 0; i < tasks_.size(); ++i) {
        auto task = tasks_[i].toObject();
        if (!task.value("enabled").toBool()) continue;
        auto *server = servers_.find(string(task,"server"));
        const qint64 next = task.value("next").toInteger();
        if (!next) {
            if (server && triggered(task, *server)) invoke(task, now, false);
            continue;
        }
        if (next > now.toMSecsSinceEpoch()) continue;
        const auto due = utc(next);
        const auto grace = qBound(5, task.value("grace").toInt(300), 86400);
        const auto policy = string(task,"missed");
        const bool dueNow = due.secsTo(now) <= 5 || policy == "once" || (policy == "grace" && due.secsTo(now) <= grace);
        const auto prev = tasks_[i];
        task.insert("next", nextOccurrence(task, now).toMSecsSinceEpoch());
        if (string(task,"trigger") == "once") task.insert("enabled",false);
        tasks_[i] = task;
        if (!persist().isEmpty()) { tasks_[i] = prev; return; }
        const auto result = dueNow ? invoke(task, due, false) : tr("Missed window.");
        if (!result.isEmpty()) {
            if (dueNow && (string(task,"conflict") == "queue" || string(task,"conflict") == "retry")
                && task.value("attempt").toInt() < qBound(0,task.value("retries").toInt(2), 8)) {
                task.insert("attempt", task.value("attempt").toInt() + 1);
                task.insert("next", now.addSecs(qBound(5,task.value("retrySeconds").toInt(30), 3600)).toMSecsSinceEpoch());
                task.insert("enabled", true);
                tasks_[i] = task;
            } else {
                history_.prepend(QJsonObject{{"execution",identifier()},{"task",string(task,"id")},{"name",string(task,"name")},
                    {"server",string(task,"server")},{"scheduled",next},{"status","Skipped"},{"detail",result}});
                while (history_.size() > historyLimit) history_.removeLast();
            }
            persist();
        } else if (task.contains("attempt")) {
            task.remove("attempt");
            tasks_[i] = task;
            persist();
        }
        emit changed();
    }
}

QString Maintenance::invoke(const QJsonObject &task, const QDateTime &scheduled, bool manual)
{
    const auto id = string(task,"server"), action = string(task,"action");
    auto *server = servers_.find(id);
    if (!server || !actions.contains(action)) return tr("The task server or action is unavailable.");
    const bool disk = diskAction(action);
    if (active_.size() >= 8 || active_.contains(id) || servers_.maintenanceReserved(id) || (disk && diskJobs_))
        return tr("Another maintenance or backup operation is running.");
    if (!ready(task,*server)) return tr("Required server conditions are unavailable or unmet.");
    if ((action == "command" || action == "announce") && server->state() != ServerProcess::State::Online)
        return tr("The server must be online.");
    const int databaseKind = int(content::BackupKind::Database);
    const bool database = action == "backup" && task.value("kind").toInt(databaseKind) == databaseKind;
    const bool snapshot = (action == "backup" && !database) || action == "restore" || action == "maintenance" || action == "recoverRestore";
    const bool lifecycle = snapshot || action == "restart" || action == "stop" || action == "start";
    const bool online = server->running();
    if (lifecycle && server->busy() && server->state() != ServerProcess::State::Online)
        return tr("Wait for the current lifecycle operation.");
    if (snapshot && online && !task.value("allowStop").toBool())
        return tr("Offline backup or restore requires permission to stop the server.");
    if (database && online && server->state() != ServerProcess::State::Online)
        return tr("Wait for the server to finish starting or stopping.");
    if (database && online && !server->definition().leviLamina.isEmpty())
        return tr("Stop the LeviLamina server before creating a world database backup.");
    if (action == "command") {
        const auto commands = task.value("commands").toArray();
        if (commands.isEmpty() || commands.size() > 20) return tr("Enter one to twenty Minecraft commands.");
        for (const auto &value : commands) {
            const auto command = value.toString().trimmed().remove(QRegularExpression("^/"));
            const auto verb = command.section(' ',0,0).section(':',-1).toLower();
            if (command.isEmpty() || command.size() > 512 || command.contains(QRegularExpression("[\\x00-\\x1f\\x7f\\x{2028}\\x{2029}]"))
                || verb == "stop" || verb == "restart" || verb == "save"
                || (destructiveCommand(command) && !task.value("approveCommands").toBool()))
                return tr("A command requires approval or a dedicated lifecycle action.");
        }
    }
    const auto run = std::make_shared<Run>();
    run->task = task;
    if (database) run->task.insert("kind", int(content::BackupKind::Database));
    run->execution = identifier();
    run->disk = disk;
    run->wasOnline = online;
    run->companion = server->companion().supports("telemetry");
    run->timer.start();
    if ((lifecycle && action != "start") || database) {
        run->reserved = servers_.reserveMaintenance(id);
        if (!run->reserved) return tr("The server is reserved.");
    }
    const auto oldHistory = history_;
    history_.prepend(QJsonObject{{"execution",run->execution},{"task",string(task,"id")},{"name",string(task,"name")},
        {"server",id},{"action",action},{"scheduled",scheduled.toMSecsSinceEpoch()},
        {"started",QDateTime::currentMSecsSinceEpoch()},{"trigger",manual ? "manual" : string(task,"trigger")},{"status","Running"}});
    while (history_.size() > historyLimit) history_.removeLast();
    if (const auto error = persist(); !error.isEmpty()) {
        history_ = oldHistory;
        if (run->reserved) servers_.releaseMaintenance(id);
        return error;
    }
    active_.insert(id,run);
    if (disk) ++diskJobs_;
    emit event(id,tr("%1 started").arg(string(task,"name")));
    emit operationFeedback(id, action, true, false);
    emit changed();
    if (database && online) {
        run->database = content::activeWorldDatabase(server->definition().directory);
        if (run->database.isEmpty()) {
            finish(id, "Failed", tr("The active world database directory is missing or unsafe."));
        } else {
            run->saveSequence = server->sequence();
            run->consoleDrops = server->captureDrops();
            if (!server->beginDatabaseSnapshot())
                finish(id, "Failed", tr("Bedrock could not begin the live database snapshot."));
            else {
                run->saveSession = server->session();
                run->step = Step::Holding;
                run->saveDeadline = 20000;
                snapshotProgress(id, *run, 12, tr("Waiting for Bedrock to prepare the world database"),
                                 "BACKUP-001", "Sent save hold to the running Bedrock server.");
            }
        }
    } else if (action == "command" || action == "announce") run->step = Step::Sending;
    else if (action == "start" || (action == "restart" && !online)) start(id);
    else if ((snapshot || action == "restart" || action == "stop") && online) {
        const auto countdown = qBound(0,task.value("countdown").toInt(),600);
        if (countdown && (action == "restart" || action == "maintenance")) {
            run->step = Step::Announcing;
            server->submitCommand(tr("say Server maintenance in %1 seconds.").arg(countdown), false);
        } else {
            run->step = Step::Stopping;
            server->stop();
        }
    } else if (action == "stop" || action == "notify") {
        finish(id,"Completed",action == "notify" ? string(task,"message").left(240) : tr("Server is offline."));
    } else work(id);
    return {};
}

void Maintenance::resumeSnapshot(ServerProcess &server, const std::shared_ptr<Run> &run, const QString &error)
{
    run->snapshotError = error;
    run->step = Step::Resuming;
    run->saveDeadline = run->timer.elapsed() + 10000;
    run->resumeSequence = server.sequence();
    run->resumeSent = server.snapshotCommand("save resume");
    snapshotProgress(server.definition().id, *run, 64, tr("Waiting for Bedrock to resume saving"),
                     "BACKUP-003", "Snapshot capture ended. Resuming Bedrock world saving before archive work.");
}

void Maintenance::tickSnapshot(ServerProcess &server, const std::shared_ptr<Run> &run)
{
    const auto id = server.definition().id;
    const auto elapsed = run->timer.elapsed();
    if (server.session() != run->saveSession || !server.running()) {
        run->cancel->store(true);
        if (run->step == Step::Copying) return;
        finish(id, "Failed", tr("The server session changed before the live backup completed."));
        return;
    }
    const bool interrupted = server.state() != ServerProcess::State::Online;
    if (run->step == Step::Copying && (interrupted || elapsed > run->saveDeadline)) run->cancel->store(true);
    const bool abortHold = run->step == Step::Holding && (interrupted || run->cancel->load() || elapsed > run->saveDeadline
        || server.captureDrops() != run->consoleDrops || server.snapshotLineDrops());
    const auto &logs = server.logs();
    auto entry = std::upper_bound(logs.cbegin(), logs.cend(), run->saveSequence,
        [](quint64 sequence, const LogPtr &entry) { return sequence < entry->sequence; });
    for (; entry != logs.cend(); ++entry) {
        const auto &log = **entry;
        run->saveSequence = log.sequence;
        if (log.session != run->saveSession || log.category == LogCategory::Command || log.category == LogCategory::Chat
            || log.category == LogCategory::Plugin || log.category == LogCategory::Manager) continue;
        const auto message = ServerProcess::bedrockMessage(log.message);
        if (message == "Changes to the world are resumed." || message == "Changes to the level are resumed.") {
            if (run->step == Step::Copying) {
                run->cancel->store(true);
                run->snapshotError = tr("Saving resumed before the database copy completed.");
                continue;
            }
            if (run->step != Step::Resuming || !run->resumeSent || log.sequence <= run->resumeSequence) continue;
            server.endDatabaseSnapshot();
            run->saveSession = 0;
            run->holdMs = elapsed;
            if (run->cancel->load()) finish(id, "Cancelled", run->snapshotError);
            else if (!run->snapshotError.isEmpty()) finish(id, "Failed", run->snapshotError);
            else {
                snapshotProgress(id, *run, 82, tr("Saving resumed. Compressing and deduplicating the snapshot"),
                                 "BACKUP-004", "Bedrock confirmed world saving resumed. Starting repository processing.");
                work(id);
            }
            return;
        }
        if (!run->sawHold && message.contains("previous save has not been completed", Qt::CaseInsensitive)) {
            server.endDatabaseSnapshot();
            run->saveSession = 0;
            finish(id, "Failed", tr("Bedrock reports an existing held save. Finish the other backup first."));
            return;
        }
        if (run->step != Step::Holding || abortHold) continue;
        if (message == "Saving...") run->sawHold = true;
        else if (run->sawHold && message == "Data saved. Files are now ready to be copied.") run->sawReady = true;
        else if (run->sawReady) {
            const auto files = content::parseDatabaseSnapshot(run->database, message);
            if (files.isEmpty()) continue;
            run->snapshot = std::make_shared<QTemporaryDir>();
            if (!run->snapshot->isValid()) {
                resumeSnapshot(server, run, tr("Could not prepare a temporary live snapshot directory."));
                break;
            }
            run->step = Step::Copying;
            snapshotProgress(id, *run, 38, tr("Copying %1 LevelDB files at Bedrock's reported lengths").arg(files.size()),
                             "BACKUP-002", "Bedrock published its snapshot file list. Copying the reported byte ranges.");
            run->saveDeadline = qBound(30, run->task.value("timeout").toInt(420), 7200) * 1000LL;
            auto *watcher = new QFutureWatcher<QString>(this);
            connect(watcher, &QFutureWatcherBase::finished, this, [this, id, watcher, run] {
                const auto result = watcher->result();
                watcher->deleteLater();
                auto *server = servers_.find(id);
                if (!server || server->session() != run->saveSession || !server->running()) {
                    finish(id, "Failed", tr("The server exited before the database snapshot could be finalized."));
                    return;
                }
                resumeSnapshot(*server, run, run->snapshotError.isEmpty() ? result : run->snapshotError);
                tickSnapshot(*server, run);
            });
            const auto directory = server.definition().directory;
            watcher->setFuture(QtConcurrent::run([directory, run, files] {
                return content::stageDatabaseSnapshot(directory, run->snapshot->path(), run->database, files, *run->cancel);
            }));
            return;
        }
    }
    if (abortHold) {
        resumeSnapshot(server, run, tr("Bedrock did not provide a complete database snapshot in time."));
        return;
    }
    if (run->step == Step::Holding && run->sawHold) server.snapshotCommand("save query");
    if (run->step != Step::Resuming) return;
    if (elapsed > run->saveDeadline) {
        server.recoverDatabaseSaving();
        run->saveSession = 0;
        finish(id, "Failed", tr("Bedrock did not confirm saving resumed. The manager is retrying for this server session."));
    } else if (!run->resumeSent) {
        run->resumeSequence = server.sequence();
        run->resumeSent = server.snapshotCommand("save resume");
    }
}

void Maintenance::snapshotProgress(const QString &id, Run &run, int percent, const QString &text,
                                   const char *code, const char *diagnostic)
{
    run.percent = percent;
    run.snapshotStatus = text;
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Maintenance, code, diagnostic, run.timer.elapsed());
    emit databaseProgressChanged(id, percent);
}

QPair<int, QString> Maintenance::databaseProgress(const QString &id) const
{
    const auto run = active_.value(id);
    if (!run || run->percent < 0) return {-1, {}};
    auto status = run->snapshotStatus;
    if (run->samples) status += tr(" · Minimum %1 TPS · Peak %2 MSPT")
        .arg(*run->minTps, 0, 'f', 2).arg(*run->peakMspt, 0, 'f', 2);
    return {run->percent, status};
}

void Maintenance::start(const QString &id)
{
    const auto run = active_.value(id);
    auto *server = servers_.find(id);
    if (!run || !server) return;
    if (server->state() == ServerProcess::State::Online) { finish(id,"Completed",tr("Server is online.")); return; }
    if (run->reserved) {
        servers_.releaseMaintenance(id);
        run->reserved = false;
    }
    run->step = Step::Starting;
    server->start();
}

void Maintenance::tickRuns()
{
    const auto keys = active_.keys();
    for (const auto &id : keys) {
        const auto run = active_.value(id);
        auto *server = servers_.find(id);
        if (!run || !server || run->step == Step::Working) continue;
        if (run->saveSession) {
            tickSnapshot(*server, run);
            continue;
        }
        const auto action = string(run->task,"action");
        if (run->cancel->load()) {
            finish(id,run->step == Step::Sending && run->command ? "Outcome unknown" : "Cancelled");
            continue;
        }
        if (run->timer.elapsed() > qBound(30,run->task.value("timeout").toInt(420),7200) * 1000LL) {
            finish(id,"Timed out",tr("Check the server state before retrying."));
            continue;
        }
        if (run->step == Step::Announcing) {
            const auto countdown = qBound(0,run->task.value("countdown").toInt(),600);
            if (run->timer.elapsed() < countdown * 1000LL) continue;
            run->step = Step::Stopping;
            server->stop();
        } else if (run->step == Step::Stopping) {
            if (server->running() || server->busy()) continue;
            if (server->state() != ServerProcess::State::Offline || server->exitCode() != 0) {
                finish(id,"Failed",tr("The server did not confirm a graceful shutdown."));
            } else if (action == "stop") finish(id,"Completed",tr("Server stopped gracefully."));
            else if (action == "restart") start(id);
            else work(id);
        } else if (run->step == Step::Starting) {
            if (server->state() == ServerProcess::State::Online && (!run->companion || server->companion().supports("telemetry")))
                finish(id,"Completed",tr("Server readiness verified."));
            else if (server->state() == ServerProcess::State::Error || server->state() == ServerProcess::State::Crashed)
                finish(id,"Failed",tr("The server did not reach readiness."));
        } else if (run->step == Step::Sending) {
            if (action == "announce") {
                auto message = string(run->task,"message");
                auto name = server->definition().name;
                name.remove(QRegularExpression("[\\x00-\\x1f\\x7f\\x{2028}\\x{2029}]"));
                message.replace("{server}",name);
                if (message.isEmpty() || message.size() > 500 || message.contains(QRegularExpression("[\\x00-\\x1f\\x7f\\x{2028}\\x{2029}]"))) {
                    finish(id,"Failed",tr("The announcement must contain one line up to 500 characters."));
                } else if (server->submitCommand("say " + message,false))
                    finish(id,"Sent",tr("Announcement transmitted through the server console."));
                else finish(id,"Failed",tr("The server console rejected the announcement."));
            } else {
                const auto sequence = run->task.value("commands").toArray();
                const auto delay = qBound(1,run->task.value("delay").toInt(1),300);
                if (run->timer.elapsed() < run->command * delay * 1000LL) continue;
                if (!server->submitCommand(sequence.at(run->command).toString(),false))
                    finish(id,run->command ? "Outcome unknown" : "Failed",tr("Transmission stopped before all commands were sent."));
                else if (++run->command == sequence.size())
                    finish(id,"Outcome unknown",tr("Commands were sent. The console provides no structured result."));
            }
        }
    }
}

void Maintenance::work(const QString &id)
{
    const auto run = active_.value(id);
    auto *server = servers_.find(id);
    if (!run || !server) return;
    auto def = server->definition();
    if (run->snapshot) def.directory = run->snapshot->path();
    const auto task = run->task;
    const auto action = string(task,"action");
    const auto policy = retention(id);
    const auto root = repository(id);
    const auto logs = action == "exportLogs" ? QList<LogPtr>(server->logs().begin(),server->logs().end()) : QList<LogPtr>{};
    QJsonObject capture;
    if (action == "diagnostic") {
        capture = {{"server",id},{"captured",QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
        if (const auto *data = monitor_.data(id)) {
            if (const auto *sample = data->latest(); sample && sample->session == server->session()
                && monitor_.now() - sample->monotonicMs < 10000) {
                if (sample->cpu) capture.insert("cpu", *sample->cpu);
                if (sample->process.workingSet) capture.insert("workingSet", qint64(*sample->process.workingSet));
            }
            if (!data->gameplayHistory.empty() && server->companion().supports("telemetry")) {
                const auto &latest = data->gameplayHistory.back();
                if (latest.gameplay && latest.session == server->session() && monitor_.now() - latest.monotonicMs < 16000) {
                    if (latest.gameplay->tps) capture.insert("tps", *latest.gameplay->tps);
                    if (latest.gameplay->mspt) capture.insert("mspt", *latest.gameplay->mspt);
                }
            }
        }
    }
    run->step = Step::Working;
    auto *watcher = new QFutureWatcher<content::BackupResult>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,id,watcher,run]{
        const auto result = watcher->result();
        watcher->deleteLater();
        run->backupId = result.id;
        if (!result.error.isEmpty()) {
            finish(id,run->cancel->load() ? "Cancelled" : "Failed",result.error);
        } else if (run->task.value("kind").toInt(-1) != int(content::BackupKind::Database)
            && !run->cancel->load() && (string(run->task,"action") == "maintenance"
            || (run->wasOnline && run->task.value("restart").toBool()))) start(id);
        else finish(id,"Completed");
    });
    const auto flag = run->cancel;
    const auto database = run->database;
    const auto snapshot = run->snapshot;
    watcher->setFuture(QtConcurrent::run([def,task,action,policy,root,logs,capture,flag,database,snapshot,data = servers_.dataDirectory()]() -> content::BackupResult {
        const content::BackupRepository repo(root);
        const auto backupId = string(task,"backup");
        QStringList paths;
        for (const auto &item : task.value("paths").toArray()) paths.append(item.toString());
        if (action == "backup" || action == "maintenance") {
            content::BackupRequest request;
            request.kind = static_cast<content::BackupKind>(qBound(0,task.value("kind").toInt(),int(content::BackupKind::Database)));
            request.selections = paths;
            if (snapshot) {
                request.liveSnapshot = true;
                request.selections = {database};
            }
            request.description = string(task,"name");
            request.compression = task.value("compression").toInt(3);
            request.logs = task.value("logs").toBool();
            request.trigger = string(task,"trigger").isEmpty() ? QStringLiteral("manual") : string(task,"trigger");
            auto result = repo.create(def,request,flag.get());
            if (!result.error.isEmpty()) return result;
            if (action == "maintenance" || task.value("verify").toBool())
                result.error = repo.verify(result.id,content::BackupCheck::Full,flag.get());
            if (result.error.isEmpty() && task.value("prune").toBool() && !flag->load())
                repo.retention(def.id,policy,true,result.error);
            return result;
        }
        if (action == "restore") return {backupId,repo.restore(backupId,def,paths,flag.get())};
        if (action == "exportBackup") return {backupId,repo.exportData(backupId,string(task,"destination"),paths,flag.get())};
        if (action == "importBackup") return repo.importData(def,string(task,"source"),flag.get());
        if (action == "recoverRestore") return {{},content::Transaction::recover(def.directory)};
        if (action == "verify") {
            const auto check = static_cast<content::BackupCheck>(qBound(0,task.value("check").toInt(1),2));
            if (!backupId.isEmpty()) return {backupId,repo.verify(backupId,check,flag.get())};
            const auto records = repo.backups(def.id);
            if (records.isEmpty()) return {{},QStringLiteral("This server has no backups to verify.")};
            for (const auto &entry : records) {
                const auto id = string(entry.toObject(),"id");
                if (const auto error = repo.verify(id,check,flag.get()); !error.isEmpty()) return {id,error};
            }
            return {};
        }
        if (action == "retention") { QString error; repo.retention(def.id,policy,true,error); return {{},error}; }
        if (action == "compatibility") {
            const auto packs = content::installedPacks(def);
            const auto incompatible = std::count_if(packs.cbegin(),packs.cend(),[](const auto &pack){ return !content::packUsable(pack); });
            return incompatible ? content::BackupResult{{},QStringLiteral("%1 installed packs have compatibility findings.").arg(incompatible)}
                                : content::BackupResult{};
        }
        const auto directory = QDir(data).filePath("maintenance-reports");
        if (!QDir().mkpath(directory)) return {{},QStringLiteral("Could not create the report directory.")};
        const auto file = QDir(directory).filePath(identifier() + ".json");
        if (action == "exportLogs") return {{},exportLogs(file,logs,false,[flag]{ return flag->load(); })};
        if (action == "diagnostic") return {{},content::saveBytes(file,QJsonDocument(capture).toJson())
            ? QString{} : QStringLiteral("Could not save the diagnostic report.")};
        return {{},QStringLiteral("Unsupported maintenance action.")};
    }));
}

void Maintenance::finish(const QString &id, const QString &status, const QString &detail)
{
    const auto run = active_.take(id);
    if (!run) return;
    if (status == "Failed" || status == "Timed out" || status == "Outcome unknown")
        Diagnostics::record(Diagnostics::Level::Error, Diagnostics::Area::Maintenance, "MAINT-001",
                            "A maintenance operation failed or could not confirm its outcome. Review operation history.",
                            run->timer.elapsed());
    if (run->reserved) servers_.releaseMaintenance(id);
    if (run->disk) --diskJobs_;
    for (qsizetype i = 0; i < history_.size(); ++i) {
        auto item = history_[i].toObject();
        if (string(item,"execution") != run->execution) continue;
        item.insert("status",status);
        item.insert("completed",QDateTime::currentMSecsSinceEpoch());
        item.insert("durationMs",run->timer.elapsed());
        item.insert("detail",detail);
        if (run->holdMs >= 0) item.insert("saveHoldMs", run->holdMs);
        if (run->samples) {
            item.insert("minimumTps", *run->minTps);
            item.insert("peakMspt", *run->peakMspt);
            item.insert("telemetrySamples", run->samples);
        }
        if (!run->backupId.isEmpty()) item.insert("backup",run->backupId);
        history_[i] = item;
        break;
    }
    if (const auto error = persist(); !error.isEmpty()) emit event(id,error);
    if (run->percent >= 0) {
        Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Maintenance, "BACKUP-005",
                            "The live world database operation has finished. Its result is in maintenance history.",
                            run->timer.elapsed());
        emit databaseProgressChanged(id, status == "Completed" ? 100 : -1);
    }
    if (status != "Cancelled")
        emit operationFeedback(id, string(run->task,"action"), false, status == "Completed" || status == "Sent");
    emit event(id,tr("%1 · %2").arg(string(run->task,"name"),status) + (detail.isEmpty() ? QString{} : " · " + detail));
    emit changed();
}

void Maintenance::cancel(const QString &id)
{
    if (const auto run = active_.value(id)) run->cancel->store(true);
}

QString Maintenance::summary(const QString &id) const
{
    if (const auto run = active_.value(id)) return tr("Maintenance running · %1").arg(string(run->task,"name"));
    QDateTime next;
    QString name;
    for (const auto &entry : tasks_) {
        const auto task = entry.toObject();
        if (string(task,"server") != id || !task.value("enabled").toBool() || !task.value("next").toInteger()) continue;
        const auto candidate = utc(task.value("next").toInteger());
        if (!next.isValid() || candidate < next) { next = candidate; name = string(task,"name"); }
    }
    if (next.isValid()) return tr("Next task · %1 · %2").arg(name,next.toLocalTime().toString("MMM d HH:mm"));
    return {};
}
