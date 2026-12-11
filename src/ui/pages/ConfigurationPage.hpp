#pragma once

#include <QWidget>

class ServerManager;
class QLabel;

class ConfigurationPage final : public QWidget {
public:
    explicit ConfigurationPage(ServerManager &manager);
    void openPluginFile();

private:
    void edit(const QString &relative);
    ServerManager &manager_;
    QLabel *server_;
};
