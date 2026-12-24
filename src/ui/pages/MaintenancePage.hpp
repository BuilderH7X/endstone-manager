#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QPropertyAnimation>
#include <QWidget>

class QLabel;
class QLineEdit;
class QTableWidget;
class QProgressBar;
class EndKeepCard;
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
    ServerManager &servers_;
    Maintenance &service_;
    bool scheduler_;
    int generation_ = 0;
    QLabel *summary_, *art_;
    QLabel *progressStatus_;
    QProgressBar *progress_;
    QPropertyAnimation progressAnimation_;
    QLineEdit *search_;
    QTableWidget *table_;
    QJsonArray rows_;
    EndKeepCard *endKeepCard_ = nullptr;
};
