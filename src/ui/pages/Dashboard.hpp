#pragma once

#include "core/DemoServer.hpp"
#include "ui/themes/Theme.hpp"

#include <QVariantAnimation>
#include <QWidget>
#include <array>
#include <functional>

class ActionButton;
class ConsolePanel;
class QLabel;
class PerformanceGraph;
class QProgressBar;
class StatusDot;

class Dashboard final : public QWidget {
public:
    explicit Dashboard(DemoServer &server, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);

    std::function<void()> forceStopRequested;
    std::function<void()> consoleRequested;

private:
    void updateStatus();
    void updateMetrics();
    void setResourceValues(double cpu, double memory);
    DemoServer &server_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QLabel *serverIcon_;
    QLabel *status_;
    StatusDot *dot_;
    std::array<QLabel *, 4> metricIcons_{};
    std::array<QLabel *, 4> metricValues_{};
    std::array<QProgressBar *, 2> meters_{};
    std::array<ActionButton *, 5> actions_{};
    PerformanceGraph *graph_;
    ConsolePanel *console_;
    QVariantAnimation metricsAnimation_;
    DemoServer::Sample displayed_{12.0, 1.8};
    DemoServer::Sample previous_ = displayed_;
    DemoServer::Sample target_ = displayed_;
};

class QPlainTextEdit;
class QLineEdit;
class QToolButton;

class ConsolePanel final : public QWidget {
public:
    explicit ConsolePanel(DemoServer &server, bool compact, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);

private:
    void append(const DemoServer::Log &line);
    void updateInput();
    DemoServer &server_;
    QPlainTextEdit *output_;
    QLineEdit *command_;
    QToolButton *send_;
    Theme theme_ = Theme::make(false);
};
