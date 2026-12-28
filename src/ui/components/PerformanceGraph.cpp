#include "ui/components/PerformanceGraph.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Artwork.hpp"

#include <QFile>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

PerformanceGraph::PerformanceGraph(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(200);
    setMouseTracking(true);
    setAccessibleName(tr("Measured server resource history"));
    animation_.setStartValue(0.0);
    animation_.setEndValue(1.0);
    animation_.setDuration(280);
    animation_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&animation_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void PerformanceGraph::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (!animated_) animation_.stop();
    update();
}

void PerformanceGraph::wheelEvent(QWheelEvent *event)
{
    if (points_.empty()) {
        event->ignore();
        return;
    }
    const int delta = event->angleDelta().y();
    if (delta == 0) {
        event->ignore();
        return;
    }
    zoomFactor_ = qBound(1.0, zoomFactor_ * (delta > 0 ? 1.25 : 0.8), 8.0);
    event->accept();
    update();
}

void PerformanceGraph::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (zoomFactor_ > 1.0) {
        resetZoom();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void PerformanceGraph::setSamples(const std::deque<ResourceSample> &history, qint64 now, int seconds, int interval,
                                  Metric metric, bool perCore, bool privateMemory, bool transition)
{
    const bool hadPoints = !points_.empty();
    const auto currentViewport = animation_.state() == QAbstractAnimation::Running
        ? previousNow_ + qRound64((now_ - previousNow_) * animation_.currentValue().toDouble())
        : now_;
    previousNow_ = transition || !hadPoints ? now : qBound(now - interval, currentViewport, now);
    now_ = now;
    range_ = seconds;
    metric_ = metric;
    privateMemory_ = privateMemory;
    hover_ = -1;
    stats_ = {};
    points_.clear();
    const auto first = std::lower_bound(history.cbegin(), history.cend(), now - seconds * 1000LL,
        [](const ResourceSample &sample, qint64 value) { return sample.monotonicMs < value; });
    const auto measurements = [&](const ResourceSample &sample) -> std::array<std::optional<double>, 2> {
        const auto cpu = perCore ? sample.coreCpu : sample.cpu;
        const auto mem = privateMemory ? sample.process.privateCommit : sample.process.workingSet;
        switch (metric) {
        case Metric::Combined: return {cpu, mem};
        case Metric::Cpu: return {cpu, std::nullopt};
        case Metric::Memory: return {std::nullopt, mem};
        case Metric::Io: return {sample.readRate, sample.writeRate};
        case Metric::Processes: return {sample.process.processCount, std::nullopt};
        case Metric::Tps: return sample.gameplay
            ? std::array{sample.gameplay->tps, sample.gameplay->averageTps} : std::array<std::optional<double>, 2>{};
        case Metric::Mspt: return sample.gameplay
            ? std::array{sample.gameplay->mspt, sample.gameplay->averageMspt} : std::array<std::optional<double>, 2>{};
        case Metric::Players: return {sample.gameplay ? sample.gameplay->players : std::nullopt, std::nullopt};
        case Metric::TickUsage: return {sample.gameplay ? sample.gameplay->tickUsage : std::nullopt, std::nullopt};
        case Metric::Ping: return {sample.gameplay ? sample.gameplay->ping : std::nullopt, std::nullopt};
        }
        return {};
    };
    auto &bucket = bucket_;
    bucket.clear();
    const qint64 bucketMs = qMax<qint64>(interval, seconds * 1000LL / qMax(90, width() / 3));
    // Keep endpoints and both series' extrema in each bucket.
    const auto flush = [&] {
        if (bucket.empty()) return;
        std::array<std::size_t, 6> indices{0, bucket.size() - 1, 0, 0, 0, 0};
        for (std::size_t axis = 0; axis < 2; ++axis) {
            for (std::size_t i = 1; i < bucket.size(); ++i) {
                if (bucket[i].values[axis] < bucket[indices[2 + axis * 2]].values[axis]) indices[2 + axis * 2] = i;
                if (bucket[i].values[axis] > bucket[indices[3 + axis * 2]].values[axis]) indices[3 + axis * 2] = i;
            }
        }
        std::ranges::sort(indices);
        const auto distinct = std::ranges::unique(indices);
        for (auto it = indices.begin(); it != distinct.begin(); ++it) points_.push_back(bucket[*it]);
        bucket.clear();
    };
    for (auto it = first; it != history.cend(); ++it) {
        const auto &s = *it;
        const bool gap = it == first || s.session != std::prev(it)->session
            || s.monotonicMs - std::prev(it)->monotonicMs > interval * 3LL;
        Point point{s.monotonicMs, s.session, s.time, measurements(s), gap};
        for (std::size_t i = 0; i < 2; ++i) {
            if (!point.values[i]) continue;
            auto &stat = stats_[i];
            const double value = *point.values[i];
            stat.minimum = stat.count ? qMin(stat.minimum, value) : value;
            stat.maximum = stat.count ? qMax(stat.maximum, value) : value;
            stat.sum += value;
            ++stat.count;
        }
        if (!bucket.empty()) {
            const auto &last = bucket.back();
            if (gap || point.ms / bucketMs != last.ms / bucketMs
                || bool(point.values[0]) != bool(last.values[0]) || bool(point.values[1]) != bool(last.values[1])) flush();
        }
        bucket.push_back(std::move(point));
    }
    flush();
    for (std::size_t i = 0; i < 2; ++i) {
        const bool cpu = i == 0 && (metric == Metric::Cpu || metric == Metric::Combined);
        if (cpu && !perCore) { scale_[i] = 100; continue; }
        const double minimum = metric == Metric::Memory || (metric == Metric::Combined && i == 1) ? 1048576
            : metric == Metric::Tps ? 20 : metric == Metric::Mspt ? 55 : 1;
        const double target = qMax(minimum, stats_[i].maximum * 1.12);
        const double base = std::pow(10.0, std::floor(std::log10(target)));
        const double rounded = (target <= base * 2 ? 2 : target <= base * 5 ? 5 : 10) * base;
        if (transition || target > scale_[i] || target < scale_[i] / 3) scale_[i] = rounded;
    }
    if (metric == Metric::Tps || metric == Metric::Mspt) scale_[0] = scale_[1] = qMax(scale_[0], scale_[1]);
    animation_.stop();
    auto &motion = MotionController::instance();
    if (animated_ && motion.isMotionEnabled(MotionController::Scope::ChartOrCounter)
        && isVisible() && !points_.empty() && now_ > previousNow_) {
        const int base = static_cast<int>(qBound(qint64{16}, now_ - previousNow_, qint64{280}));
        animation_.setDuration(motion.effectiveDuration(base, MotionController::Scope::ChartOrCounter));
        animation_.setEasingCurve(motion.effectiveEasing(MotionController::Scope::ChartOrCounter));
        motion.trackAnimation(&animation_);
        animation_.start();
    } else if (hadPoints || !points_.empty() || transition) update();
}

QRectF PerformanceGraph::plot() const { return QRectF(rect()).adjusted(68, 13, -72, -48); }

QString PerformanceGraph::axisLabel(int axis, std::optional<double> value) const
{
    if (!value) return tr("N/A");
    if (metric_ == Metric::Io) return formatRate(value);
    if (metric_ == Metric::Memory || (metric_ == Metric::Combined && axis == 1))
        return formatBytes(static_cast<quint64>(*value));
    if (metric_ == Metric::Processes || metric_ == Metric::Players) return QString::number(*value, 'f', 0);
    if (metric_ == Metric::Tps) return tr("%1 TPS").arg(*value, 0, 'f', 1);
    if (metric_ == Metric::Mspt) return tr("%1 ms").arg(*value, 0, 'f', 1);
    if (metric_ == Metric::Ping) return tr("%1 ms").arg(*value, 0, 'f', 1);
    return formatPercent(value);
}

QString PerformanceGraph::seriesName(int axis) const
{
    if (metric_ == Metric::Io) return axis == 0 ? tr("Read") : tr("Write");
    if (metric_ == Metric::Processes) return tr("Processes");
    if (metric_ == Metric::Players) return tr("Online players");
    if (metric_ == Metric::TickUsage) return tr("Tick usage");
    if (metric_ == Metric::Ping) return tr("Average ping");
    if (metric_ == Metric::Tps) return axis == 0 ? tr("TPS") : tr("Endstone average");
    if (metric_ == Metric::Mspt) return axis == 0 ? tr("MSPT") : tr("Endstone average");
    if (axis == 0) return tr("CPU");
    return privateMemory_ ? tr("Commit") : tr("RAM");
}

void PerformanceGraph::setLagMarkers(const QList<qint64> &monotonicTimestamps)
{
    if (lagMarkers_ == monotonicTimestamps) return;
    lagMarkers_ = monotonicTimestamps;
    update();
}

void PerformanceGraph::resetZoom()
{
    if (qFuzzyCompare(zoomFactor_, 1.0)) return;
    zoomFactor_ = 1.0;
    update();
}

bool PerformanceGraph::exportCsv(const QString &filePath, QString *error) const
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }
    QByteArray out;
    out += "timestamp_utc,monotonic_ms,session," + seriesName(0).toUtf8() + "," + seriesName(1).toUtf8() + "\n";
    for (const auto &pt : points_) {
        out += pt.time.toString(Qt::ISODateWithMs).toUtf8() + ","
            + QByteArray::number(pt.ms) + ","
            + QByteArray::number(pt.session) + ","
            + (pt.values[0] ? QByteArray::number(*pt.values[0], 'g', 10) : QByteArray{}) + ","
            + (pt.values[1] ? QByteArray::number(*pt.values[1], 'g', 10) : QByteArray{}) + "\n";
    }
    if (file.write(out) != out.size()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}

