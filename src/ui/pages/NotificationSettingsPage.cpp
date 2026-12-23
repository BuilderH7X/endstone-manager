#include "ui/pages/NotificationSettingsPage.hpp"

#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

NotificationSettingsPage::NotificationSettingsPage(alerts::NotificationService &service,
                                                   const Theme &theme,
                                                   QWidget *parent)
    : QWidget(parent), service_(service), theme_(theme)
{
    setObjectName(QStringLiteral("notificationSettingsPage"));
    buildUi();
    loadFromService();
    setAppearance(theme_);
}

void NotificationSettingsPage::buildUi()
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    outer->addWidget(scroll, 1);

    auto *host = new QWidget(scroll);
    auto *root = new QVBoxLayout(host);
    root->setContentsMargins(6, 6, 10, 14);
    root->setSpacing(14);
    scroll->setWidget(host);

    root->addWidget(label(tr("Alerts & Notifications"), "heading", host));
    root->addWidget(label(tr("Configure centralized alert detection, thresholds, quiet mode, history retention, and native OS notification delivery."), "muted", host));

    // Global card
    auto *globalCard = panel("card", host);
    auto *gl = new QVBoxLayout(globalCard);
    gl->setContentsMargins(16, 14, 16, 14);
    gl->setSpacing(10);
    gl->addWidget(label(tr("Global Controls"), "section", globalCard));

    masterEnabled_ = new ToggleSwitch(true, globalCard);
    inAppEnabled_ = new ToggleSwitch(true, globalCard);
    desktopEnabled_ = new ToggleSwitch(true, globalCard);
    soundEnabled_ = new ToggleSwitch(false, globalCard);
    quietMode_ = new ToggleSwitch(false, globalCard);

    gl->addWidget(new SettingsRow(tr("Enable alert engine"), tr("Master switch for all alert evaluation and notification history."), masterEnabled_, globalCard));
    gl->addWidget(new SettingsRow(tr("In-app notifications & toasts"), tr("Show non-blocking toasts and update the Notification Center."), inAppEnabled_, globalCard));
    gl->addWidget(new SettingsRow(tr("Native desktop notifications"), tr("Deliver alerts to Windows / Linux OS notifications when supported."), desktopEnabled_, globalCard));
    gl->addWidget(new SettingsRow(tr("Notification sounds"), tr("Play optional subtle sounds (respects cooldowns and quiet mode)."), soundEnabled_, globalCard));
    gl->addWidget(new SettingsRow(tr("Quiet mode (Do Not Disturb)"), tr("Keep recording alerts in history while suppressing desktop popups and sounds."), quietMode_, globalCard));

    const auto makeSpin = [&](int minV, int maxV, const QString &suffix) {
        auto *sb = new QSpinBox(globalCard);
        sb->setRange(minV, maxV);
        sb->setSuffix(suffix);
        return sb;
    };
    maxHistory_ = makeSpin(20, 2000, tr(" alerts"));
    retentionDays_ = makeSpin(1, 90, tr(" days"));
    cooldownSec_ = makeSpin(5, 3600, tr(" s"));
    repeatSec_ = makeSpin(30, 86400, tr(" s"));
    gl->addWidget(new SettingsRow(tr("Maximum stored alerts"), tr("Bounds notification history memory and disk usage (active alerts preserved first)."), maxHistory_, globalCard));
    gl->addWidget(new SettingsRow(tr("History retention"), tr("Resolved alerts older than this window are pruned automatically."), retentionDays_, globalCard));
    gl->addWidget(new SettingsRow(tr("Default cooldown"), tr("Minimum delay between repeated notifications for the same condition."), cooldownSec_, globalCard));
    gl->addWidget(new SettingsRow(tr("Repeat reminder interval"), tr("How often an ongoing active alert reminds you."), repeatSec_, globalCard));

    backendLabel_ = label({}, "caption", globalCard);
    gl->addWidget(backendLabel_);
    root->addWidget(globalCard);

    // Per-category card
    auto *catCard = panel("card", host);
    auto *cl = new QGridLayout(catCard);
    cl->setContentsMargins(16, 14, 16, 14);
    cl->setSpacing(10);
    cl->addWidget(label(tr("Alert Categories"), "section", catCard), 0, 0);
    cl->addWidget(label(tr("Enabled"), "caption", catCard), 0, 1, Qt::AlignCenter);
    cl->addWidget(label(tr("Recovery"), "caption", catCard), 0, 2, Qt::AlignCenter);

    for (size_t i = 0; i < static_cast<size_t>(alerts::AlertCategory::Count); ++i) {
        const auto cat = static_cast<alerts::AlertCategory>(i);
        cl->addWidget(label(alerts::categoryLabel(cat), "body", catCard), static_cast<int>(i + 1), 0);
        catEnabled_[i] = new ToggleSwitch(true, catCard);
        catRecovery_[i] = new ToggleSwitch(true, catCard);
        cl->addWidget(catEnabled_[i], static_cast<int>(i + 1), 1, Qt::AlignCenter);
        cl->addWidget(catRecovery_[i], static_cast<int>(i + 1), 2, Qt::AlignCenter);
    }
    cl->setColumnStretch(0, 1);
    root->addWidget(catCard);

    // Per-severity matrix card
    auto *sevCard = panel("card", host);
    auto *sl = new QGridLayout(sevCard);
    sl->setContentsMargins(16, 14, 16, 14);
    sl->setSpacing(10);
    sl->addWidget(label(tr("Delivery by Severity"), "section", sevCard), 0, 0);
    sl->addWidget(label(tr("In-app"), "caption", sevCard), 0, 1, Qt::AlignCenter);
    sl->addWidget(label(tr("Desktop OS"), "caption", sevCard), 0, 2, Qt::AlignCenter);

    for (size_t i = 0; i < 4; ++i) {
        const auto sev = static_cast<alerts::AlertSeverity>(i);
        sl->addWidget(label(alerts::severityLabel(sev), "body", sevCard), static_cast<int>(i + 1), 0);
        sevInApp_[i] = new ToggleSwitch(true, sevCard);
        sevDesktop_[i] = new ToggleSwitch(i >= 2, sevCard);
        sl->addWidget(sevInApp_[i], static_cast<int>(i + 1), 1, Qt::AlignCenter);
        sl->addWidget(sevDesktop_[i], static_cast<int>(i + 1), 2, Qt::AlignCenter);
    }
    sl->setColumnStretch(0, 1);
    root->addWidget(sevCard);

    // Alert rules & thresholds card
    auto *ruleCard = panel("card", host);
    auto *rl = new QVBoxLayout(ruleCard);
    rl->setContentsMargins(16, 14, 16, 14);
    rl->setSpacing(10);
    rl->addWidget(label(tr("Alert Rules & Thresholds"), "section", ruleCard));
    rl->addWidget(label(tr("Trigger and recovery thresholds use hysteresis to prevent notification flapping on borderline samples."), "caption", ruleCard));

    auto makeDouble = [&](double minV, double maxV, double step, const QString &suffix) {
        auto *ds = new QDoubleSpinBox(ruleCard);
        ds->setRange(minV, maxV);
        ds->setSingleStep(step);
        ds->setDecimals(1);
        ds->setSuffix(suffix);
        return ds;
    };
    auto makeRuleSpin = [&](int minV, int maxV, const QString &suffix) {
        auto *sb = new QSpinBox(ruleCard);
        sb->setRange(minV, maxV);
        sb->setSuffix(suffix);
        return sb;
    };

    sustainedSec_ = makeRuleSpin(1, 600, tr(" s"));
    tpsWarn_ = makeDouble(5.0, 20.0, 0.5, tr(" TPS"));
    tpsCrit_ = makeDouble(1.0, 19.5, 0.5, tr(" TPS"));
    tpsRec_ = makeDouble(5.5, 20.0, 0.5, tr(" TPS"));
    msptWarn_ = makeDouble(20.0, 1000.0, 2.0, tr(" ms"));
    msptCrit_ = makeDouble(25.0, 5000.0, 5.0, tr(" ms"));
    msptRec_ = makeDouble(5.0, 900.0, 2.0, tr(" ms"));
    cpuWarn_ = makeDouble(20.0, 100.0, 5.0, tr(" %"));
    cpuRec_ = makeDouble(10.0, 95.0, 5.0, tr(" %"));
    memWarn_ = makeRuleSpin(256, 262144, tr(" MiB"));
    memRec_ = makeRuleSpin(128, 262080, tr(" MiB"));
    hostFreeMem_ = makeRuleSpin(64, 65536, tr(" MiB"));
    diskWarn_ = makeDouble(0.5, 1024.0, 0.5, tr(" GiB"));
    diskRec_ = makeDouble(1.0, 2048.0, 0.5, tr(" GiB"));
    playerThreshold_ = makeRuleSpin(1, 10000, tr(" players"));

    rl->addWidget(new SettingsRow(tr("Sustained duration"), tr("Time a condition must stay crossed before raising a warning."), sustainedSec_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Low TPS warning / critical / recovery"), tr("Separate trigger and recovery levels prevent rapid flapping."), tpsWarn_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Critical TPS threshold"), tr("Severe tick-rate collapse."), tpsCrit_, ruleCard));
    rl->addWidget(new SettingsRow(tr("TPS recovery threshold"), tr("TPS must reach this value to resolve low/critical TPS."), tpsRec_, ruleCard));
    rl->addWidget(new SettingsRow(tr("High MSPT warning"), tr("Tick duration warning limit."), msptWarn_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Critical MSPT threshold"), tr("Severe tick duration overload."), msptCrit_, ruleCard));
    rl->addWidget(new SettingsRow(tr("MSPT recovery threshold"), tr("Tick duration must fall below this value to resolve."), msptRec_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Server CPU warning"), tr("Server process CPU threshold (separate from host total)."), cpuWarn_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Server CPU recovery"), tr("CPU must fall below this level to clear."), cpuRec_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Server RAM warning"), tr("Server process memory threshold."), memWarn_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Server RAM recovery"), tr("Process RAM recovery level."), memRec_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Low host free RAM"), tr("Alert when available system memory drops below headroom."), hostFreeMem_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Low disk free space"), tr("Warn when free storage on the server volume runs low."), diskWarn_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Disk recovery free space"), tr("Free space required to resolve the low-disk alert."), diskRec_, ruleCard));
    rl->addWidget(new SettingsRow(tr("Player count threshold"), tr("Optional notice when online players reach this count (enable Players category)."), playerThreshold_, ruleCard));
    root->addWidget(ruleCard);

    // Action row
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    testBtn_ = new ActionButton(tr("Send test notification"), QStringLiteral("send"));
    resetBtn_ = new ActionButton(tr("Restore defaults"), QStringLiteral("restart"));
    saveBtn_ = new ActionButton(tr("Save notification settings"), QStringLiteral("check"), true);
    connect(testBtn_, &QPushButton::clicked, this, [this] {
        service_.sendTestNotification();
        if (onStatusMessage) onStatusMessage(tr("Test notification sent."));
    });
    connect(resetBtn_, &QPushButton::clicked, this, &NotificationSettingsPage::resetDefaults);
    connect(saveBtn_, &QPushButton::clicked, this, &NotificationSettingsPage::applyToService);
    actions->addWidget(testBtn_);
    actions->addStretch(1);
    actions->addWidget(resetBtn_);
    actions->addWidget(saveBtn_);
    root->addLayout(actions);
}

