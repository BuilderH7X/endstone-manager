#include "ui/animations/AnimationEngine.hpp"

#include "ui/themes/DesignTokens.hpp"

#include <QDialog>
#include <QElapsedTimer>
#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QLayout>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QRect>
#include <QSequentialAnimationGroup>
#include <QVariantAnimation>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace {

class HideCancellationFilter final : public QObject {
public:
    HideCancellationFilter(QWidget *target, QAbstractAnimation *anim)
        : QObject(anim), target_(target), anim_(anim)
    {
        if (target_)
            target_->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == target_ && event->type() == QEvent::Hide && anim_
            && anim_->state() == QAbstractAnimation::Running) {
            anim_->stop();
            if (target_ && qobject_cast<QGraphicsOpacityEffect *>(target_->graphicsEffect())) {
                if (auto *prop = qobject_cast<QPropertyAnimation *>(anim_.data());
                    prop && prop->propertyName() == QByteArrayLiteral("opacity")) {
                    target_->setGraphicsEffect(nullptr);
                }
            }
        }
        return false;
    }

private:
    QPointer<QWidget> target_;
    QPointer<QAbstractAnimation> anim_;
};

void attachFrameReporter(QVariantAnimation *anim)
{
    auto timer = std::make_shared<QElapsedTimer>();
    QObject::connect(anim, &QVariantAnimation::valueChanged, anim, [timer] {
        if (timer->isValid())
            MotionController::instance().reportFrameDurationMs(static_cast<double>(timer->nsecsElapsed()) / 1'000'000.0);
        timer->start();
    });
}

} // namespace

AnimationEngine &AnimationEngine::instance()
{
    static AnimationEngine engine;
    return engine;
}

AnimationEngine::AnimationEngine(QObject *parent)
    : QObject(parent)
{
}

int AnimationEngine::defaultDurationFor(Scope scope)
{
    switch (scope) {
    case Scope::PageTransition: return design::motion::pageTransitionMs;
    case Scope::Sidebar: return design::motion::sidebarWidthMs;
    case Scope::MicroInteraction: return design::motion::hoverMs;
    case Scope::TabIndicator: return design::motion::tabIndicatorMs;
    case Scope::CardEntrance: return design::motion::cardEntranceMs;
    case Scope::ChartOrCounter: return design::motion::counterMs;
    case Scope::Expandable: return design::motion::expandableMs;
    case Scope::Dialog: return design::motion::dialogOpenMs;
    case Scope::Toast: return design::motion::toastMs;
    case Scope::Decorative: return design::motion::skeletonPulseMs;
    }
    return design::motion::hoverMs;
}

QPoint AnimationEngine::scaleOffset(const QWidget *widget, const QPoint &logicalOffset)
{
    if (!widget)
        return logicalOffset;
    const qreal dpr = std::clamp(widget->devicePixelRatioF(), 1.0, 4.0);
    // Logical pixel geometry in Qt already scales by DPR, so keep logical offsets bounded
    // and round deterministically; extreme high-DPI stays crisp without overshooting.
    Q_UNUSED(dpr);
    return logicalOffset;
}

QColor AnimationEngine::lerpColor(const QColor &a, const QColor &b, double t)
{
    const double c = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(
        static_cast<float>(a.redF() + (b.redF() - a.redF()) * c),
        static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * c),
        static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * c),
        static_cast<float>(a.alphaF() + (b.alphaF() - a.alphaF()) * c));
}

void AnimationEngine::pruneEntries()
{
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [](const Entry &e) {
        return e.target.isNull() || e.animation.isNull() || e.animation->state() != QAbstractAnimation::Running;
    }), entries_.end());
}

void AnimationEngine::registerAnimation(QObject *target, const QString &key, QAbstractAnimation *anim)
{
    if (!target || !anim)
        return;
    cancel(target, key);
    pruneEntries();
    entries_.push_back({QPointer<QObject>(target), key, QPointer<QAbstractAnimation>(anim)});
    MotionController::instance().trackAnimation(anim);
    QObject::connect(anim, &QObject::destroyed, this, [this] { pruneEntries(); });
    QObject::connect(anim, &QAbstractAnimation::stateChanged, this,
                     [this](QAbstractAnimation::State next, QAbstractAnimation::State) {
                         if (next == QAbstractAnimation::Stopped)
                             pruneEntries();
                     });
}

