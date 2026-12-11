#pragma once

#include "ui/themes/Theme.hpp"

#include <QVariantAnimation>
#include <QWidget>
#include <vector>
#include <deque>

class PerformanceGraph final : public QWidget {
public:
    explicit PerformanceGraph(QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    struct Sample { double cpu; double memory; };
    void setSamples(const std::deque<Sample> &samples);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    std::vector<Sample> previous_;
    std::vector<Sample> current_;
    Theme theme_ = Theme::make(false);
    QVariantAnimation animation_;
    bool animated_ = true;
};
