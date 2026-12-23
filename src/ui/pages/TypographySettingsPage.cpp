#include "ui/pages/TypographySettingsPage.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

TypographySettingsPage::TypographySettingsPage(const Theme &theme, QWidget *parent)
    : QWidget(parent), theme_(theme)
{
    setObjectName(QStringLiteral("typographySettingsPage"));
    setAttribute(Qt::WA_StyledBackground);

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
        tr("Typography & Custom Fonts"),
        tr("Bold, readable typography with bundled SIL OFL fonts and local TTF/OTF importing."),
        host);
    header->setAppearance(theme_);
    layout->addWidget(header);

    // Core font controls card
    auto *card = panel("card", host);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(16, 14, 16, 14);
    cardLayout->setSpacing(10);
    cardLayout->addWidget(label(tr("Font Selection & Hierarchy"), "section", card));

    appFamily_ = new QComboBox(card);
    appFamily_->setObjectName(QStringLiteral("typographyAppFontCombo"));
    appFamily_->setAccessibleName(tr("Application font family"));
    appFamily_->setMinimumWidth(240);
    cardLayout->addWidget(new SettingsRow(
        tr("Application font"),
        tr("Primary font for headings, navigation, cards, buttons, and descriptions."),
        appFamily_, card));

    consoleFamily_ = new QComboBox(card);
    consoleFamily_->setObjectName(QStringLiteral("typographyConsoleFontCombo"));
    consoleFamily_->setAccessibleName(tr("Console font family"));
    consoleFamily_->setMinimumWidth(240);
    cardLayout->addWidget(new SettingsRow(
        tr("Console font"),
        tr("Independent monospace font for server logs and command output."),
        consoleFamily_, card));

    monoWarning_ = new InlineNotice(NoticeTone::Warning, card);
    monoWarning_->setObjectName(QStringLiteral("typographyMonoWarning"));
    monoWarning_->setNotice(
        NoticeTone::Warning,
        tr("Proportional console font selected"),
        tr("Non-monospace fonts may misalign timestamps and table output in the Console."));
    monoWarning_->hide();
    cardLayout->addWidget(monoWarning_);

    bodyWeight_ = new QComboBox(card);
    bodyWeight_->setObjectName(QStringLiteral("typographyWeightCombo"));
    bodyWeight_->setAccessibleName(tr("Font weight"));
    bodyWeight_->addItem(tr("Regular (400)"), 400);
    bodyWeight_->addItem(tr("Medium (500)"), 500);
    bodyWeight_->addItem(tr("Semibold (600)"), 600);
    bodyWeight_->addItem(tr("Bold (700)"), 700);
    bodyWeight_->addItem(tr("ExtraBold (800)"), 800);
    cardLayout->addWidget(new SettingsRow(
        tr("Body weight"),
        tr("Controls the base weight for ordinary UI text. Unavailable weights fall back automatically."),
        bodyWeight_, card));

    baseSize_ = new QSpinBox(card);
    baseSize_->setObjectName(QStringLiteral("typographyBaseSizeSpin"));
    baseSize_->setRange(design::typography::minBaseSize, design::typography::maxBaseSize);
    baseSize_->setSuffix(QStringLiteral(" px"));
    cardLayout->addWidget(new SettingsRow(
        tr("Base font size"),
        tr("Default size for body text, buttons, and controls (11–18 px)."),
        baseSize_, card));

    headingScale_ = new QDoubleSpinBox(card);
    headingScale_->setObjectName(QStringLiteral("typographyHeadingScaleSpin"));
    headingScale_->setRange(design::typography::minHeadingScale, design::typography::maxHeadingScale);
    headingScale_->setSingleStep(0.05);
    headingScale_->setSuffix(QStringLiteral("×"));
    cardLayout->addWidget(new SettingsRow(
        tr("Heading scale"),
        tr("Adjusts page headings, section headers, and metric numbers proportionally."),
        headingScale_, card));

    consoleSize_ = new QSpinBox(card);
    consoleSize_->setObjectName(QStringLiteral("typographyConsoleSizeSpin"));
    consoleSize_->setRange(design::typography::minConsoleSize, design::typography::maxConsoleSize);
    consoleSize_->setSuffix(QStringLiteral(" px"));
    cardLayout->addWidget(new SettingsRow(
        tr("Console font size"),
        tr("Synchronized with Console settings (8–28 px)."),
        consoleSize_, card));

    letterSpacing_ = new QDoubleSpinBox(card);
    letterSpacing_->setObjectName(QStringLiteral("typographyLetterSpacingSpin"));
    letterSpacing_->setRange(design::typography::minLetterSpacing, design::typography::maxLetterSpacing);
    letterSpacing_->setSingleStep(0.2);
    letterSpacing_->setSuffix(QStringLiteral(" px"));
    cardLayout->addWidget(new SettingsRow(
        tr("Letter spacing"),
        tr("Optional tracking adjustment for application text."),
        letterSpacing_, card));

    boldMode_ = new ToggleSwitch(true, card);
    boldMode_->setObjectName(QStringLiteral("typographyBoldModeToggle"));
    boldMode_->setAccessibleName(tr("Global bold typography mode"));
    boldMode_->setAppearance(theme_);
    cardLayout->addWidget(new SettingsRow(
        tr("Bold typography mode"),
        tr("Emphasizes headings, card titles, metrics, navigation labels, and buttons."),
        boldMode_, card));

    auto *actionsRow = new QHBoxLayout;
    actionsRow->setSpacing(8);
    applyBtn_ = new ActionButton(tr("Apply Typography"), QStringLiteral("check"), true);
    applyBtn_->setObjectName(QStringLiteral("typographyApplyButton"));
    applyBtn_->setAppearance(theme_, true);
    resetBtn_ = new ActionButton(tr("Restore Defaults"), QStringLiteral("refresh"));
    resetBtn_->setObjectName(QStringLiteral("typographyResetButton"));
    resetBtn_->setAppearance(theme_, true);
    actionsRow->addWidget(applyBtn_);
    actionsRow->addWidget(resetBtn_);
    actionsRow->addStretch();
    cardLayout->addLayout(actionsRow);
    layout->addWidget(card);

    // Custom fonts card
    auto *importCard = panel("card", host);
    auto *importLayout = new QVBoxLayout(importCard);
    importLayout->setContentsMargins(16, 14, 16, 14);
    importLayout->setSpacing(10);
    importLayout->addWidget(label(tr("Imported Custom Fonts"), "section", importCard));
    auto *importHint = label(
        tr("Import local .ttf, .otf, .ttc, or .otc files (max 25 MiB). Fonts are copied into your user-data directory and preserved across Manager updates. Original files on your computer are never modified."),
        "caption", importCard);
    importHint->setWordWrap(true);
    importLayout->addWidget(importHint);

    importedList_ = new QListWidget(importCard);
    importedList_->setObjectName(QStringLiteral("typographyImportedList"));
    importedList_->setMaximumHeight(120);
    importLayout->addWidget(importedList_);

    auto *importBtns = new QHBoxLayout;
    importBtn_ = new ActionButton(tr("Import Font…"), QStringLiteral("downloads"));
    importBtn_->setObjectName(QStringLiteral("typographyImportButton"));
    importBtn_->setAppearance(theme_, true);
    removeBtn_ = new ActionButton(tr("Remove Selected"));
    removeBtn_->setObjectName(QStringLiteral("typographyRemoveButton"));
    removeBtn_->setAppearance(theme_, true);
    importBtns->addWidget(importBtn_);
    importBtns->addWidget(removeBtn_);
    importBtns->addStretch();
    importLayout->addLayout(importBtns);
    layout->addWidget(importCard);

    // Live interactive preview card
    auto *previewCard = panel("card", host);
    previewCard->setObjectName(QStringLiteral("typographyPreviewCard"));
    previewCard->setObjectName(QStringLiteral("card"));
    auto *previewLayout = new QVBoxLayout(previewCard);
    previewLayout->setContentsMargins(16, 14, 16, 14);
    previewLayout->setSpacing(10);
    previewLayout->addWidget(label(tr("Live Preview"), "section", previewCard));

    previewHeading_ = label(tr("Endstone Manager"), "heading", previewCard);
    previewLayout->addWidget(previewHeading_);

    auto *previewRow = new QHBoxLayout;
    previewRow->setSpacing(16);
    previewNav_ = label(tr("Dashboard  ·  Servers  ·  Performance  ·  Content"), "smallStrong", previewCard);
    previewRow->addWidget(previewNav_, 1);
    previewButton_ = new ActionButton(tr("Start Server"), QStringLiteral("play"), true);
    previewButton_->setAppearance(theme_, true);
    previewRow->addWidget(previewButton_);
    previewLayout->addLayout(previewRow);

    auto *sampleServer = panel("serverCard", previewCard);
    auto *sampleServerLayout = new QHBoxLayout(sampleServer);
    sampleServerLayout->setContentsMargins(14, 10, 14, 10);
    auto *leftCol = new QVBoxLayout;
    previewCardTitle_ = label(tr("Survival SMP"), "section", sampleServer);
    previewDesc_ = label(tr("Running Endstone smoothly on Bedrock Dedicated Server with live telemetry."), "caption", sampleServer);
    previewDesc_->setWordWrap(true);
    leftCol->addWidget(previewCardTitle_);
    leftCol->addWidget(previewDesc_);
    sampleServerLayout->addLayout(leftCol, 1);
    previewMetric_ = label(tr("20.0 TPS"), "metric", sampleServer);
    sampleServerLayout->addWidget(previewMetric_, 0, Qt::AlignVCenter);
    previewLayout->addWidget(sampleServer);

    previewMulti_ = label(QStringLiteral("English · Survival Realm · مرحبا بالعالم 20.0 TPS · 日本語 · 한국어 · 中文 · Кириллица"), "body", previewCard);
    previewMulti_->setWordWrap(true);
    previewLayout->addWidget(previewMulti_);

    previewConsole_ = new QLabel(QStringLiteral("[12:04:18 INFO] Server started on 0.0.0.0:19132 (20.0 TPS, 14.2 ms/tick)"), previewCard);
    previewConsole_->setObjectName(QStringLiteral("typographyConsolePreview"));
    previewConsole_->setWordWrap(true);
    previewLayout->addWidget(previewConsole_);
    layout->addWidget(previewCard);
    layout->addStretch();

    populateFontLists();
    refreshImportedList();
    loadFromManager();

    auto hookPreview = [this] {
        if (!loading_) updatePreview();
    };
    connect(appFamily_, &QComboBox::currentTextChanged, this, hookPreview);
    connect(consoleFamily_, &QComboBox::currentTextChanged, this, hookPreview);
    connect(bodyWeight_, &QComboBox::currentIndexChanged, this, hookPreview);
    connect(baseSize_, &QSpinBox::valueChanged, this, hookPreview);
    connect(headingScale_, &QDoubleSpinBox::valueChanged, this, hookPreview);
    connect(consoleSize_, &QSpinBox::valueChanged, this, hookPreview);
    connect(letterSpacing_, &QDoubleSpinBox::valueChanged, this, hookPreview);
    connect(boldMode_, &QAbstractButton::toggled, this, hookPreview);

    connect(applyBtn_, &QPushButton::clicked, this, &TypographySettingsPage::applyDraft);
    connect(resetBtn_, &QPushButton::clicked, this, [this] {
        TypographyManager::instance().resetToDefaults(true);
        loadFromManager();
        if (onTypographyApplied) onTypographyApplied();
        if (onStatusMessage) onStatusMessage(tr("Default typography restored (Inter Bold)."));
    });
    connect(importBtn_, &QPushButton::clicked, this, &TypographySettingsPage::importFontDialog);
    connect(removeBtn_, &QPushButton::clicked, this, &TypographySettingsPage::removeSelectedImportedFont);
    connect(&TypographyManager::instance(), &TypographyManager::importedFontsChanged, this, [this] {
        const QString prevApp = appFamily_->currentText();
        const QString prevCon = consoleFamily_->currentText();
        populateFontLists();
        refreshImportedList();
        const int ai = appFamily_->findText(prevApp, Qt::MatchFixedString);
        if (ai >= 0) appFamily_->setCurrentIndex(ai);
        const int ci = consoleFamily_->findText(prevCon, Qt::MatchFixedString);
        if (ci >= 0) consoleFamily_->setCurrentIndex(ci);
    });
}

