#pragma once

#include "server/ServerManager.hpp"
#include "monitoring/MonitoringService.hpp"
#include "players/PlayerRecords.hpp"
#include "services/Maintenance.hpp"
#include "services/Diagnostics.hpp"
#include "services/NotificationService.hpp"
#include "ui/animations/VisualEffects.hpp"
#include "ui/components/Sidebar.hpp"

#include <QMainWindow>
#include <QPointer>
#include <QPropertyAnimation>
#include <QSettings>
#include <array>

class ActionButton;
class CommandPalette;
class ConfigurationWorkspace;
class ConsolePage;
class ContentWorkspace;
class Dashboard;
class FeedbackParticles;
class FilesPage;
class MonitoringService;
class MotionSettingsPage;
class NotificationBellButton;
class NotificationCenter;
class NotificationSettingsPage;
class PageTransition;
class PerformanceWorkspace;
class QCloseEvent;
class QDialog;
class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QFrame;
class QLabel;
class QMenu;
class QStackedWidget;
class QToolButton;
class SectionTabs;
class ServersPage;
class SettingsWorkspace;
class SoundManager;
class SoundSettingsPage;
class StatusDot;
class TypographySettingsPage;
class UpdatesPage;
class WorldsWorkspace;

namespace updates {
struct ManagerReleaseInfo;
class SelfUpdateController;
class UpdateEngine;
}

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget *parent = nullptr, const QString &dataDirectory = {});
    ~MainWindow() override;

    static Page migrateLegacyPageName(const QString &legacyName, QString *section = nullptr);
    static void migrateObsoleteMarketplaceSettings(QSettings &settings);
    void runStartupUpdateFlow();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
#ifdef ENDSTONE_SMOKE_TEST
    friend int runPhase9Interaction(const QString &fixture, int seconds);
    friend int runPhase18Stage1Fixes();
    friend int runPhase19Stage2ContentRepair(const QString &screenshotDir);
    friend int runPhase20Stage3Updates(const QStringList &arguments);
    friend int runPhase21Stage4DesignMotion(const QStringList &arguments);
    friend int runPhase22Stage5Redesign(const QStringList &arguments);
    friend int runPhase23Stage6ReleaseCandidate(const QStringList &arguments);
    friend int runPhase24ModernizationStage1(const QStringList &arguments);
    friend int runPhase25ModernizationStage2(const QStringList &arguments);
    friend int runPhase26ModernizationStage3(const QStringList &arguments);
    friend int runPhase27ModernizationStage4(const QStringList &arguments);
    friend int runPhase28ModernizationStage5(const QStringList &arguments);
    friend int runPhase29ModernizationStage6(const QStringList &arguments);
    friend int runPhase30ModernizationStage7(const QStringList &arguments);
    friend int runPhase31ModernizationStage8(const QStringList &arguments);
    friend int runPhase32ModernizationStage9(const QStringList &arguments);
    friend int runPhase33ModernizationStage10(const QStringList &arguments);
    friend int runPhase34ContentProviders(const QStringList &arguments);
    friend int runPhase35UxPolishVfx(const QStringList &arguments);
