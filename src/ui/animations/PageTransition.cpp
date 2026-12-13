#include "ui/animations/PageTransition.hpp"

#include <QEvent>
#include <QPainter>

PageTransition::PageTransition(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    parent->installEventFilter(this);
    animation_.setStartValue(0.0);
    animation_.setEndValue(1.0);
    animation_.setDuration(210);
    animation_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&animation_, &QVariantAnimation::finished, this, &PageTransition::finish);
    hide();
}

void PageTransition::play(const QPixmap &outgoing, int direction)
{
    if (outgoing.isNull()) return;
    animation_.stop();
    frame_ = outgoing;
    direction_ = direction;
    setGeometry(parentWidget()->rect());
    raise();
    show();
    animation_.start();
}

void PageTransition::finish()
{
    animation_.stop();
    hide();
    frame_ = {};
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
    const double progress = animation_.currentValue().toDouble();
    QPainter painter(this);
    painter.setOpacity(1 - progress);
    painter.drawPixmap(QPointF(-22 * direction_ * progress, 0), frame_);
}