void TypographySettingsPage::setAppearance(const Theme &theme)
{
    theme_ = theme;
    boldMode_->setAppearance(theme);
    monoWarning_->setAppearance(theme, false);
    applyBtn_->setAppearance(theme, true);
    resetBtn_->setAppearance(theme, true);
    importBtn_->setAppearance(theme, true);
    removeBtn_->setAppearance(theme, true);
    previewButton_->setAppearance(theme, true);
}

void TypographySettingsPage::populateFontLists()
{
    const bool wasLoading = loading_;
    loading_ = true;
    auto &tm = TypographyManager::instance();
    appFamily_->clear();
    appFamily_->addItems(tm.availableAppFamilies());
    consoleFamily_->clear();
    consoleFamily_->addItems(tm.availableConsoleFamilies());
    loading_ = wasLoading;
}

void TypographySettingsPage::refreshImportedList()
{
    importedList_->clear();
    const auto &imported = TypographyManager::instance().importedFonts();
    if (imported.isEmpty()) {
        auto *item = new QListWidgetItem(tr("No custom fonts imported yet."), importedList_);
        item->setFlags(Qt::NoItemFlags);
        removeBtn_->setEnabled(false);
        return;
    }
    for (const auto &info : imported) {
        const QString kind = info.monospace ? tr("Monospace") : tr("Proportional");
        const QString labelText = QStringLiteral("%1  (%2 · %3 · %4 KiB)")
            .arg(info.family, info.fileName, kind)
            .arg(qMax<qint64>(1, info.bytes / 1024));
        auto *item = new QListWidgetItem(labelText, importedList_);
        item->setData(Qt::UserRole, info.id);
    }
    importedList_->setCurrentRow(0);
    removeBtn_->setEnabled(true);
}

