#include "ui/pages/MotionSettingsPage.hpp"

#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/VisualEffects.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QSlider>
#include <QVBoxLayout>

MotionSettingsPage::MotionSettingsPage(const Theme &theme, QWidget *parent)
    : QWidget(parent), theme_(theme)
{
    setObjectName(QStringLiteral("motionSettingsPage"));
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
        tr("Motion & Effects"),
        tr("Native Qt animation profiles, speed scaling, accessibility safeguards, and live motion telemetry."),
        host);
    header->setAppearance(theme_);
    layout->addWidget(header);

    auto *coreCard = panel("card", host);
    auto *coreLayout = new QVBoxLayout(coreCard);
    coreLayout->setContentsMargins(16, 14, 16, 14);
    coreLayout->setSpacing(10);
    coreLayout->addWidget(label(tr("Animation Engine"), "section", coreCard));

    enabled_ = new ToggleSwitch(true, coreCard);
    enabled_->setObjectName(QStringLiteral("motionEnabledToggle"));
    enabled_->setAccessibleName(tr("Enable animations"));
    coreLayout->addWidget(new SettingsRow(
        tr("Enable animations"),
        tr("Master switch for all native transitions, hover blends, ripples, and indicators."),
        enabled_, coreCard));

    quality_ = new QComboBox(coreCard);
    quality_->setObjectName(QStringLiteral("motionQualityCombo"));
    quality_->setAccessibleName(tr("Motion quality preset"));
    quality_->addItem(tr("Off"), static_cast<int>(MotionQuality::Off));
    quality_->addItem(tr("Reduced"), static_cast<int>(MotionQuality::Reduced));
    quality_->addItem(tr("Balanced"), static_cast<int>(MotionQuality::Balanced));
    quality_->addItem(tr("Ultra"), static_cast<int>(MotionQuality::Ultra));
    coreLayout->addWidget(new SettingsRow(
        tr("Quality preset"),
        tr("Balanced gives crisp feedback at low CPU cost. Reduced removes large slides."),
        quality_, coreCard));

    auto *speedWrap = new QWidget(coreCard);
    auto *speedRow = new QHBoxLayout(speedWrap);
    speedRow->setContentsMargins(0, 0, 0, 0);
    speedRow->setSpacing(10);
    speedSlider_ = new QSlider(Qt::Horizontal, speedWrap);
    speedSlider_->setObjectName(QStringLiteral("motionSpeedSlider"));
    speedSlider_->setRange(50, 200);
    speedSlider_->setSingleStep(10);
    speedSlider_->setFixedWidth(150);
    speedLabel_ = label(QStringLiteral("1.0×"), "smallStrong", speedWrap);
    speedLabel_->setFixedWidth(40);
    speedRow->addWidget(speedSlider_);
    speedRow->addWidget(speedLabel_);
    coreLayout->addWidget(new SettingsRow(
        tr("Animation speed"),
        tr("Scales transition speed from 0.5× (slower) to 2.0× (snappier)."),
        speedWrap, coreCard));

    respectOs_ = new ToggleSwitch(true, coreCard);
    respectOs_->setObjectName(QStringLiteral("motionRespectOsToggle"));
    coreLayout->addWidget(new SettingsRow(
        tr("Follow OS reduced-motion setting"),
        tr("Automatically switches to Reduced when Windows client-area animations are disabled."),
        respectOs_, coreCard));

    adaptive_ = new ToggleSwitch(true, coreCard);
    adaptive_->setObjectName(QStringLiteral("motionAdaptiveToggle"));
    coreLayout->addWidget(new SettingsRow(
        tr("Adaptive performance safeguard"),
        tr("Conservatively drops one motion tier during sustained frame stalls to keep UI responsive."),
        adaptive_, coreCard));

    osLabel_ = label({}, "caption", coreCard);
    statsLabel_ = label({}, "caption", coreCard);
    statsLabel_->setWordWrap(true);
    coreLayout->addWidget(osLabel_);
    coreLayout->addWidget(statsLabel_);
    layout->addWidget(coreCard);

    // Scope toggles
    auto *scopesCard = panel("card", host);
    auto *scopesLayout = new QVBoxLayout(scopesCard);
    scopesLayout->setContentsMargins(16, 14, 16, 14);
    scopesLayout->setSpacing(8);
    scopesLayout->addWidget(label(tr("Animation Scopes"), "section", scopesCard));

    const auto makeScope = [&](const QString &title, const QString &desc, ToggleSwitch *&slot) {
        slot = new ToggleSwitch(true, scopesCard);
        scopesLayout->addWidget(new SettingsRow(title, desc, slot, scopesCard));
    };
    makeScope(tr("Page transitions"), tr("Smooth cross-slides when switching primary workspaces."), pageTransitions_);
    makeScope(tr("Sidebar motion"), tr("Animated collapse/expand width and active selection pill."), sidebarMotion_);
    makeScope(tr("Micro-interactions"), tr("Button hover blends, click ripples, toggles, and expandable sections."), microInteractions_);
    makeScope(tr("Tab indicators"), tr("Sliding active underline across workspace section tabs."), tabIndicators_);
    makeScope(tr("Card entrances"), tr("Subtle bounded settle motion for content cards."), cardEntrances_);
    makeScope(tr("Charts & counters"), tr("Interpolated metric counters and resource graph scrolling."), chartsAndCounters_);
    makeScope(tr("Decorative effects"), tr("Status dot pulsing halos and loading skeleton shimmer."), decorativeEffects_);

    auto *btnRow = new QHBoxLayout;
    resetBtn_ = new ActionButton(tr("Restore Defaults"), QStringLiteral("refresh"));
    resetBtn_->setObjectName(QStringLiteral("motionResetButton"));
    btnRow->addWidget(resetBtn_);
    btnRow->addStretch();
    scopesLayout->addLayout(btnRow);
    layout->addWidget(scopesCard);

    // Live interactive preview
    auto *previewCard = panel("card", host);
    auto *previewLayout = new QVBoxLayout(previewCard);
    previewLayout->setContentsMargins(16, 14, 16, 14);
    previewLayout->setSpacing(10);
    previewLayout->addWidget(label(tr("Live Motion Preview"), "section", previewCard));

    auto *controlsRow = new QHBoxLayout;
    controlsRow->setSpacing(12);
    previewDot_ = new StatusDot(previewCard);
    previewDot_->setStatus(theme_.accent, true);
    previewBtn_ = new ActionButton(tr("Test Ripple & Press"), QStringLiteral("play"), true);
    previewToggle_ = new ToggleSwitch(true, previewCard);
    controlsRow->addWidget(previewDot_);
    controlsRow->addWidget(previewBtn_);
    controlsRow->addWidget(previewToggle_);
    controlsRow->addStretch();
    previewLayout->addLayout(controlsRow);

    previewExpand_ = new ExpandableSection(tr("Toggle expandable section animation"), false, previewCard);
    previewExpand_->bodyLayout()->addWidget(label(tr("Height animates smoothly and unlocks cleanly when complete."), "caption", previewExpand_));
    previewLayout->addWidget(previewExpand_);

    previewSkeleton_ = new SkeletonCard(72, previewCard);
    previewLayout->addWidget(previewSkeleton_);
    layout->addWidget(previewCard);

    // 25 VFX Catalog & Live Preview card
    auto *vfxCard = panel("card", host);
    auto *vfxLayout = new QVBoxLayout(vfxCard);
    vfxLayout->setContentsMargins(16, 14, 16, 14);
    vfxLayout->setSpacing(10);
    auto *vfxHeaderRow = new QHBoxLayout;
    vfxHeaderRow->addWidget(label(tr("Visual Effects Library (25 VFX)"), "section", vfxCard));
    vfxHeaderRow->addStretch();
    vfxCountLabel_ = label(tr("%1 effects registered").arg(VfxOverlay::allKinds().size()), "caption", vfxCard);
    vfxHeaderRow->addWidget(vfxCountLabel_);
    vfxLayout->addLayout(vfxHeaderRow);
    auto *vfxDesc = label(
        tr("All effects run on a single click-safe pooled overlay (zero idle CPU, capped at 8 simultaneous effects, respects Reduced Motion)."),
        "caption", vfxCard);
    vfxDesc->setWordWrap(true);
    vfxLayout->addWidget(vfxDesc);

    auto *vfxRow = new QHBoxLayout;
    vfxRow->setSpacing(10);
    vfxCombo_ = new QComboBox(vfxCard);
    vfxCombo_->setObjectName(QStringLiteral("vfxPresetCombo"));
    vfxCombo_->setAccessibleName(tr("Select visual effect to preview"));
    for (VfxKind kind : VfxOverlay::allKinds())
        vfxCombo_->addItem(vfxKindLabel(kind), static_cast<int>(kind));
    vfxPreviewBtn_ = new ActionButton(tr("Preview Effect"), QStringLiteral("play"), true);
    vfxPreviewBtn_->setObjectName(QStringLiteral("vfxPreviewButton"));
    vfxRow->addWidget(vfxCombo_, 1);
    vfxRow->addWidget(vfxPreviewBtn_);
    vfxLayout->addLayout(vfxRow);

    auto *vfxStage = panel("serverCard", vfxCard);
    vfxStage->setObjectName(QStringLiteral("vfxPreviewStage"));
    vfxStage->setFixedHeight(124);
    auto *stageLay = new QVBoxLayout(vfxStage);
    stageLay->setContentsMargins(12, 8, 12, 8);
    stageLay->addStretch();
    auto *stageHint = label(tr("Click Preview Effect to trigger the selected animation here."), "caption", vfxStage);
    stageHint->setAlignment(Qt::AlignBottom | Qt::AlignHCenter);
    stageLay->addWidget(stageHint);
    vfxPreviewOverlay_ = new VfxOverlay(vfxStage);
    vfxLayout->addWidget(vfxStage);
    layout->addWidget(vfxCard);

    layout->addStretch();

    setAppearance(theme_);
    loadFromController();
    refreshStats();

    auto onChange = [this] {
        if (!loading_) applyFromControls();
    };
    connect(vfxPreviewBtn_, &QPushButton::clicked, this, [this] {
        const auto kind = static_cast<VfxKind>(vfxCombo_->currentData().toInt());
        previewVfxForTesting(kind);
    });
    connect(enabled_, &QAbstractButton::toggled, this, onChange);
    connect(quality_, &QComboBox::currentIndexChanged, this, onChange);
    connect(speedSlider_, &QSlider::valueChanged, this, [this](int val) {
        speedLabel_->setText(QStringLiteral("%1×").arg(val / 100.0, 0, 'f', 1));
        if (!loading_) applyFromControls();
    });
    connect(respectOs_, &QAbstractButton::toggled, this, onChange);
    connect(adaptive_, &QAbstractButton::toggled, this, onChange);
    for (ToggleSwitch *sw : {pageTransitions_, sidebarMotion_, microInteractions_, tabIndicators_,
                             cardEntrances_, chartsAndCounters_, decorativeEffects_}) {
        connect(sw, &QAbstractButton::toggled, this, onChange);
    }
    connect(resetBtn_, &QPushButton::clicked, this, [this] {
        MotionController::instance().resetToDefaults(true);
        loadFromController();
        refreshStats();
        if (onMotionApplied) onMotionApplied();
        if (onStatusMessage) onStatusMessage(tr("Default motion settings restored."));
    });
}

