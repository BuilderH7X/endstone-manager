#include "ui/pages/PerformanceWorkspace.hpp"
#include "content/Configuration.hpp"
#include "monitoring/LagIncidents.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerManager.hpp"
#include "services/OptimizerIntegration.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/PerformanceGraph.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/OptimizationPage.hpp"
#include "ui/pages/ServerPerformance.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>

class CoreUtilizationGrid final : public QWidget {
public:
    explicit CoreUtilizationGrid(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(136);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setData(const platform::HostTopology &topology,
                 const platform::CoreUtilizationSample &sample,
                 const Theme &theme)
    {
        topology_ = topology;
        sample_ = sample;
        theme_ = theme;
        updateHeightForWidth();
        update();
    }

    void setAppearance(const Theme &theme)
    {
        theme_ = theme;
        update();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        updateHeightForWidth();
    }

    int columnCountForWidth(int count, int availW) const
    {
        if (count <= 4)
            return qMax(1, count);
        if (count <= 8 && availW >= count * 136)
            return count;
        if (count % 4 == 0)
            return 4;
        if (count % 3 == 0)
            return 3;
        return qMin(4, count);
    }

    void updateHeightForWidth()
    {
        const int count = qMax(1, sample_.perCorePercent.isEmpty()
            ? int(qMax(1U, topology_.logicalProcessors)) : int(sample_.perCorePercent.size()));
        const int cols = columnCountForWidth(count, width() > 0 ? width() : 640);
        const int rows = (count + cols - 1) / cols;
        setMinimumHeight(qMax(54, rows * 44 + (rows - 1) * 8 + 4));
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int count = sample_.perCorePercent.isEmpty()
            ? int(topology_.logicalProcessors) : int(sample_.perCorePercent.size());
        if (count <= 0) {
            p.setPen(theme_.muted);
            p.drawText(rect(), Qt::AlignCenter, tr("Topology unavailable."));
            return;
        }
        const int cols = columnCountForWidth(count, width());
        const int rows = (count + cols - 1) / cols;
        const qreal gap = 8.0;
        const qreal cellW = (width() - gap * (cols - 1)) / cols;
        const qreal cellH = qMin<qreal>(40.0, (height() - gap * qMax(0, rows - 1) - 4.0) / qMax(1, rows));
        const QFont baseFont = font();
        QFont small = baseFont;
        small.setPointSizeF(qMax(8.0, baseFont.pointSizeF() - 1.0));
        p.setFont(small);

        for (int i = 0; i < count; ++i) {
            const int r = i / cols;
            const int c = i % cols;
            const QRectF box(c * (cellW + gap), r * (cellH + gap), cellW, cellH);
            p.setBrush(theme_.inset);
            p.setPen(theme_.border);
            p.drawRoundedRect(box, 6, 6);

            const bool hasVal = i < sample_.perCorePercent.size();
            const double pct = hasVal ? qBound(0.0, sample_.perCorePercent.at(i), 100.0) : 0.0;
            const bool pinned = sample_.currentAffinityCores.contains(i);

            const QRectF barBg(box.left() + 8, box.bottom() - 10, box.width() - 16, 5);
            p.setPen(Qt::NoPen);
            p.setBrush(theme_.border);
            p.drawRoundedRect(barBg, 2.5, 2.5);
            if (hasVal && pct > 0.0) {
                QColor fill = pct >= 85.0 ? theme_.error : (pct >= 60.0 ? theme_.warning : theme_.accent);
                p.setBrush(fill);
                p.drawRoundedRect(QRectF(barBg.left(), barBg.top(), barBg.width() * (pct / 100.0), barBg.height()), 2.5, 2.5);
            }

            const int numa = (i < topology_.cores.size()) ? topology_.cores.at(i).numaNode : 0;
            const QString leftTxt = pinned ? QStringLiteral("L%1 · N%2 ★").arg(i).arg(numa)
                                           : QStringLiteral("L%1 · N%2").arg(i).arg(numa);
            const QString rightTxt = hasVal ? QStringLiteral("%1%").arg(pct, 0, 'f', 0) : QStringLiteral("…");
            p.setPen(theme_.text);
            p.drawText(QRectF(box.left() + 8, box.top() + 4, box.width() - 16, 18), Qt::AlignLeft | Qt::AlignVCenter, leftTxt);
            p.setPen(hasVal ? theme_.text : theme_.muted);
            p.drawText(QRectF(box.left() + 8, box.top() + 4, box.width() - 16, 18), Qt::AlignRight | Qt::AlignVCenter, rightTxt);
        }
    }

private:
    platform::HostTopology topology_;
    platform::CoreUtilizationSample sample_;
    Theme theme_ = Theme::make(false);
};

namespace {
QScrollArea *scrollHost(QWidget *&pageOut, QVBoxLayout *&layoutOut)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    pageOut = new QWidget;
    pageOut->setObjectName("pageRoot");
    pageOut->setAttribute(Qt::WA_StyledBackground);
    layoutOut = new QVBoxLayout(pageOut);
    layoutOut->setContentsMargins(2, 6, 6, 12);
    layoutOut->setSpacing(12);
    scroll->setWidget(pageOut);
    return scroll;
}
} // namespace

