#pragma once

#include "server/ServerManager.hpp"
#include "ui/pages/ServerWizard.hpp"

#include <QPointer>

class QComboBox;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;
class ServerCard;

class MonitoringService;

class ServersPage final : public QWidget {
public:
    explicit ServersPage(ServerManager &manager, MonitoringService &monitor, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    bool operationInProgress() const;
    std::function<void()> openConsole;
    std::function<void()> openFiles;
    std::function<void(const QString &)> notify;
    std::function<void(ServerProcess *)> forceStop;

private:
    void refresh();
    void applyFilters();
    void wizard(ServerWizard::Mode mode, ServerProcess *server = nullptr);
    void remove(ServerProcess *server, bool permanent);
    void report(const QString &message);

    ServerManager &manager_;
    MonitoringService &monitor_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    bool deleting_ = false;
    QPointer<ServerWizard> dialog_;
    QLineEdit *search_;
    QComboBox *filter_, *sort_, *layoutChoice_;
    QLabel *countBadge_ = nullptr;
    QLabel *restrictionText_ = nullptr;
    QWidget *content_;
    QVBoxLayout *cardsLayout_;
    QLabel *empty_;
    QLabel *emptyArt_;
    ActionButton *create_, *import_;
    QHash<QString, ServerCard *> cards_;
};