void MotionSettingsPage::setAppearance(const Theme &theme)
{
    theme_ = theme;
    for (ToggleSwitch *sw : {enabled_, respectOs_, adaptive_, pageTransitions_, sidebarMotion_,
                             microInteractions_, tabIndicators_, cardEntrances_,
                             chartsAndCounters_, decorativeEffects_, previewToggle_}) {
        if (sw) sw->setAppearance(theme);
    }
    if (resetBtn_) resetBtn_->setAppearance(theme, true);
    if (previewBtn_) previewBtn_->setAppearance(theme, true);
    if (vfxPreviewBtn_) vfxPreviewBtn_->setAppearance(theme, true);
    if (previewExpand_) previewExpand_->setAppearance(theme);
    if (previewSkeleton_) previewSkeleton_->setAppearance(theme);
    if (previewDot_) previewDot_->setStatus(theme.accent, true);
}

void MotionSettingsPage::previewVfxForTesting(VfxKind kind)
{
    if (vfxCombo_) {
        const int idx = vfxCombo_->findData(static_cast<int>(kind));
        if (idx >= 0) vfxCombo_->setCurrentIndex(idx);
    }
    if (vfxPreviewOverlay_) {
        const QPoint center = vfxPreviewOverlay_->parentWidget()
            ? vfxPreviewOverlay_->parentWidget()->rect().center() : QPoint(120, 55);
        vfxPreviewOverlay_->trigger(kind, center, theme_.accent);
    }
    if (onPreviewVfx)
        onPreviewVfx(kind);
}

