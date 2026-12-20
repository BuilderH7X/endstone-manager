#pragma once

#include "services/UpdateEngine.hpp"
#include "ui/themes/Theme.hpp"

#include <QDialog>
#include <functional>

class QCheckBox;
class QLabel;
class QTextBrowser;

class WhatsNewDialog final : public QDialog {
public:
    explicit WhatsNewDialog(
        const updates::ManagerReleaseInfo &release,
        const Theme &theme = Theme::make(false),
        QWidget *parent = nullptr,
        const QString &previewScreenshotPath = {});

    std::function<void()> onViewFullChangelog;

    static bool shouldShowOnStartup(const QString &installedVersion);
    static void markVersionSeen(const QString &installedVersion);

private:
    updates::ManagerReleaseInfo release_;
    QCheckBox *dontShowCheck_ = nullptr;
    QTextBrowser *notesBrowser_ = nullptr;
    QLabel *screenshotLabel_ = nullptr;
};
