#pragma once

#include "content/ImportReview.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/pages/ExtensionPage.hpp"

namespace content {
class ContentInventoryService;
}

class ActionButton;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class ServerManager;

class ImportPage final : public ExtensionPage {
public:
    explicit ImportPage(ServerManager &manager, content::ContentInventoryService *inventory = nullptr, QWidget *parent = nullptr);
    bool applying() const { return applying_; }
    bool busy() const override { return inspecting_ || applying_; }
    void setAppearance(const Theme &theme, bool animated);
    void inspectPath(const QString &path) { inspect(path); }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void inspect(const QString &path);
    void apply();
    void rollbackLatest();
    void refreshWorlds();
    void refreshControls();

    ServerManager &manager_;
    content::ContentInventoryService *inventory_ = nullptr;
    content::ImportReview review_;
    ServerDefinition target_;
    bool inspecting_ = false, applying_ = false;
    ActionButton *browse_ = nullptr;
    ActionButton *browseFolder_ = nullptr;
    ActionButton *rollback_ = nullptr;
    ActionButton *apply_ = nullptr;
    QLabel *status_ = nullptr;
    QLabel *destination_ = nullptr;
    QLineEdit *worldName_ = nullptr;
    QCheckBox *activateWorldCheck_ = nullptr;
    QComboBox *targetWorld_ = nullptr;
    QPlainTextEdit *details_ = nullptr;
    Theme theme_{};
    bool animated_ = true;
};
