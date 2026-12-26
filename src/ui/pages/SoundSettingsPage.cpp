#include "ui/pages/SoundSettingsPage.hpp"

#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QSlider>
#include <QTimeEdit>
#include <QVBoxLayout>

SoundSettingsPage::SoundSettingsPage(SoundManager &manager, const Theme &theme, QWidget *parent)
    : QWidget(parent), manager_(manager), theme_(theme)
{
    setObjectName(QStringLiteral("soundSettingsPage"));
    setAttribute(Qt::WA_StyledBackground);
    buildUi();
    loadFromManager();
    connect(&manager_, &SoundManager::settingsChanged, this, [this] {
        if (!loading_) loadFromManager();
    });
}

void SoundSettingsPage::buildUi()
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    outer->addWidget(scroll);

    auto *host = new QWidget(scroll);
    host->setObjectName(QStringLiteral("pageRoot"));
    host->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(host);
    layout->setContentsMargins(20, 14, 20, 18);
    layout->setSpacing(14);
    scroll->setWidget(host);

    auto *header = new PageHeader(
        tr("Sound & Audio"),
        tr("Control interface cues, server lifecycle sounds, alert priorities, quiet hours, and category volumes."),
        host);
    header->setAppearance(theme_);
    backendBadge_ = new StatusBadge(QString{}, NoticeTone::Muted, host);
    header->addAction(backendBadge_);
    layout->addWidget(header);

    backendDetail_ = label(QString{}, "caption", host);
    backendDetail_->setWordWrap(true);
    layout->addWidget(backendDetail_);

    // Master Controls Card
    auto *masterCard = panel("card", host);
    auto *masterLayout = new QVBoxLayout(masterCard);
    masterLayout->setContentsMargins(16, 14, 16, 14);
    masterLayout->setSpacing(10);
    masterLayout->addWidget(label(tr("Master Controls"), "section", masterCard));

    masterEnabled_ = new ToggleSwitch(true, masterCard);
    masterEnabled_->setObjectName(QStringLiteral("audioEnabledToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Enable sound effects"),
        tr("Master switch for all synthesized Endstone Manager audio cues."),
        masterEnabled_, masterCard));

    mutedToggle_ = new ToggleSwitch(false, masterCard);
    mutedToggle_->setObjectName(QStringLiteral("audioMutedToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Mute all audio"),
        tr("Silence playback immediately without losing your configured category levels (Ctrl+Shift+M)."),
        mutedToggle_, masterCard));

    auto *volWrap = new QWidget(masterCard);
    auto *volRow = new QHBoxLayout(volWrap);
    volRow->setContentsMargins(0, 0, 0, 0);
    volRow->setSpacing(8);
    masterVolume_ = new QSlider(Qt::Horizontal, volWrap);
    masterVolume_->setObjectName(QStringLiteral("audioMasterVolumeSlider"));
    masterVolume_->setRange(0, 100);
    masterVolume_->setFixedWidth(150);
    masterVolLabel_ = label(QStringLiteral("55%"), "smallStrong", volWrap);
    masterVolLabel_->setFixedWidth(40);
    masterPreviewBtn_ = new ActionButton(tr("Preview"), QStringLiteral("play"), false);
    masterPreviewBtn_->setParent(volWrap);
    masterPreviewBtn_->setObjectName(QStringLiteral("audioMasterPreviewButton"));
    volRow->addWidget(masterVolume_);
    volRow->addWidget(masterVolLabel_);
    volRow->addWidget(masterPreviewBtn_);
    masterLayout->addWidget(new SettingsRow(
        tr("Master volume"),
        tr("Scales all enabled sound categories uniformly."),
        volWrap, masterCard));

    // Simple grouped toggles for ordinary users (synced with per-category switches below)
    uiGroupToggle_ = new ToggleSwitch(true, masterCard);
    uiGroupToggle_->setObjectName(QStringLiteral("audioQuickUiToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("UI interaction sounds"),
        tr("Clicks, switches, tabs, navigation, and dialog cues."),
        uiGroupToggle_, masterCard));

    notifGroupToggle_ = new ToggleSwitch(true, masterCard);
    notifGroupToggle_->setObjectName(QStringLiteral("audioQuickNotifToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Notification sounds"),
        tr("Alerts, warnings, errors, and update chimes."),
        notifGroupToggle_, masterCard));

    serverGroupToggle_ = new ToggleSwitch(true, masterCard);
    serverGroupToggle_->setObjectName(QStringLiteral("audioQuickServerToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Server & operation sounds"),
        tr("Server start/stop, backups, world preparation, and completion cues."),
        serverGroupToggle_, masterCard));

    packCombo_ = new QComboBox(masterCard);
    packCombo_->setObjectName(QStringLiteral("audioPackCombo"));
    packCombo_->addItem(tr("Endstone (Default)"), QStringLiteral("endstone"));
    packCombo_->addItem(tr("Minimal (Subtle)"), QStringLiteral("minimal"));
    packCombo_->addItem(tr("Voxel (Crisp)"), QStringLiteral("voxel"));
    packCombo_->addItem(tr("Silent"), QStringLiteral("silent"));
    masterLayout->addWidget(new SettingsRow(
        tr("Sound pack"),
        tr("Choose the tonal profile for interface interaction cues."),
        packCombo_, masterCard));

    quietModeToggle_ = new ToggleSwitch(false, masterCard);
    quietModeToggle_->setObjectName(QStringLiteral("audioQuietModeToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Quiet mode (Do Not Disturb)"),
        tr("Suppress non-preview audio playback across all categories."),
        quietModeToggle_, masterCard));

    quietHoursToggle_ = new ToggleSwitch(false, masterCard);
    quietHoursToggle_->setObjectName(QStringLiteral("audioQuietHoursToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Quiet hours schedule"),
        tr("Automatically silence non-preview cues during the configured time window."),
        quietHoursToggle_, masterCard));

    auto *hoursWrap = new QWidget(masterCard);
    auto *hoursRow = new QHBoxLayout(hoursWrap);
    hoursRow->setContentsMargins(0, 0, 0, 0);
    hoursRow->setSpacing(6);
    quietFrom_ = new QTimeEdit(hoursWrap);
    quietTo_ = new QTimeEdit(hoursWrap);
    hoursRow->addWidget(quietFrom_);
    hoursRow->addWidget(label(tr("to"), "caption", hoursWrap));
    hoursRow->addWidget(quietTo_);
    masterLayout->addWidget(new SettingsRow(
        tr("Schedule window"),
        tr("Applies locally on this computer."),
        hoursWrap, masterCard));

    backgroundToggle_ = new ToggleSwitch(false, masterCard);
    backgroundToggle_->setObjectName(QStringLiteral("audioBackgroundToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Play while minimized"),
        tr("Allow server alerts and lifecycle cues when the main window is minimized."),
        backgroundToggle_, masterCard));

    hoverToggle_ = new ToggleSwitch(false, masterCard);
    hoverToggle_->setObjectName(QStringLiteral("audioHoverToggle"));
    masterLayout->addWidget(new SettingsRow(
        tr("Subtle hover sounds"),
        tr("Off by default. Plays a soft cue when hovering over enabled buttons."),
        hoverToggle_, masterCard));
    layout->addWidget(masterCard);

    // Categories Card
    auto *catCard = panel("card", host);
    auto *catLayout = new QVBoxLayout(catCard);
    catLayout->setContentsMargins(16, 14, 16, 14);
    catLayout->setSpacing(8);
    catLayout->addWidget(label(tr("Sound Categories"), "section", catCard));

    for (size_t i = 0; i < static_cast<size_t>(SoundCategory::Count); ++i) {
        const auto cat = static_cast<SoundCategory>(i);
        auto *rowWrap = new QWidget(catCard);
        auto *row = new QHBoxLayout(rowWrap);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(8);

        catEnabled_[i] = new ToggleSwitch(true, rowWrap);
        catEnabled_[i]->setObjectName(QStringLiteral("audioCatToggle_%1").arg(soundCategoryKey(cat)));
        catVolume_[i] = new QSlider(Qt::Horizontal, rowWrap);
        catVolume_[i]->setObjectName(QStringLiteral("audioCatSlider_%1").arg(soundCategoryKey(cat)));
        catVolume_[i]->setRange(0, 100);
        catVolume_[i]->setFixedWidth(120);
        catVolLabel_[i] = label(QStringLiteral("50%"), "caption", rowWrap);
        catVolLabel_[i]->setFixedWidth(36);
        catPreview_[i] = new ActionButton(tr("Test"), QStringLiteral("play"), false);
        catPreview_[i]->setParent(rowWrap);
        catPreview_[i]->setObjectName(QStringLiteral("audioCatPreview_%1").arg(soundCategoryKey(cat)));

        row->addWidget(catEnabled_[i]);
        row->addWidget(catVolume_[i]);
        row->addWidget(catVolLabel_[i]);
        row->addWidget(catPreview_[i]);

        catLayout->addWidget(new SettingsRow(soundCategoryLabel(cat), QString{}, rowWrap, catCard));

        connect(catEnabled_[i], &QPushButton::toggled, this, [this] { applyFromUi(); });
        connect(catVolume_[i], &QSlider::valueChanged, this, [this, i](int v) {
            catVolLabel_[i]->setText(QStringLiteral("%1%").arg(v));
            applyFromUi();
        });
        const QString previewAsset = soundCategoryPreviewAsset(cat);
        connect(catPreview_[i], &QPushButton::clicked, this, [this, previewAsset] {
            manager_.play(previewAsset.toLatin1().constData(), true);
        });
    }
    layout->addWidget(catCard);

    // Asset tester + reset card
    auto *utilCard = panel("card", host);
    auto *utilLayout = new QVBoxLayout(utilCard);
    utilLayout->setContentsMargins(16, 14, 16, 14);
    utilLayout->setSpacing(10);
    utilLayout->addWidget(label(tr("Preview & Maintenance"), "section", utilCard));

    auto *clipWrap = new QWidget(utilCard);
    auto *clipRow = new QHBoxLayout(clipWrap);
    clipRow->setContentsMargins(0, 0, 0, 0);
    clipRow->setSpacing(8);
    clipCombo_ = new QComboBox(clipWrap);
    clipCombo_->setMinimumWidth(220);
    clipCombo_->addItems(manager_.manifestAssets());
    clipPlayBtn_ = new ActionButton(tr("Play Clip"), QStringLiteral("play"), false);
    clipPlayBtn_->setParent(clipWrap);
    clipRow->addWidget(clipCombo_, 1);
    clipRow->addWidget(clipPlayBtn_);
    utilLayout->addWidget(new SettingsRow(
        tr("Bundled sound preview"),
        tr("Original 48 kHz synthesized PCM assets bundled with Endstone Manager."),
        clipWrap, utilCard));

    auto *resetRow = new QHBoxLayout;
    resetRow->addStretch(1);
    resetBtn_ = new ActionButton(tr("Restore Audio Defaults"), QStringLiteral("reset"), false);
    resetBtn_->setParent(utilCard);
    resetBtn_->setObjectName(QStringLiteral("audioResetDefaultsButton"));
    resetRow->addWidget(resetBtn_);
    utilLayout->addLayout(resetRow);
    layout->addWidget(utilCard);
    layout->addStretch(1);

    connect(masterEnabled_, &QPushButton::toggled, this, [this] { applyFromUi(); });
    connect(mutedToggle_, &QPushButton::toggled, this, [this] { applyFromUi(); });
    auto wireGroup = [this](ToggleSwitch *toggle, std::initializer_list<SoundCategory> cats) {
        connect(toggle, &QPushButton::toggled, this, [this, cats](bool on) {
            if (loading_) return;
            loading_ = true;
            for (SoundCategory c : cats)
                catEnabled_[static_cast<size_t>(c)]->setChecked(on);
            loading_ = false;
            applyFromUi();
        });
    };
    wireGroup(uiGroupToggle_, {SoundCategory::Interface, SoundCategory::Navigation, SoundCategory::Dialogs});
    wireGroup(notifGroupToggle_, {SoundCategory::Alerts, SoundCategory::WarningsErrors});
    wireGroup(serverGroupToggle_, {SoundCategory::ServerLifecycle, SoundCategory::BackgroundOps,
                                   SoundCategory::Compatibility, SoundCategory::Success});
    connect(quietModeToggle_, &QPushButton::toggled, this, [this] { applyFromUi(); });
    connect(quietHoursToggle_, &QPushButton::toggled, this, [this] { applyFromUi(); });
    connect(quietFrom_, &QTimeEdit::timeChanged, this, [this] { applyFromUi(); });
    connect(quietTo_, &QTimeEdit::timeChanged, this, [this] { applyFromUi(); });
    connect(backgroundToggle_, &QPushButton::toggled, this, [this] { applyFromUi(); });
    connect(hoverToggle_, &QPushButton::toggled, this, [this] { applyFromUi(); });
    connect(packCombo_, &QComboBox::currentIndexChanged, this, [this] { applyFromUi(); });
    connect(masterVolume_, &QSlider::valueChanged, this, [this](int v) {
        masterVolLabel_->setText(QStringLiteral("%1%").arg(v));
        applyFromUi();
    });
    connect(masterPreviewBtn_, &QPushButton::clicked, this, [this] {
        manager_.play("notifications/notice", true);
    });
    connect(clipPlayBtn_, &QPushButton::clicked, this, [this] {
        if (clipCombo_->currentText().isEmpty()) return;
        manager_.play(clipCombo_->currentText().toLatin1().constData(), true);
    });
    connect(resetBtn_, &QPushButton::clicked, this, &SoundSettingsPage::resetDefaults);
}

