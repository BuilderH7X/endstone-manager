#pragma once

#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class ContentCard;
class InlineNotice;
class Maintenance;
class MaintenancePage;
class PageHeader;
class QStackedWidget;
class QTableWidget;
class SectionTabs;
class ServerManager;
class WorldsPage;

class WorldsWorkspace final : public QWidget {
public:
    WorldsWorkspace(ServerManager &manager, Maintenance &maintenance, QWidget *parent = nullptr);

    void openSection(const QString &section);
    QString currentSection() const;
    bool busy() const;
    void setAppearance(const Theme &theme, bool animated);

    std::function<void(const QString &world)> openWorldPacks;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void switchTab(const QString &id);
    void ensureSection(const QString &id);
    void updateContext();
    void refreshRecoveryBackups();
    QWidget *buildRecoveryView();

    ServerManager &manager_;
    Maintenance &maintenance_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;

    PageHeader *header_ = nullptr;
    SectionTabs *tabs_ = nullptr;
    ActionButton *openWorldsFolder_ = nullptr;
    QStackedWidget *stack_ = nullptr;

    WorldsPage *worlds_ = nullptr;
    MaintenancePage *backups_ = nullptr;
    MaintenancePage *scheduler_ = nullptr;
    QWidget *recovery_ = nullptr;
    InlineNotice *recoveryNotice_ = nullptr;
    QTableWidget *recoveryTable_ = nullptr;
    ContentCard *restoreCard_ = nullptr, *livePolicyCard_ = nullptr;
};
