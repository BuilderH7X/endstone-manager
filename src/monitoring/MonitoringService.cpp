#include "monitoring/MonitoringService.hpp"
#include "services/Diagnostics.hpp"
#include "server/ServerManager.hpp"

#include <QSettings>
#include <QTimeZone>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace {
ResourceLimits readLimits(QSettings &settings)
{
    const auto bound = [&](const char *key, int fallback, int least, int most) {
        bool valid = false;
        const int value = settings.value(key, fallback).toInt(&valid);
        return valid ? qBound(least, value, most) : fallback;
    };
    return {settings.value("alerts", true).toBool(), bound("cpuLimit", 80, 1, 100),
        bound("memoryMiB", 4096, 0, 1048576), bound("freeGiB", 5, 0, 1048576),
        bound("directoryGiB", 0, 0, 1048576), bound("hostFreeMiB", 512, 0, 1048576),
        bound("seconds", 20, 1, 3600), bound("cooldown", 120, 0, 86400)};
}

void writeLimits(QSettings &settings, const ResourceLimits &limits)
{
    settings.setValue("alerts", limits.enabled);
    settings.setValue("cpuLimit", limits.cpu);
    settings.setValue("memoryMiB", limits.memoryMiB);
    settings.setValue("freeGiB", limits.freeGiB);
    settings.setValue("directoryGiB", limits.directoryGiB);
    settings.setValue("hostFreeMiB", limits.hostFreeMiB);
    settings.setValue("seconds", limits.seconds);
    settings.setValue("cooldown", limits.cooldown);
}

QString limitKey(const QString &id)
{
    return QStringLiteral("monitoring/instances/") + QString::fromLatin1(id.toUtf8().toHex());
}

std::optional<double> counterRate(std::optional<quint64> previous, std::optional<quint64> current, qint64 ms)
{
    return previous && current && *current >= *previous && ms > 0
        ? std::optional(double(*current - *previous) * 1000 / ms) : std::nullopt;
}
}

MonitoringPreferences MonitoringPreferences::load()
{
    MonitoringPreferences p;
    QSettings s;
    s.beginGroup("monitoring");
    p.enabled = s.value("enabled", true).toBool();
    p.disk = s.value("disk", true).toBool();
    p.coreCpu = s.value("coreCpu", false).toBool();
    p.privateMemory = s.value("privateMemory", false).toBool();
    p.showHost = s.value("showHost", true).toBool();
    p.diagnostics = s.value("diagnostics", false).toBool();
    p.animationDiagnostics = s.value("animationDiagnostics", false).toBool();
    p.interval = telemetry::supportedInterval(s.value("interval", telemetry::defaultIntervalMs).toInt());
    const auto range = s.value("range", 60).toInt();
    if (QList<int>{60, 300, 900, 3600}.contains(range)) p.range = range;
    p.retentionMinutes = qBound(1, s.value("retentionMinutes", 60).toInt(), 60);
    p.diskSeconds = qBound(15, s.value("diskSeconds", 60).toInt(), 3600);
    p.limits = readLimits(s);
    return p;
}

void MonitoringPreferences::save() const
{
    QSettings s;
    s.beginGroup("monitoring");
    s.setValue("enabled", enabled);
    s.setValue("disk", disk);
    s.setValue("coreCpu", coreCpu);
    s.setValue("privateMemory", privateMemory);
    s.setValue("showHost", showHost);
    s.setValue("diagnostics", diagnostics);
    s.setValue("animationDiagnostics", animationDiagnostics);
    s.setValue("interval", interval);
    s.setValue("range", range);
    s.setValue("retentionMinutes", retentionMinutes);
    s.setValue("diskSeconds", diskSeconds);
    writeLimits(s, limits);
}

std::optional<ResourceLimits> MonitoringPreferences::overrideFor(const QString &id)
{
    QSettings s;
    s.beginGroup(limitKey(id));
    if (!s.contains("alerts")) return {};
    return readLimits(s);
}

