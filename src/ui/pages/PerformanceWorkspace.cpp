#include "ui/pages/PerformanceWorkspace.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerManager.hpp"
#include "services/OptimizerIntegration.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/OptimizationPage.hpp"
#include "ui/pages/ServerPerformance.hpp"

#include <QLabel>
#include <QScrollArea>
#include <QStackedWidget>
#include <QThread>
#include <QVBoxLayout>

PerformanceWorkspace::PerformanceWorkspace(ServerManager &manager, MonitoringService &monitor, QWidget *parent)
    : QWidget(parent), manager_(manager), monitor_(monitor)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 16);
    layout->setSpacing(10);

    header_ = new PageHeader(tr("Performance"),
        tr("Inspect server telemetry, Optimizer profiles, multicore usage and performance benchmarks."));
    layout->addWidget(header_);

    tabs_ = new SectionTabs;
    tabs_->setObjectName("performanceSectionTabs");
    tabs_->addTab("overview", tr("Overview"), "dashboard", tr("Live server summary and Optimizer status"));
    tabs_->addTab("metrics", tr("Live Metrics"), "performance", tr("Detailed CPU, RAM, TPS and MSPT charts"));
    tabs_->addTab("multicore", tr("Multicore"), "cpu", tr("Host thread capacity and multicore usage"));
    tabs_->addTab("optimization", tr("Optimization"), "optimization", tr("Endstone Optimizer advisor, profiles and pack tools"));
    tabs_->addTab("benchmarks", tr("Benchmarks"), "search", tr("Saved Optimizer reports and comparison workflows"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    stack_ = new QStackedWidget;
    stack_->setObjectName("performanceWorkspaceStack");
    layout->addWidget(stack_, 1);

    overview_ = buildOverview();
    multicore_ = buildMulticore();
    benchmarks_ = buildBenchmarks();
    stack_->addWidget(overview_);
    stack_->addWidget(multicore_);
    stack_->addWidget(benchmarks_);

    connect(&manager_, &ServerManager::activeChanged, this, &PerformanceWorkspace::refreshOverview);
    connect(&manager_, &ServerManager::activityChanged, this, &PerformanceWorkspace::refreshOverview);
    connect(&monitor_, &MonitoringService::sampled, this, [this] {
        if (isVisible() && (stack_->currentWidget() == overview_ || stack_->currentWidget() == multicore_))
            refreshOverview();
    });

    tabs_->setCurrentId("metrics", false);
    switchTab("metrics");
}

QWidget *PerformanceWorkspace::buildOverview()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    auto *page = new QWidget;
    page->setObjectName("pageRoot");
    page->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 6, 2, 12);
    layout->setSpacing(10);

    telemetryNotice_ = new InlineNotice(NoticeTone::Info);
    telemetryNotice_->hide();
    layout->addWidget(telemetryNotice_);

    overviewCard_ = new ContentCard(tr("Current telemetry summary"), tr("Latest observed process and gameplay readings."));
    overviewMetrics_ = label(tr("No samples recorded yet."), "caption");
    overviewMetrics_->setWordWrap(true);
    static_cast<QVBoxLayout *>(overviewCard_->layout())->insertWidget(2, overviewMetrics_);
    auto *openLive = new ActionButton(tr("Open Live Metrics"), "performance", true);
    connect(openLive, &QPushButton::clicked, this, [this] { openSection("metrics"); });
    overviewCard_->addAction(openLive);
    layout->addWidget(overviewCard_);

    optimizerCard_ = new ContentCard(tr("Optimizer & world tools"), tr("Optional Endstone Optimizer integration summary."));
    overviewOptimizer_ = label({}, "caption");
    overviewOptimizer_->setWordWrap(true);
    static_cast<QVBoxLayout *>(optimizerCard_->layout())->insertWidget(2, overviewOptimizer_);
    auto *openOpt = new ActionButton(tr("Open Optimization Tools"), "optimization");
    connect(openOpt, &QPushButton::clicked, this, [this] { openSection("optimization"); });
    optimizerCard_->addAction(openOpt);
    layout->addWidget(optimizerCard_);
    layout->addStretch();

    scroll->setWidget(page);
    return scroll;
}

QWidget *PerformanceWorkspace::buildMulticore()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 6, 2, 12);
    layout->setSpacing(10);

    auto *card = new ContentCard(tr("Host & Server Concurrency"),
        tr("Real hardware thread capacity paired with the active server's measured CPU utilization."));
    multicoreSummary_ = label({}, "caption");
    multicoreSummary_->setWordWrap(true);
    static_cast<QVBoxLayout *>(card->layout())->insertWidget(2, multicoreSummary_);
    auto *note = new InlineNotice(NoticeTone::Info);
    note->setNotice(NoticeTone::Info, tr("Phase 6 expansion planned"),
        tr("Per-core affinity graphs, worker scheduling telemetry and hardware profile recommendations expand in v1.2.0 Phase 6."));
    card->setMetadata(tr("Detected logical threads: %1").arg(QThread::idealThreadCount()));
    layout->addWidget(card);
    layout->addWidget(note);
    layout->addStretch();
    return page;
}

