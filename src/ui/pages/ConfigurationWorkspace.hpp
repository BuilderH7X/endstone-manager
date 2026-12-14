#pragma once

#include "ui/themes/Theme.hpp"

#include <QMap>
#include <QWidget>
#include <functional>

class ActionButton;
class ConfigurationPage;
class ContentCard;
class ExpandableSection;
class GamerulesPage;
class InlineNotice;
class PageHeader;
class QLabel;
class QStackedWidget;
class SectionTabs;
class ServerManager;

class ConfigurationWorkspace final : public QWidget {
public:
    explicit ConfigurationWorkspace(ServerManager &manager, QWidget *parent = nullptr);

    void openSection(const QString &section);
    void openPluginFile();
    QString currentSection() const;
    void setAppearance(const Theme &theme, bool animated);

    std::function<void()> openAdvancedFiles;

protected:
    void showEvent(QShowEvent *event) override;

private:
    void switchTab(const QString &id);
    void ensureSection(const QString &id);
    void refreshProperties();
    QWidget *buildPropertyGroupView(const QString &groupId, const QString &title, const QString &subtitle,
                                    const QList<QPair<QString, QString>> &keys);

    ServerManager &manager_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;

    PageHeader *header_ = nullptr;
    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;
    ActionButton *openFolderButton_ = nullptr, *advancedFilesButton_ = nullptr, *editPropsButton_ = nullptr;

    QWidget *general_ = nullptr, *gameplay_ = nullptr, *network_ = nullptr, *performance_ = nullptr;
    GamerulesPage *gamerules_ = nullptr;
    ConfigurationPage *advanced_ = nullptr;

    struct GroupWidgets {
        QList<QPair<QString, QLabel *>> valueLabels;
        ContentCard *card = nullptr;
        ExpandableSection *notes = nullptr;
    };
    QMap<QString, GroupWidgets> groups_;
};
