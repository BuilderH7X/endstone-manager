#include "ui/components/PerformanceGraph.hpp"

#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

PerformanceGraph::PerformanceGraph(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(166);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(tr("Server CPU and memory usage"));
    animation_.setStartValue(0.0);
    animation_.setEndValue(1.0);
    animation_.setDuration(490);
    animation_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void PerformanceGraph::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (!animated_)
        animation_.stop();
    update();
}

void PerformanceGraph::setSamples(const std::deque<Sample> &samples)
{
    animation_.stop();
    previous_ = std::move(current_);
    current_.assign(samples.begin(), samples.end());
    if (animated_ && isVisible() && previous_.size() == current_.size())
        animation_.start();
    update();
}

void PerformanceGraph::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QFont font = painter.font();
    font.setPixelSize(11);
    painter.setFont(font);
    const QRectF plot = QRectF(rect()).adjusted(34, 12, -31, -26);
    if (current_.empty()) {
        painter.setPen(theme_.muted);
        painter.drawText(rect(), Qt::AlignCenter, tr("CPU, RAM, TPS and MSPT are unavailable"));
        return;
    }
    if (plot.width() < 10 || current_.size() < 2)
        return;

    for (int i = 0; i <= 4; ++i) {
        const double y = plot.top() + plot.height() * i / 4;
        painter.setPen(theme_.border);
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(theme_.muted);
        painter.drawText(QRectF(0, y - 7, 25, 14), Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(24 - i * 6) + "%");
        painter.drawText(QRectF(plot.right() + 8, y - 7, 23, 14), Qt::AlignLeft | Qt::AlignVCenter,
                         QString::number(4 - i) + " G");
    }
    for (int i = 0; i <= 4; ++i) {
        const double x = plot.left() + plot.width() * i / 4;
        painter.drawText(QRectF(x - 20, plot.bottom() + 8, 40, 17), Qt::AlignCenter,
                         i == 4 ? tr("Now") : tr("−%1s").arg(60 - i * 15));
    }

    const double amount = animation_.state() == QAbstractAnimation::Running
        ? animation_.currentValue().toDouble() : 1.0;
    const auto drawSeries = [&](double Sample::*member, double maximum, const QColor &color) {
        QPainterPath line;
        for (std::size_t i = 0; i < current_.size(); ++i) {
            const double reading = amount >= 1.0 ? current_[i].*member
                : std::lerp(previous_[i].*member, current_[i].*member, amount);
            const double x = plot.left() + plot.width() * i / (current_.size() - 1);
            const double y = plot.bottom() - plot.height() * std::clamp(reading / maximum, 0.0, 1.0);
            if (i == 0)
                line.moveTo(x, y);
            else
                line.lineTo(x, y);
        }
        QPainterPath fill = line;
        fill.lineTo(plot.bottomRight());
        fill.lineTo(plot.bottomLeft());
        fill.closeSubpath();
        QLinearGradient gradient(plot.topLeft(), plot.bottomLeft());
        auto tint = color;
        tint.setAlpha(51);
        gradient.setColorAt(0, tint);
        tint.setAlpha(4);
        gradient.setColorAt(1, tint);
        painter.fillPath(fill, gradient);
        painter.setPen(QPen(color, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(line);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(line.currentPosition(), 3.0, 3.0);
    };

    drawSeries(&Sample::memory, 4.0, theme_.info);
    drawSeries(&Sample::cpu, 24.0, theme_.accent);
}
