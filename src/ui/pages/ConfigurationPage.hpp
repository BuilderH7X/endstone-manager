#pragma once

#include <QWidget>
#include <functional>

class ServerManager;
class QLabel;

class ConfigurationPage final : public QWidget {
public:
    explicit ConfigurationPage(ServerManager &manager);
    void openPluginFile();
    void edit(const QString &relative);
    std::function<void()> openGamerules;

private:
    ServerManager &manager_;
    QLabel *server_;
};
