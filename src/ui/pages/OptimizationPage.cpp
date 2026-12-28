#include "ui/pages/OptimizationPage.hpp"
#include "ui/pages/WorldPreparation.hpp"
#include "content/BedrockPacks.hpp"
#include "content/Configuration.hpp"
#include "ipc/OptimizerConnection.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerManager.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>

namespace {

QString reportValue(const QJsonValue &value, int decimals = 0)
{
    return value.isDouble() ? QString::number(value.toDouble(), 'f', decimals) : QObject::tr("Unavailable");
}

QPlainTextEdit *makeReadOnlyLog(const QString &objectName)
{
    auto *edit = new QPlainTextEdit;
    edit->setObjectName(objectName);
    edit->setReadOnly(true);
    edit->setMinimumHeight(96);
    return edit;
}

QString capabilityReason(const QString &id, const QString &state, bool supported)
{
    if (id == QLatin1String("bedrock_engine_multithreading") || id == QLatin1String("engine_acceleration_hooks"))
        return QObject::tr("Not exposed by stock Bedrock Dedicated Server (Gate A).");
    if (id == QLatin1String("durable_generation_proof"))
        return QObject::tr("BDS does not expose a verifiable LevelDB save-fence API (Gate B).");
    if (state == QLatin1String("unavailable") || !supported)
        return QObject::tr("Not supported on this platform or runtime baseline.");
    if (state == QLatin1String("experimental"))
        return QObject::tr("Optional diagnostic observer — test carefully before relying on it.");
    if (state == QLatin1String("enabled") || state == QLatin1String("supported") || state == QLatin1String("available"))
        return QObject::tr("Ready for normal use.");
    return QObject::tr("See technical details in Diagnostics.");
}

QString friendlyPauseReason(const QString &reason)
{
    if (reason == QLatin1String("player_online")) return QObject::tr("paused because a player joined");
    if (reason == QLatin1String("user_paused"))   return QObject::tr("manually paused");
    if (reason == QLatin1String("mspt_limit"))    return QObject::tr("paused to protect server speed (MSPT)");
    if (reason == QLatin1String("none") || reason.isEmpty()) return QObject::tr("none");
    return reason;
}

class CollapsibleSection final : public QFrame {
public:
    CollapsibleSection(const QString &title,
                       const QString &objectName,
                       QWidget *content,
                       bool expanded = false,
                       QWidget *parent = nullptr)
        : QFrame(parent), title_(title), content_(content), expanded_(expanded)
    {
        setObjectName(objectName);
        setProperty("class", "card");
        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(10, 8, 10, 8);
        lay->setSpacing(6);

        toggleBtn_ = new QPushButton(this);
        toggleBtn_->setFlat(true);
        toggleBtn_->setCursor(Qt::PointingHandCursor);
        toggleBtn_->setFocusPolicy(Qt::StrongFocus);
        toggleBtn_->setStyleSheet(QStringLiteral("QPushButton { text-align: left; font-weight: 600; padding: 4px 2px; border: none; }"));
        toggleBtn_->setAccessibleName(title);
        toggleBtn_->setToolTip(QObject::tr("Click to show or hide %1").arg(title));
        lay->addWidget(toggleBtn_);

        if (content_) {
            content_->setParent(this);
            content_->setVisible(expanded_);
            lay->addWidget(content_);
        }
        updateHeader();

        QObject::connect(toggleBtn_, &QPushButton::clicked, this, [this] {
            setExpanded(!expanded_, true);
            SoundManager::feedbackEvent(this, expanded_ ? SoundEvent::Expand : SoundEvent::Collapse);
        });
    }

    void setExpanded(bool expanded, bool animated)
    {
        if (expanded_ == expanded) return;
        expanded_ = expanded;
        updateHeader();
        if (!content_) return;
        AnimationEngine::instance().cancel(content_, QStringLiteral("collapsibleFade"));
        if (expanded_) {
            content_->show();
            if (animated && isVisible() && MotionController::instance().shouldAnimateWidget(content_, MotionController::Scope::MicroInteraction)) {
                AnimationEngine::instance().fade(content_, 0.0, 1.0, MotionController::Scope::MicroInteraction, 160,
                                                 QStringLiteral("collapsibleFade"));
            } else if (qobject_cast<QGraphicsOpacityEffect *>(content_->graphicsEffect())) {
                content_->setGraphicsEffect(nullptr);
            }
        } else {
            if (qobject_cast<QGraphicsOpacityEffect *>(content_->graphicsEffect()))
                content_->setGraphicsEffect(nullptr);
            content_->hide();
        }
    }

private:
    void updateHeader()
    {
        toggleBtn_->setText((expanded_ ? QStringLiteral("▾ ") : QStringLiteral("▸ ")) + title_);
    }

    QString title_;
    QPushButton *toggleBtn_ = nullptr;
    QWidget *content_ = nullptr;
    bool expanded_ = false;
};

QWidget *makeSummaryCard(const QString &heading, QLabel *&valueOut, const QString &tooltip = {})
{
    auto *card = panel("card");
    auto *lay = new QVBoxLayout(card);
    lay->setContentsMargins(12, 10, 12, 10);
    lay->setSpacing(3);
    auto *hdr = label(heading, "caption", card);
    if (!tooltip.isEmpty()) hdr->setToolTip(tooltip);
    valueOut = label(QObject::tr("Unavailable"), "cardTitle", card);
    valueOut->setWordWrap(true);
    valueOut->setTextFormat(Qt::PlainText);
    if (!tooltip.isEmpty()) valueOut->setToolTip(tooltip);
    lay->addWidget(hdr);
    lay->addWidget(valueOut);
    return card;
}

QScrollArea *wrapScrollable(QWidget *inner)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setWidget(inner);
    return scroll;
}

} // namespace

OptimizationPage::OptimizationPage(ServerManager &manager, MonitoringService &monitor)
    : manager_(manager), monitor_(monitor)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 14, 20, 14);
    root->setSpacing(10);

    // Top bar: title + live IPC / Gate A / Gate B badges
    auto *top = new QHBoxLayout;
    top->addWidget(label(tr("Optimizer Center"), "heading"));
    top->addStretch(1);
    connBadge_ = new StatusBadge(tr("Disconnected"), NoticeTone::Muted);
    connBadge_->setObjectName("optimizerConnBadge");
    gateABadge_ = new StatusBadge(tr("Gate A: Unsupported"), NoticeTone::Warning);
    gateABadge_->setObjectName("optimizerGateABadge");
    gateABadge_->setToolTip(tr("Stock Bedrock Dedicated Server does not expose engine-level multithreading to plugins."));
    gateBBadge_ = new StatusBadge(tr("Gate B: Open"), NoticeTone::Warning);
    gateBBadge_->setObjectName("optimizerGateBBadge");
    gateBBadge_->setToolTip(tr("World preparation observes loaded chunks, but BDS does not expose proof of durable LevelDB flushes."));
    top->addWidget(connBadge_);
    top->addWidget(gateABadge_);
    top->addWidget(gateBBadge_);
    root->addLayout(top);

    live_ = label({}, "caption");
    live_->setWordWrap(true);
    live_->setTextFormat(Qt::PlainText);
    root->addWidget(live_);

    ipcStatus_ = label(tr("Optimizer runs independently even when Manager IPC is disconnected."), "muted");
    ipcStatus_->setWordWrap(true);
    ipcStatus_->setTextFormat(Qt::PlainText);
    root->addWidget(ipcStatus_);

    // Simplified 7-tab navigation (all 10 legacy areas remain accessible)
    auto *tabScroll = new QScrollArea;
    tabScroll->setWidgetResizable(true);
    tabScroll->setFrameShape(QFrame::NoFrame);
    tabScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    tabScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScroll->setMaximumHeight(44);
    tabs_ = new SectionTabs;
    tabs_->setObjectName("optimizerSectionTabs");
    tabs_->addTab("overview",    tr("Overview"));
    tabs_->addTab("addons",      tr("Add-on Performance"));
    tabs_->addTab("workload",    tr("Server Workload"));
    tabs_->addTab("autotune",    tr("Optimization"));
    tabs_->addTab("worldprep",   tr("World Preparation"));
    tabs_->addTab("diagnostics", tr("Diagnostics & Reports"));
    tabs_->addTab("advanced",    tr("Advanced Settings"));
    tabScroll->setWidget(tabs_);
    root->addWidget(tabScroll);

    stack_ = new QStackedWidget;
    stack_->addWidget(buildOverviewTab());               // 0
    stack_->addWidget(buildAddonsTab());                 // 1
    stack_->addWidget(buildWorkloadTab());               // 2
    stack_->addWidget(buildAutotuneTab());               // 3
    stack_->addWidget(buildWorldPrepTab());              // 4
    stack_->addWidget(buildDiagnosticsAndReportsTab());  // 5
    stack_->addWidget(buildAdvancedSettingsTab());       // 6
    root->addWidget(stack_, 1);

    tabs_->currentChanged = [this](const QString &id) {
        openSection(id);
        SoundManager::feedbackEvent(this, SoundEvent::TabSwitch);
    };
    tabs_->setCurrentId("overview", false);

    status_ = label({}, "caption");
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    root->addWidget(status_);

    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        exportTimer_.stop();
        advisor_ = {};
        binaryPresent_ = false;
        lastWpState_.clear();
        installedPacks_.clear();
        lastAddonSummaries_ = {};
        if (report_) report_->clear();
        if (status_) status_->clear();
        bindActiveServer();
        if (isVisible()) refresh();
    });
    connect(&manager_, &ServerManager::activityChanged, this, [this] { if (isVisible()) render(); });
    connect(&monitor_, &MonitoringService::sampled, this, [this] {
        if (isVisible()) {
            const auto *server = manager_.active();
            const auto *data = server ? monitor_.data(server->definition().id) : nullptr;
            const auto *sample = data && server->running() && !data->stopped ? data->latest() : nullptr;
            live_->setText(server ? tr("%1 · process CPU %2 · memory %3")
                .arg(server->definition().name, sample ? formatPercent(sample->cpu) : tr("Unavailable"),
                     sample ? formatBytes(sample->process.workingSet) : tr("Unavailable")) : tr("Select a managed server."));
        }
    });
    wpAreasTimer_.start();
    exportTimer_.setInterval(400);
    connect(&exportTimer_, &QTimer::timeout, this, &OptimizationPage::checkExport);
    bindActiveServer();
    render();
}