void AnimationEngine::cancel(QObject *target, const QString &key)
{
    QList<QPointer<QAbstractAnimation>> toStop;
    for (qsizetype i = entries_.size() - 1; i >= 0; --i) {
        if (entries_[i].target.data() == target && entries_[i].key == key) {
            toStop.push_back(entries_[i].animation);
            entries_.removeAt(i);
        }
    }
    for (const auto &anim : toStop) {
        if (anim) {
            anim->stop();
            anim->deleteLater();
        }
    }
    if (key == QLatin1String("entrance") || key == QLatin1String("entranceFade")
        || key == QLatin1String("fade") || key == QLatin1String("notifCenterClose")
        || key == QLatin1String("alertCardIn")) {
        if (auto *w = qobject_cast<QWidget *>(target)) {
            if (key == QLatin1String("entrance")) {
                const QVariant saved = w->property("emSlideTargetGeo");
                if (saved.isValid() && saved.toRect().isValid()) {
                    w->setGeometry(saved.toRect());
                    w->setProperty("emSlideTargetGeo", QVariant());
                }
            } else if (qobject_cast<QGraphicsOpacityEffect *>(w->graphicsEffect())) {
                w->setGraphicsEffect(nullptr);
            }
        }
    }
}

void AnimationEngine::stopForTarget(QObject *target)
{
    QList<QPointer<QAbstractAnimation>> toStop;
    for (qsizetype i = entries_.size() - 1; i >= 0; --i) {
        if (entries_[i].target.data() == target) {
            toStop.push_back(entries_[i].animation);
            entries_.removeAt(i);
        }
    }
    for (const auto &anim : toStop) {
        if (anim) {
            anim->stop();
            anim->deleteLater();
        }
    }
    if (auto *w = qobject_cast<QWidget *>(target)) {
        if (qobject_cast<QGraphicsOpacityEffect *>(w->graphicsEffect()))
            w->setGraphicsEffect(nullptr);
    }
}

void AnimationEngine::stopAll()
{
    const auto snapshot = entries_;
    entries_.clear();
    for (const auto &entry : snapshot) {
        if (auto *anim = entry.animation.data()) {
            anim->stop();
            anim->deleteLater();
        }
        if (auto *w = qobject_cast<QWidget *>(entry.target.data())) {
            if (qobject_cast<QGraphicsOpacityEffect *>(w->graphicsEffect()))
                w->setGraphicsEffect(nullptr);
        }
    }
}

int AnimationEngine::activeCount() const
{
    const_cast<AnimationEngine *>(this)->pruneEntries();
    return static_cast<int>(entries_.size());
}

bool AnimationEngine::isRunning(const QObject *target, const QString &key) const
{
    const_cast<AnimationEngine *>(this)->pruneEntries();
    for (const auto &e : entries_) {
        if (e.target.data() == target && e.key == key && e.animation && e.animation->state() == QAbstractAnimation::Running)
            return true;
    }
    return false;
}

