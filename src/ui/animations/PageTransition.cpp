#include "ui/animations/PageTransition.hpp"

#include "ui/themes/DesignTokens.hpp"

#include <QEvent>
#include <QPainter>
#include <QPointer>
#include <QStackedWidget>
#include <QTimer>

PageTransition::PageTransition(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    parent->installEventFilter(this);
    animation_.setStartValue(0.0);
    animation_.setEndValue(1.0);
    animation_.setDuration(design::motion::pageTransition().durationMs);
    animation_.setEasingCurve(design::motion::pageTransition().easing);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&animation_, &QVariantAnimation::finished, this, &PageTransition::finish);
    hide();
}

void PageTransition::play(const QPixmap &outgoing, int direction, MotionController::Scope scope, int distancePx)
{
    auto &motion = MotionController::instance();
    if (outgoing.isNull() || !motion.isMotionEnabled(scope)) {
        finish();
        return;
    }
    const auto profile = design::motion::pageTransition();
    const int duration = motion.effectiveDuration(profile.durationMs, scope);
    if (duration <= 0) {
        finish();
        return;
    }
    animation_.stop();
    animation_.setDuration(duration);
    animation_.setEasingCurve(motion.effectiveEasing(scope));
    frame_ = outgoing;
    direction_ = direction >= 0 ? 1 : -1;
    distancePx_ = qMax(0, distancePx);
    frameTimer_.invalidate();
    setGeometry(parentWidget()->rect());
    raise();
    show();
    motion.trackAnimation(&animation_);
    animation_.start();
    // Failsafe: never leave a transition overlay visible if an animation stalls.
    QPointer<PageTransition> self(this);
    QTimer::singleShot(duration + 180, this, [self] {
        if (self && self->isVisible() && self->animation_.state() != QAbstractAnimation::Running)
            self->finish();
    });
}

void PageTransition::transitionTo(QStackedWidget *stack, QWidget *target, bool animated,
                                  MotionController::Scope scope, int distancePx)
{
    if (!stack || !target)
        return;
    QWidget *previous = stack->currentWidget();
    if (previous == target)
        return;

    auto *overlay = static_cast<PageTransition *>(
        stack->findChild<QWidget *>(QStringLiteral("workspaceTabTransition"), Qt::FindDirectChildrenOnly));
    if (overlay)
        overlay->finish();

    const int prevIdx = stack->indexOf(previous);
    const int nextIdx = stack->indexOf(target);
    const int direction = (prevIdx >= 0 && nextIdx >= 0 && nextIdx < prevIdx) ? -1 : 1;

    auto &motion = MotionController::instance();
    const qreal dpr = stack->devicePixelRatioF();
    const qreal pixels = qreal(stack->width()) * stack->height() * dpr * dpr;
    const bool canAnimate = animated && previous && stack->isVisible() && !stack->window()->isMinimized()
        && motion.isMotionEnabled(scope)
        && motion.effectiveDuration(design::motion::workspaceTab().durationMs, scope) > 0
        && pixels > 0 && pixels <= 4500000.0;

    QPixmap outgoing;
    if (canAnimate) {
        outgoing = stack->grab();
        if (!overlay) {
            overlay = new PageTransition(stack);
            overlay->setObjectName(QStringLiteral("workspaceTabTransition"));
        }
    }

    stack->setCurrentWidget(target);

    if (canAnimate && overlay && !outgoing.isNull())
        overlay->play(outgoing, direction, scope, distancePx);
}

void PageTransition::finish()
{
    animation_.stop();
    hide();
    frame_ = {};
    frameTimer_.invalidate();
}

bool PageTransition::eventFilter(QObject *object, QEvent *event)
{
    if (object == parentWidget() && !frame_.isNull()
        && (event->type() == QEvent::Resize || event->type() == QEvent::Hide
            || event->type() == QEvent::DevicePixelRatioChange
            || (event->type() == QEvent::WindowStateChange && parentWidget()->isMinimized())))
        finish();
    return QWidget::eventFilter(object, event);
}

void PageTransition::paintEvent(QPaintEvent *)
{
    if (frame_.isNull())
        return;
    if (frameTimer_.isValid())
        MotionController::instance().reportFrameDurationMs(static_cast<double>(frameTimer_.nsecsElapsed()) / 1'000'000.0);
    frameTimer_.start();
    const double progress = animation_.currentValue().toDouble();
    QPainter painter(this);
    // Keep the overlay translucent so the themed incoming page shows smoothly underneath the fading outgoing frame.
    painter.setOpacity(1.0 - progress);
    const double dist = static_cast<double>(distancePx_);
    const double offset = (MotionController::instance().effectiveQuality() == MotionQuality::Reduced)
        ? 0.0 : (-dist * direction_ * progress);
    painter.drawPixmap(QPointF(offset, 0.0), frame_);
}
