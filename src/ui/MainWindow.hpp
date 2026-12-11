#pragma once

#include "server/ServerManager.hpp"
#include "monitoring/MonitoringService.hpp"
#include "players/PlayerRecords.hpp"
#include "services/Maintenance.hpp"
#include "ui/components/Sidebar.hpp"

#include <QMainWindow>
#include <QPropertyAnimation>
#include <QSettings>

class ConsolePage;
class Dashboard;
class QLabel;
class PageTransition;
class QFrame;
class QStackedWidget;
class QToolButton;
class StatusDot;
class ServersPage;
class QCloseEvent;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget *parent = nullptr, const QString &dataDirectory = {});
    ~MainWindow() override;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    QWidget *makeTitleBar();
    QWidget *makeStatusBar();
    QWidget *makePage(Page page);
    void navigate(Page page);
    void applyAppearance();
    void updateStatus();
    void updateMaximizeButton();
    bool animationsEnabled() const { return animated_ && !settings_.value("appearance/lowResource", false).toBool(); }
    void confirmForceStop(ServerProcess *server);
    void consoleSettings();
    void resourceSettings(const QString &serverId = {});
    void toggleConsoleFullScreen();
    void confirm(const QString &title, const QString &body, const QString &action,
                 std::function<void(bool)> decision);
    void showToast(const QString &text);
    QPoint toastPosition() const;
    Qt::Edges resizeEdges(const QPoint &point) const;

    QSettings settings_;
    ServerManager manager_;
    MonitoringService monitoring_{manager_};
    PlayerRecords playerRecords_{manager_};
    Maintenance maintenance_{manager_,monitoring_};
    bool light_ = settings_.value("appearance/light", false).toBool();
    bool animated_ = settings_.value("appearance/animations", true).toBool();
    Theme theme_ = Theme::make(light_);
    QWidget *shell_ = nullptr;
    QWidget *dragArea_ = nullptr;
    Sidebar *sidebar_;
    QStackedWidget *stack_;
    PageTransition *transition_ = nullptr;
    Dashboard *dashboard_ = nullptr;
    ConsolePage *console_ = nullptr;
    ServersPage *serversPage_ = nullptr;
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
    QPropertyAnimation toastAnimation_;
    QTimer toastTimer_;
};
