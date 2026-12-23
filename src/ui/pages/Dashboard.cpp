#include "ui/pages/Dashboard.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "console/LogExport.hpp"
#include "content/ContentTransaction.hpp"
#include "ui/components/Artwork.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/PerformanceGraph.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QComboBox>
#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QScrollBar>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStyle>
#include <QSettings>
#include <QTextBlock>
#include <QToolButton>
#include <QtConcurrentRun>
#include <cmath>

namespace {
const QStringList metricIconNames{"players", "cpu", "memory", "performance", "clock", "clock"};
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
    layout->setContentsMargins(22, 0, 20, 16);
    layout->setSpacing(11);

    hero_ = new ArtworkBackdrop(":/artwork/dashboard_landscape.jpg", false);
    hero_->setObjectName("dashboardHero");
    hero_->setFixedHeight(86);
    auto *heroRow = new QHBoxLayout(hero_);
    heroRow->setContentsMargins(24, 10, 15, 10);
    heroRow->setSpacing(12);
    auto *heading = new QVBoxLayout;
    heading->setSpacing(1);
    heading->addStretch();
    heading->addWidget(label(tr("Dashboard"), "heading"));
    heading->addWidget(label(tr("Minecraft Bedrock + Endstone Server Management"), "heroSubtitle"));
    heading->addStretch();
    heroRow->addLayout(heading, 1);
    customizeBtn_ = new ActionButton(tr("Customize"), QStringLiteral("settings"));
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
    auto *actMetrics = addToggle(tr("Show metric cards"), QStringLiteral("showMetrics"), true);
    auto *actQuick = addToggle(tr("Show quick actions"), QStringLiteral("showQuickActions"), true);
    auto *actGraph = addToggle(tr("Show performance graph"), QStringLiteral("showGraph"), true);
    auto *actActivity = addToggle(tr("Show recent activity"), QStringLiteral("showActivity"), true);
    auto *actConsole = addToggle(tr("Show live console preview"), QStringLiteral("showConsole"), true);
    customMenu->addSeparator();
    customMenu->addAction(tr("Restore default layout"), this, [this, actMetrics, actQuick, actGraph, actActivity, actConsole] {
        resetLayoutPreferences();
        actMetrics->setChecked(true);
        actQuick->setChecked(true);
        actGraph->setChecked(true);
        actActivity->setChecked(true);
        actConsole->setChecked(true);
    });
    customizeBtn_->setMenu(customMenu);
    heroRow->addWidget(customizeBtn_, 0, Qt::AlignVCenter);
    layout->addWidget(hero_);

    // First-time onboarding welcome card (shown when no server is selected/registered)
    welcomeCard_ = panel("card", this);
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
    wCreate->setObjectName(QStringLiteral("welcomeCreateServerButton"));
    auto *wImport = new ActionButton(tr("Import Existing Server"), QStringLiteral("files"));
    wImport->setObjectName(QStringLiteral("welcomeImportServerButton"));
    auto *wServers = new ActionButton(tr("Open Servers"), QStringLiteral("servers"));
    wServers->setObjectName(QStringLiteral("welcomeOpenServersButton"));
    auto *wGuide = new ActionButton(tr("Setup Guide"), QStringLiteral("search"));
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

    versions_ = label({}, "caption");
    serverTypeLabel_ = label({}, "caption");

    serverCard_ = panel("serverCard");
    auto *serverLayout = new QGridLayout(serverCard_);
    serverLayout->setContentsMargins(12, 9, 12, 9);
    serverLayout->setHorizontalSpacing(9);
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
    name_->setTextFormat(Qt::PlainText);
    name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    address_ = label({}, "caption");
    nameColumn->addWidget(name_);
    auto *addressRow = new QHBoxLayout;
    addressRow->setSpacing(5);
    address_->setTextFormat(Qt::PlainText);
    address_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    address_->setMaximumWidth(225);
    addressRow->addWidget(address_);
    copyAddress_ = iconButton("files", tr("Copy server address"), theme_.muted);
    copyAddress_->setFixedSize(24, 22);
    addressRow->addWidget(copyAddress_);
    addressRow->addStretch();
    connect(copyAddress_, &QToolButton::clicked, this, [this] {
        if (server_) { QApplication::clipboard()->setText(server_->definition().addressWithPort()); if (notify) notify(tr("Server address copied")); }
    });
    nameColumn->addLayout(addressRow);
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
    serverLayout->setColumnStretch(1, 1);
    serverLayout->addWidget(versions_, 0, 3);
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
    serverLayout->addLayout(actionRow, 0, 4);
    connect(actions_[0], &QPushButton::clicked, this, [this] { if (server_) server_->start(); });
    connect(actions_[1], &QPushButton::clicked, this, [this] { if (server_) server_->stop(); });
    connect(actions_[2], &QPushButton::clicked, this, [this] { if (server_) server_->restart(); });
    connect(actions_[3], &QPushButton::clicked, this, [this] {
        if (forceStopRequested)
            forceStopRequested();
    });
    layout->addWidget(serverCard_);