void TypographySettingsPage::loadFromManager()
{
    loading_ = true;
    const auto &p = TypographyManager::instance().preferences();
    const int ai = appFamily_->findText(p.appFamily, Qt::MatchFixedString);
    appFamily_->setCurrentIndex(ai >= 0 ? ai : 0);
    const int ci = consoleFamily_->findText(p.consoleFamily, Qt::MatchFixedString);
    consoleFamily_->setCurrentIndex(ci >= 0 ? ci : 0);
    const int wi = bodyWeight_->findData(p.bodyWeight);
    bodyWeight_->setCurrentIndex(wi >= 0 ? wi : 1);
    baseSize_->setValue(p.baseFontSize);
    headingScale_->setValue(p.headingScale);
    consoleSize_->setValue(p.consoleFontSize);
    letterSpacing_->setValue(p.letterSpacing);
    boldMode_->setChecked(p.boldMode);
    loading_ = false;
    updatePreview();
}

TypographyPreferences TypographySettingsPage::gatherDraft() const
{
    TypographyPreferences p;
    p.appFamily = appFamily_->currentText().trimmed();
    p.consoleFamily = consoleFamily_->currentText().trimmed();
    p.bodyWeight = bodyWeight_->currentData().toInt();
    p.baseFontSize = baseSize_->value();
    p.headingScale = headingScale_->value();
    p.consoleFontSize = consoleSize_->value();
    p.letterSpacing = letterSpacing_->value();
    p.boldMode = boldMode_->isChecked();
    return p;
}

