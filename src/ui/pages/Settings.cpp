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
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(6, 8, 6, 12);
    layout->setSpacing(14);

    // ------------------------------------------------------------------------
    // Left Column: Appearance & Styling + Interface Features & Performance
    // ------------------------------------------------------------------------
    auto *leftCol = new QVBoxLayout;
    leftCol->setSpacing(14);

    auto *card = panel();
    auto *column = new QVBoxLayout(card);
    column->setContentsMargins(18, 16, 18, 16);
    column->setSpacing(12);
    column->addWidget(label(tr("Appearance & Styling"), "section"));

    auto *theme = new QComboBox;
    theme->setObjectName("themeOptions");
    theme->setAccessibleName(tr("Theme"));
    theme->addItems({tr("Dark (Endstone Obsidian)"), tr("Light")});
    theme->setCurrentIndex(light ? 1 : 0);
    connect(theme, &QComboBox::currentIndexChanged, this,
            [changed = std::move(themeChanged)](int index) { changed(index == 1); });

    auto *motion = new QComboBox;
    motion->setObjectName("motionOptions");
    motion->setAccessibleName(tr("Animations"));
    motion->addItems({tr("Enabled (Smooth Transitions)"), tr("Reduced")});
    motion->setCurrentIndex(animations ? 0 : 1);
    connect(motion, &QComboBox::currentIndexChanged, this,
            [changed = std::move(animationsChanged)](int index) { changed(index == 0); });

    auto addDivider = [&] {
        auto *div = new QFrame(card);
        div->setObjectName(QStringLiteral("settingsDivider"));
        div->setFrameShape(QFrame::HLine);
        column->addWidget(div);
    };
    auto *themeRow = new QHBoxLayout;
    themeRow->addWidget(label(tr("Theme")));
    themeRow->addStretch();
    themeRow->addWidget(theme);
    column->addLayout(themeRow);
    addDivider();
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
    addDivider();
    auto *motionRow = new QHBoxLayout;
    motionRow->addWidget(label(tr("Animations")));
    motionRow->addStretch();
    motionRow->addWidget(motion);
    column->addLayout(motionRow);
    addDivider();
    auto *profile = new QComboBox;
    profile->setAccessibleName(tr("Effects profile"));
    profile->addItem(tr("Minimal"), "minimal");
    profile->addItem(tr("Balanced"), "balanced");
    profile->addItem(tr("Cinematic"), "cinematic");
    profile->addItem(tr("Extreme (Acrylic & Glow)"), "extreme");
    profile->setCurrentIndex(qMax(0, profile->findData(QSettings().value("appearance/effectsProfile", "balanced"))));
    auto *profileRow = new QHBoxLayout;
    profileRow->addWidget(label(tr("Effects profile")));
    profileRow->addStretch();
    profileRow->addWidget(profile);
    column->addLayout(profileRow);
    addDivider();
    connect(profile, &QComboBox::currentIndexChanged, this, [profile, visualChanged](int index) {
        QSettings().setValue("appearance/effectsProfile", profile->itemData(index));
        visualChanged();
    });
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
    leftCol->addWidget(card);

    // Interface Features & Performance card (2-column ToggleSwitch grid)
    auto *featuresCard = panel();
    auto *featuresLay = new QVBoxLayout(featuresCard);
    featuresLay->setContentsMargins(18, 16, 18, 16);
    featuresLay->setSpacing(12);
    featuresLay->addWidget(label(tr("Interface Features & Performance"), "section"));
    auto *effects = new QGridLayout;
    effects->setHorizontalSpacing(18);
    effects->setVerticalSpacing(10);
    int i = 0;
    const Theme activeTheme = Theme::makeFromSettings(light);
    const auto check = [this, effects, &i, visualChanged, activeTheme](const QString &text, const QString &desc, const QString &key, bool enabled) {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *sw = new ToggleSwitch(QSettings().value(key, enabled).toBool());
        sw->setAppearance(activeTheme);
        auto *textCol = new QVBoxLayout;
        textCol->setSpacing(1);
        auto *topLine = new QHBoxLayout;
        topLine->setSpacing(6);
        topLine->addWidget(label(text, "smallStrong"));
        auto *statePill = label(sw->isChecked() ? tr("ON") : tr("OFF"), "version");
        statePill->setStyleSheet(sw->isChecked()
            ? QStringLiteral("color: #22C55E; border-color: rgba(34,197,94,0.4);")
            : QStringLiteral("color: #949EB8;"));
        topLine->addWidget(statePill);
        topLine->addStretch();
        auto *sub = label(desc, "caption");
        sub->setWordWrap(true);
        textCol->addLayout(topLine);
        textCol->addWidget(sub);
        row->addWidget(sw, 0, Qt::AlignTop);
        row->addLayout(textCol, 1);
        auto *wrap = new QWidget;
        wrap->setLayout(row);
        effects->addWidget(wrap, i / 2, i % 2);
        ++i;
        connect(sw, &QAbstractButton::toggled, this, [key, visualChanged, statePill](bool value) {
            QSettings().setValue(key, value);
            if (key == "diagnostics/developer") Diagnostics::setDeveloperMode(value);
            statePill->setText(value ? tr("ON") : tr("OFF"));
            statePill->setStyleSheet(value
                ? QStringLiteral("color: #22C55E; border-color: rgba(34,197,94,0.4);")
                : QStringLiteral("color: #949EB8;"));
            visualChanged();
        });
    };
    check(tr("Artwork"), tr("Minecraft-inspired environmental art"), "appearance/artwork", true);
    check(tr("Sidebar background"), tr("Glassmorphic backdrop layer"), "appearance/sidebarArtwork", true);
    check(tr("Dashboard banner"), tr("Server header artwork banners"), "appearance/banner", true);
    check(tr("Gradients & Glow"), tr("Vibrant neon gradient accents"), "appearance/gradients", true);
    check(tr("Lifecycle particles"), tr("Ambient particles on active states"), "appearance/particles", true);
    check(tr("Low-resource mode"), tr("Disable heavy visuals on low-spec PCs"), "appearance/lowResource", false);
    check(tr("Developer Mode"), tr("Unlock advanced debugging & IPC tools"), "diagnostics/developer", false);
    featuresLay->addLayout(effects);
    leftCol->addWidget(featuresCard);
    leftCol->addStretch();
    layout->addLayout(leftCol, 3);

    // ------------------------------------------------------------------------
    // Right Column: Live Theme Preview + Quick Configuration Links (2×3)
    // ------------------------------------------------------------------------
    auto *rightCol = new QVBoxLayout;
    rightCol->setSpacing(14);

    auto *previewCard = panel();
    auto *previewLay = new QVBoxLayout(previewCard);
    previewLay->setContentsMargins(18, 16, 18, 16);
    previewLay->setSpacing(12);
    previewLay->addWidget(label(tr("Live Theme Preview"), "section"));
    auto *miniShell = panel("card", previewCard);
    miniShell->setStyleSheet(QStringLiteral("QFrame#card { background: %1; border: 1px solid %2; border-radius: 12px; }")
        .arg(activeTheme.inset.name(), activeTheme.border.name()));
    auto *msLay = new QVBoxLayout(miniShell);
    msLay->setContentsMargins(14, 14, 14, 14);
    msLay->setSpacing(10);
    msLay->addWidget(label(tr("Endstone Manager"), "smallStrong", miniShell));
    auto *miniHero = panel("phoenixHeroCard", miniShell);
    miniHero->setObjectName(QStringLiteral("phoenixHeroCard"));
    auto *mhRow = new QHBoxLayout(miniHero);
    mhRow->setContentsMargins(12, 10, 12, 10);
    auto *mhText = new QVBoxLayout;
    mhText->setSpacing(2);
    mhText->addWidget(label(tr("Survival SMP"), "section", miniHero));
    auto *mhStatus = label(tr("● Online · 20.0 TPS · 12.4 ms"), "caption", miniHero);
    mhStatus->setStyleSheet(QStringLiteral("color: #22C55E; font-weight: 600;"));
    mhText->addWidget(mhStatus);
    mhRow->addLayout(mhText, 1);
    auto *mhIcon = label({}, nullptr, miniHero);
    mhIcon->setPixmap(QPixmap(QStringLiteral(":/branding/icon_64.png")).scaled(34, 34, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    mhRow->addWidget(mhIcon);
    msLay->addWidget(miniHero);
    auto *mhBtns = new QHBoxLayout;
    auto *pBtn = new ActionButton(tr("Primary Action"), {}, true);
    pBtn->setAppearance(activeTheme, animations);
    auto *sBtn = new ActionButton(tr("Secondary"));
    sBtn->setAppearance(activeTheme, animations);
    mhBtns->addWidget(pBtn, 1);
    mhBtns->addWidget(sBtn, 1);
    msLay->addLayout(mhBtns);
    previewLay->addWidget(miniShell);
    previewLay->addWidget(label(tr("Previewing %1 on %2 theme.").arg(activeTheme.accent.name(), light ? tr("Light") : tr("Dark Obsidian")), "caption"));
    rightCol->addWidget(previewCard);

    auto *toolsCard = panel();
    auto *toolsLay = new QVBoxLayout(toolsCard);
    toolsLay->setContentsMargins(18, 16, 18, 16);
    toolsLay->setSpacing(10);
    toolsLay->addWidget(label(tr("Quick Configuration Links"), "section"));
    auto *toolsGrid = new QGridLayout;
    toolsGrid->setSpacing(8);
    auto addLink = [&](int idx, const QString &text, const QString &icon, std::function<void()> cb) {
        auto *btn = new ActionButton(text, icon);
        btn->setAppearance(activeTheme, animations);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(btn, &QPushButton::clicked, this, std::move(cb));
        toolsGrid->addWidget(btn, idx / 2, idx % 2);
    };
    addLink(0, tr("Console Settings"), QStringLiteral("console"), std::move(consoleSettings));
    addLink(1, tr("Resource Monitoring"), QStringLiteral("dashboard"), std::move(resourceSettings));
    addLink(2, tr("Companion Settings"), QStringLiteral("players"), std::move(companionSettings));
    addLink(3, tr("Audio & Sound Effects"), QStringLiteral("play"), std::move(audioSettings));
    addLink(4, tr("Diagnostics Center (F12)"), QStringLiteral("performance"), std::move(diagnosticsCenter));
    addLink(5, tr("System Update Log"), QStringLiteral("updates"), std::move(updates));
    toolsLay->addLayout(toolsGrid);
    rightCol->addWidget(toolsCard);
    rightCol->addStretch();
    layout->addLayout(rightCol, 2);
    (void)about;
}