    telemetryNotice_ = new InlineNotice(NoticeTone::Info);
    telemetryNotice_->setObjectName("dashboardTelemetryNotice");
    telemetryNotice_->hide();
    layout->addWidget(telemetryNotice_);

    metricGridWrap_ = new QWidget(this);
    metricGrid_ = new QGridLayout(metricGridWrap_);
    metricGrid_->setContentsMargins(0, 0, 0, 0);
    metricGrid_->setSpacing(10);
    columns_ = 6;
    const QStringList names{tr("Online players"), tr("CPU usage"), tr("RAM usage"), tr("TPS"), tr("MSPT"), tr("Uptime")};
    const QStringList details{tr("Server capacity"), tr("Process CPU"), tr("Resident memory"),
        tr("20 TPS target"), tr("50 ms tick budget"), tr("Since last start")};
    for (int i = 0; i < 6; ++i) {
        auto *card = metricCards_[i] = panel("metricCard");
        card->setMinimumWidth(110);
        auto *column = new QVBoxLayout(card);
        column->setContentsMargins(12, 9, 12, 9);
        column->setSpacing(3);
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
            column->addWidget(meter);
        }
        metricDetails_[i] = label(details[i], "caption");
        metricDetails_[i]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        column->addWidget(metricDetails_[i]);
        column->addStretch();
        metricGrid_->addWidget(card, 0, i);
        metricGrid_->setColumnStretch(i, 1);
    }
    layout->addWidget(metricGridWrap_);

    // Quick Actions strip for beginners
    quickActionsBar_ = panel("card", this);
    quickActionsBar_->setObjectName(QStringLiteral("dashboardQuickActions"));
    auto *qaLay = new QHBoxLayout(quickActionsBar_);
    qaLay->setContentsMargins(12, 8, 12, 8);
    qaLay->setSpacing(8);
    qaLay->addWidget(label(tr("Quick Actions"), "smallStrong", quickActionsBar_));
    auto addQuick = [&](const QString &text, const QString &icon, const char *objName, std::function<void()> cb) {
        auto *btn = new ActionButton(text, icon);
        btn->setObjectName(QString::fromLatin1(objName));
        connect(btn, &QPushButton::clicked, this, [cb = std::move(cb)] { if (cb) cb(); });
        quickButtons_.push_back(btn);
        qaLay->addWidget(btn);
    };
    addQuick(tr("Players"), QStringLiteral("players"), "quickActionPlayers", [this] { if (playersRequested) playersRequested(); });
    addQuick(tr("Console"), QStringLiteral("console"), "quickActionConsole", [this] { if (consoleRequested) consoleRequested(); });
    addQuick(tr("Configuration"), QStringLiteral("configuration"), "quickActionConfig", [this] { if (configurationRequested) configurationRequested(); });
    addQuick(tr("Add-ons"), QStringLiteral("addons"), "quickActionContent", [this] { if (contentRequested) contentRequested(); });
    addQuick(tr("Worlds & Backups"), QStringLiteral("worlds"), "quickActionWorlds", [this] { if (worldsRequested) worldsRequested(); });
    addQuick(tr("Performance"), QStringLiteral("performance"), "quickActionPerformance", [this] { if (performanceRequested) performanceRequested(); });
    qaLay->addStretch();
    layout->addWidget(quickActionsBar_);

    auto *performance = panel();
    performance_ = performance;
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
    gameplayStatus_->setWordWrap(true);
    performanceHeading->addLayout(performanceTitle);
    performanceHeading->addStretch();
    metric_ = new QComboBox;
    metric_->setObjectName("dashboardMetric");
    metric_->setAccessibleName(tr("Graph metric"));
    metric_->addItems({tr("CPU + memory"), tr("CPU"), tr("Memory"), tr("Process I/O"), tr("Process count"),
        tr("TPS"), tr("MSPT"), tr("Online players"), tr("Tick usage"), tr("Player ping")});
    range_ = new QComboBox;
    range_->setObjectName("dashboardRange");
    range_->setAccessibleName(tr("Graph time range"));
    range_->addItem(tr("Last 60 seconds"), 60);
    range_->addItem(tr("Last 5 minutes"), 300);
    range_->addItem(tr("Last 15 minutes"), 900);
    range_->addItem(tr("Last 30 minutes"), 1800);
    range_->addItem(tr("Last hour"), 3600);
    range_->setCurrentIndex(range_->findData(monitor_.preferences().range));
    performanceHeading->addWidget(metric_);
    performanceHeading->addWidget(range_);
    auto *performancePage = performancePage_ = new ActionButton(tr("Details"), "performance");
    performancePage->setToolTip(tr("Open Server Performance"));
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
    overviewGridWrap_ = new QWidget(this);
    overviewGrid_ = new QGridLayout(overviewGridWrap_);
    overviewGrid_->setContentsMargins(0, 0, 0, 0);
    overviewGrid_->setSpacing(11);
    layout->addWidget(overviewGridWrap_, 1);
    sidePanels_ = new QWidget;
    auto *aside = new QVBoxLayout(sidePanels_);
    aside->setContentsMargins(0, 0, 0, 0);
    auto *health = panel();
    auto *healthLayout = new QVBoxLayout(health);
    healthLayout->setContentsMargins(13, 9, 13, 9);
    auto *healthHeader = new QHBoxLayout;
    healthHeader->addWidget(label(tr("Alerts & Health"), "section"));
    healthHeader->addStretch();
    healthBadge_ = new StatusBadge(tr("Unknown"), NoticeTone::Muted, health);
    healthBadge_->setObjectName(QStringLiteral("dashboardHealthBadge"));
    healthHeader->addWidget(healthBadge_);
    healthLayout->addLayout(healthHeader);
    healthSummary_ = label({}, "caption");
    healthSummary_->setTextFormat(Qt::PlainText);
    healthSummary_->setWordWrap(true);
    healthLayout->addWidget(healthSummary_);
    healthLayout->addWidget(gameplayStatus_);
    maintenanceSummary_ = label({}, "caption");
    maintenanceSummary_->setTextFormat(Qt::PlainText);
    maintenanceSummary_->setWordWrap(true);
    maintenanceSummary_->hide();
    healthLayout->addWidget(maintenanceSummary_);
    aside->addWidget(health);
    auto *activityPanel = activityPanel_ = panel();
    auto *activityLayout = new QVBoxLayout(activityPanel);
    activityLayout->setContentsMargins(13, 9, 13, 9);
    activityLayout->addWidget(label(tr("Recent Activity"), "section"));
    recentActivity_ = label(tr("No recent server activity"), "caption");
    recentActivity_->setTextFormat(Qt::PlainText);
    recentActivity_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    recentActivity_->setWordWrap(true);
    activityLayout->addWidget(recentActivity_, 1);
    aside->addWidget(activityPanel, 1);

    auto *detailsLayout = performanceLayout;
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
    connect(more_, &QPushButton::clicked, this, [this] {
        const bool show = details_->isHidden();
        details_->setVisible(show);
        if (show) updateResources(false);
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
        if (server_ && message.startsWith(server_->definition().name + " · ")) activity(message.section(" · ", 1));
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
    counters_.setDuration(260);
    counters_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&counters_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const double t = value.toDouble();
        for (std::size_t i = 0; i < targets_.size(); ++i)
            displayed_[i] = targets_[i] && from_[i] ? std::optional(std::lerp(*from_[i], *targets_[i], t)) : targets_[i];
        renderCounters(displayed_[0].value_or(0), displayed_[1].value_or(0),
                       displayed_[2].value_or(0), displayed_[3].value_or(0));
    });

    consoleSection_ = new ExpandableSection(tr("Live Console Preview"), false, this);
    consoleSection_->setObjectName(QStringLiteral("dashboardConsoleSection"));
    auto *terminalLayout = consoleSection_->bodyLayout();
    terminalLayout->setContentsMargins(4, 4, 4, 4);
    auto *consoleHeading = new QHBoxLayout;
    consoleHeading->addStretch();
    auto *clear = clearPreview_ = new ActionButton(tr("Clear"), "trash");
    auto *exportConsole = exportConsole_ = new ActionButton(tr("Export logs"), "send");
    openConfig_ = new ActionButton(tr("Configuration"), "configuration");
    openConfig_->setObjectName("dashboardQuickConfig");
    openContent_ = new ActionButton(tr("Content"), "plugins");
    openContent_->setObjectName("dashboardQuickContent");
    moreMenuButton_ = new ActionButton(tr("More"), "settings");
    moreMenuButton_->setObjectName("dashboardMoreMenu");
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
    connect(openConfig_, &QPushButton::clicked, this, [this] { if (configurationRequested) configurationRequested(); });
    connect(openContent_, &QPushButton::clicked, this, [this] { if (contentRequested) contentRequested(); });

    consoleHeading->addWidget(clear);
    consoleHeading->addWidget(exportConsole);
    consoleHeading->addWidget(openConfig_);
    consoleHeading->addWidget(openContent_);
    consoleHeading->addWidget(moreMenuButton_);
    consoleHeading->addWidget(actions_[4]);
    connect(actions_[4], &QPushButton::clicked, this, [this] {
        if (consoleRequested)
            consoleRequested();
    });
    terminalLayout->addLayout(consoleHeading);
    console_ = new ConsolePanel(true);
    terminalLayout->addWidget(console_);
    layout->addWidget(consoleSection_);
    connect(clear, &QPushButton::clicked, this, [this] { console_->clearPreview(); });
    connect(exportConsole, &QPushButton::clicked, this, [this] {
        if (!server_) return;
        const auto path = QFileDialog::getSaveFileName(this, tr("Export console logs"), "console.txt", tr("Text (*.txt);;JSON (*.json)"));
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

    overviewGrid_->addWidget(performance_, 0, 0);
    overviewGrid_->addWidget(sidePanels_, 0, 1);
    overviewGrid_->setColumnStretch(0, 3);
    overviewGrid_->setColumnStretch(1, 1);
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
    const bool showActivity = s.value(QStringLiteral("dashboard/showActivity"), true).toBool();
    const bool showConsole = s.value(QStringLiteral("dashboard/showConsole"), true).toBool();
    if (metricGridWrap_) metricGridWrap_->setVisible(showMetrics);
    if (quickActionsBar_) quickActionsBar_->setVisible(showQuick);
    if (performance_) performance_->setVisible(showGraph);
    if (activityPanel_) activityPanel_->setVisible(showActivity);
    if (overviewGridWrap_) overviewGridWrap_->setVisible(true);
    if (consoleSection_) consoleSection_->setVisible(showConsole);
}

void Dashboard::resetLayoutPreferences()
{
    QSettings s;
    s.beginGroup(QStringLiteral("dashboard"));
    s.remove(QStringLiteral("showMetrics"));
    s.remove(QStringLiteral("showQuickActions"));
    s.remove(QStringLiteral("showGraph"));
    s.remove(QStringLiteral("showActivity"));
    s.remove(QStringLiteral("showConsole"));
    s.endGroup();
    applyLayoutPreferences();
}

void Dashboard::setServer(ServerProcess *server)
{
    if (server_ != server) {
        switched_ = true;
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
                if (server_->state() == ServerProcess::State::Online) activity(tr("Server started"));
                if (server_->state() == ServerProcess::State::Offline) activity(tr("Server stopped"));
                if (server_->state() == ServerProcess::State::Crashed) activity(tr("Server exited unexpectedly"));
                updateStatus();
                updateResources();
            });
            connect(server, &ServerProcess::tick, this, &Dashboard::updateMetrics);
            connect(server, &ServerProcess::metadataChanged, this, &Dashboard::updateStatus);
            connect(&server->companion(), &CompanionConnection::stateChanged, this, &Dashboard::updateMetrics);
            connect(&server->companion(), &CompanionConnection::healthChanged, this, &Dashboard::updateMetrics);
            connect(&server->companion(), &CompanionConnection::playerCountChanged, this, &Dashboard::updatePlayerCount);
            connect(&server->bedrockQuery(), &BedrockQuery::changed, this, &Dashboard::updatePlayerCount);
            connect(&server->companion(), &CompanionConnection::playerEvent, this, [this](const QJsonObject &event) {
                const auto kind = event.value("event").toString();
                const auto player = event.value("name").toString().left(64);
                if (!player.isEmpty() && kind == "join") activity(tr("%1 joined").arg(player));
                if (!player.isEmpty() && (kind == "quit" || kind == "leave")) activity(tr("%1 disconnected").arg(player));
                updatePlayerCount();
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
    const QColor colors[]{theme.muted, theme.accent, theme.info, theme.accent, theme.warning, theme.info};
    const QSettings settings;
    hero_->setAppearance(theme, settings.value("appearance/artwork", true).toBool()
        && settings.value("appearance/banner", true).toBool() && !settings.value("appearance/lowResource", false).toBool());
    for (int i = 0; i < 6; ++i)
        metricIcons_[i]->setPixmap(interfaceIcon(metricIconNames[i], colors[i]).pixmap(QSize(16, 16), devicePixelRatioF()));
    for (int i = 0; i < 2; ++i) {
        meters_[i]->setStyleSheet(QString("QProgressBar { background:%1; border:0; border-radius:2px; }"
            "QProgressBar::chunk { background:%2; border-radius:2px; }")
            .arg(theme.border.name(), colors[i + 1].name()));
    }
    copyAddress_->setIcon(interfaceIcon("files", theme.muted));
    for (auto *action : actions_)
        action->setAppearance(theme, animated);
    auto danger = theme;
    danger.border = theme.error;
    actions_[3]->setAppearance(danger, animated);
    for (auto *button : {more_, refreshDisk_, alerts_, export_, performancePage_, clearPreview_, exportConsole_,
                         openConfig_, openContent_, moreMenuButton_, customizeBtn_})
        if (button) button->setAppearance(theme, animated);
    for (auto *qb : quickButtons_)
        if (qb) qb->setAppearance(theme, animated);
    if (consoleSection_) consoleSection_->setAppearance(theme);
    if (healthBadge_) healthBadge_->setAppearance(theme);
    if (telemetryNotice_) telemetryNotice_->setAppearance(theme, animated);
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
    name_->setText(server_ ? server_->definition().name : tr("No server selected"));
    address_->setText(server_ ? server_->definition().addressWithPort()
        : tr("Create or import a server in Servers."));
    address_->setToolTip(address_->text());
    name_->setToolTip(name_->text());
    copyAddress_->setEnabled(server_);
    versions_->setText(server_ ? versionSummary(server_->definition()) : QString{});
    const QSize iconSize(38, 38);
    auto icon = server_ && !server_->definition().icon.isEmpty()
        ? bundledArtwork(server_->definition().icon, iconSize, devicePixelRatioF()) : QPixmap{};
    if (icon.isNull()) icon = bundledArtwork(":/artwork/server_default.png", iconSize, devicePixelRatioF());
    serverIcon_->setPixmap(icon.isNull() ? interfaceIcon("servers", theme_.accent).pixmap(iconSize, devicePixelRatioF()) : icon);
    updateMetrics();
    refreshDisk_->setEnabled(server_ && monitor_.preferences().enabled && monitor_.preferences().disk);
    alerts_->setEnabled(server_);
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
    const auto *data = server_ ? monitor_.data(server_->definition().id) : nullptr;
    const auto *sample = data && data->gameplaySession == server_->session() && !data->gameplayHistory.empty()
        ? &data->gameplayHistory.back() : nullptr;
    const bool fresh = sample && server_->companion().supports("telemetry") && monitor_.now() - sample->monotonicMs < 16000;
    const auto *gameplay = fresh ? sample->gameplay.get() : nullptr;
    const auto reading = [](std::optional<double> number, int decimals = 1) {
        return number ? QString::number(*number, 'f', decimals) : QStringLiteral("N/A");
    };
    updatePlayerCount();
    metricValues_[3]->setText(gameplay ? reading(gameplay->tps, 2) : tr("N/A"));
    metricValues_[4]->setText(gameplay && gameplay->mspt ? tr("%1 ms").arg(reading(gameplay->mspt, 2)) : tr("N/A"));
    metricValues_[5]->setText(server_ && server_->uptime() > 0 ? formatUptime(server_->uptime()) : tr("—"));
    metricDetails_[3]->setText(gameplay ? tr("Avg %1 · Target 20").arg(reading(gameplay->averageTps, 2)) : tr("20 TPS target"));
    metricDetails_[4]->setText(gameplay ? tr("Peak %1 · Budget 50 ms").arg(reading(data->peakMspt)) : tr("50 ms tick budget"));
    metricValues_[4]->setToolTip(gameplay ? tr("%1 of tick budget").arg(formatPercent(gameplay->tickUsage)) : tr("Companion telemetry unavailable"));
    healthSummary_->setText(data && !data->recentAlerts.isEmpty()
        ? data->recentAlerts.mid(0, 3).join("\n")
        : !server_ ? tr("No server selected")
        : data && data->pressure() ? tr("Resource threshold exceeded")
        : fresh ? tr("%1 · No active monitoring alerts").arg(server_->status()) : tr("%1 · Awaiting gameplay measurements").arg(server_->status()));
    if (healthBadge_) {
        if (!server_) {
            healthBadge_->setBadge(tr("Unknown"), NoticeTone::Muted);
        } else if (server_->state() == ServerProcess::State::Crashed || server_->state() == ServerProcess::State::Error) {
            healthBadge_->setBadge(tr("Critical"), NoticeTone::Error);
        } else if ((data && (!data->recentAlerts.isEmpty() || data->pressure()))
                   || (fresh && gameplay && ((gameplay->tps && *gameplay->tps < 18.0) || (gameplay->mspt && *gameplay->mspt > 45.0)))) {
            healthBadge_->setBadge(tr("Warning"), NoticeTone::Warning);
        } else if (server_->state() == ServerProcess::State::Online && fresh) {
            healthBadge_->setBadge(tr("Healthy"), NoticeTone::Accent);
        } else if (server_->state() == ServerProcess::State::Online) {
            healthBadge_->setBadge(tr("Unknown"), NoticeTone::Info);
        } else {
            healthBadge_->setBadge(tr("Offline"), NoticeTone::Muted);
        }
    }
    const auto link = server_ ? server_->companion().status() : tr("Companion unavailable");
    gameplayStatus_->setText(!sample ? link : tr("%1 · %2 %3").arg(link,
        fresh ? tr("Last telemetry") : tr("Stale since"), sample->time.toLocalTime().toString("HH:mm:ss")));
    gameplayValues_->setText(gameplay ? tr("TPS %1 · Avg %2 · Low %3      MSPT %4 · Avg %5 · Peak %6"
        "      Tick usage %7 · Avg ping %8 ms")
        .arg(reading(gameplay->tps), reading(gameplay->averageTps), reading(data->lowestTps),
             reading(gameplay->mspt), reading(gameplay->averageMspt), reading(data->peakMspt),
             formatPercent(gameplay->tickUsage), reading(gameplay->ping))
        : tr("TPS N/A · MSPT N/A · Tick usage N/A"));
    const bool lagWarn = fresh && data && data->lag.active;
    if (lagWarn != lastLagWarning_) {
        lastLagWarning_ = lagWarn;
        gameplayValues_->setStyleSheet(lagWarn
            ? QStringLiteral("color:%1").arg(theme_.warning.name()) : QString{});
    }

    if (telemetryNotice_) {
        if (!server_) {
            telemetryNotice_->hide();
        } else if (server_->state() == ServerProcess::State::Online && !server_->definition().leviLamina.isEmpty()) {
            telemetryNotice_->setNotice(NoticeTone::Info, tr("Native LeviLamina telemetry note"),
                tr("Process CPU, RAM and player query metrics are live. Full native LeviLamina TPS/MSPT companion hooks arrive in a future update."));
            telemetryNotice_->clearActions();
            telemetryNotice_->show();
        } else if (server_->state() == ServerProcess::State::Online && !fresh) {
            telemetryNotice_->setNotice(NoticeTone::Warning, tr("Gameplay TPS & MSPT unavailable"),
                tr("Companion status: %1. Verify or install the Endstone companion, or retry the local connection.").arg(link));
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

void Dashboard::updatePlayerCount()
{
    const auto count = server_ && server_->companion().supports("telemetry")
        ? server_->companion().onlinePlayers() : std::nullopt;
    const auto *data = server_ ? monitor_.data(server_->definition().id) : nullptr;
    const bool gameplayStale = data && data->gameplaySession == server_->session()
        && !data->gameplayHistory.empty()
        && (monitor_.now() - data->gameplayHistory.back().monotonicMs >= 16000);
    if (!count || gameplayStale) {
        if (server_ && server_->bedrockQuery().latest()) {
            const auto &query = *server_->bedrockQuery().latest();
            metricValues_[0]->setText(tr("%1 / %2").arg(query.online).arg(query.capacity));
            metricValues_[0]->setToolTip(tr("Local Bedrock %1 query · %2 ms round trip · reading expires after 6 s")
                .arg(query.netherNet ? QStringLiteral("NetherNet") : QStringLiteral("RakNet")).arg(query.roundTripMs));
        } else {
            metricValues_[0]->setText(tr("N/A"));
            metricValues_[0]->setToolTip(tr("Player count unavailable"));
        }
        return;
    }
    metricValues_[0]->setToolTip(tr("Authenticated companion"));
    const auto maximum = server_->companion().snapshot().value("capacity").toInt(-1);
    metricValues_[0]->setText(maximum >= 0 && maximum <= 100000
        ? tr("%1 / %2").arg(*count).arg(maximum) : QString::number(*count));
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
    const auto &history = gameplay ? (data ? data->gameplayHistory : empty) : (data && prefs.enabled ? data->history : empty);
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
    if (!details_ || details_->isHidden())
        return;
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
    refreshActivity();
    updateMetrics();
    updateResources(true);
}

void Dashboard::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int columns = width() >= 1000 ? 6 : 3;
    if (columns_ == columns) return;
    columns_ = columns;
    for (int i = 0; i < 6; ++i) {
        metricGrid_->removeWidget(metricCards_[i]);
        metricGrid_->setColumnStretch(i, i < columns ? 1 : 0);
        metricGrid_->addWidget(metricCards_[i], i / columns, i % columns);
    }
    overviewGrid_->removeWidget(sidePanels_);
    overviewGrid_->addWidget(sidePanels_, columns == 6 ? 0 : 1, columns == 6 ? 1 : 0);
    overviewGrid_->setColumnStretch(1, columns == 6 ? 1 : 0);
}

void Dashboard::activity(const QString &text)
{
    if (!server_) return;
    auto &items = sessionEvents_[server_->definition().id];
    items.prepend(QDateTime::currentDateTime().toString("HH:mm") + "  " + text.left(140));
    while (items.size() > 6) items.removeLast();
    recentActivity_->setText((items + contentEvents_).mid(0, 5).join('\n'));
}

void Dashboard::setMaintenanceSummary(const QString &text)
{
    maintenanceSummary_->setText(text);
    maintenanceSummary_->setVisible(!text.isEmpty());
}

void Dashboard::refreshActivity()
{
    const quint64 request = ++activityRequest_;
    contentEvents_.clear();
    const auto id = server_ ? server_->definition().id : QString{};
    const auto items = sessionEvents_.value(id);
    recentActivity_->setText(items.isEmpty() ? tr("No recent server activity") : items.mid(0, 5).join('\n'));
    if (!server_) return;
    auto *watcher = new QFutureWatcher<QJsonArray>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, id] {
        if (request == activityRequest_) {
            for (const auto &entry : watcher->result()) {
                const auto event = entry.toObject();
                if (event.value("state").toString() != "committed") continue;
                contentEvents_.append(QDateTime::fromMSecsSinceEpoch(event.value("time").toInteger()).toString("HH:mm")
                    + "  " + event.value("description").toString().left(90));
                if (contentEvents_.size() == 5) break;
            }
            const auto recent = (sessionEvents_.value(id) + contentEvents_).mid(0, 5);
            recentActivity_->setText(recent.isEmpty() ? tr("No recent server activity") : recent.join('\n'));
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
    auto *completion = new QCompleter(QStringList{"help", "list", "say ", "status", "time query daytime", "tps", "whitelist list"}, command_);
    completion->setCaseSensitivity(Qt::CaseInsensitive);
    command_->setCompleter(completion);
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
