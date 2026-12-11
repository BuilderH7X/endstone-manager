#include "ui/pages/Dashboard.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/PerformanceGraph.hpp"

#include <QComboBox>
#include <QFileDialog>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QScrollBar>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QTextBlock>
#include <QToolButton>
#include <QtConcurrentRun>
#include <cmath>

namespace {
const QStringList metricIconNames{"players", "cpu", "memory", "clock"};
}

QColor serverStatusColor(ServerProcess::State state, const Theme &theme)
{
    if (state == ServerProcess::State::Online)
        return theme.accent;
    if (state == ServerProcess::State::Error || state == ServerProcess::State::Crashed)
        return theme.error;
    return transitionalStatus(state) ? theme.warning : theme.muted;
}

bool transitionalStatus(ServerProcess::State state)
{
    return state == ServerProcess::State::Installing || state == ServerProcess::State::Starting
        || state == ServerProcess::State::Stopping || state == ServerProcess::State::Restarting;
}

Dashboard::Dashboard(MonitoringService &monitor, QWidget *parent) : QWidget(parent), monitor_(monitor)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 23, 28, 22);
    layout->setSpacing(14);

    auto *heading = new QHBoxLayout;
    auto *headingText = new QVBoxLayout;
    headingText->setSpacing(3);
    headingText->addWidget(label(tr("Dashboard"), "heading"));
    headingText->addWidget(label(tr("Minecraft Bedrock · Endstone Server"), "muted"));
    heading->addLayout(headingText);
    heading->addStretch();
    versions_ = label({}, "caption");
    heading->addWidget(versions_, 0, Qt::AlignTop);
    layout->addLayout(heading);

    auto *serverCard = panel("serverCard");
    auto *serverLayout = new QGridLayout(serverCard);
    serverLayout->setContentsMargins(16, 13, 16, 13);
    serverLayout->setHorizontalSpacing(13);
    auto *tile = panel("serverMark");
    tile->setFixedSize(43, 43);
    auto *tileLayout = new QHBoxLayout(tile);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    serverIcon_ = label({});
    tileLayout->addWidget(serverIcon_, 0, Qt::AlignCenter);
    serverLayout->addWidget(tile, 0, 0);
    auto *nameColumn = new QVBoxLayout;
    nameColumn->setSpacing(3);
    name_ = label({}, "serverName");
    name_->setWordWrap(true);
    address_ = label({}, "caption");
    nameColumn->addWidget(name_);
    nameColumn->addWidget(address_);
    serverLayout->addLayout(nameColumn, 0, 1);
    auto *stateRow = new QHBoxLayout;
    stateRow->setSpacing(5);
    dot_ = new StatusDot;
    status_ = label({}, "smallStrong");
    status_->setObjectName("dashboardStatus");
    stateRow->addWidget(dot_);
    stateRow->addWidget(status_);
    stateRow->addStretch();
    serverLayout->addLayout(stateRow, 0, 2);
    serverLayout->setColumnStretch(2, 1);
    auto *actionRow = new QHBoxLayout;
    actionRow->setSpacing(7);
    actions_ = {new ActionButton(tr("Start"), "start", true), new ActionButton(tr("Stop"), "stop"),
                new ActionButton(tr("Restart"), "restart"), new ActionButton(tr("Force stop"), "force"),
                new ActionButton(tr("Open console"), "send")};
    const char *actionNames[] = {"startServer", "stopServer", "restartServer", "forceStopServer"};
    for (int i = 0; i < 4; ++i) {
        actions_[i]->setObjectName(QString::fromLatin1(actionNames[i]));
        actionRow->addWidget(actions_[i]);
    }
    serverLayout->addLayout(actionRow, 0, 3);
    connect(actions_[0], &QPushButton::clicked, this, [this] { if (server_) server_->start(); });
    connect(actions_[1], &QPushButton::clicked, this, [this] { if (server_) server_->stop(); });
    connect(actions_[2], &QPushButton::clicked, this, [this] { if (server_) server_->restart(); });
    connect(actions_[3], &QPushButton::clicked, this, [this] {
        if (forceStopRequested)
            forceStopRequested();
    });
    layout->addWidget(serverCard);

    auto *metrics = new QGridLayout;
    metrics->setSpacing(12);
    const QStringList names{tr("Online players"), tr("CPU usage"), tr("RAM usage"), tr("Uptime")};
    const QStringList details{tr("Server capacity"), tr("Since last start")};
    for (int i = 0; i < 4; ++i) {
        auto *card = panel();
        auto *column = new QVBoxLayout(card);
        column->setContentsMargins(14, 11, 14, 12);
        column->setSpacing(5);
        auto *title = new QHBoxLayout;
        title->setSpacing(7);
        metricIcons_[i] = label({});
        title->addWidget(metricIcons_[i]);
        title->addWidget(label(names[i], "caption"));
        title->addStretch();
        column->addLayout(title);
        metricValues_[i] = label({}, "metric");
        column->addWidget(metricValues_[i]);
        if (i == 1 || i == 2) {
            auto *meter = new QProgressBar;
            meter->setRange(0, 1000);
            meter->setTextVisible(false);
            meter->setFixedHeight(5);
            meter->setAccessibleName(names[i]);
            meters_[i - 1] = meter;
            column->addSpacing(5);
            column->addWidget(meter);
        } else {
            column->addWidget(label(details[i == 0 ? 0 : 1], "caption"));
        }
        column->addStretch();
        metrics->addWidget(card, 0, i);
        metrics->setColumnStretch(i, 1);
    }
    layout->addLayout(metrics);

    auto *performance = panel();
    auto *performanceLayout = new QVBoxLayout(performance);
    performanceLayout->setContentsMargins(16, 13, 16, 10);
    performanceLayout->setSpacing(7);
    auto *performanceHeading = new QHBoxLayout;
    auto *performanceTitle = new QVBoxLayout;
    performanceTitle->setSpacing(3);
    performanceTitle->addWidget(label(tr("Server performance"), "section"));
    sampleStatus_ = label({}, "caption");
    performanceTitle->addWidget(sampleStatus_);
    gameplayStatus_ = label({}, "caption");
    performanceTitle->addWidget(gameplayStatus_);
    performanceHeading->addLayout(performanceTitle);
    performanceHeading->addStretch();
    metric_ = new QComboBox;
    metric_->setObjectName("dashboardMetric");
    metric_->setAccessibleName(tr("Graph metric"));
    metric_->addItems({tr("CPU + memory"), tr("CPU"), tr("Memory"), tr("Process I/O"), tr("Process count"),
        tr("TPS"), tr("MSPT"), tr("Online players")});
    range_ = new QComboBox;
    range_->setObjectName("dashboardRange");
    range_->setAccessibleName(tr("Graph time range"));
    range_->addItem(tr("Last 60 seconds"), 60);
    range_->addItem(tr("Last 5 minutes"), 300);
    range_->addItem(tr("Last 15 minutes"), 900);
    range_->addItem(tr("Last hour"), 3600);
    range_->setCurrentIndex(range_->findData(monitor_.preferences().range));
    performanceHeading->addWidget(metric_);
    performanceHeading->addWidget(range_);
    auto *performancePage = new ActionButton(tr("Performance"));
    performanceHeading->addWidget(performancePage);
    connect(performancePage, &QPushButton::clicked, this, [this] {
        if (performanceRequested) performanceRequested();
    });
    performanceLayout->addLayout(performanceHeading);
    gameplayValues_ = label({}, "caption");
    gameplayValues_->setObjectName("dashboardGameplayReadings");
    gameplayValues_->setWordWrap(true);
    performanceLayout->addWidget(gameplayValues_);
    graph_ = new PerformanceGraph;
    performanceLayout->addWidget(graph_, 1);
    layout->addWidget(performance, 1);

    auto *detailsPanel = panel();
    auto *detailsLayout = new QVBoxLayout(detailsPanel);
    auto *detailsBar = new QHBoxLayout;
    more_ = new ActionButton(tr("Resource details"), "configuration");
    refreshDisk_ = new ActionButton(tr("Scan storage"), "files");
    alerts_ = new ActionButton(tr("Alerts"), "settings");
    export_ = new ActionButton(tr("Export"), "send");
    detailsBar->addWidget(more_);
    detailsBar->addStretch();
    detailsBar->addWidget(refreshDisk_);
    detailsBar->addWidget(alerts_);
    detailsBar->addWidget(export_);
    detailsLayout->addLayout(detailsBar);
    details_ = new QWidget;
    auto *detailRows = new QVBoxLayout(details_);
    detailRows->setContentsMargins(8, 4, 8, 8);
    resourceDetails_ = label({}, "caption");
    hostDetails_ = label({}, "caption");
    storageDetails_ = label({}, "caption");
    healthDetails_ = label({}, "caption");
    for (auto *row : {resourceDetails_, hostDetails_, storageDetails_, healthDetails_}) {
        row->setWordWrap(true);
        detailRows->addWidget(row);
    }
    detailsLayout->addWidget(details_);
    details_->hide();
    layout->addWidget(detailsPanel);
    connect(more_, &QPushButton::clicked, this, [this] { details_->setVisible(details_->isHidden()); });
    connect(refreshDisk_, &QPushButton::clicked, this, [this] {
        if (server_) monitor_.refreshDisk(server_->definition().id);
    });
    connect(alerts_, &QPushButton::clicked, this, [this] {
        if (server_ && configureAlerts) configureAlerts(server_->definition().id);
    });
    connect(export_, &QPushButton::clicked, this, &Dashboard::exportResources);
    connect(metric_, &QComboBox::currentIndexChanged, this, [this] { updateResources(true); });
    connect(range_, &QComboBox::currentIndexChanged, this, [this] { updateResources(true); });
    connect(&monitor_, &MonitoringService::sampled, this, [this] { updateResources(); });
    connect(&monitor_, &MonitoringService::gameplaySampled, this, [this](const QString &id) {
        if (server_ && server_->definition().id == id && isVisible()) {
            updateMetrics();
            if (metric_->currentIndex() >= int(PerformanceGraph::Metric::Tps)) updateResources();
        }
    });
    connect(&monitor_, &MonitoringService::storageChanged, this, &Dashboard::updateStorage);
    connect(&monitor_, &MonitoringService::preferencesChanged, this, [this] {
        const QSignalBlocker block(range_);
        range_->setCurrentIndex(range_->findData(monitor_.preferences().range));
        updateResources(true);
    });
    counters_.setStartValue(0.0);
    counters_.setEndValue(1.0);
    counters_.setDuration(260);
    counters_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&counters_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const double t = value.toDouble();
        for (std::size_t i = 0; i < targets_.size(); ++i)
            displayed_[i] = targets_[i] && from_[i] ? std::optional(std::lerp(*from_[i], *targets_[i], t)) : targets_[i];
        renderCounters(displayed_[0].value_or(0), displayed_[1].value_or(0),
                       displayed_[2].value_or(0), displayed_[3].value_or(0));
    });

    auto *consoleHeading = new QHBoxLayout;
    consoleHeading->addWidget(label(tr("Live console"), "section"));
    consoleHeading->addStretch();
    consoleHeading->addWidget(actions_[4]);
    connect(actions_[4], &QPushButton::clicked, this, [this] {
        if (consoleRequested)
            consoleRequested();
    });
    layout->addLayout(consoleHeading);
    console_ = new ConsolePanel(true);
    layout->addWidget(console_);

    updateStatus();
}

