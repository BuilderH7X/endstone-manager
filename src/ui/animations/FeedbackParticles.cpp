#include "ui/animations/FeedbackParticles.hpp"

#include <QPainter>
#include <QPointer>
#include <QRandomGenerator>
#include <QTimer>
#include <cmath>
#include <numbers>

FeedbackParticles::FeedbackParticles(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    animation_.setStartValue(0.);
    animation_.setEndValue(1.);
    animation_.setDuration(475);
    animation_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(&animation_, &QVariantAnimation::finished, this, &FeedbackParticles::stop);
    hide();
}

void FeedbackParticles::burst(QPoint anchor, const QColor &color, int count, bool inward)
{
    if (!parentWidget()->isVisible() || window()->isMinimized() || count <= 0) return;
    count_ = qMin(count, static_cast<int>(particles_.size()));
    inward_ = inward;
    color_ = color;
    origin_ = QPointF(85, 85);
    setGeometry(QRect(anchor - QPoint(85, 85), QSize(170, 170)));
    auto *rng = QRandomGenerator::global();
    for (int i = 0; i < count_; ++i) {
        const auto angle = (i + .6 * rng->generateDouble()) * 2 * std::numbers::pi / count_;
        particles_[i] = {{std::cos(angle), std::sin(angle)}, 38 + 38 * rng->generateDouble(),
                         1.5 + 2 * rng->generateDouble(), rng->generateDouble()};
    }
    animation_.stop();
    raise();
    show();
    animation_.start();
    QPointer<FeedbackParticles> self(this);
    QTimer::singleShot(animation_.duration() + 180, this, [self] {
        if (self && self->isVisible())
            self->stop();
    });
}

void FeedbackParticles::stop()
{
    animation_.stop();
    hide();
}

void FeedbackParticles::hideEvent(QHideEvent *event)
{
    animation_.stop();
    QWidget::hideEvent(event);
}

void FeedbackParticles::paintEvent(QPaintEvent *)
{
    const auto progress = animation_.currentValue().toReal();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    for (int i = 0; i < count_; ++i) {
        const auto &particle = particles_[i];
        const auto distance = inward_ ? 1 - progress : progress;
        const auto position = origin_ + particle.direction * (6 + particle.length * distance);
        auto color = color_;
        color.setAlphaF((1 - progress) * (.42 + .43 * particle.phase));
        painter.setBrush(color);
        const auto size = particle.size * (1 - .42 * progress);
        painter.drawRoundedRect(QRectF(position, QSizeF(size, size)), 1, 1);
    }
}
