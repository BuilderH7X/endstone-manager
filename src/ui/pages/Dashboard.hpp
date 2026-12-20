#pragma once

#include "server/ServerProcess.hpp"
#include "monitoring/MonitoringService.hpp"
#include "ui/themes/Theme.hpp"

#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>
#include <array>
#include <functional>

class ActionButton;
class ArtworkBackdrop;
class ConsolePanel;
class ExpandableSection;
class InlineNotice;
class QFrame;
class QGridLayout;
class QLabel;
class PerformanceGraph;
class QProgressBar;
class QComboBox;
class QToolButton;
class StatusBadge;
class StatusDot;

class Dashboard final : public QWidget {
public:
    explicit Dashboard(MonitoringService &monitor, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    void setServer(ServerProcess *server);
    void activity(const QString &text);
    void setMaintenanceSummary(const QString &text);

    std::function<void()> forceStopRequested;
    std::function<void()> consoleRequested;
    std::function<void()> playersRequested;
    std::function<void()> performanceRequested;
    std::function<void()> configurationRequested;
    std::function<void()> contentRequested;
    std::function<void()> worldsRequested;
    std::function<void()> serversRequested;
    std::function<void()> createServerRequested;
    std::function<void()> importServerRequested;
    std::function<void()> filesRequested;
    std::function<void()> companionRequested;
    std::function<void()> networkDoctorRequested;
    std::function<void(const QString &)> notify;
    std::function<void(const QString &)> configureAlerts;

    void applyLayoutPreferences();
    void resetLayoutPreferences();

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
private:
    void updateStatus();
    void updateMetrics();
    void updatePlayerCount();
    void updateResources(bool transition = false);
    void updateStorage();
    void exportResources();
    void refreshActivity();
    void renderCounters(double cpu, double memory, double cpuFill, double memoryFill);
    MonitoringService &monitor_;
    ServerProcess *server_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QLabel *serverIcon_;
    ArtworkBackdrop *hero_;
    QFrame *serverCard_;
    QLabel *name_, *address_, *versions_;
    QToolButton *copyAddress_;
    QLabel *status_;
    StatusDot *dot_;
    std::array<QLabel *, 6> metricIcons_{};
    std::array<QLabel *, 6> metricValues_{}, metricDetails_{};
    std::array<QFrame *, 6> metricCards_{};
    QGridLayout *metricGrid_, *overviewGrid_;
    QWidget *sidePanels_, *performance_;
    int columns_ = 0;
    std::array<QProgressBar *, 2> meters_{};
    QComboBox *range_, *metric_;
    QLabel *sampleStatus_, *gameplayStatus_, *gameplayValues_, *resourceDetails_, *hostDetails_, *storageDetails_, *healthDetails_;
    QLabel *healthSummary_, *recentActivity_;
    QLabel *maintenanceSummary_;
    QHash<QString, QStringList> sessionEvents_;
    QStringList contentEvents_;
    quint64 activityRequest_ = 0;
    QWidget *details_;
    ActionButton *refreshDisk_, *export_, *alerts_, *more_;
    ActionButton *performancePage_, *clearPreview_, *exportConsole_;
    ActionButton *openConfig_ = nullptr, *openContent_ = nullptr, *moreMenuButton_ = nullptr;
    ActionButton *customizeBtn_ = nullptr;
    QWidget *welcomeCard_ = nullptr;
    QWidget *metricGridWrap_ = nullptr;
    QWidget *quickActionsBar_ = nullptr;
    QWidget *overviewGridWrap_ = nullptr;
    QWidget *activityPanel_ = nullptr;
    ExpandableSection *consoleSection_ = nullptr;
    QList<ActionButton *> quickButtons_;
    StatusBadge *healthBadge_ = nullptr;
    QLabel *serverTypeLabel_ = nullptr;
    InlineNotice *telemetryNotice_ = nullptr;
    QVariantAnimation counters_;
    QTimer renderTimer_;
    std::array<std::optional<double>, 4> displayed_{}, targets_{}, from_{};
    bool switched_ = true;
    bool exporting_ = false;
    bool lastLagWarning_ = false;
    bool noServerRendered_ = false;
    QString lastEmptyGraphKey_;
    std::array<ActionButton *, 5> actions_{};
    PerformanceGraph *graph_;
    ConsolePanel *console_;
};

class QPlainTextEdit;
class QLineEdit;

class ConsolePanel final : public QWidget {
public:
    explicit ConsolePanel(bool compact, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);
    void setServer(ServerProcess *server);
    void clearPreview();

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
