#include "ui/pages/Dashboard.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/PerformanceGraph.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QScrollBar>
#include <QTextBlock>
#include <QToolButton>

namespace {
const QStringList metricIconNames{"players", "cpu", "memory", "clock"};
}

QColor serverStatusColor(ServerProcess::State state, const Theme &theme)
{
    if (state == ServerProcess::State::Online)
        return theme.accent;
    if (state == ServerProcess::State::Error || state == ServerProcess::State::Crashed)
        return theme.error;
    return transitionalStatus(state) ? theme.warning : theme.muted;
}

bool transitionalStatus(ServerProcess::State state)
{
    return state == ServerProcess::State::Installing || state == ServerProcess::State::Starting
        || state == ServerProcess::State::Stopping || state == ServerProcess::State::Restarting;
}

Dashboard::Dashboard(QWidget *parent) : QWidget(parent)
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
    versions_ = label({}, "caption");
    heading->addWidget(versions_, 0, Qt::AlignTop);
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
    name_ = label({}, "serverName");
    name_->setWordWrap(true);
    address_ = label({}, "caption");
    nameColumn->addWidget(name_);
    nameColumn->addWidget(address_);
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
    connect(actions_[0], &QPushButton::clicked, this, [this] { if (server_) server_->start(); });
    connect(actions_[1], &QPushButton::clicked, this, [this] { if (server_) server_->stop(); });
    connect(actions_[2], &QPushButton::clicked, this, [this] { if (server_) server_->restart(); });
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
    performanceTitle->addWidget(label(tr("Resource monitoring"), "caption"));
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
    console_ = new ConsolePanel(true);
    layout->addWidget(console_);

    updateStatus();
}

void Dashboard::setServer(ServerProcess *server)
{
    if (server_ != server) {
        if (server_)
            disconnect(server_, nullptr, this, nullptr);
        server_ = server;
        console_->setServer(server);
        if (server) {
            connect(server, &ServerProcess::stateChanged, this, &Dashboard::updateStatus);
            connect(server, &ServerProcess::tick, this, &Dashboard::updateMetrics);
            connect(server, &ServerProcess::metadataChanged, this, &Dashboard::updateStatus);
        }
    }
    updateStatus();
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
    updateStatus();
}

