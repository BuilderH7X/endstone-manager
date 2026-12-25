#pragma once

#include "services/OptimizerIntegration.hpp"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QWidget>

class ActionButton;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class SectionTabs;
class ServerManager;
class MonitoringService;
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
    QWidget *buildDiagnosticsTab();
    QWidget *buildWorkersTab();
    QWidget *buildWorldPrepTab();
    QWidget *buildReportsTab();
    QWidget *buildCapabilitiesTab();
    QWidget *buildConfigTab();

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
    bool refreshing_ = false, applying_ = false, binaryPresent_ = false;
    QList<ActionButton *> ipcButtons_;
    ActionButton *reconnectIpcBtn_ = nullptr;

    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;
    StatusBadge *connBadge_ = nullptr, *gateABadge_ = nullptr, *gateBBadge_ = nullptr;
    QLabel *status_ = nullptr, *live_ = nullptr, *ipcStatus_ = nullptr;

    // Overview
    QPlainTextEdit *overviewText_ = nullptr;

    // Add-on Performance
    QComboBox *addonModeCombo_ = nullptr;
    QPlainTextEdit *addonText_ = nullptr;
    QTableWidget *addonTable_ = nullptr;

    // Workload & Entities
    QComboBox *workloadModeCombo_ = nullptr;
    QPlainTextEdit *workloadText_ = nullptr;

    // Autotuning
    QComboBox *tuneProfileCombo_ = nullptr, *tuneModeCombo_ = nullptr;
    QPlainTextEdit *tuneText_ = nullptr;

    // Native Diagnostics
    QPlainTextEdit *diagText_ = nullptr;

    // Multicore & Workers
    QLabel *workersNotice_ = nullptr;
    QPlainTextEdit *workersText_ = nullptr;
    ActionButton *workersToggleBtn_ = nullptr;

    // World Preparation (Chunkize-derived)
    QComboBox *wpDimCombo_ = nullptr, *wpShapeCombo_ = nullptr;
    QSpinBox *wpCenterX_ = nullptr, *wpCenterZ_ = nullptr, *wpRadius_ = nullptr;
    QSpinBox *wpCellChunks_ = nullptr, *wpEdgeMargin_ = nullptr, *wpMaxAreas_ = nullptr, *wpSettle_ = nullptr;
    QSpinBox *wpDiskBudget_ = nullptr;
    QDoubleSpinBox *wpTargetMspt_ = nullptr;
    QLineEdit *wpSeedEdit_ = nullptr;
    QCheckBox *wpPausePlayers_ = nullptr;
    QLabel *wpStatusLabel_ = nullptr, *wpPersistenceBadge_ = nullptr, *wpAttributionLabel_ = nullptr;
    QTableWidget *wpAreasTable_ = nullptr;
    QPlainTextEdit *wpDetailText_ = nullptr;
    ActionButton *wpStartBtn_ = nullptr, *wpPauseBtn_ = nullptr, *wpResumeBtn_ = nullptr, *wpCancelBtn_ = nullptr;
    ActionButton *wpRecoveryBtn_ = nullptr, *wpRecoveryClearBtn_ = nullptr;

    // Reports & legacy controls (preserved for compatibility)
    QComboBox *profile_ = nullptr;
    QPlainTextEdit *report_ = nullptr;
    ActionButton *refresh_ = nullptr, *export_ = nullptr, *apply_ = nullptr, *profileApply_ = nullptr, *worldPreparation_ = nullptr;

    // Capabilities & Compatibility
    QTableWidget *capsTable_ = nullptr;
    QLabel *evidenceLabel_ = nullptr;

    // Optimizer Configuration
    QPlainTextEdit *configEditor_ = nullptr;
    QLabel *configStatus_ = nullptr;
};
