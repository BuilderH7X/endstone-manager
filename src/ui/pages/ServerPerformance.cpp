#include "ui/pages/ServerPerformance.hpp"
#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"
#include "server/ServerManager.hpp"
#include "services/OptimizerIntegration.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/PerformanceGraph.hpp"

#include <QComboBox>
#include <QFileDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
QString number(const QJsonValue &val, int decimals = 2)
{
    return val.isDouble() ? QString::number(val.toDouble(), 'f', decimals) : QStringLiteral("N/A");
}
QJsonValue reading(std::optional<double> value) { return value ? QJsonValue(*value) : QJsonValue(); }
double percentile(const QList<double> &sorted, double percentage)
{
    return sorted[qMax(0, int(std::ceil(sorted.size() * percentage)) - 1)];
}
}

ServerPerformance::ServerPerformance(ServerManager &manager, MonitoringService &monitor)
    : manager_(manager), monitor_(monitor)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    outer->addWidget(scroll);
    auto *page = new QWidget;
    page->setObjectName("pageRoot");
    page->setAttribute(Qt::WA_StyledBackground);
    scroll->setWidget(page);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 12, 18, 16);
    layout->setSpacing(10);

    // Compact Row 1: Title + summary left | Optimization buttons right
    auto *headerRow = new QHBoxLayout;
    headerRow->setSpacing(10);
    auto *titleCol = new QVBoxLayout;
    titleCol->setSpacing(2);
    titleCol->addWidget(label(tr("Server Performance"), "section"));
    summary_ = label({}, "caption");
    summary_->setWordWrap(true);
    titleCol->addWidget(summary_);
    headerRow->addLayout(titleCol, 1);

    auto *optimizer = new ActionButton(tr("Optimizer status"));
    auto *optimization = new ActionButton(tr("Optimization Center"), "optimization", true);
    optimization->setObjectName("openOptimizationCenter");
    headerRow->addWidget(optimization, 0, Qt::AlignTop);
    headerRow->addWidget(optimizer, 0, Qt::AlignTop);
    layout->addLayout(headerRow);

    connect(optimization, &QPushButton::clicked, this, [this] { if (openOptimization) openOptimization(); });
    connect(optimizer, &QPushButton::clicked, this, [this] {
        auto *server = manager_.active();
        QMessageBox details(QMessageBox::Information, tr("Endstone Optimizer"),
                            server ? optimizerSummary(*server) : tr("Select a server first."), QMessageBox::Close, this);
        details.setTextFormat(Qt::PlainText);
        details.exec();
    });

    // Compact Row 2: Selectors left | Actions right
    range_ = new QComboBox;
    for (const auto &[title, seconds] : {std::pair{tr("Last 60 seconds"), 60}, {tr("Last 5 minutes"), 300},
         {tr("Last 15 minutes"), 900}, {tr("Last hour"), 3600}})
        range_->addItem(title, seconds);
    auto *selections = new QHBoxLayout;
    selections->setSpacing(6);
    metric_ = new QComboBox;
    metric_->setAccessibleName(tr("Primary measured metric"));
    const QStringList metrics{tr("CPU + RAM"), tr("CPU"), tr("RAM"), tr("Process I/O"), tr("Processes"),
        tr("TPS"), tr("MSPT"), tr("Players"), tr("Tick usage"), tr("Average ping")};
    metric_->addItems(metrics);
    metric_->setCurrentIndex(int(PerformanceGraph::Metric::Tps));
    selections->addWidget(metric_);
    selections->addWidget(range_);
    auto *cadence = new QComboBox;
    cadence->setObjectName("performanceRenderCadence");
    cadence->setAccessibleName(tr("Chart render cadence"));
    cadence->addItem(tr("Render: 250 ms"), 250);
    cadence->addItem(tr("Render: 500 ms"), 500);
    cadence->addItem(tr("Render: 1,000 ms"), 1000);
    selections->addWidget(cadence);
    selections->addStretch();
    auto *pause = new ActionButton(tr("Pause charts"));
    pause->setObjectName("pausePerformanceCharts");
    pause->setCheckable(true);
    pause->setToolTip(tr("Pause the display while measurements continue."));
    selections->addWidget(pause);
    auto *exportCsv = new ActionButton(tr("Export CSV…"), "files");
    exportCsv->setObjectName("performanceExportCsv");
    selections->addWidget(exportCsv);
    auto *resetZoomBtn = new ActionButton(tr("Reset zoom"), "search");
    selections->addWidget(resetZoomBtn);
    connect(pause, &QPushButton::toggled, this, [this, pause](bool paused) {
        displayPaused_ = paused;
        renderTimer_.stop();
        pause->setText(paused ? tr("Resume charts") : tr("Pause charts"));
        range_->setEnabled(!paused);
        metric_->setEnabled(!paused);
        if (!paused && isVisible()) refresh();
    });
    connect(cadence, &QComboBox::currentIndexChanged, this, [this, cadence] {
        renderTimer_.setInterval(cadence->currentData().toInt());
    });
    connect(resetZoomBtn, &QPushButton::clicked, this, [this] {
        tps_->resetZoom();
        mspt_->resetZoom();
    });
    connect(exportCsv, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, tr("Export graph telemetry CSV"), "telemetry.csv", tr("CSV (*.csv)"));
        if (path.isEmpty()) return;
        QString err;
        if (!tps_->exportCsv(path, &err))
            QMessageBox::warning(this, tr("Export failed"), err);
    });
    layout->addLayout(selections);

    auto *graphs = new QHBoxLayout;
    graphs->setSpacing(10);
    auto *primaryChartTitle = label(metric_->currentText(), "smallStrong");
    connect(metric_, &QComboBox::currentTextChanged, primaryChartTitle, &QLabel::setText);
    for (auto **target : {&tps_, &mspt_}) {
        auto *card = panel("card", page);
        auto *column = new QVBoxLayout(card);
        column->setContentsMargins(12, 10, 12, 10);
        column->setSpacing(6);
        column->addWidget(target == &tps_ ? primaryChartTitle : label(tr("MSPT (ms)"), "smallStrong", card));
        *target = new PerformanceGraph;
        column->addWidget(*target);
        graphs->addWidget(card, 1);
    }
    layout->addLayout(graphs);
    layout->addWidget(label(tr("Before and after comparison"), "section"));
    workload_ = new QLineEdit;
    workload_->setPlaceholderText(tr("Workload notes for this capture"));
    layout->addWidget(workload_);
    auto *tools = new QHBoxLayout;
    auto *before = new ActionButton(tr("Capture baseline"));
    auto *after = new ActionButton(tr("Capture after"));
    auto *save = new ActionButton(tr("Export comparison"));
    for (auto *button : {before, after, save}) tools->addWidget(button);
    tools->addStretch();
    layout->addLayout(tools);
    comparison_ = label({}, "caption");
    comparison_->setWordWrap(true);
    layout->addWidget(comparison_);
    auto *compared = new QHBoxLayout;
    for (auto **graph : {&beforeGraph_, &afterGraph_}) {
        auto *column = new QVBoxLayout;
        column->addWidget(label(graph == &beforeGraph_ ? tr("Baseline MSPT") : tr("After MSPT"), "caption"));
        *graph = new PerformanceGraph;
        (*graph)->hide();
        column->addWidget(*graph);
        compared->addLayout(column, 1);
    }
    layout->addLayout(compared);
    layout->addWidget(label(tr("Content change timeline"), "section"));
    timeline_ = new QListWidget;
    timeline_->setMaximumHeight(110);
    layout->addWidget(timeline_);
    connect(before, &QPushButton::clicked, this, [this] { capture(true); });
    connect(after, &QPushButton::clicked, this, [this] { capture(false); });
    connect(save, &QPushButton::clicked, this, &ServerPerformance::exportReport);
    connect(range_, &QComboBox::currentIndexChanged, this, &ServerPerformance::refresh);
    connect(metric_, &QComboBox::currentIndexChanged, this, &ServerPerformance::refresh);
    connect(&manager_, &ServerManager::activeChanged, this, [this, pause] {
        const auto wasPaused = pause->isChecked();
        pause->setChecked(false);
        if (isVisible()) {
            if (!wasPaused) refresh();
            refreshTimeline();
        }
    });
    const auto record = [this](ServerProcess *server, const QString &message) {
        if (!server) return;
        auto &events = liveEvents_[server->definition().id];
        events.prepend(QDateTime::currentDateTime().toString("HH:mm:ss") + " · " + message);
        if (events.size() > 80) events.removeLast();
        if (isVisible() && manager_.active() == server) refreshTimeline();
    };
    const auto attach = [this, record] {
        for (auto *server : manager_.servers()) {
            if (server->property("phase6PerformanceTimeline").toBool()) continue;
            server->setProperty("phase6PerformanceTimeline", true);
            connect(server, &ServerProcess::stateChanged, this, [record, server] { record(server, server->status()); });
            connect(&server->companion(), &CompanionConnection::playerEvent, this, [record, server](const QJsonObject &event) {
                const auto kind = event.value("event").toString();
                if (kind == "join" || kind == "quit") record(server, kind + " · " + event.value("name").toString());
            });
        }
    };
    connect(&manager_, &ServerManager::changed, this, attach);
    attach();
    connect(&monitor_, &MonitoringService::advisory, this, [this, record](const QString &message) {
        for (auto *server : manager_.servers())
            if (message.startsWith(server->definition().name + " · ")) {
                record(server, message);
                break;
            }
    });
    renderTimer_.setSingleShot(true);
    renderTimer_.setInterval(250);
    connect(&renderTimer_, &QTimer::timeout, this, [this] { if (isVisible()) refresh(); });
    const auto schedule = [this] {
        if (isVisible() && !displayPaused_ && !renderTimer_.isActive()) renderTimer_.start();
    };
    connect(&monitor_, &MonitoringService::sampled, this, schedule);
    connect(&monitor_, &MonitoringService::gameplaySampled, this, [this, schedule](const QString &id) {
        if (manager_.active() && manager_.active()->definition().id == id) schedule();
    });
}

