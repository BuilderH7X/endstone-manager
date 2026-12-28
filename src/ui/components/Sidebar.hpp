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
    Settings,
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
    void setServerStatus(const QString &name, const QString &status, bool online = false, const QString &pingText = {});
    void setPlayerCountBadge(int online, int maxPlayers);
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
    int lastMiniOnline_ = -1;
    QString lastPingStr_;
    Page selected_ = Page::Dashboard;
    Theme theme_ = Theme::make(false);
    QWidget *contents_ = nullptr;
    QWidget *indicator_ = nullptr;
    QWidget *brandWrap_ = nullptr;
    QLabel *brandLogo_ = nullptr, *brandTitle_ = nullptr, *brandVersion_ = nullptr;
    QFrame *serverCard_ = nullptr;
    QWidget *serverTextGroup_ = nullptr;
    QPushButton *workspacePill_ = nullptr;
    QLabel *quickSwitchLabel_ = nullptr, *serverPing_ = nullptr;
    QWidget *serverDot_ = nullptr;
    ArtworkBackdrop *artwork_ = nullptr;
    QToolButton *toggle_ = nullptr, *switcher_ = nullptr;
    QLabel *serverIcon_ = nullptr, *serverName_ = nullptr, *serverStatus_ = nullptr;
    std::array<QToolButton *, static_cast<int>(Page::Count)> buttons_{};
};
