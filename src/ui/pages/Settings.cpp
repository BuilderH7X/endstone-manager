#include "ui/pages/Settings.hpp"
#include "ui/components/Controls.hpp"

#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QVBoxLayout>

SettingsPage::SettingsPage(bool light, bool animations, std::function<void(bool)> themeChanged,
                           std::function<void(bool)> animationsChanged, std::function<void()> consoleSettings,
                           std::function<void()> resourceSettings, std::function<void()> companionSettings,
                           QWidget *parent) : QWidget(parent)
{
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
    layout->addWidget(card);
    auto *console = new ActionButton(tr("Console settings"), "console");
    console->setAppearance(Theme::make(light), animations);
    connect(console, &QPushButton::clicked, this, std::move(consoleSettings));
    layout->addWidget(console, 0, Qt::AlignLeft);
    auto *resources = new ActionButton(tr("Resource monitoring"), "dashboard");
    resources->setAppearance(Theme::make(light), animations);
    connect(resources, &QPushButton::clicked, this, std::move(resourceSettings));
    layout->addWidget(resources, 0, Qt::AlignLeft);
    auto *companion = new ActionButton(tr("Companion settings"), "players");
    companion->setAppearance(Theme::make(light), animations);
    connect(companion, &QPushButton::clicked, this, std::move(companionSettings));
    layout->addWidget(companion, 0, Qt::AlignLeft);
    layout->addStretch();
}