void ServerPerformance::setAppearance(const Theme &theme, bool animated)
{
    tps_->setAppearance(theme, animated);
    mspt_->setAppearance(theme, animated);
    beforeGraph_->setAppearance(theme, animated);
    afterGraph_->setAppearance(theme, animated);
}

void ServerPerformance::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshTimeline();
    refresh();
}

void ServerPerformance::recordMaintenance(const QString &server, const QString &message)
{
    auto &events = liveEvents_[server];
    events.prepend(QDateTime::currentDateTime().toString("HH:mm:ss") + " · " + message);
    if (events.size() > 80) events.removeLast();
    if (isVisible() && manager_.active() && manager_.active()->definition().id == server) refreshTimeline();
}

void ServerPerformance::refreshTimeline()
{
    timeline_->clear();
    if (const auto *server = manager_.active()) {
        timeline_->addItems(liveEvents_.value(server->definition().id));
        for (const auto &value : content::Transaction::history(server->definition().directory)) {
            const auto item = value.toObject();
            timeline_->addItem(QDateTime::fromMSecsSinceEpoch(item.value("time").toInteger()).toString("yyyy-MM-dd HH:mm")
                + " · " + item.value("description").toString() + " · " + item.value("state").toString());
        }
    }
}

void ServerPerformance::refresh()
{
    if (displayPaused_) return;
    auto *server = manager_.active();
    const auto *data = server ? monitor_.data(server->definition().id) : nullptr;
    static const std::deque<ResourceSample> empty;
    const auto &history = data ? data->gameplayHistory : empty;
    const auto now = monitor_.now();
    const auto seconds = range_->currentData().toInt();
    const auto chosen = static_cast<PerformanceGraph::Metric>(metric_->currentIndex());
    const auto gameplay = chosen >= PerformanceGraph::Metric::Tps;
    const auto &preferences = monitor_.preferences();
    tps_->setSamples(gameplay ? history : (data ? data->history : empty), now, seconds, gameplay ? 5000 : preferences.interval,
                     chosen, preferences.coreCpu, preferences.privateMemory);
    mspt_->setSamples(history, now, seconds, 5000, PerformanceGraph::Metric::Mspt, false, false);
    QList<qint64> markers;
    if (data) {
        markers.reserve(int(data->incidents.size()));
        for (const auto &inc : data->incidents)
            markers.append(inc.monotonicMs);
    }
    tps_->setLagMarkers(markers);
    mspt_->setLagMarkers(markers);
    if (!server) { summary_->setText(tr("Select a managed server.")); return; }
    const auto *latest = history.empty() ? nullptr : &history.back();
    const bool fresh = latest && latest->gameplay && latest->session == server->session()
        && server->companion().supports("telemetry") && now - latest->monotonicMs < 16000;
    const auto stats = fresh ? *latest->gameplay : GameplayCounters{};
    const auto *os = data && server->running() && data->session == server->session() ? data->latest() : nullptr;
    QList<double> sampled;
    for (auto it = history.rbegin(); it != history.rend() && now - it->monotonicMs <= seconds * 1000LL; ++it)
        if (it->gameplay && it->gameplay->mspt) sampled.append(*it->gameplay->mspt);
    std::ranges::sort(sampled);
    summary_->setText(tr("%1 · %2 · %3\nGameplay  TPS %4 · average %5 · session low %6   |   MSPT %7 ms · average %8 · session peak %9"
        "\nSampled MSPT p95 %10 · p99 %11   |   Tick usage %12 · budget %13 · Players %14 · Ping %15 ms"
        "\nProcess tree  CPU %16 · RAM %17 · processes %18 · read %19 · write %20")
        .arg(server->definition().name, server->companion().status(), latest ? latest->time.toLocalTime().toString("HH:mm:ss") : tr("Awaiting telemetry"))
        .arg(number(reading(stats.tps)), number(reading(stats.averageTps)), number(reading(fresh ? data->lowestTps : std::nullopt)),
             number(reading(stats.mspt)), number(reading(stats.averageMspt)), number(reading(fresh ? data->peakMspt : std::nullopt)))
        .arg(sampled.size() >= 20 ? QString::number(percentile(sampled, .95), 'f', 2) : tr("N/A"),
             sampled.size() >= 100 ? QString::number(percentile(sampled, .99), 'f', 2) : tr("N/A"),
             formatPercent(stats.tickUsage), formatPercent(stats.mspt ? std::optional(*stats.mspt * 2) : std::nullopt),
             number(reading(stats.players), 0), number(reading(stats.ping), 0))
        .arg(formatPercent(os ? os->cpu : std::nullopt), formatBytes(os ? os->process.workingSet : std::nullopt),
             os && os->process.processCount ? QString::number(*os->process.processCount) : tr("N/A"),
             formatRate(os ? os->readRate : std::nullopt), formatRate(os ? os->writeRate : std::nullopt)));
}

