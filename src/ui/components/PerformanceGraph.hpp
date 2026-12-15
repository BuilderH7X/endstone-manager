#pragma once

#include "monitoring/MonitoringService.hpp"
#include "ui/themes/Theme.hpp"

#include <QVariantAnimation>
#include <QWidget>
#include <array>
#include <vector>

class PerformanceGraph final : public QWidget {
public:
    enum class Metric { Combined, Cpu, Memory, Io, Processes, Tps, Mspt, Players, TickUsage, Ping };
    explicit PerformanceGraph(QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    void setSamples(const std::deque<ResourceSample> &history, qint64 now, int seconds, int interval,
                    Metric metric, bool perCore, bool privateMemory, bool transition = false);
    void setLagMarkers(const QList<qint64> &monotonicTimestamps);
    double zoomFactor() const { return zoomFactor_; }
    void resetZoom();
    bool exportCsv(const QString &filePath, QString *error = nullptr) const;
    double memoryScale() const { return scale_[1]; }
    quint64 paintCount() const { return paints_; }

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void hideEvent(QHideEvent *) override;

private:
    struct Point {
        qint64 ms;
        quint64 session;
        QDateTime time;
        std::array<std::optional<double>, 2> values;
        bool gap;
    };
    struct Stats { double minimum = 0, maximum = 0, sum = 0; int count = 0; };
    QString axisLabel(int axis, std::optional<double> value) const;
    QString seriesName(int axis) const;
    QRectF plot() const;
    std::vector<Point> points_, bucket_;
    std::array<double, 2> scale_{100, 1};
    std::array<Stats, 2> stats_{};
    Theme theme_ = Theme::make(false);
    QVariantAnimation animation_;
    bool animated_ = true, privateMemory_ = false;
    int range_ = 60, hover_ = -1;
    double zoomFactor_ = 1.0;
    QList<qint64> lagMarkers_;
    qint64 now_ = 0, previousNow_ = 0;
    quint64 paints_ = 0;
    Metric metric_ = Metric::Combined;
};