void OptimizationPage::openSection(const QString &id)
{
    QString canonical = id;
    if (canonical == QLatin1String("reports"))
        canonical = QStringLiteral("diagnostics");
    else if (canonical == QLatin1String("workers") || canonical == QLatin1String("capabilities")
             || canonical == QLatin1String("config"))
        canonical = QStringLiteral("advanced");

    static const QStringList order{"overview", "addons", "workload", "autotune",
                                   "worldprep", "diagnostics", "advanced"};
    const int idx = order.indexOf(canonical);
    if (idx < 0) return;

    const bool changed = (stack_->currentIndex() != idx);
    tabs_->setCurrentId(canonical, false);
    stack_->setCurrentIndex(idx);

    if (changed && isVisible()) {
        if (QWidget *cur = stack_->currentWidget()) {
            AnimationEngine::instance().cancel(cur, QStringLiteral("optimizerTabFade"));
            if (MotionController::instance().shouldAnimateWidget(cur, MotionController::Scope::PageTransition)) {
                AnimationEngine::instance().fade(cur, 0.25, 1.0, MotionController::Scope::PageTransition, 150,
                                                 QStringLiteral("optimizerTabFade"));
            } else if (qobject_cast<QGraphicsOpacityEffect *>(cur->graphicsEffect())) {
                cur->setGraphicsEffect(nullptr);
            }
        }
    }

    if (boundServer_ && boundServer_->optimizer().isConnected()) {
        if (canonical == QLatin1String("worldprep")) {
            populateWorldPrepSeed();
            refreshWorldPrepAreas();
        }
        if (canonical == QLatin1String("advanced") || id == QLatin1String("config")) {
            sendIpc("config.get", {}, [this](bool ok, const QString &code, const QJsonObject &payload) {
                if (ok && configEditor_) configEditor_->setPlainText(QJsonDocument(payload).toJson(QJsonDocument::Indented));
                else if (configStatus_) configStatus_->setText(tr("Failed loading config: %1").arg(code));
            });
        }
    }
}

QString OptimizationPage::currentSection() const
{
    return tabs_ ? tabs_->currentId() : QStringLiteral("overview");
}

void OptimizationPage::bindActiveServer()
{
    if (boundServer_) {
        disconnect(&boundServer_->optimizer(), nullptr, this, nullptr);
    }
    boundServer_ = manager_.active();
    const QString newId = boundServer_ ? boundServer_->definition().id : QString{};
    const bool serverChanged = (newId != wpBoundServerId_);
    wpBoundServerId_ = newId;
    if (serverChanged && wpSeedEdit_)
        wpSeedEdit_->clear();
    populateWorldPrepSeed(serverChanged);
    if (boundServer_) {
        connect(&boundServer_->optimizer(), &OptimizerConnection::stateChanged, this, [this] { updateFromIpc(); render(); });
        connect(&boundServer_->optimizer(), &OptimizerConnection::snapshotUpdated, this, [this] {
            setProperty("handlingFreshSnapshot", true);
            updateFromIpc();
            setProperty("handlingFreshSnapshot", false);
        });
    }
    updateFromIpc();
}

void OptimizationPage::updateIpcButtonStates()
{
    const bool connected = boundServer_ && boundServer_->optimizer().isConnected();
    for (auto *btn : std::as_const(ipcButtons_)) {
        if (btn) btn->setEnabled(connected);
    }
    if (reconnectIpcBtn_) {
        reconnectIpcBtn_->setEnabled(boundServer_ != nullptr);
    }
}

void OptimizationPage::populateWorldPrepSeed(bool force)
{
    if (!wpSeedEdit_ || !boundServer_) return;
    if (!force && !wpSeedEdit_->text().trimmed().isEmpty()) return;
    const QString seed = readServerProperties(boundServer_->definition().directory).value("level-seed").trimmed();
    if (!seed.isEmpty())
        wpSeedEdit_->setText(seed);
}

void OptimizationPage::refreshWorldPrepAreas()
{
    if (!wpAreasTable_ || !boundServer_ || !boundServer_->optimizer().isConnected()) return;
    boundServer_->optimizer().request(QStringLiteral("worldprep.areas"), {},
        [this](bool ok, const QString &, const QJsonObject &p) {
            if (!ok || !wpAreasTable_) return;
            const auto slotsArr = p.value("active_slots").toArray();
            wpAreasTable_->setRowCount(slotsArr.size());
            for (int i = 0; i < slotsArr.size(); ++i) {
                const auto s = slotsArr[i].toObject();
                wpAreasTable_->setItem(i, 0, new QTableWidgetItem(s.value("slot_name").toString()));
                wpAreasTable_->setItem(i, 1, new QTableWidgetItem(QString::number(s.value("cell_index").toInteger())));
                wpAreasTable_->setItem(i, 2, new QTableWidgetItem(
                    QStringLiteral("%1 / %2").arg(s.value("loaded_chunks").toInteger()).arg(s.value("expected_chunks").toInteger())));
                wpAreasTable_->setItem(i, 3, new QTableWidgetItem(s.value("stage").toString()));
                wpAreasTable_->setItem(i, 4, new QTableWidgetItem(QString::number(s.value("attempt").toInteger())));
            }
        });
}

void OptimizationPage::sendIpc(const QString &action, const QJsonObject &params,
                               std::function<void(bool ok, const QString &code, const QJsonObject &payload)> cb)
{
    if (!boundServer_ || !boundServer_->optimizer().isConnected()) {
        status_->setText(tr("Optimizer IPC is not connected. Standalone plugin commands remain available in Console."));
        if (cb) cb(false, QStringLiteral("disconnected"), {});
        return;
    }
    boundServer_->optimizer().request(action, params, [this, action, cb](bool ok, const QString &code, const QJsonObject &payload) {
        if (!ok) {
            status_->setText(tr("%1 rejected (%2): %3").arg(action, code, payload.value("error").toString()));
        } else {
            status_->setText(tr("%1 completed (%2)").arg(action, code));
        }
        if (cb) cb(ok, code, payload);
    });
}

QWidget *OptimizationPage::buildOverviewTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(10);

    // Quick action bar
    auto *bar = new QHBoxLayout;
    auto *refreshIpcBtn = new ActionButton(tr("Refresh"), "refresh");
    auto *retryBtn = new ActionButton(tr("Reconnect IPC"), "refresh");
    retryBtn->setObjectName("optimizerReconnectIpcBtn");
    reconnectIpcBtn_ = retryBtn;
    auto *goWp = new ActionButton(tr("World Preparation"), "worlds");
    auto *goTune = new ActionButton(tr("Preview Tuning"), "configuration");
    auto *goReport = new ActionButton(tr("Reports"), "files");
    ipcButtons_.append(refreshIpcBtn);
    connect(refreshIpcBtn, &QPushButton::clicked, this, [this] {
        if (boundServer_) boundServer_->optimizer().refreshSnapshot();
        refresh();
    });
    connect(retryBtn, &QPushButton::clicked, this, [this] {
        if (boundServer_) boundServer_->optimizer().retry();
    });
    connect(goWp, &QPushButton::clicked, this, [this] { openSection(QStringLiteral("worldprep")); });
    connect(goTune, &QPushButton::clicked, this, [this] { openSection(QStringLiteral("autotune")); });
    connect(goReport, &QPushButton::clicked, this, [this] { openSection(QStringLiteral("diagnostics")); });
    bar->addWidget(refreshIpcBtn);
    bar->addWidget(retryBtn);
    bar->addWidget(goWp);
    bar->addWidget(goTune);
    bar->addWidget(goReport);
    bar->addStretch();
    lay->addLayout(bar);

    // Server Optimization Health header strip
    auto *healthRow = new QHBoxLayout;
    healthRow->addWidget(label(tr("Server Optimization Health"), "section"));
    healthBadge_ = new StatusBadge(tr("Unavailable"), NoticeTone::Muted);
    healthBadge_->setObjectName("optimizerHealthBadge");
    healthRow->addWidget(healthBadge_);
    healthRow->addStretch(1);
    lay->addLayout(healthRow);

    // Beginner-friendly readable summaries (2x4 responsive grid, zero fake zeroes)
    auto *grid = new QGridLayout;
    grid->setSpacing(8);
    grid->addWidget(makeSummaryCard(tr("Server Speed (TPS / MSPT)"), ovTpsMspt_,
        tr("TPS measures ticks per second (20 is smooth). MSPT is milliseconds per tick (under 50 ms keeps gameplay responsive).")), 0, 0);
    grid->addWidget(makeSummaryCard(tr("Runtime & Compatibility"), ovRuntime_,
        tr("Shows whether your Endstone and Bedrock Dedicated Server version matches a verified Optimizer baseline.")), 0, 1);
    grid->addWidget(makeSummaryCard(tr("Add-on Performance"), ovAddons_,
        tr("Current add-on profiling mode and highest observed execution time (p95 = slowest 5% of measured calls).")), 1, 0);
    grid->addWidget(makeSummaryCard(tr("Server Workload"), ovWorkload_,
        tr("Current Entity Governor mode, active spatial hotspots, and tracked workload pressure.")), 1, 1);
    grid->addWidget(makeSummaryCard(tr("Internal WorkerPool"), ovWorkers_,
        tr("Optimizer's own background threads for hashing and reports. Does NOT multithread the proprietary Bedrock engine (Gate A).")), 2, 0);
    grid->addWidget(makeSummaryCard(tr("World Preparation"), ovWorldPrep_,
        tr("Shows active chunk-loading job progress and why it may be paused.")), 2, 1);
    grid->addWidget(makeSummaryCard(tr("Recent Incidents"), ovIncidents_,
        tr("Active or recent diagnostic warnings reported by Optimizer.")), 3, 0);
    grid->addWidget(makeSummaryCard(tr("Compatibility Scope"), ovCompat_,
        tr("Gate A (BDS engine threading) is Unsupported. Gate B (durable LevelDB proof) remains Open.")), 3, 1);
    lay->addLayout(grid);

    // Progressive disclosure: raw technical JSON snapshot collapsed by default
    overviewText_ = makeReadOnlyLog("optimizerOverviewText");
    lay->addWidget(new CollapsibleSection(tr("Technical snapshot (Live JSON)"),
                                          QStringLiteral("optimizerOverviewDetails"),
                                          overviewText_, false));
    lay->addStretch(1);
    return wrapScrollable(w);
}