void ServerPerformance::capture(bool baseline)
{
    auto *server = manager_.active();
    const auto *data = server ? monitor_.data(server->definition().id) : nullptr;
    if (!data || data->gameplayHistory.empty() || !server->companion().supports("telemetry")) {
        comparison_->setText(tr("Start a paired server and collect gameplay samples."));
        return;
    }
    Capture result;
    result.serverId = server->definition().id;
    result.conditions = workload_->text().trimmed();
    const auto seconds = range_->currentData().toInt();
    const auto now = monitor_.now();
    const auto session = server->session();
    QList<double> tick;
    double tpsSum = 0, playerSum = 0, pingSum = 0, cpuSum = 0, ramSum = 0, readSum = 0, writeSum = 0;
    int tpsCount = 0, playerCount = 0, pingCount = 0, cpuCount = 0, ramCount = 0, reads = 0, writes = 0;
    for (const auto &sample : data->gameplayHistory) {
        if (sample.session != session || now - sample.monotonicMs > seconds * 1000LL || !sample.gameplay) continue;
        result.gameplay.push_back(sample);
        const auto &game = *sample.gameplay;
        if (game.tps) { tpsSum += *game.tps; ++tpsCount; }
        if (game.mspt) tick.append(*game.mspt);
        if (game.players) { playerSum += *game.players; ++playerCount; }
        if (game.ping) { pingSum += *game.ping; ++pingCount; }
    }
    if (tick.size() < 2) { comparison_->setText(tr("Collect at least two valid samples in this session.")); return; }
    const auto first = result.gameplay.front().monotonicMs, last = result.gameplay.back().monotonicMs;
    for (const auto &sample : data->history) {
        if (sample.session != session || sample.monotonicMs < first || sample.monotonicMs > last) continue;
        if (sample.cpu) { cpuSum += *sample.cpu; ++cpuCount; }
        if (sample.process.workingSet) { ramSum += *sample.process.workingSet; ++ramCount; }
        if (sample.readRate) { readSum += *sample.readRate; ++reads; }
        if (sample.writeRate) { writeSum += *sample.writeRate; ++writes; }
    }
    const auto average = [](double sum, int count) { return count ? QJsonValue(sum / count) : QJsonValue(); };
    double tickSum = 0;
    for (double value : tick) tickSum += value;
    std::ranges::sort(tick);
    result.summary = {{"tps", average(tpsSum, tpsCount)}, {"mspt", average(tickSum, tick.size())},
        {"peakMspt", tick.back()}, {"p95Mspt", tick.size() >= 20 ? QJsonValue(percentile(tick, .95)) : QJsonValue()},
        {"players", average(playerSum, playerCount)}, {"ping", average(pingSum, pingCount)}, {"cpu", average(cpuSum, cpuCount)},
        {"workingSetBytes", average(ramSum, ramCount)}, {"readBytesPerSecond", average(readSum, reads)},
        {"writeBytesPerSecond", average(writeSum, writes)}, {"samples", int(tick.size())}, {"durationMs", last - first}};
    const auto &def = server->definition();
    const auto settings = readServerProperties(def.directory);
    const auto worldName = settings.value("level-name");
    const auto world = content::worldPacks(def.directory, worldName);
    result.context = {{"server", def.name}, {"session", qint64(session)}, {"endstone", def.endstone}, {"bedrock", def.minecraft},
        {"world", worldName}, {"logicalProcessors", int(monitor_.host().processors)}, {"viewDistance", settings.value("view-distance")},
        {"tickDistance", settings.value("tick-distance")}, {"behaviorPacks", world.behavior}, {"resourcePacks", world.resources},
        {"plugins", server->companion().plugins()}, {"workload", result.conditions}};
    if (baseline) {
        baseline_ = std::move(result);
        after_.reset();
        beforeGraph_->hide();
        afterGraph_->hide();
        comparison_->setText(tr("Baseline captured. Collect a comparable window after making the content change."));
        return;
    }
    if (!baseline_ || baseline_->serverId != result.serverId) {
        comparison_->setText(tr("Capture a baseline on this server first."));
        return;
    }
    after_ = std::move(result);
    for (const auto &[graph, capture] : {std::pair{beforeGraph_, &*baseline_}, {afterGraph_, &*after_}}) {
        graph->show();
        graph->setSamples(capture->gameplay, capture->gameplay.back().monotonicMs,
            seconds, 5000, PerformanceGraph::Metric::Mspt, false, false, true);
    }
    QStringList changes;
    for (const auto &metric : {"tps", "mspt", "peakMspt", "p95Mspt", "cpu", "players", "workingSetBytes", "durationMs"}) {
        const auto original = baseline_->summary.value(metric), updated = after_->summary.value(metric);
        auto line = tr("%1  %2 → %3").arg(metric, number(original), number(updated));
        if (original.isDouble() && updated.isDouble()) {
            const double delta = updated.toDouble() - original.toDouble();
            line += tr("  Δ %1").arg(QString::number(delta, 'f', 2));
            if (original.toDouble() != 0) line += QStringLiteral(" (%1%)").arg(delta / original.toDouble() * 100, 0, 'f', 1);
        }
        changes.append(line);
    }
    for (const auto &condition : {"world", "bedrock", "viewDistance", "tickDistance", "workload", "logicalProcessors"})
        if (baseline_->context.value(condition) != after_->context.value(condition))
            changes.append(tr("Changed condition: %1").arg(condition));
    if (baseline_->summary.value("players") != after_->summary.value("players"))
        changes.append(tr("Average player count differs."));
    changes.append(tr("This comparison measures the whole server under the recorded conditions."));
    comparison_->setText(changes.join('\n'));
}

