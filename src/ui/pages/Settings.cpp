#include "ui/pages/Settings.hpp"
#include "ui/Language.hpp"
#include "services/Diagnostics.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/Theme.hpp"

#include <QColorDialog>
#include <QComboBox>
#include <QCheckBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

SettingsPage::SettingsPage(bool light, bool animations, std::function<void(bool)> themeChanged,
                           std::function<void(bool)> animationsChanged, std::function<void()> consoleSettings,
                           std::function<void()> resourceSettings, std::function<void()> companionSettings,
                           std::function<void()> visualChanged,
                           std::function<void()> audioSettings, std::function<void()> diagnosticsCenter,
                           std::function<void()> about, std::function<void()> updates,
                           QWidget *parent) : QWidget(parent)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 23, 28, 24);
    layout->setSpacing(14);
    layout->addWidget(label(tr("Settings"), "heading"));
    auto *card = panel();
    auto *column = new QVBoxLayout(card);
    column->setContentsMargins(17, 15, 17, 15);
    column->setSpacing(14);
    column->addWidget(label(tr("Appearance"), "section"));

    auto *theme = new QComboBox;
    theme->setObjectName("themeOptions");
    theme->setAccessibleName(tr("Theme"));
    theme->addItems({tr("Dark"), tr("Light")});
    theme->setCurrentIndex(light ? 1 : 0);
    connect(theme, &QComboBox::currentIndexChanged, this,
            [changed = std::move(themeChanged)](int index) { changed(index == 1); });

    auto *motion = new QComboBox;
    motion->setObjectName("motionOptions");
    motion->setAccessibleName(tr("Animations"));
    motion->addItems({tr("On"), tr("Reduced")});
    motion->setCurrentIndex(animations ? 0 : 1);
    connect(motion, &QComboBox::currentIndexChanged, this,
            [changed = std::move(animationsChanged)](int index) { changed(index == 0); });

    auto *themeRow = new QHBoxLayout;
    themeRow->addWidget(label(tr("Theme")));
    themeRow->addStretch();
    themeRow->addWidget(theme);
    column->addLayout(themeRow);
    auto *motionRow = new QHBoxLayout;
    motionRow->addWidget(label(tr("Animations")));
    motionRow->addStretch();
    motionRow->addWidget(motion);
    column->addLayout(motionRow);
    auto *accentRow = new QHBoxLayout;
    accentRow->addWidget(label(tr("Accent color")));
    accentRow->addStretch();
    auto *accent = new QComboBox;
    accent->setObjectName(QStringLiteral("accentPresetCombo"));
    accent->setAccessibleName(tr("Accent color"));
    for (const auto &preset : design::accentPresets()) {
        accent->addItem(QString::fromLatin1(preset.label), QString::fromLatin1(preset.id));
    }
    accent->addItem(tr("Custom color…"), QStringLiteral("custom"));
    const QString savedPreset = Theme::savedAccentPreset();
    accent->setCurrentIndex(qMax(0, accent->findData(savedPreset)));
    accentRow->addWidget(accent);
    auto *customColorBtn = new QPushButton(tr("Pick…"));
    customColorBtn->setObjectName(QStringLiteral("customAccentButton"));
    customColorBtn->setVisible(savedPreset == QStringLiteral("custom"));
    accentRow->addWidget(customColorBtn);
    column->addLayout(accentRow);
    auto *languageRow = new QHBoxLayout;
    languageRow->addWidget(label(tr("Language")));
    languageRow->addStretch();
    auto *language = new QComboBox;
    language->setAccessibleName(tr("Language"));
    for (const auto &choice : interfaceLanguages()) language->addItem(choice.name, choice.code);
    language->setCurrentIndex(qMax(0, language->findData(QSettings().value("appearance/language", "en"))));
    languageRow->addWidget(language);
    column->addLayout(languageRow);
    auto *languageHint = label(tr("Language changes the next time you open Manager."), "caption");
    languageHint->setWordWrap(true);
    column->addWidget(languageHint);
    connect(language, &QComboBox::currentIndexChanged, this, [language](int index) {
        QSettings().setValue("appearance/language", language->itemData(index));
    });
    connect(accent, &QComboBox::currentIndexChanged, this, [this, accent, customColorBtn, visualChanged] {
        const QString id = accent->currentData().toString();
        customColorBtn->setVisible(id == QStringLiteral("custom"));
        if (id == QStringLiteral("custom")) {
            const QColor chosen = QColorDialog::getColor(Theme::savedCustomAccent(), this, tr("Choose Custom Accent Color"));
            if (chosen.isValid())
                Theme::saveAccentPreference(QStringLiteral("custom"), chosen);
        } else {
            Theme::saveAccentPreference(id);
        }
        QSettings().setValue("appearance/accent", id);
        visualChanged();
    });
    connect(customColorBtn, &QPushButton::clicked, this, [this, visualChanged] {
        const QColor chosen = QColorDialog::getColor(Theme::savedCustomAccent(), this, tr("Choose Custom Accent Color"));
        if (chosen.isValid()) {
            Theme::saveAccentPreference(QStringLiteral("custom"), chosen);
            visualChanged();
        }
    });
    auto *effects = new QGridLayout;
    int i = 0;
    const auto check = [this, effects, &i, visualChanged](const QString &text, const QString &key, bool enabled) {
        auto *option = new QCheckBox(text);
        option->setChecked(QSettings().value(key, enabled).toBool());
        effects->addWidget(option, i / 2, i % 2);
        ++i;
        connect(option, &QCheckBox::toggled, this, [key, visualChanged](bool value) {
            QSettings().setValue(key, value);
            if (key == "diagnostics/developer") Diagnostics::setDeveloperMode(value);
            visualChanged();
        });
    };
    check(tr("Artwork"), "appearance/artwork", true);
    check(tr("Dashboard banner"), "appearance/banner", true);
    check(tr("Sidebar background"), "appearance/sidebarArtwork", true);
    check(tr("Gradients"), "appearance/gradients", true);
    check(tr("Low-resource mode"), "appearance/lowResource", false);
    check(tr("Lifecycle particles"), "appearance/particles", true);
    check(tr("Developer Mode"), "diagnostics/developer", false);
    column->addLayout(effects);
    auto *profile = new QComboBox;
    profile->setAccessibleName(tr("Effects profile"));
    profile->addItem(tr("Minimal"), "minimal");
    profile->addItem(tr("Balanced"), "balanced");
    profile->addItem(tr("Cinematic"), "cinematic");
    profile->addItem(tr("Extreme"), "extreme");
    profile->setCurrentIndex(qMax(0, profile->findData(QSettings().value("appearance/effectsProfile", "balanced"))));
    auto *profileRow = new QHBoxLayout;
    profileRow->addWidget(label(tr("Effects profile")));
    profileRow->addStretch();
    profileRow->addWidget(profile);
    column->addLayout(profileRow);
    connect(profile, &QComboBox::currentIndexChanged, this, [profile, visualChanged](int index) {
        QSettings().setValue("appearance/effectsProfile", profile->itemData(index));
        visualChanged();
    });
    layout->addWidget(card);
    auto *console = new ActionButton(tr("Console settings"), "console");
    console->setAppearance(Theme::makeFromSettings(light), animations);
    connect(console, &QPushButton::clicked, this, std::move(consoleSettings));
    layout->addWidget(console, 0, Qt::AlignLeft);
    auto *resources = new ActionButton(tr("Resource monitoring"), "dashboard");
    resources->setAppearance(Theme::makeFromSettings(light), animations);
    connect(resources, &QPushButton::clicked, this, std::move(resourceSettings));
    layout->addWidget(resources, 0, Qt::AlignLeft);
    auto *companion = new ActionButton(tr("Companion settings"), "players");
    companion->setAppearance(Theme::makeFromSettings(light), animations);
    connect(companion, &QPushButton::clicked, this, std::move(companionSettings));
    layout->addWidget(companion, 0, Qt::AlignLeft);
    auto *additional = new QHBoxLayout;
    auto *audio = new ActionButton(tr("Audio and sound effects"));
    auto *diagnostics = new ActionButton(tr("Diagnostics Center (F12)"));
    auto *product = new ActionButton(tr("About"));
    auto *updateCenter = new ActionButton(tr("Updates"));
    updateCenter->setObjectName(QStringLiteral("settingsOpenUpdatesButton"));
    connect(audio, &QPushButton::clicked, this, std::move(audioSettings));
    connect(diagnostics, &QPushButton::clicked, this, std::move(diagnosticsCenter));
    connect(product, &QPushButton::clicked, this, std::move(about));
    connect(updateCenter, &QPushButton::clicked, this, std::move(updates));
    additional->addWidget(audio);
    additional->addWidget(diagnostics);
    additional->addWidget(product);
    additional->addWidget(updateCenter);
    additional->addStretch();
    layout->addLayout(additional);
    layout->addStretch();
}
