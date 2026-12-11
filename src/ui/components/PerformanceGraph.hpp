#pragma once

#include "core/DemoServer.hpp"
#include "ui/themes/Theme.hpp"

#include <QVariantAnimation>
#include <QWidget>
#include <vector>

class PerformanceGraph final : public QWidget {
public:
    explicit PerformanceGraph(QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    void setSamples(const std::deque<DemoServer::Sample> &samples);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    std::vector<DemoServer::Sample> previous_;
    std::vector<DemoServer::Sample> current_;
    Theme theme_ = Theme::make(false);
    QVariantAnimation animation_;
    bool animated_ = true;
};