void TypographySettingsPage::updatePreview()
{
    const auto draft = gatherDraft();
    auto &tm = TypographyManager::instance();
    const bool isMono = tm.isMonospaceFont(tm.resolvedConsoleFamily(draft));
    monoWarning_->setVisible(!isMono && draft.consoleFamily != QStringLiteral("System Default"));

    previewHeading_->setFont(tm.fontForRole(TypographyManager::Role::PageHeading, draft));
    previewNav_->setFont(tm.fontForRole(TypographyManager::Role::Navigation, draft));
    previewCardTitle_->setFont(tm.fontForRole(TypographyManager::Role::CardTitle, draft));
    previewMetric_->setFont(tm.fontForRole(TypographyManager::Role::MetricValue, draft));
    previewButton_->setFont(tm.fontForRole(TypographyManager::Role::Button, draft));
    previewDesc_->setFont(tm.fontForRole(TypographyManager::Role::Caption, draft));
    previewMulti_->setFont(tm.fontForRole(TypographyManager::Role::Body, draft));
    previewConsole_->setFont(tm.fontForRole(TypographyManager::Role::Console, draft));

    if (!loading_ && isVisible()) {
        if (auto *card = findChild<QFrame *>(QStringLiteral("typographyPreviewCard"))) {
            if (MotionController::instance().shouldAnimateWidget(card, MotionController::Scope::MicroInteraction))
                AnimationEngine::instance().fade(card, 0.78, 1.0, MotionController::Scope::MicroInteraction, 140, QStringLiteral("typoPreview"));
        }
    }
}

void TypographySettingsPage::applyDraft()
{
    const auto draft = gatherDraft();
    TypographyManager::instance().setPreferences(draft, true);
    if (onTypographyApplied) onTypographyApplied();
    if (onStatusMessage) onStatusMessage(tr("Typography applied live (%1).").arg(draft.appFamily));
}

void TypographySettingsPage::importFontDialog()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Import Custom Font"),
        {},
        tr("Font Files (*.ttf *.otf *.ttc *.otc)"));
    if (path.isEmpty())
        return;
    const auto res = TypographyManager::instance().importCustomFont(path);
    if (!res.ok) {
        if (onStatusMessage) onStatusMessage(res.error);
        return;
    }
    const int ai = appFamily_->findText(res.info.family, Qt::MatchFixedString);
    if (ai >= 0) appFamily_->setCurrentIndex(ai);
    if (onStatusMessage) {
        onStatusMessage(res.duplicate
            ? tr("Font %1 is already imported.").arg(res.info.family)
            : tr("Imported custom font %1.").arg(res.info.family));
    }
    updatePreview();
}

void TypographySettingsPage::removeSelectedImportedFont()
{
    auto *item = importedList_->currentItem();
    if (!item) return;
    const QString id = item->data(Qt::UserRole).toString();
    if (id.isEmpty()) return;
    QString err;
    if (TypographyManager::instance().removeImportedFont(id, &err)) {
        loadFromManager();
        if (onTypographyApplied) onTypographyApplied();
        if (onStatusMessage) onStatusMessage(tr("Removed imported font."));
    } else if (onStatusMessage) {
        onStatusMessage(err);
    }
}
