#include "ui/pages/SettingsWorkspace.hpp"

#include "ui/animations/MotionController.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/MotionSettingsPage.hpp"
#include "ui/pages/NotificationSettingsPage.hpp"
#include "ui/pages/Settings.hpp"
#include "ui/pages/SoundSettingsPage.hpp"
#include "ui/pages/TypographySettingsPage.hpp"
#include "ui/pages/UpdatesPage.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

SettingsWorkspace::SettingsWorkspace(ServerManager &manager,
                                     alerts::NotificationService &notifications,
                                     SoundManager &sounds,
                                     bool light,
                                     bool animated,
                                     const Theme &theme,
                                     Callbacks callbacks,
                                     QWidget *parent)
    : QWidget(parent)
    , theme_(theme)
    , animated_(animated)
    , callbacks_(std::move(callbacks))
{
    setObjectName(QStringLiteral("settingsWorkspace"));
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 16);
    layout->setSpacing(10);

    layout->addWidget(label(tr("Workspace  /  Settings"), "caption", this));
    header_ = new PageHeader(
        tr("Settings"),
        tr("Customize appearance, typography, motion, alerts, audio, and updates."),
        this);
    diagnosticsBtn_ = new ActionButton(tr("Diagnostics Center"), QStringLiteral("performance"));
    diagnosticsBtn_->setObjectName(QStringLiteral("settingsDiagnosticsButton"));
    connect(diagnosticsBtn_, &QPushButton::clicked, this, [this] {
        if (callbacks_.onOpenDiagnostics) callbacks_.onOpenDiagnostics();
    });
    aboutBtn_ = new ActionButton(tr("About Endstone"), QStringLiteral("settings"));
    aboutBtn_->setObjectName(QStringLiteral("settingsAboutButton"));
    connect(aboutBtn_, &QPushButton::clicked, this, [this] {
        if (callbacks_.onOpenAbout) callbacks_.onOpenAbout();
    });
    header_->addAction(diagnosticsBtn_);
    header_->addAction(aboutBtn_);
    layout->addWidget(header_);

    tabs_ = new SectionTabs(this);
    tabs_->setObjectName(QStringLiteral("appSettingsSectionTabs"));
    tabs_->addTab(QStringLiteral("general"), tr("General & Appearance"), QStringLiteral("settings"));
    tabs_->addTab(QStringLiteral("typography"), tr("Typography"), QStringLiteral("typography"));
    tabs_->addTab(QStringLiteral("motion"), tr("Motion & Effects"), QStringLiteral("motion"));
    tabs_->addTab(QStringLiteral("notifications"), tr("Alerts & Notifications"), QStringLiteral("warning"));
    tabs_->addTab(QStringLiteral("audio"), tr("Sound & Audio"), QStringLiteral("play"));
    tabs_->addTab(QStringLiteral("updates"), tr("Updates"), QStringLiteral("updates"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName(QStringLiteral("appSettingsSectionStack"));
    layout->addWidget(stack_, 1);

    // Persistent Phoenix v2.0 footer bar
    auto *footer = panel("card", this);
    auto *footerRow = new QHBoxLayout(footer);
    footerRow->setContentsMargins(14, 9, 14, 9);
    footerRow->setSpacing(8);
    auto *autoNote = label(tr("Changes apply immediately across all workspaces."), "caption", footer);
    footerRow->addWidget(autoNote);
    footerRow->addStretch();
    auto *resetBtn = new ActionButton(tr("Reset to Defaults"), QStringLiteral("restart"));
    resetBtn->setAppearance(theme_, animated_);
    connect(resetBtn, &QPushButton::clicked, this, [this] {
        if (callbacks_.onStatusMessage)
            callbacks_.onStatusMessage(tr("Open a tab's Restore Defaults control to reset specific preferences."));
    });
    auto *saveBtn = new ActionButton(tr("Save & Apply Changes"), QStringLiteral("check"), true);
    saveBtn->setAppearance(theme_, animated_);
    connect(saveBtn, &QPushButton::clicked, this, [this] {
        if (callbacks_.onAppearanceChanged) callbacks_.onAppearanceChanged();
        if (callbacks_.onStatusMessage) callbacks_.onStatusMessage(tr("Settings saved and applied."));
    });
    footerRow->addWidget(resetBtn);
    footerRow->addWidget(saveBtn);
    layout->addWidget(footer);

    auto *scroll = new QScrollArea(stack_);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setWidget(new SettingsPage(
        light,
        animated,
        [this](bool nextLight) { if (callbacks_.onLightChanged) callbacks_.onLightChanged(nextLight); },
        [this](bool nextAnim) { if (callbacks_.onAnimatedChanged) callbacks_.onAnimatedChanged(nextAnim); },
        [this] { if (callbacks_.onConsoleSettings) callbacks_.onConsoleSettings(); },
        [this] { if (callbacks_.onResourceSettings) callbacks_.onResourceSettings(); },
        [this] { if (callbacks_.onCompanionSettings) callbacks_.onCompanionSettings(); },
        [this] { if (callbacks_.onAppearanceChanged) callbacks_.onAppearanceChanged(); },
        [this] { openSection(QStringLiteral("audio")); },
        [this] { if (callbacks_.onOpenDiagnostics) callbacks_.onOpenDiagnostics(); },
        [this] { if (callbacks_.onOpenAbout) callbacks_.onOpenAbout(); },
        [this] { openSection(QStringLiteral("updates")); }));
    stack_->addWidget(scroll);

    typographyPage_ = new TypographySettingsPage(theme_, stack_);
    typographyPage_->onStatusMessage = [this](const QString &msg) {
        if (callbacks_.onStatusMessage) callbacks_.onStatusMessage(msg);
    };
    typographyPage_->onTypographyApplied = [this] {
        if (callbacks_.onTypographyApplied) callbacks_.onTypographyApplied();
    };
    stack_->addWidget(typographyPage_);

    motionPage_ = new MotionSettingsPage(theme_, stack_);
    motionPage_->onStatusMessage = [this](const QString &msg) {
        if (callbacks_.onStatusMessage) callbacks_.onStatusMessage(msg);
    };
    motionPage_->onMotionApplied = [this] {
        if (callbacks_.onMotionApplied) callbacks_.onMotionApplied();
    };
    stack_->addWidget(motionPage_);

    notificationSettingsPage_ = new NotificationSettingsPage(notifications, theme_, stack_);
    notificationSettingsPage_->onStatusMessage = [this](const QString &msg) {
        if (callbacks_.onStatusMessage) callbacks_.onStatusMessage(msg);
    };
    stack_->addWidget(notificationSettingsPage_);

    soundSettingsPage_ = new SoundSettingsPage(sounds, theme_, stack_);
    soundSettingsPage_->onStatusMessage = [this](const QString &msg) {
        if (callbacks_.onStatusMessage) callbacks_.onStatusMessage(msg);
    };
    stack_->addWidget(soundSettingsPage_);

    updatesPage_ = new UpdatesPage(manager, theme_, animated_, stack_);
    updatesPage_->onStatusMessage = [this](const QString &msg) {
        if (callbacks_.onStatusMessage) callbacks_.onStatusMessage(msg);
    };
    updatesPage_->onApproveApplicationExit = [this] {
        return callbacks_.onApproveApplicationExit ? callbacks_.onApproveApplicationExit() : true;
    };
    updatesPage_->onOpenDownloads = [this] {
        if (callbacks_.onOpenDownloads) callbacks_.onOpenDownloads();
    };
    updatesPage_->onOpenServers = [this] {
        if (callbacks_.onOpenServers) callbacks_.onOpenServers();
    };
    updatesPage_->onOpenContent = [this] {
        if (callbacks_.onOpenContent) callbacks_.onOpenContent();
    };
    stack_->addWidget(updatesPage_);

    tabs_->setCurrentId(QStringLiteral("general"), false);
    setAppearance(theme_, animated_);
}

void SettingsWorkspace::switchTab(const QString &id)
{
    int targetIdx = 0;
    if (id == QLatin1String("typography")) targetIdx = 1;
    else if (id == QLatin1String("motion")) {
        if (motionPage_) motionPage_->refreshStats();
        targetIdx = 2;
    } else if (id == QLatin1String("notifications")) {
        if (notificationSettingsPage_) notificationSettingsPage_->loadFromService();
        targetIdx = 3;
    } else if (id == QLatin1String("audio")) {
        if (soundSettingsPage_) soundSettingsPage_->loadFromManager();
        targetIdx = 4;
    } else if (id == QLatin1String("updates")) {
        targetIdx = 5;
    }
    if (auto *target = stack_->widget(targetIdx)) {
        PageTransition::transitionTo(stack_, target, animated_,
                                     MotionController::Scope::PageTransition,
                                     design::motion::workspaceTab().distancePx);
    }
}

void SettingsWorkspace::openSection(const QString &section)
{
    QString target = QStringLiteral("general");
    if (section == QLatin1String("typography") || section == QLatin1String("motion")
        || section == QLatin1String("notifications") || section == QLatin1String("audio")
        || section == QLatin1String("updates")) {
        target = section;
    }
    tabs_->setCurrentId(target, false);
    switchTab(target);
}

QString SettingsWorkspace::currentSection() const
{
    return tabs_ ? tabs_->currentId() : QStringLiteral("general");
}

TypographySettingsPage *SettingsWorkspace::typographyPage() const { return typographyPage_.data(); }
MotionSettingsPage *SettingsWorkspace::motionPage() const { return motionPage_.data(); }
NotificationSettingsPage *SettingsWorkspace::notificationSettingsPage() const { return notificationSettingsPage_.data(); }
SoundSettingsPage *SettingsWorkspace::soundSettingsPage() const { return soundSettingsPage_.data(); }
UpdatesPage *SettingsWorkspace::updatesPage() const { return updatesPage_.data(); }

void SettingsWorkspace::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme);
    if (diagnosticsBtn_) diagnosticsBtn_->setAppearance(theme, animated);
    if (aboutBtn_) aboutBtn_->setAppearance(theme, animated);
    if (tabs_) tabs_->setAppearance(theme);
    if (typographyPage_) typographyPage_->setAppearance(theme);
    if (motionPage_) motionPage_->setAppearance(theme);
    if (notificationSettingsPage_) notificationSettingsPage_->setAppearance(theme);
    if (soundSettingsPage_) soundSettingsPage_->setAppearance(theme);
    if (updatesPage_) updatesPage_->setAppearance(theme, animated);
}
