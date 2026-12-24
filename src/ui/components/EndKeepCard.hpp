#pragma once

#include "services/EndKeepService.hpp"
#include "ui/themes/Theme.hpp"

#include <QFrame>

class ActionButton;
class QLabel;
class ServerProcess;
class StatusBadge;

class EndKeepCard final : public QFrame {
public:
    explicit EndKeepCard(QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void updateForServer(ServerProcess *server);
    void showDetailsDialog();

    endkeep::EndKeepCompatibility compatibility() const { return compat_; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void startOptInInstall();

    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    endkeep::EndKeepCompatibility compat_;
    endkeep::EndKeepInstaller *installer_ = nullptr;

    StatusBadge *kindBadge_ = nullptr;
    StatusBadge *statusBadge_ = nullptr;
    QLabel *summary_ = nullptr;
    QLabel *reason_ = nullptr;
    QLabel *attribution_ = nullptr;
    ActionButton *installBtn_ = nullptr;
    ActionButton *releaseBtn_ = nullptr;
    ActionButton *learnBtn_ = nullptr;
};
