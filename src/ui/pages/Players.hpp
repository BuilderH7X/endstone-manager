#pragma once

#include "ui/themes/Theme.hpp"
#include <QPointer>
#include <QTimer>
#include <QWidget>

class QLabel;
class QLineEdit;
class QSortFilterProxyModel;
class QTabBar;
class QTableView;
class PlayerRecords;
class ServerManager;
class ServerProcess;
class RecordModel;
class ActionButton;

class PlayersPage final : public QWidget {
public:
    PlayersPage(ServerManager &manager, PlayerRecords &records, bool plugins = false, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void switchServer();
    void refreshSummary();
    void refresh();
    void refreshDetails();
    void send(const QString &action);
    void exportAudit();
    ServerManager &manager_;
    PlayerRecords &records_;
    QPointer<ServerProcess> server_;
    QTimer tableRefresh_;
    QTimer autoRefresh_;
    bool plugins_;
    bool animated_ = true;
    Theme theme_ = Theme::make(false);
    QTabBar *tabs_;
    QLineEdit *search_;
    QLabel *summary_, *details_, *notice_, *empty_;
    QLabel *kpiActivePlayers_ = nullptr, *kpiAvgPing_ = nullptr, *kpiStaffOnline_ = nullptr, *kpiDimensions_ = nullptr;
    QTableView *table_;
    RecordModel *model_;
    QSortFilterProxyModel *proxy_;
    QHash<QString, ActionButton *> actions_;
};