void MonitoringPreferences::saveOverride(const QString &id, const std::optional<ResourceLimits> &limits)
{
    QSettings s;
    const auto key = limitKey(id);
    if (limits) {
        s.beginGroup(key);
        writeLimits(s, *limits);
    } else s.remove(key);
}

AlertLatch::Change AlertLatch::update(qint64 now, bool crossed, bool recovered, qint64 duration, qint64 cooldown)
{
    if (active) {
        if (!recovered) return Change::None;
        active = false;
        since = -1;
        return Change::Recovered;
    }
    if (!crossed) { since = -1; return Change::None; }
    if (since < 0) since = now;
    if (now - since < duration) return Change::None;
    active = true;
    if (lastNotice >= 0 && now - lastNotice < cooldown) return Change::QuietlyRaised;
    lastNotice = now;
    return Change::Raised;
}

bool MonitoringService::ServerData::pressure() const
{
    return std::ranges::any_of(alerts.begin(), alerts.end() - 1, [](const AlertLatch &alert) { return alert.active; });
}

MonitoringService::MonitoringService(ServerManager &manager, QObject *parent)
    : QObject(parent), manager_(manager)
{
    clock_.start();
    connect(&timer_, &QTimer::timeout, this, &MonitoringService::sampleNow);
    connect(&diskTimer_, &QTimer::timeout, this, [this] { scanNext(); if (!scanId_.isEmpty()) emit storageChanged(); });
    connect(&sampler_, &QFutureWatcher<Batch>::finished, this, &MonitoringService::applyBatch);
    connect(&scanner_, &QFutureWatcher<DiskUsage>::finished, this, [this] {
        const auto result = scanner_.result();
        if (const auto *server = manager_.find(scanId_); server && preferences_.enabled && preferences_.disk
            && !scanCancel_->load() && scanPath_ == server->definition().directory && scanLogPath_ == server->logDirectory()) {
            auto &state = data_[scanId_];
            state.disk = result;
            state.diskAt = now();
            state.diskPath = scanPath_;
            state.logPath = scanLogPath_;
        }
        scanId_.clear();
        emit storageChanged();
    });
    connect(&manager_, &ServerManager::changed, this, &MonitoringService::prune);
    connect(&manager_, &ServerManager::gameplayChanged, this, [this](ServerProcess *server) {
        if (server) recordGameplay(*server);
    });
    connect(&manager_, &ServerManager::activityChanged, this, [this] {
        for (auto *server : manager_.servers()) {
            auto it = data_.find(server->definition().id);
            if (!server->running() && it != data_.end()) it->stopped = true;
        }
        updateSamplingTimer();
    });
    connect(&guiTimer_, &QTimer::timeout, this, [this] {
        diagnostics_.longestGuiIntervalMs = qMax(diagnostics_.longestGuiIntervalMs, guiTime_.restart());
    });
    reload();
}

MonitoringService::~MonitoringService()
{
    if (scanCancel_) scanCancel_->store(true);
}

void MonitoringService::reload()
{
    ++generation_;
    lastBatch_ = -1;
    preferences_ = MonitoringPreferences::load();
    const QSettings settings;
    auto &thresholds = gameplayThresholds_;
    thresholds.tps = qBound(1.0, settings.value("companion/tpsWarning", 18).toDouble(), 20.0);
    thresholds.mspt = qBound(15.0, settings.value("companion/msptWarning", 40).toDouble(), 1000.0);
    thresholds.criticalTps = qBound(1.0, settings.value("companion/tpsCritical", 15).toDouble(), thresholds.tps);
    thresholds.criticalMspt = qBound(thresholds.mspt, settings.value("companion/msptCritical", 50).toDouble(), 5000.0);
    thresholds.ping = qBound(0.0, settings.value("companion/pingWarning", 150).toDouble(), 60000.0);
    limits_.clear();
    for (const auto *server : manager_.servers()) {
        const auto &id = server->definition().id;
        if (const auto limits = MonitoringPreferences::overrideFor(id)) limits_.insert(id, *limits);
    }
    if (scanCancel_) scanCancel_->store(true);
    updateSamplingTimer();
    if (!preferences_.enabled) {
        host_ = {};
        hostCpu_.reset();
    }
    if (preferences_.enabled && preferences_.disk && !manager_.servers().isEmpty()) {
        if (!diskTimer_.isActive()) diskTimer_.start(1000);
    } else diskTimer_.stop();
    if (preferences_.enabled && preferences_.diagnostics) {
        diagnostics_.longestGuiIntervalMs = 0;
        guiTime_.start();
        guiTimer_.start(preferences_.animationDiagnostics ? 16 : 100);
    } else {
        guiTimer_.stop();
        diagnostics_.manager = {};
        diagnostics_.cpu.reset();
    }
    prune();
    emit preferencesChanged();
    sampleNow();
}

