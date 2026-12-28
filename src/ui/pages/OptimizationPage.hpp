#pragma once

#include "services/OptimizerIntegration.hpp"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QPointer>
#include <QTimer>
#include <QWidget>

class ActionButton;
class MonitoringService;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class SectionTabs;
class ServerManager;
class StatusBadge;

class OptimizationPage final : public QWidget {
public:
    OptimizationPage(ServerManager &manager, MonitoringService &monitor);
    bool applying() const { return applying_; }
    void openSection(const QString &id);
    QString currentSection() const;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void render();
    void bindActiveServer();
    void updateFromIpc();
    void updateIpcButtonStates();
    void refreshAddonTable(const QJsonArray &summaries, const QString &profMode);
    void populateWorldPrepSeed(bool force = false);
    void refreshWorldPrepAreas();
    void sendIpc(const QString &action, const QJsonObject &params = {},
                 std::function<void(bool ok, const QString &code, const QJsonObject &payload)> cb = {});
    void exportAdvisor();
    void checkExport();
    void compareReports(ActionButton *button);
#ifdef Q_OS_WIN
    void bakePacks(ActionButton *button);
#endif
    void applyPlan(bool profile);

    QWidget *buildOverviewTab();
    QWidget *buildAddonsTab();
    QWidget *buildWorkloadTab();
    QWidget *buildAutotuneTab();
    QWidget *buildWorldPrepTab();
    QWidget *buildDiagnosticsAndReportsTab();
    QWidget *buildAdvancedSettingsTab();

    ServerManager &manager_;
    MonitoringService &monitor_;
    QPointer<ServerProcess> boundServer_;
    OptimizerAdvisorExport advisor_;
    QPointer<ServerProcess> exportServer_;
    quint64 exportSession_ = 0, exportSequence_ = 0;
    bool exportViaIpc_ = false;
    QString exportPrevFile_;
    QDateTime exportPrevModified_;
    QTimer exportTimer_;
    QElapsedTimer exportWait_;
    QElapsedTimer wpAreasTimer_;
    QString wpBoundServerId_;
    QString lastWpState_;
    double lastWpProgressPct_ = 0.0;
    bool refreshing_ = false, applying_ = false, binaryPresent_ = false;
    QList<ActionButton *> ipcButtons_;
    ActionButton *reconnectIpcBtn_ = nullptr;

    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;
    StatusBadge *connBadge_ = nullptr, *gateABadge_ = nullptr, *gateBBadge_ = nullptr;
    QLabel *status_ = nullptr, *live_ = nullptr, *ipcStatus_ = nullptr;

    // Overview — beginner-friendly health summary
    StatusBadge *healthBadge_ = nullptr;
    QLabel *ovTpsMspt_ = nullptr;
    QLabel *ovRuntime_ = nullptr;
    QLabel *ovAddons_ = nullptr;
    QLabel *ovWorkload_ = nullptr;
    QLabel *ovWorkers_ = nullptr;
    QLabel *ovWorldPrep_ = nullptr;
    QLabel *ovIncidents_ = nullptr;
    QLabel *ovCompat_ = nullptr;
    QPlainTextEdit *overviewText_ = nullptr;

    // Add-on Performance
    QComboBox *addonModeCombo_ = nullptr;
    QLabel *addonSummary_ = nullptr;
    QPlainTextEdit *addonText_ = nullptr;
    QTableWidget *addonTable_ = nullptr;
    QList<QPair<QString, QString>> installedPacks_;
    QJsonArray lastAddonSummaries_;
    QString lastAddonProfMode_ = QStringLiteral("off");

    // Server Workload
    QComboBox *workloadModeCombo_ = nullptr;
    QLabel *workloadSummary_ = nullptr;
    QPlainTextEdit *workloadText_ = nullptr;

    // Optimization (Hardware-aware Autotuning)
    QComboBox *tuneProfileCombo_ = nullptr, *tuneModeCombo_ = nullptr;
    QLabel *tuneSummary_ = nullptr;
    QPlainTextEdit *tuneText_ = nullptr;

    // World Preparation (Chunkize-derived)
    QComboBox *wpDimCombo_ = nullptr, *wpShapeCombo_ = nullptr, *wpSpeedPreset_ = nullptr;
    bool wpApplyingPreset_ = false;
    QSpinBox *wpCenterX_ = nullptr, *wpCenterZ_ = nullptr, *wpRadius_ = nullptr;
    QSpinBox *wpCellChunks_ = nullptr, *wpEdgeMargin_ = nullptr, *wpMaxAreas_ = nullptr, *wpSettle_ = nullptr;
    QSpinBox *wpDiskBudget_ = nullptr;
    QDoubleSpinBox *wpTargetMspt_ = nullptr;
    QLineEdit *wpSeedEdit_ = nullptr;
    QCheckBox *wpPausePlayers_ = nullptr;
    QProgressBar *wpProgressBar_ = nullptr;
    QLabel *wpStatusLabel_ = nullptr, *wpPersistenceBadge_ = nullptr, *wpAttributionLabel_ = nullptr;
    QTableWidget *wpAreasTable_ = nullptr;
    QPlainTextEdit *wpDetailText_ = nullptr;
    ActionButton *wpStartBtn_ = nullptr, *wpPauseBtn_ = nullptr, *wpResumeBtn_ = nullptr, *wpCancelBtn_ = nullptr;
    ActionButton *wpRecoveryBtn_ = nullptr, *wpRecoveryClearBtn_ = nullptr;

    // Diagnostics & Reports
    QLabel *diagSummary_ = nullptr;
    QPlainTextEdit *diagText_ = nullptr;
    QComboBox *profile_ = nullptr;
    QPlainTextEdit *report_ = nullptr;
    ActionButton *refresh_ = nullptr, *export_ = nullptr, *apply_ = nullptr, *profileApply_ = nullptr, *worldPreparation_ = nullptr;

    // Advanced Settings (Workers, Capabilities, Config)
    QLabel *workersNotice_ = nullptr;
    QLabel *workersSummary_ = nullptr;
    QPlainTextEdit *workersText_ = nullptr;
    ActionButton *workersToggleBtn_ = nullptr;
    QTableWidget *capsTable_ = nullptr;
    QLabel *evidenceLabel_ = nullptr;
    QPlainTextEdit *configEditor_ = nullptr;
    QLabel *configStatus_ = nullptr;
};
