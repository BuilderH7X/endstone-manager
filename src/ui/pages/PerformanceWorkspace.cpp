#include "ui/pages/PerformanceWorkspace.hpp"
#include "content/Configuration.hpp"
#include "monitoring/LagIncidents.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerManager.hpp"
#include "services/OptimizerIntegration.hpp"
#include "ui/animations/AnimationEngine.hpp"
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
        theme_ = theme;
        const auto &target = sample.perCorePercent;
        const bool sameSize = (target.size() == displayedPercents_.size() && !target.isEmpty());
        sample_ = sample;
        if (sameSize && isVisible() && MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::ChartOrCounter)) {
            startPercents_ = displayedPercents_;
            targetPercents_ = target;
            AnimationEngine::instance().animateScalar(
                this, QStringLiteral("coreBars"), 0.0, 1.0,
                MotionController::Scope::ChartOrCounter, 420,
                [this](double t) {
                    for (int i = 0; i < targetPercents_.size() && i < startPercents_.size() && i < displayedPercents_.size(); ++i) {
                        displayedPercents_[i] = startPercents_[i] + (targetPercents_[i] - startPercents_[i]) * t;
                    }
                    update();
                },
                [this] {
                    displayedPercents_ = targetPercents_;
                    update();
                });
        } else {
            AnimationEngine::instance().cancel(this, QStringLiteral("coreBars"));
            displayedPercents_ = target;
            targetPercents_ = target;
            updateHeightForWidth();
            update();
        }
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
        setMinimumHeight(qMax(68, rows * 60 + (rows - 1) * 10 + 4));
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const int count = sample_.perCorePercent.isEmpty()
            ? int(topology_.logicalProcessors) : int(sample_.perCorePercent.size());
        if (count <= 0) {
            p.setPen(theme_.muted);
            p.drawText(rect(), Qt::AlignCenter, tr("Topology unavailable."));
            return;
        }
        const int cols = columnCountForWidth(count, width());
        const int rows = (count + cols - 1) / cols;
        const qreal gap = 10.0;
        const qreal cellW = (width() - gap * (cols - 1)) / cols;
        const qreal cellH = qMin<qreal>(58.0, (height() - gap * qMax(0, rows - 1) - 4.0) / qMax(1, rows));
        const QFont baseFont = font();
        QFont labelFont = baseFont;
        labelFont.setPointSizeF(qMax(8.5, baseFont.pointSizeF() - 0.5));
        QFont valFont = baseFont;
        valFont.setPointSizeF(qMax(10.0, baseFont.pointSizeF() + 1.0));
        valFont.setWeight(QFont::Bold);

        for (int i = 0; i < count; ++i) {
            const int r = i / cols;
            const int c = i % cols;
            const QRectF box(c * (cellW + gap) + 0.5, r * (cellH + gap) + 0.5, cellW - 1.0, cellH - 1.0);
            const bool hasVal = i < displayedPercents_.size() || i < sample_.perCorePercent.size();
            const double rawPct = i < displayedPercents_.size() ? displayedPercents_.at(i)
                : (i < sample_.perCorePercent.size() ? sample_.perCorePercent.at(i) : 0.0);
            const double pct = hasVal ? qBound(0.0, rawPct, 100.0) : 0.0;
            const bool pinned = sample_.currentAffinityCores.contains(i);

            QColor loadCol = !hasVal ? theme_.muted
                : (pct >= 85.0 ? theme_.error : (pct >= 60.0 ? theme_.warning : theme_.accent));
            QColor cardBg = theme_.inset;
            if (pinned) {
                cardBg = QColor::fromRgbF(
                    theme_.inset.redF() * 0.88 + theme_.accent.redF() * 0.12,
                    theme_.inset.greenF() * 0.88 + theme_.accent.greenF() * 0.12,
                    theme_.inset.blueF() * 0.88 + theme_.accent.blueF() * 0.12);
            }
            p.setBrush(cardBg);
            p.setPen(QPen(pinned ? theme_.accent : theme_.border, 1.0));
            p.drawRoundedRect(box, 9.0, 9.0);

            const int numa = (i < topology_.cores.size()) ? topology_.cores.at(i).numaNode : 0;
            const QString leftTxt = pinned ? QStringLiteral("Core %1 · N%2 ★").arg(i).arg(numa)
                                           : QStringLiteral("Core %1").arg(i);
            const QString rightTxt = hasVal ? QStringLiteral("%1%").arg(pct, 0, 'f', 0) : QStringLiteral("—");

            p.setFont(labelFont);
            p.setPen(theme_.muted);
            p.drawText(QRectF(box.left() + 12, box.top() + 8, box.width() - 62, 20), Qt::AlignLeft | Qt::AlignVCenter, leftTxt);

            p.setFont(valFont);
            p.setPen(hasVal ? loadCol : theme_.muted);
            p.drawText(QRectF(box.right() - 56, box.top() + 8, 44, 20), Qt::AlignRight | Qt::AlignVCenter, rightTxt);

            const QRectF barBg(box.left() + 12, box.bottom() - 16, box.width() - 24, 7.0);
            p.setPen(Qt::NoPen);
            p.setBrush(theme_.light ? QColor("#DCE2EE") : QColor("#222838"));
            p.drawRoundedRect(barBg, 3.5, 3.5);
            if (hasVal && pct > 0.5) {
                const qreal fillW = qMax<qreal>(7.0, barBg.width() * (pct / 100.0));
                const QRectF barRect(barBg.left(), barBg.top(), fillW, barBg.height());
                QColor barGlow = loadCol;
                barGlow.setAlpha(55);
                p.setBrush(barGlow);
                p.drawRoundedRect(barRect.adjusted(-1.5, -1.5, 1.5, 1.5), 4.5, 4.5);
                QLinearGradient fg(barBg.left(), barBg.top(), barBg.left() + fillW, barBg.top());
                fg.setColorAt(0.0, loadCol.darker(108));
                fg.setColorAt(1.0, loadCol.lighter(112));
                p.setBrush(fg);
                p.drawRoundedRect(barRect, 3.5, 3.5);
            }
        }
    }