PerformanceWorkspace::PerformanceWorkspace(ServerManager &manager, MonitoringService &monitor, QWidget *parent)
    : QWidget(parent), manager_(manager), monitor_(monitor)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);

    topology_ = platform::queryHostTopology();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 16);
    layout->setSpacing(10);

    header_ = new PageHeader(tr("Performance"),
        tr("Inspect server TPS/MSPT telemetry, multicore host vs. server CPU, Optimizer reports and reproducible benchmarks."));
    layout->addWidget(header_);

    tabs_ = new SectionTabs;
    tabs_->setObjectName("performanceSectionTabs");
    tabs_->addTab("overview", tr("Overview"), "dashboard", tr("Live health, Manager vs. Server resources, stages and lag incidents"));
    tabs_->addTab("metrics", tr("Live Metrics"), "performance", tr("Detailed CPU, RAM, TPS, MSPT zoom charts and CSV export"));
    tabs_->addTab("multicore", tr("Multicore"), "cpu", tr("Host per-core load, server thread process CPU and affinity controls"));
    tabs_->addTab("optimization", tr("Optimization"), "optimization", tr("Endstone Optimizer advisor, profiles and world preparation"));
    tabs_->addTab("benchmarks", tr("Benchmarks"), "search", tr("Compare baseline and candidate runs on a test server"));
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

    multicoreTimer_.setInterval(1000);
    connect(&multicoreTimer_, &QTimer::timeout, this, &PerformanceWorkspace::refreshMulticore);

    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        refreshOverview();
        if (isVisible() && stack_->currentWidget() == multicore_)
            refreshMulticore();
    });
    connect(&manager_, &ServerManager::activityChanged, this, &PerformanceWorkspace::refreshOverview);
    connect(&monitor_, &MonitoringService::sampled, this, [this] {
        if (!isVisible()) return;
        if (stack_->currentWidget() == overview_)
            refreshOverview();
        else if (stack_->currentWidget() == multicore_)
            refreshMulticore();
    });

    // Preserve Phase 1-5 smoke contract: metrics stays initial section inside Performance.
    tabs_->setCurrentId("metrics", false);
    switchTab("metrics");
}

