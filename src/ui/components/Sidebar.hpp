#pragma once

#include "ui/themes/Theme.hpp"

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
    void hideEvent(QHideEvent *event) override;

private:
    void applySidebarWidth(int w);
    void syncCollapseControls(bool expanded);

    bool expanded_ = true, animated_ = true, indicatorPlaced_ = false;
    Page selected_ = Page::Dashboard;
    Theme theme_ = Theme::make(false);
    QWidget *contents_ = nullptr;
    QWidget *indicator_ = nullptr;
    QFrame *serverCard_ = nullptr;
    QWidget *serverTextGroup_ = nullptr;
    QLabel *workspaceLabel_ = nullptr, *quickSwitchLabel_ = nullptr;
    ArtworkBackdrop *artwork_ = nullptr;
    QToolButton *toggle_ = nullptr, *switcher_ = nullptr;
    QPushButton *settingsButton_ = nullptr;
    QLabel *serverIcon_ = nullptr, *serverName_ = nullptr, *serverStatus_ = nullptr;
    std::array<QToolButton *, static_cast<int>(Page::Count)> buttons_{};
};
