#include "ui/pages/Dashboard.hpp"
#include "console/LogExport.hpp"
#include "content/ContentTransaction.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Artwork.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/PerformanceGraph.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyle>
#include <QTextBlock>
#include <QToolButton>
#include <QtConcurrentRun>
#include <cmath>

QColor serverStatusColor(ServerProcess::State state, const Theme &theme)
{
    if (state == ServerProcess::State::Online)
        return theme.success.isValid() ? theme.success : theme.accent;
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
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // Single smooth scroll area prevents overlap/clipping on narrow or short windows without nested scrollbars.
    scrollArea_ = new QScrollArea(this);
    scrollArea_->setObjectName(QStringLiteral("dashboardScroll"));
    scrollArea_->setWidgetResizable(true);
    scrollArea_->setFrameShape(QFrame::NoFrame);
    scrollArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    scrollArea_->viewport()->installEventFilter(this);
    scrollArea_->setStyleSheet(QStringLiteral("QScrollArea#dashboardScroll { background: transparent; border: none; } "
                                              "QWidget#dashboardScrollContent { background: transparent; }"));
    rootLayout->addWidget(scrollArea_);

    scrollContent_ = new QWidget(scrollArea_);
    scrollContent_->setObjectName(QStringLiteral("dashboardScrollContent"));
    scrollContent_->setMinimumWidth(0);
    auto *layout = new QVBoxLayout(scrollContent_);
    layout->setContentsMargins(design::spacing::lg, design::spacing::sm, design::spacing::lg, design::spacing::lg);
    layout->setSpacing(design::spacing::md);
    scrollArea_->setWidget(scrollContent_);

    // ------------------------------------------------------------------------
    // Compact Header
    // ------------------------------------------------------------------------
    hero_ = new ArtworkBackdrop(QStringLiteral(":/artwork/dashboard_landscape.jpg"), false);
    hero_->setParent(scrollContent_);
    hero_->setObjectName(QStringLiteral("dashboardHero"));
    hero_->setFixedHeight(68);
    auto *heroRow = new QHBoxLayout(hero_);
    heroRow->setContentsMargins(20, 8, 14, 8);
    heroRow->setSpacing(12);
    auto *heading = new QVBoxLayout;
    heading->setSpacing(1);
    heading->addStretch();
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(10);
    titleRow->addWidget(label(tr("Dashboard"), "heading", hero_));
    freshnessBadge_ = new StatusBadge(tr("No server"), NoticeTone::Muted, hero_);
    freshnessBadge_->setObjectName(QStringLiteral("dashboardFreshnessBadge"));
    titleRow->addWidget(freshnessBadge_);
    backupBadge_ = new StatusBadge(tr("Backups: —"), NoticeTone::Muted, hero_);
    backupBadge_->setObjectName(QStringLiteral("dashboardBackupReadinessBadge"));
    backupBadge_->setCursor(Qt::PointingHandCursor);
    backupBadge_->setToolTip(tr("Click to open Worlds & Backups"));
    backupBadge_->installEventFilter(this);
    titleRow->addWidget(backupBadge_);
    titleRow->addStretch();
    heading->addLayout(titleRow);
    heading->addStretch();
    heroRow->addLayout(heading, 1);

    healthReportBtn_ = new ActionButton(tr("Health Report"), QStringLiteral("performance"));
    healthReportBtn_->setParent(hero_);
    healthReportBtn_->setObjectName(QStringLiteral("dashboardHealthReportButton"));
    healthReportBtn_->setToolTip(tr("Open live server health summary and sanitized troubleshooting export"));
    connect(healthReportBtn_, &QPushButton::clicked, this, [this] {
        if (healthReportRequested) healthReportRequested();
    });
    heroRow->addWidget(healthReportBtn_, 0, Qt::AlignVCenter);

    customizeBtn_ = new ActionButton(tr("Customize"), QStringLiteral("settings"));
    customizeBtn_->setParent(hero_);
    customizeBtn_->setObjectName(QStringLiteral("dashboardCustomizeButton"));
    auto *customMenu = new QMenu(customizeBtn_);
    const auto addToggle = [&](const QString &title, const QString &key, bool def) {
        auto *act = customMenu->addAction(title);
        act->setCheckable(true);
        act->setChecked(QSettings().value(QStringLiteral("dashboard/") + key, def).toBool());
        connect(act, &QAction::toggled, this, [this, key](bool on) {
            QSettings().setValue(QStringLiteral("dashboard/") + key, on);
            applyLayoutPreferences();
        });
        return act;
    };
    auto *actMetrics = addToggle(tr("Show KPI cards"), QStringLiteral("showMetrics"), true);
    auto *actQuick = addToggle(tr("Show quick actions"), QStringLiteral("showQuickActions"), true);
    auto *actGraph = addToggle(tr("Show performance graph"), QStringLiteral("showGraph"), true);
    auto *actPlayers = addToggle(tr("Show players overview"), QStringLiteral("showPlayers"), true);
    auto *actActivity = addToggle(tr("Show recent activity"), QStringLiteral("showActivity"), true);
    auto *actConsole = addToggle(tr("Show live console preview"), QStringLiteral("showConsole"), true);
    customMenu->addSeparator();
    customMenu->addAction(tr("Restore default layout"), this,
                          [this, actMetrics, actQuick, actGraph, actPlayers, actActivity, actConsole] {
        resetLayoutPreferences();
        actMetrics->setChecked(true);
        actQuick->setChecked(true);
        actGraph->setChecked(true);
        actPlayers->setChecked(true);
        actActivity->setChecked(true);
        actConsole->setChecked(true);
    });
    customizeBtn_->setMenu(customMenu);
    heroRow->addWidget(customizeBtn_, 0, Qt::AlignVCenter);
    layout->addWidget(hero_);

    // ------------------------------------------------------------------------
    // Onboarding Welcome Card (when no server is selected)
    // ------------------------------------------------------------------------
    welcomeCard_ = panel("card", scrollContent_);
    welcomeCard_->setObjectName(QStringLiteral("dashboardWelcomeCard"));
    auto *welcomeLay = new QVBoxLayout(welcomeCard_);
    welcomeLay->setContentsMargins(28, 28, 28, 28);
    welcomeLay->setSpacing(12);
    auto *welcomeTitle = label(tr("Welcome to Endstone Manager"), "heading", welcomeCard_);
    auto *welcomeSub = label(tr("Create your first Minecraft Bedrock server, import an existing installation, or pick a server to monitor live health, players, and performance."), "heroSubtitle", welcomeCard_);
    welcomeSub->setWordWrap(true);
    welcomeLay->addWidget(welcomeTitle);
    welcomeLay->addWidget(welcomeSub);
    auto *welcomeActions = new QHBoxLayout;
    welcomeActions->setSpacing(10);
    auto *wCreate = new ActionButton(tr("Create Server"), QStringLiteral("start"), true);
    wCreate->setParent(welcomeCard_);
    wCreate->setObjectName(QStringLiteral("welcomeCreateServerButton"));
    auto *wImport = new ActionButton(tr("Import Existing Server"), QStringLiteral("files"));
    wImport->setParent(welcomeCard_);
    wImport->setObjectName(QStringLiteral("welcomeImportServerButton"));
    auto *wServers = new ActionButton(tr("Open Servers"), QStringLiteral("servers"));
    wServers->setParent(welcomeCard_);
    wServers->setObjectName(QStringLiteral("welcomeOpenServersButton"));
    auto *wGuide = new ActionButton(tr("Setup Guide"), QStringLiteral("search"));
    wGuide->setParent(welcomeCard_);
    wGuide->setObjectName(QStringLiteral("welcomeSetupGuideButton"));
    connect(wCreate, &QPushButton::clicked, this, [this] {
        if (createServerRequested) createServerRequested();
        else if (serversRequested) serversRequested();
    });
    connect(wImport, &QPushButton::clicked, this, [this] {
        if (importServerRequested) importServerRequested();
        else if (serversRequested) serversRequested();
    });
    connect(wServers, &QPushButton::clicked, this, [this] { if (serversRequested) serversRequested(); });
    connect(wGuide, &QPushButton::clicked, this, [this] {
        QMessageBox::information(this, tr("Getting Started"),
            tr("1. Click Create Server for guided Endstone or LeviLamina setup.\n"
               "2. Optionally enable Manager Companion for live TPS, MSPT, and player tracking.\n"
               "3. Configure UDP port rules in Network Doctor if friends will join over LAN or Internet.\n"
               "4. Manage plugins, add-ons, and updates directly from Content and Settings → Updates."));
    });
    for (auto *wb : {wCreate, wImport, wServers, wGuide}) {
        quickButtons_.push_back(wb);
        welcomeActions->addWidget(wb);
    }
    welcomeActions->addStretch();
    welcomeLay->addLayout(welcomeActions);
    layout->addWidget(welcomeCard_);

    // ------------------------------------------------------------------------
    // Phoenix v2.0 Server Hero Banner (purple glow + color-coded power + quick command)
    // ------------------------------------------------------------------------
    serverCard_ = panel("phoenixHeroCard", scrollContent_);
    serverCard_->setObjectName(QStringLiteral("phoenixHeroCard"));
    serverLayout_ = new QGridLayout(serverCard_);
    serverLayout_->setContentsMargins(18, 14, 18, 14);
    serverLayout_->setHorizontalSpacing(14);
    serverLayout_->setVerticalSpacing(10);

    serverIdentityWrap_ = new QWidget(serverCard_);
    auto *idRow = new QHBoxLayout(serverIdentityWrap_);
    idRow->setContentsMargins(0, 0, 0, 0);
    idRow->setSpacing(12);

    auto *tile = panel("serverMark", serverIdentityWrap_);
    tile->setFixedSize(44, 44);
    auto *tileLayout = new QHBoxLayout(tile);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    serverIcon_ = label({}, nullptr, tile);
    tileLayout->addWidget(serverIcon_, 0, Qt::AlignCenter);
    idRow->addWidget(tile);

    auto *identityCol = new QVBoxLayout;
    identityCol->setSpacing(2);
    auto *nameRow = new QHBoxLayout;
    nameRow->setSpacing(8);
    name_ = label({}, "serverName", serverIdentityWrap_);
    name_->setTextFormat(Qt::PlainText);
    name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    nameRow->addWidget(name_, 1);
    dot_ = new StatusDot(serverIdentityWrap_);
    status_ = label({}, "smallStrong", serverIdentityWrap_);
    status_->setObjectName(QStringLiteral("dashboardStatus"));
    dot_->hide();
    status_->hide();
    identityCol->addLayout(nameRow);

    auto *metaRow = new QHBoxLayout;
    metaRow->setSpacing(6);
    address_ = label({}, "caption", serverIdentityWrap_);
    address_->setTextFormat(Qt::PlainText);
    metaRow->addWidget(address_);
    copyAddress_ = iconButton(QStringLiteral("files"), tr("Copy server address"), theme_.muted);
    copyAddress_->setParent(serverIdentityWrap_);
    copyAddress_->setFixedSize(22, 20);
    metaRow->addWidget(copyAddress_);
    versions_ = label({}, "caption", serverIdentityWrap_);
    versions_->setTextFormat(Qt::PlainText);
    versions_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    versions_->hide();
    metaRow->addWidget(versions_, 1);
    connect(copyAddress_, &QToolButton::clicked, this, [this] {
        if (server_) {
            QApplication::clipboard()->setText(server_->definition().addressWithPort());
            if (notify) notify(tr("Server address copied"));
        }
    });
    identityCol->addLayout(metaRow);
    idRow->addLayout(identityCol, 1);

    serverActionsWrap_ = new QWidget(serverCard_);
    auto *rightHeroCol = new QVBoxLayout(serverActionsWrap_);
    rightHeroCol->setContentsMargins(0, 0, 0, 0);
    rightHeroCol->setSpacing(8);
    auto *actionRow = new QHBoxLayout;
    actionRow->setContentsMargins(0, 0, 0, 0);
    actionRow->setSpacing(7);
    actions_ = {new ActionButton(tr("START"), QStringLiteral("start"), true),
                new ActionButton(tr("STOP"), QStringLiteral("stop")),
                new ActionButton(tr("RESTART"), QStringLiteral("restart")),
                new ActionButton(tr("FORCE STOP"), QStringLiteral("force")),
                new ActionButton(tr("Open console"), QStringLiteral("send"))};
    actions_[0]->setVariant(ActionButton::Variant::Primary);
    actions_[1]->setVariant(ActionButton::Variant::Destructive);
    actions_[2]->setVariant(ActionButton::Variant::Warning);
    actions_[3]->setVariant(ActionButton::Variant::Destructive);
    const char *actionNames[] = {"startServer", "stopServer", "restartServer", "forceStopServer"};
    for (int i = 0; i < 4; ++i) {
        actions_[i]->setParent(serverActionsWrap_);
        actions_[i]->setObjectName(QString::fromLatin1(actionNames[i]));
        actionRow->addWidget(actions_[i]);
    }
    rightHeroCol->addLayout(actionRow);

    heroCommand_ = new QLineEdit(serverActionsWrap_);
    heroCommand_->setObjectName(QStringLiteral("heroQuickCommand"));
    heroCommand_->setPlaceholderText(tr(">_  Run server command..."));
    heroCommand_->setClearButtonEnabled(true);
    connect(heroCommand_, &QLineEdit::returnPressed, this, [this] {
        const QString cmd = heroCommand_->text().trimmed();
        if (cmd.isEmpty()) return;
        if (server_ && server_->running()) {
            server_->submitCommand(cmd);
            activity(tr("Executed command: %1").arg(cmd), NoticeTone::Info, tr("CONSOLE"));
            heroCommand_->clear();
        } else if (notify) {
            notify(tr("Start the server before sending commands."));
        }
    });
    rightHeroCol->addWidget(heroCommand_);

    serverLayout_->addWidget(serverIdentityWrap_, 0, 0);
    serverLayout_->addWidget(serverActionsWrap_, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
    serverLayout_->setColumnStretch(0, 1);
    connect(actions_[0], &QPushButton::clicked, this, [this] { if (server_) server_->start(); });
    connect(actions_[1], &QPushButton::clicked, this, [this] { if (server_) server_->stop(); });
    connect(actions_[2], &QPushButton::clicked, this, [this] { if (server_) server_->restart(); });
    connect(actions_[3], &QPushButton::clicked, this, [this] {
        if (forceStopRequested) forceStopRequested();
    });
    layout->addWidget(serverCard_);

    // ------------------------------------------------------------------------
    // Telemetry Notice
    // ------------------------------------------------------------------------
    telemetryNotice_ = new InlineNotice(NoticeTone::Info, scrollContent_);
    telemetryNotice_->setObjectName(QStringLiteral("dashboardTelemetryNotice"));
    telemetryNotice_->hide();
    layout->addWidget(telemetryNotice_);

    // ------------------------------------------------------------------------
    // Phoenix v2.0 2-Column Operations Layout:
    //   LEFT (~66%): 2x3 KPI Cards (ring + sparklines) + Performance & History
    //   RIGHT (~34%): Health & Alerts + Players + Activity Log + Quick Actions
    // ------------------------------------------------------------------------
    overviewGridWrap_ = new QWidget(scrollContent_);
    overviewGrid_ = new QGridLayout(overviewGridWrap_);
    overviewGrid_->setContentsMargins(0, 0, 0, 0);
    overviewGrid_->setSpacing(12);

    leftColumn_ = new QWidget(overviewGridWrap_);
    leftColumn_->setMinimumWidth(0);
    auto *leftLay = new QVBoxLayout(leftColumn_);
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(12);

    metricGridWrap_ = new QWidget(leftColumn_);
    metricGrid_ = new QGridLayout(metricGridWrap_);
    metricGrid_->setContentsMargins(0, 0, 0, 0);
    metricGrid_->setSpacing(10);

    const struct {
        const char *icon;
        QString title;
        QString detail;
    } kpiDefs[6] = {
        {"players", tr("Online Players"), tr("Local Bedrock Query")},
        {"performance", tr("Ticks Per Second (TPS)"), tr("20 TPS target")},
        {"clock", tr("Tick Budget (MSPT)"), tr("of 50ms budget")},
        {"cpu", tr("CPU Usage"), tr("Process: BDS + Endstone")},
        {"memory", tr("RAM Memory"), tr("Resident memory")},
        {"clock", tr("Uptime & Network"), tr("Since last start")},
    };
    const std::function<void()> kpiClicks[6] = {
        [this] { if (playersRequested) playersRequested(); },
        [this] { if (performanceRequested) performanceRequested(); },
        [this] { if (performanceRequested) performanceRequested(); },
        [this] { if (performanceRequested) performanceRequested(); },
        [this] { if (performanceRequested) performanceRequested(); },
        [this] { if (consoleRequested) consoleRequested(); },
    };
    for (int i = 0; i < 6; ++i) {
        auto *card = new DashboardKpiCard(QString::fromLatin1(kpiDefs[i].icon), kpiDefs[i].title, kpiDefs[i].detail, metricGridWrap_);
        card->setObjectName(QStringLiteral("dashboardKpi_%1").arg(i));
        card->setInteractive(true, kpiClicks[i]);
        if (i == 0) card->setVisualMode(DashboardKpiCard::VisualMode::Ring);
        else if (i == 1) card->setVisualMode(DashboardKpiCard::VisualMode::LineSparkline);
        else if (i == 3) card->setVisualMode(DashboardKpiCard::VisualMode::BarSparkline);
        kpiCards_[i] = card;
        metricGrid_->addWidget(card, i / 3, i % 3);
    }
    for (int c = 0; c < 3; ++c)
        metricGrid_->setColumnStretch(c, 1);
    kpiColumns_ = 3;
    leftLay->addWidget(metricGridWrap_);

    auto *performance = panel("dashboardPerformanceCard", leftColumn_);
    performance_ = performance;
    performance_->setObjectName(QStringLiteral("dashboardPerformanceCard"));
    auto *performanceLayout = new QVBoxLayout(performance);
    performanceLayout->setContentsMargins(16, 13, 16, 12);
    performanceLayout->setSpacing(8);

    perfHeadLayout_ = new QGridLayout;
    perfHeadLayout_->setContentsMargins(0, 0, 0, 0);
    perfHeadLayout_->setHorizontalSpacing(8);
    perfHeadLayout_->setVerticalSpacing(6);

    perfTitleWrap_ = new QWidget(performance);
    auto *performanceTitle = new QVBoxLayout(perfTitleWrap_);
    performanceTitle->setContentsMargins(0, 0, 0, 0);
    performanceTitle->setSpacing(2);
    performanceTitle->addWidget(label(tr("Performance & History"), "section", perfTitleWrap_));
    sampleStatus_ = label({}, "caption", perfTitleWrap_);
    performanceTitle->addWidget(sampleStatus_);

    perfControlsWrap_ = new QWidget(performance);
    perfControlsGrid_ = new QGridLayout(perfControlsWrap_);
    perfControlsGrid_->setContentsMargins(0, 0, 0, 0);
    perfControlsGrid_->setHorizontalSpacing(7);
    perfControlsGrid_->setVerticalSpacing(6);

    metric_ = new QComboBox(perfControlsWrap_);
    metric_->setObjectName(QStringLiteral("dashboardMetric"));
    metric_->setAccessibleName(tr("Graph metric"));
    metric_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    metric_->setMinimumWidth(148);
    metric_->addItems({tr("CPU + memory"), tr("CPU"), tr("Memory"), tr("Process I/O"), tr("Process count"),
        tr("TPS"), tr("MSPT"), tr("Online players"), tr("Tick usage"), tr("Player ping")});
    range_ = new QComboBox(perfControlsWrap_);
    range_->setObjectName(QStringLiteral("dashboardRange"));
    range_->setAccessibleName(tr("Graph time range"));
    range_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    range_->setMinimumWidth(154);
    range_->addItem(tr("Last 60 seconds"), 60);
    range_->addItem(tr("Last 5 minutes"), 300);
    range_->addItem(tr("Last 15 minutes"), 900);
    range_->addItem(tr("Last 30 minutes"), 1800);
    range_->addItem(tr("Last hour"), 3600);
    range_->setCurrentIndex(range_->findData(monitor_.preferences().range));
    // Segmented pill toggles matching concept image (backed by hidden combo boxes for full compatibility)
    auto *rangeGroup = new QFrame(perfControlsWrap_);
    rangeGroup_ = rangeGroup;
    rangeGroup->setObjectName(QStringLiteral("segmentedGroup"));
    auto *rLay = new QHBoxLayout(rangeGroup);
    rLay->setContentsMargins(2, 2, 2, 2);
    rLay->setSpacing(2);
    auto *r15 = new QPushButton(tr("Last 15m"), rangeGroup);
    auto *r1h = new QPushButton(tr("Last 1h"), rangeGroup);
    auto *rLive = new QPushButton(tr("Real-time"), rangeGroup);
    for (auto *b : {r15, r1h, rLive}) {
        b->setObjectName(QStringLiteral("segmentedPill"));
        b->setCursor(Qt::PointingHandCursor);
        rLay->addWidget(b);
    }
    auto syncRangePills = [this, r15, r1h, rLive](int sec) {
        r15->setProperty("activePill", sec == 900);
        r1h->setProperty("activePill", sec == 3600);
        rLive->setProperty("activePill", sec <= 300);
        for (auto *b : {r15, r1h, rLive}) { b->style()->unpolish(b); b->style()->polish(b); }
    };
    connect(r15, &QPushButton::clicked, this, [this, syncRangePills] { range_->setCurrentIndex(range_->findData(900)); syncRangePills(900); });
    connect(r1h, &QPushButton::clicked, this, [this, syncRangePills] { range_->setCurrentIndex(range_->findData(3600)); syncRangePills(3600); });
    connect(rLive, &QPushButton::clicked, this, [this, syncRangePills] { range_->setCurrentIndex(range_->findData(60)); syncRangePills(60); });
    syncRangePills(range_->currentData().toInt());

    auto *metricGroup = new QFrame(perfControlsWrap_);
    metricGroup_ = metricGroup;
    metricGroup->setObjectName(QStringLiteral("segmentedGroup"));
    auto *mLay = new QHBoxLayout(metricGroup);
    mLay->setContentsMargins(2, 2, 2, 2);
    mLay->setSpacing(2);
    auto *mCpuMem = new QPushButton(tr("CPU + Memory"), metricGroup);
    auto *mTps = new QPushButton(tr("TPS && MSPT"), metricGroup);
    auto *mIo = new QPushButton(tr("I/O Traffic"), metricGroup);
    for (auto *b : {mCpuMem, mTps, mIo}) {
        b->setObjectName(QStringLiteral("segmentedPill"));
        b->setCursor(Qt::PointingHandCursor);
        mLay->addWidget(b);
    }
    auto syncMetricPills = [this, mCpuMem, mTps, mIo](int idx) {
        mCpuMem->setProperty("activePill", idx == 0);
        mTps->setProperty("activePill", idx == 5 || idx == 6);
        mIo->setProperty("activePill", idx == 3);
        for (auto *b : {mCpuMem, mTps, mIo}) { b->style()->unpolish(b); b->style()->polish(b); }
    };
    connect(mCpuMem, &QPushButton::clicked, this, [this, syncMetricPills] { metric_->setCurrentIndex(0); syncMetricPills(0); });
    connect(mTps, &QPushButton::clicked, this, [this, syncMetricPills] { metric_->setCurrentIndex(5); syncMetricPills(5); });
    connect(mIo, &QPushButton::clicked, this, [this, syncMetricPills] { metric_->setCurrentIndex(3); syncMetricPills(3); });
    syncMetricPills(metric_->currentIndex());

    performancePage_ = new ActionButton(tr("Details"), QStringLiteral("performance"));
    performancePage_->setParent(perfControlsWrap_);
    performancePage_->setToolTip(tr("Open Server Performance"));
    connect(performancePage_, &QPushButton::clicked, this, [this] {
        if (performanceRequested) performanceRequested();
    });
    metric_->hide();
    range_->hide();
    perfControlsGrid_->addWidget(rangeGroup_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    perfControlsGrid_->addWidget(metricGroup_, 0, 1, Qt::AlignLeft | Qt::AlignVCenter);
    perfControlsGrid_->addWidget(performancePage_, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
    perfControlsGrid_->setColumnStretch(3, 1);
    perfCtrlRows_ = 1;
    perfHeadLayout_->addWidget(perfTitleWrap_, 0, 0);
    perfHeadLayout_->addWidget(perfControlsWrap_, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
    perfHeadLayout_->setColumnStretch(0, 1);
    performanceLayout->addLayout(perfHeadLayout_);

    gameplayValues_ = label({}, "caption", performance);
    gameplayValues_->setObjectName(QStringLiteral("dashboardGameplayReadings"));
    gameplayValues_->setWordWrap(true);
    performanceLayout->addWidget(gameplayValues_);

    graph_ = new PerformanceGraph(performance);
    graph_->setMinimumHeight(230);
    performanceLayout->addWidget(graph_, 1);

    auto *detailsBar = new QHBoxLayout;
    detailsBar->setSpacing(7);
    more_ = new ActionButton(tr("Resource details"), QStringLiteral("configuration"));
    more_->setParent(performance);
    refreshDisk_ = new ActionButton(tr("Scan storage"), QStringLiteral("files"));
    refreshDisk_->setParent(performance);
    alerts_ = new ActionButton(tr("Alerts"), QStringLiteral("settings"));
    alerts_->setParent(performance);
    export_ = new ActionButton(tr("Export"), QStringLiteral("send"));
    export_->setParent(performance);
    detailsBar->addWidget(more_);
    detailsBar->addStretch();
    detailsBar->addWidget(refreshDisk_);
    detailsBar->addWidget(alerts_);
    detailsBar->addWidget(export_);
    performanceLayout->addLayout(detailsBar);

    details_ = new QWidget(performance);
    auto *detailRows = new QVBoxLayout(details_);
    detailRows->setContentsMargins(6, 4, 6, 4);
    detailRows->setSpacing(4);
    resourceDetails_ = label({}, "caption", details_);
    hostDetails_ = label({}, "caption", details_);
    storageDetails_ = label({}, "caption", details_);
    healthDetails_ = label({}, "caption", details_);
    for (auto *row : {resourceDetails_, hostDetails_, storageDetails_, healthDetails_}) {
        row->setWordWrap(true);
        detailRows->addWidget(row);
    }
    performanceLayout->addWidget(details_);
    details_->hide();
    leftLay->addWidget(performance_, 1);

    // Right column: Health & Alerts, Players, Live Activity Log, Quick Actions & Tools (2×3)
    sidePanels_ = new QWidget(overviewGridWrap_);
    sidePanels_->setMinimumWidth(0);
    auto *aside = new QVBoxLayout(sidePanels_);
    aside->setContentsMargins(0, 0, 0, 0);
    aside->setSpacing(12);

    alertList_ = new DashboardAlertList(sidePanels_);
    alertList_->setObjectName(QStringLiteral("dashboardAlertList"));
    aside->addWidget(alertList_);

    playerRoster_ = new DashboardPlayerRoster(sidePanels_);
    playerRoster_->setObjectName(QStringLiteral("dashboardPlayerRoster"));
    playerRoster_->openPlayersRequested = [this] { if (playersRequested) playersRequested(); };
    aside->addWidget(playerRoster_);

    activityFeed_ = new DashboardActivityFeed(sidePanels_);
    activityFeed_->setObjectName(QStringLiteral("dashboardActivityFeed"));
    aside->addWidget(activityFeed_, 1);

    // Move Quick Actions & Tools 2×3 tile grid to the RIGHT column (Item 10)
    quickActionsBar_ = panel("card", sidePanels_);
    quickActionsBar_->setObjectName(QStringLiteral("dashboardQuickActions"));
    auto *qaOuter = new QVBoxLayout(quickActionsBar_);
    qaOuter->setContentsMargins(14, 12, 14, 12);
    qaOuter->setSpacing(8);
    qaOuter->addWidget(label(tr("Quick Actions & Tools"), "section", quickActionsBar_));
    quickGrid_ = new QGridLayout;
    quickGrid_->setContentsMargins(0, 0, 0, 0);
    quickGrid_->setSpacing(7);
    auto addQuick = [&](const QString &text, const QString &icon, const char *objName, std::function<void()> cb) {
        auto *btn = new QPushButton(text, quickActionsBar_);
        btn->setObjectName(QString::fromLatin1(objName));
        btn->setProperty("quickTile", true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setIcon(interfaceIcon(icon, theme_.accent, 16));
        btn->setIconSize(QSize(16, 16));
        btn->setMinimumWidth(0);
        btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        btn->setMinimumHeight(40);
        connect(btn, &QPushButton::clicked, this, [cb = std::move(cb)] { if (cb) cb(); });
        quickGrid_->addWidget(btn, quickTileButtons_.size() / 3, quickTileButtons_.size() % 3);
        quickTileButtons_.append(btn);
    };
    addQuick(tr("World Backup"), QStringLiteral("worlds"), "quickActionWorlds", [this] { if (worldsRequested) worldsRequested(); });
    addQuick(tr("Plugins"), QStringLiteral("plugins"), "quickActionContent", [this] { if (contentRequested) contentRequested(); });
    addQuick(tr("Players"), QStringLiteral("players"), "quickActionPlayers", [this] { if (playersRequested) playersRequested(); });
    addQuick(tr("Console"), QStringLiteral("console"), "quickActionConsole", [this] { if (consoleRequested) consoleRequested(); });
    addQuick(tr("Config"), QStringLiteral("configuration"), "quickActionConfig", [this] { if (configurationRequested) configurationRequested(); });
    addQuick(tr("Performance"), QStringLiteral("performance"), "quickActionPerformance", [this] { if (performanceRequested) performanceRequested(); });
    qaOuter->addLayout(quickGrid_);
    aside->addWidget(quickActionsBar_);

    overviewGrid_->addWidget(leftColumn_, 0, 0);
    overviewGrid_->addWidget(sidePanels_, 0, 1);
    overviewGrid_->setColumnStretch(0, 3);
    overviewGrid_->setColumnStretch(1, 2);
    overviewColumns_ = 2;
    layout->addWidget(overviewGridWrap_);

    // ------------------------------------------------------------------------
    // Live Console Preview (collapsible)
    // ------------------------------------------------------------------------
    consoleSection_ = new ExpandableSection(tr("Live Console Preview"), false, scrollContent_);
    consoleSection_->setObjectName(QStringLiteral("dashboardConsoleSection"));
    auto *terminalLayout = consoleSection_->bodyLayout();
    terminalLayout->setContentsMargins(4, 4, 4, 4);
    consoleHeadGrid_ = new QGridLayout;
    consoleHeadGrid_->setContentsMargins(0, 0, 0, 0);
    consoleHeadGrid_->setSpacing(7);
    clearPreview_ = new ActionButton(tr("Clear"), QStringLiteral("trash"));
    clearPreview_->setParent(consoleSection_);
    exportConsole_ = new ActionButton(tr("Export logs"), QStringLiteral("send"));
    exportConsole_->setParent(consoleSection_);
    openConfig_ = new ActionButton(tr("Configuration"), QStringLiteral("configuration"));
    openConfig_->setParent(consoleSection_);
    openConfig_->setObjectName(QStringLiteral("dashboardQuickConfig"));
    openContent_ = new ActionButton(tr("Content"), QStringLiteral("plugins"));
    openContent_->setParent(consoleSection_);
    openContent_->setObjectName(QStringLiteral("dashboardQuickContent"));
    moreMenuButton_ = new ActionButton(tr("More"), QStringLiteral("settings"));
    moreMenuButton_->setParent(consoleSection_);
    moreMenuButton_->setObjectName(QStringLiteral("dashboardMoreMenu"));
    auto *moreMenu = new QMenu(moreMenuButton_);
    moreMenu->addAction(tr("Open server folder"), this, [this] {
        if (server_)
            QDesktopServices::openUrl(QUrl::fromLocalFile(server_->definition().directory));
    });
    moreMenu->addAction(tr("Advanced file browser…"), this, [this] {
        if (filesRequested) filesRequested();
    });
    moreMenu->addAction(tr("Companion settings…"), this, [this] {
        if (companionRequested) companionRequested();
    });
    moreMenu->addAction(tr("Network Doctor…"), this, [this] {
        if (networkDoctorRequested) networkDoctorRequested();
    });
    moreMenu->addAction(tr("Alert thresholds…"), this, [this] {
        if (server_ && configureAlerts) configureAlerts(server_->definition().id);
    });
    moreMenu->addAction(tr("Open Server Performance"), this, [this] {
        if (performanceRequested) performanceRequested();
    });
    moreMenuButton_->setMenu(moreMenu);
    actions_[4]->setParent(consoleSection_);
    connect(openConfig_, &QPushButton::clicked, this, [this] { if (configurationRequested) configurationRequested(); });
    connect(openContent_, &QPushButton::clicked, this, [this] { if (contentRequested) contentRequested(); });
    consoleBarButtons_ = {clearPreview_, exportConsole_, openConfig_, openContent_, moreMenuButton_, actions_[4]};
    for (int i = 0; i < consoleBarButtons_.size(); ++i)
        consoleHeadGrid_->addWidget(consoleBarButtons_[i], i / 3, i % 3);
    connect(actions_[4], &QPushButton::clicked, this, [this] {
        if (consoleRequested) consoleRequested();
    });
    terminalLayout->addLayout(consoleHeadGrid_);
    console_ = new ConsolePanel(true, consoleSection_);
    terminalLayout->addWidget(console_);
    layout->addWidget(consoleSection_);
    layout->addStretch();

    // ------------------------------------------------------------------------
    // Connections & Coalescing
    // ------------------------------------------------------------------------
    connect(more_, &QPushButton::clicked, this, [this] {
        const bool show = details_->isHidden();
        if (show) {
            updateResources(false);
            AnimationEngine::instance().animateHeight(
                details_, 0, qMax(1, details_->sizeHint().height()), true,
                MotionController::Scope::Expandable, design::motion::expandableMs, QStringLiteral("detailsHeight"));
        } else {
            AnimationEngine::instance().animateHeight(
                details_, qMax(1, details_->height()), 0, true,
                MotionController::Scope::Expandable, design::motion::expandableMs, QStringLiteral("detailsHeight"));
        }
    });
    connect(refreshDisk_, &QPushButton::clicked, this, [this] {
        if (server_) monitor_.refreshDisk(server_->definition().id);
    });
    connect(alerts_, &QPushButton::clicked, this, [this] {
        if (server_ && configureAlerts) configureAlerts(server_->definition().id);
    });
    connect(export_, &QPushButton::clicked, this, &Dashboard::exportResources);
    connect(metric_, &QComboBox::currentIndexChanged, this, [this] { updateResources(true); });
    connect(range_, &QComboBox::currentIndexChanged, this, [this] { updateResources(true); });
    connect(clearPreview_, &QPushButton::clicked, this, [this] { console_->clearPreview(); });
    connect(exportConsole_, &QPushButton::clicked, this, [this] {
        if (!server_) return;
        const auto path = QFileDialog::getSaveFileName(this, tr("Export console logs"), QStringLiteral("console.txt"), tr("Text (*.txt);;JSON (*.json)"));
        if (path.isEmpty() || !server_) return;
        const auto &buffer = server_->logs();
        const QList<LogPtr> entries(buffer.begin(), buffer.end());
        auto *watcher = new QFutureWatcher<QString>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
            if (notify) notify(watcher->result().isEmpty() ? tr("Logs exported") : watcher->result());
            watcher->deleteLater();
        });
        watcher->setFuture(QtConcurrent::run([path, entries] { return exportLogs(path, entries, false); }));
    });

    renderTimer_.setSingleShot(true);
    renderTimer_.setInterval(50);
    connect(&renderTimer_, &QTimer::timeout, this, [this] {
        if (!isVisible() || (!server_ && noServerRendered_)) return;
        updateMetrics();
        updateResources();
    });
    const auto requestRender = [this] {
        if (isVisible() && (server_ || !noServerRendered_) && !renderTimer_.isActive()) renderTimer_.start();
    };
    connect(&monitor_, &MonitoringService::sampled, this, requestRender);
    connect(&monitor_, &MonitoringService::advisory, this, [this](const QString &message) {
        if (server_ && message.startsWith(server_->definition().name + QStringLiteral(" · ")))
            activity(message.section(QStringLiteral(" · "), 1), NoticeTone::Warning, QStringLiteral("alert"));
    });
    connect(&monitor_, &MonitoringService::gameplaySampled, this, [this, requestRender](const QString &id) {
        if (server_ && server_->definition().id == id) requestRender();
    });
    connect(&monitor_, &MonitoringService::storageChanged, this, &Dashboard::updateStorage);
    connect(&monitor_, &MonitoringService::preferencesChanged, this, [this] {
        const QSignalBlocker block(range_);
        range_->setCurrentIndex(range_->findData(monitor_.preferences().range));
        updateResources(true);
    });

    counters_.setStartValue(0.0);
    counters_.setEndValue(1.0);
    counters_.setDuration(design::motion::counterMs);
    counters_.setEasingCurve(design::motion::standardEase);
    connect(&counters_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const double t = value.toDouble();
        for (std::size_t i = 0; i < targets_.size(); ++i)
            displayed_[i] = targets_[i] && from_[i] ? std::optional(std::lerp(*from_[i], *targets_[i], t)) : targets_[i];
        renderCounters(displayed_[0].value_or(0), displayed_[1].value_or(0),
                       displayed_[2].value_or(0), displayed_[3].value_or(0));
    });

    updateStatus();
    applyLayoutPreferences();
}

void Dashboard::applyLayoutPreferences()
{
    const bool hasServer = server_ != nullptr;
    if (welcomeCard_) welcomeCard_->setVisible(!hasServer);
    if (serverCard_) serverCard_->setVisible(hasServer);
    if (!hasServer) {
        if (telemetryNotice_) telemetryNotice_->hide();
        if (metricGridWrap_) metricGridWrap_->hide();
        if (quickActionsBar_) quickActionsBar_->hide();
        if (overviewGridWrap_) overviewGridWrap_->hide();
        if (consoleSection_) consoleSection_->hide();
        return;
    }
    const QSettings s;
    const bool showMetrics = s.value(QStringLiteral("dashboard/showMetrics"), true).toBool();
    const bool showQuick = s.value(QStringLiteral("dashboard/showQuickActions"), true).toBool();
    const bool showGraph = s.value(QStringLiteral("dashboard/showGraph"), true).toBool();
    const bool showPlayers = s.value(QStringLiteral("dashboard/showPlayers"), true).toBool();
    const bool showActivity = s.value(QStringLiteral("dashboard/showActivity"), true).toBool();
    const bool showConsole = s.value(QStringLiteral("dashboard/showConsole"), true).toBool();
    if (metricGridWrap_) metricGridWrap_->setVisible(showMetrics);
    if (quickActionsBar_) quickActionsBar_->setVisible(showQuick);
    if (performance_) performance_->setVisible(showGraph);
    if (playerRoster_) playerRoster_->setVisible(showPlayers);
    if (activityFeed_) activityFeed_->setVisible(showActivity);
    if (overviewGridWrap_) overviewGridWrap_->setVisible(true);
    if (consoleSection_) consoleSection_->setVisible(showConsole);
}

void Dashboard::resetLayoutPreferences()
{
    {
        QSettings s;
        s.beginGroup(QStringLiteral("dashboard"));
        s.remove(QStringLiteral("showMetrics"));
        s.remove(QStringLiteral("showQuickActions"));
        s.remove(QStringLiteral("showGraph"));
        s.remove(QStringLiteral("showPlayers"));
        s.remove(QStringLiteral("showActivity"));
        s.remove(QStringLiteral("showConsole"));
        s.endGroup();
        s.sync();
    }
    applyLayoutPreferences();
}

void Dashboard::setServer(ServerProcess *server)
{
    if (server_ != server) {
        switched_ = true;
        entrancePlayed_ = false;
        noServerRendered_ = false;
        lastEmptyGraphKey_.clear();
        if (server_) {
            disconnect(server_, nullptr, this, nullptr);
            disconnect(&server_->companion(), nullptr, this, nullptr);
            disconnect(&server_->bedrockQuery(), nullptr, this, nullptr);
        }
        server_ = server;
        console_->setServer(server);
        if (server) {
            connect(server, &ServerProcess::stateChanged, this, [this] {
                if (server_->state() == ServerProcess::State::Online)
                    activity(tr("Server started"), NoticeTone::Accent, QStringLiteral("lifecycle"));
                if (server_->state() == ServerProcess::State::Offline)
                    activity(tr("Server stopped"), NoticeTone::Muted, QStringLiteral("lifecycle"));
                if (server_->state() == ServerProcess::State::Crashed)
                    activity(tr("Server exited unexpectedly"), NoticeTone::Error, QStringLiteral("lifecycle"));
                updateStatus();
                updateResources();
            });
            connect(server, &ServerProcess::tick, this, &Dashboard::updateMetrics);
            connect(server, &ServerProcess::metadataChanged, this, &Dashboard::updateStatus);
            connect(&server->companion(), &CompanionConnection::stateChanged, this, &Dashboard::updateMetrics);
            connect(&server->companion(), &CompanionConnection::healthChanged, this, &Dashboard::updateMetrics);
            connect(&server->companion(), &CompanionConnection::snapshotChanged, this, [this] {
                updatePlayerCount();
                updatePlayerRoster();
            });
            connect(&server->companion(), &CompanionConnection::playerCountChanged, this, [this] {
                updatePlayerCount();
                updatePlayerRoster();
            });
            connect(&server->bedrockQuery(), &BedrockQuery::changed, this, [this] {
                updatePlayerCount();
                updatePlayerRoster();
            });
            connect(&server->companion(), &CompanionConnection::playerEvent, this, [this](const QJsonObject &event) {
                const auto kind = event.value(QStringLiteral("event")).toString();
                const auto player = event.value(QStringLiteral("name")).toString().left(64);
                if (!player.isEmpty() && kind == QStringLiteral("join"))
                    activity(tr("%1 joined").arg(player), NoticeTone::Info, QStringLiteral("player"));
                if (!player.isEmpty() && (kind == QStringLiteral("quit") || kind == QStringLiteral("leave")))
                    activity(tr("%1 disconnected").arg(player), NoticeTone::Muted, QStringLiteral("player"));
                updatePlayerCount();
                updatePlayerRoster();
            });
        }
        refreshActivity();
    }
    updateStatus();
    updateResources(switched_);
}

void Dashboard::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    const QSettings settings;
    hero_->setAppearance(theme, settings.value(QStringLiteral("appearance/artwork"), true).toBool()
        && settings.value(QStringLiteral("appearance/banner"), true).toBool()
        && !settings.value(QStringLiteral("appearance/lowResource"), false).toBool());
    if (freshnessBadge_) freshnessBadge_->setAppearance(theme);
    if (backupBadge_) backupBadge_->setAppearance(theme);
    if (healthReportBtn_) healthReportBtn_->setAppearance(theme, animated);
    for (auto *card : kpiCards_) {
        if (card) card->setAppearance(theme, animated);
    }
    copyAddress_->setIcon(interfaceIcon(QStringLiteral("files"), theme.muted));
    for (auto *action : actions_)
        if (action) action->setAppearance(theme, animated);
    auto danger = theme;
    danger.border = theme.error;
    actions_[3]->setAppearance(danger, animated);
    for (auto *button : {more_, refreshDisk_, alerts_, export_, performancePage_, clearPreview_, exportConsole_,
                         openConfig_, openContent_, moreMenuButton_, customizeBtn_}) {
        if (button) button->setAppearance(theme, animated);
    }
    for (auto *qb : quickButtons_)
        if (qb) qb->setAppearance(theme, animated);
    if (consoleSection_) consoleSection_->setAppearance(theme);
    if (alertList_) alertList_->setAppearance(theme, animated);
    if (playerRoster_) playerRoster_->setAppearance(theme, animated);
    if (activityFeed_) activityFeed_->setAppearance(theme, animated);
    if (telemetryNotice_) telemetryNotice_->setAppearance(theme, animated);
    if (graph_) graph_->setAppearance(theme, animated);
    if (console_) console_->setAppearance(theme);
    updateStatus();
    updateResources(true);
}

void Dashboard::updateStatus()
{
    const auto state = server_ ? server_->state() : ServerProcess::State::Offline;
    const QColor color = serverStatusColor(state, theme_);
    dot_->setStatus(color, animated_ && transitionalStatus(state));
    const QString statusText = server_ ? server_->status() : tr("Offline");
    const QString statusTip = server_ ? server_->detail() : QString{};
    if (status_->text() != statusText)
        status_->setText(statusText);
    if (status_->toolTip() != statusTip)
        status_->setToolTip(statusTip);
    if (lastStatusColor_ != color) {
        lastStatusColor_ = color;
        status_->setStyleSheet(QStringLiteral("color: %1; font-weight: 650;").arg(color.name()));
    }
    const bool online = state == ServerProcess::State::Online;
    if (serverCard_->property("online").toBool() != online) {
        serverCard_->setProperty("online", online);
        serverCard_->style()->unpolish(serverCard_);
        serverCard_->style()->polish(serverCard_);
    }
    actions_[0]->setEnabled(server_ && server_->canStart());
    actions_[1]->setEnabled(server_ && (server_->canStop() || (state == ServerProcess::State::Error && server_->running())));
    actions_[2]->setEnabled(server_ && server_->canRestart());
    actions_[3]->setEnabled(server_ && server_->running());
    const QString srvName = server_ ? server_->definition().name : tr("No server selected");
    const QString srvAddr = server_ ? server_->definition().addressWithPort()
        : tr("Create or import a server in Servers.");
    if (name_->text() != srvName) {
        name_->setText(srvName);
        name_->setToolTip(srvName);
    }
    if (address_->text() != srvAddr) {
        address_->setText(srvAddr);
        address_->setToolTip(srvAddr);
    }
    copyAddress_->setEnabled(server_ != nullptr);
    if (!versions_->text().isEmpty())
        versions_->clear();
    const QString iconKey = (server_ ? server_->definition().icon : QString{}) + QLatin1Char('|')
        + theme_.accent.name() + QLatin1Char('|') + QString::number(devicePixelRatioF(), 'f', 2);
    if (lastServerIconKey_ != iconKey) {
        lastServerIconKey_ = iconKey;
        const QSize iconSize(38, 38);
        auto icon = server_ && !server_->definition().icon.isEmpty()
            ? bundledArtwork(server_->definition().icon, iconSize, devicePixelRatioF()) : QPixmap{};
        if (icon.isNull()) icon = bundledArtwork(QStringLiteral(":/artwork/server_default.png"), iconSize, devicePixelRatioF());
        serverIcon_->setPixmap(icon.isNull() ? interfaceIcon(QStringLiteral("servers"), theme_.accent).pixmap(iconSize, devicePixelRatioF()) : icon);
    }
    updateMetrics();
    refreshDisk_->setEnabled(server_ && monitor_.preferences().enabled && monitor_.preferences().disk);
    alerts_->setEnabled(server_ != nullptr);
    export_->setEnabled(server_ && !exporting_);
    if (openConfig_) openConfig_->setEnabled(server_ != nullptr);
    if (openContent_) openContent_->setEnabled(server_ != nullptr);
    if (!server_ || !server_->running()) {
        counters_.stop();
        displayed_ = {};
        targets_ = {};
        renderCounters(0, 0, 0, 0);
    }
    applyLayoutPreferences();
}

void Dashboard::updateMetrics()
{
    const auto *serverData = server_ ? monitor_.data(server_->definition().id) : nullptr;
    const auto *sample = serverData && serverData->gameplaySession == server_->session() && !serverData->gameplayHistory.empty()
        ? &serverData->gameplayHistory.back() : nullptr;
    const bool fresh = sample && server_->companion().supports(QStringLiteral("telemetry")) && monitor_.now() - sample->monotonicMs < 16000;
    const auto *gameplay = fresh ? sample->gameplay.get() : nullptr;
    const auto reading = [](std::optional<double> number, int decimals = 1) {
        return number ? QString::number(*number, 'f', decimals) : QStringLiteral("N/A");
    };

    updatePlayerCount();
    updatePlayerRoster();

    // TPS KPI [1] with status pill + sparkline history
    NoticeTone tpsTone = NoticeTone::Muted;
    QString tpsPill;
    if (gameplay && gameplay->tps) {
        if (*gameplay->tps < 15.0) { tpsTone = NoticeTone::Error; tpsPill = tr("Critical"); }
        else if (*gameplay->tps < 18.0) { tpsTone = NoticeTone::Warning; tpsPill = tr("Degraded"); }
        else { tpsTone = NoticeTone::Accent; tpsPill = tr("Optimal"); }
    }
    kpiCards_[1]->setTone(tpsTone);
    kpiCards_[1]->setStatusPill(tpsPill, tpsTone);
    if (serverData && !serverData->gameplayHistory.empty()) {
        QVector<double> tpsSamples;
        const std::size_t n = serverData->gameplayHistory.size();
        const std::size_t start = n > 24 ? n - 24 : 0;
        for (std::size_t i = start; i < n; ++i) {
            if (serverData->gameplayHistory[i].gameplay && serverData->gameplayHistory[i].gameplay->tps)
                tpsSamples.push_back(*serverData->gameplayHistory[i].gameplay->tps);
        }
        kpiCards_[1]->setSparklineSamples(tpsSamples, 20.0);
    }
    kpiCards_[1]->setValue(gameplay ? tr("%1 / 20.0").arg(reading(gameplay->tps, 1)) : tr("— / 20.0"),
                           gameplay ? tr("Average %1 · Low %2 · Target 20 TPS").arg(reading(gameplay->averageTps, 2), reading(serverData->lowestTps, 2))
                                    : tr("TPS unavailable (requires connected Companion telemetry)"));
    kpiCards_[1]->setDetail(gameplay ? tr("Avg %1 · Low %2").arg(reading(gameplay->averageTps, 1), reading(serverData->lowestTps, 1))
                                     : tr("20 TPS target"));

    // MSPT KPI [2] with status pill
    NoticeTone msptTone = NoticeTone::Muted;
    QString msptPill;
    if (gameplay && gameplay->mspt) {
        if (*gameplay->mspt > 50.0) { msptTone = NoticeTone::Error; msptPill = tr("Over budget"); }
        else if (*gameplay->mspt > 40.0) { msptTone = NoticeTone::Warning; msptPill = tr("Heavy"); }
        else { msptTone = NoticeTone::Accent; msptPill = tr("Excellent"); }
    }
    kpiCards_[2]->setTone(msptTone);
    kpiCards_[2]->setStatusPill(msptPill, msptTone);
    kpiCards_[2]->setValue(gameplay && gameplay->mspt ? tr("%1 ms").arg(reading(gameplay->mspt, 1)) : tr("— ms"),
                           gameplay ? tr("%1 of 50 ms tick budget").arg(formatPercent(gameplay->tickUsage))
                                    : tr("MSPT unavailable (requires connected Companion telemetry)"));
    kpiCards_[2]->setDetail(gameplay ? tr("Peak %1 · of 50ms budget").arg(reading(serverData->peakMspt, 1))
                                     : tr("of 50ms budget"));
    if (gameplay && gameplay->mspt) {
        const QColor barCol = msptTone == NoticeTone::Error ? theme_.error
            : (msptTone == NoticeTone::Warning ? theme_.warning : theme_.accent);
        kpiCards_[2]->setProgress(*gameplay->mspt / 50.0, barCol);
    } else {
        kpiCards_[2]->setProgress(std::nullopt);
    }

    // Uptime & Network KPI [5]
    const bool running = server_ && server_->running();
    kpiCards_[5]->setTone(running ? NoticeTone::Info : NoticeTone::Muted);
    kpiCards_[5]->setValue(server_ && server_->uptime() > 0 ? formatUptime(server_->uptime()) : tr("00:00:00"),
                           running ? tr("Current server session uptime") : tr("Server is not running"));
    kpiCards_[5]->setDetail(running ? tr("Uptime · Live session") : tr("Since last start"));

    // Header freshness badge
    const auto link = server_ ? server_->companion().status() : tr("Companion unavailable");
    gameplayStatusText_ = !sample ? link : tr("%1 · %2 %3").arg(link,
        fresh ? tr("Last telemetry") : tr("Stale since"), sample->time.toLocalTime().toString(QStringLiteral("HH:mm:ss")));
    if (freshnessBadge_) {
        if (!server_) {
            freshnessBadge_->setBadge(tr("No server"), NoticeTone::Muted);
        } else if (server_->state() == ServerProcess::State::Online && fresh) {
            freshnessBadge_->setBadge(tr("Live · %1").arg(sample->time.toLocalTime().toString(QStringLiteral("HH:mm:ss"))), NoticeTone::Accent);
        } else if (server_->state() == ServerProcess::State::Online && sample) {
            freshnessBadge_->setBadge(tr("Stale"), NoticeTone::Warning);
        } else if (server_->state() == ServerProcess::State::Online) {
            freshnessBadge_->setBadge(tr("Online · Partial"), NoticeTone::Info);
        } else if (transitionalStatus(server_->state())) {
            freshnessBadge_->setBadge(server_->status(), NoticeTone::Warning);
        } else if (server_->state() == ServerProcess::State::Crashed || server_->state() == ServerProcess::State::Error) {
            freshnessBadge_->setBadge(tr("Error"), NoticeTone::Error);
        } else {
            freshnessBadge_->setBadge(tr("Offline"), NoticeTone::Muted);
        }
    }

    updateAlerts(serverData, fresh, link);

    gameplayValues_->setText(gameplay ? tr("TPS %1 · Avg %2 · Low %3      MSPT %4 · Avg %5 · Peak %6"
        "      Tick usage %7 · Avg ping %8 ms")
        .arg(reading(gameplay->tps), reading(gameplay->averageTps), reading(serverData->lowestTps),
             reading(gameplay->mspt), reading(gameplay->averageMspt), reading(serverData->peakMspt),
             formatPercent(gameplay->tickUsage), reading(gameplay->ping))
        : tr("TPS N/A · MSPT N/A · Tick usage N/A"));
    const bool lagWarn = fresh && serverData && serverData->lag.active;
    if (lagWarn != lastLagWarning_) {
        lastLagWarning_ = lagWarn;
        gameplayValues_->setStyleSheet(lagWarn
            ? QStringLiteral("color: %1;").arg(theme_.warning.name()) : QString{});
    }

    if (telemetryNotice_) {
        if (!server_) {
            telemetryNotice_->hide();
        } else if (server_->state() == ServerProcess::State::Online && server_->definition().leviLamina.isEmpty() && !fresh) {
            QString cleanLink = link.trimmed();
            while (cleanLink.endsWith(QLatin1Char('.')))
                cleanLink.chop(1);
            // Detect Endstone FUNCHOOK failure in latest.log (Item 6 root-cause honesty!)
            QString hookWarning;
            QFile logFile(QDir(server_->definition().directory).filePath(QStringLiteral("logs/latest.log")));
            if (logFile.open(QIODevice::ReadOnly)) {
                const QByteArray head = logFile.read(4096);
                if (head.contains("FUNCHOOK_ERROR"))
                    hookWarning = tr(" Cause detected in logs/latest.log: Endstone failed to hook Actor::teleportTo on this BDS build (FUNCHOOK_ERROR), so plugins including Companion cannot load until Endstone is updated.");
            }
            telemetryNotice_->setNotice(NoticeTone::Warning, tr("Gameplay TPS & MSPT unavailable"),
                tr("Companion status: %1.%2").arg(cleanLink, hookWarning.isEmpty()
                    ? tr(" Verify or install the Endstone companion, or retry the local connection.") : hookWarning));
            telemetryNotice_->setActions(
                tr("Companion settings…"), [this] { if (companionRequested) companionRequested(); },
                server_->companion().canRetry() ? tr("Retry connection") : QString{},
                [this] {
                    if (server_ && server_->companion().canRetry())
                        server_->companion().retry();
                    updateMetrics();
                });
            telemetryNotice_->show();
        } else {
            telemetryNotice_->hide();
        }
    }
    if (!server_)
        noServerRendered_ = true;
}

void Dashboard::updateAlerts(const MonitoringService::ServerData *serverData, bool fresh, const QString &link)
{
    if (!alertList_) return;

    const auto *sample = serverData && server_ && serverData->gameplaySession == server_->session() && !serverData->gameplayHistory.empty()
        ? &serverData->gameplayHistory.back() : nullptr;
    const auto *gameplay = fresh && sample ? sample->gameplay.get() : nullptr;

    // Health badge
    if (!server_) {
        alertList_->setHeaderBadge(tr("Unknown"), NoticeTone::Muted);
    } else if (server_->state() == ServerProcess::State::Crashed || server_->state() == ServerProcess::State::Error) {
        alertList_->setHeaderBadge(tr("Critical"), NoticeTone::Error);
    } else if ((serverData && (!serverData->recentAlerts.isEmpty() || serverData->pressure()))
               || (fresh && gameplay && ((gameplay->tps && *gameplay->tps < 18.0) || (gameplay->mspt && *gameplay->mspt > 45.0)))) {
        alertList_->setHeaderBadge(tr("Warning"), NoticeTone::Warning);
    } else if (server_->state() == ServerProcess::State::Online && fresh) {
        alertList_->setHeaderBadge(tr("Healthy"), NoticeTone::Accent);
    } else if (server_->state() == ServerProcess::State::Online) {
        alertList_->setHeaderBadge(tr("Unknown"), NoticeTone::Info);
    } else {
        alertList_->setHeaderBadge(tr("Offline"), NoticeTone::Muted);
    }

    QVector<DashboardAlertItem> items;
    if (server_) {
        if (server_->state() == ServerProcess::State::Crashed || server_->state() == ServerProcess::State::Error) {
            items.push_back({
                QStringLiteral("srv-crash-%1").arg(server_->definition().id),
                NoticeTone::Error,
                QStringLiteral("lifecycle"),
                tr("Server %1").arg(server_->status()),
                server_->detail().isEmpty() ? tr("Check the server console for crash diagnostics.") : server_->detail(),
                QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")),
                true,
                tr("Console"),
                [this] { if (consoleRequested) consoleRequested(); }
            });
        }
        if (serverData && serverData->pressure()) {
            items.push_back({
                QStringLiteral("res-pressure-%1").arg(server_->definition().id),
                NoticeTone::Warning,
                QStringLiteral("resource"),
                tr("Resource threshold exceeded"),
                tr("Active CPU, memory, or storage limits have been crossed."),
                {},
                true,
                tr("Performance"),
                [this] { if (performanceRequested) performanceRequested(); }
            });
        }
        if (fresh && gameplay && ((gameplay->tps && *gameplay->tps < 18.0) || (gameplay->mspt && *gameplay->mspt > 45.0))) {
            const bool crit = (gameplay->tps && *gameplay->tps < 15.0) || (gameplay->mspt && *gameplay->mspt > 50.0);
            items.push_back({
                QStringLiteral("perf-lag-%1").arg(server_->definition().id),
                crit ? NoticeTone::Error : NoticeTone::Warning,
                QStringLiteral("performance"),
                crit ? tr("Critical tick lag") : tr("Tick performance warning"),
                tr("TPS %1 · MSPT %2 ms")
                    .arg(gameplay->tps ? QString::number(*gameplay->tps, 'f', 2) : QStringLiteral("N/A"),
                         gameplay->mspt ? QString::number(*gameplay->mspt, 'f', 2) : QStringLiteral("N/A")),
                sample ? sample->time.toLocalTime().toString(QStringLiteral("HH:mm:ss")) : QString{},
                true,
                tr("Inspect"),
                [this] { if (performanceRequested) performanceRequested(); }
            });
        }
        if (serverData && !serverData->recentAlerts.isEmpty()) {
            const int limit = qMin(serverData->recentAlerts.size(), qsizetype(3));
            for (int i = 0; i < limit; ++i) {
                const QString &msg = serverData->recentAlerts[i];
                items.push_back({
                    QStringLiteral("mon-alert-%1-%2").arg(i).arg(qHash(msg)),
                    NoticeTone::Warning,
                    QStringLiteral("monitoring"),
                    tr("Monitoring advisory"),
                    msg,
                    {},
                    true,
                    tr("Alerts"),
                    [this] { if (server_ && configureAlerts) configureAlerts(server_->definition().id); }
                });
            }
        }
        if (server_->state() == ServerProcess::State::Online && !fresh && server_->definition().leviLamina.isEmpty()) {
            items.push_back({
                QStringLiteral("companion-offline-%1").arg(server_->definition().id),
                NoticeTone::Info,
                QStringLiteral("companion"),
                tr("Companion telemetry offline"),
                link,
                {},
                true,
                tr("Settings"),
                [this] { if (companionRequested) companionRequested(); }
            });
        }
    }

    const QString emptyTitle = !server_ ? tr("No server selected")
        : (server_->state() == ServerProcess::State::Online && fresh ? tr("No active monitoring alerts")
            : (server_->state() == ServerProcess::State::Online ? tr("Awaiting gameplay measurements") : tr("Server offline")));
    const QString emptyDetail = !server_ ? QString{}
        : (server_->state() == ServerProcess::State::Online && fresh ? tr("All monitored metrics are within thresholds") : server_->status());
    QVector<DashboardAlertItem> combined = externalAlerts_;
    combined.append(items);
    alertList_->setAlerts(combined, emptyTitle, emptyDetail);
    alertList_->setStatusFooter(gameplayStatusText_, maintenanceText_);
}

void Dashboard::setExternalAlerts(const QVector<DashboardAlertItem> &items)
{
    externalAlerts_ = items;
    if (alertList_)
        updateMetrics();
}

bool Dashboard::eventFilter(QObject *object, QEvent *event)
{
    if (scrollArea_ && object == scrollArea_->viewport() && event->type() == QEvent::Resize) {
        relayoutResponsive(scrollArea_->viewport()->width());
        return false;
    }
    if (object == backupBadge_ && event->type() == QEvent::MouseButtonRelease) {
        if (worldsRequested) worldsRequested();
        return true;
    }
    return QWidget::eventFilter(object, event);
}

void Dashboard::setBackupReadiness(const QString &badgeText, NoticeTone tone, const QString &toolTip)
{
    if (!backupBadge_) return;
    backupBadge_->setBadge(badgeText, tone);
    if (backupBadge_->toolTip() != toolTip)
        backupBadge_->setToolTip(toolTip);
}

void Dashboard::updatePlayerCount()
{
    if (!kpiCards_[0]) return;
    const auto *serverData = server_ ? monitor_.data(server_->definition().id) : nullptr;
    const auto *sample = serverData && serverData->gameplaySession == server_->session() && !serverData->gameplayHistory.empty()
        ? &serverData->gameplayHistory.back() : nullptr;
    const bool fresh = sample && server_ && server_->companion().supports(QStringLiteral("telemetry")) && monitor_.now() - sample->monotonicMs < 16000;
    const auto *gameplay = fresh ? sample->gameplay.get() : nullptr;
    const bool online = server_ && server_->state() == ServerProcess::State::Online;
    const auto &bq = server_ ? server_->bedrockQuery().latest() : std::optional<BedrockQueryReading>{};
    if (online && gameplay && gameplay->players) {
        const int cur = qRound(*gameplay->players);
        const int maxP = gameplay->capacity && *gameplay->capacity > 0 ? qRound(*gameplay->capacity) : 100;
        kpiCards_[0]->setTone(cur > 0 ? NoticeTone::Accent : NoticeTone::Muted);
        kpiCards_[0]->setValue(QStringLiteral("%1 / %2").arg(cur).arg(maxP));
        kpiCards_[0]->setProgress(std::clamp(double(cur) / std::max(1, maxP), 0.0, 1.0), theme_.accent);
        const QString ping = gameplay->ping ? tr(" · %1ms").arg(qRound(*gameplay->ping))
            : (bq && bq->roundTripMs > 0 ? tr(" · %1ms").arg(bq->roundTripMs) : QString{});
        kpiCards_[0]->setDetail(tr("Companion live%1").arg(ping));
    } else if (online && bq) {
        const int cur = bq->online;
        const int maxP = bq->capacity > 0 ? bq->capacity : 100;
        kpiCards_[0]->setTone(cur > 0 ? NoticeTone::Info : NoticeTone::Muted);
        kpiCards_[0]->setValue(QStringLiteral("%1 / %2").arg(cur).arg(maxP));
        kpiCards_[0]->setProgress(std::clamp(double(cur) / std::max(1, maxP), 0.0, 1.0), theme_.info);
        const QString ping = bq->roundTripMs > 0 ? tr(" · %1ms").arg(bq->roundTripMs) : QString{};
        kpiCards_[0]->setDetail(tr("Local Bedrock Query%1").arg(ping));
    } else {
        kpiCards_[0]->setTone(NoticeTone::Muted);
        kpiCards_[0]->setValue(online ? QStringLiteral("0 / 100") : QStringLiteral("—"));
        kpiCards_[0]->setProgress(std::nullopt);
        kpiCards_[0]->setDetail(online ? tr("Local Bedrock Query") : tr("Server offline"));
    }
}

void Dashboard::updatePlayerRoster()
{
    if (!playerRoster_) return;
    if (!server_) {
        playerRoster_->setRoster(tr("N/A"), NoticeTone::Muted, tr("No server selected"), {}, 0);
        return;
    }
    if (!server_->running()) {
        playerRoster_->setRoster(tr("Offline"), NoticeTone::Muted, tr("Start the server to track online players."), {}, 0);
        return;
    }
    auto &companion = server_->companion();
    if (companion.supports(QStringLiteral("players")) && !companion.telemetryStale()) {
        const auto &snap = companion.snapshot();
        const auto arr = snap.value(QStringLiteral("players")).toArray();
        const int arrCount = static_cast<int>(arr.size());
        const int reported = qMax(0, companion.onlinePlayers().value_or(0));
        const int total = qMax(reported, arrCount);
        const int cap = snap.value(QStringLiteral("capacity")).toInt(-1);
        const QString badge = (cap >= 0 && cap <= 100000) ? tr("%1 / %2").arg(total).arg(cap) : QString::number(total);
        QVector<DashboardPlayerChipData> chips;
        chips.reserve(qMin(arr.size(), qsizetype(8)));
        for (const auto &v : arr) {
            if (chips.size() >= 8) break;
            const auto obj = v.toObject();
            const QString pname = obj.value(QStringLiteral("name")).toString().trimmed();
            if (pname.isEmpty()) continue;
            DashboardPlayerChipData item;
            item.name = pname;
            const qint64 joinedMs = obj.value(QStringLiteral("joined")).toInteger();
            item.uptimeText = joinedMs > 0
                ? tr("Online %1").arg(formatUptime(qMax<qint64>(0, (QDateTime::currentMSecsSinceEpoch() - joinedMs) / 1000)))
                : tr("Online");
            if (obj.value(QStringLiteral("ping")).isDouble())
                item.pingMs = obj.value(QStringLiteral("ping")).toDouble();
            item.isOperator = obj.value(QStringLiteral("op")).toBool();
            chips.push_back(std::move(item));
        }
        const QString summary = total == 0 ? tr("0 players online · Ready for connections")
            : tr("Live roster via authenticated Companion");
        playerRoster_->setRoster(badge, total > 0 ? NoticeTone::Accent : NoticeTone::Info, summary, chips, total);
        return;
    }
    if (server_->bedrockQuery().latest()) {
        const auto &q = *server_->bedrockQuery().latest();
        const int online = qMax(0, q.online);
        const int capacity = qMax(0, q.capacity);
        playerRoster_->setRoster(
            tr("%1 / %2").arg(online).arg(capacity),
            online > 0 ? NoticeTone::Info : NoticeTone::Muted,
            tr("Local Bedrock query active. Player names and ping require Manager Companion."),
            {}, online);
        return;
    }
    playerRoster_->setRoster(tr("Disconnected"), NoticeTone::Warning,
                             tr("Player monitoring disconnected (%1).").arg(companion.status()), {}, 0);
}

void Dashboard::renderCounters(double cpu, double memory, double cpuFill, double memoryFill)
{
    kpiCards_[3]->setValue(formatPercent(displayed_[0] ? std::optional(cpu) : std::nullopt));
    kpiCards_[4]->setValue(formatBytes(displayed_[1] ? std::optional(static_cast<quint64>(memory)) : std::nullopt));
    if (displayed_[0]) {
        const NoticeTone cpuTone = cpuFill >= 85.0 ? NoticeTone::Error : (cpuFill >= 65.0 ? NoticeTone::Warning : NoticeTone::Accent);
        kpiCards_[3]->setTone(cpuTone);
        const QColor fillCol = cpuTone == NoticeTone::Error ? theme_.error
            : (cpuTone == NoticeTone::Warning ? theme_.warning : theme_.accent);
        kpiCards_[3]->setProgress(qBound(0.0, cpuFill, 100.0) / 100.0, fillCol);
    } else {
        kpiCards_[3]->setTone(NoticeTone::Muted);
        kpiCards_[3]->setProgress(std::nullopt);
    }
    if (displayed_[3]) {
        const NoticeTone ramTone = memoryFill >= 85.0 ? NoticeTone::Error : (memoryFill >= 70.0 ? NoticeTone::Warning : NoticeTone::Info);
        kpiCards_[4]->setTone(ramTone);
        const QColor fillCol = ramTone == NoticeTone::Error ? theme_.error
            : (ramTone == NoticeTone::Warning ? theme_.warning : theme_.accent);
        kpiCards_[4]->setProgress(qBound(0.0, memoryFill, 100.0) / 100.0, fillCol);
    } else {
        kpiCards_[4]->setTone(NoticeTone::Muted);
        kpiCards_[4]->setProgress(std::nullopt);
    }
}

void Dashboard::updateResources(bool transition)
{
    if (!isVisible() && !transition) return;
    const auto &prefs = monitor_.preferences();
    const auto *serverData = server_ ? monitor_.data(server_->definition().id) : nullptr;
    const auto *current = serverData && prefs.enabled && !serverData->stopped && server_->running()
        && serverData->session == server_->session() ? serverData->latest() : nullptr;
    const auto &host = monitor_.host();
    const auto memory = current ? (prefs.privateMemory ? current->process.privateCommit : current->process.workingSet) : std::nullopt;
    const auto percent = current ? (prefs.coreCpu ? current->coreCpu : current->cpu) : std::nullopt;
    counters_.stop();
    from_ = displayed_;
    targets_ = {percent, memory, current ? current->cpu : std::nullopt,
        current && current->process.workingSet && host.physical.value_or(0) && !prefs.privateMemory
            ? std::optional(100.0 * *current->process.workingSet / *host.physical) : std::nullopt};
    auto &motion = MotionController::instance();
    const int counterDur = motion.effectiveDuration(design::motion::counterMs, MotionController::Scope::ChartOrCounter);
    if (animated_ && counterDur > 0 && motion.isMotionEnabled(MotionController::Scope::ChartOrCounter)
        && isVisible() && current && !switched_ && from_ != targets_) {
        counters_.setDuration(counterDur);
        counters_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::ChartOrCounter));
        motion.trackAnimation(&counters_);
        counters_.start();
    } else {
        displayed_ = targets_;
        renderCounters(displayed_[0].value_or(0), displayed_[1].value_or(0),
                       displayed_[2].value_or(0), displayed_[3].value_or(0));
    }
    switched_ = false;

    static const std::deque<ResourceSample> empty;
    const auto graphMetric = static_cast<PerformanceGraph::Metric>(metric_->currentIndex());
    const bool gameplay = graphMetric >= PerformanceGraph::Metric::Tps;
    const auto &history = gameplay ? (serverData ? serverData->gameplayHistory : empty)
                                   : (serverData && prefs.enabled ? serverData->history : empty);
    const int rangeSec = range_->currentData().toInt();
    if (!current && !transition && history.empty()) {
        const QString key = QStringLiteral("%1|%2|%3").arg(
            server_ ? server_->definition().id : QString{},
            QString::number(metric_->currentIndex()),
            QString::number(rangeSec));
        if (key != lastEmptyGraphKey_) {
            lastEmptyGraphKey_ = key;
            graph_->setSamples(history, monitor_.now(), rangeSec,
                               gameplay ? 5000 : prefs.interval, graphMetric,
                               prefs.coreCpu, prefs.privateMemory, transition);
        }
    } else {
        lastEmptyGraphKey_.clear();
        graph_->setSamples(history, monitor_.now(), rangeSec,
                           gameplay ? 5000 : prefs.interval, graphMetric,
                           prefs.coreCpu, prefs.privateMemory, transition);
    }

    // Feed genuine lag incident timestamps to the chart as dotted markers.
    QList<qint64> markers;
    if (serverData && server_ && !serverData->incidents.empty()) {
        markers.reserve(qMin(serverData->incidents.size(), std::size_t(40)));
        for (const auto &inc : serverData->incidents) {
            if (inc.session == server_->session())
                markers.push_back(inc.monotonicMs);
        }
    }
    graph_->setLagMarkers(markers);

    // Feed real CPU samples into the CPU Usage KPI bar sparkline (Item 4)
    if (kpiCards_[3] && serverData && !serverData->history.empty()) {
        QVector<double> cpuSamples;
        const std::size_t n = serverData->history.size();
        const std::size_t start = n > 24 ? n - 24 : 0;
        for (std::size_t i = start; i < n; ++i) {
            if (serverData->history[i].cpu)
                cpuSamples.push_back(*serverData->history[i].cpu);
        }
        kpiCards_[3]->setSparklineSamples(cpuSamples, 100.0);
    }

    const bool partial = current && current->process.partialMemory;
    sampleStatus_->setText(!prefs.enabled ? tr("Monitoring disabled") : current
        ? tr("%1 · Sampled %2").arg(partial ? tr("Partial measurement") : tr("Monitoring active"),
                                     current->time.toString(QStringLiteral("HH:mm:ss")))
        : server_ && server_->running() ? tr("Waiting for measurements") : tr("No live samples"));
    kpiCards_[3]->setToolTip(tr("%1. CPU time divided by measured elapsed time.%2")
        .arg(prefs.coreCpu ? tr("Logical core equivalent") : tr("Share of total host capacity"),
             prefs.coreCpu ? QString{} : tr(" Divided across host logical processors.")));
    kpiCards_[4]->setToolTip(prefs.privateMemory ? tr("Private committed virtual memory")
        : tr("Sum of resident memory across managed processes. Shared pages may be counted more than once."));

    if (!details_ || details_->isHidden())
        return;
    const ProcessCounters values = current ? current->process : ProcessCounters{};
    const SessionStatistics stats = serverData && server_ && serverData->session == server_->session() ? serverData->stats : SessionStatistics{};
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
        else if (serverData && serverData->pressure()) health = tr("Resource pressure");
        else if (!current || !current->process.workingSet || !current->process.cpuTicks) health = tr("Monitoring unavailable");
    }
    healthDetails_->setText(tr("Process health: %1 · PID %2 · Last online %3 · Session alerts %4\n"
        "Automatic restarts %5 · Recorded crashes %6%7")
        .arg(health, server_ && server_->pid() ? QString::number(server_->pid()) : tr("N/A"),
             server_ && server_->definition().lastStarted.isValid()
                 ? server_->definition().lastStarted.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : tr("N/A"))
        .arg(stats.alerts)
        .arg(server_ ? QString::number(server_->automaticRestarts()) : tr("N/A"),
             server_ ? QString::number(server_->definition().crashHistory.size()) : tr("N/A"))
        .arg(serverData && !serverData->recentAlerts.isEmpty() ? QStringLiteral("\n") + serverData->recentAlerts.mid(0, 3).join(QLatin1Char('\n')) : QString{}));
    healthDetails_->setStyleSheet(serverData && serverData->pressure() && server_ && server_->running()
        ? QStringLiteral("color: %1;").arg(theme_.warning.name()) : QString{});
    updateStorage();
}

