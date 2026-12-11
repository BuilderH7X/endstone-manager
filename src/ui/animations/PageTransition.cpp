#include "ui/animations/PageTransition.hpp"

#include <QPainter>

PageTransition::PageTransition(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
    animation_.setStartValue(0.0);
    animation_.setEndValue(1.0);
    animation_.setDuration(210);
    animation_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&animation_, &QVariantAnimation::finished, this, &PageTransition::finish);
    hide();
}

void PageTransition::play(const QPixmap &frame, const QColor &background, int direction)
{
    finish();
    if (frame.isNull())
        return;
    frame_ = frame;
    background_ = background;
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

void PageTransition::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), background_);
    const double progress = animation_.currentValue().toDouble();
    painter.setOpacity(progress);
    painter.drawPixmap(QPointF(22 * direction_ * (1 - progress), 0), frame_);
}