void Dashboard::setServer(ServerProcess *server)
{
    if (server_ != server) {
        switched_ = true;
        if (server_) {
            disconnect(server_, nullptr, this, nullptr);
            disconnect(&server_->companion(), nullptr, this, nullptr);
        }
        server_ = server;
        console_->setServer(server);
        if (server) {
            connect(server, &ServerProcess::stateChanged, this, [this] {
                updateStatus();
                updateResources();
            });
            connect(server, &ServerProcess::tick, this, &Dashboard::updateMetrics);
            connect(server, &ServerProcess::metadataChanged, this, &Dashboard::updateStatus);
            connect(&server->companion(), &CompanionConnection::stateChanged, this, &Dashboard::updateMetrics);
        }
    }
    updateStatus();
    updateResources(switched_);
}

void Dashboard::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    const QColor colors[]{theme.accent, theme.accent, theme.info, theme.muted};
    for (int i = 0; i < 4; ++i)
        metricIcons_[i]->setPixmap(interfaceIcon(metricIconNames[i], colors[i]).pixmap(QSize(16, 16), devicePixelRatioF()));
    for (int i = 0; i < 2; ++i) {
        meters_[i]->setStyleSheet(QString("QProgressBar { background:%1; border:0; border-radius:2px; }"
            "QProgressBar::chunk { background:%2; border-radius:2px; }")
            .arg(theme.border.name(), colors[i + 1].name()));
    }
    serverIcon_->setPixmap(interfaceIcon("servers", theme.accent).pixmap(QSize(24, 24), devicePixelRatioF()));
    for (auto *action : actions_)
        action->setAppearance(theme, animated);
    for (auto *button : {more_, refreshDisk_, alerts_, export_}) button->setAppearance(theme, animated);
    graph_->setAppearance(theme, animated);
    console_->setAppearance(theme);
    updateStatus();
    updateResources(true);
}

