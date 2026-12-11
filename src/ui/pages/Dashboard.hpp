#pragma once

#include "server/ServerProcess.hpp"
#include "monitoring/MonitoringService.hpp"
#include "ui/themes/Theme.hpp"

#include <QVariantAnimation>
#include <QWidget>
#include <array>
#include <functional>

class ActionButton;
class ConsolePanel;
class QLabel;
class PerformanceGraph;
class QProgressBar;
class QComboBox;
class StatusDot;

class Dashboard final : public QWidget {
public:
    explicit Dashboard(MonitoringService &monitor, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    void setServer(ServerProcess *server);

    std::function<void()> forceStopRequested;
    std::function<void()> consoleRequested;
    std::function<void()> performanceRequested;
    std::function<void(const QString &)> notify;
    std::function<void(const QString &)> configureAlerts;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
private:
    void updateStatus();
    void updateMetrics();
    void updateResources(bool transition = false);
    void updateStorage();
    void exportResources();
    void renderCounters(double cpu, double memory, double cpuFill, double memoryFill);
    MonitoringService &monitor_;
    ServerProcess *server_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QLabel *serverIcon_;
    QLabel *name_, *address_, *versions_;
    QLabel *status_;
    StatusDot *dot_;
    std::array<QLabel *, 4> metricIcons_{};
    std::array<QLabel *, 4> metricValues_{};
    std::array<QProgressBar *, 2> meters_{};
    QComboBox *range_, *metric_;
    QLabel *sampleStatus_, *gameplayStatus_, *gameplayValues_, *resourceDetails_, *hostDetails_, *storageDetails_, *healthDetails_;
    QWidget *details_;
    ActionButton *refreshDisk_, *export_, *alerts_, *more_;
    QVariantAnimation counters_;
    std::array<std::optional<double>, 4> displayed_{}, targets_{}, from_{};
    bool switched_ = true;
    bool exporting_ = false;
    std::array<ActionButton *, 5> actions_{};
    PerformanceGraph *graph_;
    ConsolePanel *console_;
};

class QPlainTextEdit;
class QLineEdit;
class QToolButton;

class ConsolePanel final : public QWidget {
public:
    explicit ConsolePanel(bool compact, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);
    void setServer(ServerProcess *server);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void flushLogs();
    void updateInput();
    ServerProcess *server_ = nullptr;
    quint64 lastSequence_ = 0;
    QPlainTextEdit *output_;
    QLineEdit *command_;
    QToolButton *send_;
    Theme theme_ = Theme::make(false);
};

QColor serverStatusColor(ServerProcess::State state, const Theme &theme);
bool transitionalStatus(ServerProcess::State state);