void ServerPerformance::exportReport()
{
    if (!baseline_ || !after_) { comparison_->setText(tr("Capture both measurement windows first.")); return; }
    const auto path = QFileDialog::getSaveFileName(this, tr("Export performance comparison"), "performance.json",
                                                  tr("JSON (*.json);;CSV (*.csv)"));
    if (path.isEmpty()) return;
    QByteArray bytes;
    if (path.endsWith(".csv", Qt::CaseInsensitive)) {
        bytes = "metric,before,after\n";
        for (const auto &key : baseline_->summary.keys())
            bytes += key.toUtf8() + ',' + number(baseline_->summary.value(key)).toUtf8() + ','
                + number(after_->summary.value(key)).toUtf8() + '\n';
    } else {
        const auto report = [](const Capture &value) {
            QJsonArray points;
            for (const auto &sample : value.gameplay)
                points.append(QJsonObject{{"time", sample.time.toString(Qt::ISODateWithMs)},
                    {"tps", reading(sample.gameplay->tps)}, {"mspt", reading(sample.gameplay->mspt)},
                    {"players", reading(sample.gameplay->players)}});
            return QJsonObject{{"context", value.context}, {"summary", value.summary}, {"samples", points}};
        };
        bytes = QJsonDocument(QJsonObject{{"baseline", report(*baseline_)}, {"after", report(*after_)}}).toJson();
    }
    if (!content::saveBytes(path, bytes)) comparison_->setText(tr("Could not write the report."));
}