void MonitoringService::setWindowMinimized(bool minimized)
{
    if (minimized_ == minimized) return;
    minimized_ = minimized;
    updateSamplingTimer();
    if (!minimized_) sampleNow();
}

void MonitoringService::updateSamplingTimer()
{
    if (!preferences_.enabled) {
        timer_.stop();
        return;
    }
    const bool anyRunning = std::ranges::any_of(manager_.servers(),
        [](const ServerProcess *server) { return server && server->running(); });
    const int interval = minimized_ ? std::max(preferences_.interval, telemetry::minimizedIntervalMs)
                                    : (anyRunning || preferences_.diagnostics ? preferences_.interval
                                                                              : std::max(preferences_.interval, 1000));
    const Qt::TimerType type = interval < 500 ? Qt::PreciseTimer : Qt::CoarseTimer;
    if (timer_.isActive() && timer_.interval() == interval && timer_.timerType() == type)
        return;
    timer_.setTimerType(type);
    timer_.start(interval);
}

const MonitoringService::ServerData *MonitoringService::data(const QString &id) const
{
    auto it = data_.constFind(id);
    return it == data_.cend() ? nullptr : &it.value();
}

MonitoringService::Diagnostics MonitoringService::diagnostics() const
{
    auto result = diagnostics_;
    result.historyBytes = 0;
    for (const auto &state : data_) {
        result.historyBytes += qsizetype(state.history.size()) * sizeof(ResourceSample);
        result.historyBytes += qsizetype(state.gameplayHistory.size()) * (sizeof(ResourceSample) + sizeof(GameplayCounters));
    }
    result.sinceSampleMs = lastBatch_ < 0 ? 0 : now() - lastBatch_;
    return result;
}