void Dashboard::updateStatus()
{
    const auto state = server_ ? server_->state() : ServerProcess::State::Offline;
    const QColor color = serverStatusColor(state, theme_);
    dot_->setStatus(color, animated_ && transitionalStatus(state));
    status_->setText(server_ ? server_->status() : tr("Offline"));
    status_->setToolTip(server_ ? server_->detail() : QString{});
    status_->setStyleSheet(QString("color: %1; font-weight:650;").arg(color.name()));
    actions_[0]->setEnabled(server_ && server_->canStart());
    actions_[1]->setEnabled(server_ && (server_->canStop() || (state == ServerProcess::State::Error && server_->running())));
    actions_[2]->setEnabled(server_ && server_->canRestart());
    actions_[3]->setEnabled(server_ && server_->running());
    name_->setText(server_ ? server_->definition().name : tr("No server selected"));
    address_->setText(server_ ? server_->definition().addressWithPort()
        : tr("Create or import a server in Servers."));
    versions_->setText(server_ ? versionSummary(server_->definition()) : QString{});
    const QPixmap custom(server_ ? server_->definition().icon : QString{});
    const QSize iconSize(24, 24);
    serverIcon_->setPixmap(custom.isNull() ? interfaceIcon("servers", theme_.accent).pixmap(iconSize, devicePixelRatioF())
        : custom.scaled(iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    updateMetrics();
    refreshDisk_->setEnabled(server_ && monitor_.preferences().enabled && monitor_.preferences().disk);
    alerts_->setEnabled(server_);
    export_->setEnabled(server_ && !exporting_);
    if (!server_ || !server_->running()) {
        counters_.stop();
        displayed_ = {};
        targets_ = {};
        renderCounters(0, 0, 0, 0);
    }
}

void Dashboard::updateMetrics()
{
    const auto *data = server_ ? monitor_.data(server_->definition().id) : nullptr;
    const auto *sample = data && data->gameplaySession == server_->session() && !data->gameplayHistory.empty()
        ? &data->gameplayHistory.back() : nullptr;
    const bool fresh = sample && server_->companion().supports("telemetry") && monitor_.now() - sample->monotonicMs < 16000;
    const auto *gameplay = fresh ? sample->gameplay.get() : nullptr;
    const auto reading = [](std::optional<double> number, int decimals = 1) {
        return number ? QString::number(*number, 'f', decimals) : QStringLiteral("N/A");
    };
    const auto playerCount = gameplay && gameplay->players
        ? tr("%1 / %2").arg(reading(gameplay->players, 0), reading(gameplay->capacity, 0)) : tr("N/A");
    metricValues_[0]->setText(playerCount);
    metricValues_[3]->setText(server_ && server_->uptime() > 0 ? formatUptime(server_->uptime()) : tr("—"));
    const auto link = server_ ? server_->companion().status() : tr("Companion unavailable");
    gameplayStatus_->setText(!sample ? link : tr("%1 · %2 %3").arg(link,
        fresh ? tr("Last telemetry") : tr("Stale since"), sample->time.toLocalTime().toString("HH:mm:ss")));
    gameplayValues_->setText(gameplay ? tr("TPS %1 · Avg %2 · Low %3      MSPT %4 · Avg %5 · Peak %6"
        "      Tick usage %7 · Avg ping %8 ms")
        .arg(reading(gameplay->tps), reading(gameplay->averageTps), reading(data->lowestTps),
             reading(gameplay->mspt), reading(gameplay->averageMspt), reading(data->peakMspt),
             formatPercent(gameplay->tickUsage), reading(gameplay->ping))
        : tr("TPS N/A · MSPT N/A · Tick usage N/A"));
    gameplayValues_->setStyleSheet(fresh && data->lag.active
        ? QStringLiteral("color:%1").arg(theme_.warning.name()) : QString{});
}

void Dashboard::renderCounters(double cpu, double memory, double cpuFill, double memoryFill)
{
    metricValues_[1]->setText(formatPercent(displayed_[0] ? std::optional(cpu) : std::nullopt));
    metricValues_[2]->setText(formatBytes(displayed_[1] ? std::optional(static_cast<quint64>(memory)) : std::nullopt));
    meters_[0]->setValue(qRound(qBound(0.0, cpuFill, 100.0) * 10));
    meters_[1]->setValue(qRound(qBound(0.0, memoryFill, 100.0) * 10));
    meters_[0]->setVisible(displayed_[0].has_value());
    meters_[1]->setVisible(displayed_[3].has_value());
}

void Dashboard::updateResources(bool transition)
{
    if (!isVisible() && !transition) return;
    const auto &prefs = monitor_.preferences();
    const auto *data = server_ ? monitor_.data(server_->definition().id) : nullptr;
    const auto *current = data && prefs.enabled && !data->stopped && server_->running()
        && data->session == server_->session() ? data->latest() : nullptr;
    const auto &host = monitor_.host();
    const auto memory = current ? (prefs.privateMemory ? current->process.privateCommit : current->process.workingSet) : std::nullopt;
    const auto percent = current ? (prefs.coreCpu ? current->coreCpu : current->cpu) : std::nullopt;
    counters_.stop();
    from_ = displayed_;
    targets_ = {percent, memory, current ? current->cpu : std::nullopt,
        current && current->process.workingSet && host.physical.value_or(0) && !prefs.privateMemory
            ? std::optional(100.0 * *current->process.workingSet / *host.physical) : std::nullopt};
    if (animated_ && isVisible() && current && !switched_ && from_ != targets_) counters_.start();
    else {
        displayed_ = targets_;
        renderCounters(displayed_[0].value_or(0), displayed_[1].value_or(0),
                       displayed_[2].value_or(0), displayed_[3].value_or(0));
    }
    switched_ = false;
    static const std::deque<ResourceSample> empty;
    const auto graphMetric = static_cast<PerformanceGraph::Metric>(metric_->currentIndex());
    const bool gameplay = graphMetric >= PerformanceGraph::Metric::Tps;
    const auto &history = gameplay ? (data ? data->gameplayHistory : empty) : (data && prefs.enabled ? data->history : empty);
    graph_->setSamples(history, monitor_.now(), range_->currentData().toInt(),
                       gameplay ? 5000 : prefs.interval, graphMetric,
                       prefs.coreCpu, prefs.privateMemory, transition);
    const bool partial = current && current->process.partialMemory;
    sampleStatus_->setText(!prefs.enabled ? tr("Monitoring disabled") : current
        ? tr("%1 · Sampled %2").arg(partial ? tr("Partial measurement") : tr("Monitoring active"),
                                     current->time.toString("HH:mm:ss"))
        : server_ && server_->running() ? tr("Waiting for measurements") : tr("No live samples"));
    metricValues_[1]->setToolTip(tr("%1. CPU time divided by measured elapsed time.%2")
        .arg(prefs.coreCpu ? tr("Logical core equivalent") : tr("Share of total host capacity"),
             prefs.coreCpu ? QString{} : tr(" Divided across host logical processors.")));
    metricValues_[2]->setToolTip(prefs.privateMemory ? tr("Private committed virtual memory")
        : tr("Sum of resident memory across managed processes. Shared pages may be counted more than once."));
    const ProcessCounters values = current ? current->process : ProcessCounters{};
    const SessionStatistics stats = data && server_ && data->session == server_->session() ? data->stats : SessionStatistics{};
    const auto average = stats.cpuWeight ? std::optional(stats.cpuSum / stats.cpuWeight) : std::nullopt;
    const auto averageMemory = stats.memoryWeight
        ? std::optional(static_cast<quint64>(stats.memorySum / stats.memoryWeight)) : std::nullopt;
    resourceDetails_->setText(tr("Server processes %1 · Working set %2 · Private commit %3\n"
        "Process I/O read %4 · write %5\n"
        "Session averages: CPU %6, working set %7 · Peaks: CPU %8, working set %9, commit %10, processes %11\n"
        "Session I/O read %12, written %13 · Samples %14 valid / %15 incomplete · Duration %16")
        .arg(values.processCount ? QString::number(*values.processCount) : tr("N/A"),
             formatBytes(values.workingSet), formatBytes(values.privateCommit),
             formatRate(current ? current->readRate : std::nullopt), formatRate(current ? current->writeRate : std::nullopt),
             formatPercent(average), formatBytes(averageMemory), formatPercent(stats.peakCpu), formatBytes(stats.peakWorkingSet))
        .arg(formatBytes(stats.peakPrivateCommit), stats.peakProcesses ? QString::number(*stats.peakProcesses) : tr("N/A"),
             formatBytes(stats.readBytes), formatBytes(stats.writtenBytes)).arg(stats.valid).arg(stats.unavailable)
        .arg(server_ && server_->session() ? formatUptime(server_->sessionDurationMs() / 1000) : tr("N/A")));
    const auto hostUsed = host.physical && *host.physical && host.available && *host.available <= *host.physical
        ? std::optional(100.0 * (*host.physical - *host.available) / *host.physical) : std::nullopt;
    hostDetails_->setVisible(prefs.showHost);
    hostDetails_->setText(tr("Host CPU %1 · %2 logical processors · RAM %3 total, %4 available, %5 in use")
        .arg(formatPercent(monitor_.hostCpu()), host.processors ? QString::number(host.processors) : tr("N/A"),
             formatBytes(host.physical), formatBytes(host.available), formatPercent(hostUsed)));
    auto health = server_ ? server_->status() : tr("Offline");
    if (server_ && server_->running()) {
        if (!prefs.enabled) health = tr("Monitoring disabled");
        else if (data && data->pressure()) health = tr("Resource pressure");
        else if (!current || !current->process.workingSet || !current->process.cpuTicks) health = tr("Monitoring unavailable");
    }
    healthDetails_->setText(tr("Process health: %1 · PID %2 · Last online %3 · Session alerts %4\n"
        "Automatic restarts %5 · Recorded crashes %6%7")
        .arg(health, server_ && server_->pid() ? QString::number(server_->pid()) : tr("N/A"),
             server_ && server_->definition().lastStarted.isValid()
                 ? server_->definition().lastStarted.toLocalTime().toString("yyyy-MM-dd HH:mm:ss") : tr("N/A"))
        .arg(stats.alerts)
        .arg(server_ ? QString::number(server_->automaticRestarts()) : tr("N/A"),
             server_ ? QString::number(server_->definition().crashHistory.size()) : tr("N/A"))
        .arg(data && !data->recentAlerts.isEmpty() ? "\n" + data->recentAlerts.mid(0, 3).join("\n") : QString{}));
    healthDetails_->setStyleSheet(data && data->pressure() && server_ && server_->running()
        ? QStringLiteral("color:%1").arg(theme_.warning.name()) : QString{});
    updateStorage();
}

void Dashboard::updateStorage()
{
    const QString id = server_ ? server_->definition().id : QString{};
    const auto *data = monitor_.data(id);
    const auto &prefs = monitor_.preferences();
    const DiskUsage disk = data && prefs.disk && prefs.enabled ? data->disk : DiskUsage{};
    refreshDisk_->setEnabled(server_ && prefs.enabled && prefs.disk && !monitor_.scanning(id));
    const auto timing = monitor_.scanning(id) ? tr("Scanning · %1 entries").arg(monitor_.scanProgress(id))
        : disk.time.isValid() ? (disk.partial ? tr("Partial scan at %1") : tr("Scanned at %1")).arg(disk.time.toString("HH:mm:ss"))
        : !prefs.disk || !prefs.enabled ? tr("Storage scans disabled") : tr("Waiting for storage scan");
    storageDetails_->setText(tr("Storage · Server files %1 · Worlds %2 · Plugins %3 · Manager logs %4\n"
        "Server volume %5 available / %6 · %7")
        .arg(formatBytes(disk.total), formatBytes(disk.worlds), formatBytes(disk.plugins), formatBytes(disk.logs),
             formatBytes(disk.available), formatBytes(disk.capacity), timing));
}

void Dashboard::exportResources()
{
    if (!server_ || exporting_) return;
    const QPointer<ServerProcess> target(server_);
    const auto *state = monitor_.data(server_->definition().id);
    if (!state || state->history.empty()) { if (notify) notify(tr("No resource history to export")); return; }
    const auto path = QFileDialog::getSaveFileName(this, tr("Export resource history"), "resources.json",
                                                  tr("JSON (*.json);;CSV (*.csv)"));
    if (path.isEmpty() || !target || target != server_) return;
    state = monitor_.data(target->definition().id);
    if (!state || state->history.empty()) return;
    auto *watcher = new QFutureWatcher<QString>(this);
    exporting_ = true;
    export_->setEnabled(false);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        exporting_ = false;
        export_->setEnabled(server_);
        if (notify) notify(watcher->result().isEmpty() ? tr("Resource history exported") : watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([path, history = state->history, stats = state->stats,
                                         duration = target->sessionDurationMs(), id = state->session] {
        const auto number = [](auto value) -> QJsonValue {
            return value ? QJsonValue(double(*value)) : QJsonValue(QJsonValue::Null);
        };
        QJsonArray samples;
        const QJsonObject session{{"durationMs", double(duration)}, {"validSamples", double(stats.valid)},
            {"incompleteSamples", double(stats.unavailable)}, {"alerts", double(stats.alerts)},
            {"averageCpuPercent", number(stats.cpuWeight ? std::optional(stats.cpuSum / stats.cpuWeight) : std::nullopt)},
            {"averageWorkingSetBytes", number(stats.memoryWeight ? std::optional(stats.memorySum / stats.memoryWeight) : std::nullopt)},
            {"peakCpuPercent", number(stats.peakCpu)}, {"peakWorkingSetBytes", number(stats.peakWorkingSet)},
            {"peakPrivateCommitBytes", number(stats.peakPrivateCommit)}, {"peakProcesses", number(stats.peakProcesses)},
            {"readBytes", number(stats.readBytes)}, {"writtenBytes", number(stats.writtenBytes)}};
        QByteArray csv("type,timestamp,session,cpuPercent,corePercent,workingSetBytes,privateCommitBytes,processCount,readBytesPerSecond,writeBytesPerSecond");
        const bool asCsv = path.endsWith(".csv", Qt::CaseInsensitive);
        const auto csvNumber = [](const QJsonValue &value) {
            return value.isNull() ? QByteArray{} : QByteArray::number(value.toDouble(), 'g', 16);
        };
        if (asCsv) {
            for (auto it = session.begin(); it != session.end(); ++it) csv += ',' + it.key().toUtf8();
            csv += "\nsession,," + QByteArray::number(id) + QByteArray(7, ',');
            for (auto it = session.begin(); it != session.end(); ++it) csv += ',' + csvNumber(it.value());
            csv += '\n';
        }
        for (const auto &point : history) {
            const auto time = point.time.toString(Qt::ISODateWithMs);
            const QList<QJsonValue> values{number(point.cpu), number(point.coreCpu), number(point.process.workingSet),
                number(point.process.privateCommit), number(point.process.processCount), number(point.readRate), number(point.writeRate)};
            if (asCsv) {
                csv += "sample," + time.toUtf8() + ',' + QByteArray::number(point.session);
                for (const auto &value : values) csv += ',' + csvNumber(value);
                csv += QByteArray(session.size(), ',') + '\n';
            } else {
                samples.append(QJsonObject{{"timestamp", time}, {"session", double(point.session)},
                    {"cpuPercent", values[0]}, {"corePercent", values[1]}, {"workingSetBytes", values[2]},
                    {"privateCommitBytes", values[3]}, {"processCount", values[4]},
                    {"readBytesPerSecond", values[5]}, {"writeBytesPerSecond", values[6]}});
            }
        }
        const auto bytes = asCsv ? csv : QJsonDocument(QJsonObject{{"sessionId", double(id)},
            {"session", session}, {"samples", samples}}).toJson();
        QSaveFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit() ? QString{} : file.errorString();
    }));
}

void Dashboard::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateMetrics();
    updateResources(true);
}

void Dashboard::hideEvent(QHideEvent *event)
{
    counters_.stop();
    QWidget::hideEvent(event);
}

ConsolePanel::ConsolePanel(bool compact, QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *frame = panel("consoleCard");
    auto *column = new QVBoxLayout(frame);
    column->setContentsMargins(12, 9, 12, 7);
    column->setSpacing(5);
    output_ = new QPlainTextEdit;
    output_->setObjectName("consoleOutput");
    output_->setAccessibleName(tr("Server console output"));
    output_->setReadOnly(true);
    output_->setLineWrapMode(QPlainTextEdit::NoWrap);
    output_->setMaximumBlockCount(compact ? 60 : 500);
    if (compact)
        output_->setFixedHeight(86);
    column->addWidget(output_, 1);
    auto *separator = panel("rule");
    separator->setFixedHeight(1);
    column->addWidget(separator);
    auto *row = new QHBoxLayout;
    row->addWidget(label(QStringLiteral("›"), "muted"));
    command_ = new QLineEdit;
    command_->setObjectName("consoleCommand");
    command_->setAccessibleName(tr("Server command"));
    command_->setMaxLength(512);
    row->addWidget(command_, 1);
    send_ = iconButton("send", tr("Submit server command"), theme_.accent);
    send_->setFixedSize(29, 27);
    row->addWidget(send_);
    column->addLayout(row);
    layout->addWidget(frame);
    const auto submit = [this] {
        const QPointer<ServerProcess> target(server_);
        const auto text = command_->text().trimmed();
        const auto forward = [this, target, text] {
            if (target && target == server_ && target->submitCommand(text))
                command_->clear();
        };
        if (target && destructiveCommand(text.startsWith('/') ? text.mid(1) : text)) {
            auto *confirm = new QMessageBox(QMessageBox::Warning, tr("Confirm command"),
                tr("Run this command on %1?").arg(target->definition().name),
                QMessageBox::Yes | QMessageBox::Cancel, this);
            confirm->setTextFormat(Qt::PlainText);
            confirm->setDefaultButton(QMessageBox::Cancel);
            confirm->setAttribute(Qt::WA_DeleteOnClose);
            connect(confirm, &QMessageBox::finished, this, [forward](int result) {
                if (result == QMessageBox::Yes) forward();
            });
            confirm->open();
        } else {
            forward();
        }
    };
    connect(send_, &QToolButton::clicked, this, submit);
    connect(command_, &QLineEdit::returnPressed, this, submit);
    setAppearance(theme_);
    updateInput();
}

void ConsolePanel::setServer(ServerProcess *server)
{
    if (server_ == server)
        return;
    if (server_)
        disconnect(server_, nullptr, this, nullptr);
    server_ = server;
    command_->clear();
    if (server) {
        connect(server, &ServerProcess::stateChanged, this, &ConsolePanel::updateInput);
        connect(server, &ServerProcess::logsChanged, this, &ConsolePanel::flushLogs);
    }
    setAppearance(theme_);
    updateInput();
}

void ConsolePanel::setAppearance(const Theme &theme)
{
    theme_ = theme;
    send_->setIcon(interfaceIcon("send", theme.accent));
    output_->clear();
    lastSequence_ = 0;
    flushLogs();
}

void ConsolePanel::flushLogs()
{
    if (!server_ || !isVisible() || server_->logs().empty() || lastSequence_ == server_->sequence())
        return;
    auto *scroll = output_->verticalScrollBar();
    const bool follow = scroll->value() == scroll->maximum();
    const auto &logs = server_->logs();
    const auto first = logs.front()->sequence;
    const auto lower = qMax(lastSequence_ + 1, (logs.end() - qMin(qsizetype(logs.size()), qsizetype(60)))->get()->sequence);
    QTextCursor cursor(output_->document());
    cursor.movePosition(QTextCursor::End);
    cursor.beginEditBlock();
    for (auto id = lower; id <= server_->sequence(); ++id) {
        const auto &line = *logs[static_cast<std::size_t>(id - first)];
        if (!output_->document()->isEmpty())
            cursor.insertBlock();
        QTextCharFormat format;
        format.setForeground(theme_.muted);
        cursor.insertText(QStringLiteral("[%1]  ").arg(line.time.toString("HH:mm:ss")), format);
        const bool error = line.level == LogLevel::Error || line.level == LogLevel::Fatal;
        format.setForeground(error ? theme_.error : (line.level == LogLevel::Warning ? theme_.warning : theme_.accent));
        cursor.insertText(QStringLiteral("[%1]  ").arg(levelName(line.level)), format);
        format.setForeground(theme_.text);
        cursor.insertText(line.message.left(1024), format);
        lastSequence_ = id;
    }
    cursor.endEditBlock();
    if (follow)
        scroll->setValue(scroll->maximum());
}

void ConsolePanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    flushLogs();
}

void ConsolePanel::updateInput()
{
    const bool online = server_ && server_->state() == ServerProcess::State::Online;
    command_->setEnabled(online);
    send_->setEnabled(online);
    command_->setPlaceholderText(online ? tr("Enter a server command…") : tr("Commands are available when the server is online"));
}
