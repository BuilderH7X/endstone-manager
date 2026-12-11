#include "ui/pages/Dashboard.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/PerformanceGraph.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QScrollBar>
#include <QTextBlock>
#include <QToolButton>
#include <cmath>

namespace {
const QStringList metricIconNames{"players", "cpu", "memory", "clock"};
}

Dashboard::Dashboard(DemoServer &server, QWidget *parent) : QWidget(parent), server_(server)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 23, 28, 22);
    layout->setSpacing(14);

    auto *heading = new QHBoxLayout;
    auto *headingText = new QVBoxLayout;
    headingText->setSpacing(3);
    headingText->addWidget(label(tr("Dashboard"), "heading"));
    headingText->addWidget(label(tr("Minecraft Bedrock · Endstone Server"), "muted"));
    heading->addLayout(headingText);
    heading->addStretch();
    auto *demo = label(tr("DEMO DATA"), "demoBadge");
    demo->setToolTip(tr("Metrics, server controls and console output are simulated."));
    heading->addWidget(demo, 0, Qt::AlignTop);
    layout->addLayout(heading);

    auto *serverCard = panel("serverCard");
    auto *serverLayout = new QGridLayout(serverCard);
    serverLayout->setContentsMargins(16, 13, 16, 13);
    serverLayout->setHorizontalSpacing(13);
    auto *tile = panel("serverMark");
    tile->setFixedSize(43, 43);
    auto *tileLayout = new QHBoxLayout(tile);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    serverIcon_ = label({});
    tileLayout->addWidget(serverIcon_, 0, Qt::AlignCenter);
    serverLayout->addWidget(tile, 0, 0);
    auto *nameColumn = new QVBoxLayout;
    nameColumn->setSpacing(3);
    nameColumn->addWidget(label(tr("Local server"), "serverName"));
    nameColumn->addWidget(label(QStringLiteral("127.0.0.1:19132"), "caption"));
    serverLayout->addLayout(nameColumn, 0, 1);
    auto *stateRow = new QHBoxLayout;
    stateRow->setSpacing(5);
    dot_ = new StatusDot;
    status_ = label({}, "smallStrong");
    status_->setObjectName("dashboardStatus");
    stateRow->addWidget(dot_);
    stateRow->addWidget(status_);
    stateRow->addStretch();
    serverLayout->addLayout(stateRow, 0, 2);
    serverLayout->setColumnStretch(2, 1);
    auto *actionRow = new QHBoxLayout;
    actionRow->setSpacing(7);
    actions_ = {new ActionButton(tr("Start"), "start", true), new ActionButton(tr("Stop"), "stop"),
                new ActionButton(tr("Restart"), "restart"), new ActionButton(tr("Force stop"), "force"),
                new ActionButton(tr("Open console"), "send")};
    const char *actionNames[] = {"startServer", "stopServer", "restartServer", "forceStopServer"};
    for (int i = 0; i < 4; ++i) {
        actions_[i]->setObjectName(QString::fromLatin1(actionNames[i]));
        actionRow->addWidget(actions_[i]);
    }
    serverLayout->addLayout(actionRow, 0, 3);
    connect(actions_[0], &QPushButton::clicked, &server_, &DemoServer::start);
    connect(actions_[1], &QPushButton::clicked, &server_, &DemoServer::stop);
    connect(actions_[2], &QPushButton::clicked, &server_, &DemoServer::restart);
    connect(actions_[3], &QPushButton::clicked, this, [this] {
        if (forceStopRequested)
            forceStopRequested();
    });
    layout->addWidget(serverCard);

    auto *metrics = new QGridLayout;
    metrics->setSpacing(12);
    const QStringList names{tr("Online players"), tr("CPU usage"), tr("RAM usage"), tr("Uptime")};
    const QStringList details{tr("Server capacity"), tr("Since last start")};
    for (int i = 0; i < 4; ++i) {
        auto *card = panel();
        auto *column = new QVBoxLayout(card);
        column->setContentsMargins(14, 11, 14, 12);
        column->setSpacing(5);
        auto *title = new QHBoxLayout;
        title->setSpacing(7);
        metricIcons_[i] = label({});
        title->addWidget(metricIcons_[i]);
        title->addWidget(label(names[i], "caption"));
        title->addStretch();
        column->addLayout(title);
        metricValues_[i] = label({}, "metric");
        column->addWidget(metricValues_[i]);
        if (i == 1 || i == 2) {
            auto *meter = new QProgressBar;
            meter->setRange(0, 1000);
            meter->setTextVisible(false);
            meter->setFixedHeight(5);
            meter->setAccessibleName(names[i]);
            meters_[i - 1] = meter;
            column->addSpacing(5);
            column->addWidget(meter);
        } else {
            column->addWidget(label(details[i == 0 ? 0 : 1], "caption"));
        }
        column->addStretch();
        metrics->addWidget(card, 0, i);
        metrics->setColumnStretch(i, 1);
    }
    layout->addLayout(metrics);

    auto *performance = panel();
    auto *performanceLayout = new QVBoxLayout(performance);
    performanceLayout->setContentsMargins(16, 13, 16, 10);
    performanceLayout->setSpacing(7);
    auto *performanceHeading = new QHBoxLayout;
    auto *performanceTitle = new QVBoxLayout;
    performanceTitle->setSpacing(3);
    performanceTitle->addWidget(label(tr("Server performance"), "section"));
    performanceTitle->addWidget(label(tr("Last 60 seconds"), "caption"));
    performanceHeading->addLayout(performanceTitle);
    performanceHeading->addStretch();
    auto *cpuKey = label(tr("●  CPU usage"));
    auto *memoryKey = label(tr("●  Memory usage"));
    cpuKey->setProperty("legend", "cpu");
    memoryKey->setProperty("legend", "memory");
    performanceHeading->addWidget(cpuKey);
    performanceHeading->addSpacing(9);
    performanceHeading->addWidget(memoryKey);
    performanceLayout->addLayout(performanceHeading);
    graph_ = new PerformanceGraph;
    performanceLayout->addWidget(graph_, 1);
    layout->addWidget(performance, 1);

    auto *consoleHeading = new QHBoxLayout;
    consoleHeading->addWidget(label(tr("Live console"), "section"));
    consoleHeading->addStretch();
    consoleHeading->addWidget(actions_[4]);
    connect(actions_[4], &QPushButton::clicked, this, [this] {
        if (consoleRequested)
            consoleRequested();
    });
    layout->addLayout(consoleHeading);
    console_ = new ConsolePanel(server_, true);
    layout->addWidget(console_);

    metricsAnimation_.setStartValue(0.0);
    metricsAnimation_.setEndValue(1.0);
    metricsAnimation_.setDuration(380);
    metricsAnimation_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&metricsAnimation_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const double t = value.toDouble();
        setResourceValues(std::lerp(previous_.cpu, target_.cpu, t),
                          std::lerp(previous_.memory, target_.memory, t));
    });
    connect(&server_, &DemoServer::stateChanged, this, &Dashboard::updateStatus);
    connect(&server_, &DemoServer::metricsChanged, this, &Dashboard::updateMetrics);
    updateStatus();
    updateMetrics();
}