private:
    platform::HostTopology topology_;
    platform::CoreUtilizationSample sample_;
    QVector<double> startPercents_;
    QVector<double> targetPercents_;
    QVector<double> displayedPercents_;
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

    layout->addWidget(label(tr("Workspace  /  Performance"), "caption"));
    header_ = new PageHeader(tr("Performance"),
        tr("Inspect server TPS/MSPT telemetry, multicore host vs. server CPU, and Optimizer diagnostics."));
    auto *optBtn = new ActionButton(tr("Optimize Server"), QStringLiteral("optimization"), true);
    connect(optBtn, &QPushButton::clicked, this, [this] {
        auto *srv = manager_.active();
        if (!srv) {
            QMessageBox::information(this, tr("Optimize Server"), tr("Select a server first before running optimization."));
            return;
        }
        QMessageBox box(this);
        box.setWindowTitle(tr("Optimize Server — Preview Changes"));
        box.setIcon(QMessageBox::Information);
        box.setText(tr("Endstone Optimizer will analyze and tune \"%1\".").arg(srv->definition().name));
        box.setInformativeText(tr(
            "Planned safe, reversible actions:\n"
            "• Run hardware-aware autotuning analysis against your CPU cores & RAM.\n"
            "• Apply safe server.properties recommendations (compression, threading, view/tick balance).\n"
            "• Trigger live entity governor & add-on overhead diagnostics when Optimizer IPC is connected.\n"
            "• Preserve a rollback snapshot before modifying configuration.\n\n"
            "Click Proceed & Optimize to open Optimization and begin."));
        auto *proceed = box.addButton(tr("Proceed & Optimize"), QMessageBox::AcceptRole);
        box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(proceed);
        box.exec();
        if (box.clickedButton() == proceed) {
            if (srv->running()) {
                srv->submitCommand(QStringLiteral(
                    R"MSG(tellraw @a {"rawtext":[{"text":"§5§l[Endstone Optimizer] §r§d✦ §fOptimizing server performance right now for smoother TPS & gameplay! §7(Zero world impact)"}]})MSG"));
            }
            openSection(QStringLiteral("optimization"));
            if (srv->running() && srv->optimizer().isConnected()) {
                srv->optimizer().request(QStringLiteral("autotune_plan"), {});
            }
        }
    });
    auto *tuneBtn = new ActionButton(tr("Tune Config"), QStringLiteral("configuration"));
    connect(tuneBtn, &QPushButton::clicked, this, [this] { openSection(QStringLiteral("tuning")); });
    header_->addAction(tuneBtn);
    header_->addAction(optBtn);
    layout->addWidget(header_);

    // Consolidated Phoenix v2.0 tabs: most telemetry lives inside Overview (Item 14)
    tabs_ = new SectionTabs;
    tabs_->setObjectName("performanceSectionTabs");
    tabs_->addTab("overview", tr("Overview"), "dashboard", tr("Live health, KPIs, telemetry chart, cores & optimizer summary"));
    tabs_->addTab("optimization", tr("Optimization"), "optimization", tr("Endstone Optimizer advisor, profiles and world preparation"));
    tabs_->addTab("tuning", tr("Server Tuning"), "configuration", tr("Simple server.properties performance presets, distances, threading and compression"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    stack_ = new QStackedWidget;
    stack_->setObjectName("performanceWorkspaceStack");
    layout->addWidget(stack_, 1);

    overview_ = buildOverview();
    multicore_ = buildMulticore();
    tuning_ = buildTuning();
    benchmarks_ = buildBenchmarks();
    stack_->addWidget(overview_);
    stack_->addWidget(multicore_);
    stack_->addWidget(tuning_);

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

    // Phoenix v2.0 opens directly to the rich Overview KPI strip & live chart.
    tabs_->setCurrentId("overview", false);
    switchTab("overview");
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
    graphCard->setHoverAnimated(false);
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

    // Consolidated Bottom Split Panels (Concept Image Item 14):
    // Left: Logical Cores & Host Topology | Right: Optimizer & Diagnostics Center
    auto *splitRow = new QHBoxLayout;
    splitRow->setSpacing(12);
    auto *coresCard = new ContentCard(
        tr("Logical Cores Load (Host: %1C / %2T)").arg(topology_.physicalCores).arg(topology_.logicalProcessors),
        tr("Click Manage Core Affinity & Priority to tune CPU pinning."));
    auto *manageAffBtn = new ActionButton(tr("Manage Core Affinity & Priority"), "cpu");
    connect(manageAffBtn, &QPushButton::clicked, this, [this] { openSection(QStringLiteral("multicore")); });
    coresCard->addAction(manageAffBtn);
    overviewCoreGrid_ = new CoreUtilizationGrid(coresCard);
    overviewCoreGrid_->setData(topology_, latestCoreSample_, theme_);
    static_cast<QVBoxLayout *>(coresCard->layout())->insertWidget(2, overviewCoreGrid_);
    splitRow->addWidget(coresCard, 1);

    optimizerCard_ = new ContentCard(tr("Optimizer & Diagnostics Center"), tr("Live Endstone Optimizer & tuning status."));
    auto *ipcPills = new QHBoxLayout;
    ipcPills->setSpacing(6);
    auto makePill = [&](const QString &t, NoticeTone tone) {
        auto *b = new StatusBadge(t, tone, optimizerCard_);
        b->setAppearance(theme_);
        ipcPills->addWidget(b);
    };
    makePill(tr("IPC Ready"), NoticeTone::Accent);
    makePill(tr("Gate A: Supported"), NoticeTone::Info);
    makePill(tr("Gate B: Open"), NoticeTone::Warning);
    ipcPills->addStretch();
    static_cast<QVBoxLayout *>(optimizerCard_->layout())->insertLayout(2, ipcPills);
    overviewOptimizer_ = label({}, "caption");
    overviewOptimizer_->setWordWrap(true);
    static_cast<QVBoxLayout *>(optimizerCard_->layout())->insertWidget(3, overviewOptimizer_);
    auto *openOpt = new ActionButton(tr("Tune Server Configuration"), "optimization", true);
    connect(openOpt, &QPushButton::clicked, this, [this] { openSection("tuning"); });
    optimizerCard_->addAction(openOpt);
    splitRow->addWidget(optimizerCard_, 1);
    layout->addLayout(splitRow);

    // Collapsible Advanced Diagnostics (keeps primary view uncluttered)
    advancedDiagnostics_ = new ExpandableSection(tr("Advanced Diagnostics (process details, peaks, stages & lag incidents)"), false, page);
    advancedDiagnostics_->setObjectName(QStringLiteral("performanceAdvancedDiagnostics"));
    auto *advLayout = advancedDiagnostics_->bodyLayout();
    advLayout->addWidget(tileStorage_);

    overviewCard_ = new ContentCard(tr("Current telemetry summary"), tr("Latest observed process and gameplay readings."));
    overviewMetrics_ = label(tr("No samples recorded yet."), "caption");
    overviewMetrics_->setWordWrap(true);
    static_cast<QVBoxLayout *>(overviewCard_->layout())->insertWidget(2, overviewMetrics_);
    auto *openLive = new ActionButton(tr("Open Live Metrics"), "performance", true);
    connect(openLive, &QPushButton::clicked, this, [this] { openSection("metrics"); });
    overviewCard_->addAction(openLive);
    advLayout->addWidget(overviewCard_);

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

    // Top 4-card KPI strip for instant readability
    auto *kpiRow = new QGridLayout;
    kpiRow->setHorizontalSpacing(10);
    kpiRow->setVerticalSpacing(10);
    mcHostTile_ = new CompactMetricTile(tr("Host CPU"), QStringLiteral("—"), tr("All OS processes"));
    mcTopoTile_ = new CompactMetricTile(tr("CPU Topology"),
        tr("%1C / %2T").arg(topology_.physicalCores).arg(topology_.logicalProcessors),
        tr("%1 NUMA node(s)").arg(topology_.numaNodes));
    mcThreadsTile_ = new CompactMetricTile(tr("Server Process"), QStringLiteral("Offline"), tr("— threads"));
    mcAffinityTile_ = new CompactMetricTile(tr("Priority & Affinity"), tr("Normal"), tr("All cores"));
    kpiRow->addWidget(mcHostTile_, 0, 0);
    kpiRow->addWidget(mcTopoTile_, 0, 1);
    kpiRow->addWidget(mcThreadsTile_, 0, 2);
    kpiRow->addWidget(mcAffinityTile_, 0, 3);
    layout->addLayout(kpiRow);

    multicoreCard_ = new ContentCard(tr("Logical Cores"), tr("Live per-core load while this tab is open."));
    multicoreCard_->setMetadata(tr("%1 physical / %2 logical").arg(topology_.physicalCores).arg(topology_.logicalProcessors));
    coreGrid_ = new CoreUtilizationGrid;
    coreGrid_->setObjectName("performanceCoreGrid");
    static_cast<QVBoxLayout *>(multicoreCard_->layout())->insertWidget(2, coreGrid_);
    layout->addWidget(multicoreCard_);

    // Clean 2-column Affinity & Priority card
    multicoreControlsCard_ = new ContentCard(tr("Process Affinity & Priority"),
        tr("Assign logical cores or scheduling priority to the running server process."));
    auto *cGrid = new QGridLayout;
    cGrid->setHorizontalSpacing(14);
    cGrid->setVerticalSpacing(8);

    QStringList allCores;
    for (unsigned i = 0; i < topology_.logicalProcessors; ++i)
        allCores << QString::number(i);
    auto *coresLbl = label(tr("Logical cores"), "smallStrong");
    auto *coresRow = new QHBoxLayout;
    coresRow->setSpacing(6);
    affinityCoresEdit_ = new QLineEdit(allCores.join(','));
    affinityCoresEdit_->setObjectName("multicoreAffinityInput");
    affinityCoresEdit_->setPlaceholderText(tr("e.g. 0,1,2,3"));
    allCoresBtn_ = new ActionButton(tr("All cores"), "cpu");
    connect(allCoresBtn_, &QPushButton::clicked, this, [this, allCores] {
        affinityCoresEdit_->setText(allCores.join(','));
    });
    coresRow->addWidget(affinityCoresEdit_, 1);
    coresRow->addWidget(allCoresBtn_);
    cGrid->addWidget(coresLbl, 0, 0);
    cGrid->addLayout(coresRow, 1, 0);

    auto *prioLbl = label(tr("Process priority"), "smallStrong");
    priorityCombo_ = new QComboBox;
    priorityCombo_->setObjectName("multicorePriorityCombo");
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::BelowNormal), int(platform::ProcessPriority::BelowNormal));
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::Normal), int(platform::ProcessPriority::Normal));
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::AboveNormal), int(platform::ProcessPriority::AboveNormal));
    priorityCombo_->addItem(platform::processPriorityLabel(platform::ProcessPriority::High), int(platform::ProcessPriority::High));
    priorityCombo_->setCurrentIndex(1);
    cGrid->addWidget(prioLbl, 0, 1);
    cGrid->addWidget(priorityCombo_, 1, 1);
    cGrid->setColumnStretch(0, 3);
    cGrid->setColumnStretch(1, 2);

    static_cast<QVBoxLayout *>(multicoreControlsCard_->layout())->insertLayout(2, cGrid);

    auto *footer = new QHBoxLayout;
    multicoreApplyStatus_ = label(tr("Start the server to apply custom affinity or priority."), "caption");
    multicoreApplyStatus_->setWordWrap(true);
    footer->addWidget(multicoreApplyStatus_, 1);
    applyAffinityBtn_ = new ActionButton(tr("Apply Affinity & Priority"), "cpu", true);
    applyAffinityBtn_->setObjectName("multicoreApplyButton");
    connect(applyAffinityBtn_, &QPushButton::clicked, this, &PerformanceWorkspace::applyMulticoreSettings);
    footer->addWidget(applyAffinityBtn_);
    static_cast<QVBoxLayout *>(multicoreControlsCard_->layout())->insertLayout(3, footer);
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
    benchmarkAttributionNotice_->hide();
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
    const QString targetId = (id == QLatin1String("benchmarks")) ? QStringLiteral("overview") : id;
    ensureSection(targetId);
    QWidget *target = overview_;
    if (targetId == "metrics" && liveMetrics_)
        target = liveMetrics_;
    else if (targetId == "optimization" && optimization_)
        target = optimization_;
    else if (targetId == "multicore")
        target = multicore_;
    else if (targetId == "tuning") {
        target = tuning_;
        loadTuning();
    }
    PageTransition::transitionTo(stack_, target, animated_, MotionController::Scope::PageTransition,
                                 design::motion::workspaceTab().distancePx);

    syncMulticoreTimer();
    refreshOverview();
    if (isVisible() && stack_->currentWidget() == multicore_)
        refreshMulticore();
}