void MonitoringService::recordGameplay(ServerProcess &server)
{
    const auto &snapshot = server.companion().snapshot();
    const auto number = [&](const char *name, double maximum) -> std::optional<double> {
        const auto field = snapshot.value(QLatin1String(name));
        const auto value = field.toDouble(-1);
        return std::isfinite(value) && value >= 0 && value <= maximum ? std::optional(value) : std::nullopt;
    };
    const auto time = QDateTime::fromMSecsSinceEpoch(snapshot.value("time").toInteger(), QTimeZone::utc());
    auto values = std::make_shared<GameplayCounters>(GameplayCounters{
        number("tps", 100), number("averageTps", 100), number("mspt", 60000), number("averageMspt", 60000),
        number("tickUsage", 100), number("averageTickUsage", 100), number("online", 100000),
        number("capacity", 100000), number("ping", 60000)});
    const auto &id = server.definition().id;
    auto &data = data_[id];
    const auto timestamp = now();
    if (data.gameplaySession != server.session()) {
        data.gameplaySession = server.session();
        data.lowestTps.reset();
        data.peakMspt.reset();
        data.gameplaySamples = 0;
        data.lag = {};
        data.criticalLag = {};
        data.highPing = {};
        data.staleGameplay = {};
    }
    if (values->tps) data.lowestTps = qMin(data.lowestTps.value_or(*values->tps), *values->tps);
    if (values->mspt) data.peakMspt = qMax(data.peakMspt.value_or(*values->mspt), *values->mspt);
    if (values->tps && values->mspt) ++data.gameplaySamples;
    if (!data.gameplayHistory.empty() && timestamp - data.gameplayHistory.back().monotonicMs > 16000)
        data.lag.since = -1;
    ResourceSample sample;
    sample.serverId = id;
    sample.session = server.session();
    sample.monotonicMs = timestamp;
    sample.time = time;
    sample.gameplay = values;
    data.gameplayHistory.push_back(std::move(sample));
    const auto oldest = timestamp - preferences_.retentionMinutes * 60000LL;
    while (!data.gameplayHistory.empty() &&
           (data.gameplayHistory.front().monotonicMs < oldest || data.gameplayHistory.size() > historySampleLimit))
        data.gameplayHistory.pop_front();
    const auto limits = limits_.value(id, preferences_.limits);
    if (limits.enabled) {
        const auto &[low, high, criticalTps, criticalMspt, pingLimit] = gameplayThresholds_;
        const auto update = [&](AlertLatch &latch, bool alarm, bool clear, const QString &raised, const QString &recovered,
                                monitoring::IncidentSeverity sev, const QString &category, const QString &suggestion) {
            const auto change = latch.update(timestamp, alarm, clear, limits.seconds * 1000LL,
                                            limits.cooldown * 1000LL);
            if (change == AlertLatch::Change::Raised) {
                emit advisory(tr("%1 · %2").arg(server.definition().name, raised));
                monitoring::LagIncident inc;
                inc.timestamp = time;
                inc.monotonicMs = timestamp;
                inc.serverId = id;
                inc.session = server.session();
                inc.severity = sev;
                inc.category = category;
                inc.summary = raised;
                inc.metricsSnapshot = tr("TPS %1 · MSPT %2 ms · Players %3")
                    .arg(values->tps ? QString::number(*values->tps, 'f', 2) : QStringLiteral("—"))
                    .arg(values->mspt ? QString::number(*values->mspt, 'f', 2) : QStringLiteral("—"))
                    .arg(values->players ? QString::number(*values->players, 'f', 0) : QStringLiteral("—"));
                QStringList corr;
                if (values->players) corr << tr("Observed players: %1").arg(*values->players, 0, 'f', 0);
                if (const auto *osLatest = data.latest(); osLatest && osLatest->cpu)
                    corr << tr("Observed host CPU: %1% (co-occurring, not proof of causation)").arg(*osLatest->cpu, 0, 'f', 1);
                inc.correlatedEvents = corr;
                inc.suggestion = suggestion;
                monitoring::appendBoundedIncident(data.incidents, std::move(inc));
            } else if (change == AlertLatch::Change::Recovered) {
                emit advisory(tr("%1 · %2").arg(server.definition().name, recovered));
            }
        };
        const auto lagged = [&](double tps, double mspt) {
            return (values->tps && *values->tps < tps) || (values->mspt && *values->mspt > mspt);
        };
        const auto recovered = [&](double tps, double mspt) {
            return values->tps && values->mspt && *values->tps >= qMin(20.0, tps + 0.5) && *values->mspt <= mspt * 0.9;
        };
        update(data.lag, lagged(low, high), recovered(low, high), tr("Sustained server tick lag"), tr("Server tick performance recovered"),
               monitoring::IncidentSeverity::Warning, tr("Tick lag"),
               tr("Check recent player exploration, view/simulation distance, or export an Optimizer add-on profile."));
        update(data.criticalLag, lagged(criticalTps, criticalMspt), recovered(criticalTps, criticalMspt),
               tr("Critical tick lag or tick budget exceeded"), tr("Critical tick lag cleared"),
               monitoring::IncidentSeverity::Critical, tr("Critical MSPT"),
               tr("Main tick exceeded 50 ms budget; reduce active chunk/entity load or inspect heavy add-ons."));
        update(data.highPing, pingLimit > 0 && values->ping && *values->ping > pingLimit,
               !values->ping || *values->ping <= pingLimit * 0.9, tr("High average player ping"), tr("Average player ping recovered"),
               monitoring::IncidentSeverity::Warning, tr("Network latency"),
               tr("Run Network Doctor and inspect upstream ISP/Wi-Fi packet loss separately from server MSPT."));
        {
            const auto staleChange = data.staleGameplay.update(timestamp, false, true, limits.seconds * 1000LL, limits.cooldown * 1000LL);
            if (staleChange == AlertLatch::Change::Recovered)
                emit advisory(tr("%1 · %2").arg(server.definition().name, tr("Gameplay telemetry recovered")));
        }
    } else {
        data.lag = {};
        data.criticalLag = {};
        data.highPing = {};
        data.staleGameplay = {};
    }
    emit gameplaySampled(id);
}