QAbstractAnimation *AnimationEngine::fade(QWidget *target, double from, double to,
                                          Scope scope, int baseMs, const QString &key,
                                          DoneCallback onDone)
{
    if (!target)
        return nullptr;
    cancel(target, key);
    auto &motion = MotionController::instance();
    const int duration = motion.effectiveDuration(baseMs > 0 ? baseMs : defaultDurationFor(scope), scope);
    if (duration <= 0 || !motion.shouldAnimateWidget(target, scope)) {
        if (to >= 0.999) {
            if (qobject_cast<QGraphicsOpacityEffect *>(target->graphicsEffect()))
                target->setGraphicsEffect(nullptr);
        } else {
            auto *effect = qobject_cast<QGraphicsOpacityEffect *>(target->graphicsEffect());
            if (!effect) {
                effect = new QGraphicsOpacityEffect(target);
                target->setGraphicsEffect(effect);
            }
            effect->setOpacity(std::clamp(to, 0.0, 1.0));
        }
        if (onDone)
            onDone();
        return nullptr;
    }

    auto *effect = qobject_cast<QGraphicsOpacityEffect *>(target->graphicsEffect());
    if (!effect) {
        effect = new QGraphicsOpacityEffect(target);
        target->setGraphicsEffect(effect);
    }
    effect->setOpacity(std::clamp(from, 0.0, 1.0));

    auto *anim = new QPropertyAnimation(effect, "opacity", target);
    anim->setDuration(duration);
    anim->setEasingCurve(scope == Scope::CardEntrance
        ? design::motion::leviEase() : QEasingCurve(motion.effectiveEasing(scope)));
    anim->setStartValue(std::clamp(from, 0.0, 1.0));
    anim->setEndValue(std::clamp(to, 0.0, 1.0));
    attachFrameReporter(anim);
    new HideCancellationFilter(target, anim);

    QPointer<QWidget> guarded(target);
    QObject::connect(anim, &QAbstractAnimation::finished, anim, [guarded, to, onDone = std::move(onDone)]() mutable {
        if (guarded && to >= 0.999 && qobject_cast<QGraphicsOpacityEffect *>(guarded->graphicsEffect()))
            guarded->setGraphicsEffect(nullptr);
        if (onDone)
            onDone();
    });
    registerAnimation(target, key, anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
    return anim;
}

QAbstractAnimation *AnimationEngine::slide(QWidget *target, const QPoint &offsetLogicalPx, bool slideIn,
                                           Scope scope, int baseMs, const QString &key,
                                           DoneCallback onDone)
{
    if (!target)
        return nullptr;
    cancel(target, key);
    if (auto *pw = target->parentWidget(); pw && pw->layout())
        pw->layout()->activate();
    const QRect targetGeo = target->geometry();
    auto &motion = MotionController::instance();
    const int duration = motion.effectiveDuration(baseMs > 0 ? baseMs : defaultDurationFor(scope), scope);
    if (!targetGeo.isValid() || duration <= 0 || !motion.shouldAnimateWidget(target, scope)) {
        if (onDone)
            onDone();
        return nullptr;
    }
    if (key == QLatin1String("entrance"))
        target->setProperty("emSlideTargetGeo", targetGeo);
    const QPoint scaled = scaleOffset(target, offsetLogicalPx);
    const QRect startGeo = slideIn ? targetGeo.translated(scaled) : targetGeo;
    const QRect endGeo = slideIn ? targetGeo : targetGeo.translated(scaled);

    auto *anim = new QPropertyAnimation(target, "geometry", target);
    anim->setDuration(duration);
    anim->setEasingCurve(slideIn
        ? (scope == Scope::CardEntrance ? design::motion::leviEase() : QEasingCurve(motion.effectiveEasing(scope)))
        : QEasingCurve(design::motion::exitEase));
    anim->setStartValue(startGeo);
    anim->setEndValue(endGeo);
    attachFrameReporter(anim);
    new HideCancellationFilter(target, anim);

    QPointer<QWidget> guarded(target);
    QObject::connect(anim, &QAbstractAnimation::finished, anim, [guarded, key, endGeo, onDone = std::move(onDone)]() mutable {
        if (guarded) {
            guarded->setGeometry(endGeo);
            if (key == QLatin1String("entrance"))
                guarded->setProperty("emSlideTargetGeo", QVariant());
        }
        if (onDone)
            onDone();
    });
    registerAnimation(target, key, anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
    return anim;
}

QAbstractAnimation *AnimationEngine::animateScalar(QObject *target, const QString &key,
                                                   double from, double to,
                                                   Scope scope, int baseMs,
                                                   std::function<void(double)> onStep,
                                                   DoneCallback onDone)
{
    if (!target)
        return nullptr;
    cancel(target, key);
    auto &motion = MotionController::instance();
    const auto *widget = qobject_cast<const QWidget *>(target);
    const int duration = motion.effectiveDuration(baseMs > 0 ? baseMs : defaultDurationFor(scope), scope);
    const bool allowed = widget ? motion.shouldAnimateWidget(widget, scope) : motion.isMotionEnabled(scope);
    if (duration <= 0 || !allowed) {
        if (onStep)
            onStep(to);
        if (onDone)
            onDone();
        return nullptr;
    }

    auto *anim = new QVariantAnimation(target);
    anim->setDuration(duration);
    anim->setEasingCurve(scope == Scope::CardEntrance
        ? design::motion::leviEase() : QEasingCurve(motion.effectiveEasing(scope)));
    anim->setStartValue(from);
    anim->setEndValue(to);
    attachFrameReporter(anim);
    if (auto *w = qobject_cast<QWidget *>(target))
        new HideCancellationFilter(w, anim);

    QPointer<QObject> guarded(target);
    QObject::connect(anim, &QVariantAnimation::valueChanged, anim, [guarded, onStep](const QVariant &v) {
        if (guarded && onStep)
            onStep(v.toDouble());
    });
    QObject::connect(anim, &QAbstractAnimation::finished, anim, [guarded, to, onStep, onDone = std::move(onDone)]() mutable {
        if (guarded && onStep)
            onStep(to);
        if (onDone)
            onDone();
    });
    registerAnimation(target, key, anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
    return anim;
}

QAbstractAnimation *AnimationEngine::animateColor(QObject *target, const QString &key,
                                                  const QColor &from, const QColor &to,
                                                  Scope scope, int baseMs,
                                                  std::function<void(const QColor &)> onStep,
                                                  DoneCallback onDone)
{
    if (!target)
        return nullptr;
    cancel(target, key);
    auto &motion = MotionController::instance();
    const auto *widget = qobject_cast<const QWidget *>(target);
    const int duration = motion.effectiveDuration(baseMs > 0 ? baseMs : defaultDurationFor(scope), scope);
    const bool allowed = widget ? motion.shouldAnimateWidget(widget, scope) : motion.isMotionEnabled(scope);
    if (duration <= 0 || !allowed) {
        if (onStep)
            onStep(to);
        if (onDone)
            onDone();
        return nullptr;
    }

    auto *anim = new QVariantAnimation(target);
    anim->setDuration(duration);
    anim->setEasingCurve(scope == Scope::CardEntrance
        ? design::motion::leviEase() : QEasingCurve(motion.effectiveEasing(scope)));
    anim->setStartValue(0.0);
    anim->setEndValue(1.0);
    attachFrameReporter(anim);
    if (auto *w = qobject_cast<QWidget *>(target))
        new HideCancellationFilter(w, anim);

    QPointer<QObject> guarded(target);
    QObject::connect(anim, &QVariantAnimation::valueChanged, anim, [guarded, from, to, onStep](const QVariant &v) {
        if (guarded && onStep)
            onStep(lerpColor(from, to, v.toDouble()));
    });
    QObject::connect(anim, &QAbstractAnimation::finished, anim, [guarded, to, onStep, onDone = std::move(onDone)]() mutable {
        if (guarded && onStep)
            onStep(to);
        if (onDone)
            onDone();
    });
    registerAnimation(target, key, anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
    return anim;
}

QAbstractAnimation *AnimationEngine::animateHeight(QWidget *target, int fromHeight, int toHeight,
                                                   bool clearMaxOnFinish, Scope scope,
                                                   int baseMs, const QString &key,
                                                   DoneCallback onDone)
{
    if (!target)
        return nullptr;
    cancel(target, key);
    auto &motion = MotionController::instance();
    const int duration = motion.effectiveDuration(baseMs > 0 ? baseMs : defaultDurationFor(scope), scope);
    if (duration <= 0 || !motion.shouldAnimateWidget(target, scope)) {
        if (toHeight <= 0) {
            target->hide();
            if (clearMaxOnFinish)
                target->setMaximumHeight(QWIDGETSIZE_MAX);
        } else {
            target->setMaximumHeight(clearMaxOnFinish ? QWIDGETSIZE_MAX : toHeight);
            target->show();
        }
        if (onDone)
            onDone();
        return nullptr;
    }

    if (toHeight > 0 && !target->isVisible()) {
        target->setMaximumHeight(qMax(0, fromHeight));
        target->show();
    }

    auto *anim = new QPropertyAnimation(target, "maximumHeight", target);
    anim->setDuration(duration);
    anim->setEasingCurve(scope == Scope::CardEntrance
        ? design::motion::leviEase() : QEasingCurve(motion.effectiveEasing(scope)));
    anim->setStartValue(qMax(0, fromHeight));
    anim->setEndValue(qMax(0, toHeight));
    attachFrameReporter(anim);

    QPointer<QWidget> guarded(target);
    QObject::connect(anim, &QAbstractAnimation::finished, anim, [guarded, toHeight, clearMaxOnFinish, onDone = std::move(onDone)]() mutable {
        if (guarded) {
            if (toHeight <= 0)
                guarded->hide();
            guarded->setMaximumHeight(clearMaxOnFinish ? QWIDGETSIZE_MAX : qMax(0, toHeight));
        }
        if (onDone)
            onDone();
    });
    registerAnimation(target, key, anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
    return anim;
}

QAbstractAnimation *AnimationEngine::runParallel(QObject *owner, const QString &key,
                                                 const QList<QAbstractAnimation *> &children,
                                                 Scope scope, DoneCallback onDone)
{
    if (!owner || children.isEmpty())
        return nullptr;
    cancel(owner, key);
    auto &motion = MotionController::instance();
    if (!motion.isMotionEnabled(scope)) {
        for (auto *child : children) {
            if (child) {
                child->setCurrentTime(child->duration());
                child->deleteLater();
            }
        }
        if (onDone)
            onDone();
        return nullptr;
    }
    auto *group = new QParallelAnimationGroup(owner);
    for (auto *child : children) {
        if (child)
            group->addAnimation(child);
    }
    if (onDone)
        QObject::connect(group, &QAbstractAnimation::finished, group, [onDone = std::move(onDone)]() mutable { onDone(); });
    registerAnimation(owner, key, group);
    group->start(QAbstractAnimation::DeleteWhenStopped);
    return group;
}

QAbstractAnimation *AnimationEngine::runSequential(QObject *owner, const QString &key,
                                                   const QList<QAbstractAnimation *> &children,
                                                   Scope scope, DoneCallback onDone)
{
    if (!owner || children.isEmpty())
        return nullptr;
    cancel(owner, key);
    auto &motion = MotionController::instance();
    if (!motion.isMotionEnabled(scope)) {
        for (auto *child : children) {
            if (child) {
                child->setCurrentTime(child->duration());
                child->deleteLater();
            }
        }
        if (onDone)
            onDone();
        return nullptr;
    }
    auto *group = new QSequentialAnimationGroup(owner);
    for (auto *child : children) {
        if (child)
            group->addAnimation(child);
    }
    if (onDone)
        QObject::connect(group, &QAbstractAnimation::finished, group, [onDone = std::move(onDone)]() mutable { onDone(); });
    registerAnimation(owner, key, group);
    group->start(QAbstractAnimation::DeleteWhenStopped);
    return group;
}

void AnimationEngine::staggeredEntrance(const QList<QWidget *> &widgets, Scope scope, const QPoint &offsetLogicalPx)
{
    auto &motion = MotionController::instance();
    if (!motion.isMotionEnabled(scope))
        return;
    const int limit = qMin(widgets.size(), static_cast<qsizetype>(design::motion::maxCardEntranceStaggerItems));
    for (int i = 0; i < limit; ++i) {
        auto *w = widgets[i];
        if (!w || !motion.shouldAnimateWidget(w, scope))
            continue;
        const int base = design::motion::cardEntranceMs + i * design::motion::cardEntranceStaggerMs;
        slide(w, offsetLogicalPx, true, scope, base, QStringLiteral("entrance"));
    }
}

AnimationSpringConfig AnimationSpringConfig::forFeel(SpringFeel feel)
{
    switch (feel) {
    case SpringFeel::Crisp:   return {420.0, 36.0, 1.0, 0.001};
    case SpringFeel::Fluid:   return {260.0, 26.0, 1.0, 0.001};
    case SpringFeel::Playful: return {340.0, 20.0, 1.0, 0.001};
    case SpringFeel::Instant: return {1800.0, 90.0, 1.0, 0.002};
    }
    return {420.0, 36.0, 1.0, 0.001};
}

namespace {

/// Self-stopping damped spring animation driven by Qt's frame clock using RK4 sub-stepping.
/// Automatically finishes as soon as |position - target| and |velocity| settle below epsilon.
class SpringAnimation final : public QAbstractAnimation {
public:
    SpringAnimation(double start, double target, double initialVelocity,
                    AnimationEngine::SpringConfig config,
                    std::function<void(double)> onStep,
                    QObject *parent)
        : QAbstractAnimation(parent)
        , pos_(start)
        , target_(target)
        , vel_(initialVelocity)
        , cfg_(config)
        , onStep_(std::move(onStep))
    {
        cfg_.mass = std::max(0.1, cfg_.mass);
        cfg_.stiffness = std::max(10.0, cfg_.stiffness);
        cfg_.damping = std::max(1.0, cfg_.damping);
        cfg_.epsilon = std::max(0.0001, cfg_.epsilon);
    }

    int duration() const override { return -1; } // terminates deterministically on settle

    double currentValue() const { return pos_; }
    double currentVelocity() const { return vel_; }

protected:
    void updateCurrentTime(int currentTime) override
    {
        if (lastTimeMs_ < 0) {
            lastTimeMs_ = currentTime;
            if (onStep_) onStep_(pos_);
            return;
        }
        double dt = std::clamp((currentTime - lastTimeMs_) / 1000.0, 0.0, 0.05);
        lastTimeMs_ = currentTime;
        if (dt <= 0.0) return;

        // Sub-step RK4 at <= 4 ms for unconditional stability at any refresh rate.
        const int steps = std::max(1, static_cast<int>(std::ceil(dt / 0.004)));
        const double h = dt / steps;
        const auto accel = [&](double x, double v) {
            return (-cfg_.stiffness * (x - target_) - cfg_.damping * v) / cfg_.mass;
        };
        for (int i = 0; i < steps; ++i) {
            const double k1x = vel_;
            const double k1v = accel(pos_, vel_);
            const double k2x = vel_ + 0.5 * h * k1v;
            const double k2v = accel(pos_ + 0.5 * h * k1x, k2x);
            const double k3x = vel_ + 0.5 * h * k2v;
            const double k3v = accel(pos_ + 0.5 * h * k2x, k3x);
            const double k4x = vel_ + h * k3v;
            const double k4v = accel(pos_ + h * k3x, k4x);
            pos_ += (h / 6.0) * (k1x + 2.0 * k2x + 2.0 * k3x + k4x);
            vel_ += (h / 6.0) * (k1v + 2.0 * k2v + 2.0 * k3v + k4v);
        }

        const bool settled = (std::abs(pos_ - target_) < cfg_.epsilon && std::abs(vel_) < cfg_.epsilon * 10.0)
            || currentTime >= 1600;
        if (settled) {
            pos_ = target_;
            vel_ = 0.0;
            if (onStep_) onStep_(pos_);
            stop();
            return;
        }
        if (onStep_) onStep_(pos_);
    }

private:
    double pos_ = 0.0;
    double target_ = 1.0;
    double vel_ = 0.0;
    int lastTimeMs_ = -1;
    AnimationEngine::SpringConfig cfg_;
    std::function<void(double)> onStep_;
};

} // namespace

void AnimationEngine::choreographedEntrance(const QList<QWidget *> &widgets, Scope scope,
                                            const QPoint &offsetLogicalPx, bool withFade)
{
    auto &motion = MotionController::instance();
    if (!motion.isMotionEnabled(scope))
        return;
    const int limit = qMin(widgets.size(), static_cast<qsizetype>(design::motion::maxCardEntranceStaggerItems));
    const double speedScale = std::clamp(motion.preferences().speedMultiplier, 0.5, 2.0);
    for (int i = 0; i < limit; ++i) {
        QWidget *w = widgets[i];
        if (!w || !motion.shouldAnimateWidget(w, scope))
            continue;
        const int base = static_cast<int>(std::round((design::motion::cardEntranceMs + i * design::motion::cardEntranceStaggerMs) / speedScale));
        slide(w, offsetLogicalPx, true, scope, base, QStringLiteral("entrance"));
        if (withFade)
            fade(w, 0.0, 1.0, scope, base, QStringLiteral("entranceFade"));
    }
}

QAbstractAnimation *AnimationEngine::animateSpring(QObject *target, const QString &key,
                                                   double from, double to,
                                                   Scope scope,
                                                   std::function<void(double)> onStep,
                                                   DoneCallback onDone,
                                                   double initialVelocity,
                                                   SpringConfig config)
{
    if (!target)
        return nullptr;
    // Preserve live velocity when interrupting an already-running spring on the same (target, key).
    double startPos = from;
    double startVel = initialVelocity;
    for (const auto &entry : entries_) {
        if (entry.target.data() == target && entry.key == key && entry.animation) {
            if (auto *existing = dynamic_cast<SpringAnimation *>(entry.animation.data())) {
                startPos = existing->currentValue();
                startVel = existing->currentVelocity();
            }
            break;
        }
    }
    cancel(target, key);

    auto &motion = MotionController::instance();
    const auto *widget = qobject_cast<const QWidget *>(target);
    const bool allowed = widget ? motion.shouldAnimateWidget(widget, scope) : motion.isMotionEnabled(scope);
    const auto feel = motion.preferences().springFeel;
    if (!allowed || feel == SpringFeel::Instant || motion.effectiveQuality() == MotionQuality::Off) {
        if (onStep) onStep(to);
        if (onDone) onDone();
        return nullptr;
    }

    SpringConfig resolved = (config.stiffness == 360.0 && config.damping == 32.0 && config.mass == 1.0)
        ? SpringConfig::forFeel(feel) : config;
    const double speedScale = std::clamp(motion.preferences().speedMultiplier, 0.5, 2.0);
    resolved.stiffness *= (speedScale * speedScale);
    resolved.damping *= speedScale;

    auto *anim = new SpringAnimation(startPos, to, startVel, resolved, [target = QPointer<QObject>(target), onStep](double v) {
        if (target && onStep) onStep(v);
    }, target);
    QPointer<QObject> guarded(target);
    QObject::connect(anim, &QAbstractAnimation::stateChanged, anim,
                     [guarded, to, onStep, onDone = std::move(onDone)](QAbstractAnimation::State next, QAbstractAnimation::State) mutable {
                         if (next == QAbstractAnimation::Stopped) {
                             if (guarded && onStep) onStep(to);
                             if (onDone) onDone();
                         }
                     });
    registerAnimation(target, key, anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
    return anim;
}

QAbstractAnimation *AnimationEngine::animateCounter(QObject *target, const QString &key,
                                                    double from, double to,
                                                    std::function<void(double)> onStep,
                                                    int baseMs,
                                                    DoneCallback onDone)
{
    if (!target || std::abs(to - from) < 1e-6) {
        if (onStep) onStep(to);
        if (onDone) onDone();
        return nullptr;
    }
    return animateScalar(target, key, from, to, Scope::ChartOrCounter, baseMs, std::move(onStep), std::move(onDone));
}

QAbstractAnimation *AnimationEngine::animateDialogOpen(QDialog *dialog)
{
    if (!dialog)
        return nullptr;
    return slide(dialog, QPoint(0, 12), true, Scope::Dialog, design::motion::dialogOpenMs, QStringLiteral("dialogOpen"));
}

QAbstractAnimation *AnimationEngine::animateToast(QWidget *toast, const QPoint &targetPos, bool show, DoneCallback onDone)
{
    if (!toast)
        return nullptr;
    cancel(toast, QStringLiteral("toastPos"));
    cancel(toast, QStringLiteral("toastFade"));
    auto &motion = MotionController::instance();
    const int duration = motion.effectiveDuration(design::motion::toastMs, Scope::Toast);
    if (duration <= 0 || !motion.isMotionEnabled(Scope::Toast)) {
        if (qobject_cast<QGraphicsOpacityEffect *>(toast->graphicsEffect()))
            toast->setGraphicsEffect(nullptr);
        toast->move(targetPos);
        if (show) {
            toast->raise();
            toast->show();
        } else {
            toast->hide();
        }
        if (onDone)
            onDone();
        return nullptr;
    }
    const double currentOpacity = qobject_cast<QGraphicsOpacityEffect *>(toast->graphicsEffect())
        ? qobject_cast<QGraphicsOpacityEffect *>(toast->graphicsEffect())->opacity()
        : 1.0;
    const QPoint startPos = show ? (targetPos + QPoint(0, 18)) : toast->pos();
    const QPoint endPos = show ? targetPos : (targetPos + QPoint(0, 12));
    toast->move(startPos);
    if (show) {
        toast->raise();
        toast->show();
    }

    fade(toast, show ? 0.0 : currentOpacity, show ? 1.0 : 0.0, Scope::Toast, duration, QStringLiteral("toastFade"));

    auto *anim = new QPropertyAnimation(toast, "pos", toast);
    anim->setDuration(duration);
    anim->setEasingCurve(show ? motion.effectiveEasing(Scope::Toast) : design::motion::exitEase);
    anim->setStartValue(startPos);
    anim->setEndValue(endPos);
    attachFrameReporter(anim);

    QPointer<QWidget> guarded(toast);
    QObject::connect(anim, &QAbstractAnimation::finished, anim, [guarded, endPos, show, onDone = std::move(onDone)]() mutable {
        if (guarded) {
            guarded->move(endPos);
            if (!show) {
                if (qobject_cast<QGraphicsOpacityEffect *>(guarded->graphicsEffect()))
                    guarded->setGraphicsEffect(nullptr);
                guarded->hide();
            }
        }
        if (onDone)
            onDone();
    });
    registerAnimation(toast, QStringLiteral("toastPos"), anim);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
    return anim;
}
