#pragma once

#include "server/ServerProcess.hpp"
#include "monitoring/MonitoringService.hpp"
#include "ui/components/DashboardWidgets.hpp"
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
class QComboBox;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QToolButton;
class StatusBadge;
class StatusDot;

class Dashboard final : public QWidget {
public:
    explicit Dashboard(MonitoringService &monitor, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    void setServer(ServerProcess *server);
    void activity(const QString &text, NoticeTone tone = NoticeTone::Info, const QString &category = {});
    void setMaintenanceSummary(const QString &text);
    void setBackupReadiness(const QString &badgeText, NoticeTone tone, const QString &toolTip = {});
    void setExternalAlerts(const QVector<DashboardAlertItem> &items);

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
    std::function<void()> healthReportRequested;
    std::function<void(const QString &)> notify;
    std::function<void(const QString &)> configureAlerts;

    void applyLayoutPreferences();
    void resetLayoutPreferences();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    struct SessionEvent {
        QString timestamp;
        QString category;
        NoticeTone tone = NoticeTone::Info;
        QString text;
    };

    void updateStatus();
    void updateMetrics();
    void updatePlayerCount();
    void updatePlayerRoster();
    void updateResources(bool transition = false);
    void updateStorage();
    void updateAlerts(const MonitoringService::ServerData *serverData, bool fresh, const QString &link);
    void updateActivityFeed();
    void exportResources();
    void refreshActivity();
    void renderCounters(double cpu, double memory, double cpuFill, double memoryFill);
    void relayoutResponsive(int viewportWidth);
    void playInitialEntrance();

    MonitoringService &monitor_;
    ServerProcess *server_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;

    QScrollArea *scrollArea_ = nullptr;
    QWidget *scrollContent_ = nullptr;
    ArtworkBackdrop *hero_ = nullptr;
    StatusBadge *freshnessBadge_ = nullptr;
    StatusBadge *backupBadge_ = nullptr;
    ActionButton *healthReportBtn_ = nullptr;
    QLabel *serverIcon_ = nullptr;
    QFrame *serverCard_ = nullptr;
    QLabel *name_ = nullptr, *address_ = nullptr, *versions_ = nullptr;
    QToolButton *copyAddress_ = nullptr;
    QLabel *status_ = nullptr;
    StatusDot *dot_ = nullptr;

    std::array<DashboardKpiCard *, 6> kpiCards_{};
    QLineEdit *heroCommand_ = nullptr;
    QGridLayout *metricGrid_ = nullptr, *overviewGrid_ = nullptr;
    QGridLayout *serverLayout_ = nullptr, *perfHeadLayout_ = nullptr;
    QGridLayout *perfControlsGrid_ = nullptr;
    QGridLayout *quickGrid_ = nullptr, *consoleHeadGrid_ = nullptr;
    QFrame *rangeGroup_ = nullptr, *metricGroup_ = nullptr;
    QWidget *serverIdentityWrap_ = nullptr, *serverActionsWrap_ = nullptr;
    QWidget *perfTitleWrap_ = nullptr, *perfControlsWrap_ = nullptr;
    QWidget *leftColumn_ = nullptr, *sidePanels_ = nullptr, *performance_ = nullptr;
    int kpiColumns_ = 0;
    int overviewColumns_ = 0;
    int compactTier_ = -1;
    int perfCtrlRows_ = -1;
    int quickCols_ = -1;
    int serverWrap_ = -1;
    int perfHeadWrap_ = -1;
    QList<QPushButton *> quickTileButtons_;
    QList<ActionButton *> barQuickButtons_;
    QList<ActionButton *> consoleBarButtons_;

    QComboBox *range_ = nullptr, *metric_ = nullptr;
    QLabel *sampleStatus_ = nullptr, *gameplayValues_ = nullptr;
    QLabel *resourceDetails_ = nullptr, *hostDetails_ = nullptr, *storageDetails_ = nullptr, *healthDetails_ = nullptr;
    DashboardAlertList *alertList_ = nullptr;
    DashboardPlayerRoster *playerRoster_ = nullptr;
    DashboardActivityFeed *activityFeed_ = nullptr;

    QHash<QString, QList<SessionEvent>> sessionEvents_;
    QList<SessionEvent> contentEvents_;
    QString maintenanceText_;
    QString gameplayStatusText_;
    QVector<DashboardAlertItem> externalAlerts_;
    quint64 activityRequest_ = 0;

    QWidget *details_ = nullptr;
    ActionButton *refreshDisk_ = nullptr, *export_ = nullptr, *alerts_ = nullptr, *more_ = nullptr;
    ActionButton *performancePage_ = nullptr, *clearPreview_ = nullptr, *exportConsole_ = nullptr;
    ActionButton *openConfig_ = nullptr, *openContent_ = nullptr, *moreMenuButton_ = nullptr;
    ActionButton *customizeBtn_ = nullptr;
    QWidget *welcomeCard_ = nullptr;
    QWidget *metricGridWrap_ = nullptr;
    QWidget *quickActionsBar_ = nullptr;
    QWidget *overviewGridWrap_ = nullptr;
    ExpandableSection *consoleSection_ = nullptr;
    QList<ActionButton *> quickButtons_;
    InlineNotice *telemetryNotice_ = nullptr;

    QVariantAnimation counters_;
    QTimer renderTimer_;
    std::array<std::optional<double>, 4> displayed_{}, targets_{}, from_{};
    bool switched_ = true;
    bool entrancePlayed_ = false;
    bool exporting_ = false;
    bool lastLagWarning_ = false;
    bool noServerRendered_ = false;
    QColor lastStatusColor_;
    QString lastServerIconKey_;
    QString lastEmptyGraphKey_;
    std::array<ActionButton *, 5> actions_{};
    PerformanceGraph *graph_ = nullptr;
    ConsolePanel *console_ = nullptr;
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
