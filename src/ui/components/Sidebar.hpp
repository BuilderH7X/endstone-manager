#pragma once

#include "ui/themes/Theme.hpp"

#include <QPropertyAnimation>
#include <QWidget>
#include <array>
#include <functional>

class ArtworkBackdrop;
class QFrame;
class QLabel;
class QPushButton;
class QToolButton;

enum class Page {
    Dashboard,
    Servers,
    Console,
    Players,
    Performance,
    Content,
    Configuration,
    Worlds,
    Count
};

QString pageTitle(Page page);
QString pageIcon(Page page);

class Sidebar final : public QWidget {
public:
    explicit Sidebar(QWidget *parent = nullptr);
    void select(Page page);
    void setExpanded(bool expanded, bool persist = true);
    bool isExpanded() const { return expanded_; }
    void setPageAvailable(Page page, bool available);
    void setAppearance(const Theme &theme, bool animated);
    void setServerStatus(const QString &name, const QString &status);
    std::function<void(Page)> pageRequested;
    std::function<void(const QPoint &)> serverRequested;
    std::function<void(const QPoint &)> settingsRequested;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    bool expanded_ = true, animated_ = true, indicatorPlaced_ = false;
    Page selected_ = Page::Dashboard;
    Theme theme_ = Theme::make(false);
    QWidget *contents_, *indicator_;
    QFrame *serverCard_ = nullptr;
    QWidget *serverTextGroup_ = nullptr;
    QLabel *workspaceLabel_ = nullptr, *quickSwitchLabel_ = nullptr;
    ArtworkBackdrop *artwork_;
    QToolButton *toggle_, *switcher_;
    QPushButton *settingsButton_ = nullptr;
    QLabel *serverIcon_, *serverName_, *serverStatus_;
    std::array<QToolButton *, static_cast<int>(Page::Count)> buttons_{};
    QPropertyAnimation widthAnimation_, indicatorAnimation_;
};