QWidget *PerformanceWorkspace::buildBenchmarks()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 6, 2, 12);
    layout->setSpacing(10);

    auto *card = new ContentCard(tr("Advisor & Benchmark Reports"),
        tr("Compare saved Optimizer reports and prepare worlds with verified settings."));
    benchmarkSummary_ = label(tr("Use Optimization -> Compare two saved reports to inspect before/after Advisor runs."), "caption");
    benchmarkSummary_->setWordWrap(true);
    static_cast<QVBoxLayout *>(card->layout())->insertWidget(2, benchmarkSummary_);
    auto *openOpt = new ActionButton(tr("Open Optimization Center"), "optimization", true);
    connect(openOpt, &QPushButton::clicked, this, [this] { openSection("optimization"); });
    card->addAction(openOpt);
    layout->addWidget(card);
    layout->addStretch();
    return page;
}

void PerformanceWorkspace::ensureSection(const QString &id)
{
    if (id == "metrics" && !liveMetrics_) {
        liveMetrics_ = new ServerPerformance(manager_, monitor_);
        liveMetrics_->setAppearance(theme_, animated_);
        liveMetrics_->openOptimization = [this] { openSection("optimization"); };
        stack_->addWidget(liveMetrics_);
    } else if (id == "optimization" && !optimization_) {
        optimization_ = new OptimizationPage(manager_, monitor_);
        stack_->addWidget(optimization_);
    }
}

void PerformanceWorkspace::switchTab(const QString &id)
{
    ensureSection(id);
    if (id == "metrics" && liveMetrics_)
        stack_->setCurrentWidget(liveMetrics_);
    else if (id == "optimization" && optimization_)
        stack_->setCurrentWidget(optimization_);
    else if (id == "multicore")
        stack_->setCurrentWidget(multicore_);
    else if (id == "benchmarks")
        stack_->setCurrentWidget(benchmarks_);
    else
        stack_->setCurrentWidget(overview_);
    refreshOverview();
}

void PerformanceWorkspace::openSection(const QString &section)
{
    tabs_->setCurrentId(section, false);
    switchTab(section);
}

QString PerformanceWorkspace::currentSection() const
{
    return tabs_->currentId();
}

void PerformanceWorkspace::recordMaintenance(const QString &id, const QString &text)
{
    if (liveMetrics_)
        liveMetrics_->recordMaintenance(id, text);
}

void PerformanceWorkspace::refreshOverview()
{
    auto *server = manager_.active();
    if (!server) {
        header_->setContextBadge(tr("No server selected"), NoticeTone::Muted);
        overviewMetrics_->setText(tr("Select a server to view CPU, RAM, TPS and MSPT measurements."));
        overviewOptimizer_->setText(tr("Optimizer status is shown once a server is selected."));
        multicoreSummary_->setText(tr("Host logical threads: %1 · Select a server for active CPU load.").arg(QThread::idealThreadCount()));
        telemetryNotice_->hide();
        return;
    }

    const auto &def = server->definition();
    const bool online = server->state() == ServerProcess::State::Online;
    header_->setContextBadge(def.name, online ? NoticeTone::Accent : NoticeTone::Muted);
    overviewOptimizer_->setText(optimizerSummary(*server));

    const auto *samples = monitor_.data(def.id);
    const auto *latest = samples ? samples->latest() : nullptr;
    const auto *gameplay = samples && !samples->gameplayHistory.empty() && samples->gameplayHistory.back().gameplay
        ? samples->gameplayHistory.back().gameplay.get() : nullptr;

    QStringList parts;
    if (latest) {
        if (latest->cpu) parts << tr("CPU %1%").arg(*latest->cpu, 0, 'f', 1);
        if (latest->process.workingSet) parts << tr("RAM %1").arg(formatBytes(latest->process.workingSet));
    }
    if (gameplay) {
        if (gameplay->tps) parts << tr("TPS %1").arg(*gameplay->tps, 0, 'f', 2);
        if (gameplay->mspt) parts << tr("MSPT %1 ms").arg(*gameplay->mspt, 0, 'f', 2);
        if (gameplay->players) parts << tr("Players %1").arg(*gameplay->players, 0, 'f', 0);
    }
    overviewMetrics_->setText(parts.isEmpty() ? tr("No live samples available for this server right now.") : parts.join(QStringLiteral(" · ")));

    const QString cpuText = latest && latest->cpu ? tr("%1% total host CPU").arg(*latest->cpu, 0, 'f', 1)
                                                  : tr("waiting for process sample");
    multicoreSummary_->setText(tr("Detected %1 logical host threads · Current server utilization: %2.")
        .arg(QThread::idealThreadCount()).arg(cpuText));

    if (!online) {
        telemetryNotice_->setNotice(NoticeTone::Muted, tr("Server is offline"),
            tr("Start %1 to begin sampling CPU, memory and gameplay TPS/MSPT.").arg(def.name));
        telemetryNotice_->show();
    } else if (!gameplay || (!gameplay->tps && !gameplay->mspt)) {
        telemetryNotice_->setNotice(NoticeTone::Warning, tr("Gameplay TPS/MSPT telemetry unavailable"),
            tr("Process metrics are running, but companion gameplay telemetry is inactive on this server. Open Companion settings or verify loader companion status."));
        telemetryNotice_->show();
    } else {
        telemetryNotice_->hide();
    }
}

bool PerformanceWorkspace::applying() const
{
    return optimization_ && optimization_->applying();
}

void PerformanceWorkspace::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme);
    if (tabs_) tabs_->setAppearance(theme);
    if (telemetryNotice_) telemetryNotice_->setAppearance(theme, animated);
    if (overviewCard_) overviewCard_->setAppearance(theme);
    if (optimizerCard_) optimizerCard_->setAppearance(theme);
    if (liveMetrics_) liveMetrics_->setAppearance(theme, animated);
}

void PerformanceWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshOverview();
}

void PerformanceWorkspace::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
}