void MotionSettingsPage::loadFromController()
{
    loading_ = true;
    const auto &p = MotionController::instance().preferences();
    enabled_->setChecked(p.enabled);
    const int qi = quality_->findData(static_cast<int>(p.quality));
    quality_->setCurrentIndex(qi >= 0 ? qi : 2);
    const int pct = qBound(50, qRound(p.speedMultiplier * 100.0), 200);
    speedSlider_->setValue(pct);
    speedLabel_->setText(QStringLiteral("%1×").arg(pct / 100.0, 0, 'f', 1));
    respectOs_->setChecked(p.respectOsPreference);
    adaptive_->setChecked(p.adaptiveQuality);
    pageTransitions_->setChecked(p.pageTransitions);
    sidebarMotion_->setChecked(p.sidebarMotion);
    microInteractions_->setChecked(p.microInteractions);
    tabIndicators_->setChecked(p.tabIndicators);
    cardEntrances_->setChecked(p.cardEntrances);
    chartsAndCounters_->setChecked(p.chartsAndCounters);
    decorativeEffects_->setChecked(p.decorativeEffects);
    loading_ = false;
}

void MotionSettingsPage::applyFromControls()
{
    MotionPreferences p;
    p.enabled = enabled_->isChecked();
    p.quality = static_cast<MotionQuality>(quality_->currentData().toInt());
    p.speedMultiplier = speedSlider_->value() / 100.0;
    p.respectOsPreference = respectOs_->isChecked();
    p.adaptiveQuality = adaptive_->isChecked();
    p.pageTransitions = pageTransitions_->isChecked();
    p.sidebarMotion = sidebarMotion_->isChecked();
    p.microInteractions = microInteractions_->isChecked();
    p.tabIndicators = tabIndicators_->isChecked();
    p.cardEntrances = cardEntrances_->isChecked();
    p.chartsAndCounters = chartsAndCounters_->isChecked();
    p.decorativeEffects = decorativeEffects_->isChecked();
    MotionController::instance().setPreferences(p, true);
    const bool active = p.enabled && p.quality != MotionQuality::Off
        && MotionController::instance().effectiveQuality() != MotionQuality::Off;
    if (!active) {
        AnimationEngine::instance().stopForTarget(this);
        if (previewDot_) {
            AnimationEngine::instance().stopForTarget(previewDot_);
            previewDot_->setStatus(theme_.muted, false);
        }
        if (previewToggle_) {
            AnimationEngine::instance().stopForTarget(previewToggle_);
            previewToggle_->setAppearance(theme_);
        }
        if (previewSkeleton_) {
            previewSkeleton_->hide();
            previewSkeleton_->show();
        }
    } else {
        if (previewDot_) previewDot_->setStatus(theme_.accent, true);
        if (previewSkeleton_) {
            previewSkeleton_->hide();
            previewSkeleton_->show();
        }
        if (previewBtn_ && isVisible())
            AnimationEngine::instance().fade(previewBtn_, 0.72, 1.0, MotionController::Scope::MicroInteraction, 150, QStringLiteral("motionPreviewPulse"));
    }
    refreshStats();
    if (onMotionApplied) onMotionApplied();
}

void MotionSettingsPage::refreshStats()
{
    auto &mc = MotionController::instance();
    osLabel_->setText(mc.osPrefersReducedMotion()
        ? tr("OS preference: Reduced motion detected.")
        : tr("OS preference: Standard animations enabled."));
    const auto stats = mc.frameTimingStats();
    if (stats.sampleCount == 0) {
        statsLabel_->setText(tr("Transition frame stats: No transition samples captured yet. Adaptive safeguard: %1.")
            .arg(mc.isAdaptivelyReduced() ? tr("Active") : tr("Standby")));
    } else {
        statsLabel_->setText(tr("Transition frames (%1 samples): median %2 ms · P95 %3 ms · P99 %4 ms · max %5 ms · Adaptive: %6")
            .arg(stats.sampleCount)
            .arg(stats.medianMs, 0, 'f', 1)
            .arg(stats.p95Ms, 0, 'f', 1)
            .arg(stats.p99Ms, 0, 'f', 1)
            .arg(stats.maxMs, 0, 'f', 1)
            .arg(mc.isAdaptivelyReduced() ? tr("Reduced") : tr("Full")));
    }
}