#endif
    void migrateLegacySettings();
    QWidget *makeTitleBar();
    QWidget *makeStatusBar();
    QWidget *makePage(Page page);
    void navigate(Page page, const QString &section = {});
    void applyAppearance();
    void updateStatus();
    void lifecycleFeedback(ServerProcess::State state);
    void observeCompanion();
    void openDiagnostics();
    void openHealthReport();
    void openCommandPalette();
    void updateDashboardBackupReadiness();
    void checkForManagerUpdates();
    void startBackgroundAutoDownload(const updates::ManagerReleaseInfo &release);
    void showUpdateAvailableDialog(const updates::ManagerReleaseInfo &release);
    void triggerVfx(VfxKind kind, const QPoint &anchorInShell = {}, const QColor &color = {}, const QString &label = {});
    bool confirmApplicationExit();
    void openApplicationSettings(const QString &initialTab = {});
    void handleDroppedPath(const QString &path);
    void openFilesDialog();
    void openSettingsMenu(const QPoint &where);
    void updateMaximizeButton();
    bool animationsEnabled() const { return animated_ && !Diagnostics::safeMode() && !lowResource_; }
    void confirmForceStop(ServerProcess *server);
    void consoleSettings();
    void resourceSettings(const QString &serverId = {});
    void toggleConsoleFullScreen();
    void confirm(const QString &title, const QString &body, const QString &action,
                 std::function<void(bool)> decision);
    void showToast(const QString &text);
    void showDiagnosticToast(const QString &text, const QColor &color);
    void toggleNotificationCenter();
    void syncDashboardAlerts();
    QPoint toastPosition() const;
    Qt::Edges resizeEdges(const QPoint &point) const;

    QSettings settings_;
    ServerManager manager_;
    MonitoringService monitoring_{manager_};
    PlayerRecords playerRecords_{manager_};
    Maintenance maintenance_{manager_, monitoring_};
    alerts::NotificationService notifications_{manager_, monitoring_, maintenance_};
    bool light_ = settings_.value("appearance/light", false).toBool();
    bool animated_ = settings_.value("appearance/animations", true).toBool();
    bool lowResource_ = settings_.value("appearance/lowResource", false).toBool();
    Theme theme_ = Theme::makeFromSettings(light_);
    QWidget *shell_ = nullptr;
    QWidget *dragArea_ = nullptr;
    QWidget *titleBar_ = nullptr;
    QWidget *rightDrag_ = nullptr;
    bool manualDragging_ = false;
    QPoint manualDragOffset_;
    Sidebar *sidebar_;
    QStackedWidget *stack_;
    PageTransition *transition_ = nullptr;
    FeedbackParticles *particles_ = nullptr;
    VfxOverlay *vfx_ = nullptr;
    SoundManager *sounds_ = nullptr;
    bool hasAppliedAppearance_ = false;
    bool lastLight_ = false;
    QString lastAccentKey_;
    QPointer<QDialog> updateDialog_;
    QMetaObject::Connection startupUpdateConn_;
    QMetaObject::Connection companionState_, companionPlayer_, companionAction_;
    QString feedbackServer_;
    ServerProcess::State feedbackState_ = ServerProcess::State::Offline;
    bool restartFeedback_ = false;
    int particleCount_ = 20;
    QString lastAppearanceKey_;
    Dashboard *dashboard_ = nullptr;
    ConsolePage *console_ = nullptr;
    ServersPage *serversPage_ = nullptr;
    PerformanceWorkspace *perfWorkspace_ = nullptr;
    ContentWorkspace *contentWorkspace_ = nullptr;
    ConfigurationWorkspace *configWorkspace_ = nullptr;
    WorldsWorkspace *worldsWorkspace_ = nullptr;
    SettingsWorkspace *settingsWorkspace_ = nullptr;
    QFrame *dropOverlay_ = nullptr;
    QLabel *dropOverlayLabel_ = nullptr;
    QPointer<QDialog> settingsDialog_, filesDialog_;
    QPointer<FilesPage> filesPage_;
    QPointer<UpdatesPage> updatesPage_;
    QPointer<TypographySettingsPage> typographyPage_;
    QPointer<MotionSettingsPage> motionPage_;
    QPointer<NotificationSettingsPage> notificationSettingsPage_;
    QPointer<SoundSettingsPage> soundSettingsPage_;
    NotificationBellButton *notificationBell_ = nullptr;
    NotificationCenter *notificationCenter_ = nullptr;
    QPushButton *globalSearchBtn_ = nullptr;
    QLabel *globalHealthPill_ = nullptr;
    QPointer<CommandPalette> commandPalette_;
    SectionTabs *settingsTabs_ = nullptr;
    updates::UpdateEngine *startupUpdates_ = nullptr;
    updates::SelfUpdateController *startupSelfUpdater_ = nullptr;
    QString autoDownloadingVersion_;
    QString startupCheckBannerVersion_;
    QMenu *settingsMenu_ = nullptr;
    QMenu *serverMenu_ = nullptr;
    bool consoleFullScreen_ = false, beforeConsoleMaximized_ = false;
    bool closePending_ = false, closeConfirmation_ = false;
    std::array<QWidget *, static_cast<int>(Page::Count)> pages_{};
    Page page_ = Page::Dashboard;
    QLabel *logo_;
    QToolButton *minimize_;
    QToolButton *maximize_ = nullptr;
    QToolButton *close_;
    StatusDot *statusDot_;
    QLabel *serverStatus_;
    QLabel *statusName_;
    QFrame *toast_ = nullptr;
    QLabel *toastMessage_;
    QWidget *toastCountdown_ = nullptr;
    ActionButton *toastDetails_ = nullptr;
    QElapsedTimer lastDiagnosticToast_;
    QPropertyAnimation toastAnimation_;
    QTimer toastTimer_;
};
