#include "ui/animations/MotionController.hpp"

#include "ui/themes/DesignTokens.hpp"

#include <QDialog>
#include <QPropertyAnimation>
#include <QRect>
#include <QSettings>
#include <QWidget>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
constexpr std::size_t kMaxFrameSamples = 240;
constexpr double kSlowFrameThresholdMs = 34.0;
constexpr int kSlowFramesToAdapt = 18;
} // namespace

MotionPreferences MotionPreferences::defaults()
{
    return MotionPreferences{};
}

MotionPreferences MotionPreferences::load()
{
    MotionPreferences p = defaults();
    QSettings s;
    const bool hasMotionGroup = s.contains(QStringLiteral("motion/quality")) || s.contains(QStringLiteral("motion/enabled"));
    s.beginGroup(QStringLiteral("motion"));
    p.enabled = s.value(QStringLiteral("enabled"), p.enabled).toBool();
    const int q = std::clamp(s.value(QStringLiteral("quality"), static_cast<int>(p.quality)).toInt(), 0, 3);
    p.quality = static_cast<MotionQuality>(q);
    p.speedMultiplier = std::clamp(s.value(QStringLiteral("speedMultiplier"), p.speedMultiplier).toDouble(), 0.5, 2.0);
    p.respectOsPreference = s.value(QStringLiteral("respectOsPreference"), p.respectOsPreference).toBool();
    p.adaptiveQuality = s.value(QStringLiteral("adaptiveQuality"), p.adaptiveQuality).toBool();
    const int ts = std::clamp(s.value(QStringLiteral("transitionStyle"), static_cast<int>(p.transitionStyle)).toInt(), 0, 2);
    p.transitionStyle = static_cast<TransitionStyle>(ts);
    const int sf = std::clamp(s.value(QStringLiteral("springFeel"), static_cast<int>(p.springFeel)).toInt(), 0, 3);
    p.springFeel = static_cast<SpringFeel>(sf);
    p.pageTransitions = s.value(QStringLiteral("pageTransitions"), p.pageTransitions).toBool();
    p.sidebarMotion = s.value(QStringLiteral("sidebarMotion"), p.sidebarMotion).toBool();
    p.microInteractions = s.value(QStringLiteral("microInteractions"), p.microInteractions).toBool();
    p.tabIndicators = s.value(QStringLiteral("tabIndicators"), p.tabIndicators).toBool();
    p.cardEntrances = s.value(QStringLiteral("cardEntrances"), p.cardEntrances).toBool();
    p.chartsAndCounters = s.value(QStringLiteral("chartsAndCounters"), p.chartsAndCounters).toBool();
    p.decorativeEffects = s.value(QStringLiteral("decorativeEffects"), p.decorativeEffects).toBool();
    s.endGroup();

    if (!hasMotionGroup && s.contains(QStringLiteral("appearance/motion"))) {
        const int legacy = s.value(QStringLiteral("appearance/motion"), 2).toInt();
        if (legacy <= 0) {
            p.enabled = false;
            p.quality = MotionQuality::Off;
        } else if (legacy == 1) {
            p.enabled = true;
            p.quality = MotionQuality::Reduced;
        } else {
            p.enabled = true;
            p.quality = MotionQuality::Balanced;
        }
    }
    return p;
}

void MotionPreferences::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("motion"));
    s.setValue(QStringLiteral("enabled"), enabled);
    s.setValue(QStringLiteral("quality"), static_cast<int>(quality));
    s.setValue(QStringLiteral("speedMultiplier"), std::clamp(speedMultiplier, 0.5, 2.0));
    s.setValue(QStringLiteral("respectOsPreference"), respectOsPreference);
    s.setValue(QStringLiteral("adaptiveQuality"), adaptiveQuality);
    s.setValue(QStringLiteral("transitionStyle"), static_cast<int>(transitionStyle));
    s.setValue(QStringLiteral("springFeel"), static_cast<int>(springFeel));
    s.setValue(QStringLiteral("pageTransitions"), pageTransitions);
    s.setValue(QStringLiteral("sidebarMotion"), sidebarMotion);
    s.setValue(QStringLiteral("microInteractions"), microInteractions);
    s.setValue(QStringLiteral("tabIndicators"), tabIndicators);
    s.setValue(QStringLiteral("cardEntrances"), cardEntrances);
    s.setValue(QStringLiteral("chartsAndCounters"), chartsAndCounters);
    s.setValue(QStringLiteral("decorativeEffects"), decorativeEffects);
    s.endGroup();

    const int legacy = (!enabled || quality == MotionQuality::Off) ? 0
        : (quality == MotionQuality::Reduced ? 1 : 2);
    s.setValue(QStringLiteral("appearance/motion"), legacy);
}

