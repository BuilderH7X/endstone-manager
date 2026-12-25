#pragma once

#include "ui/themes/Theme.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QPropertyAnimation>
#include <QWidget>

class ActionButton;
class QFrame;
class QLabel;
class QLineEdit;
class QTableWidget;
class QProgressBar;
class EndKeepCard;
class StatusBadge;
class ServerManager;
class Maintenance;
struct Theme;

class MaintenancePage final : public QWidget {
public:
    MaintenancePage(ServerManager &servers, Maintenance &service, bool scheduler);
    void setAppearance(const Theme &theme, bool animated);
    EndKeepCard *endKeepCard() const { return endKeepCard_; }
protected:
    void showEvent(QShowEvent *event) override;
private:
    void refresh();
    void refreshBackupProgress(int finalPercent = -1);
    void createBackup();
    void editTask(const QJsonObject &existing = {});
    void backupAction();
    void retention();
    void run(QJsonObject task);
    QJsonObject selected() const;
    QString serverId() const;
    void result(const QString &error);
    void updateBackupStats(int total, int verified, qint64 storedBytes, qint64 latestCreatedMs);
    ServerManager &servers_;
    Maintenance &service_;
    bool scheduler_;
    int generation_ = 0;
    int lastTotalCount_ = 0;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QLabel *summary_, *art_;
    QLabel *progressStatus_;
    QProgressBar *progress_;
    QPropertyAnimation progressAnimation_;
    QLineEdit *search_;
    QTableWidget *table_;
    QJsonArray rows_;
    EndKeepCard *endKeepCard_ = nullptr;
    QFrame *heroCard_ = nullptr;
    StatusBadge *heroBadge_ = nullptr;
    QLabel *statTotalVal_ = nullptr;
    QLabel *statStoredVal_ = nullptr;
    QLabel *statLatestVal_ = nullptr;
    QLabel *statVerifiedVal_ = nullptr;
    QFrame *progressCard_ = nullptr;
    QList<ActionButton *> actionButtons_;
};