void Dashboard::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    const QColor colors[]{theme.accent, theme.accent, theme.info, theme.muted};
    for (int i = 0; i < 4; ++i)
        metricIcons_[i]->setPixmap(interfaceIcon(metricIconNames[i], colors[i]).pixmap(QSize(16, 16), devicePixelRatioF()));
    for (int i = 0; i < 2; ++i) {
        meters_[i]->setStyleSheet(QString("QProgressBar { background:%1; border:0; border-radius:2px; }"
            "QProgressBar::chunk { background:%2; border-radius:2px; }")
            .arg(theme.border.name(), colors[i + 1].name()));
    }
    serverIcon_->setPixmap(interfaceIcon("servers", theme.accent).pixmap(QSize(24, 24), devicePixelRatioF()));
    for (auto *action : actions_)
        action->setAppearance(theme, animated);
    graph_->setAppearance(theme, animated);
    console_->setAppearance(theme);
    if (!animated_) {
        metricsAnimation_.stop();
        setResourceValues(target_.cpu, target_.memory);
    }
    updateStatus();
}

void Dashboard::updateStatus()
{
    const auto state = server_.state();
    const bool online = state == DemoServer::State::Online;
    const bool offline = state == DemoServer::State::Offline;
    const bool changing = !online && !offline;
    const QColor color = online ? theme_.accent : (offline ? theme_.muted : theme_.warning);
    dot_->setStatus(color, animated_ && changing);
    status_->setText(server_.status());
    status_->setStyleSheet(QString("color: %1; font-weight:650;").arg(color.name()));
    actions_[0]->setEnabled(offline);
    actions_[1]->setEnabled(online);
    actions_[2]->setEnabled(online);
    actions_[3]->setEnabled(!offline);
}