MotionController &MotionController::instance()
{
    static MotionController controller;
    return controller;
}

MotionController::MotionController(QObject *parent)
    : QObject(parent), prefs_(MotionPreferences::load())
{
}

void MotionController::setPreferences(const MotionPreferences &prefs, bool persist)
{
    MotionPreferences clean = prefs;
    clean.speedMultiplier = std::clamp(clean.speedMultiplier, 0.5, 2.0);
    prefs_ = clean;
    adaptiveOffset_ = 0;
    consecutiveSlowFrames_ = 0;
    if (persist)
        prefs_.save();
    if (!prefs_.enabled || prefs_.quality == MotionQuality::Off)
        stopAllActive();
    emit preferencesChanged();
}

void MotionController::resetToDefaults(bool persist)
{
    setPreferences(MotionPreferences::defaults(), persist);
}

void MotionController::syncFromLegacyMode(int mode, bool persist)
{
    MotionPreferences next = prefs_;
    if (mode <= 0) {
        next.enabled = false;
        next.quality = MotionQuality::Off;
    } else if (mode == 1) {
        next.enabled = true;
        next.quality = MotionQuality::Reduced;
    } else {
        next.enabled = true;
        if (next.quality == MotionQuality::Off || next.quality == MotionQuality::Reduced)
            next.quality = MotionQuality::Balanced;
    }
    setPreferences(next, persist);
}

int MotionController::legacyMode() const
{
    if (!prefs_.enabled || prefs_.quality == MotionQuality::Off)
        return 0;
    if (prefs_.quality == MotionQuality::Reduced)
        return 1;
    return 2;
}

bool MotionController::osPrefersReducedMotion() const
{
#ifdef Q_OS_WIN
    BOOL clientAreaAnim = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAreaAnim, 0))
        return clientAreaAnim == FALSE;
#endif
    return false;
}

MotionQuality MotionController::effectiveQuality() const
{
    if (!prefs_.enabled || prefs_.quality == MotionQuality::Off)
        return MotionQuality::Off;
    if (prefs_.respectOsPreference && osPrefersReducedMotion())
        return MotionQuality::Reduced;
    int q = static_cast<int>(prefs_.quality);
    if (prefs_.adaptiveQuality && adaptiveOffset_ > 0)
        q = std::max(static_cast<int>(MotionQuality::Reduced), q - adaptiveOffset_);
    return static_cast<MotionQuality>(q);
}

bool MotionController::isMotionEnabled(Scope scope) const
{
    const MotionQuality q = effectiveQuality();
    if (q == MotionQuality::Off)
        return false;
    switch (scope) {
    case Scope::PageTransition:
        return prefs_.pageTransitions;
    case Scope::Sidebar:
        return prefs_.sidebarMotion && q != MotionQuality::Reduced;
    case Scope::MicroInteraction:
        return prefs_.microInteractions;
    case Scope::TabIndicator:
        return prefs_.tabIndicators;
    case Scope::CardEntrance:
        return prefs_.cardEntrances && q != MotionQuality::Reduced;
    case Scope::ChartOrCounter:
        return prefs_.chartsAndCounters && q != MotionQuality::Reduced;
    case Scope::Expandable:
        return prefs_.microInteractions && q != MotionQuality::Reduced;
    case Scope::Dialog:
        return prefs_.pageTransitions && q != MotionQuality::Reduced;
    case Scope::Toast:
        return prefs_.microInteractions;
    case Scope::Decorative:
        return prefs_.decorativeEffects && q >= MotionQuality::Balanced;
    }
    return true;
}

bool MotionController::shouldAnimateWidget(const QWidget *widget, Scope scope) const
{
    if (!widget || !isMotionEnabled(scope))
        return false;
    if (!widget->isVisible())
        return false;
    const QWidget *win = widget->window();
    if (win && win->isMinimized())
        return false;
    return true;
}

int MotionController::effectiveDuration(int baseMs, Scope scope) const
{
    if (baseMs <= 0 || !isMotionEnabled(scope))
        return 0;
    const MotionQuality q = effectiveQuality();
    double factor = 1.0 / std::clamp(prefs_.speedMultiplier, 0.5, 2.0);
    if (q == MotionQuality::Reduced)
        factor *= 0.55;
    else if (q == MotionQuality::Ultra)
        factor *= 1.12;
    return std::max(16, static_cast<int>(std::round(baseMs * factor)));
}

