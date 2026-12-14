#pragma once

#include "content/BedrockPacks.hpp"
#include "content/Plugins.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class QLabel;
class QComboBox;
class QModelIndex;
class QPlainTextEdit;
class QSortFilterProxyModel;
class QStandardItemModel;
class QTableView;
class ServerManager;

class ContentPage final : public QWidget {
public:
    void selectWorld(const QString &world);
    ContentPage(ServerManager &manager, bool packs, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    std::function<void()> openPerformance;
    std::function<void()> editPluginConfig;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    QString preferredWorld_;
    void refresh();
    void updateTable();
    void details();
    void chooseFile(bool directory, bool update = false);
    void openPackage(const QString &file, const QString &replace = {}, const QString &source = {},
                     const QByteArray &expected = {}, std::shared_ptr<QTemporaryDir> temporary = {});
    void chooseRemote(bool update = false);
    void showLipPlan(bool removal);
    void removeSelected(bool remove);
    void worldEditor();
    void examineConflicts();
    void showDependencies();
    void validateRuntime();
    void rollback();
    void mutate(std::function<QString()> work);
    void setBusy(bool busy, const QString &status);
    bool displayingMods() const;
    int selected() const;

    ServerManager &manager_;
    bool packs_, busy_ = false, rescan_ = false;
    QList<content::Pack> addons_;
    QList<content::PluginInfo> plugins_;
    QStringList worlds_;
    QLabel *heading_, *status_;
    QLabel *empty_;
    QComboBox *world_, *filter_, *kind_, *compatibility_;
    QStandardItemModel *model_;
    QSortFilterProxyModel *proxy_;
    QTableView *table_;
    QPlainTextEdit *detail_;
    QList<ActionButton *> buttons_, endstoneActions_;
    ActionButton *modFolder_ = nullptr, *lipUpdate_ = nullptr, *lipRemove_ = nullptr;
};
