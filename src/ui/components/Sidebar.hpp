#pragma once

#include "ui/themes/Theme.hpp"

#include <QPropertyAnimation>
#include <QWidget>
#include <array>
#include <functional>

class QLabel;
class QToolButton;
class ArtworkBackdrop;

enum class Page { Dashboard, Console, Servers, Players, Plugins, Addons, Performance, Configuration,
                  Worlds, Files, Backups, Scheduler, Settings, ImportCenter, Extensions, LeviCatalogue, Optimization, Gamerules, Count };

QString pageTitle(Page page);
QString pageIcon(Page page);

class Sidebar final : public QWidget {
public:
    explicit Sidebar(QWidget *parent = nullptr);
    void select(Page page);
    void setExpanded(bool expanded);
    void setPageAvailable(Page page, bool available);
    void setAppearance(const Theme &theme, bool animated);
    void setServerStatus(const QString &name, const QString &status);
    std::function<void(Page)> pageRequested;
    std::function<void(const QPoint &)> serverRequested;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QWidget *contents_;
    ArtworkBackdrop *artwork_;
    QWidget *indicator_;
    QLabel *serverIcon_;
    QLabel *serverStatus_;
    QLabel *serverName_;
    QToolButton *toggle_;
    QToolButton *switcher_;
    std::array<QToolButton *, static_cast<int>(Page::Count)> buttons_{};
    QPropertyAnimation widthAnimation_;
    QPropertyAnimation indicatorAnimation_;
    Theme theme_ = Theme::make(false);
    Page selected_ = Page::Dashboard;
    bool expanded_ = true;
    bool animated_ = true;
    bool indicatorPlaced_ = false;
};