void PerformanceWorkspace::syncMulticoreTimer()
{
    const bool wantActive = isVisible() && stack_
        && (stack_->currentWidget() == overview_ || stack_->currentWidget() == multicore_);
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
    const QString mapped = (section == QLatin1String("benchmarks")) ? QStringLiteral("overview") : section;
    tabs_->setCurrentId(mapped, false);
    if (tabs_->currentId() == mapped)
        switchTab(mapped);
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
        healthNotice_->hide();
    } else if (mspt && *mspt >= 50.0) {
        healthNotice_->show();
        healthNotice_->setNotice(NoticeTone::Error, tr("Critical tick load (MSPT %1 ms >= 50 ms budget)").arg(*mspt, 0, 'f', 1),
            tr("Tick rate has exceeded the 50 ms real-time budget. Inspect Recent Lag Incidents below."));
    } else if ((mspt && *mspt >= 35.0) || (tps && *tps < 18.0)) {
        healthNotice_->show();
        healthNotice_->setNotice(NoticeTone::Warning, tr("Elevated tick load (TPS %1 · MSPT %2 ms)")
                .arg(tps ? QString::number(*tps, 'f', 2) : QStringLiteral("—"), mspt ? QString::number(*mspt, 'f', 2) : QStringLiteral("—")),
            tr("Monitor MSPT trends and avoid adding unprofiled scripts or high view-distance simultaneously."));
    } else {
        healthNotice_->show();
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

    const QString hostVal = latestCoreSample_.hostTotalPercent
        ? QStringLiteral("%1%").arg(*latestCoreSample_.hostTotalPercent, 0, 'f', 1)
        : QStringLiteral("—");
    const QString procVal = latestCoreSample_.serverProcessCpuPercent
        ? QStringLiteral("%1%").arg(*latestCoreSample_.serverProcessCpuPercent, 0, 'f', 1)
        : tr("Offline");
    const QString thrSub = latestCoreSample_.serverThreadCount
        ? tr("%1 OS threads").arg(*latestCoreSample_.serverThreadCount)
        : tr("— threads");
    const QString priStr = latestCoreSample_.currentPriority
        ? platform::processPriorityLabel(*latestCoreSample_.currentPriority)
        : tr("Normal");
    const QString affSub = latestCoreSample_.currentAffinityCores.isEmpty()
        ? tr("All cores")
        : tr("%1 core(s)").arg(latestCoreSample_.currentAffinityCores.size());

    if (mcHostTile_) mcHostTile_->setValue(hostVal, tr("All OS processes"));
    if (mcThreadsTile_) mcThreadsTile_->setValue(procVal, thrSub);
    if (mcAffinityTile_) mcAffinityTile_->setValue(priStr, affSub);
    if (coreGrid_) coreGrid_->setData(topology_, latestCoreSample_, theme_);
    if (overviewCoreGrid_) overviewCoreGrid_->setData(topology_, latestCoreSample_, theme_);
    applyAffinityBtn_->setEnabled(pid > 0);
    if (multicoreApplyStatus_) {
        multicoreApplyStatus_->setText(pid > 0
            ? tr("Running PID %1 — changes apply to this session only.").arg(pid)
            : tr("Start the server to apply custom affinity or priority."));
    }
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

QWidget *PerformanceWorkspace::buildTuning()
{
    QWidget *page = nullptr;
    QVBoxLayout *layout = nullptr;
    auto *scroll = scrollHost(page, layout);

    tuningCard_ = new ContentCard(
        tr("Server Performance Tuning"),
        tr("Adjust core Bedrock server.properties performance settings (moved from Configuration). Restart the server after saving."));
    tuningCard_->setObjectName(QStringLiteral("performanceTuningCard"));
    tuningCard_->setHoverAnimated(false);
    auto *lay = static_cast<QVBoxLayout *>(tuningCard_->layout());

    auto *presetRow = new QHBoxLayout;
    presetRow->setSpacing(8);
    presetRow->addWidget(label(tr("Quick preset:"), "caption"));
    const auto addPresetBtn = [&](const QString &title, int viewDist, int tickDist, int threads, int compThreshold) {
        auto *b = new ActionButton(title, "performance");
        b->setAppearance(theme_, animated_);
        connect(b, &QPushButton::clicked, this, [this, viewDist, tickDist, threads, compThreshold] {
            if (tuneViewDist_) tuneViewDist_->setValue(viewDist);
            if (tuneTickDist_) tuneTickDist_->setValue(tickDist);
            if (tuneMaxThreads_) tuneMaxThreads_->setValue(threads);
            if (tuneCompression_) tuneCompression_->setValue(compThreshold);
            if (tuningStatus_) tuningStatus_->setText(tr("Preset applied to draft — click Save Tuning to write server.properties."));
        });
        presetRow->addWidget(b);
    };
    addPresetBtn(tr("Balanced"), 16, 4, 0, 1);
    addPresetBtn(tr("Low RAM / Fast"), 10, 4, 0, 256);
    addPresetBtn(tr("High Quality"), 24, 6, 0, 1);
    presetRow->addStretch();
    lay->insertLayout(2, presetRow);

    auto *form = new QFormLayout;
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(8);
    tuneViewDist_ = new QSpinBox; tuneViewDist_->setRange(5, 64); tuneViewDist_->setValue(16);
    tuneTickDist_ = new QSpinBox; tuneTickDist_->setRange(4, 12); tuneTickDist_->setValue(4);
    tuneMaxThreads_ = new QSpinBox; tuneMaxThreads_->setRange(0, 64); tuneMaxThreads_->setSpecialValueText(tr("Auto (0)"));
    tuneCompression_ = new QSpinBox; tuneCompression_->setRange(0, 65535); tuneCompression_->setValue(1);
    tuneCompressionAlg_ = new QComboBox; tuneCompressionAlg_->addItems({QStringLiteral("zlib"), QStringLiteral("snappy")});
    form->addRow(tr("View distance (chunks)"), tuneViewDist_);
    form->addRow(tr("Simulation / tick distance"), tuneTickDist_);
    form->addRow(tr("Max worker threads"), tuneMaxThreads_);
    form->addRow(tr("Compression threshold (bytes)"), tuneCompression_);
    form->addRow(tr("Compression algorithm"), tuneCompressionAlg_);
    lay->insertLayout(3, form);

    tuningStatus_ = label(tr("Select a server to view or edit tuning settings."), "caption");
    tuningStatus_->setWordWrap(true);
    lay->insertWidget(4, tuningStatus_);

    tuneSaveBtn_ = new ActionButton(tr("Save Tuning"), "configuration", true);
    tuneSaveBtn_->setObjectName(QStringLiteral("performanceTuningSaveBtn"));
    tuneReloadBtn_ = new ActionButton(tr("Reload"), "refresh");
    connect(tuneSaveBtn_, &QPushButton::clicked, this, &PerformanceWorkspace::saveTuning);
    connect(tuneReloadBtn_, &QPushButton::clicked, this, &PerformanceWorkspace::loadTuning);
    tuningCard_->addAction(tuneSaveBtn_);
    tuningCard_->addAction(tuneReloadBtn_);

    layout->addWidget(tuningCard_);
    layout->addStretch();
    return scroll;
}

void PerformanceWorkspace::loadTuning()
{
    auto *server = manager_.active();
    if (!server || !tuningCard_) {
        if (tuningStatus_) tuningStatus_->setText(tr("Select a server to view or edit tuning settings."));
        return;
    }
    const auto props = readServerProperties(server->definition().directory);
    if (tuneViewDist_) tuneViewDist_->setValue(props.value(QStringLiteral("view-distance"), QStringLiteral("16")).toInt());
    if (tuneTickDist_) tuneTickDist_->setValue(props.value(QStringLiteral("tick-distance"), QStringLiteral("4")).toInt());
    if (tuneMaxThreads_) tuneMaxThreads_->setValue(props.value(QStringLiteral("max-threads"), QStringLiteral("0")).toInt());
    if (tuneCompression_) tuneCompression_->setValue(props.value(QStringLiteral("compression-threshold"), QStringLiteral("1")).toInt());
    if (tuneCompressionAlg_) {
        const QString alg = props.value(QStringLiteral("compression-algorithm"), QStringLiteral("zlib"));
        const int idx = tuneCompressionAlg_->findText(alg, Qt::MatchFixedString);
        tuneCompressionAlg_->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    if (tuningStatus_) tuningStatus_->setText(tr("Loaded server.properties from %1.").arg(server->definition().name));
}

void PerformanceWorkspace::saveTuning()
{
    auto *server = manager_.active();
    if (!server) {
        if (tuningStatus_) tuningStatus_->setText(tr("Select a server first."));
        return;
    }
    bool restartNow = false;
    if (server->running()) {
        QMessageBox box(this);
        box.setWindowTitle(tr("Restart Required to Apply Tuning"));
        box.setIcon(QMessageBox::Warning);
        box.setText(tr("Applying performance tuning changes requires restarting \"%1\".").arg(server->definition().name));
        box.setInformativeText(tr("Choose whether to restart immediately or save these settings for the next server start."));
        auto *restartBtn = box.addButton(tr("Restart Now"), QMessageBox::AcceptRole);
        auto *saveLaterBtn = box.addButton(tr("Save for Next Start"), QMessageBox::ActionRole);
        box.addButton(tr("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(saveLaterBtn);
        box.exec();
        if (box.clickedButton() == restartBtn) {
            restartNow = true;
        } else if (box.clickedButton() != saveLaterBtn) {
            if (tuningStatus_) tuningStatus_->setText(tr("Tuning save cancelled."));
            return;
        }
    }
    const auto orig = content::readConfig(server->definition().directory, QStringLiteral("server.properties"), true);
    ServerProperties changes;
    changes.insert(QStringLiteral("view-distance"), QString::number(tuneViewDist_->value()));
    changes.insert(QStringLiteral("tick-distance"), QString::number(tuneTickDist_->value()));
    changes.insert(QStringLiteral("max-threads"), QString::number(tuneMaxThreads_->value()));
    changes.insert(QStringLiteral("compression-threshold"), QString::number(tuneCompression_->value()));
    changes.insert(QStringLiteral("compression-algorithm"), tuneCompressionAlg_->currentText());
    const QByteArray patched = content::patchProperties(orig.original, changes);
    const QString err = content::commitConfig(server->definition(), QStringLiteral("server.properties"), orig, patched);
    if (!err.isEmpty()) {
        if (tuningStatus_) tuningStatus_->setText(err);
        return;
    }
    if (restartNow && server->running()) {
        if (tuningStatus_) tuningStatus_->setText(tr("Saved performance tuning to server.properties. Restarting server…"));
        server->restart();
    } else if (tuningStatus_) {
        tuningStatus_->setText(tr("Saved performance tuning to server.properties. Changes apply on next server start."));
    }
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
            benchmarkAttributionNotice_->show();
        } else {
            benchmarkAttributionNotice_->setNotice(NoticeTone::Accent,
                tr("Comparable baseline vs. candidate environment"),
                tr("Loader, BDS version, world and thread properties match across baseline and candidate."));
            benchmarkAttributionNotice_->show();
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
    if (multicoreCard_) multicoreCard_->setAppearance(theme);
    if (multicoreControlsCard_) multicoreControlsCard_->setAppearance(theme);
    if (applyAffinityBtn_) applyAffinityBtn_->setAppearance(theme, animated);
    if (allCoresBtn_) allCoresBtn_->setAppearance(theme, animated);
    if (coreGrid_) coreGrid_->setAppearance(theme);
    if (overviewCoreGrid_) overviewCoreGrid_->setAppearance(theme);
    if (benchmarkAttributionNotice_) benchmarkAttributionNotice_->setAppearance(theme, animated);
    if (benchmarkCard_) benchmarkCard_->setAppearance(theme);
    for (auto *btn : {benchBaselineBtn_, benchCandidateBtn_, benchSaveBtn_, benchCompareBtn_, benchMarkdownBtn_}) {
        if (btn) btn->setAppearance(theme, animated);
    }
    if (liveMetrics_) liveMetrics_->setAppearance(theme, animated);
    if (tuningCard_) tuningCard_->setAppearance(theme);
    if (tuneSaveBtn_) tuneSaveBtn_->setAppearance(theme, animated);
    if (tuneReloadBtn_) tuneReloadBtn_->setAppearance(theme, animated);
}

void PerformanceWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    syncMulticoreTimer();
    refreshOverview();
    if (stack_ && (stack_->currentWidget() == overview_ || stack_->currentWidget() == multicore_))
        refreshMulticore();
}

void PerformanceWorkspace::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    syncMulticoreTimer();
}
