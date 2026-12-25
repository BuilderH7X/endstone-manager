#pragma once

#include "content/Worlds.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class QLabel;
class QListWidget;
class QShowEvent;
class ServerManager;
class ServerProcess;

class WorldsPage final : public QWidget {
public:
    explicit WorldsPage(ServerManager &manager);
    bool busy() const { return bool(cancel_); }
    void setAppearance(const Theme &theme, bool animated);
    void openWorldOptions(const content::BedrockWorld &world);
    std::function<void(const QString &)> managePacks;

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

    ServerManager &manager_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QListWidget *list_;
    QLabel *picture_, *title_, *summary_, *status_;
    ActionButton *optionsBtn_ = nullptr;
    ActionButton *packsBtn_ = nullptr;
    ActionButton *actionsBtn_ = nullptr;
    QList<content::BedrockWorld> worlds_;
    int request_ = 0;
    std::shared_ptr<std::atomic_bool> scan_, cancel_;
};
