#pragma once

#include "services/OptimizerIntegration.hpp"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QWidget>

class ActionButton;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class ServerManager;
class MonitoringService;

class OptimizationPage final : public QWidget {
public:
    OptimizationPage(ServerManager &manager, MonitoringService &monitor);
    bool applying() const { return applying_; }

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void render();
    void exportAdvisor();
    void checkExport();
    void compareReports(ActionButton *button);
#ifdef Q_OS_WIN
    void bakePacks(ActionButton *button);
#endif
    void applyPlan(bool profile);

    ServerManager &manager_;
    MonitoringService &monitor_;
    OptimizerAdvisorExport advisor_;
    QPointer<ServerProcess> exportServer_;
    quint64 exportSession_ = 0, exportSequence_ = 0;
    QTimer exportTimer_;
    QElapsedTimer exportWait_;
    bool refreshing_ = false, applying_ = false, binaryPresent_ = false;
    QLabel *status_, *live_;
    QComboBox *profile_;
    QPlainTextEdit *report_;
    ActionButton *refresh_, *export_, *apply_, *profileApply_, *worldPreparation_;
};
