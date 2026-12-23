#include "ui/animations/PageTransition.hpp"

#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QEvent>
#include <QPainter>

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

void PageTransition::play(const QPixmap &outgoing, int direction)
{
    auto &motion = MotionController::instance();
    if (outgoing.isNull() || !motion.isMotionEnabled(MotionController::Scope::PageTransition)) {
        finish();
        return;
    }
    const auto profile = design::motion::pageTransition();
    const int duration = motion.effectiveDuration(profile.durationMs, MotionController::Scope::PageTransition);
    if (duration <= 0) {
        finish();
        return;
    }
    animation_.stop();
    animation_.setDuration(duration);
    animation_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::PageTransition));
    frame_ = outgoing;
    direction_ = direction >= 0 ? 1 : -1;
    frameTimer_.invalidate();
    setGeometry(parentWidget()->rect());
    raise();
    show();
    motion.trackAnimation(&animation_);
    animation_.start();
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
    const double offset = (MotionController::instance().effectiveQuality() == MotionQuality::Reduced) ? 0.0 : (-20.0 * direction_ * progress);
    painter.drawPixmap(QPointF(offset, 0.0), frame_);
}
