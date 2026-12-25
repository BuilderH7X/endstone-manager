#pragma once

#include <QAbstractAnimation>
#include <QEasingCurve>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

#include <deque>

class QDialog;
class QWidget;

enum class MotionQuality {
    Off = 0,
    Reduced = 1,
    Balanced = 2,
    Ultra = 3
};

enum class TransitionStyle {
    DepthParallax = 0,
    FluidCurtain = 1,
    SpatialSlide = 2
};

enum class SpringFeel {
    Crisp = 0,
    Fluid = 1,
    Playful = 2,
    Instant = 3
};

struct MotionPreferences {
    bool enabled = true;
    MotionQuality quality = MotionQuality::Balanced;
    double speedMultiplier = 1.0; // 0.5 .. 2.0
    bool respectOsPreference = true;
    bool adaptiveQuality = true;
    TransitionStyle transitionStyle = TransitionStyle::DepthParallax;
    SpringFeel springFeel = SpringFeel::Crisp;

    bool pageTransitions = true;
    bool sidebarMotion = true;
    bool microInteractions = true;
    bool tabIndicators = true;
    bool cardEntrances = true;
    bool chartsAndCounters = true;
    bool decorativeEffects = true;

    bool operator==(const MotionPreferences &other) const = default;

    static MotionPreferences defaults();
    static MotionPreferences load();
    void save() const;
};

struct FrameTimingStats {
    int sampleCount = 0;
    double medianMs = 0.0;
    double p95Ms = 0.0;
    double p99Ms = 0.0;
    double maxMs = 0.0;
};

class MotionController final : public QObject {
    Q_OBJECT
public:
    enum class Scope {
        PageTransition,
        Sidebar,
        MicroInteraction,
        TabIndicator,
        CardEntrance,
        ChartOrCounter,
        Expandable,
        Dialog,
        Toast,
        Decorative
    };

    static MotionController &instance();

    const MotionPreferences &preferences() const { return prefs_; }
    void setPreferences(const MotionPreferences &prefs, bool persist = true);
    void resetToDefaults(bool persist = true);

    void syncFromLegacyMode(int mode, bool persist = true);
    int legacyMode() const;

    bool osPrefersReducedMotion() const;
    MotionQuality effectiveQuality() const;
    bool isMotionEnabled(Scope scope = Scope::MicroInteraction) const;
    bool shouldAnimateWidget(const QWidget *widget, Scope scope = Scope::MicroInteraction) const;

    int effectiveDuration(int baseMs, Scope scope = Scope::MicroInteraction) const;
    QEasingCurve::Type effectiveEasing(Scope scope = Scope::MicroInteraction) const;

    void trackAnimation(QAbstractAnimation *animation);
    int activeAnimationCount() const;
    void stopAllActive();

    void reportFrameDurationMs(double ms);
    FrameTimingStats frameTimingStats() const;
    void resetFrameTimings();
    bool isAdaptivelyReduced() const { return adaptiveOffset_ > 0; }
    void clearAdaptiveReduction();

    void animateDialogOpen(QDialog *dialog);

signals:
    void preferencesChanged();
    void adaptiveQualityChanged(bool reduced);

private:
    explicit MotionController(QObject *parent = nullptr);
    void pruneTracked();

    MotionPreferences prefs_;
    mutable QVector<QPointer<QAbstractAnimation>> tracked_;
    std::deque<double> frameSamples_;
    int adaptiveOffset_ = 0;
    int consecutiveSlowFrames_ = 0;
};