void SoundSettingsPage::refreshBackendStatus()
{
    const bool avail = manager_.available();
    if (backendBadge_) {
        backendBadge_->setBadge(avail ? tr("Audio Ready") : tr("No Output Device"),
                                avail ? NoticeTone::Accent : NoticeTone::Warning);
        backendBadge_->setAppearance(theme_);
    }
    if (backendDetail_) {
        const QString err = manager_.lastError();
        backendDetail_->setText(avail
            ? tr("Backend: %1 · Active voices: %2 · All sounds are original procedural audio (no internet required).")
                .arg(manager_.backendName()).arg(manager_.activeVoiceCount())
            : tr("Backend: %1 · Audio playback is gracefully disabled until an output device is available.%2")
                .arg(manager_.backendName(), err.isEmpty() ? QString{} : QStringLiteral(" (%1)").arg(err)));
    }
}

void SoundSettingsPage::loadFromManager()
{
    loading_ = true;
    const auto &s = manager_.currentSettings();
    masterEnabled_->setChecked(s.enabled);
    mutedToggle_->setChecked(s.muted);
    quietModeToggle_->setChecked(s.quietMode);
    quietHoursToggle_->setChecked(s.quietHours);
    quietFrom_->setTime(s.quietFrom);
    quietTo_->setTime(s.quietTo);
    backgroundToggle_->setChecked(s.playWhenMinimized);
    hoverToggle_->setChecked(s.hoverEnabled);
    packCombo_->setCurrentIndex(qMax(0, packCombo_->findData(s.pack)));
    masterVolume_->setValue(s.masterVolume);
    masterVolLabel_->setText(QStringLiteral("%1%").arg(s.masterVolume));
    for (size_t i = 0; i < static_cast<size_t>(SoundCategory::Count); ++i) {
        catEnabled_[i]->setChecked(s.categoryEnabled[i]);
        catVolume_[i]->setValue(s.categoryVolume[i]);
        catVolLabel_[i]->setText(QStringLiteral("%1%").arg(s.categoryVolume[i]));
    }
    if (uiGroupToggle_) {
        uiGroupToggle_->setChecked(
            s.categoryEnabled[static_cast<size_t>(SoundCategory::Interface)]
            || s.categoryEnabled[static_cast<size_t>(SoundCategory::Navigation)]
            || s.categoryEnabled[static_cast<size_t>(SoundCategory::Dialogs)]);
    }
    if (notifGroupToggle_) {
        notifGroupToggle_->setChecked(
            s.categoryEnabled[static_cast<size_t>(SoundCategory::Alerts)]
            || s.categoryEnabled[static_cast<size_t>(SoundCategory::WarningsErrors)]);
    }
    if (serverGroupToggle_) {
        serverGroupToggle_->setChecked(
            s.categoryEnabled[static_cast<size_t>(SoundCategory::ServerLifecycle)]
            || s.categoryEnabled[static_cast<size_t>(SoundCategory::BackgroundOps)]
            || s.categoryEnabled[static_cast<size_t>(SoundCategory::Compatibility)]
            || s.categoryEnabled[static_cast<size_t>(SoundCategory::Success)]);
    }
    refreshBackendStatus();
    loading_ = false;
}

