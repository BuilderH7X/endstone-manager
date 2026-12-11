#pragma once

#include "content/Worlds.hpp"

#include <QWidget>
#include <functional>

class QLabel;
class QListWidget;
class QShowEvent;
class ServerManager;
class ServerProcess;

class WorldsPage final : public QWidget {
public:
    explicit WorldsPage(ServerManager &manager);
    bool busy() const { return bool(cancel_); }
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
    QListWidget *list_;
    QLabel *picture_, *title_, *summary_, *status_;
    QList<content::BedrockWorld> worlds_;
    int request_ = 0;
    std::shared_ptr<std::atomic_bool> scan_, cancel_;
};