QWidget *OptimizationPage::buildAddonsTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(8);

    addonSummary_ = label(tr("Select an add-on profiling mode to see which packs take the most server time."), "muted");
    addonSummary_->setWordWrap(true);
    lay->addWidget(addonSummary_);

    auto *bar = new QHBoxLayout;
    addonModeCombo_ = new QComboBox;
    addonModeCombo_->addItems({"off", "basic", "detailed", "adaptive"});
    addonModeCombo_->setToolTip(tr("basic = ultra-light averages only; detailed/adaptive = adds median and p95 high-end timing."));
    auto *applyMode = new ActionButton(tr("Apply mode"), "configuration");
    auto *auditBtn = new ActionButton(tr("Run audit"), "search");
    auto *hotspotsBtn = new ActionButton(tr("Hotspots"), "performance");
    auto *policiesBtn = new ActionButton(tr("Policies"), "configuration");
    ipcButtons_.append({applyMode, auditBtn, hotspotsBtn, policiesBtn});
    connect(applyMode, &QPushButton::clicked, this, [this] {
        sendIpc("addons.set_mode", {{"mode", addonModeCombo_->currentText()}},
                [this](bool ok, const QString &, const QJsonObject &) { if (ok && boundServer_) boundServer_->optimizer().refreshSnapshot(); });
    });
    connect(auditBtn, &QPushButton::clicked, this, [this] {
        sendIpc("addons.audit", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) addonText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(hotspotsBtn, &QPushButton::clicked, this, [this] {
        sendIpc("addons.hotspots", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) addonText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(policiesBtn, &QPushButton::clicked, this, [this] {
        sendIpc("addons.policies", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) addonText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    auto *moreBtn = new ActionButton(tr("More"), "files");
    auto *moreMenu = new QMenu(moreBtn);
    moreMenu->addAction(auditBtn->text(), auditBtn, &QPushButton::click);
    moreMenu->addAction(hotspotsBtn->text(), hotspotsBtn, &QPushButton::click);
    moreMenu->addAction(policiesBtn->text(), policiesBtn, &QPushButton::click);
    moreBtn->setMenu(moreMenu);
    auditBtn->hide();
    hotspotsBtn->hide();
    policiesBtn->hide();
    bar->addWidget(label(tr("Profiling mode:"), "caption"));
    bar->addWidget(addonModeCombo_);
    bar->addWidget(applyMode);
    bar->addWidget(moreBtn);
    bar->addStretch();
    lay->addLayout(bar);

    auto *hint = label(tr("Tip: Median is the typical execution time. p95 is the high-end measurement (slowest 5% of observed calls) — available in detailed or adaptive mode."), "caption");
    hint->setWordWrap(true);
    lay->addWidget(hint);

    addonTable_ = new QTableWidget(0, 6);
    addonTable_->setObjectName("optimizerAddonTable");
    addonTable_->setHorizontalHeaderLabels({tr("Add-on"), tr("Category"), tr("Runs"), tr("Average (µs)"), tr("Typical (µs)"), tr("High-end p95 (µs)")});
    addonTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    addonTable_->horizontalHeaderItem(5)->setToolTip(tr("High-end measurement covering the slowest 5% of observed calls."));
    addonTable_->setMinimumHeight(140);
    addonTable_->setMaximumHeight(220);
    lay->addWidget(addonTable_);

    addonText_ = makeReadOnlyLog("optimizerAddonText");
    lay->addWidget(new CollapsibleSection(tr("Technical details (JSON)"),
                                          QStringLiteral("optimizerAddonDetails"),
                                          addonText_, false));
    lay->addStretch(1);
    return wrapScrollable(w);
}

QWidget *OptimizationPage::buildWorkloadTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(8);

    workloadSummary_ = label(tr("Track entity activity, busy world regions, and safe Entity Governor recommendations."), "muted");
    workloadSummary_->setWordWrap(true);
    lay->addWidget(workloadSummary_);

    auto *bar = new QHBoxLayout;
    workloadModeCombo_ = new QComboBox;
    workloadModeCombo_->addItems({"disabled", "monitoring", "advisory", "adaptive"});
    workloadModeCombo_->setToolTip(tr("Choose whether the Entity Governor only observes, recommends actions, or adapts safely."));
    auto *applyMode = new ActionButton(tr("Set governor mode"), "configuration");
    auto *hotspotsBtn = new ActionButton(tr("Hotspots"), "performance");
    auto *incidentsBtn = new ActionButton(tr("Incidents"), "performance");
    auto *assessBtn = new ActionButton(tr("Full assessment"), "search");
    ipcButtons_.append({applyMode, hotspotsBtn, incidentsBtn, assessBtn});
    connect(applyMode, &QPushButton::clicked, this, [this] {
        sendIpc("workload.set_mode", {{"mode", workloadModeCombo_->currentText()}});
    });
    connect(hotspotsBtn, &QPushButton::clicked, this, [this] {
        sendIpc("workload.hotspots", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) workloadText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(incidentsBtn, &QPushButton::clicked, this, [this] {
        sendIpc("workload.incidents", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) workloadText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(assessBtn, &QPushButton::clicked, this, [this] {
        sendIpc("workload.assess", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) workloadText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    auto *moreBtn = new ActionButton(tr("More"), "files");
    auto *moreMenu = new QMenu(moreBtn);
    moreMenu->addAction(hotspotsBtn->text(), hotspotsBtn, &QPushButton::click);
    moreMenu->addAction(incidentsBtn->text(), incidentsBtn, &QPushButton::click);
    moreMenu->addAction(assessBtn->text(), assessBtn, &QPushButton::click);
    moreBtn->setMenu(moreMenu);
    hotspotsBtn->hide();
    incidentsBtn->hide();
    assessBtn->hide();
    bar->addWidget(label(tr("Entity Governor:"), "caption"));
    bar->addWidget(workloadModeCombo_);
    bar->addWidget(applyMode);
    bar->addWidget(moreBtn);
    bar->addStretch();
    lay->addLayout(bar);

    workloadText_ = makeReadOnlyLog("optimizerWorkloadText");
    lay->addWidget(new CollapsibleSection(tr("Technical details (JSON)"),
                                          QStringLiteral("optimizerWorkloadDetails"),
                                          workloadText_, false));
    lay->addStretch(1);
    return wrapScrollable(w);
}

QWidget *OptimizationPage::buildAutotuneTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(8);

    tuneSummary_ = label(tr("Preview hardware-aware server.properties tuning plans before applying. Backups are created automatically."), "muted");
    tuneSummary_->setWordWrap(true);
    lay->addWidget(tuneSummary_);

    auto *bar = new QHBoxLayout;
    tuneProfileCombo_ = new QComboBox;
    tuneProfileCombo_->addItems({"conservative", "balanced", "performance", "custom"});
    tuneModeCombo_ = new QComboBox;
    tuneModeCombo_->addItems({"disabled", "monitoring", "advisory", "assisted"});
    auto *planBtn = new ActionButton(tr("Generate & preview plan"), "search");
    auto *applyBtn = new ActionButton(tr("Apply plan…"), "configuration");
    auto *rollbackBtn = new ActionButton(tr("Rollback last"), "refresh");
    auto *historyBtn = new ActionButton(tr("History"), "files");
    ipcButtons_.append({planBtn, applyBtn, rollbackBtn, historyBtn});
    connect(planBtn, &QPushButton::clicked, this, [this] {
        sendIpc("autotune.set_profile", {{"profile", tuneProfileCombo_->currentText()}}, [this](bool, const QString &, const QJsonObject &) {
            sendIpc("autotune.plan", {}, [this](bool ok, const QString &, const QJsonObject &p) {
                if (ok) tuneText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
            });
        });
    });
    connect(applyBtn, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Confirm optimization apply"),
                tr("Apply the previewed tuning plan to server.properties? Automatic mode is unavailable; gameplay-affecting changes remain blocked unless explicitly enabled in Optimizer config."),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        sendIpc("autotune.set_mode", {{"mode", tuneModeCombo_->currentText()}}, [this](bool, const QString &, const QJsonObject &) {
            sendIpc("autotune.apply", {{"confirm", true}}, [this](bool ok, const QString &, const QJsonObject &p) {
                if (ok) tuneText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
            });
        });
    });
    connect(rollbackBtn, &QPushButton::clicked, this, [this] {
        sendIpc("autotune.rollback", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) tuneText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(historyBtn, &QPushButton::clicked, this, [this] {
        sendIpc("autotune.history", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) tuneText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    auto *moreBtn = new ActionButton(tr("More"), "files");
    auto *moreMenu = new QMenu(moreBtn);
    moreMenu->addAction(rollbackBtn->text(), rollbackBtn, &QPushButton::click);
    moreMenu->addAction(historyBtn->text(), historyBtn, &QPushButton::click);
    moreBtn->setMenu(moreMenu);
    rollbackBtn->hide();
    historyBtn->hide();
    bar->addWidget(label(tr("Profile:"), "caption"));
    bar->addWidget(tuneProfileCombo_);
    bar->addWidget(label(tr("Mode:"), "caption"));
    bar->addWidget(tuneModeCombo_);
    bar->addWidget(planBtn);
    bar->addWidget(applyBtn);
    bar->addWidget(moreBtn);
    bar->addStretch();
    lay->addLayout(bar);

    auto *note = label(tr("Safety guarantee: automatic gameplay-altering changes are disabled by default and fail closed on stock Bedrock Dedicated Server."), "caption");
    note->setWordWrap(true);
    lay->addWidget(note);

    tuneText_ = makeReadOnlyLog("optimizerTuneText");
    lay->addWidget(new CollapsibleSection(tr("Plan preview & technical details (JSON)"),
                                          QStringLiteral("optimizerTuneDetails"),
                                          tuneText_, false));
    lay->addStretch(1);
    return wrapScrollable(w);
}

QWidget *OptimizationPage::buildWorldPrepTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(10);

    // Primary card: plain-language status, progress bar, common controls & safety notice
    wpPersistenceBadge_ = new QLabel(tr("Safety note (Gate B Open): Loaded chunks are observed during generation, but Bedrock does not expose proof of permanent LevelDB writes."));
    wpPersistenceBadge_->setObjectName("worldPrepGateBNotice");
    wpPersistenceBadge_->setWordWrap(true);
    lay->addWidget(wpPersistenceBadge_);

    wpStatusLabel_ = label(tr("State: idle"), "cardTitle");
    wpStatusLabel_->setWordWrap(true);
    wpStatusLabel_->setTextFormat(Qt::PlainText);
    lay->addWidget(wpStatusLabel_);

    wpProgressBar_ = new QProgressBar;
    wpProgressBar_->setObjectName("worldPrepProgressBar");
    wpProgressBar_->setRange(0, 100);
    wpProgressBar_->setValue(0);
    wpProgressBar_->setFormat(tr("No active preparation job"));
    lay->addWidget(wpProgressBar_);

    // Common options visible immediately
    auto *commonForm = new QFormLayout;
    auto *row1 = new QHBoxLayout;
    wpDimCombo_ = new QComboBox; wpDimCombo_->addItems({"overworld", "nether", "the_end"});
    wpShapeCombo_ = new QComboBox; wpShapeCombo_->addItems({"circle", "square"});
    wpCenterX_ = new QSpinBox; wpCenterX_->setRange(-1000000, 1000000);
    wpCenterZ_ = new QSpinBox; wpCenterZ_->setRange(-1000000, 1000000);
    wpRadius_ = new QSpinBox; wpRadius_->setRange(0, 100000); wpRadius_->setValue(12);
    row1->addWidget(wpDimCombo_);
    row1->addWidget(wpShapeCombo_);
    row1->addWidget(label("X:", "caption")); row1->addWidget(wpCenterX_);
    row1->addWidget(label("Z:", "caption")); row1->addWidget(wpCenterZ_);
    row1->addWidget(label(tr("Radius (chunks):"), "caption")); row1->addWidget(wpRadius_);
    row1->addStretch();
    commonForm->addRow(tr("Area"), row1);
    wpSpeedPreset_ = new QComboBox;
    wpSpeedPreset_->setObjectName(QStringLiteral("worldPrepSpeedPreset"));
    wpSpeedPreset_->addItems({
        tr("Balanced (Recommended — 8×8 cells, 8 slots)"),
        tr("Fast / Maintenance (Max Speed — 10×10 cells, 10 slots)"),
        tr("Gentle (Low Impact — 6×6 cells, 4 slots)"),
        tr("Custom"),
    });
    commonForm->addRow(tr("Speed"), wpSpeedPreset_);
    wpPausePlayers_ = new QCheckBox(tr("Automatically pause when players are online"));
    wpPausePlayers_->setChecked(true);
    commonForm->addRow(tr("Player safety"), wpPausePlayers_);
    lay->addLayout(commonForm);

    auto makePlanObj = [this]() -> QJsonObject {
        bool ok = false;
        const qint64 seed = wpSeedEdit_->text().trimmed().toLongLong(&ok);
        const QString world = boundServer_
            ? readServerProperties(boundServer_->definition().directory).value("level-name") : QString{};
        if (!ok || world.isEmpty()) return {};
        return {
            {"world", world}, {"seed", seed}, {"dimension", wpDimCombo_->currentText()},
            {"shape", wpShapeCombo_->currentText()}, {"center_chunk_x", wpCenterX_->value()},
            {"center_chunk_z", wpCenterZ_->value()}, {"radius_chunks", wpRadius_->value()},
            {"cell_chunks", wpCellChunks_->value()}, {"edge_margin", wpEdgeMargin_->value()},
            {"max_areas", wpMaxAreas_->value()}, {"settle_seconds", wpSettle_->value()},
            {"disk_budget_mib", wpDiskBudget_->value()}, {"target_mspt", wpTargetMspt_->value()},
            {"pause_on_players", wpPausePlayers_->isChecked()},
        };
    };

    auto *btns = new QHBoxLayout;
    auto *previewBtn = new ActionButton(tr("Plan & preview"), "search");
    wpStartBtn_ = new ActionButton(tr("Start…"), "worlds");
    wpPauseBtn_ = new ActionButton(tr("Pause"), "configuration");
    wpResumeBtn_ = new ActionButton(tr("Resume"), "worlds");
    wpCancelBtn_ = new ActionButton(tr("Cancel"), "delete");
    ipcButtons_.append({previewBtn, wpStartBtn_, wpPauseBtn_, wpResumeBtn_, wpCancelBtn_});
    for (auto *b : {previewBtn, wpStartBtn_, wpPauseBtn_, wpResumeBtn_, wpCancelBtn_})
        btns->addWidget(b);
    btns->addStretch();
    lay->addLayout(btns);

    // Progressive disclosure: advanced settings, live ticking areas, recovery & JSON log
    auto *advBody = new QWidget;
    auto *advLay = new QVBoxLayout(advBody);
    advLay->setContentsMargins(0, 4, 0, 0);
    advLay->setSpacing(8);

    auto *advForm = new QFormLayout;
    wpSeedEdit_ = new QLineEdit;
    wpSeedEdit_->setObjectName("worldPrepSeedEdit");
    wpSeedEdit_->setPlaceholderText(tr("Exact signed 64-bit world seed (auto-filled from server.properties)"));
    advForm->addRow(tr("World seed"), wpSeedEdit_);

    auto *row2 = new QHBoxLayout;
    wpCellChunks_ = new QSpinBox; wpCellChunks_->setObjectName("worldPrepCellChunks"); wpCellChunks_->setRange(1, 10); wpCellChunks_->setValue(8);
    wpEdgeMargin_ = new QSpinBox; wpEdgeMargin_->setObjectName("worldPrepEdgeMargin"); wpEdgeMargin_->setRange(0, 4); wpEdgeMargin_->setValue(0);
    wpMaxAreas_ = new QSpinBox; wpMaxAreas_->setObjectName("worldPrepMaxAreas"); wpMaxAreas_->setRange(1, 10); wpMaxAreas_->setValue(8);
    wpSettle_ = new QSpinBox; wpSettle_->setObjectName("worldPrepSettle"); wpSettle_->setRange(0, 30); wpSettle_->setValue(0);
    wpDiskBudget_ = new QSpinBox; wpDiskBudget_->setObjectName("worldPrepDiskBudget"); wpDiskBudget_->setRange(16, 65536); wpDiskBudget_->setValue(4096);
    wpTargetMspt_ = new QDoubleSpinBox; wpTargetMspt_->setObjectName("worldPrepTargetMspt"); wpTargetMspt_->setRange(10.0, 48.0); wpTargetMspt_->setValue(40.0);
    row2->addWidget(label(tr("Cell:"), "caption")); row2->addWidget(wpCellChunks_);
    row2->addWidget(label(tr("Margin:"), "caption")); row2->addWidget(wpEdgeMargin_);
    row2->addWidget(label(tr("Slots:"), "caption")); row2->addWidget(wpMaxAreas_);
    row2->addWidget(label(tr("Settle s:"), "caption")); row2->addWidget(wpSettle_);
    row2->addWidget(label(tr("Disk MiB:"), "caption")); row2->addWidget(wpDiskBudget_);
    row2->addWidget(label(tr("Target MSPT:"), "caption")); row2->addWidget(wpTargetMspt_);
    row2->addStretch();
    advForm->addRow(tr("Governor & layout"), row2);
    advLay->addLayout(advForm);

    connect(wpSpeedPreset_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx == 3 || wpApplyingPreset_) return;
        wpApplyingPreset_ = true;
        if (idx == 0) { // Balanced (Recommended)
            wpCellChunks_->setValue(8);
            wpEdgeMargin_->setValue(0);
            wpMaxAreas_->setValue(8);
            wpSettle_->setValue(0);
            wpTargetMspt_->setValue(40.0);
        } else if (idx == 1) { // Fast / Maintenance (Max Speed)
            wpCellChunks_->setValue(10);
            wpEdgeMargin_->setValue(0);
            wpMaxAreas_->setValue(10);
            wpSettle_->setValue(0);
            wpTargetMspt_->setValue(46.0);
        } else if (idx == 2) { // Gentle (Low Impact)
            wpCellChunks_->setValue(6);
            wpEdgeMargin_->setValue(1);
            wpMaxAreas_->setValue(4);
            wpSettle_->setValue(1);
            wpTargetMspt_->setValue(30.0);
        }
        wpApplyingPreset_ = false;
    });
    const auto markCustomPreset = [this] {
        if (!wpApplyingPreset_ && wpSpeedPreset_ && wpSpeedPreset_->currentIndex() != 3) {
            wpApplyingPreset_ = true;
            wpSpeedPreset_->setCurrentIndex(3);
            wpApplyingPreset_ = false;
        }
    };
    connect(wpCellChunks_, &QSpinBox::valueChanged, this, markCustomPreset);
    connect(wpEdgeMargin_, &QSpinBox::valueChanged, this, markCustomPreset);
    connect(wpMaxAreas_, &QSpinBox::valueChanged, this, markCustomPreset);
    connect(wpSettle_, &QSpinBox::valueChanged, this, markCustomPreset);
    connect(wpTargetMspt_, &QDoubleSpinBox::valueChanged, this, markCustomPreset);

    auto *advBtns = new QHBoxLayout;
    wpRecoveryBtn_ = new ActionButton(tr("Recovery"), "refresh");
    wpRecoveryClearBtn_ = new ActionButton(tr("Clear recovery…"), "delete");
    auto *histBtn = new ActionButton(tr("History"), "files");
    ipcButtons_.append({wpRecoveryBtn_, wpRecoveryClearBtn_, histBtn});
    advBtns->addWidget(wpRecoveryBtn_);
    advBtns->addWidget(wpRecoveryClearBtn_);
    advBtns->addWidget(histBtn);
    advBtns->addStretch();
    advLay->addLayout(advBtns);

    wpAreasTable_ = new QTableWidget(0, 5);
    wpAreasTable_->setObjectName("worldPrepAreasTable");
    wpAreasTable_->setHorizontalHeaderLabels({tr("Slot"), tr("Cell"), tr("Loaded/Expected"), tr("Stage"), tr("Attempt")});
    wpAreasTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    wpAreasTable_->setMaximumHeight(140);
    advLay->addWidget(wpAreasTable_);

    wpDetailText_ = makeReadOnlyLog("worldPrepDetailText");
    advLay->addWidget(wpDetailText_);

    lay->addWidget(new CollapsibleSection(tr("Advanced details, active ticking areas && recovery"),
                                          QStringLiteral("worldPrepAdvancedDetails"),
                                          advBody, false));

    wpAttributionLabel_ = label(tr("Chunkize was originally created by ozz (ozorical) — https://github.com/ozorical/Chunkize (MIT License). Special thanks to ozz for providing Chunkize free for everyone!"), "muted");
    wpAttributionLabel_->setObjectName("chunkizeAttribution");
    wpAttributionLabel_->setWordWrap(true);
    lay->addWidget(wpAttributionLabel_);
    lay->addStretch(1);

    connect(previewBtn, &QPushButton::clicked, this, [this, makePlanObj] {
        populateWorldPrepSeed();
        const auto plan = makePlanObj();
        if (plan.isEmpty()) { status_->setText(tr("Enter exact signed 64-bit world seed under Advanced details first.")); return; }
        sendIpc("worldprep.plan", {{"plan", plan}}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(wpStartBtn_, &QPushButton::clicked, this, [this, makePlanObj] {
        populateWorldPrepSeed();
        const auto plan = makePlanObj();
        if (plan.isEmpty()) { status_->setText(tr("Enter exact signed 64-bit world seed under Advanced details first.")); return; }
        if (QMessageBox::question(this, tr("Confirm world preparation"),
                tr("Save and start this world-preparation plan on the active disposable/backed-up world? Gate B remains OPEN (loaded chunks observed != durable LevelDB persistence)."),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        sendIpc("worldprep.save_plan", {{"plan", plan}}, [this](bool ok, const QString &, const QJsonObject &) {
            if (!ok) return;
            sendIpc("worldprep.start", {{"confirm", true}}, [this](bool ok2, const QString &, const QJsonObject &p) {
                if (ok2) {
                    wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
                    SoundManager::feedbackEvent(this, SoundEvent::WorldPrepStart);
                    if (boundServer_) boundServer_->optimizer().refreshSnapshot();
                    refreshWorldPrepAreas();
                }
            });
        });
    });
    connect(wpPauseBtn_, &QPushButton::clicked, this, [this] {
        sendIpc("worldprep.pause", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) {
                wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
                SoundManager::feedbackEvent(this, SoundEvent::WorldPrepPause);
                if (boundServer_) boundServer_->optimizer().refreshSnapshot();
                refreshWorldPrepAreas();
            }
        });
    });
    connect(wpResumeBtn_, &QPushButton::clicked, this, [this] {
        sendIpc("worldprep.resume", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) {
                wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
                SoundManager::feedbackEvent(this, SoundEvent::WorldPrepStart);
                if (boundServer_) boundServer_->optimizer().refreshSnapshot();
                refreshWorldPrepAreas();
            }
        });
    });
    connect(wpCancelBtn_, &QPushButton::clicked, this, [this] {
        sendIpc("worldprep.cancel", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) {
                wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
                if (boundServer_) boundServer_->optimizer().refreshSnapshot();
                refreshWorldPrepAreas();
            }
        });
    });
    connect(wpRecoveryBtn_, &QPushButton::clicked, this, [this] {
        sendIpc("worldprep.recovery", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(wpRecoveryClearBtn_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::warning(this, tr("Clear recovery state"),
                tr("Delete the persisted world-preparation progress file and interrupted marker? Ensure no ticking areas remain."),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        sendIpc("worldprep.recovery_clear", {{"confirm", true}}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(histBtn, &QPushButton::clicked, this, [this] {
        sendIpc("worldprep.history", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });

    return wrapScrollable(w);
}

QWidget *OptimizationPage::buildDiagnosticsAndReportsTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(10);

    // Live Diagnostics
    lay->addWidget(label(tr("Live Diagnostics"), "section"));
    diagSummary_ = label(tr("Inspect OS process metrics, host hardware, incidents, and boundary observer details."), "muted");
    diagSummary_->setWordWrap(true);
    lay->addWidget(diagSummary_);

    auto *dbar = new QHBoxLayout;
    auto *procBtn = new ActionButton(tr("Process"), "performance");
    auto *hwBtn = new ActionButton(tr("Hardware"), "performance");
    auto *nativeBtn = new ActionButton(tr("Boundary observer"), "search");
    auto *incBtn = new ActionButton(tr("Incidents"), "performance");
    ipcButtons_.append({procBtn, hwBtn, nativeBtn, incBtn});
    connect(procBtn, &QPushButton::clicked, this, [this] {
        sendIpc("diagnostics.process", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) diagText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(hwBtn, &QPushButton::clicked, this, [this] {
        sendIpc("diagnostics.hardware", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) diagText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(nativeBtn, &QPushButton::clicked, this, [this] {
        sendIpc("diagnostics.native", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) diagText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(incBtn, &QPushButton::clicked, this, [this] {
        sendIpc("diagnostics.incidents", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) diagText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    for (auto *b : {procBtn, hwBtn, nativeBtn, incBtn}) dbar->addWidget(b);
    dbar->addStretch();
    lay->addLayout(dbar);

    diagText_ = makeReadOnlyLog("optimizerDiagText");
    lay->addWidget(new CollapsibleSection(tr("Diagnostic output (JSON)"),
                                          QStringLiteral("optimizerDiagDetails"),
                                          diagText_, false));

    // Advisor Reports & Pack Tools
    lay->addWidget(label(tr("Advisor Reports & Pack Tools"), "section"));
    auto *actions = new QHBoxLayout;
    refresh_ = new ActionButton(tr("Read saved report"), "refresh");
    export_ = new ActionButton(tr("Export new advisor report"), "files");
    worldPreparation_ = new ActionButton(tr("World preparation…"), "worlds");
    connect(worldPreparation_, &QPushButton::clicked, this, [this] {
        if (auto *server = manager_.active()) showWorldPreparation(this, *server);
    });
    actions->addWidget(refresh_);
    actions->addWidget(export_);
    actions->addWidget(worldPreparation_);
    actions->addStretch();
    lay->addLayout(actions);

    auto *tools = new QHBoxLayout;
    auto *inspect = new ActionButton(tr("Inspect add-on source…"), "search");
    tools->addWidget(inspect);
    connect(inspect, &QPushButton::clicked, this, [this, inspect] {
        const auto path = QFileDialog::getExistingDirectory(this, tr("Select an authorized loose add-on"));
        if (path.isEmpty()) return;
        QString profile;
        const auto includeProfile = QMessageBox::question(this, tr("Add-on Performance Advisor"),
            tr("Include a saved Optimizer profiling report to show evidence for this pack?"),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No);
        if (includeProfile == QMessageBox::Cancel) return;
        if (includeProfile == QMessageBox::Yes) {
            profile = QFileDialog::getOpenFileName(this, tr("Select a saved Optimizer profiling report"), {}, tr("JSON report (*.json)"));
            if (profile.isEmpty()) return;
        }
        inspect->setEnabled(false);
        inspect->setText(tr("Inspecting add-on…"));
        auto *worker = new QFutureWatcher<OptimizerToolkitReport>(this);
        connect(worker, &QFutureWatcher<OptimizerToolkitReport>::finished, this, [this, inspect, worker] {
            const auto result = worker->result();
            worker->deleteLater();
            inspect->setEnabled(true);
            inspect->setText(tr("Inspect add-on source…"));
            if (!isVisible()) return;
            QDialog report(this);
            report.setWindowTitle(tr("Add-on Performance Advisor"));
            report.resize(760, 480);
            auto *rlay = new QVBoxLayout(&report);
            auto *text = new QPlainTextEdit;
            text->setReadOnly(true);
            text->setPlainText(result.error.isEmpty()
                ? QJsonDocument(result.data).toJson(QJsonDocument::Indented) : result.error);
            rlay->addWidget(text);
            auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
            connect(buttons, &QDialogButtonBox::rejected, &report, &QDialog::reject);
            rlay->addWidget(buttons);
            report.exec();
        });
        worker->setFuture(QtConcurrent::run([path, profile] { return inspectOptimizerPack(path, profile); }));
    });
#ifdef Q_OS_WIN
    auto *bake = new ActionButton(tr("Optimize loose packs…"), "files");
    tools->addWidget(bake);
    connect(bake, &QPushButton::clicked, this, [this, bake] { bakePacks(bake); });
#endif
    auto *compare = new ActionButton(tr("Compare advisor reports…"), "performance");
    tools->addWidget(compare);
    connect(compare, &QPushButton::clicked, this, [this, compare] { compareReports(compare); });
    tools->addStretch();
    lay->addLayout(tools);

    report_ = makeReadOnlyLog("optimizationAdvisorReport");
    lay->addWidget(report_, 1);

    auto *review = new QHBoxLayout;
    apply_ = new ActionButton(tr("Apply reviewed tuning…"), "configuration");
    profile_ = new QComboBox;
    profile_->setAccessibleName(tr("Optimizer profile"));
    profile_->addItem(tr("Safe"), "safe");
    profile_->addItem(tr("Balanced"), "balanced");
    profile_->addItem(tr("Extreme"), "extreme");
    profileApply_ = new ActionButton(tr("Save profile…"), "configuration");
    review->addWidget(apply_);
    review->addStretch();
    review->addWidget(profile_);
    review->addWidget(profileApply_);
    lay->addLayout(review);

    connect(refresh_, &QPushButton::clicked, this, &OptimizationPage::refresh);
    connect(export_, &QPushButton::clicked, this, &OptimizationPage::exportAdvisor);
    connect(apply_, &QPushButton::clicked, this, [this] { applyPlan(false); });
    connect(profileApply_, &QPushButton::clicked, this, [this] { applyPlan(true); });
    return wrapScrollable(w);
}

QWidget *OptimizationPage::buildAdvancedSettingsTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(12);

    // 1. Internal WorkerPool
    lay->addWidget(label(tr("Internal WorkerPool"), "section"));
    workersNotice_ = label(tr("Runs Optimizer's own background work only (file hashing, actor summaries, progress saving). It does NOT multithread the Bedrock Dedicated Server engine (Gate A: Unsupported)."), "muted");
    workersNotice_->setWordWrap(true);
    lay->addWidget(workersNotice_);
    workersSummary_ = label(tr("WorkerPool status: Unavailable"), "caption");
    lay->addWidget(workersSummary_);

    auto *wbar = new QHBoxLayout;
    workersToggleBtn_ = new ActionButton(tr("Toggle WorkerPool"), "configuration");
    auto *refreshWorkers = new ActionButton(tr("Refresh workers"), "refresh");
    ipcButtons_.append({workersToggleBtn_, refreshWorkers});
    connect(workersToggleBtn_, &QPushButton::clicked, this, [this] {
        const bool cur = boundServer_ && boundServer_->optimizer().snapshot().value("workers").toObject().value("enabled").toBool(true);
        sendIpc("workers.set_enabled", {{"enabled", !cur}}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) {
                workersText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
                if (boundServer_) boundServer_->optimizer().refreshSnapshot();
            }
        });
    });
    connect(refreshWorkers, &QPushButton::clicked, this, [this] {
        sendIpc("workers.status", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) workersText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    wbar->addWidget(workersToggleBtn_);
    wbar->addWidget(refreshWorkers);
    wbar->addStretch();
    lay->addLayout(wbar);

    workersText_ = makeReadOnlyLog("optimizerWorkersText");
    lay->addWidget(new CollapsibleSection(tr("WorkerPool technical status (JSON)"),
                                          QStringLiteral("optimizerWorkersDetails"),
                                          workersText_, false));

    // 2. Capabilities & Compatibility
    lay->addWidget(label(tr("Capabilities & Compatibility"), "section"));
    capsTable_ = new QTableWidget(0, 7);
    capsTable_->setObjectName("optimizerCapsTable");
    capsTable_->setHorizontalHeaderLabels({tr("Capability"), tr("State"), tr("Detected"), tr("Supported"), tr("Validated"), tr("Enabled"), tr("Why / Notes")});
    capsTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    capsTable_->horizontalHeader()->setStretchLastSection(true);
    capsTable_->setMinimumHeight(180);
    lay->addWidget(capsTable_);

    evidenceLabel_ = label(tr("Verified baselines:\n"
                              "• Endstone 0.11.17 / BDS 1.26.70.3: Live validated (including player join/leave auto-pause)\n"
                              "• Endstone 0.11.18 / BDS 1.26.71.1: Live validated end-to-end with Manager + Minecraft client (Tests A–F, L, M)\n"
                              "• Windows x64 & Linux x86-64: Release builds, unit tests, ASan+UBSan (Linux), and upgrade/rollback verified\n"
                              "• Gate A (BDS engine threading): Unsupported · Gate B (durable LevelDB proof): Open"), "muted");
    evidenceLabel_->setWordWrap(true);
    lay->addWidget(evidenceLabel_);

    // 3. Optimizer Configuration (config.json)
    auto *cfgBody = new QWidget;
    auto *cfgLay = new QVBoxLayout(cfgBody);
    cfgLay->setContentsMargins(0, 4, 0, 0);
    cfgLay->setSpacing(6);
    auto *cbar = new QHBoxLayout;
    auto *loadBtn = new ActionButton(tr("Load from Optimizer"), "refresh");
    auto *validateBtn = new ActionButton(tr("Validate"), "search");
    auto *saveBtn = new ActionButton(tr("Apply config…"), "configuration");
    ipcButtons_.append({loadBtn, validateBtn, saveBtn});
    connect(loadBtn, &QPushButton::clicked, this, [this] {
        sendIpc("config.get", {}, [this](bool ok, const QString &code, const QJsonObject &p) {
            if (ok) {
                configEditor_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
                configStatus_->setText(tr("Loaded authoritative Optimizer config.json."));
            } else configStatus_->setText(tr("Load failed: %1").arg(code));
        });
    });
    connect(validateBtn, &QPushButton::clicked, this, [this] {
        const auto doc = QJsonDocument::fromJson(configEditor_->toPlainText().toUtf8());
        if (!doc.isObject()) { configStatus_->setText(tr("Invalid JSON object.")); return; }
        sendIpc("config.validate", {{"config", doc.object()}}, [this](bool ok, const QString &code, const QJsonObject &p) {
            configStatus_->setText(ok ? tr("Configuration valid.") : tr("Invalid (%1): %2").arg(code, p.value("error").toString()));
        });
    });
    connect(saveBtn, &QPushButton::clicked, this, [this] {
        const auto doc = QJsonDocument::fromJson(configEditor_->toPlainText().toUtf8());
        if (!doc.isObject()) { configStatus_->setText(tr("Invalid JSON object.")); return; }
        if (QMessageBox::question(this, tr("Apply Optimizer configuration"),
                tr("Validate, atomically write, and reload Optimizer config.json? Unknown fields are preserved."),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        sendIpc("config.apply", {{"confirm", true}, {"config", doc.object()}}, [this](bool ok, const QString &code, const QJsonObject &p) {
            configStatus_->setText(ok ? tr("Configuration applied and reloaded.") : tr("Apply failed (%1): %2").arg(code, p.value("error").toString()));
        });
    });
    cbar->addWidget(loadBtn);
    cbar->addWidget(validateBtn);
    cbar->addWidget(saveBtn);
    cbar->addStretch();
    cfgLay->addLayout(cbar);
    configEditor_ = new QPlainTextEdit;
    configEditor_->setObjectName("optimizerConfigEditor");
    configEditor_->setMinimumHeight(180);
    cfgLay->addWidget(configEditor_);
    configStatus_ = label({}, "caption");
    configStatus_->setWordWrap(true);
    cfgLay->addWidget(configStatus_);

    lay->addWidget(new CollapsibleSection(tr("Optimizer configuration (config.json)"),
                                          QStringLiteral("optimizerConfigSection"),
                                          cfgBody, false));
    lay->addStretch(1);
    return wrapScrollable(w);
}

void OptimizationPage::updateFromIpc()
{
    if (!boundServer_) {
        connBadge_->setBadge(tr("No server"), NoticeTone::Muted);
        ipcStatus_->setText(tr("Select an Endstone server."));
        if (healthBadge_) healthBadge_->setBadge(tr("Unavailable"), NoticeTone::Muted);
        updateIpcButtonStates();
        return;
    }
    const auto &ipc = boundServer_->optimizer();
    const bool ok = ipc.isConnected();
    connBadge_->setBadge(ok ? tr("IPC Connected") : tr("IPC Offline"),
                         ok ? NoticeTone::Accent : (ipc.state() == OptimizerConnection::State::AuthenticationFailed ? NoticeTone::Error : NoticeTone::Muted));
    ipcStatus_->setText(ipc.statusText());
    updateIpcButtonStates();
    const auto snap = ipc.snapshot();
    if (snap.isEmpty()) {
        if (!ok) {
            if (wpAreasTable_) wpAreasTable_->setRowCount(0);
            if (wpStatusLabel_) wpStatusLabel_->setText(tr("State: offline — %1").arg(ipc.statusText()));
            if (healthBadge_) healthBadge_->setBadge(
                ipc.state() == OptimizerConnection::State::AuthenticationFailed ? tr("Failed") : tr("Unavailable"),
                ipc.state() == OptimizerConnection::State::AuthenticationFailed ? NoticeTone::Error : NoticeTone::Muted);
            if (ovTpsMspt_) ovTpsMspt_->setText(tr("Unavailable"));
            if (ovRuntime_) ovRuntime_->setText(tr("Optimizer IPC offline"));
            if (ovAddons_) ovAddons_->setText(installedPacks_.isEmpty()
                ? tr("Unavailable") : tr("%1 installed Bedrock pack(s)").arg(installedPacks_.size()));
            if (ovWorkload_) ovWorkload_->setText(tr("Unavailable"));
            if (ovWorkers_) ovWorkers_->setText(tr("Unavailable"));
            if (ovWorldPrep_) ovWorldPrep_->setText(tr("Unavailable"));
            if (ovIncidents_) ovIncidents_->setText(tr("Unavailable"));
            if (ovCompat_) ovCompat_->setText(tr("Gate A: Unsupported · Gate B: Open"));
            lastAddonSummaries_ = {};
            lastAddonProfMode_ = QStringLiteral("off");
            refreshAddonTable(lastAddonSummaries_, lastAddonProfMode_);
            for (QPlainTextEdit *edit : {addonText_, workloadText_, tuneText_, diagText_}) {
                if (edit) edit->setProperty("awaitingFreshSnapshot", true);
            }
        }
        return;
    }

    const QString cachePrefix = ok ? QString{}
        : tr("[Cached snapshot — IPC Offline: %1]\n").arg(ipc.statusText());
    overviewText_->setPlainText(cachePrefix + QJsonDocument(snap).toJson(QJsonDocument::Indented));

    // Populate beginner-friendly Overview health cards (never fabricate zeroes)
    const auto tel = snap.value("telemetry").toObject();
    const auto rt = snap.value("runtime").toObject();
    const auto addonObj = snap.value("addons").toObject();
    const auto profilerObj = addonObj.value("profiler").toObject();
    const QString profMode = profilerObj.value("mode").toString(QStringLiteral("off"));
    const auto workloadObj = snap.value("workload").toObject();
    const auto workersObj = snap.value("workers").toObject();
    const auto wp = snap.value("world_preparation").toObject();
    const auto diagObj = snap.value("native_diagnostics").toObject();
    const int activeIncidents = diagObj.value("incidents").toArray().size();

    if (ovTpsMspt_) {
        const QString tpsStr = tel.value("tps").isDouble() ? QString::number(tel.value("tps").toDouble(), 'f', 1) : tr("Unavailable");
        const QString msptStr = tel.value("mspt").isDouble() ? tr("%1 ms").arg(tel.value("mspt").toDouble(), 0, 'f', 1) : tr("Unavailable");
        ovTpsMspt_->setText(tr("TPS: %1 · MSPT: %2").arg(tpsStr, msptStr));
    }
    if (ovRuntime_) {
        const QString es = rt.value("endstone_version").toString();
        const QString sup = rt.value("support").toString(tr("Unknown"));
        ovRuntime_->setText(es.isEmpty() ? sup : tr("Endstone %1 · %2").arg(es, sup));
    }
    const auto summaries = profilerObj.value("summaries").toArray();
    if (ovAddons_) {
        double maxP95 = -1.0;
        for (const auto &sVal : summaries) {
            const auto v = sVal.toObject().value("p95_us");
            if (v.isDouble()) maxP95 = std::max(maxP95, v.toDouble());
        }
        if (profMode == QLatin1String("off"))
            ovAddons_->setText(tr("Disabled (profiling off)"));
        else if (maxP95 >= 0.0)
            ovAddons_->setText(tr("Mode: %1 · %2 add-on(s) · high-end %3 µs").arg(profMode).arg(summaries.size()).arg(maxP95, 0, 'f', 1));
        else
            ovAddons_->setText(tr("Mode: %1 · %2 add-on(s)").arg(profMode).arg(summaries.size()));
    }
    if (ovWorkload_) {
        const QString gMode = workloadObj.value("governor_mode").toString(workloadObj.value("mode").toString(tr("monitoring")));
        const int hotspots = workloadObj.value("active_hotspots").toInt(0);
        ovWorkload_->setText(tr("Governor: %1 · %2 hotspot(s)").arg(gMode).arg(hotspots));
    }
    if (ovWorkers_) {
        const bool wEn = workersObj.value("enabled").toBool(false);
        const auto wCount = workersObj.value("worker_count").toInteger();
        ovWorkers_->setText(wEn ? tr("Working (%1 internal threads)").arg(wCount) : tr("Disabled"));
    }
    const QString wpState = wp.value("state").toString("idle");
    const qint64 wpObs = wp.value("loaded_targets_observed").toInteger();
    const qint64 wpTargets = wp.value("targets").toInteger();
    const qint64 wpDone = wp.value("completed_cells").toInteger();
    const qint64 wpTotal = wp.value("total_cells").toInteger();
    const QString wpPause = wp.value("pause_reason").toString("none");
    if (ovWorldPrep_) {
        if (wpState == QLatin1String("idle"))
            ovWorldPrep_->setText(tr("Idle — ready to plan"));
        else if (wpState == QLatin1String("paused"))
            ovWorldPrep_->setText(tr("Paused (%1) · %2/%3 cells").arg(friendlyPauseReason(wpPause)).arg(wpDone).arg(wpTotal));
        else
            ovWorldPrep_->setText(tr("%1 · %2/%3 cells").arg(wpState).arg(wpDone).arg(wpTotal));
    }
    if (ovIncidents_) {
        ovIncidents_->setText(activeIncidents == 0 ? tr("Healthy — no active incidents")
                                                   : tr("Needs attention (%1 incident(s))").arg(activeIncidents));
    }
    if (ovCompat_) {
        ovCompat_->setText(tr("Gate A: Unsupported · Gate B: Open"));
    }
    if (healthBadge_) {
        if (!ok) {
            healthBadge_->setBadge(tr("Unavailable"), NoticeTone::Muted);
        } else if (activeIncidents > 0 || (tel.value("tps").isDouble() && tel.value("tps").toDouble() < 18.0)) {
            healthBadge_->setBadge(tr("Needs attention"), NoticeTone::Warning);
        } else if (wpState == QLatin1String("running") || wpState == QLatin1String("settling")) {
            healthBadge_->setBadge(tr("Working"), NoticeTone::Info);
        } else {
            healthBadge_->setBadge(tr("Healthy"), NoticeTone::Accent);
        }
    }

    // Sub-tab readable summary lines
    if (addonSummary_) {
        addonSummary_->setText(profMode == QLatin1String("off")
            ? tr("Profiling is currently disabled. Switch to basic, detailed, or adaptive to inspect add-on timing.")
            : tr("Active mode: %1 · Tracking %2 add-on(s).").arg(profMode).arg(summaries.size()));
    }
    if (workloadSummary_) {
        workloadSummary_->setText(tr("Active hotspots: %1 · Active incidents: %2")
            .arg(workloadObj.value("active_hotspots").toInt(0))
            .arg(workloadObj.value("active_incidents").toInt(0)));
    }
    if (workersSummary_) {
        const bool wEn = workersObj.value("enabled").toBool(false);
        workersSummary_->setText(wEn
            ? tr("WorkerPool is enabled (%1 internal worker threads). Active: %2.")
                .arg(workersObj.value("worker_count").toInteger())
                .arg(workersObj.value("active_workers").toInteger())
            : tr("WorkerPool is disabled. Enable to offload hashing and progress saving from the main tick."));
    }

    // Add-on table (honest profiling mode & percentile provenance)
    if (addonModeCombo_ && !addonModeCombo_->hasFocus()) {
        const int idx = addonModeCombo_->findText(profMode);
        if (idx >= 0) {
            const bool prevBlock = addonModeCombo_->blockSignals(true);
            addonModeCombo_->setCurrentIndex(idx);
            addonModeCombo_->blockSignals(prevBlock);
        }
    }
    lastAddonSummaries_ = summaries;
    lastAddonProfMode_ = profMode;
    refreshAddonTable(summaries, profMode);

    const bool isFreshSnapshot = property("handlingFreshSnapshot").toBool();
    auto syncDetailPane = [&](QPlainTextEdit *edit, const QJsonObject &obj) {
        if (!edit) return;
        const bool wasCachedOffline = edit->property("showingCachedOffline").toBool();
        const bool awaitingFresh = edit->property("awaitingFreshSnapshot").toBool();
        if (edit->toPlainText().isEmpty() || !ok || wasCachedOffline || (isFreshSnapshot && awaitingFresh)) {
            edit->setPlainText(cachePrefix + QJsonDocument(obj).toJson(QJsonDocument::Indented));
            edit->setProperty("showingCachedOffline", !ok);
            edit->setProperty("awaitingFreshSnapshot", !ok || !isFreshSnapshot);
        }
    };
    syncDetailPane(addonText_, addonObj);
    syncDetailPane(workloadText_, workloadObj);
    syncDetailPane(tuneText_, snap.value("autotuning").toObject());
    syncDetailPane(diagText_, diagObj);
    workersText_->setPlainText(cachePrefix + QJsonDocument(workersObj).toJson(QJsonDocument::Indented));

    // World Preparation live status + speed/ETA + animated progress bar + completion sound cue
    const double wpCpm = wp.value("chunks_per_minute").toDouble(0.0);
    const double wpCps = wpCpm > 0.0 ? (wpCpm / 60.0) : 0.0;
    QString wpSpeedEta;
    if (wpCps > 0.05)
        wpSpeedEta += tr(" · %1 chunks/s").arg(QString::number(wpCps, 'f', wpCps >= 10.0 ? 0 : 1));
    if (wp.value("eta_seconds").isDouble()) {
        const qint64 etaSec = qMax<qint64>(0, qRound64(wp.value("eta_seconds").toDouble()));
        const qint64 h = etaSec / 3600;
        const qint64 m = (etaSec % 3600) / 60;
        const qint64 s = etaSec % 60;
        const QString etaStr = h > 0 ? tr("%1h %2m").arg(h).arg(m)
                             : m > 0 ? tr("%1m %2s").arg(m).arg(s)
                                     : tr("%1s").arg(s);
        wpSpeedEta += tr(" · ETA %1").arg(etaStr);
    }
    const QString wpAsyncErr = wp.value("last_async_error").isString()
        ? tr(" · async error: %1").arg(wp.value("last_async_error").toString()) : QString{};
    wpStatusLabel_->setText(tr("%1State: %2 · Pause: %3 (manual=%4) · Observed: %5/%6 (%7/%8 cells) · Slots: %9 · Retries: %10 · Stage: %11%12%13")
        .arg(ok ? QString{} : tr("[Cached] "), wpState, wpPause)
        .arg(wp.value("user_paused").toBool() ? tr("yes") : tr("no"))
        .arg(wpObs).arg(wpTargets).arg(wpDone).arg(wpTotal)
        .arg(wp.value("active_slots").toInteger()).arg(wp.value("retry_queue").toInteger())
        .arg(wp.value("persistence_stage").toString("planned"), wpSpeedEta, wpAsyncErr));

    if (wpProgressBar_) {
        const double pct = wpTotal > 0 ? std::clamp(100.0 * static_cast<double>(wpDone) / static_cast<double>(wpTotal), 0.0, 100.0) : 0.0;
        if (wpTotal == 0) {
            wpProgressBar_->setValue(0);
            wpProgressBar_->setFormat(tr("No active preparation job"));
            lastWpProgressPct_ = 0.0;
        } else {
            wpProgressBar_->setFormat(tr("%1% (%2/%3 cells · %4%5)")
                .arg(qRound(pct)).arg(wpDone).arg(wpTotal).arg(wpState, wpSpeedEta));
            if (isVisible() && MotionController::instance().shouldAnimateWidget(wpProgressBar_, MotionController::Scope::MicroInteraction)) {
                AnimationEngine::instance().animateScalar(
                    wpProgressBar_, QStringLiteral("wpProgressAnim"), lastWpProgressPct_, pct,
                    MotionController::Scope::MicroInteraction, 220,
                    [this](double v) { if (wpProgressBar_) wpProgressBar_->setValue(qRound(v)); });
            } else {
                wpProgressBar_->setValue(qRound(pct));
            }
            lastWpProgressPct_ = pct;
        }
    }
    if (ok && wpState == QLatin1String("completed") && lastWpState_ != QLatin1String("completed") && !lastWpState_.isEmpty()) {
        SoundManager::feedbackEvent(this, SoundEvent::WorldPrepComplete);
    }
    lastWpState_ = wpState;

    if (ok && (wp.value("active_slots").toInteger() > 0 || wpState == "running" || wpState == "settling"
               || wpState == "paused" || currentSection() == "worldprep")
        && wpAreasTimer_.elapsed() >= 1000) {
        wpAreasTimer_.restart();
        refreshWorldPrepAreas();
    } else if (!ok) {
        wpAreasTable_->setRowCount(0);
    }

    // Capabilities table with plain-language Notes/Reason column
    const auto caps = snap.value("capabilities").toObject().value("capabilities").toArray();
    capsTable_->setRowCount(caps.size());
    for (int i = 0; i < caps.size(); ++i) {
        const auto c = caps[i].toObject();
        const QString cid = c.value("id").toString();
        const QString cstate = c.value("state").toString();
        const bool csup = c.value("supported").toBool();
        capsTable_->setItem(i, 0, new QTableWidgetItem(cid));
        capsTable_->setItem(i, 1, new QTableWidgetItem(cstate));
        capsTable_->setItem(i, 2, new QTableWidgetItem(c.value("detected").toBool() ? tr("yes") : tr("no")));
        capsTable_->setItem(i, 3, new QTableWidgetItem(csup ? tr("yes") : tr("no")));
        capsTable_->setItem(i, 4, new QTableWidgetItem(c.value("validated").toBool() ? tr("yes") : tr("no")));
        capsTable_->setItem(i, 5, new QTableWidgetItem(c.value("enabled").toBool() ? tr("yes") : tr("no")));
        capsTable_->setItem(i, 6, new QTableWidgetItem(capabilityReason(cid, cstate, csup)));
    }
}

void OptimizationPage::compareReports(ActionButton *button)
{
    const auto format = tr("Advisor JSON report (*.json)");
    const auto baseline = QFileDialog::getOpenFileName(this, tr("Select the baseline advisor report"), {}, format);
    if (baseline.isEmpty()) return;
    const auto current = QFileDialog::getOpenFileName(this, tr("Select the current advisor report"), {}, format);
    if (current.isEmpty()) return;
    button->setEnabled(false);
    button->setText(tr("Comparing reports…"));
    auto *worker = new QFutureWatcher<OptimizerToolkitReport>(this);
    connect(worker, &QFutureWatcher<OptimizerToolkitReport>::finished, this, [this, worker, button] {
        const auto result = worker->result();
        worker->deleteLater();
        button->setText(tr("Compare advisor reports…"));
        button->setEnabled(true);
        if (!isVisible()) return;
        QMessageBox dialog(result.error.isEmpty() ? QMessageBox::Information : QMessageBox::Warning,
            tr("Advisor report comparison"),
            result.error.isEmpty() ? QJsonDocument(result.data).toJson(QJsonDocument::Indented) : result.error,
            QMessageBox::Ok, this);
        dialog.setTextFormat(Qt::PlainText);
        dialog.exec();
    });
    worker->setFuture(QtConcurrent::run([baseline, current] { return compareOptimizerReports(baseline, current); }));
}

#ifdef Q_OS_WIN
void OptimizationPage::bakePacks(ActionButton *button)
{
    const auto *server = manager_.active();
    const auto directory = server ? server->definition().directory : QString{};
    const auto input = QFileDialog::getExistingDirectory(this, tr("Select a directory containing only loose pack folders"));
    if (input.isEmpty()) return;
    const auto bedrock = QFileDialog::getOpenFileName(this, tr("Select verified Windows Bedrock 1.26.70.3"), directory,
        tr("Bedrock Dedicated Server (bedrock_server.exe)"));
    if (bedrock.isEmpty()) return;
    const auto output = QFileDialog::getSaveFileName(this, tr("Name a new output workspace"), {}, {},
        nullptr, QFileDialog::DontConfirmOverwrite);
    if (output.isEmpty()) return;
    if (QMessageBox::question(this, tr("Review pack optimization"),
            tr("Build BRARCHIVE copies from %1 in %2?").arg(QDir::toNativeSeparators(input), QDir::toNativeSeparators(output)),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    button->setEnabled(false);
    button->setText(tr("Optimizing packs…"));
    auto *worker = new QFutureWatcher<OptimizerToolkitReport>(this);
    connect(worker, &QFutureWatcher<OptimizerToolkitReport>::finished, this, [this, worker, button] {
        const auto result = worker->result();
        worker->deleteLater();
        button->setEnabled(true);
        button->setText(tr("Optimize loose packs…"));
        if (!isVisible()) return;
        QMessageBox summary(result.error.isEmpty() ? QMessageBox::Information : QMessageBox::Warning,
            tr("Pack optimization"),
            result.error.isEmpty() ? QJsonDocument(result.data).toJson(QJsonDocument::Indented) : result.error,
            QMessageBox::Ok, this);
        summary.setTextFormat(Qt::PlainText);
        summary.exec();
    });
    worker->setFuture(QtConcurrent::run([bedrock, input, output] { return bakeOptimizerPacks(bedrock, input, output); }));
}
#endif

void OptimizationPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void OptimizationPage::refresh()
{
    if (refreshing_) return;
    const auto *active = manager_.active();
    if (!active) { advisor_ = {}; render(); return; }
    const auto server = active->definition();
    refreshing_ = true;
    populateWorldPrepSeed();
    render();
    struct Result {
        OptimizerAdvisorExport report;
        bool installed;
        QString profile;
        QStringList leviInventory;
        QList<QPair<QString, QString>> packs;
    };
    auto *worker = new QFutureWatcher<Result>(this);
    connect(worker, &QFutureWatcher<Result>::finished, this, [this, worker, server] {
        const auto result = worker->result();
        worker->deleteLater();
        refreshing_ = false;
        const auto *now = manager_.active();
        if (now && now->definition().id != server.id) { refresh(); return; }
        if (now) {
            advisor_ = result.report;
            binaryPresent_ = result.installed;
            installedPacks_ = result.packs;
            if (const int index = profile_->findData(result.profile); index >= 0) profile_->setCurrentIndex(index);
            refreshAddonTable(lastAddonSummaries_, lastAddonProfMode_);
            if (addonSummary_ && !installedPacks_.isEmpty() && lastAddonSummaries_.isEmpty()) {
                addonSummary_->setText(tr("Showing %1 installed Bedrock add-on pack(s). Enable profiling (basic, detailed, or adaptive) to measure live execution time.")
                    .arg(installedPacks_.size()));
            }
        }
        if (!exportTimer_.isActive())
            status_->setText(advisor_.file.isEmpty() ? tr("No verified local advisor export is available.")
                                                     : tr("Saved report from %1").arg(advisor_.modified.toLocalTime().toString("yyyy-MM-dd HH:mm:ss")));
        QStringList details;
        if (!advisor_.data.isEmpty()) {
            details << QJsonDocument(advisor_.data).toJson(QJsonDocument::Indented);
        } else if (now && !result.leviInventory.isEmpty()) {
            details << result.leviInventory;
        } else {
            details << tr("Export an advisor report from a running compatible server with Endstone Optimizer installed.");
        }
        report_->setPlainText(details.join('\n'));
        render();
    });
    worker->setFuture(QtConcurrent::run([server] {
        const bool installed = optimizerBinaryPresent(server);
        const auto config = installed ? content::readConfig(server.directory, "plugins/optimizer/config.json") : content::ConfigFile{};
        const auto root = QJsonDocument::fromJson(config.original).object();
        QList<QPair<QString, QString>> packRows;
        const auto packs = content::installedPacks(server);
        auto isStockPack = [](const content::Pack &p) {
            const QString name = p.name.trimmed().toLower();
            const QString path = QDir::fromNativeSeparators(p.path).toLower();
            const QString leaf = path.section(QLatin1Char('/'), -1);
            auto matchesStock = [](const QString &s) {
                return s == QLatin1String("vanilla") || s.startsWith(QLatin1String("vanilla_"))
                    || s.startsWith(QLatin1String("vanilla-")) || s.startsWith(QLatin1String("vanilla "))
                    || s == QLatin1String("chemistry") || s.startsWith(QLatin1String("chemistry_"))
                    || s.startsWith(QLatin1String("chemistry-")) || s.startsWith(QLatin1String("chemistry "))
                    || s == QLatin1String("editor") || s.startsWith(QLatin1String("editor_"))
                    || s.startsWith(QLatin1String("editor-")) || s.startsWith(QLatin1String("experimental_"))
                    || s.startsWith(QLatin1String("experimental-"))
                    || s.contains(QLatin1String("minecraft vanilla"))
                    || s.contains(QLatin1String("resourcepack.vanilla"))
                    || s.contains(QLatin1String("behaviorpack.vanilla"));
            };
            return matchesStock(leaf) || matchesStock(name)
                || path.contains(QLatin1String("/behavior_packs/vanilla"))
                || path.contains(QLatin1String("/behavior_packs/chemistry"))
                || path.contains(QLatin1String("/behavior_packs/experimental"))
                || path.contains(QLatin1String("/resource_packs/vanilla"))
                || path.contains(QLatin1String("/resource_packs/chemistry"))
                || path.contains(QLatin1String("/resource_packs/editor"));
        };
        for (const auto &p : packs) {
            if (isStockPack(p))
                continue;
            const QString displayName = p.name.isEmpty() ? p.uuid : (p.version.isEmpty() ? p.name : QStringLiteral("%1 (%2)").arg(p.name, p.version));
            QString kindLabel = tr("Add-on");
            if (p.kind == content::PackKind::Behavior) kindLabel = tr("Behavior Pack");
            else if (p.kind == content::PackKind::Resource) kindLabel = tr("Resource Pack");
            if (!p.world.isEmpty()) kindLabel += tr(" · %1").arg(p.world);
            packRows.append({displayName, kindLabel});
        }
        return Result{latestOptimizerAdvisor(server), installed, root.value("general").toObject().value("profile").toString(),
            leviOptimizerInventory(server), std::move(packRows)};
    }));
}

void OptimizationPage::refreshAddonTable(const QJsonArray &summaries, const QString &profMode)
{
    if (!addonTable_) return;
    auto formatPct = [&](const QJsonValue &v) -> QString {
        if (v.isDouble()) return QString::number(v.toDouble(), 'f', 2);
        if (profMode == "off") return tr("Profiling off");
        if (profMode == "basic") return tr("Detailed/Adaptive mode");
        return tr("Waiting for samples");
    };
    QJsonArray customSummaries;
    auto isInternalPlugin = [](const QJsonObject &s) {
        const QString id = s.value("addon_id").toString().trimmed().toLower();
        const QString cat = s.value("category").toString().trimmed().toLower();
        if (id.contains(QLatin1String("endstone_optimizer"))
            || id.contains(QLatin1String("endstone-optimizer"))
            || id.contains(QLatin1String("endstone_manager_bridge"))
            || id.contains(QLatin1String("endstone-manager-bridge"))
            || id == QLatin1String("optimizer") || id == QLatin1String("companion"))
            return true;
        return cat == QLatin1String("plugin") || cat == QLatin1String("mod")
            || cat == QLatin1String("internal") || cat == QLatin1String("optimizer")
            || cat == QLatin1String("engine");
    };
    for (const auto &sVal : summaries) {
        const auto obj = sVal.toObject();
        if (!isInternalPlugin(obj))
            customSummaries.append(obj);
    }
    QSet<QString> seenNames;
    QList<QPair<QString, QString>> extraPacks;
    for (const auto &sVal : customSummaries) {
        const QString id = sVal.toObject().value("addon_id").toString().trimmed();
        if (!id.isEmpty()) seenNames.insert(id.toLower());
    }
    for (const auto &p : std::as_const(installedPacks_)) {
        const QString baseLower = p.first.section(QStringLiteral(" ("), 0, 0).trimmed().toLower();
        if (!seenNames.contains(p.first.toLower()) && !seenNames.contains(baseLower))
            extraPacks.append(p);
    }
    const int totalRows = customSummaries.size() + extraPacks.size();
    addonTable_->setRowCount(totalRows);
    int row = 0;
    for (int i = 0; i < customSummaries.size(); ++i, ++row) {
        const auto s = customSummaries[i].toObject();
        addonTable_->setItem(row, 0, new QTableWidgetItem(s.value("addon_id").toString()));
        addonTable_->setItem(row, 1, new QTableWidgetItem(s.value("category").toString()));
        addonTable_->setItem(row, 2, new QTableWidgetItem(QString::number(s.value("executions").toInteger())));
        addonTable_->setItem(row, 3, new QTableWidgetItem(reportValue(s.value("mean_us"), 2)));
        addonTable_->setItem(row, 4, new QTableWidgetItem(formatPct(s.value("median_us"))));
        addonTable_->setItem(row, 5, new QTableWidgetItem(formatPct(s.value("p95_us"))));
    }
    const QString statusNote = (profMode == QLatin1String("off")) ? tr("Installed (off)") : tr("No live samples");
    for (const auto &p : std::as_const(extraPacks)) {
        addonTable_->setItem(row, 0, new QTableWidgetItem(p.first));
        addonTable_->setItem(row, 1, new QTableWidgetItem(p.second));
        addonTable_->setItem(row, 2, new QTableWidgetItem(QStringLiteral("—")));
        addonTable_->setItem(row, 3, new QTableWidgetItem(statusNote));
        addonTable_->setItem(row, 4, new QTableWidgetItem(QStringLiteral("—")));
        addonTable_->setItem(row, 5, new QTableWidgetItem(QStringLiteral("—")));
        ++row;
    }
    if (addonSummary_ && totalRows == 0) {
        addonSummary_->setText(tr("No custom Bedrock add-ons detected in this server's packs folders."));
    }
}

void OptimizationPage::render()
{
    const auto *server = manager_.active();
    const bool supported = server && optimizerRuntimeSupported(server->definition());
    const bool offline = supported && binaryPresent_ && !server->busy() && !applying_ && !refreshing_;
    refresh_->setEnabled(server && !refreshing_ && !applying_ && !exportTimer_.isActive());
    export_->setEnabled(supported && binaryPresent_ && server->state() == ServerProcess::State::Online
        && !exportTimer_.isActive() && !refreshing_);
    worldPreparation_->setEnabled(supported && binaryPresent_ && !refreshing_ && !applying_
        && (!server->busy() || server->state() == ServerProcess::State::Online));
    worldPreparation_->setText(server && server->state() == ServerProcess::State::Online
        ? tr("World preparation controls…") : tr("World preparation plan…"));
    profile_->setEnabled(offline);
    profileApply_->setEnabled(offline);
    apply_->setEnabled(offline && (advisor_.data.value("plugin").toString() == "1.0.0"
        || advisor_.data.value("plugin").toString() == "1.1.0"
        || advisor_.data.value("plugin").toString() == "1.2.0")
        && !advisor_.data.value("tuning").toObject().value("recommendations").toArray().isEmpty());
}

void OptimizationPage::exportAdvisor()
{
    auto *server = manager_.active();
    if (!server || !export_->isEnabled()) return;
    exportServer_ = server;
    exportSession_ = server->session();
    exportSequence_ = server->sequence();
    exportPrevFile_ = advisor_.file;
    exportPrevModified_ = advisor_.modified;
    if (server->optimizer().isConnected()) {
        exportViaIpc_ = true;
        exportWait_.start();
        exportTimer_.start();
        status_->setText(tr("Requesting advisor report export via Optimizer IPC…"));
        render();
        server->optimizer().request(QStringLiteral("reports.export"), {{"kind", "advisor"}},
            [this](bool ok, const QString &code, const QJsonObject &p) {
                if (!ok) {
                    exportTimer_.stop();
                    exportViaIpc_ = false;
                    status_->setText(tr("IPC report export rejected (%1): %2").arg(code, p.value("error").toString()));
                    render();
                } else {
                    status_->setText(tr("Waiting for Optimizer report file: %1").arg(p.value("message").toString()));
                }
            });
        return;
    }
    exportViaIpc_ = false;
    if (!server->submitCommand("eo advisor export")) {
        status_->setText(tr("The server console could not send the export command."));
        return;
    }
    exportWait_.start();
    exportTimer_.start();
    status_->setText(tr("Waiting for the server to finish the new export…"));
    render();
}

void OptimizationPage::checkExport()
{
    const auto *server = exportServer_.data();
    if (!server || server != manager_.active() || server->session() != exportSession_ || !server->running()) {
        exportTimer_.stop();
        exportViaIpc_ = false;
        status_->setText(tr("The server session changed before the report was ready."));
        render();
        return;
    }
    for (auto item = server->logs().rbegin(); item != server->logs().rend() && (*item)->sequence > exportSequence_; ++item) {
        const auto &log = **item;
        if (log.source != "OUT" || log.session != exportSession_ || log.category == LogCategory::Chat
            || !log.message.contains("[BENCHMARK-003] Report ready: advisor-")) continue;
        exportTimer_.stop();
        exportViaIpc_ = false;
        refresh();
        return;
    }
    if (exportViaIpc_) {
        const auto latest = latestOptimizerAdvisor(server->definition());
        if (!latest.file.isEmpty() && (latest.file != exportPrevFile_ || latest.modified > exportPrevModified_)) {
            exportTimer_.stop();
            exportViaIpc_ = false;
            refresh();
            return;
        }
    }
    if (exportWait_.elapsed() > 15000) {
        exportTimer_.stop();
        exportViaIpc_ = false;
        status_->setText(tr("The server did not confirm a new advisor report. Check its console."));
        render();
    }
}

void OptimizationPage::applyPlan(bool profile)
{
    const auto *active = manager_.active();
    if (!active || active->busy() || applying_ || refreshing_ || (profile ? !profileApply_->isEnabled() : !apply_->isEnabled())) return;
    const auto server = active->definition();
    const auto selected = profile_->currentData().toString();
    QMessageBox dialog(QMessageBox::Question, profile ? tr("Change Optimizer profile") : tr("Apply reviewed tuning"),
        profile ? tr("Save the %1 profile for %2? The server will use it on the next start.").arg(profile_->currentText(), server.name)
                : tr("Apply the settings listed in the saved advisor report to %1? The existing configuration is backed up first.").arg(server.name),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    dialog.setTextFormat(Qt::PlainText);
    dialog.setDefaultButton(QMessageBox::Cancel);
    if (dialog.exec() != QMessageBox::Yes) return;
    const auto *current = manager_.active();
    if (!current || current->definition().id != server.id || current->busy()) {
        status_->setText(tr("The selected server changed or started while you reviewed the settings."));
        return;
    }
    applying_ = true;
    render();
    auto *worker = new QFutureWatcher<QString>(this);
    connect(worker, &QFutureWatcher<QString>::finished, this, [this, worker] {
        const auto error = worker->result();
        worker->deleteLater();
        applying_ = false;
        status_->setText(error.isEmpty() ? tr("Configuration saved with rollback history. Changes apply on the next start.") : error);
        render();
    });
    worker->setFuture(QtConcurrent::run([server, advisor = advisor_, profile, selected] {
        return profile ? setOptimizerProfile(server, selected) : applyOptimizerTuning(server, advisor);
    }));
}