void NotificationSettingsPage::setAppearance(const Theme &theme)
{
    theme_ = theme;
    for (auto *sw : {masterEnabled_, inAppEnabled_, desktopEnabled_, soundEnabled_, quietMode_})
        if (sw) sw->setAppearance(theme_);
    for (auto *sw : catEnabled_)
        if (sw) sw->setAppearance(theme_);
    for (auto *sw : catRecovery_)
        if (sw) sw->setAppearance(theme_);
    for (auto *sw : sevInApp_)
        if (sw) sw->setAppearance(theme_);
    for (auto *sw : sevDesktop_)
        if (sw) sw->setAppearance(theme_);
    for (auto *btn : {testBtn_, resetBtn_, saveBtn_})
        if (btn) btn->setAppearance(theme_, true);
}

void NotificationSettingsPage::loadFromService()
{
    loading_ = true;
    const auto &p = service_.preferences();
    masterEnabled_->setChecked(p.enabled);
    inAppEnabled_->setChecked(p.inAppEnabled);
    desktopEnabled_->setChecked(p.desktopEnabled);
    soundEnabled_->setChecked(p.soundEnabled);
    quietMode_->setChecked(p.quietMode);
    maxHistory_->setValue(p.maxHistory);
    retentionDays_->setValue(p.retentionDays);
    cooldownSec_->setValue(p.defaultCooldownSeconds);
    repeatSec_->setValue(p.defaultRepeatIntervalSeconds);
    for (size_t i = 0; i < static_cast<size_t>(alerts::AlertCategory::Count); ++i) {
        catEnabled_[i]->setChecked(p.categoryEnabled[i]);
        catRecovery_[i]->setChecked(p.categoryRecovery[i]);
    }
    for (size_t i = 0; i < 4; ++i) {
        sevInApp_[i]->setChecked(p.severityInApp[i]);
        sevDesktop_[i]->setChecked(p.severityDesktop[i]);
    }
    sustainedSec_->setValue(p.sustainedSeconds);
    tpsWarn_->setValue(p.tpsWarning);
    tpsCrit_->setValue(p.tpsCritical);
    tpsRec_->setValue(p.tpsRecovery);
    msptWarn_->setValue(p.msptWarning);
    msptCrit_->setValue(p.msptCritical);
    msptRec_->setValue(p.msptRecovery);
    cpuWarn_->setValue(p.cpuWarningPercent);
    cpuRec_->setValue(p.cpuRecoveryPercent);
    memWarn_->setValue(p.processMemoryMiB);
    memRec_->setValue(p.processMemoryRecoveryMiB);
    hostFreeMem_->setValue(p.hostFreeMemoryMiB);
    diskWarn_->setValue(p.diskFreeGiB);
    diskRec_->setValue(p.diskRecoveryGiB);
    playerThreshold_->setValue(p.playerCountThreshold);

    const auto *notifier = service_.desktopNotifier();
    backendLabel_->setText(tr("Active desktop backend: %1 (%2)")
                               .arg(notifier ? notifier->backendName() : tr("none"),
                                    notifier && notifier->isAvailable() ? tr("available") : tr("in-app fallback")));
    loading_ = false;
}

