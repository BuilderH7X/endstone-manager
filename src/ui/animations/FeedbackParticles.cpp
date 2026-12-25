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

void FeedbackParticles::burst(QPoint, const QColor &, int, bool)
{
    // Particle bursts removed for a cleaner, professional launcher aesthetic.
    stop();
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
