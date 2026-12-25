#pragma once

#include "ui/themes/Theme.hpp"

#include <QPointer>
#include <QWidget>
#include <functional>

class ActionButton;
class MotionSettingsPage;
class NotificationSettingsPage;
class PageHeader;
class QStackedWidget;
class SectionTabs;
class ServerManager;
class SoundManager;
class SoundSettingsPage;
class TypographySettingsPage;
class UpdatesPage;

namespace alerts {
class NotificationService;
}

class SettingsWorkspace final : public QWidget {
    Q_OBJECT
public:
    struct Callbacks {
        std::function<void(bool light)> onLightChanged;
        std::function<void(bool animated)> onAnimatedChanged;
        std::function<void()> onConsoleSettings;
        std::function<void()> onResourceSettings;
        std::function<void()> onCompanionSettings;
        std::function<void()> onAppearanceChanged;
        std::function<void()> onTypographyApplied;
        std::function<void()> onMotionApplied;
        std::function<void()> onOpenDiagnostics;
        std::function<void()> onOpenAbout;
        std::function<void()> onOpenDownloads;
        std::function<void()> onOpenServers;
        std::function<void()> onOpenContent;
        std::function<bool()> onApproveApplicationExit;
        std::function<void(const QString &)> onStatusMessage;
    };

    SettingsWorkspace(ServerManager &manager,
                      alerts::NotificationService &notifications,
                      SoundManager &sounds,
                      bool light,
                      bool animated,
                      const Theme &theme,
                      Callbacks callbacks,
                      QWidget *parent = nullptr);

    void openSection(const QString &section);
    QString currentSection() const;
    void setAppearance(const Theme &theme, bool animated);

    SectionTabs *tabs() const { return tabs_; }
    TypographySettingsPage *typographyPage() const;
    MotionSettingsPage *motionPage() const;
    NotificationSettingsPage *notificationSettingsPage() const;
    SoundSettingsPage *soundSettingsPage() const;
    UpdatesPage *updatesPage() const;

private:
    void switchTab(const QString &id);

    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    Callbacks callbacks_;

    PageHeader *header_ = nullptr;
    ActionButton *diagnosticsBtn_ = nullptr;
    ActionButton *aboutBtn_ = nullptr;
    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;

    QPointer<TypographySettingsPage> typographyPage_;
    QPointer<MotionSettingsPage> motionPage_;
    QPointer<NotificationSettingsPage> notificationSettingsPage_;
    QPointer<SoundSettingsPage> soundSettingsPage_;
    QPointer<UpdatesPage> updatesPage_;
};