void MonitoringService::sampleNow()
{
    if (!preferences_.enabled) return;
    if (sampling_) { ++diagnostics_.skipped; return; }
    struct Target { QString id; quint64 session; JobResourceQuery query; };
    QList<Target> targets;
    for (auto *server : manager_.servers())
        if (server->running()) {
            targets.append({server->definition().id, server->session(), server->resourceQuery()});
            auto existing = data_.find(server->definition().id);
            const auto limits = limits_.value(server->definition().id, preferences_.limits);
            if (limits.enabled && existing != data_.end() && existing->gameplaySession == server->session()
                && !existing->gameplayHistory.empty() && now() - existing->gameplayHistory.back().monotonicMs > 16000) {
                const auto change = existing->staleGameplay.update(now(), true, false, 0, limits.cooldown * 1000LL);
                if (change == AlertLatch::Change::Raised) {
                    ::Diagnostics::record(::Diagnostics::Level::Warning, ::Diagnostics::Area::Monitoring, "MON-001",
                                        "An online server stopped sending gameplay telemetry.");
                    emit advisory(tr("%1 · Gameplay telemetry is stale").arg(server->definition().name));
                }
            }
        }
    const auto elapsed = now();
    const auto timestamp = QDateTime::currentDateTime();
    const auto generation = generation_;
    const bool managerMetrics = preferences_.diagnostics;
    sampling_ = true;
    sampler_.setFuture(QtConcurrent::run([targets = std::move(targets), elapsed, timestamp, generation, managerMetrics] {
        QElapsedTimer worker;
        worker.start();
        Batch batch;
        batch.started = elapsed;
        batch.generation = generation;
        batch.host = readHostResources();
        if (managerMetrics) batch.manager = readManagerResources();
        for (const auto &target : targets) {
            ResourceSample sample;
            sample.serverId = target.id;
            sample.session = target.session;
            sample.monotonicMs = elapsed + worker.elapsed();
            sample.time = timestamp.addMSecs(worker.elapsed());
            sample.process = target.query.read();
            batch.samples.append(std::move(sample));
        }
        batch.workerMs = worker.nsecsElapsed() / 1000000.0;
        return batch;
    }));
}

