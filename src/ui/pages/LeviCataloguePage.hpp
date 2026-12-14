#pragma once

#include "services/LeviCatalogue.hpp"
#include "ui/pages/ExtensionPage.hpp"

#include <QHash>

class ActionButton;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class ServerManager;

class LeviCataloguePage final : public ExtensionPage {
public:
    explicit LeviCataloguePage(ServerManager &manager);
    bool busy() const override { return networkWork_ > 0 || pendingInventory_ > 0; }

private:
    QString cachePath() const;
    void refresh();
    void updateInstalled();
    void filter();
    void select();
    void releases();
    void showThumbnail();
    QString thumbnailCachePath() const;
    int selectedIndex() const;

    ServerManager &manager_;
    LeviCatalogueResult catalogue_;
    QHash<QString, QString> installed_;
    int networkWork_ = 0, pendingInventory_ = 0;
    ActionButton *refresh_, *clear_, *open_, *versions_, *thumbnail_;
    QComboBox *category_;
    QLabel *status_, *thumbnailPreview_;
    QUrl shownThumbnail_;
    QLineEdit *search_;
    QListWidget *list_;
    QPlainTextEdit *detail_;
};