QWidget *PerformanceWorkspace::buildOverview()
{
    QWidget *page = nullptr;
    QVBoxLayout *layout = nullptr;
    auto *scroll = scrollHost(page, layout);

    healthNotice_ = new InlineNotice(NoticeTone::Muted);
    healthNotice_->setObjectName("performanceHealthNotice");
    layout->addWidget(healthNotice_);

    telemetryNotice_ = new InlineNotice(NoticeTone::Info);
    telemetryNotice_->hide();
    layout->addWidget(telemetryNotice_);

    // Compact 6-card KPI Strip prioritized for instant readability
    auto *tilesGrid = new QGridLayout;
    tilesGrid->setHorizontalSpacing(8);
    tilesGrid->setVerticalSpacing(8);
    tileTps_ = new CompactMetricTile(tr("Server TPS"), QStringLiteral("—"), tr("Target 20.00 TPS"));
    tileMspt_ = new CompactMetricTile(tr("MSPT & Tick Budget"), QStringLiteral("—"), tr("50.0 ms tick budget"));
    tileCpu_ = new CompactMetricTile(tr("Server CPU (vs. Manager)"), QStringLiteral("—"), tr("Process tree vs. Manager GUI"));
    tileRam_ = new CompactMetricTile(tr("Server RAM (Working Set)"), QStringLiteral("—"), tr("Working set vs. Manager RAM"));
    tilePlayers_ = new CompactMetricTile(tr("Online Players"), QStringLiteral("—"), tr("Event-driven count"));
    tileUptimePing_ = new CompactMetricTile(tr("Uptime & Ping"), QStringLiteral("—"), tr("Session uptime / player ping"));
    tileStorage_ = new CompactMetricTile(tr("World & Server Storage"), QStringLiteral("—"), tr("Scanned directory footprint"));
    tilesGrid->addWidget(tileTps_, 0, 0);
    tilesGrid->addWidget(tileMspt_, 0, 1);
    tilesGrid->addWidget(tileCpu_, 0, 2);
    tilesGrid->addWidget(tileRam_, 0, 3);
    tilesGrid->addWidget(tilePlayers_, 0, 4);
    tilesGrid->addWidget(tileUptimePing_, 0, 5);
    layout->addLayout(tilesGrid);

    // Primary Historical Graph inside Overview (no lag spike smoothing)
    auto *graphCard = new ContentCard(tr("Live & Historical Graph"),
        tr("Plots genuine telemetry samples without hiding lag spikes."));
    graphCard->setObjectName(QStringLiteral("performanceOverviewGraphCard"));
    auto *graphControls = new QHBoxLayout;
    graphControls->setSpacing(8);
    overviewMetric_ = new QComboBox;
    overviewMetric_->setObjectName(QStringLiteral("perfOverviewMetricCombo"));
    overviewMetric_->addItem(tr("TPS"), int(PerformanceGraph::Metric::Tps));
    overviewMetric_->addItem(tr("MSPT"), int(PerformanceGraph::Metric::Mspt));
    overviewMetric_->addItem(tr("CPU + RAM"), int(PerformanceGraph::Metric::Combined));
    overviewMetric_->addItem(tr("Online players"), int(PerformanceGraph::Metric::Players));
    overviewRange_ = new QComboBox;
    overviewRange_->setObjectName(QStringLiteral("perfOverviewRangeCombo"));
    overviewRange_->addItem(tr("Live (60s)"), 60);
    overviewRange_->addItem(tr("5 min"), 300);
    overviewRange_->addItem(tr("15 min"), 900);
    overviewRange_->addItem(tr("1 hour"), 3600);
    overviewRange_->addItem(tr("6 hours"), 21600);
    overviewRange_->addItem(tr("24 hours"), 86400);
    graphControls->addWidget(overviewMetric_);
    graphControls->addWidget(overviewRange_);
    overviewGraphHint_ = label(tr("Hover graph for exact timestamps & peaks."), "caption");
    graphControls->addWidget(overviewGraphHint_, 1);
    auto *openLiveTop = new ActionButton(tr("Full Live Metrics"), "performance", true);
    connect(openLiveTop, &QPushButton::clicked, this, [this] { openSection("metrics"); });
    graphControls->addWidget(openLiveTop);
    static_cast<QVBoxLayout *>(graphCard->layout())->insertLayout(2, graphControls);
    overviewGraph_ = new PerformanceGraph;
    overviewGraph_->setObjectName(QStringLiteral("perfOverviewGraph"));
    overviewGraph_->setMinimumHeight(210);
    static_cast<QVBoxLayout *>(graphCard->layout())->insertWidget(3, overviewGraph_);
    connect(overviewMetric_, &QComboBox::currentIndexChanged, this, [this] { refreshOverview(); });
    connect(overviewRange_, &QComboBox::currentIndexChanged, this, [this] { refreshOverview(); });
    layout->addWidget(graphCard);

    // Collapsible Advanced Diagnostics (keeps primary view uncluttered)
    advancedDiagnostics_ = new ExpandableSection(tr("Advanced Diagnostics (process details, peaks, stages & lag incidents)"), false, page);
    advancedDiagnostics_->setObjectName(QStringLiteral("performanceAdvancedDiagnostics"));
    auto *advLayout = advancedDiagnostics_->bodyLayout();
    advLayout->addWidget(tileStorage_);

    auto *cardsRow = new QHBoxLayout;
    cardsRow->setSpacing(10);
    overviewCard_ = new ContentCard(tr("Current telemetry summary"), tr("Latest observed process and gameplay readings."));
    overviewMetrics_ = label(tr("No samples recorded yet."), "caption");
    overviewMetrics_->setWordWrap(true);
    static_cast<QVBoxLayout *>(overviewCard_->layout())->insertWidget(2, overviewMetrics_);
    auto *openLive = new ActionButton(tr("Open Live Metrics"), "performance", true);
    connect(openLive, &QPushButton::clicked, this, [this] { openSection("metrics"); });
    overviewCard_->addAction(openLive);
    cardsRow->addWidget(overviewCard_, 1);

    optimizerCard_ = new ContentCard(tr("Optimizer & world tools"), tr("Optional Endstone Optimizer integration summary."));
    overviewOptimizer_ = label({}, "caption");
    overviewOptimizer_->setWordWrap(true);
    static_cast<QVBoxLayout *>(optimizerCard_->layout())->insertWidget(2, overviewOptimizer_);
    auto *openOpt = new ActionButton(tr("Open Optimization Tools"), "optimization");
    connect(openOpt, &QPushButton::clicked, this, [this] { openSection("optimization"); });
    optimizerCard_->addAction(openOpt);
    cardsRow->addWidget(optimizerCard_, 1);
    advLayout->addLayout(cardsRow);

    // Engine Stage Instrumentation Table
    stagesCard_ = new ContentCard(tr("Engine stage instrumentation & telemetry boundaries"),
        tr("Distinguishes genuine companion/OS measurements from internal BDS engine stages unavailable live."));
    stagesTable_ = new QTableWidget(0, 4);
    stagesTable_->setObjectName("performanceStagesTable");
    stagesTable_->setHorizontalHeaderLabels({tr("Stage"), tr("Status"), tr("Source"), tr("Detail")});
    stagesTable_->verticalHeader()->setVisible(false);
    stagesTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    stagesTable_->setWordWrap(true);
    stagesTable_->setMinimumHeight(180);
    stagesTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    stagesTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    stagesTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    stagesTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    static_cast<QVBoxLayout *>(stagesCard_->layout())->insertWidget(2, stagesTable_);
    advLayout->addWidget(stagesCard_);

    // Recent Lag Incidents Table
    incidentsCard_ = new ContentCard(tr("Recent lag & pressure incidents (bounded 200 per server)"),
        tr("Captures sustained TPS drops, MSPT > 40 ms spikes, CPU saturation, memory pressure and high ping with correlated metrics."));
    incidentsTable_ = new QTableWidget(0, 5);
    incidentsTable_->setObjectName("performanceIncidentsTable");
    incidentsTable_->setHorizontalHeaderLabels({tr("Time"), tr("Severity"), tr("Category"), tr("Snapshot"), tr("Correlated Events & Suggestion")});
    incidentsTable_->verticalHeader()->setVisible(false);
    incidentsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    incidentsTable_->setWordWrap(true);
    incidentsTable_->setMinimumHeight(165);
    incidentsTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    incidentsTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    incidentsTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    incidentsTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    incidentsTable_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    static_cast<QVBoxLayout *>(incidentsCard_->layout())->insertWidget(2, incidentsTable_);
    advLayout->addWidget(incidentsCard_);

    layout->addWidget(advancedDiagnostics_);
    layout->addStretch();
    return scroll;
}

