#pragma once

#include "server/ServerProcess.hpp"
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
    explicit Dashboard(QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);
    void setServer(ServerProcess *server);

    std::function<void()> forceStopRequested;
    std::function<void()> consoleRequested;

private:
    void updateStatus();
    void updateMetrics();
    ServerProcess *server_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QLabel *serverIcon_;
    QLabel *name_, *address_, *versions_;
    QLabel *status_;
    StatusDot *dot_;
    std::array<QLabel *, 4> metricIcons_{};
    std::array<QLabel *, 4> metricValues_{};
    std::array<QProgressBar *, 2> meters_{};
    std::array<ActionButton *, 5> actions_{};
    PerformanceGraph *graph_;
    ConsolePanel *console_;
};

class QPlainTextEdit;
class QLineEdit;
class QToolButton;

class ConsolePanel final : public QWidget {
public:
    explicit ConsolePanel(bool compact, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);
    void setServer(ServerProcess *server);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void flushLogs();
    void updateInput();
    ServerProcess *server_ = nullptr;
    quint64 lastSequence_ = 0;
    QPlainTextEdit *output_;
    QLineEdit *command_;
    QToolButton *send_;
    Theme theme_ = Theme::make(false);
};

QColor serverStatusColor(ServerProcess::State state, const Theme &theme);
bool transitionalStatus(ServerProcess::State state);