QEasingCurve::Type MotionController::effectiveEasing(Scope scope) const
{
    const MotionQuality q = effectiveQuality();
    if (q == MotionQuality::Reduced)
        return QEasingCurve::OutQuad;
    if (scope == Scope::Dialog || scope == Scope::PageTransition || scope == Scope::CardEntrance)
        return q == MotionQuality::Ultra ? design::motion::emphasisEase : design::motion::standardEase;
    return design::motion::standardEase;
}

void MotionController::pruneTracked()
{
    tracked_.erase(std::remove_if(tracked_.begin(), tracked_.end(), [](const QPointer<QAbstractAnimation> &p) {
        return p.isNull() || p->state() != QAbstractAnimation::Running;
    }), tracked_.end());
}

void MotionController::trackAnimation(QAbstractAnimation *animation)
{
    if (!animation)
        return;
    pruneTracked();
    for (const auto &existing : tracked_) {
        if (existing.data() == animation)
            return;
    }
    tracked_.push_back(animation);
}

int MotionController::activeAnimationCount() const
{
    const_cast<MotionController *>(this)->pruneTracked();
    return static_cast<int>(tracked_.size());
}

void MotionController::stopAllActive()
{
    for (const auto &p : tracked_) {
        if (p)
            p->stop();
    }
    tracked_.clear();
}

void MotionController::reportFrameDurationMs(double ms)
{
    if (ms < 0.0 || !std::isfinite(ms))
        return;
    if (frameSamples_.size() >= kMaxFrameSamples)
        frameSamples_.pop_front();
    frameSamples_.push_back(ms);

    if (!prefs_.adaptiveQuality || !prefs_.enabled || prefs_.quality <= MotionQuality::Reduced)
        return;
    if (ms >= kSlowFrameThresholdMs) {
        ++consecutiveSlowFrames_;
        if (consecutiveSlowFrames_ >= kSlowFramesToAdapt && adaptiveOffset_ < 1) {
            adaptiveOffset_ = 1;
            emit adaptiveQualityChanged(true);
        }
    } else {
        consecutiveSlowFrames_ = std::max(0, consecutiveSlowFrames_ - 1);
    }
}

FrameTimingStats MotionController::frameTimingStats() const
{
    FrameTimingStats stats;
    if (frameSamples_.empty())
        return stats;
    QVector<double> sorted;
    sorted.reserve(static_cast<int>(frameSamples_.size()));
    for (double v : frameSamples_)
        sorted.push_back(v);
    std::sort(sorted.begin(), sorted.end());
    stats.sampleCount = static_cast<int>(sorted.size());
    const auto percentile = [&](double p) {
        const auto maxIdx = static_cast<std::size_t>(sorted.size() - 1);
        const std::size_t idx = std::min(maxIdx,
            static_cast<std::size_t>(std::floor(p * static_cast<double>(maxIdx))));
        return sorted[static_cast<qsizetype>(idx)];
    };
    stats.medianMs = percentile(0.50);
    stats.p95Ms = percentile(0.95);
    stats.p99Ms = percentile(0.99);
    stats.maxMs = sorted.back();
    return stats;
}

void MotionController::resetFrameTimings()
{
    frameSamples_.clear();
    consecutiveSlowFrames_ = 0;
}

void MotionController::clearAdaptiveReduction()
{
    if (adaptiveOffset_ == 0)
        return;
    adaptiveOffset_ = 0;
    consecutiveSlowFrames_ = 0;
    emit adaptiveQualityChanged(false);
}

void MotionController::animateDialogOpen(QDialog *dialog)
{
    if (!dialog || !isMotionEnabled(Scope::Dialog))
        return;
    const int duration = effectiveDuration(design::motion::dialogOpenMs, Scope::Dialog);
    if (duration <= 0)
        return;
    // Animate vertical settle only — avoids allocating a QGraphicsOpacityEffect surface.
    const QRect target = dialog->geometry();
    if (!target.isValid())
        return;
    auto *anim = new QPropertyAnimation(dialog, "geometry", dialog);
    anim->setDuration(duration);
    anim->setEasingCurve(effectiveEasing(Scope::Dialog));
    anim->setStartValue(target.translated(0, 12));
    anim->setEndValue(target);
    trackAnimation(anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}