void Dashboard::updateStorage()
{
    const QString id = server_ ? server_->definition().id : QString{};
    const auto *serverData = monitor_.data(id);
    const auto &prefs = monitor_.preferences();
    const DiskUsage disk = serverData && prefs.disk && prefs.enabled ? serverData->disk : DiskUsage{};
    refreshDisk_->setEnabled(server_ && prefs.enabled && prefs.disk && !monitor_.scanning(id));
    const auto timing = monitor_.scanning(id) ? tr("Scanning · %1 entries").arg(monitor_.scanProgress(id))
        : disk.time.isValid() ? (disk.partial ? tr("Partial scan at %1") : tr("Scanned at %1")).arg(disk.time.toString(QStringLiteral("HH:mm:ss")))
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
    const auto path = QFileDialog::getSaveFileName(this, tr("Export resource history"), QStringLiteral("resources.json"),
                                                  tr("JSON (*.json);;CSV (*.csv)"));
    if (path.isEmpty() || !target || target != server_) return;
    state = monitor_.data(target->definition().id);
    if (!state || state->history.empty()) return;
    auto *watcher = new QFutureWatcher<QString>(this);
    exporting_ = true;
    export_->setEnabled(false);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        exporting_ = false;
        export_->setEnabled(server_ != nullptr);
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
        const bool asCsv = path.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive);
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

