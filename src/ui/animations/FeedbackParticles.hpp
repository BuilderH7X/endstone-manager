#pragma once

#include <QColor>
#include <QVariantAnimation>
#include <QWidget>
#include <array>

class FeedbackParticles final : public QWidget {
public:
    explicit FeedbackParticles(QWidget *parent);
    void burst(QPoint anchor, const QColor &color, int count, bool inward);
    void stop();

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    struct Particle { QPointF direction; qreal length, size, phase; };
    std::array<Particle, 48> particles_;
    QVariantAnimation animation_;
    QColor color_;
    QPointF origin_;
    int count_ = 0;
    bool inward_ = false;
};