QWidget *PerformanceWorkspace::buildMulticore()
{
    QWidget *page = nullptr;
    QVBoxLayout *layout = nullptr;
    auto *scroll = scrollHost(page, layout);

    multicoreScopeNotice_ = new InlineNotice(NoticeTone::Info);
    multicoreScopeNotice_->setNotice(NoticeTone::Info,
        tr("Host vs. server CPU"),
        tr("Bars show total OS load across all apps; compare with Server Process CPU for BDS gameplay usage."));
    layout->addWidget(multicoreScopeNotice_);

    multicoreCard_ = new ContentCard(tr("CPU Cores & Threads"),
        tr("Updates every second while visible."));
    multicoreSummary_ = label({}, "smallStrong");
    multicoreSummary_->setWordWrap(true);
    static_cast<QVBoxLayout *>(multicoreCard_->layout())->insertWidget(2, multicoreSummary_);

    coreGrid_ = new CoreUtilizationGrid;
    coreGrid_->setObjectName("performanceCoreGrid");
    static_cast<QVBoxLayout *>(multicoreCard_->layout())->insertWidget(3, coreGrid_);

    multicoreRecommendation_ = label(platform::buildHardwareThreadRecommendation(topology_), "caption");
    multicoreRecommendation_->setWordWrap(true);
    static_cast<QVBoxLayout *>(multicoreCard_->layout())->insertWidget(4, multicoreRecommendation_);
    multicoreCard_->setMetadata(tr("%1 physical / %2 logical · %3 NUMA · %4 group(s)")
        .arg(topology_.physicalCores).arg(topology_.logicalProcessors)
        .arg(topology_.numaNodes).arg(topology_.processorGroups));
    layout->addWidget(multicoreCard_);

    // Reviewed Affinity & Priority Controls
    multicoreControlsCard_ = new ContentCard(tr("Process Affinity & Priority"),
        tr("Optional controls for running servers. Real-time priority is omitted to keep the system responsive."));
    auto *cForm = new QFormLayout;
    cForm->setHorizontalSpacing(14);
    cForm->setVerticalSpacing(8);

    QStringList allCores;
    for (unsigned i = 0; i < topology_.logicalProcessors; ++i)
        allCores << QString::number(i);
    affinityCoresEdit_ = new QLineEdit(allCores.join(','));
    affinityCoresEdit_->setObjectName("multicoreAffinityInput");
    affinityCoresEdit_->setPlaceholderText(tr("Comma-separated logical cores (e.g. 0,1,2,3 or all detected cores)"));
    cForm->addRow(tr("Logical cores"), affinityCoresEdit_);

    priorityCombo_ = new QComboBox;
    priorityCombo_->setObjectName("multicorePriorityCombo");
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::BelowNormal), int(platform::ProcessPriority::BelowNormal));
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::Normal), int(platform::ProcessPriority::Normal));
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::AboveNormal), int(platform::ProcessPriority::AboveNormal));
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::High), int(platform::ProcessPriority::High));
    priorityCombo_->setCurrentIndex(1);
    cForm->addRow(tr("Process priority"), priorityCombo_);

    multicoreApplyStatus_ = label(tr("Starts automatically at Normal priority across all allowed OS cores."), "caption");
    multicoreApplyStatus_->setWordWrap(true);
    cForm->addRow(QString{}, multicoreApplyStatus_);

    static_cast<QVBoxLayout *>(multicoreControlsCard_->layout())->insertLayout(2, cForm);
    applyAffinityBtn_ = new ActionButton(tr("Review & apply affinity / priority…"), "cpu", true);
    applyAffinityBtn_->setObjectName("multicoreApplyButton");
    connect(applyAffinityBtn_, &QPushButton::clicked, this, &PerformanceWorkspace::applyMulticoreSettings);
    multicoreControlsCard_->addAction(applyAffinityBtn_);
    layout->addWidget(multicoreControlsCard_);

    layout->addStretch();
    return scroll;
}

QWidget *PerformanceWorkspace::buildBenchmarks()
{
    QWidget *page = nullptr;
    QVBoxLayout *layout = nullptr;
    auto *scroll = scrollHost(page, layout);

    benchmarkAttributionNotice_ = new InlineNotice(NoticeTone::Info);
    benchmarkAttributionNotice_->setNotice(NoticeTone::Info,
        tr("Benchmark tip"),
        tr("Run benchmarks on a test server with identical settings before and after changes for accurate comparisons."));
    layout->addWidget(benchmarkAttributionNotice_);

    benchmarkCard_ = new ContentCard(tr("Benchmark Center · Baseline vs. Candidate Comparison"),
        tr("Aggregate live telemetry windows, compare saved JSON reports, and export Markdown reports."));
    auto *bForm = new QFormLayout;
    bForm->setHorizontalSpacing(14);
    bForm->setVerticalSpacing(8);

    benchmarkWorkloadEdit_ = new QLineEdit;
    benchmarkWorkloadEdit_->setObjectName("benchmarkWorkloadInput");
    benchmarkWorkloadEdit_->setPlaceholderText(tr("Describe test workload (e.g. 8 simulated players / clean Overworld walk)"));
    bForm->addRow(tr("Workload notes"), benchmarkWorkloadEdit_);

    benchmarkWindowSpin_ = new QSpinBox;
    benchmarkWindowSpin_->setRange(5, 3600);
    benchmarkWindowSpin_->setValue(60);
    benchmarkWindowSpin_->setSuffix(tr(" s"));
    bForm->addRow(tr("Measurement window"), benchmarkWindowSpin_);

    benchmarkTrialsSpin_ = new QSpinBox;
    benchmarkTrialsSpin_->setRange(1, 10);
    benchmarkTrialsSpin_->setValue(1);
    bForm->addRow(tr("Recorded trial index"), benchmarkTrialsSpin_);

    benchmarkDisposableCheck_ = new QCheckBox(tr("Confirmed test server / non-production world"));
    benchmarkDisposableCheck_->setObjectName("benchmarkDisposableCheck");
    bForm->addRow(QString{}, benchmarkDisposableCheck_);

    benchmarkSummary_ = label(tr("Capture a baseline first, change one setting on a test server, then capture a candidate run."), "caption");
    benchmarkSummary_->setWordWrap(true);
    bForm->addRow(QString{}, benchmarkSummary_);

    static_cast<QVBoxLayout *>(benchmarkCard_->layout())->insertLayout(2, bForm);

    benchBaselineBtn_ = new ActionButton(tr("Capture baseline"), "search", true);
    benchBaselineBtn_->setObjectName("benchmarkCaptureBaseline");
    benchCandidateBtn_ = new ActionButton(tr("Capture candidate"), "performance");
    benchCandidateBtn_->setObjectName("benchmarkCaptureCandidate");
    benchSaveBtn_ = new ActionButton(tr("Save report JSON…"), "files");
    benchCompareBtn_ = new ActionButton(tr("Compare JSON files…"), "search");
    benchMarkdownBtn_ = new ActionButton(tr("Export Markdown…"), "files");

    connect(benchBaselineBtn_, &QPushButton::clicked, this, [this] { captureBenchmark(true); });
    connect(benchCandidateBtn_, &QPushButton::clicked, this, [this] { captureBenchmark(false); });
    connect(benchSaveBtn_, &QPushButton::clicked, this, &PerformanceWorkspace::saveBenchmarkJson);
    connect(benchCompareBtn_, &QPushButton::clicked, this, &PerformanceWorkspace::compareBenchmarkFiles);
    connect(benchMarkdownBtn_, &QPushButton::clicked, this, &PerformanceWorkspace::exportBenchmarkMarkdown);

    for (auto *btn : {benchBaselineBtn_, benchCandidateBtn_, benchSaveBtn_, benchCompareBtn_, benchMarkdownBtn_})
        benchmarkCard_->addAction(btn);

    benchmarkReportEdit_ = new QPlainTextEdit;
    benchmarkReportEdit_->setObjectName("benchmarkComparisonReport");
    benchmarkReportEdit_->setReadOnly(true);
    benchmarkReportEdit_->setMinimumHeight(190);
    benchmarkReportEdit_->setPlaceholderText(tr("Captured Baseline/Candidate JSON summaries and side-by-side Markdown comparisons appear here."));
    static_cast<QVBoxLayout *>(benchmarkCard_->layout())->insertWidget(4, benchmarkReportEdit_);
    layout->addWidget(benchmarkCard_);

    layout->addStretch();
    return scroll;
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
    QWidget *target = overview_;
    if (id == "metrics" && liveMetrics_)
        target = liveMetrics_;
    else if (id == "optimization" && optimization_)
        target = optimization_;
    else if (id == "multicore")
        target = multicore_;
    else if (id == "benchmarks")
        target = benchmarks_;
    PageTransition::transitionTo(stack_, target, animated_, MotionController::Scope::PageTransition,
                                 design::motion::workspaceTab().distancePx);

    syncMulticoreTimer();
    refreshOverview();
    if (isVisible() && stack_->currentWidget() == multicore_)
        refreshMulticore();
}

