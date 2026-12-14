#pragma once

#include "content/ImportReview.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/pages/ExtensionPage.hpp"

class ActionButton;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class ServerManager;

class ImportPage final : public ExtensionPage {
public:
    explicit ImportPage(ServerManager &manager);
    bool applying() const { return applying_; }
    bool busy() const override { return inspecting_ || applying_; }
    void setAppearance(const Theme &theme, bool animated);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void inspect(const QString &path);
    void apply();
    void refreshControls();

    ServerManager &manager_;
    content::ImportReview review_;
    ServerDefinition target_;
    bool inspecting_ = false, applying_ = false;
    ActionButton *browse_, *apply_;
    QLabel *status_, *destination_;
    QLineEdit *worldName_;
    QPlainTextEdit *details_;
};
