#pragma once

#include "ui/animations/MotionController.hpp"

#include <QAbstractAnimation>
#include <QColor>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QList>

#include <functional>

class QDialog;
class QWidget;

/// Physically-modeled damped harmonic oscillator parameters (stiffness/damping/mass).
struct AnimationSpringConfig {
    double stiffness = 360.0;
    double damping = 32.0;
    double mass = 1.0;
    double epsilon = 0.001;

    static AnimationSpringConfig forFeel(SpringFeel feel);
};

/**
 * @brief Reusable global Qt6 animation engine built on top of MotionController.
 *
 * Provides per-(target, propertyKey) lifecycle & interruption safety so starting
 * a new animation on an active property cleanly replaces the previous one without
 * leaks, dangling pointers, or conflicting frame updates.
 *
 * All durations, easing curves, reduced-motion behavior, and frame-timing telemetry
 * flow through MotionController and DesignTokens::motion profiles.
 */
class AnimationEngine final : public QObject {
    Q_OBJECT
public:
    using Scope = MotionController::Scope;
    using DoneCallback = std::function<void()>;

    using SpringConfig = AnimationSpringConfig;

    static AnimationEngine &instance();

    /// Stops and clears any active animation for (target, key).
    void cancel(QObject *target, const QString &key);
    /// Stops all active animations registered for target.
    void stopForTarget(QObject *target);
    /// Stops all animations managed by the engine.
    void stopAll();
    /// Number of currently running animations tracked by the engine.
    int activeCount() const;
    /// True if (target, key) currently has a running animation.
    bool isRunning(const QObject *target, const QString &key) const;

    /// A. Opacity animation. Attaches QGraphicsOpacityEffect only while active and
    ///    clears it when finishing/cancelling at opacity >= 0.999 to keep static widgets cheap.
    QAbstractAnimation *fade(QWidget *target, double from, double to,
                             Scope scope = Scope::MicroInteraction,
                             int baseMs = 0,
                             const QString &key = QStringLiteral("opacity"),
                             DoneCallback onDone = {});

    /// B. DPI-scaled position slide relative to target's current geometry.
    QAbstractAnimation *slide(QWidget *target, const QPoint &offsetLogicalPx, bool slideIn,
                              Scope scope = Scope::PageTransition,
                              int baseMs = 0,
                              const QString &key = QStringLiteral("slide"),
                              DoneCallback onDone = {});

    /// C. Layout-stable scalar animation (for hover/press/scale/elevation custom painting).
    QAbstractAnimation *animateScalar(QObject *target, const QString &key,
                                      double from, double to,
                                      Scope scope, int baseMs,
                                      std::function<void(double)> onStep,
                                      DoneCallback onDone = {});

    /// D. Zero-QSS color interpolation animation (for background/border/text/focus/status).
    QAbstractAnimation *animateColor(QObject *target, const QString &key,
                                     const QColor &from, const QColor &to,
                                     Scope scope, int baseMs,
                                     std::function<void(const QColor &)> onStep,
                                     DoneCallback onDone = {});

    /// E. Expand/collapse maximumHeight geometry animation with safe interruption.
    QAbstractAnimation *animateHeight(QWidget *target, int fromHeight, int toHeight,
                                      bool clearMaxOnFinish,
                                      Scope scope = Scope::Expandable,
                                      int baseMs = 0,
                                      const QString &key = QStringLiteral("height"),
                                      DoneCallback onDone = {});

    /// F. Parallel animation group owned and lifecycle-tracked under (owner, key).
    QAbstractAnimation *runParallel(QObject *owner, const QString &key,
                                    const QList<QAbstractAnimation *> &children,
                                    Scope scope = Scope::PageTransition,
                                    DoneCallback onDone = {});

    /// F. Sequential animation group owned and lifecycle-tracked under (owner, key).
    QAbstractAnimation *runSequential(QObject *owner, const QString &key,
                                      const QList<QAbstractAnimation *> &children,
                                      Scope scope = Scope::PageTransition,
                                      DoneCallback onDone = {});

    /// F. Capped staggered entrance for card lists / grids.
    void staggeredEntrance(const QList<QWidget *> &widgets,
                           Scope scope = Scope::CardEntrance,
                           const QPoint &offsetLogicalPx = QPoint(0, 8));

    /// F+. Wave-choreographed spring entrance (physics lift + optional soft opacity settle).
    void choreographedEntrance(const QList<QWidget *> &widgets,
                               Scope scope = Scope::CardEntrance,
                               const QPoint &offsetLogicalPx = QPoint(0, 14),
                               bool withFade = true);

    /// I. Velocity-preserving damped spring physics animation (zero idle CPU on settle).
    QAbstractAnimation *animateSpring(QObject *target, const QString &key,
                                      double from, double to,
                                      Scope scope,
                                      std::function<void(double)> onStep,
                                      DoneCallback onDone = {},
                                      double initialVelocity = 0.0,
                                      SpringConfig config = {});

    /// J. Smooth numeric roll-up counter animation for KPI / backup / stat labels.
    QAbstractAnimation *animateCounter(QObject *target, const QString &key,
                                       double from, double to,
                                       std::function<void(double)> onStep,
                                       int baseMs = 340,
                                       DoneCallback onDone = {});

    /// G/H. Standardized dialog open settle animation (no opacity surface flash).
    QAbstractAnimation *animateDialogOpen(QDialog *dialog);

    /// H. Standardized toast entrance / exit animation.
    QAbstractAnimation *animateToast(QWidget *toast, const QPoint &targetPos, bool show,
                                     DoneCallback onDone = {});

    /// Linearly blends two colors without allocations.
    static QColor lerpColor(const QColor &a, const QColor &b, double t);

private:
    explicit AnimationEngine(QObject *parent = nullptr);
    void registerAnimation(QObject *target, const QString &key, QAbstractAnimation *anim);
    void pruneEntries();
    static int defaultDurationFor(Scope scope);
    static QPoint scaleOffset(const QWidget *widget, const QPoint &logicalOffset);

    struct Entry {
        QPointer<QObject> target;
        QString key;
        QPointer<QAbstractAnimation> animation;
    };

    mutable QList<Entry> entries_;
};
