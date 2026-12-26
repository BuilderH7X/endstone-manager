#pragma once

#include "content/Worlds.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <array>
#include <functional>

class ActionButton;
class InlineNotice;
class QFrame;
class QLabel;
class QListWidget;
class QShowEvent;
class ServerManager;
class ServerProcess;
class StatusBadge;

class WorldsPage final : public QWidget {
public:
    explicit WorldsPage(ServerManager &manager);
    bool busy() const { return bool(cancel_); }
    void setAppearance(const Theme &theme, bool animated);
    void openWorldOptions(const content::BedrockWorld &world);
    std::function<void(const QString &)> managePacks;
    std::function<void()> useBackup;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void details();
    void menu(const QPoint &position);
    void create();
    void importWorld();
    void operation(content::WorldAction action, const QString &world, const QString &argument = {},
                   const ServerProperties &settings = {}, bool start = false);
    void switchTo(const QString &world, const QString &review);
    void updateDetailStyles();

    ServerManager &manager_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QListWidget *list_ = nullptr;
    QWidget *detailContent_ = nullptr;
    QWidget *emptyView_ = nullptr;
    QLabel *emptyPicture_ = nullptr;
    QWidget *banner_ = nullptr;
    QFrame *detailsCard_ = nullptr;
    std::array<QFrame *, 6> statCards_{};
    std::array<QLabel *, 6> statValues_{};
    QLabel *dirValue_ = nullptr;
    QLabel *modValue_ = nullptr;
    InlineNotice *warningNotice_ = nullptr;
    QLabel *status_ = nullptr;
    ActionButton *optionsBtn_ = nullptr;
    ActionButton *packsBtn_ = nullptr;
    ActionButton *activateBtn_ = nullptr;
    ActionButton *snapshotBtn_ = nullptr;
    ActionButton *exportBtn_ = nullptr;
    ActionButton *actionsBtn_ = nullptr;
    ActionButton *inlineOpenFolderBtn_ = nullptr;
    QList<content::BedrockWorld> worlds_;
    int request_ = 0;
    std::shared_ptr<std::atomic_bool> scan_, cancel_;
};