void MonitoringService::applyBatch()
{
    sampling_ = false;
    auto batch = sampler_.result();
    if (batch.generation != generation_ || !preferences_.enabled) return;
    hostCpu_.reset();
    const auto elapsed = batch.started - lastBatch_;
    const bool comparable = lastBatch_ >= 0 && elapsed > 0 && elapsed <= qMax(4000, preferences_.interval * 4)
        && batch.host.processors == host_.processors;
    if (comparable && host_.busyTicks && host_.totalTicks && batch.host.busyTicks && batch.host.totalTicks
        && *batch.host.busyTicks >= *host_.busyTicks && *batch.host.totalTicks > *host_.totalTicks) {
        const auto busy = *batch.host.busyTicks - *host_.busyTicks, total = *batch.host.totalTicks - *host_.totalTicks;
        if (busy <= total) hostCpu_ = 100.0 * busy / total;
    }
    diagnostics_.cpu = comparable
        ? processCpu(diagnostics_.manager.cpuTicks, batch.manager.cpuTicks, elapsed, batch.host.processors) : std::nullopt;
    diagnostics_.manager = batch.manager;
    diagnostics_.workerMs = batch.workerMs;
    diagnostics_.deliveryMs = now() - batch.started;
    diagnostics_.servers = batch.samples.size();
    host_ = batch.host;
    lastBatch_ = batch.started;
    for (auto &sample : batch.samples) {
        auto *server = manager_.find(sample.serverId);
        if (!server || !server->running() || sample.session != server->session()) continue;
        auto &state = data_[sample.serverId];
        const auto *previous = state.latest();
        const auto delta = previous ? sample.monotonicMs - previous->monotonicMs : 0;
        const bool newSession = state.session != sample.session;
        if (newSession) {
            state.session = sample.session;
            state.stats = {};
            for (auto &alert : state.alerts) { alert.active = false; alert.since = -1; }
        }
        double weight = 0;
        if (comparable && previous && !newSession && !state.stopped && delta > 0
            && delta <= qMax(4000, preferences_.interval * 4)
            && std::abs(previous->time.msecsTo(sample.time) - delta) <= 2000) {
            weight = delta / 1000.0;
            sample.cpu = processCpu(previous->process.cpuTicks, sample.process.cpuTicks, delta, host_.processors);
            if (sample.cpu) sample.coreCpu = *sample.cpu * host_.processors;
            sample.readRate = counterRate(previous->process.readBytes, sample.process.readBytes, delta);
            sample.writeRate = counterRate(previous->process.writtenBytes, sample.process.writtenBytes, delta);
        }
        if (weight == 0)
            for (auto &alert : state.alerts) alert.since = -1;
        state.stopped = false;
        state.stats.add(sample, weight);
        state.history.push_back(std::move(sample));
        evaluateAlerts(*server, state);
    }
    prune();
    emit sampled();
}

void MonitoringService::evaluateAlerts(ServerProcess &server, ServerData &state)
{
    const auto limits = limits_.value(server.definition().id, preferences_.limits);
    const auto &sample = *state.latest();
    const auto high = [](std::optional<double> value, double threshold) {
        return QPair{value && threshold > 0 && *value >= threshold,
                     value && (threshold <= 0 || *value < threshold * 0.9)};
    };
    const auto low = [](std::optional<double> value, double threshold) {
        return QPair{value && threshold > 0 && *value <= threshold,
                     value && (threshold <= 0 || *value > threshold * 1.12)};
    };
    constexpr double mib = 1048576, gib = mib * 1024;
    const bool missing = !sample.process.workingSet || !sample.process.cpuTicks;
    const std::array readings{high(sample.cpu, limits.cpu), high(sample.process.workingSet, limits.memoryMiB * mib),
        low(host_.available, limits.hostFreeMiB * mib), low(state.disk.available, limits.freeGiB * gib),
        high(state.disk.partial ? std::optional<quint64>{} : state.disk.total, limits.directoryGiB * gib), QPair{missing, !missing}};
    const auto alertLabel = [this](std::size_t index) {
        switch (index) {
        case 0: return tr("Sustained CPU usage");
        case 1: return tr("High server working set");
        case 2: return tr("Low host memory");
        case 3: return tr("Low server-volume space");
        case 4: return tr("Server directory size threshold");
        default: return tr("Process monitoring unavailable");
        }
    };
    for (std::size_t i = 0; i < state.alerts.size(); ++i) {
        auto &alert = state.alerts[i];
        if (!limits.enabled) { alert.active = false; alert.since = -1; continue; }
        const auto [crossed, recovered] = readings[i];
        const auto change = alert.update(sample.monotonicMs, crossed, recovered, limits.seconds * 1000LL, limits.cooldown * 1000LL);
        if (change == AlertLatch::Change::None) continue;
        const auto label = alertLabel(i);
        const auto caption = change == AlertLatch::Change::Recovered ? tr("%1 recovered").arg(label) : label;
        state.recentAlerts.prepend(sample.time.toString("HH:mm:ss ") + caption);
        if (state.recentAlerts.size() > 20) state.recentAlerts.removeLast();
        if (change != AlertLatch::Change::Recovered) ++state.stats.alerts;
        if (change == AlertLatch::Change::Raised) {
            emit advisory(tr("%1 · %2").arg(server.definition().name, caption));
            if (i <= 2) {
                monitoring::LagIncident inc;
                inc.timestamp = sample.time;
                inc.monotonicMs = sample.monotonicMs;
                inc.serverId = server.definition().id;
                inc.session = server.session();
                inc.severity = (i == 2) ? monitoring::IncidentSeverity::Critical : monitoring::IncidentSeverity::Warning;
                inc.category = (i == 0) ? tr("CPU saturation") : tr("Memory pressure");
                inc.summary = caption;
                inc.metricsSnapshot = tr("CPU %1% · Working Set %2")
                    .arg(sample.cpu ? QString::number(*sample.cpu, 'f', 1) : QStringLiteral("—"),
                         formatBytes(sample.process.workingSet));
                inc.suggestion = (i == 0)
                    ? tr("Review active background workers, host CPU contention in Multicore, or compression thresholds.")
                    : tr("Verify host free memory and server working set growth; avoid running excessive concurrent worlds.");
                monitoring::appendBoundedIncident(state.incidents, std::move(inc));
            }
        }
    }
}