void Dashboard::updateMetrics()
{
    const int seconds = server_.uptime();
    metricValues_[0]->setText(tr("%1 / 20").arg(server_.players()));
    metricValues_[3]->setText(QStringLiteral("%1:%2:%3").arg(seconds / 3600, 2, 10, QChar('0'))
        .arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0')));
    metricsAnimation_.stop();
    previous_ = displayed_;
    target_ = server_.state() == DemoServer::State::Online ? server_.samples().back() : DemoServer::Sample{0, 0};
    if (animated_ && isVisible() && (previous_.cpu != target_.cpu || previous_.memory != target_.memory))
        metricsAnimation_.start();
    else
        setResourceValues(target_.cpu, target_.memory);
    graph_->setSamples(server_.samples());
}

void Dashboard::setResourceValues(double cpu, double memory)
{
    displayed_ = {cpu, memory};
    metricValues_[1]->setText(QString::number(qRound(cpu)) + "%");
    metricValues_[2]->setText(tr("%1 GB").arg(memory, 0, 'f', 1));
    meters_[0]->setValue(qRound(cpu * 10));
    meters_[1]->setValue(qRound(memory * 250));
}

ConsolePanel::ConsolePanel(DemoServer &server, bool compact, QWidget *parent)
    : QWidget(parent), server_(server)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *frame = panel("consoleCard");
    auto *column = new QVBoxLayout(frame);
    column->setContentsMargins(12, 9, 12, 7);
    column->setSpacing(5);
    output_ = new QPlainTextEdit;
    output_->setObjectName("consoleOutput");
    output_->setAccessibleName(tr("Demo console output"));
    output_->setReadOnly(true);
    output_->setLineWrapMode(QPlainTextEdit::NoWrap);
    output_->setMaximumBlockCount(compact ? 60 : 500);
    if (compact)
        output_->setFixedHeight(86);
    column->addWidget(output_, 1);
    auto *separator = panel("rule");
    separator->setFixedHeight(1);
    column->addWidget(separator);
    auto *row = new QHBoxLayout;
    row->addWidget(label(QStringLiteral("›"), "muted"));
    command_ = new QLineEdit;
    command_->setObjectName("consoleCommand");
    command_->setAccessibleName(tr("Demo server command"));
    command_->setMaxLength(512);
    row->addWidget(command_, 1);
    send_ = iconButton("send", tr("Submit demo command"), theme_.accent);
    send_->setFixedSize(29, 27);
    row->addWidget(send_);
    column->addLayout(row);
    layout->addWidget(frame);
    const auto submit = [this] {
        server_.submitCommand(command_->text());
        command_->clear();
    };
    connect(send_, &QToolButton::clicked, this, submit);
    connect(command_, &QLineEdit::returnPressed, this, submit);
    connect(&server_, &DemoServer::stateChanged, this, &ConsolePanel::updateInput);
    connect(&server_, &DemoServer::logAdded, this, [this] { append(server_.logs().back()); });
    setAppearance(theme_);
    updateInput();
}

void ConsolePanel::setAppearance(const Theme &theme)
{
    theme_ = theme;
    send_->setIcon(interfaceIcon("send", theme.accent));
    output_->clear();
    for (const auto &line : server_.logs())
        append(line);
}

void ConsolePanel::append(const DemoServer::Log &line)
{
    auto *scroll = output_->verticalScrollBar();
    const bool follow = scroll->value() == scroll->maximum();
    QTextCursor cursor(output_->document());
    cursor.movePosition(QTextCursor::End);
    if (!output_->document()->isEmpty())
        cursor.insertBlock();
    QTextCharFormat format;
    format.setForeground(theme_.muted);
    cursor.insertText(QStringLiteral("[%1]  ").arg(line.timestamp), format);
    format.setForeground(line.level == "WARN" ? theme_.warning
        : (line.level == "CMD" ? theme_.accent : theme_.info));
    cursor.insertText(QStringLiteral("[%1]  ").arg(line.level), format);
    format.setForeground(theme_.text);
    cursor.insertText(line.message, format);
    if (follow)
        scroll->setValue(scroll->maximum());
}

void ConsolePanel::updateInput()
{
    const bool online = server_.state() == DemoServer::State::Online;
    command_->setEnabled(online);
    send_->setEnabled(online);
    command_->setPlaceholderText(online ? tr("Enter a demo server command…") : tr("Demo server is offline"));
}