void NotificationSettingsPage::applyToService()
{
    if (loading_)
        return;
    alerts::NotificationPreferences p;
    p.enabled = masterEnabled_->isChecked();
    p.inAppEnabled = inAppEnabled_->isChecked();
    p.desktopEnabled = desktopEnabled_->isChecked();
    p.soundEnabled = soundEnabled_->isChecked();
    p.quietMode = quietMode_->isChecked();
    p.maxHistory = maxHistory_->value();
    p.retentionDays = retentionDays_->value();
    p.defaultCooldownSeconds = cooldownSec_->value();
    p.defaultRepeatIntervalSeconds = repeatSec_->value();
    for (size_t i = 0; i < static_cast<size_t>(alerts::AlertCategory::Count); ++i) {
        p.categoryEnabled[i] = catEnabled_[i]->isChecked();
        p.categoryRecovery[i] = catRecovery_[i]->isChecked();
    }
    for (size_t i = 0; i < 4; ++i) {
        p.severityInApp[i] = sevInApp_[i]->isChecked();
        p.severityDesktop[i] = sevDesktop_[i]->isChecked();
    }
    p.sustainedSeconds = sustainedSec_->value();
    p.tpsWarning = tpsWarn_->value();
    p.tpsCritical = tpsCrit_->value();
    p.tpsRecovery = tpsRec_->value();
    p.msptWarning = msptWarn_->value();
    p.msptCritical = msptCrit_->value();
    p.msptRecovery = msptRec_->value();
    p.cpuWarningPercent = cpuWarn_->value();
    p.cpuRecoveryPercent = cpuRec_->value();
    p.processMemoryMiB = memWarn_->value();
    p.processMemoryRecoveryMiB = memRec_->value();
    p.hostFreeMemoryMiB = hostFreeMem_->value();
    p.diskFreeGiB = diskWarn_->value();
    p.diskRecoveryGiB = diskRec_->value();
    p.playerCountThreshold = playerThreshold_->value();

    service_.setPreferences(p, true);
    loadFromService();
    if (onStatusMessage)
        onStatusMessage(tr("Notification settings saved."));
}

void NotificationSettingsPage::resetDefaults()
{
    service_.resetPreferences(true);
    loadFromService();
    if (onStatusMessage)
        onStatusMessage(tr("Notification settings restored to defaults."));
}