void Dashboard::relayoutResponsive(int viewportWidth)
{
    const int kpiCols = viewportWidth >= 760 ? 3 : 2;
    if (kpiCols != kpiColumns_) {
        kpiColumns_ = kpiCols;
        for (int i = 0; i < 6; ++i) {
            metricGrid_->removeWidget(kpiCards_[i]);
            metricGrid_->setColumnStretch(i, i < kpiCols ? 1 : 0);
            metricGrid_->addWidget(kpiCards_[i], i / kpiCols, i % kpiCols);
        }
    }
    const int overCols = viewportWidth >= 1140 ? 2 : 1;
    if (overCols != overviewColumns_) {
        overviewColumns_ = overCols;
        overviewGrid_->removeWidget(sidePanels_);
        if (overCols == 2) {
            overviewGrid_->addWidget(sidePanels_, 0, 1);
            overviewGrid_->setColumnStretch(0, 3);
            overviewGrid_->setColumnStretch(1, 2);
        } else {
            overviewGrid_->addWidget(sidePanels_, 1, 0);
            overviewGrid_->setColumnStretch(0, 1);
            overviewGrid_->setColumnStretch(1, 0);
        }
    }
    const int serverWrap = viewportWidth >= 960 ? 0 : 1;
    if (serverWrap != serverWrap_ && serverLayout_ && serverIdentityWrap_ && serverActionsWrap_) {
        serverWrap_ = serverWrap;
        serverLayout_->removeWidget(serverActionsWrap_);
        if (serverWrap == 0) {
            serverLayout_->addWidget(serverActionsWrap_, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
            serverLayout_->setColumnStretch(0, 1);
            serverLayout_->setColumnStretch(1, 0);
        } else {
            serverLayout_->addWidget(serverActionsWrap_, 1, 0, 1, 2, Qt::AlignLeft | Qt::AlignVCenter);
            serverLayout_->setColumnStretch(0, 1);
            serverLayout_->setColumnStretch(1, 0);
        }
    }
    const int perfHeadWrap = viewportWidth >= 1380 ? 0 : 1;
    if (perfHeadWrap != perfHeadWrap_ && perfHeadLayout_ && perfTitleWrap_ && perfControlsWrap_) {
        perfHeadWrap_ = perfHeadWrap;
        perfHeadLayout_->removeWidget(perfControlsWrap_);
        if (perfHeadWrap == 0) {
            perfHeadLayout_->addWidget(perfControlsWrap_, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
        } else {
            perfHeadLayout_->addWidget(perfControlsWrap_, 1, 0, 1, 2, Qt::AlignLeft | Qt::AlignVCenter);
        }
    }
    const int perfCtrlRows = ((overCols == 2 && viewportWidth >= 1240) || (overCols == 1 && viewportWidth >= 700)) ? 1 : 2;
    if (perfCtrlRows != perfCtrlRows_ && perfControlsGrid_ && rangeGroup_ && metricGroup_ && performancePage_) {
        perfCtrlRows_ = perfCtrlRows;
        perfControlsGrid_->removeWidget(rangeGroup_);
        perfControlsGrid_->removeWidget(metricGroup_);
        perfControlsGrid_->removeWidget(performancePage_);
        if (perfCtrlRows == 1) {
            perfControlsGrid_->addWidget(rangeGroup_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
            perfControlsGrid_->addWidget(metricGroup_, 0, 1, Qt::AlignLeft | Qt::AlignVCenter);
            perfControlsGrid_->addWidget(performancePage_, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
            perfControlsGrid_->setColumnStretch(3, 1);
        } else {
            perfControlsGrid_->addWidget(rangeGroup_, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
            perfControlsGrid_->addWidget(performancePage_, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
            perfControlsGrid_->addWidget(metricGroup_, 1, 0, 1, 2, Qt::AlignLeft | Qt::AlignVCenter);
            perfControlsGrid_->setColumnStretch(3, 0);
        }
    }
    const int qCols = (overCols == 1 || viewportWidth >= 1360) ? 3 : 2;
    if (qCols != quickCols_ && quickGrid_ && !quickTileButtons_.isEmpty()) {
        quickCols_ = qCols;
        for (int i = 0; i < quickTileButtons_.size(); ++i) {
            quickGrid_->removeWidget(quickTileButtons_[i]);
            quickGrid_->addWidget(quickTileButtons_[i], i / qCols, i % qCols);
        }
        for (int c = 0; c < 3; ++c)
            quickGrid_->setColumnStretch(c, c < qCols ? 1 : 0);
    }
    const int tier = viewportWidth >= 1060 ? 2 : (viewportWidth >= 720 ? 1 : 0);
    if (tier != compactTier_) {
        compactTier_ = tier;
        const int btnCols = viewportWidth >= 1480 ? 6 : (tier >= 1 ? 3 : 2);
        if (consoleHeadGrid_) {
            for (int i = 0; i < consoleBarButtons_.size(); ++i) {
                consoleHeadGrid_->removeWidget(consoleBarButtons_[i]);
                consoleHeadGrid_->addWidget(consoleBarButtons_[i], i / btnCols, i % btnCols);
            }
            for (int c = 0; c < 6; ++c)
                consoleHeadGrid_->setColumnStretch(c, c < btnCols ? 1 : 0);
        }
    }
}

void Dashboard::playInitialEntrance()
{
    if (entrancePlayed_ || !animated_ || !server_
        || !MotionController::instance().shouldAnimateWidget(this, MotionController::Scope::CardEntrance))
        return;
    entrancePlayed_ = true;
    // Defer entrance by one event loop tick so Qt finalizes layout geometries first (never squishing cards).
    QPointer<Dashboard> guarded(this);
    QTimer::singleShot(0, this, [guarded] {
        if (!guarded || !guarded->isVisible() || !guarded->metricGridWrap_ || !guarded->metricGridWrap_->isVisible())
            return;
        QList<QWidget *> cards;
        for (auto *c : guarded->kpiCards_) {
            if (c && c->isVisible() && c->height() >= 76)
                cards.push_back(c);
        }
        if (!cards.isEmpty())
            AnimationEngine::instance().staggeredEntrance(cards, MotionController::Scope::CardEntrance, QPoint(0, 8));
    });
}

void Dashboard::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    relayoutResponsive(scrollArea_ ? scrollArea_->viewport()->width() : width());
    refreshActivity();
    updateMetrics();
    updateResources(true);
    playInitialEntrance();
}

void Dashboard::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayoutResponsive(scrollArea_ ? scrollArea_->viewport()->width() : width());
}

void Dashboard::activity(const QString &text, NoticeTone tone, const QString &category)
{
    if (!server_) return;
    auto &items = sessionEvents_[server_->definition().id];
    items.prepend({QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")), category, tone, text.left(140)});
    while (items.size() > 12) items.removeLast();
    updateActivityFeed();
}

void Dashboard::setMaintenanceSummary(const QString &text)
{
    maintenanceText_ = text;
    if (alertList_)
        alertList_->setStatusFooter(gameplayStatusText_, maintenanceText_);
}

void Dashboard::updateActivityFeed()
{
    if (!activityFeed_) return;
    const auto id = server_ ? server_->definition().id : QString{};
    const auto &session = sessionEvents_[id];
    QVector<DashboardActivityEntry> entries;
    entries.reserve(session.size() + contentEvents_.size());
    for (const auto &ev : session) {
        std::function<void()> click;
        if (ev.category == QStringLiteral("player") && playersRequested) click = playersRequested;
        else if (ev.category == QStringLiteral("alert") && performanceRequested) click = performanceRequested;
        else if (ev.category == QStringLiteral("lifecycle") && consoleRequested) click = consoleRequested;
        entries.push_back({ev.timestamp, ev.category, ev.tone, ev.text, std::move(click)});
    }
    for (const auto &ev : contentEvents_) {
        entries.push_back({ev.timestamp, ev.category, ev.tone, ev.text, contentRequested});
    }
    activityFeed_->setEntries(entries, 8);
}

void Dashboard::refreshActivity()
{
    const quint64 request = ++activityRequest_;
    contentEvents_.clear();
    updateActivityFeed();
    if (!server_) return;
    const auto id = server_->definition().id;
    auto *watcher = new QFutureWatcher<QJsonArray>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, id] {
        if (request == activityRequest_) {
            for (const auto &entry : watcher->result()) {
                const auto event = entry.toObject();
                if (event.value(QStringLiteral("state")).toString() != QStringLiteral("committed")) continue;
                contentEvents_.append({
                    QDateTime::fromMSecsSinceEpoch(event.value(QStringLiteral("time")).toInteger()).toString(QStringLiteral("HH:mm")),
                    QStringLiteral("content"),
                    NoticeTone::Info,
                    event.value(QStringLiteral("description")).toString().left(90)
                });
                if (contentEvents_.size() == 5) break;
            }
            updateActivityFeed();
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([root = server_->definition().directory] { return content::Transaction::history(root); }));
}

void Dashboard::hideEvent(QHideEvent *event)
{
    renderTimer_.stop();
    counters_.stop();
    QWidget::hideEvent(event);
}

// ============================================================================
// ConsolePanel (preserved)
// ============================================================================

ConsolePanel::ConsolePanel(bool compact, QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *frame = panel("consoleCard", this);
    auto *column = new QVBoxLayout(frame);
    column->setContentsMargins(12, 9, 12, 7);
    column->setSpacing(5);
    output_ = new QPlainTextEdit(frame);
    output_->setObjectName(QStringLiteral("consoleOutput"));
    output_->setAccessibleName(tr("Server console output"));
    output_->setReadOnly(true);
    output_->setLineWrapMode(QPlainTextEdit::NoWrap);
    output_->setMaximumBlockCount(compact ? 60 : 500);
    if (compact)
        output_->setFixedHeight(86);
    column->addWidget(output_, 1);
    auto *separator = panel("rule", frame);
    separator->setFixedHeight(1);
    column->addWidget(separator);
    auto *row = new QHBoxLayout;
    row->addWidget(label(QStringLiteral("›"), "muted", frame));
    command_ = new QLineEdit(frame);
    command_->setObjectName(QStringLiteral("consoleCommand"));
    command_->setAccessibleName(tr("Server command"));
    command_->setMaxLength(512);
    auto *completion = new QCompleter(QStringList{"help", "list", "say ", "status", "time query daytime", "tps", "whitelist list"}, command_);
    completion->setCaseSensitivity(Qt::CaseInsensitive);
    command_->setCompleter(completion);
    row->addWidget(command_, 1);
    send_ = iconButton(QStringLiteral("send"), tr("Submit server command"), theme_.accent);
    send_->setParent(frame);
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
    send_->setIcon(interfaceIcon(QStringLiteral("send"), theme.accent));
    output_->clear();
    lastSequence_ = 0;
    flushLogs();
}

void ConsolePanel::clearPreview()
{
    output_->clear();
    lastSequence_ = server_ ? server_->sequence() : 0;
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
        cursor.insertText(QStringLiteral("[%1]  ").arg(line.time.toString(QStringLiteral("HH:mm:ss"))), format);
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