void SoundSettingsPage::applyFromUi()
{
    if (loading_) return;
    loading_ = true;
    SoundSettings s = SoundSettings::defaults();
    s.enabled = masterEnabled_->isChecked();
    s.muted = mutedToggle_->isChecked();
    s.quietMode = quietModeToggle_->isChecked();
    s.quietHours = quietHoursToggle_->isChecked();
    s.quietFrom = quietFrom_->time();
    s.quietTo = quietTo_->time();
    s.playWhenMinimized = backgroundToggle_->isChecked();
    s.hoverEnabled = hoverToggle_->isChecked();
    s.pack = packCombo_->currentData().toString();
    s.masterVolume = masterVolume_->value();
    for (size_t i = 0; i < static_cast<size_t>(SoundCategory::Count); ++i) {
        s.categoryEnabled[i] = catEnabled_[i]->isChecked();
        s.categoryVolume[i] = catVolume_[i]->value();
    }
    manager_.applySettings(s, true);
    refreshBackendStatus();
    loading_ = false;
}

void SoundSettingsPage::resetDefaults()
{
    manager_.resetSettings(true);
    loadFromManager();
    if (onStatusMessage)
        onStatusMessage(tr("Audio settings restored to defaults."));
}

void SoundSettingsPage::setAppearance(const Theme &theme)
{
    theme_ = theme;
    refreshBackendStatus();
    if (masterPreviewBtn_) masterPreviewBtn_->setAppearance(theme, true);
    if (clipPlayBtn_) clipPlayBtn_->setAppearance(theme, true);
    if (resetBtn_) resetBtn_->setAppearance(theme, true);
    for (auto *btn : catPreview_)
        if (btn) btn->setAppearance(theme, true);
}