void Dashboard::updateStatus()
{
    const auto state = server_ ? server_->state() : ServerProcess::State::Offline;
    const QColor color = serverStatusColor(state, theme_);
    dot_->setStatus(color, animated_ && transitionalStatus(state));
    status_->setText(server_ ? server_->status() : tr("Offline"));
    status_->setToolTip(server_ ? server_->detail() : QString{});
    status_->setStyleSheet(QString("color: %1; font-weight:650;").arg(color.name()));
    actions_[0]->setEnabled(server_ && server_->canStart());
    actions_[1]->setEnabled(server_ && (server_->canStop() || (state == ServerProcess::State::Error && server_->running())));
    actions_[2]->setEnabled(server_ && server_->canRestart());
    actions_[3]->setEnabled(server_ && server_->running());
    name_->setText(server_ ? server_->definition().name : tr("No server selected"));
    address_->setText(server_ ? server_->definition().addressWithPort()
        : tr("Create or import a server in Servers."));
    versions_->setText(server_ ? versionSummary(server_->definition()) : QString{});
    const QPixmap custom(server_ ? server_->definition().icon : QString{});
    const QSize iconSize(24, 24);
    serverIcon_->setPixmap(custom.isNull() ? interfaceIcon("servers", theme_.accent).pixmap(iconSize, devicePixelRatioF())
        : custom.scaled(iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    updateMetrics();
}

void Dashboard::updateMetrics()
{
    for (int i = 0; i < 3; ++i)
        metricValues_[i]->setText(tr("—"));
    metricValues_[3]->setText(server_ && server_->uptime() > 0 ? formatUptime(server_->uptime()) : tr("—"));
}

ConsolePanel::ConsolePanel(bool compact, QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *frame = panel("consoleCard");
    auto *column = new QVBoxLayout(frame);
    column->setContentsMargins(12, 9, 12, 7);
    column->setSpacing(5);
    output_ = new QPlainTextEdit;
    output_->setObjectName("consoleOutput");
    output_->setAccessibleName(tr("Server console output"));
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
    command_->setAccessibleName(tr("Server command"));
    command_->setMaxLength(512);
    row->addWidget(command_, 1);
    send_ = iconButton("send", tr("Submit server command"), theme_.accent);
    send_->setFixedSize(29, 27);
    row->addWidget(send_);
    column->addLayout(row);
    layout->addWidget(frame);
    const auto submit = [this] {
        const QPointer<ServerProcess> target(server_);
        const auto text = command_->text().trimmed();
        const auto forward = [this, target, text] {
            if (target && target == server_ && target->submitCommand(text))
                command_->clear();
        };
        if (target && destructiveCommand(text.startsWith('/') ? text.mid(1) : text)) {
            auto *confirm = new QMessageBox(QMessageBox::Warning, tr("Confirm command"),
                tr("Run this command on %1?").arg(target->definition().name),
                QMessageBox::Yes | QMessageBox::Cancel, this);
            confirm->setTextFormat(Qt::PlainText);
            confirm->setDefaultButton(QMessageBox::Cancel);
            confirm->setAttribute(Qt::WA_DeleteOnClose);
            connect(confirm, &QMessageBox::finished, this, [forward](int result) {
                if (result == QMessageBox::Yes) forward();
            });
            confirm->open();
        } else {
            forward();
        }
    };
    connect(send_, &QToolButton::clicked, this, submit);
    connect(command_, &QLineEdit::returnPressed, this, submit);
    setAppearance(theme_);
    updateInput();
}

void ConsolePanel::setServer(ServerProcess *server)
{
    if (server_ == server)
        return;
    if (server_)
        disconnect(server_, nullptr, this, nullptr);
    server_ = server;
    command_->clear();
    if (server) {
        connect(server, &ServerProcess::stateChanged, this, &ConsolePanel::updateInput);
        connect(server, &ServerProcess::logsChanged, this, &ConsolePanel::flushLogs);
    }
    setAppearance(theme_);
    updateInput();
}

void ConsolePanel::setAppearance(const Theme &theme)
{
    theme_ = theme;
    send_->setIcon(interfaceIcon("send", theme.accent));
    output_->clear();
    lastSequence_ = 0;
    flushLogs();
}

void ConsolePanel::flushLogs()
{
    if (!server_ || !isVisible() || server_->logs().empty() || lastSequence_ == server_->sequence())
        return;
    auto *scroll = output_->verticalScrollBar();
    const bool follow = scroll->value() == scroll->maximum();
    const auto &logs = server_->logs();
    const auto first = logs.front()->sequence;
    const auto lower = qMax(lastSequence_ + 1, (logs.end() - qMin(qsizetype(logs.size()), qsizetype(60)))->get()->sequence);
    QTextCursor cursor(output_->document());
    cursor.movePosition(QTextCursor::End);
    cursor.beginEditBlock();
    for (auto id = lower; id <= server_->sequence(); ++id) {
        const auto &line = *logs[static_cast<std::size_t>(id - first)];
        if (!output_->document()->isEmpty())
            cursor.insertBlock();
        QTextCharFormat format;
        format.setForeground(theme_.muted);
        cursor.insertText(QStringLiteral("[%1]  ").arg(line.time.toString("HH:mm:ss")), format);
        const bool error = line.level == LogLevel::Error || line.level == LogLevel::Fatal;
        format.setForeground(error ? theme_.error : (line.level == LogLevel::Warning ? theme_.warning : theme_.accent));
        cursor.insertText(QStringLiteral("[%1]  ").arg(levelName(line.level)), format);
        format.setForeground(theme_.text);
        cursor.insertText(line.message.left(1024), format);
        lastSequence_ = id;
    }
    cursor.endEditBlock();
    if (follow)
        scroll->setValue(scroll->maximum());
}

void ConsolePanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    flushLogs();
}

void ConsolePanel::updateInput()
{
    const bool online = server_ && server_->state() == ServerProcess::State::Online;
    command_->setEnabled(online);
    send_->setEnabled(online);
    command_->setPlaceholderText(online ? tr("Enter a server command…") : tr("Commands are available when the server is online"));
}