void MonitoringService::refreshDisk(const QString &id)
{
    if (!manager_.find(id) || !preferences_.enabled || !preferences_.disk) return;
    priorityScan_ = id;
    scanNext();
}

unsigned MonitoringService::scanProgress(const QString &id) const
{
    return scanId_ == id && visited_ ? visited_->load(std::memory_order_relaxed) : 0;
}

void MonitoringService::scanNext()
{
    if (!preferences_.enabled || !preferences_.disk || !scanId_.isEmpty()) return;
    auto *choice = priorityScan_.isEmpty() ? nullptr : manager_.find(priorityScan_);
    priorityScan_.clear();
    if (!choice) {
        qint64 oldest = now() - preferences_.diskSeconds * 1000LL;
        for (auto *server : manager_.servers()) {
            const auto *state = data(server->definition().id);
            const auto attempted = state ? state->diskAt : -1;
            if (!server->running() && server != manager_.active()) continue;
            if (attempted >= 0 && (attempted > oldest || (choice && oldest == -1))) continue;
            oldest = attempted;
            choice = server;
        }
    }
    if (!choice) return;
    scanId_ = choice->definition().id;
    scanPath_ = choice->definition().directory;
    scanLogPath_ = choice->logDirectory();
    scanCancel_ = std::make_shared<std::atomic_bool>(false);
    visited_ = std::make_shared<std::atomic_uint>(0);
    scanner_.setFuture(QtConcurrent::run([directory = scanPath_, logs = scanLogPath_, cancel = scanCancel_, visited = visited_] {
        return scanServerStorage(directory, logs, *cancel, *visited);
    }));
    emit storageChanged();
}

void MonitoringService::prune()
{
    const auto floor = now() - preferences_.retentionMinutes * 60000LL;
    for (auto it = data_.begin(); it != data_.end();) {
        const auto *server = manager_.find(it.key());
        if (!server) {
            if (scanId_ == it.key() && scanCancel_) scanCancel_->store(true);
            limits_.remove(it.key());
            it = data_.erase(it);
        } else {
            while (!it->history.empty() && (it->history.front().monotonicMs < floor || it->history.size() > historySampleLimit))
                it->history.pop_front();
            while (!it->gameplayHistory.empty() && it->gameplayHistory.front().monotonicMs < floor)
                it->gameplayHistory.pop_front();
            if (it->diskPath != server->definition().directory || it->logPath != server->logDirectory()) {
                it->diskAt = -1;
                it->disk = {};
            }
            ++it;
        }
    }
    if (!scanId_.isEmpty() && !manager_.find(scanId_) && scanCancel_) scanCancel_->store(true);
    if (preferences_.enabled && preferences_.disk && !manager_.servers().isEmpty()) {
        if (!diskTimer_.isActive()) diskTimer_.start(1000);
    } else {
        diskTimer_.stop();
    }
    updateSamplingTimer();
}
