#include "ui/pages/OptimizationPage.hpp"
#include "ui/pages/WorldPreparation.hpp"
#include "ipc/OptimizerConnection.hpp"
#include "monitoring/MonitoringService.hpp"
#include "content/Configuration.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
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
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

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
} // namespace

OptimizationPage::OptimizationPage(ServerManager &manager, MonitoringService &monitor)
    : manager_(manager), monitor_(monitor)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 14, 20, 14);
    root->setSpacing(10);

    // Top bar: title + live IPC / Gate A / Gate B badges
    auto *top = new QHBoxLayout;
    top->addWidget(label(tr("Endstone Optimizer v1.2.0 Center"), "heading"));
    top->addStretch(1);
    connBadge_ = new StatusBadge(tr("Disconnected"), NoticeTone::Muted);
    connBadge_->setObjectName("optimizerConnBadge");
    gateABadge_ = new StatusBadge(tr("Gate A: Unsupported"), NoticeTone::Warning);
    gateABadge_->setObjectName("optimizerGateABadge");
    gateBBadge_ = new StatusBadge(tr("Gate B: Open"), NoticeTone::Warning);
    gateBBadge_->setObjectName("optimizerGateBBadge");
    top->addWidget(connBadge_);
    top->addWidget(gateABadge_);
    top->addWidget(gateBBadge_);
    root->addLayout(top);

    live_ = label({}, "caption");
    live_->setWordWrap(true);
    live_->setTextFormat(Qt::PlainText);
    root->addWidget(live_);

    ipcStatus_ = label(tr("Optimizer runs independently if Manager IPC is disconnected."), "muted");
    ipcStatus_->setWordWrap(true);
    ipcStatus_->setTextFormat(Qt::PlainText);
    root->addWidget(ipcStatus_);

    // 10-section navigation tabs
    auto *tabScroll = new QScrollArea;
    tabScroll->setWidgetResizable(true);
    tabScroll->setFrameShape(QFrame::NoFrame);
    tabScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    tabScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScroll->setMaximumHeight(44);
    tabs_ = new SectionTabs;
    tabs_->setObjectName("optimizerSectionTabs");
    tabs_->addTab("overview", tr("Overview"));
    tabs_->addTab("addons", tr("Add-ons"));
    tabs_->addTab("workload", tr("Workload"));
    tabs_->addTab("autotune", tr("Autotuning"));
    tabs_->addTab("diagnostics", tr("Diagnostics"));
    tabs_->addTab("workers", tr("Workers"));
    tabs_->addTab("worldprep", tr("World Prep"));
    tabs_->addTab("reports", tr("Reports"));
    tabs_->addTab("capabilities", tr("Capabilities"));
    tabs_->addTab("config", tr("Config"));
    tabScroll->setWidget(tabs_);
    root->addWidget(tabScroll);

    stack_ = new QStackedWidget;
    stack_->addWidget(buildOverviewTab());      // 0
    stack_->addWidget(buildAddonsTab());        // 1
    stack_->addWidget(buildWorkloadTab());      // 2
    stack_->addWidget(buildAutotuneTab());      // 3
    stack_->addWidget(buildDiagnosticsTab());   // 4
    stack_->addWidget(buildWorkersTab());       // 5
    stack_->addWidget(buildWorldPrepTab());     // 6
    stack_->addWidget(buildReportsTab());       // 7
    stack_->addWidget(buildCapabilitiesTab());  // 8
    stack_->addWidget(buildConfigTab());        // 9
    root->addWidget(stack_, 1);

    tabs_->currentChanged = [this](const QString &id) { openSection(id); };
    tabs_->setCurrentId("overview", false);

    status_ = label({}, "caption");
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    root->addWidget(status_);

    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        exportTimer_.stop();
        advisor_ = {};
        binaryPresent_ = false;
        report_->clear();
        status_->clear();
        bindActiveServer();
        if (isVisible()) refresh();
    });
    connect(&manager_, &ServerManager::activityChanged, this, [this] { if (isVisible()) render(); });
    connect(&monitor_, &MonitoringService::sampled, this, [this] {
        if (isVisible()) {
            const auto *server = manager_.active();
            const auto *data = server ? monitor_.data(server->definition().id) : nullptr;
            const auto *sample = data && server->running() && !data->stopped ? data->latest() : nullptr;
            live_->setText(server ? tr("%1 · live process CPU %2 · working set %3")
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
    static const QStringList order{"overview", "addons", "workload", "autotune", "diagnostics",
                                   "workers", "worldprep", "reports", "capabilities", "config"};
    const int idx = order.indexOf(id);
    if (idx < 0) return;
    tabs_->setCurrentId(id, false);
    stack_->setCurrentIndex(idx);
    if (boundServer_ && boundServer_->optimizer().isConnected()) {
        if (id == "worldprep") {
            populateWorldPrepSeed();
            refreshWorldPrepAreas();
        }
        if (id == "config") sendIpc("config.get", {}, [this](bool ok, const QString &code, const QJsonObject &payload) {
            if (ok && configEditor_) configEditor_->setPlainText(QJsonDocument(payload).toJson(QJsonDocument::Indented));
            else if (configStatus_) configStatus_->setText(tr("Failed loading config: %1").arg(code));
        });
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
    auto *bar = new QHBoxLayout;
    auto *refreshIpcBtn = new ActionButton(tr("Refresh live snapshot"), "refresh");
    auto *retryBtn = new ActionButton(tr("Reconnect IPC"), "refresh");
    retryBtn->setObjectName("optimizerReconnectIpcBtn");
    reconnectIpcBtn_ = retryBtn;
    ipcButtons_.append(refreshIpcBtn);
    connect(refreshIpcBtn, &QPushButton::clicked, this, [this] {
        if (boundServer_) boundServer_->optimizer().refreshSnapshot();
        refresh();
    });
    connect(retryBtn, &QPushButton::clicked, this, [this] {
        if (boundServer_) boundServer_->optimizer().retry();
    });
    bar->addWidget(refreshIpcBtn);
    bar->addWidget(retryBtn);
    bar->addStretch();
    lay->addLayout(bar);
    auto *note = label(tr("Honest Scope: Gate A (proprietary BDS engine threading) is Unsupported. Gate B (durable LevelDB chunk persistence proof) is OPEN (durable_generation_verified: null)."), "muted");
    note->setWordWrap(true);
    lay->addWidget(note);
    overviewText_ = makeReadOnlyLog("optimizerOverviewText");
    lay->addWidget(overviewText_, 1);
    return w;
}

QWidget *OptimizationPage::buildAddonsTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    auto *bar = new QHBoxLayout;
    addonModeCombo_ = new QComboBox;
    addonModeCombo_->addItems({"off", "basic", "detailed", "adaptive"});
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
    bar->addWidget(label(tr("Profiling mode:"), "caption"));
    bar->addWidget(addonModeCombo_);
    bar->addWidget(applyMode);
    bar->addWidget(auditBtn);
    bar->addWidget(hotspotsBtn);
    bar->addWidget(policiesBtn);
    bar->addStretch();
    lay->addLayout(bar);
    auto *hint = label(tr("Pending scheduler task counts are never misrepresented as measured callback CPU time. Percentile metrics (median / p95) are collected in detailed or adaptive profiling mode."), "muted");
    hint->setWordWrap(true);
    lay->addWidget(hint);
    addonTable_ = new QTableWidget(0, 6);
    addonTable_->setObjectName("optimizerAddonTable");
    addonTable_->setHorizontalHeaderLabels({tr("Add-on"), tr("Category"), tr("Executions"), tr("Mean µs"), tr("Median µs"), tr("p95 µs")});
    addonTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    addonTable_->setMaximumHeight(160);
    lay->addWidget(addonTable_);
    addonText_ = makeReadOnlyLog("optimizerAddonText");
    lay->addWidget(addonText_, 1);
    return w;
}

QWidget *OptimizationPage::buildWorkloadTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    auto *bar = new QHBoxLayout;
    workloadModeCombo_ = new QComboBox;
    workloadModeCombo_->addItems({"disabled", "monitoring", "advisory", "adaptive"});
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
    bar->addWidget(label(tr("Entity Governor:"), "caption"));
    bar->addWidget(workloadModeCombo_);
    bar->addWidget(applyMode);
    bar->addWidget(hotspotsBtn);
    bar->addWidget(incidentsBtn);
    bar->addWidget(assessBtn);
    bar->addStretch();
    lay->addLayout(bar);
    workloadText_ = makeReadOnlyLog("optimizerWorkloadText");
    lay->addWidget(workloadText_, 1);
    return w;
}

QWidget *OptimizationPage::buildAutotuneTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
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
        if (QMessageBox::question(this, tr("Confirm autotuning apply"),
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
    bar->addWidget(tuneProfileCombo_);
    bar->addWidget(tuneModeCombo_);
    bar->addWidget(planBtn);
    bar->addWidget(applyBtn);
    bar->addWidget(rollbackBtn);
    bar->addWidget(historyBtn);
    bar->addStretch();
    lay->addLayout(bar);
    auto *note = label(tr("No automatic gameplay-affecting property changes are applied. Automatic tuning mode fails closed (unsupported on stock BDS)."), "muted");
    note->setWordWrap(true);
    lay->addWidget(note);
    tuneText_ = makeReadOnlyLog("optimizerTuneText");
    lay->addWidget(tuneText_, 1);
    return w;
}

QWidget *OptimizationPage::buildDiagnosticsTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    auto *bar = new QHBoxLayout;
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
    bar->addWidget(procBtn);
    bar->addWidget(hwBtn);
    bar->addWidget(nativeBtn);
    bar->addWidget(incBtn);
    bar->addStretch();
    lay->addLayout(bar);
    diagText_ = makeReadOnlyLog("optimizerDiagText");
    lay->addWidget(diagText_, 1);
    return w;
}

QWidget *OptimizationPage::buildWorkersTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    workersNotice_ = label(tr("Optimizer-owned internal WorkerPool ONLY (immutable SHA-256 hashing, actor aggregation, async progress writer). NOT Bedrock engine multithreading — Gate A: Unsupported (bedrock_engine_multithreading: false)."), "muted");
    workersNotice_->setWordWrap(true);
    lay->addWidget(workersNotice_);
    auto *bar = new QHBoxLayout;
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
    bar->addWidget(workersToggleBtn_);
    bar->addWidget(refreshWorkers);
    bar->addStretch();
    lay->addLayout(bar);
    workersText_ = makeReadOnlyLog("optimizerWorkersText");
    lay->addWidget(workersText_, 1);
    return w;
}

QWidget *OptimizationPage::buildWorldPrepTab()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 4);
    lay->setSpacing(8);

    auto *head = new QHBoxLayout;
    wpPersistenceBadge_ = new QLabel(tr("Gate B: OPEN — Loaded chunks observed != durable LevelDB persistence (durable_generation_verified: null)"));
    wpPersistenceBadge_->setObjectName("worldPrepGateBNotice");
    wpPersistenceBadge_->setWordWrap(true);
    head->addWidget(wpPersistenceBadge_, 1);
    lay->addLayout(head);

    wpStatusLabel_ = label(tr("Status: idle"), "caption");
    wpStatusLabel_->setWordWrap(true);
    wpStatusLabel_->setTextFormat(Qt::PlainText);
    lay->addWidget(wpStatusLabel_);

    // Plan form
    auto *form = new QFormLayout;
    auto *row1 = new QHBoxLayout;
    wpDimCombo_ = new QComboBox;
    wpDimCombo_->addItems({"overworld", "nether", "the_end"});
    wpShapeCombo_ = new QComboBox;
    wpShapeCombo_->addItems({"circle", "square"});
    wpSeedEdit_ = new QLineEdit;
    wpSeedEdit_->setObjectName("worldPrepSeedEdit");
    wpSeedEdit_->setPlaceholderText(tr("Exact signed 64-bit world seed"));
    row1->addWidget(wpDimCombo_);
    row1->addWidget(wpShapeCombo_);
    row1->addWidget(wpSeedEdit_, 1);
    form->addRow(tr("Dimension / Shape / Seed"), row1);

    auto *row2 = new QHBoxLayout;
    wpCenterX_ = new QSpinBox; wpCenterX_->setRange(-1000000, 1000000);
    wpCenterZ_ = new QSpinBox; wpCenterZ_->setRange(-1000000, 1000000);
    wpRadius_ = new QSpinBox; wpRadius_->setRange(0, 100000); wpRadius_->setValue(12);
    wpCellChunks_ = new QSpinBox; wpCellChunks_->setRange(1, 10); wpCellChunks_->setValue(4);
    wpEdgeMargin_ = new QSpinBox; wpEdgeMargin_->setRange(0, 4); wpEdgeMargin_->setValue(2);
    row2->addWidget(label("X:", "caption")); row2->addWidget(wpCenterX_);
    row2->addWidget(label("Z:", "caption")); row2->addWidget(wpCenterZ_);
    row2->addWidget(label("R:", "caption")); row2->addWidget(wpRadius_);
    row2->addWidget(label(tr("Cell:"), "caption")); row2->addWidget(wpCellChunks_);
    row2->addWidget(label(tr("Margin:"), "caption")); row2->addWidget(wpEdgeMargin_);
    form->addRow(tr("Center / Radius / Cell"), row2);

    auto *row3 = new QHBoxLayout;
    wpMaxAreas_ = new QSpinBox; wpMaxAreas_->setRange(1, 10); wpMaxAreas_->setValue(2);
    wpSettle_ = new QSpinBox; wpSettle_->setRange(0, 30); wpSettle_->setValue(2);
    wpDiskBudget_ = new QSpinBox; wpDiskBudget_->setRange(16, 65536); wpDiskBudget_->setValue(128);
    wpTargetMspt_ = new QDoubleSpinBox; wpTargetMspt_->setRange(10.0, 48.0); wpTargetMspt_->setValue(35.0);
    wpPausePlayers_ = new QCheckBox(tr("Pause when players online")); wpPausePlayers_->setChecked(true);
    row3->addWidget(label(tr("Slots:"), "caption")); row3->addWidget(wpMaxAreas_);
    row3->addWidget(label(tr("Settle s:"), "caption")); row3->addWidget(wpSettle_);
    row3->addWidget(label(tr("Disk MiB:"), "caption")); row3->addWidget(wpDiskBudget_);
    row3->addWidget(label(tr("Target MSPT:"), "caption")); row3->addWidget(wpTargetMspt_);
    row3->addWidget(wpPausePlayers_);
    form->addRow(tr("Safety & Governor"), row3);
    lay->addLayout(form);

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
    wpRecoveryBtn_ = new ActionButton(tr("Recovery"), "refresh");
    wpRecoveryClearBtn_ = new ActionButton(tr("Clear recovery…"), "delete");
    auto *histBtn = new ActionButton(tr("History"), "files");
    ipcButtons_.append({previewBtn, wpStartBtn_, wpPauseBtn_, wpResumeBtn_, wpCancelBtn_, wpRecoveryBtn_, wpRecoveryClearBtn_, histBtn});
    connect(previewBtn, &QPushButton::clicked, this, [this, makePlanObj] {
        populateWorldPrepSeed();
        const auto plan = makePlanObj();
        if (plan.isEmpty()) { status_->setText(tr("Enter exact signed 64-bit world seed first.")); return; }
        sendIpc("worldprep.plan", {{"plan", plan}}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
        });
    });
    connect(wpStartBtn_, &QPushButton::clicked, this, [this, makePlanObj] {
        populateWorldPrepSeed();
        const auto plan = makePlanObj();
        if (plan.isEmpty()) { status_->setText(tr("Enter exact signed 64-bit world seed first.")); return; }
        if (QMessageBox::question(this, tr("Confirm world preparation"),
                tr("Save and start this world-preparation plan on the active disposable/backed-up world? Gate B remains OPEN (loaded chunks observed != durable LevelDB persistence)."),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        sendIpc("worldprep.save_plan", {{"plan", plan}}, [this](bool ok, const QString &, const QJsonObject &) {
            if (!ok) return;
            sendIpc("worldprep.start", {{"confirm", true}}, [this](bool ok2, const QString &, const QJsonObject &p) {
                if (ok2) {
                    wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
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
                if (boundServer_) boundServer_->optimizer().refreshSnapshot();
                refreshWorldPrepAreas();
            }
        });
    });
    connect(wpResumeBtn_, &QPushButton::clicked, this, [this] {
        sendIpc("worldprep.resume", {}, [this](bool ok, const QString &, const QJsonObject &p) {
            if (ok) {
                wpDetailText_->setPlainText(QJsonDocument(p).toJson(QJsonDocument::Indented));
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
    for (auto *b : {previewBtn, wpStartBtn_, wpPauseBtn_, wpResumeBtn_, wpCancelBtn_, wpRecoveryBtn_, wpRecoveryClearBtn_, histBtn})
        btns->addWidget(b);
    btns->addStretch();
    lay->addLayout(btns);

    wpAreasTable_ = new QTableWidget(0, 5);
    wpAreasTable_->setObjectName("worldPrepAreasTable");
    wpAreasTable_->setHorizontalHeaderLabels({tr("Slot"), tr("Cell"), tr("Loaded/Expected"), tr("Stage"), tr("Attempt")});
    wpAreasTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    wpAreasTable_->setMaximumHeight(120);
    lay->addWidget(wpAreasTable_);

    wpDetailText_ = makeReadOnlyLog("worldPrepDetailText");
    lay->addWidget(wpDetailText_, 1);

    wpAttributionLabel_ = label(tr("Chunkize was originally created by ozz (ozorical) — https://github.com/ozorical/Chunkize (MIT License). Special thanks to ozz for providing Chunkize free for everyone!"), "muted");
    wpAttributionLabel_->setObjectName("chunkizeAttribution");
    wpAttributionLabel_->setWordWrap(true);
    wpAttributionLabel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    lay->addWidget(wpAttributionLabel_);
    scroll->setWidget(w);
    return scroll;
}

QWidget *OptimizationPage::buildReportsTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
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
    return w;
}

QWidget *OptimizationPage::buildCapabilitiesTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    capsTable_ = new QTableWidget(0, 6);
    capsTable_->setHorizontalHeaderLabels({tr("Capability"), tr("State"), tr("Detected"), tr("Supported"), tr("Validated"), tr("Enabled")});
    capsTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    lay->addWidget(capsTable_, 1);
    evidenceLabel_ = label(tr("Runtime validation summary:\n"
                              "• Endstone 0.11.17 / BDS 1.26.70.3: Live validated (including Live User-Participated Player Join/Leave)\n"
                              "• Endstone 0.11.18: Build + CTest validated (no live 0.11.18 BDS soak yet)\n"
                              "• Windows x64: CI build & tests passed (Windows ASan not run)\n"
                              "• Linux x86-64: CI build, tests & ASan+UBSan passed (Linux TSan not run)\n"
                              "• Gate A (BDS engine threading): Unsupported · Gate B (durable LevelDB chunk proof): OPEN"), "muted");
    evidenceLabel_->setWordWrap(true);
    lay->addWidget(evidenceLabel_);
    return w;
}

QWidget *OptimizationPage::buildConfigTab()
{
    auto *w = new QWidget;
    auto *lay = new QVBoxLayout(w);
    auto *bar = new QHBoxLayout;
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
    bar->addWidget(loadBtn);
    bar->addWidget(validateBtn);
    bar->addWidget(saveBtn);
    bar->addStretch();
    lay->addLayout(bar);
    configEditor_ = new QPlainTextEdit;
    configEditor_->setObjectName("optimizerConfigEditor");
    lay->addWidget(configEditor_, 1);
    configStatus_ = label({}, "caption");
    configStatus_->setWordWrap(true);
    lay->addWidget(configStatus_);
    return w;
}

void OptimizationPage::updateFromIpc()
{
    if (!boundServer_) {
        connBadge_->setBadge(tr("No server"), NoticeTone::Muted);
        ipcStatus_->setText(tr("Select an Endstone server."));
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
            for (QPlainTextEdit *edit : {addonText_, workloadText_, tuneText_, diagText_}) {
                if (edit) edit->setProperty("awaitingFreshSnapshot", true);
            }
        }
        return;
    }

    const QString cachePrefix = ok ? QString{}
        : tr("[Cached snapshot — IPC Offline: %1]\n").arg(ipc.statusText());
    overviewText_->setPlainText(cachePrefix + QJsonDocument(snap).toJson(QJsonDocument::Indented));

    // Add-on table (honest profiling mode & percentile provenance)
    const auto addonObj = snap.value("addons").toObject();
    const auto profilerObj = addonObj.value("profiler").toObject();
    const QString profMode = profilerObj.value("mode").toString(QStringLiteral("off"));
    if (addonModeCombo_ && !addonModeCombo_->hasFocus()) {
        const int idx = addonModeCombo_->findText(profMode);
        if (idx >= 0) {
            const bool prevBlock = addonModeCombo_->blockSignals(true);
            addonModeCombo_->setCurrentIndex(idx);
            addonModeCombo_->blockSignals(prevBlock);
        }
    }
    const auto summaries = profilerObj.value("summaries").toArray();
    addonTable_->setRowCount(summaries.size());
    auto formatPct = [&](const QJsonValue &v) -> QString {
        if (v.isDouble()) return QString::number(v.toDouble(), 'f', 2);
        if (profMode == "off") return tr("Profiling off");
        if (profMode == "basic") return tr("Detailed/Adaptive mode");
        return tr("Waiting for samples");
    };
    for (int i = 0; i < summaries.size(); ++i) {
        const auto s = summaries[i].toObject();
        addonTable_->setItem(i, 0, new QTableWidgetItem(s.value("addon_id").toString()));
        addonTable_->setItem(i, 1, new QTableWidgetItem(s.value("category").toString()));
        addonTable_->setItem(i, 2, new QTableWidgetItem(QString::number(s.value("executions").toInteger())));
        addonTable_->setItem(i, 3, new QTableWidgetItem(reportValue(s.value("mean_us"), 2)));
        addonTable_->setItem(i, 4, new QTableWidgetItem(formatPct(s.value("median_us"))));
        addonTable_->setItem(i, 5, new QTableWidgetItem(formatPct(s.value("p95_us"))));
    }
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
    syncDetailPane(workloadText_, snap.value("workload").toObject());
    syncDetailPane(tuneText_, snap.value("autotuning").toObject());
    syncDetailPane(diagText_, snap.value("native_diagnostics").toObject());
    workersText_->setPlainText(cachePrefix + QJsonDocument(snap.value("workers").toObject()).toJson(QJsonDocument::Indented));

    // World Preparation live status
    const auto wp = snap.value("world_preparation").toObject();
    const QString wpState = wp.value("state").toString("idle");
    const QString wpAsyncErr = wp.value("last_async_error").isString()
        ? tr(" · async error: %1").arg(wp.value("last_async_error").toString()) : QString{};
    wpStatusLabel_->setText(tr("%1State: %2 · Pause: %3 (manual=%4) · Observed: %5/%6 (%7/%8 cells) · Slots: %9 · Retries: %10 · Stage: %11%12")
        .arg(ok ? QString{} : tr("[Cached] "), wpState, wp.value("pause_reason").toString("none"))
        .arg(wp.value("user_paused").toBool() ? tr("yes") : tr("no"))
        .arg(wp.value("loaded_targets_observed").toInteger()).arg(wp.value("targets").toInteger())
        .arg(wp.value("completed_cells").toInteger()).arg(wp.value("total_cells").toInteger())
        .arg(wp.value("active_slots").toInteger()).arg(wp.value("retry_queue").toInteger())
        .arg(wp.value("persistence_stage").toString("planned"), wpAsyncErr));

    if (ok && (wp.value("active_slots").toInteger() > 0 || wpState == "running" || wpState == "settling"
               || wpState == "paused" || currentSection() == "worldprep")
        && wpAreasTimer_.elapsed() >= 1000) {
        wpAreasTimer_.restart();
        refreshWorldPrepAreas();
    } else if (!ok) {
        wpAreasTable_->setRowCount(0);
    }

    // Capabilities table
    const auto caps = snap.value("capabilities").toObject().value("capabilities").toArray();
    capsTable_->setRowCount(caps.size());
    for (int i = 0; i < caps.size(); ++i) {
        const auto c = caps[i].toObject();
        capsTable_->setItem(i, 0, new QTableWidgetItem(c.value("id").toString()));
        capsTable_->setItem(i, 1, new QTableWidgetItem(c.value("state").toString()));
        capsTable_->setItem(i, 2, new QTableWidgetItem(c.value("detected").toBool() ? "yes" : "no"));
        capsTable_->setItem(i, 3, new QTableWidgetItem(c.value("supported").toBool() ? "yes" : "no"));
        capsTable_->setItem(i, 4, new QTableWidgetItem(c.value("validated").toBool() ? "yes" : "no"));
        capsTable_->setItem(i, 5, new QTableWidgetItem(c.value("enabled").toBool() ? "yes" : "no"));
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
    struct Result { OptimizerAdvisorExport report; bool installed; QString profile; QStringList leviInventory; };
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
            if (const int index = profile_->findData(result.profile); index >= 0) profile_->setCurrentIndex(index);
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
        return Result{latestOptimizerAdvisor(server), installed, root.value("general").toObject().value("profile").toString(),
            leviOptimizerInventory(server)};
    }));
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
