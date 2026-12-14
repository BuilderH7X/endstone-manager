#pragma once

#include <QWidget>
#include <functional>

class ServerManager;
class QLabel;

class ConfigurationPage final : public QWidget {
public:
    explicit ConfigurationPage(ServerManager &manager);
    void openPluginFile();
    std::function<void()> openGamerules;

private:
    void edit(const QString &relative);
    ServerManager &manager_;
    QLabel *server_;
};