void PerformanceGraph::paintEvent(QPaintEvent *)
{
    ++paints_;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto area = plot();
    if (area.width() <= 10 || area.height() <= 10) return;
    p.setPen(theme_.muted);
    if (!stats_[0].count && !stats_[1].count) {
        const auto art = theme_.artwork ? bundledArtwork(":/artwork/empty_performance.png", {72, 72}, devicePixelRatioF()) : QPixmap{};
        if (!art.isNull() && height() >= 175) {
            p.drawPixmap(QPointF((width() - art.deviceIndependentSize().width()) / 2, height() / 2.0 - 62), art);
            p.drawText(rect().adjusted(0, 50, 0, 0), Qt::AlignCenter, tr("No measurements in this range"));
        } else p.drawText(rect(), Qt::AlignCenter, tr("No measurements in this range"));
        return;
    }
    const bool running = animation_.state() == QAbstractAnimation::Running;
    const double t = running ? animation_.currentValue().toDouble() : 1;
    const auto viewportTime = previousNow_ + (now_ - previousNow_) * t;
    const double visibleSpanMs = qMax(1000.0, (range_ * 1000.0) / qBound(1.0, zoomFactor_, 8.0));
    const auto x = [&](qint64 ms) { return area.right() - (viewportTime - ms) * area.width() / visibleSpanMs; };
    for (int i = 0; i <= 4; ++i) {
        const auto y = area.top() + area.height() * i / 4;
        p.setPen(theme_.graphGrid.isValid() ? theme_.graphGrid : theme_.border);
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        p.setPen(theme_.muted);
        const int left = stats_[0].count ? 0 : 1;
        p.drawText(QRectF(0, y - 10, area.left() - 8, 20), Qt::AlignVCenter | Qt::AlignRight,
                   axisLabel(left, scale_[left] * (4 - i) / 4));
        if (stats_[0].count && stats_[1].count)
            p.drawText(QRectF(area.right() + 8, y - 10, width() - area.right() - 8, 20),
                       Qt::AlignVCenter, axisLabel(1, scale_[1] * (4 - i) / 4));
        const auto position = area.left() + area.width() * i / 4;
        const double offsetSec = (visibleSpanMs / 1000.0) * (4 - i) / 4.0;
        p.drawText(QRectF(position - 35, area.bottom() + 7, 70, 16), Qt::AlignCenter,
                   i == 4 ? tr("Now") : (offsetSec <= 60.0 ? tr("−%1 s").arg(qRound(offsetSec))
                                                          : tr("−%1 min").arg(offsetSec / 60.0, 0, 'g', 3)));
    }
    p.save();
    p.setClipRect(area.adjusted(-1, -2, 1, 2));
    if (metric_ == Metric::Mspt || metric_ == Metric::Tps) {
        const auto budget = area.bottom() - area.height() * (metric_ == Metric::Mspt ? 50 : 20) / scale_[0];
        p.setPen(QPen(theme_.warning, 1, Qt::DashLine));
        p.drawLine(QPointF(area.left(), budget), QPointF(area.right(), budget));
        p.drawText(QRectF(area.left() + 5, budget - 18, area.width() - 10, 16), Qt::AlignRight,
                   metric_ == Metric::Mspt ? tr("50 ms tick budget") : tr("20 TPS target"));
    }
    if (running && previousNow_ == now_) p.setOpacity(0.25 + 0.75 * t);
    const QColor series[]{
        theme_.graphPrimary.isValid() ? theme_.graphPrimary : theme_.accent,
        theme_.graphSecondary.isValid() ? theme_.graphSecondary : theme_.info
    };
    for (std::size_t s = 0; s < 2; ++s) {
        QPainterPath path, fill;
        bool connected = false, havePoint = false;
        QPointF latest, first;
        const auto closeFill = [&] {
            if (!connected) return;
            fill.lineTo(latest.x(), area.bottom());
            fill.lineTo(first.x(), area.bottom());
            fill.closeSubpath();
        };
        for (const auto &point : points_) {
            if (!point.values[s]) { closeFill(); connected = false; continue; }
            if (point.gap) { closeFill(); connected = false; }
            latest = QPointF(x(point.ms), area.bottom() - area.height() * *point.values[s] / scale_[s]);
            if (connected) { path.lineTo(latest); fill.lineTo(latest); }
            else { path.moveTo(latest); fill.moveTo(latest); first = latest; }
            connected = havePoint = true;
        }
        closeFill();
        if (theme_.gradients) {
            auto color = series[s];
            color.setAlpha(95);
            QLinearGradient gradient(area.topLeft(), area.bottomLeft());
            gradient.setColorAt(0, color);
            color.setAlpha(6);
            gradient.setColorAt(1, color);
            p.fillPath(fill, gradient);
        }
        // Multi-layer neon glow stroke for all graphs
        p.setBrush(Qt::NoBrush);
        QColor gOuter = series[s]; gOuter.setAlpha(26);
        QColor gMid = series[s]; gMid.setAlpha(55);
        QColor gInner = series[s]; gInner.setAlpha(105);
        p.setPen(QPen(gOuter, 9.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(gMid, 5.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(gInner, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(series[s].lighter(118), 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        if (havePoint) {
            p.setPen(Qt::NoPen);
            QColor dOuter = series[s]; dOuter.setAlpha(45);
            QColor dMid = series[s]; dMid.setAlpha(95);
            p.setBrush(dOuter);
            p.drawEllipse(latest, 7.0, 7.0);
            p.setBrush(dMid);
            p.drawEllipse(latest, 4.5, 4.5);
            p.setBrush(series[s].lighter(132));
            p.drawEllipse(latest, 2.8, 2.8);
            p.setBrush(Qt::NoBrush);
        }
    }
    for (std::size_t i = 1; i < points_.size(); ++i) {
        if (points_[i].session == points_[i - 1].session) continue;
        const auto restart = x(points_[i].ms);
        p.setPen(QPen(theme_.warning, 1, Qt::DashLine));
        p.drawLine(QPointF(restart, area.top()), QPointF(restart, area.bottom()));
    }
    for (const qint64 markerMs : lagMarkers_) {
        const double mx = x(markerMs);
        if (mx < area.left() || mx > area.right()) continue;
        auto dangerColor = theme_.error;
        dangerColor.setAlpha(180);
        p.setPen(QPen(dangerColor, 1, Qt::DotLine));
        p.drawLine(QPointF(mx, area.top()), QPointF(mx, area.bottom()));
    }
    if (hover_ >= 0 && hover_ < static_cast<int>(points_.size())) {
        const auto mark = x(points_[hover_].ms);
        p.setPen(QPen(theme_.muted, 1, Qt::DashLine));
        p.drawLine(QPointF(mark, area.top()), QPointF(mark, area.bottom()));
    }
    p.restore();
    QStringList summary;
    for (int i = 0; i < 2; ++i) {
        const auto &s = stats_[i];
        if (!s.count) continue;
        summary.append(tr("%1  min %2  avg %3  max %4").arg(seriesName(i), axisLabel(i, s.minimum),
            axisLabel(i, s.sum / s.count), axisLabel(i, s.maximum)));
    }
    if (zoomFactor_ > 1.05)
        summary.append(tr("Zoom %1× (double-click resets)").arg(zoomFactor_, 0, 'f', 1));
    p.setPen(theme_.muted);
    p.drawText(QRectF(0, height() - 20, width(), 18), Qt::AlignCenter, summary.join(QStringLiteral("    ·    ")));
}

void PerformanceGraph::mouseMoveEvent(QMouseEvent *event)
{
    const auto area = plot();
    if (points_.empty() || !area.contains(event->position())) { leaveEvent(nullptr); return; }
    const bool animating = animation_.state() == QAbstractAnimation::Running;
    const auto viewport = animating
        ? previousNow_ + (now_ - previousNow_) * animation_.currentValue().toDouble() : double(now_);
    const double visibleSpanMs = qMax(1000.0, (range_ * 1000.0) / qBound(1.0, zoomFactor_, 8.0));
    const auto time = viewport - (area.right() - event->position().x()) * visibleSpanMs / area.width();
    auto it = std::lower_bound(points_.begin(), points_.end(), time, [](const Point &p, double time) { return p.ms < time; });
    if (it == points_.end() || (it != points_.begin() && time - std::prev(it)->ms < it->ms - time)) --it;
    const int newHover = static_cast<int>(it - points_.begin());
    if (newHover == hover_) return;
    hover_ = newHover;
    QStringList values;
    for (int axis = 0; axis < 2; ++axis) {
        if ((axis == 1 && (metric_ == Metric::Cpu || metric_ == Metric::Processes || metric_ >= Metric::Players))
            || (axis == 0 && metric_ == Metric::Memory)) continue;
        auto value = axisLabel(axis, it->values[axis]);
        if (it->values[axis]) {
            if (metric_ == Metric::Memory || (metric_ == Metric::Combined && axis == 1))
                value = tr("%1 (%2 bytes)").arg(value, QString::number(static_cast<quint64>(*it->values[axis])));
            else if (metric_ == Metric::Cpu || metric_ == Metric::Combined || metric_ == Metric::Io)
                value = QString::number(*it->values[axis], 'g', 10)
                    + (metric_ == Metric::Io ? tr(" B/s") : QStringLiteral("%"));
        }
        values.append(seriesName(axis) + QStringLiteral("  ") + value);
    }
    QToolTip::showText(event->globalPosition().toPoint() + QPoint(16, 16), tr("%1 · Session %2\n%3")
        .arg(it->time.toString("HH:mm:ss.zzz")).arg(it->session)
        .arg(values.join(QStringLiteral("\n"))), this);
    update();
}

void PerformanceGraph::leaveEvent(QEvent *)
{
    hover_ = -1;
    QToolTip::hideText();
    update();
}

void PerformanceGraph::hideEvent(QHideEvent *event)
{
    animation_.stop();
    hover_ = -1;
    QWidget::hideEvent(event);
}
