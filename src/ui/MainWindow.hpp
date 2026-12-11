#pragma once

#include "core/DemoServer.hpp"
#include "ui/components/Sidebar.hpp"

#include <QMainWindow>
#include <QPropertyAnimation>
#include <QSettings>

class ConsolePanel;
class Dashboard;
class QLabel;
class PageTransition;
class QFrame;
class QStackedWidget;
class QToolButton;
class StatusDot;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QWidget *makeTitleBar();
    QWidget *makeStatusBar();
    QWidget *makePage(Page page);
    void navigate(Page page);
    void applyAppearance();
    void updateStatus();
    void updateMaximizeButton();
    void confirmForceStop();
    void showToast(const QString &text);
    QPoint toastPosition() const;
    Qt::Edges resizeEdges(const QPoint &point) const;

    QSettings settings_;
    DemoServer server_;
    bool light_ = settings_.value("appearance/light", false).toBool();
    bool animated_ = settings_.value("appearance/animations", true).toBool();
    Theme theme_ = Theme::make(light_);
    QWidget *shell_ = nullptr;
    QWidget *dragArea_ = nullptr;
    Sidebar *sidebar_;
    QStackedWidget *stack_;
    PageTransition *transition_ = nullptr;
    Dashboard *dashboard_ = nullptr;
    ConsolePanel *console_ = nullptr;
    std::array<QWidget *, static_cast<int>(Page::Count)> pages_{};
    Page page_ = Page::Dashboard;
    QLabel *logo_;
    QToolButton *minimize_;
    QToolButton *maximize_ = nullptr;
    QToolButton *close_;
    StatusDot *statusDot_;
    QLabel *serverStatus_;
    QFrame *toast_ = nullptr;
    QLabel *toastMessage_;
    QPropertyAnimation toastAnimation_;
    QTimer toastTimer_;
};