void PerformanceWorkspace::syncMulticoreTimer()
{
    const bool wantActive = isVisible() && stack_ && stack_->currentWidget() == multicore_;
    if (wantActive) {
        if (!multicoreTimer_.isActive())
            multicoreTimer_.start();
    } else {
        if (multicoreTimer_.isActive())
            multicoreTimer_.stop();
    }
}

void PerformanceWorkspace::openSection(const QString &section)
{
    tabs_->setCurrentId(section, false);
    if (tabs_->currentId() == section)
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
    if (stack_ && stack_->currentWidget() != overview_)
        return;
    auto *server = manager_.active();
    const auto diag = monitor_.diagnostics();
    const QString mgrCpuStr = diag.cpu ? QString::number(*diag.cpu, 'f', 1) + "%" : tr("—");
    const QString mgrRamStr = diag.manager.workingSet ? formatBytes(diag.manager.workingSet) : tr("—");

    if (!server) {
        header_->setContextBadge(tr("No server selected"), NoticeTone::Muted);
        healthNotice_->setNotice(NoticeTone::Muted, tr("Select a server"),
            tr("Choose or create a server to inspect TPS, MSPT, CPU, memory, stages and lag incidents."));
        tileTps_->setValue(QStringLiteral("—"));
        tileMspt_->setValue(QStringLiteral("—"));
        tilePlayers_->setValue(QStringLiteral("—"));
        tileCpu_->setValue(QStringLiteral("—"), tr("Manager GUI: %1").arg(mgrCpuStr));
        tileRam_->setValue(QStringLiteral("—"), tr("Manager GUI: %1").arg(mgrRamStr));
        tileUptimePing_->setValue(QStringLiteral("—"));
        tileStorage_->setValue(QStringLiteral("—"));
        overviewMetrics_->setText(tr("Select a server to view CPU, RAM, TPS and MSPT measurements."));
        overviewOptimizer_->setText(tr("Optimizer status is shown once a server is selected."));
        if (overviewGraph_) {
            static const std::deque<ResourceSample> empty;
            overviewGraph_->setSamples(empty, monitor_.now(), 60, monitor_.preferences().interval,
                PerformanceGraph::Metric::Tps, false, false, true);
        }
        telemetryNotice_->hide();
        stagesTable_->setRowCount(0);
        incidentsTable_->setRowCount(0);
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

    std::optional<double> tps, mspt, tickUsage, players, ping;
    if (gameplay) {
        tps = gameplay->tps;
        mspt = gameplay->mspt;
        tickUsage = gameplay->tickUsage;
        players = gameplay->players;
        ping = gameplay->ping;
    }

    tileTps_->setValue(tps ? QString::number(*tps, 'f', 2) : QStringLiteral("—"),
        tps ? (*tps >= 19.0 ? tr("Healthy near 20 TPS") : tr("Below 19 TPS")) : tr("Awaiting companion telemetry"));
    tileMspt_->setValue(mspt ? tr("%1 ms").arg(*mspt, 0, 'f', 2) : QStringLiteral("—"),
        tickUsage ? tr("Tick budget %1%").arg(*tickUsage, 0, 'f', 1) : tr("50.0 ms max tick budget"));
    const auto eventOnline = server->companion().onlinePlayers();
    tilePlayers_->setValue(players ? QString::number(*players, 'f', 0) : (eventOnline ? QString::number(*eventOnline) : QStringLiteral("0")),
        gameplay && gameplay->capacity ? tr("Capacity %1").arg(*gameplay->capacity, 0, 'f', 0) : tr("Event-driven live player list"));
    tileCpu_->setValue(latest && latest->cpu ? QString::number(*latest->cpu, 'f', 1) + "%" : QStringLiteral("—"),
        tr("%1 logical cores · Manager GUI: %2").arg(topology_.logicalProcessors).arg(mgrCpuStr));
    tileRam_->setValue(latest && latest->process.workingSet ? formatBytes(latest->process.workingSet) : QStringLiteral("—"),
        tr("Manager RAM: %1 · Host avail: %2")
            .arg(mgrRamStr, monitor_.host().available ? formatBytes(monitor_.host().available) : tr("N/A")));
    if (overviewGraph_ && overviewMetric_ && overviewRange_) {
        const auto m = static_cast<PerformanceGraph::Metric>(overviewMetric_->currentData().toInt());
        const int secs = overviewRange_->currentData().toInt();
        const bool isGameplay = m >= PerformanceGraph::Metric::Tps;
        static const std::deque<ResourceSample> empty;
        const auto &hist = samples ? (isGameplay ? samples->gameplayHistory : samples->history) : empty;
        overviewGraph_->setSamples(hist, monitor_.now(), secs, isGameplay ? 5000 : monitor_.preferences().interval,
            m, monitor_.preferences().coreCpu, monitor_.preferences().privateMemory, false);
        if (overviewGraphHint_) {
            overviewGraphHint_->setText(secs > 3600
                ? tr("Showing retained samples (active retention window capped to protect memory).")
                : tr("Hover graph for exact timestamps & peaks · Sampling %1 ms.").arg(monitor_.preferences().interval));
        }
    }
    const qint64 upSec = server->uptime();
    tileUptimePing_->setValue(online ? QStringLiteral("%1m %2s").arg(upSec / 60).arg(upSec % 60) : tr("Offline"),
        ping ? tr("Avg ping %1 ms").arg(*ping, 0, 'f', 0) : tr("Ping N/A"));
    tileStorage_->setValue(samples && samples->disk.total ? formatBytes(samples->disk.total) : tr("Pending scan"),
        samples && samples->disk.worlds ? tr("Worlds: %1").arg(formatBytes(samples->disk.worlds)) : tr("Use Overview or Worlds scan"));

    // Performance health badge based on documented thresholds
    if (!online) {
        healthNotice_->setNotice(NoticeTone::Muted, tr("Server offline"),
            tr("No fabricated telemetry shown while stopped. Manager GUI currently uses %1 CPU and %2 RAM.").arg(mgrCpuStr, mgrRamStr));
    } else if (mspt && *mspt >= 50.0) {
        healthNotice_->setNotice(NoticeTone::Error, tr("Critical tick load (MSPT %1 ms >= 50 ms budget)").arg(*mspt, 0, 'f', 1),
            tr("Tick rate has exceeded the 50 ms real-time budget. Inspect Recent Lag Incidents below."));
    } else if ((mspt && *mspt >= 35.0) || (tps && *tps < 18.0)) {
        healthNotice_->setNotice(NoticeTone::Warning, tr("Elevated tick load (TPS %1 · MSPT %2 ms)")
                .arg(tps ? QString::number(*tps, 'f', 2) : QStringLiteral("—"), mspt ? QString::number(*mspt, 'f', 2) : QStringLiteral("—")),
            tr("Monitor MSPT trends and avoid adding unprofiled scripts or high view-distance simultaneously."));
    } else {
        healthNotice_->setNotice(NoticeTone::Accent, tr("Healthy server performance"),
            tr("Server CPU %1 / RAM %2 · Separate from Manager GUI (%3 / %4).")
                .arg(latest && latest->cpu ? QString::number(*latest->cpu, 'f', 1) + "%" : tr("—"),
                     latest && latest->process.workingSet ? formatBytes(latest->process.workingSet) : tr("—"),
                     mgrCpuStr, mgrRamStr));
    }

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

    if (!online || (gameplay && (gameplay->tps || gameplay->mspt))) {
        telemetryNotice_->hide();
    } else {
        telemetryNotice_->setNotice(NoticeTone::Warning, tr("Gameplay TPS/MSPT telemetry unavailable"),
            tr("Process metrics are running, but companion gameplay telemetry is inactive on this server. Open Companion settings or verify loader companion status."));
        telemetryNotice_->show();
    }

    // Populate Engine Stages table honestly
    const bool companionOk = server->companion().supports("telemetry");
    const bool optPresent = optimizerBinaryPresent(def);
    const auto stages = monitoring::inspectEngineStageAvailability(
        companionOk, optPresent, false, mspt, tickUsage, latest ? latest->cpu : std::nullopt);
    stagesTable_->setRowCount(stages.size());
    for (int i = 0; i < stages.size(); ++i) {
        const auto &st = stages.at(i);
        stagesTable_->setItem(i, 0, new QTableWidgetItem(st.stage));
        stagesTable_->setItem(i, 1, new QTableWidgetItem(st.available ? tr("Measured") : tr("Unavailable")));
        stagesTable_->setItem(i, 2, new QTableWidgetItem(st.source));
        stagesTable_->setItem(i, 3, new QTableWidgetItem(st.detail));
    }
    stagesTable_->resizeRowsToContents();

    // Populate Recent Lag Incidents table (newest first)
    const int incCount = samples ? int(samples->incidents.size()) : 0;
    incidentsTable_->setRowCount(incCount);
    if (samples) {
        for (int row = 0; row < incCount; ++row) {
            const auto &inc = samples->incidents[std::size_t(incCount - 1 - row)];
            QString extra = inc.correlatedEvents.join(QStringLiteral(" · "));
            if (!inc.suggestion.isEmpty())
                extra = extra.isEmpty() ? inc.suggestion : QStringLiteral("%1 | %2").arg(extra, inc.suggestion);
            incidentsTable_->setItem(row, 0, new QTableWidgetItem(inc.timestamp.toLocalTime().toString("HH:mm:ss")));
            incidentsTable_->setItem(row, 1, new QTableWidgetItem(monitoring::incidentSeverityLabel(inc.severity)));
            incidentsTable_->setItem(row, 2, new QTableWidgetItem(inc.category));
            incidentsTable_->setItem(row, 3, new QTableWidgetItem(inc.metricsSnapshot));
            incidentsTable_->setItem(row, 4, new QTableWidgetItem(extra));
        }
    }
    incidentsTable_->resizeRowsToContents();
}

void PerformanceWorkspace::refreshMulticore()
{
    const qint64 nowMs = monitor_.now();
    const auto snap = platform::readCoreTicksSnapshot(nowMs);
    auto *server = manager_.active();
    const qint64 pid = server && server->running() ? server->pid() : 0;
    const auto *samples = server ? monitor_.data(server->definition().id) : nullptr;
    const auto *latest = samples ? samples->latest() : nullptr;

    latestCoreSample_ = platform::computeCoreUtilization(prevTicks_, snap, latest ? latest->cpu : std::nullopt, pid, topology_);
    prevTicks_ = snap;

    const QString hostStr = latestCoreSample_.hostTotalPercent
        ? tr("%1% host-wide average").arg(*latestCoreSample_.hostTotalPercent, 0, 'f', 1)
        : tr("collecting baseline delta…");
    const QString procStr = latestCoreSample_.serverProcessCpuPercent
        ? tr("%1% server tree").arg(*latestCoreSample_.serverProcessCpuPercent, 0, 'f', 1)
        : tr("server offline");
    const QString thrStr = latestCoreSample_.serverThreadCount
        ? tr("%1 OS threads").arg(*latestCoreSample_.serverThreadCount)
        : tr("— threads");
    const QString priStr = latestCoreSample_.currentPriority
        ? platform::processPriorityLabel(*latestCoreSample_.currentPriority)
        : tr("—");

    multicoreSummary_->setText(tr("Host: %1  |  Active Server: %2 · %3 · Priority: %4 · Affinity cores: %5")
        .arg(hostStr, procStr, thrStr, priStr,
             latestCoreSample_.currentAffinityCores.isEmpty()
                 ? tr("default")
                 : QStringLiteral("%1 core(s)").arg(latestCoreSample_.currentAffinityCores.size())));
    coreGrid_->setData(topology_, latestCoreSample_, theme_);
    applyAffinityBtn_->setEnabled(pid > 0);
}

void PerformanceWorkspace::applyMulticoreSettings()
{
    auto *server = manager_.active();
    if (!server || !server->running() || server->pid() <= 0) {
        multicoreApplyStatus_->setText(tr("Start the selected server before applying process affinity or priority."));
        return;
    }
    QList<int> cores;
    for (const QString &tok : affinityCoresEdit_->text().split(',', Qt::SkipEmptyParts)) {
        bool ok = false;
        const int idx = tok.trimmed().toInt(&ok);
        if (!ok) {
            multicoreApplyStatus_->setText(tr("Invalid logical core index: %1").arg(tok.trimmed()));
            return;
        }
        if (!cores.contains(idx)) cores.append(idx);
    }
    QString valErr;
    if (!platform::validateAffinitySelection(cores, topology_, &valErr)) {
        multicoreApplyStatus_->setText(valErr);
        return;
    }
    const auto prio = static_cast<platform::ProcessPriority>(priorityCombo_->currentData().toInt());
    if (QMessageBox::question(this, tr("Confirm affinity and priority change"),
            tr("Apply affinity (%1 logical core(s)) and %2 priority to running server %3?\nThis applies to the current running PID only.")
                .arg(cores.size()).arg(platform::processPriorityLabel(prio), server->definition().name),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    const QString err = platform::applyServerAffinityAndPriority(server->pid(), cores, prio);
    multicoreApplyStatus_->setText(err.isEmpty()
        ? tr("Applied OS affinity (%1 cores) and %2 priority cleanly.").arg(cores.size()).arg(platform::processPriorityLabel(prio))
        : err);
    refreshMulticore();
}

void PerformanceWorkspace::captureBenchmark(bool baseline)
{
    auto *server = manager_.active();
    if (!server) {
        benchmarkSummary_->setText(tr("Select a server first."));
        return;
    }
    if (!benchmarkDisposableCheck_->isChecked()) {
        benchmarkSummary_->setText(tr("Confirm that this target is a test / non-production server before capturing a benchmark run."));
        return;
    }
    const auto *perfData = monitor_.data(server->definition().id);
    if (!perfData || (perfData->history.empty() && perfData->gameplayHistory.empty())) {
        benchmarkSummary_->setText(tr("No recorded telemetry samples yet for this session. Start the server or companion first."));
        return;
    }
    benchmark::BenchmarkProfile prof;
    prof.workloadNotes = benchmarkWorkloadEdit_->text().trimmed();
    prof.measureSeconds = benchmarkWindowSpin_->value();
    prof.trials = benchmarkTrialsSpin_->value();
    prof.disposableServerConfirmed = true;

    const auto props = readServerProperties(server->definition().directory);
    auto report = benchmark::buildReportFromTelemetry(
        server->definition(), props, perfData->history, perfData->gameplayHistory,
        server->session(), prof, baseline ? QStringLiteral("baseline") : QStringLiteral("candidate"),
        monitor_.now(), topology_.logicalProcessors);
    if (report.aggregate.sampleCount == 0) {
        benchmarkSummary_->setText(tr("No samples fell inside the current session window."));
        return;
    }
    if (baseline) {
        benchmarkBaseline_ = std::move(report);
        benchmarkCandidate_.reset();
        benchmarkSummary_->setText(tr("Baseline captured (%1 samples). Adjust one variable and capture Candidate.").arg(benchmarkBaseline_->aggregate.sampleCount));
    } else {
        benchmarkCandidate_ = std::move(report);
        benchmarkSummary_->setText(tr("Candidate captured (%1 samples). Comparison ready below.").arg(benchmarkCandidate_->aggregate.sampleCount));
    }
    updateBenchmarkOutput();
}

void PerformanceWorkspace::updateBenchmarkOutput()
{
    if (benchmarkBaseline_ && benchmarkCandidate_) {
        const auto cmp = benchmark::compareBenchmarkReports(*benchmarkBaseline_, *benchmarkCandidate_);
        benchmarkReportEdit_->setPlainText(cmp.summaryMarkdown);
        if (!cmp.attributionWarnings.isEmpty()) {
            benchmarkAttributionNotice_->setNotice(NoticeTone::Warning,
                tr("Controlled benchmark difference detected"),
                cmp.attributionWarnings.join('\n'));
        } else {
            benchmarkAttributionNotice_->setNotice(NoticeTone::Accent,
                tr("Comparable baseline vs. candidate environment"),
                tr("Loader, BDS version, world and thread properties match across baseline and candidate."));
        }
    } else if (benchmarkBaseline_) {
        benchmarkReportEdit_->setPlainText(QString::fromUtf8(QJsonDocument(benchmarkBaseline_->toJson()).toJson(QJsonDocument::Indented)));
    }
}

void PerformanceWorkspace::saveBenchmarkJson()
{
    const auto &target = benchmarkCandidate_ ? benchmarkCandidate_ : benchmarkBaseline_;
    if (!target) {
        benchmarkSummary_->setText(tr("Capture a baseline or candidate report first."));
        return;
    }
    const auto path = QFileDialog::getSaveFileName(this, tr("Save benchmark report"), "benchmark-report.json", tr("JSON (*.json)"));
    if (path.isEmpty()) return;
    QString err;
    if (!benchmark::saveBenchmarkReport(path, *target, &err))
        benchmarkSummary_->setText(err);
    else
        benchmarkSummary_->setText(tr("Saved report to %1").arg(path));
}

void PerformanceWorkspace::compareBenchmarkFiles()
{
    const auto basePath = QFileDialog::getOpenFileName(this, tr("Select baseline benchmark JSON"), {}, tr("JSON (*.json)"));
    if (basePath.isEmpty()) return;
    const auto candPath = QFileDialog::getOpenFileName(this, tr("Select candidate benchmark JSON"), {}, tr("JSON (*.json)"));
    if (candPath.isEmpty()) return;
    QString err;
    const auto b = benchmark::loadBenchmarkReport(basePath, &err);
    if (!b) { benchmarkSummary_->setText(err); return; }
    const auto c = benchmark::loadBenchmarkReport(candPath, &err);
    if (!c) { benchmarkSummary_->setText(err); return; }
    benchmarkBaseline_ = b;
    benchmarkCandidate_ = c;
    updateBenchmarkOutput();
}

void PerformanceWorkspace::exportBenchmarkMarkdown()
{
    if (!benchmarkBaseline_ || !benchmarkCandidate_) {
        benchmarkSummary_->setText(tr("Capture or load both Baseline and Candidate first."));
        return;
    }
    const auto cmp = benchmark::compareBenchmarkReports(*benchmarkBaseline_, *benchmarkCandidate_);
    const auto path = QFileDialog::getSaveFileName(this, tr("Export comparison Markdown"), "benchmark-comparison.md", tr("Markdown (*.md)"));
    if (path.isEmpty()) return;
    QFile mdFile(path);
    const QByteArray mdBytes = cmp.summaryMarkdown.toUtf8();
    if (!mdFile.open(QIODevice::WriteOnly | QIODevice::Truncate) || mdFile.write(mdBytes) != mdBytes.size())
        benchmarkSummary_->setText(tr("Could not write Markdown report."));
    else
        benchmarkSummary_->setText(tr("Exported Markdown comparison to %1").arg(path));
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
    if (healthNotice_) healthNotice_->setAppearance(theme, animated);
    if (telemetryNotice_) telemetryNotice_->setAppearance(theme, animated);
    if (overviewCard_) overviewCard_->setAppearance(theme);
    if (auto *graphCard = static_cast<ContentCard *>(findChild<QFrame *>(QStringLiteral("performanceOverviewGraphCard"))))
        graphCard->setAppearance(theme);
    if (optimizerCard_) optimizerCard_->setAppearance(theme);
    if (stagesCard_) stagesCard_->setAppearance(theme);
    if (incidentsCard_) incidentsCard_->setAppearance(theme);
    if (overviewGraph_) overviewGraph_->setAppearance(theme, animated);
    if (advancedDiagnostics_) advancedDiagnostics_->setAppearance(theme);
    for (auto *tile : {tileTps_, tileMspt_, tilePlayers_, tileCpu_, tileRam_, tileUptimePing_, tileStorage_}) {
        if (tile) tile->setAppearance(theme);
    }
    if (multicoreScopeNotice_) multicoreScopeNotice_->setAppearance(theme, animated);
    if (multicoreCard_) multicoreCard_->setAppearance(theme);
    if (multicoreControlsCard_) multicoreControlsCard_->setAppearance(theme);
    if (applyAffinityBtn_) applyAffinityBtn_->setAppearance(theme, animated);
    if (coreGrid_) coreGrid_->setAppearance(theme);
    if (benchmarkAttributionNotice_) benchmarkAttributionNotice_->setAppearance(theme, animated);
    if (benchmarkCard_) benchmarkCard_->setAppearance(theme);
    for (auto *btn : {benchBaselineBtn_, benchCandidateBtn_, benchSaveBtn_, benchCompareBtn_, benchMarkdownBtn_}) {
        if (btn) btn->setAppearance(theme, animated);
    }
    if (liveMetrics_) liveMetrics_->setAppearance(theme, animated);
}

void PerformanceWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    syncMulticoreTimer();
    refreshOverview();
    if (stack_ && stack_->currentWidget() == multicore_)
        refreshMulticore();
}

void PerformanceWorkspace::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    syncMulticoreTimer();
}
