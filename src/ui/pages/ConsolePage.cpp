#include "ui/pages/ConsolePage.hpp"
#include "console/LogExport.hpp"
#include "services/CommandSchema.hpp"
#include "services/Gamerules.hpp"
#include "ui/components/Controls.hpp"
#include "ui/pages/Dashboard.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/TypographyManager.hpp"
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPropertyAnimation>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QStringListModel>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

namespace {
class CommandCompleter final : public QCompleter {
public:
    using QCompleter::QCompleter;
    QStringList splitPath(const QString &path) const override
    {
        return {path.startsWith('/') ? path.mid(1) : path};
    }
    QString pathFromIndex(const QModelIndex &index) const override
    {
        const auto result = QCompleter::pathFromIndex(index);
        const auto *entry = qobject_cast<const QLineEdit *>(widget());
        return entry && entry->text().startsWith('/') && !result.startsWith('/') ? '/' + result : result;
    }
};

const QMap<QString, QString> verifiedCommands{
    {"difficulty", "Change difficulty: peaceful, easy, normal or hard"},
    {"help", "List available commands"},
    {"list", "List connected players"},
    {"say", "Broadcast a message"},
    {"save", "Control dedicated server saves: hold, query or resume"},
    {"stop", "Gracefully stop the dedicated server"},
    {"time", "Change or query world time"},
    {"weather", "Change the weather"}
};

struct Shortcut { QString name, command, icon; bool confirm = false; };

QList<Shortcut> readShortcuts()
{
    QSettings settings;
    if (!settings.contains("console/shortcuts"))
        return {{"List players", "list", "players"}, {"Save status", "save query", "backups"}};
    QList<Shortcut> result;
    for (const auto &value : settings.value("console/shortcuts").toList()) {
        const auto item = value.toMap();
        result.append({item["name"].toString(), item["command"].toString(), item["icon"].toString(), item["confirm"].toBool()});
    }
    return result;
}

void writeShortcuts(const QList<Shortcut> &shortcuts)
{
    QVariantList values;
    for (const auto &item : shortcuts)
        values.append(QVariantMap{{"name", item.name}, {"command", item.command}, {"icon", item.icon}, {"confirm", item.confirm}});
    QSettings().setValue("console/shortcuts", values);
}

bool nearBottom(const QListView *view)
{
    const auto *bar = view->verticalScrollBar();
    return bar->maximum() - bar->value() <= 22;
}

void reveal(QWidget *panel, bool animated)
{
    if (!panel->isHidden())
        return;
    panel->show();
    auto &motion = MotionController::instance();
    if (!animated || !motion.shouldAnimateWidget(panel, MotionController::Scope::Expandable))
        return;
    const int dur = motion.effectiveDuration(design::motion::expandableMs, MotionController::Scope::Expandable);
    if (dur <= 0)
        return;
    const int targetH = qMax(1, panel->sizeHint().height());
    auto *animation = new QPropertyAnimation(panel, "maximumHeight", panel);
    panel->setMaximumHeight(0);
    animation->setDuration(dur);
    animation->setStartValue(0);
    animation->setEndValue(targetH);
    animation->setEasingCurve(motion.effectiveEasing(MotionController::Scope::Expandable));
    QObject::connect(animation, &QPropertyAnimation::finished, panel, [panel] {
        panel->setMaximumHeight(QWIDGETSIZE_MAX);
    });
    motion.trackAnimation(animation);
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}
}

ConsolePage::ConsolePage(ServerManager &manager, QWidget *parent) : QWidget(parent), manager_(manager)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 22, 28, 22);
    layout->setSpacing(10);
    const auto action = [this](const QString &text, const QString &icon = {}, bool primary = false) {
        auto *button = new ActionButton(text, icon, primary);
        buttons_.append(button);
        return button;
    };
    auto *header = new QHBoxLayout;
    header->addWidget(label(tr("Console"), "heading"));
    header->addSpacing(12);
    serverChoice_ = new QComboBox;
    serverChoice_->setObjectName("consoleServer");
    serverChoice_->setAccessibleName(tr("Active server"));
    serverChoice_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    header->addWidget(serverChoice_);
    dot_ = new StatusDot;
    header->addWidget(dot_);
    status_ = label({}, "caption");
    header->addWidget(status_);
    stateBadge_ = new StatusBadge(tr("Offline"), NoticeTone::Muted, this);
    stateBadge_->setObjectName(QStringLiteral("consoleStateBadge"));
    header->addWidget(stateBadge_);
    header->addStretch();
    start_ = action(tr("Start"), "start", true);
    stop_ = action(tr("Stop"), "stop");
    restart_ = action(tr("Restart"), "restart");
    force_ = action(tr("Force stop"), "force");
    for (auto *button : {start_, stop_, restart_, force_})
        header->addWidget(button);
    layout->addLayout(header);
    connect(serverChoice_, &QComboBox::currentIndexChanged, this, [this] {
        if (!restoring_)
            manager_.select(serverChoice_->currentData().toString());
    });
    connect(start_, &QPushButton::clicked, this, [this] { if (server_) server_->start(); });
    connect(stop_, &QPushButton::clicked, this, [this] { if (server_) server_->stop(); });
    connect(restart_, &QPushButton::clicked, this, [this] { if (server_) server_->restart(); });
    connect(force_, &QPushButton::clicked, this, [this] { if (server_ && forceStop) forceStop(server_); });

    auto *toolbar = panel();
    auto *tools = new QHBoxLayout(toolbar);
    tools->setContentsMargins(10, 8, 10, 8);
    severity_ = new QComboBox;
    severity_->setAccessibleName(tr("Log severity"));
    severity_->addItem(tr("All severities"), -1);
    for (int i = 0; i <= static_cast<int>(LogLevel::Unknown); ++i)
        severity_->addItem(levelName(static_cast<LogLevel>(i)), i);
    tools->addWidget(severity_);
    category_ = new QComboBox;
    category_->setAccessibleName(tr("Log category"));
    category_->addItem(tr("All categories"), -1);
    for (int i = 0; i <= static_cast<int>(LogCategory::StandardError); ++i)
        category_->addItem(categoryName(static_cast<LogCategory>(i)), i);
    tools->addWidget(category_);
    auto *searchButton = action(tr("Search"));
    tools->addWidget(searchButton);
    auto *quick = action(tr("Quick filters"));
    auto *quickMenu = new QMenu(quick);
    const auto quickFilter = [this, quickMenu](const QString &caption, int severity, int category) {
        connect(quickMenu->addAction(caption), &QAction::triggered, this, [this, severity, category] {
            severity_->setCurrentIndex(severity_->findData(severity));
            category_->setCurrentIndex(category_->findData(category));
        });
    };
    quickFilter(tr("All"), -1, -1);
    quickFilter(tr("Info"), static_cast<int>(LogLevel::Info), -1);
    quickFilter(tr("Warning"), static_cast<int>(LogLevel::Warning), -1);
    quickFilter(tr("Error"), static_cast<int>(LogLevel::Error), -1);
    quickFilter(tr("Debug"), static_cast<int>(LogLevel::Debug), -1);
    quickFilter(tr("Chat"), -1, static_cast<int>(LogCategory::Chat));
    quickFilter(tr("Plugins"), -1, static_cast<int>(LogCategory::Plugin));
    quickFilter(tr("Commands"), -1, static_cast<int>(LogCategory::Command));
    connect(quick, &QPushButton::clicked, quickMenu, [quick, quickMenu] {
        quickMenu->popup(quick->mapToGlobal(QPoint(0, quick->height())));
    });
    tools->addWidget(quick);
    resetFilters_ = action(tr("Reset filters"));
    resetFilters_->setObjectName(QStringLiteral("consoleResetFilters"));
    resetFilters_->setVariant(ActionButton::Variant::Subtle);
    resetFilters_->hide();
    connect(resetFilters_, &QPushButton::clicked, this, [this] {
        severity_->setCurrentIndex(0);
        category_->setCurrentIndex(0);
        source_->setCurrentIndex(0);
        timeRange_->setCurrentIndex(0);
        search_->clear();
        plugin_->clear();
        scheduleSearch();
    });
    tools->addWidget(resetFilters_);
    tools->addStretch();
    follow_ = new QCheckBox(tr("Auto-scroll"));
    tools->addWidget(follow_);
    pause_ = action(tr("Pause"));
    pause_->setObjectName("consolePause");
    auto *clear = action(tr("Clear"));
    tools->addWidget(pause_);
    tools->addWidget(clear);
    auto *more = action(tr("Actions"));
    auto *actions = new QMenu(more);
    connect(more, &QPushButton::clicked, actions, [more, actions] {
        actions->popup(more->mapToGlobal(QPoint(0, more->height())));
    });
    connect(actions->addAction(tr("Export logs…")), &QAction::triggered, this, &ConsolePage::startExport);
    connect(actions->addAction(tr("Full-screen console")), &QAction::triggered, this, [this] { if (fullScreen) fullScreen(); });
    connect(actions->addAction(tr("Console settings")), &QAction::triggered, this, [this] { if (openSettings) openSettings(); });
    connect(actions->addAction(tr("Search command history…")), &QAction::triggered, this, &ConsolePage::searchHistory);
    connect(actions->addAction(tr("Clear command history")), &QAction::triggered, this, [this] {
        history().clear();
        QSettings().remove("console/history/" + (preferences_.sharedHistory ? QStringLiteral("shared") : key()));
        historyIndex_ = -1;
        report(tr("Command history cleared."));
    });
    connect(actions->addAction(tr("Edit command shortcuts…")), &QAction::triggered, this, &ConsolePage::shortcuts);
    connect(actions->addAction(tr("Open archived log folder")), &QAction::triggered, this, [this] {
        if (server_ && !QDesktopServices::openUrl(QUrl::fromLocalFile(server_->logDirectory())))
            report(tr("No archived log folder is available."));
    });
    tools->addWidget(more);
    layout->addWidget(toolbar);

    searchBar_ = panel();
    auto *searchColumn = new QVBoxLayout(searchBar_);
    searchColumn->setContentsMargins(10, 7, 10, 7);
    auto *searchRow = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setObjectName("consoleSearch");
    search_->setPlaceholderText(tr("Search retained logs"));
    search_->setMaxLength(1000);
    searchRow->addWidget(search_, 1);
    case_ = new QCheckBox(tr("Case"));
    whole_ = new QCheckBox(tr("Whole word"));
    regex_ = new QCheckBox(tr("Regex"));
    regex_->setObjectName("consoleRegex");
    for (auto *check : {case_, whole_, regex_})
        searchRow->addWidget(check);
    auto *previous = action(tr("Previous"));
    auto *next = action(tr("Next"));
    auto *reset = action(tr("Clear search"));
    for (auto *button : {previous, next, reset})
        searchRow->addWidget(button);
    searchColumn->addLayout(searchRow);
    auto *detail = new QHBoxLayout;
    source_ = new QComboBox;
    source_->setAccessibleName(tr("Output source"));
    source_->addItem(tr("All sources"), QString{});
    source_->addItem(tr("Standard output"), "OUT");
    source_->addItem(tr("Standard error"), "ERR");
    source_->addItem(tr("Commands"), "CMD");
    source_->addItem(tr("Installation"), "INSTALL");
    source_->addItem(tr("Manager"), "MANAGER");
    detail->addWidget(source_);
    timeRange_ = new QComboBox;
    timeRange_->setAccessibleName(tr("Log time range"));
    timeRange_->addItem(tr("All times"), 0);
    timeRange_->addItem(tr("Last 5 minutes"), 5);
    timeRange_->addItem(tr("Last 30 minutes"), 30);
    timeRange_->addItem(tr("Last hour"), 60);
    detail->addWidget(timeRange_);
    plugin_ = new QLineEdit;
    plugin_->setPlaceholderText(tr("Filter by plugin"));
    plugin_->setMaxLength(80);
    detail->addWidget(plugin_, 1);
    searchStatus_ = label({}, "caption");
    detail->addWidget(searchStatus_);
    searchColumn->addLayout(detail);
    searchBar_->hide();
    layout->addWidget(searchBar_);
    const auto focusSearch = [this] {
        reveal(searchBar_, animated_);
        if (animated_ && MotionController::instance().shouldAnimateWidget(searchBar_, MotionController::Scope::MicroInteraction))
            AnimationEngine::instance().fade(searchBar_, 0.65, 1.0, MotionController::Scope::MicroInteraction, 150, QStringLiteral("consoleSearchReveal"));
        search_->setFocus();
        search_->selectAll();
    };
    connect(searchButton, &QPushButton::clicked, this, [this, focusSearch] {
        if (searchBar_->isHidden()) focusSearch();
        else searchBar_->hide();
    });
    connect(previous, &QPushButton::clicked, this, [this] { moveMatch(-1); });
    connect(next, &QPushButton::clicked, this, [this] { moveMatch(1); });
    connect(reset, &QPushButton::clicked, search_, &QLineEdit::clear);
    connect(search_, &QLineEdit::returnPressed, this, [this] { moveMatch(1); });
    for (auto *combo : {severity_, category_, source_, timeRange_})
        connect(combo, &QComboBox::currentIndexChanged, this, &ConsolePage::scheduleSearch);
    for (auto *check : {case_, whole_, regex_})
        connect(check, &QCheckBox::toggled, this, &ConsolePage::scheduleSearch);
    for (auto *edit : {search_, plugin_})
        connect(edit, &QLineEdit::textChanged, this, &ConsolePage::scheduleSearch);

    auto *frame = panel("consoleCard");
    auto *terminal = new QVBoxLayout(frame);
    terminal->setContentsMargins(4, 6, 4, 5);
    terminal->setSpacing(4);
    model_ = new ConsoleModel(this);
    output_ = new QListView;
    output_->setObjectName("consoleOutput");
    output_->setAccessibleName(tr("Live server logs"));
    output_->setModel(model_);
    output_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    output_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    output_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    output_->setResizeMode(QListView::Adjust);
    output_->setLayoutMode(QListView::Batched);
    output_->setBatchSize(512);
    output_->setContextMenuPolicy(Qt::CustomContextMenu);
    delegate_ = new ConsoleDelegate(output_);
    output_->setItemDelegate(delegate_);
    terminal->addWidget(output_, 1);
    connect(output_, &QListView::doubleClicked, this, [this](const QModelIndex &index) { showEntry(index.row()); });
    connect(output_, &QListView::customContextMenuRequested, this, [this](const QPoint &point) {
        auto *menu = new QMenu(output_);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        connect(menu->addAction(tr("Copy selected entries")), &QAction::triggered, this, &ConsolePage::copySelection);
        const int row = output_->indexAt(point).row();
        connect(menu->addAction(tr("View and select text")), &QAction::triggered, this, [this, row] { showEntry(row); });
        menu->popup(output_->viewport()->mapToGlobal(point));
    });
    connect(output_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (!autoMoving_ && server_ && !viewState().paused && nearBottom(output_)) {
            viewState().seen = server_->sequence();
            updateStats();
        }
    });
    auto *entry = new QHBoxLayout;
    entry->setContentsMargins(8, 0, 5, 0);
    entry->addWidget(label(QStringLiteral("›"), "muted"));
    command_ = new QLineEdit;
    command_->setObjectName("consoleCommand");
    command_->setAccessibleName(tr("Server command"));
    command_->setMaxLength(4096);
    command_->installEventFilter(this);
    entry->addWidget(command_, 1);
    send_ = iconButton("send", tr("Send command"), theme_.accent);
    entry->addWidget(send_);
    terminal->addLayout(entry);
    layout->addWidget(frame, 1);
    suggestions_ = new QStringListModel(this);
    completion_ = new CommandCompleter(suggestions_, this);
    completion_->setCaseSensitivity(Qt::CaseInsensitive);
    completion_->setMaxVisibleItems(8);
    completion_->setCompletionMode(QCompleter::PopupCompletion);
    command_->setCompleter(completion_);
    connect(command_, &QLineEdit::textEdited, this, [this](const QString &value) {
        historyIndex_ = -1;
        controls::setValidationState(command_, {});
        updateSuggestions(value, true);
    });
    connect(command_, &QLineEdit::returnPressed, this, [this] { submit(command_->text()); });
    connect(send_, &QToolButton::clicked, this, [this] { submit(command_->text()); });

    auto *footer = new QHBoxLayout;
    stats_ = label({}, "caption");
    footer->addWidget(stats_, 1);
    latest_ = action(tr("Jump to latest"), "send");
    latest_->setObjectName("consoleLatest");
    footer->addWidget(latest_);
    exportButton_ = action(tr("Export"));
    footer->addWidget(exportButton_);
    auto *shortcutButton = action(tr("Shortcuts"));
    footer->addWidget(shortcutButton);
    layout->addLayout(footer);
    shortcutBar_ = panel();
    new QHBoxLayout(shortcutBar_);
    shortcutBar_->hide();
    layout->addWidget(shortcutBar_);
    connect(shortcutButton, &QPushButton::clicked, this, [this] {
        if (shortcutBar_->isHidden()) reveal(shortcutBar_, animated_);
        else shortcutBar_->hide();
    });
    refreshShortcuts();
    connect(exportButton_, &QPushButton::clicked, this, &ConsolePage::startExport);
    connect(latest_, &QPushButton::clicked, this, &ConsolePage::jumpToLatest);
    connect(clear, &QPushButton::clicked, this, &ConsolePage::clearVisible);
    connect(pause_, &QPushButton::clicked, this, [this] {
        if (!server_)
            return;
        auto &state = viewState();
        state.paused = !state.paused;
        pause_->setText(state.paused ? tr("Resume") : tr("Pause"));
        if (state.paused) {
            ++revision_;
            debounce_.stop();
            if (cancelSearch_) cancelSearch_->store(true);
        } else {
            scheduleSearch();
        }
        updateStats();
    });
    connect(follow_, &QCheckBox::toggled, this, [this](bool on) {
        if (!restoring_)
            viewState().follow = on;
    });

    const auto shortcut = [this](const QKeySequence &keys, std::function<void()> run) {
        auto *key = new QShortcut(keys, this);
        key->setContext(Qt::WidgetWithChildrenShortcut);
        connect(key, &QShortcut::activated, this, std::move(run));
    };
    shortcut(QKeySequence::Find, focusSearch);
    shortcut(QKeySequence("Ctrl+L"), [this] { clearVisible(); });
    shortcut(QKeySequence("Ctrl+Shift+S"), [this] { startExport(); });
    shortcut(QKeySequence("F11"), [this] { if (fullScreen) fullScreen(); });
    shortcut(QKeySequence("Ctrl++"), [this] { adjustFont(1); });
    shortcut(QKeySequence("Ctrl+-"), [this] { adjustFont(-1); });
    shortcut(QKeySequence("Ctrl+0"), [this] { adjustFont(0); });
    shortcut(QKeySequence("Escape"), [this] {
        if (completion_->popup()->isVisible()) completion_->popup()->hide();
        else if (searchBar_->isVisible()) searchBar_->hide();
    });
    auto *copy = new QShortcut(QKeySequence::Copy, output_);
    copy->setContext(Qt::WidgetShortcut);
    connect(copy, &QShortcut::activated, this, &ConsolePage::copySelection);
    debounce_.setSingleShot(true);
    debounce_.setInterval(145);
    connect(&debounce_, &QTimer::timeout, this, &ConsolePage::findMatches);
    catchUp_.setSingleShot(true);
    connect(&catchUp_, &QTimer::timeout, this, &ConsolePage::updateBatch);
    connect(&watcher_, &QFutureWatcher<SearchResult>::finished, this, &ConsolePage::finishSearch);
    connect(&exportWatcher_, &QFutureWatcher<QString>::finished, this, [this] {
        exportButton_->setEnabled(true);
        exportButton_->setText(tr("Export"));
        const auto error = exportWatcher_.result();
        report(error.isEmpty() ? tr("Console logs exported.") : error);
    });
    statusTimer_.setInterval(1000);
    connect(&statusTimer_, &QTimer::timeout, this, [this] {
        refreshServers();
        updateStatus();
        updateStats();
        if (server_ && viewState().query.minutes > 0 && !viewState().paused) {
            const auto now = QDateTime::currentDateTime();
            quint64 first = 0;
            for (const auto &log : model_->entries()) {
                if (log->time.secsTo(now) <= viewState().query.minutes * 60)
                    break;
                first = log->sequence + 1;
            }
            if (first)
                model_->expire(first);
        }
    });
    connect(&manager_, &ServerManager::changed, this, &ConsolePage::refreshServers);
    connect(&manager_, &ServerManager::activeChanged, this, &ConsolePage::switchServer);
    setAppearance(theme_, true);
    switchServer();
}

ConsolePage::~ConsolePage()
{
    if (cancelSearch_) cancelSearch_->store(true);
    if (cancelExport_) cancelExport_->store(true);
}

QString ConsolePage::key() const { return server_ ? server_->definition().id : QString{}; }

ConsolePage::ViewState &ConsolePage::viewState()
{
    const auto id = key();
    auto it = sessions_.find(id);
    if (it == sessions_.end()) {
        ViewState state;
        state.follow = preferences_.follow;
        it = sessions_.insert(id, state);
    }
    return it.value();
}

void ConsolePage::refreshServers()
{
    const auto saved = restoring_;
    restoring_ = true;
    auto servers = manager_.servers();
    std::ranges::sort(servers, [](const ServerProcess *a, const ServerProcess *b) {
        return QString::localeAwareCompare(a->definition().name, b->definition().name) < 0;
    });
    if (serverChoice_->count() != servers.size())
        serverChoice_->clear();
    for (qsizetype i = 0; i < servers.size(); ++i) {
        const auto *server = servers[i];
        const auto &definition = server->definition();
        const auto state = sessions_.constFind(definition.id);
        const quint64 seen = state == sessions_.cend() ? 0 : state->seen;
        const auto unread = server == server_.data() ? 0 : server->sequence() - qMin(seen, server->sequence());
        const auto title = tr("%1 · %2").arg(definition.name, server->status())
            + (unread ? tr(" (%1 new)").arg(unread) : QString{});
        if (i == serverChoice_->count())
            serverChoice_->addItem(title, definition.id);
        else {
            if (serverChoice_->itemText(i) != title)
                serverChoice_->setItemText(i, title);
            if (serverChoice_->itemData(i).toString() != definition.id)
                serverChoice_->setItemData(i, definition.id);
        }
    }
    serverChoice_->setPlaceholderText(tr("No server selected"));
    serverChoice_->setCurrentIndex(serverChoice_->findData(key()));
    restoring_ = saved;
}

void ConsolePage::switchServer()
{
    if (server_) {
        if (const auto anchor = model_->at(output_->indexAt(QPoint(1, 1)).row()))
            viewState().anchor = nearBottom(output_) ? 0 : anchor->sequence;
        viewState().draft = command_->text();
        disconnect(server_, nullptr, this, nullptr);
    }
    server_ = manager_.active();
    restoring_ = true;
    const auto state = viewState();
    severity_->setCurrentIndex(severity_->findData(state.query.severity));
    category_->setCurrentIndex(category_->findData(state.query.category));
    source_->setCurrentIndex(source_->findData(state.query.source));
    timeRange_->setCurrentIndex(timeRange_->findData(state.query.minutes));
    search_->setText(state.query.text);
    plugin_->setText(state.query.plugin);
    case_->setChecked(state.query.sensitive);
    whole_->setChecked(state.query.wholeWord);
    regex_->setChecked(state.query.regex);
    follow_->setChecked(state.follow);
    pause_->setText(state.paused ? tr("Resume") : tr("Pause"));
    command_->setText(state.draft);
    historyIndex_ = -1;
    if (completion_) completion_->popup()->hide();
    restoring_ = false;
    last_ = 0;
    model_->replace({});
    refreshServers();
    updateStatus();
    if (server_) {
        connect(server_, &ServerProcess::logsChanged, this, &ConsolePage::updateBatch);
        connect(server_, &ServerProcess::stateChanged, this, &ConsolePage::updateStatus);
        connect(server_, &ServerProcess::tick, this, &ConsolePage::updateStatus);
    }
    scheduleSearch();
}

void ConsolePage::updateStatus()
{
    const auto state = server_ ? server_->state() : ServerProcess::State::Offline;
    const bool online = state == ServerProcess::State::Online;
    dot_->setStatus(serverStatusColor(state, theme_), animated_ && transitionalStatus(state));
    QString text = server_ ? server_->status() : tr("Offline");
    if (online)
        text += QStringLiteral(" · ") + formatUptime(server_->uptime());
    status_->setText(text);
    if (server_)
        status_->setToolTip(tr("Local process. PID %1. %2").arg(server_->pid()).arg(server_->detail()));
    else
        status_->setToolTip({});
    start_->setEnabled(server_ && server_->canStart());
    stop_->setEnabled(server_ && (server_->canStop() || (server_->running() && state == ServerProcess::State::Error)));
    restart_->setEnabled(server_ && server_->canRestart());
    force_->setEnabled(server_ && server_->running());
    command_->setEnabled(online);
    send_->setEnabled(online);
    command_->setPlaceholderText(online ? tr("Enter an Endstone command") : tr("Commands are available when the server is online"));
    pause_->setEnabled(server_);
    if (stateBadge_) {
        const bool paused = server_ && viewState().paused;
        int activeFilters = 0;
        if (severity_->currentData().toInt() >= 0) ++activeFilters;
        if (category_->currentData().toInt() >= 0) ++activeFilters;
        if (source_ && !source_->currentData().toString().isEmpty()) ++activeFilters;
        if (timeRange_ && timeRange_->currentData().toInt() > 0) ++activeFilters;
        if (search_ && !search_->text().trimmed().isEmpty()) ++activeFilters;
        if (plugin_ && !plugin_->text().trimmed().isEmpty()) ++activeFilters;
        if (resetFilters_) {
            resetFilters_->setVisible(activeFilters > 0);
            if (activeFilters > 0)
                resetFilters_->setText(tr("Reset (%1)").arg(activeFilters));
        }
        if (paused) stateBadge_->setBadge(tr("Paused"), NoticeTone::Warning);
        else if (activeFilters > 0) stateBadge_->setBadge(tr("Filtered (%1)").arg(activeFilters), NoticeTone::Info);
        else if (online) stateBadge_->setBadge(tr("Live"), NoticeTone::Accent);
        else if (state == ServerProcess::State::Crashed || state == ServerProcess::State::Error)
            stateBadge_->setBadge(server_->status(), NoticeTone::Error);
        else stateBadge_->setBadge(server_ ? server_->status() : tr("Offline"), NoticeTone::Muted);
        stateBadge_->setAppearance(theme_);
    }
}

void ConsolePage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    for (auto *button : buttons_)
        button->setAppearance(theme, animated);
    if (stateBadge_) stateBadge_->setAppearance(theme);
    send_->setIcon(interfaceIcon("send", theme.accent));
    reloadPreferences();
    updateStatus();
}

void ConsolePage::reloadPreferences()
{
    preferences_ = ConsolePreferences::load();
    delegate_->preferences = preferences_;
    delegate_->theme = theme_;
    auto &typo = TypographyManager::instance();
    QFont font;
    if (preferences_.font.isEmpty()) {
        font = typo.effectiveConsoleFont(typo.preferences());
        font.setPixelSize(qBound(design::typography::minConsoleSize, preferences_.fontSize, design::typography::maxConsoleSize));
    } else {
        font.setFamilies(typo.fallbackFamiliesFor(preferences_.font, true));
        font.setPixelSize(qBound(design::typography::minConsoleSize, preferences_.fontSize, design::typography::maxConsoleSize));
    }
    delegate_->consoleFont = font;
    command_->setFont(font);
    output_->setUniformItemSizes(!preferences_.wrap);
    output_->doItemsLayout();
    output_->viewport()->update();
}

void ConsolePage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    statusTimer_.start();
    updateBatch();
    if (server_ && !viewState().paused)
        scheduleSearch();
}

void ConsolePage::hideEvent(QHideEvent *event)
{
    statusTimer_.stop();
    debounce_.stop();
    catchUp_.stop();
    if (cancelSearch_) cancelSearch_->store(true);
    ++revision_;
    QWidget::hideEvent(event);
}

void ConsolePage::scheduleSearch()
{
    if (restoring_)
        return;
    ++revision_;
    if (cancelSearch_) cancelSearch_->store(true);
    auto &query = viewState().query;
    query.severity = severity_->currentData().toInt();
    query.category = category_->currentData().toInt();
    query.source = source_->currentData().toString();
    query.plugin = plugin_->text();
    query.minutes = timeRange_->currentData().toInt();
    query.text = search_->text();
    query.sensitive = case_->isChecked();
    query.wholeWord = whole_->isChecked();
    query.regex = regex_->isChecked();
    matchRow_ = -1;
    updateStatus();
    if (isVisible())
        debounce_.start();
}

void ConsolePage::findMatches()
{
    if (!isVisible() || watcher_.isRunning())
        return;
    auto &state = viewState();
    const auto error = state.query.prepare();
    if (!error.isEmpty()) {
        searchStatus_->setText(tr("Invalid search"));
        searchStatus_->setToolTip(error);
        return;
    }
    searchStatus_->setToolTip({});
    if (!server_) {
        updateStats();
        return;
    }
    if (state.paused && last_ != 0)
        return;
    const auto snapshot = server_->logs();
    const auto now = QDateTime::currentDateTime();
    const auto query = state.query;
    const auto revision = revision_;
    const auto cutoff = state.cleared;
    const auto latest = server_->sequence();
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    cancelSearch_ = cancel;
    searchStatus_->setText(tr("Searching…"));
    watcher_.setFuture(QtConcurrent::run([snapshot, now, query, revision, latest, cutoff, cancel] {
        SearchResult result;
        result.last = latest;
        result.revision = revision;
        for (const auto &entry : snapshot) {
            if (cancel->load(std::memory_order_relaxed))
                break;
            if (entry->sequence > cutoff && query.accepts(*entry, now))
                result.entries.push_back(entry);
        }
        return result;
    }));
}

void ConsolePage::finishSearch()
{
    auto result = watcher_.result();
    if (!server_ || !isVisible())
        return;
    if (result.revision != revision_) {
        debounce_.start();
        return;
    }
    auto &state = viewState();
    const auto visible = model_->at(output_->indexAt(QPoint(1, 1)).row());
    const auto anchor = last_ != 0 && visible && !nearBottom(output_) ? visible->sequence : state.anchor;
    delegate_->query = state.query;
    autoMoving_ = true;
    model_->replace(std::move(result.entries));
    last_ = result.last;
    if (anchor)
        output_->scrollTo(model_->index(model_->rowFor(anchor)), QAbstractItemView::PositionAtTop);
    else if (state.follow && state.query.text.isEmpty() && !state.paused)
        output_->scrollToBottom();
    state.anchor = 0;
    autoMoving_ = false;
    searchStatus_->setText({});
    updateBatch();
}

void ConsolePage::updateBatch()
{
    if (!server_ || !isVisible())
        return;
    auto &state = viewState();
    if (state.paused || watcher_.isRunning() || debounce_.isActive()) {
        updateStats();
        return;
    }
    const auto &retained = server_->logs();
    if (retained.empty()) {
        updateStats();
        return;
    }
    const auto first = retained.front()->sequence;
    const auto start = qMax(qMax(last_, state.cleared) + 1, first);
    const quint64 batch = delegate_->query.regex || delegate_->query.wholeWord ? 400 : 2400;
    const auto end = qMin(server_->sequence(), start + batch - 1);
    const bool following = state.follow && nearBottom(output_) && state.query.text.isEmpty();
    const auto oldTop = model_->at(output_->indexAt(QPoint(1, 1)).row());
    QList<LogPtr> match;
    const auto now = QDateTime::currentDateTime();
    for (quint64 id = start; id <= end; ++id) {
        const auto &entry = retained[static_cast<std::size_t>(id - first)];
        if (delegate_->query.accepts(*entry, now))
            match.append(entry);
    }
    autoMoving_ = true;
    model_->expire(first);
    model_->append(match);
    if (following) {
        if (!match.isEmpty())
            output_->scrollToBottom();
        state.seen = qMax(last_, end);
    } else if (oldTop && oldTop->sequence < first) {
        output_->scrollToTop();
    }
    autoMoving_ = false;
    last_ = qMax(last_, end);
    if (end < server_->sequence() && !catchUp_.isActive())
        catchUp_.start(qMin(preferences_.interval, 12));
    updateStats();
}

void ConsolePage::updateStats()
{
    if (!server_) {
        stats_->setText(tr("Select a server to view its console."));
        latest_->hide();
        return;
    }
    const auto disk = server_->diskStatus();
    const auto &state = viewState();
    const auto unread = server_->sequence() - qMin(state.seen, server_->sequence());
    QString caption = tr("%1 shown · %2 retained · %3 evicted · %4 MiB").arg(model_->rowCount())
        .arg(server_->logs().size()).arg(server_->evicted()).arg(server_->logBytes() / (1024.0 * 1024.0), 0, 'f', 1);
    if (disk.dropped)
        caption += tr(" · %1 disk entries lost").arg(disk.dropped);
    if (server_->captureDrops())
        caption += tr(" · ≥%1 capture entries lost").arg(server_->captureDrops());
    stats_->setText(caption);
    const auto severity = tr("%1 warnings · %2 errors or fatal entries").arg(server_->warnings()).arg(server_->errors());
    stats_->setToolTip(disk.error.isEmpty() ? severity : severity + '\n' + disk.error);
    latest_->setVisible(unread > 0 && (state.paused || !nearBottom(output_) || !state.follow));
    latest_->setText(tr("Jump to latest · %1").arg(unread));
    if (!state.query.text.isEmpty() && searchStatus_->toolTip().isEmpty() && !watcher_.isRunning())
        searchStatus_->setText(tr("%1 matching rows").arg(model_->rowCount()));
}

void ConsolePage::jumpToLatest()
{
    if (!server_) return;
    auto &state = viewState();
    state.paused = false;
    pause_->setText(tr("Pause"));
    if (last_ < server_->sequence())
        scheduleSearch();
    output_->scrollToBottom();
    state.seen = server_->sequence();
    updateStats();
}

void ConsolePage::moveMatch(int direction)
{
    if (search_->text().isEmpty() || model_->rowCount() == 0)
        return;
    matchRow_ = matchRow_ < 0 ? (direction > 0 ? 0 : model_->rowCount() - 1)
        : (matchRow_ + direction + model_->rowCount()) % model_->rowCount();
    const auto index = model_->index(matchRow_);
    output_->setCurrentIndex(index);
    output_->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void ConsolePage::clearVisible()
{
    if (!server_) return;
    viewState().cleared = server_->sequence();
    viewState().seen = server_->sequence();
    model_->replace({});
    scheduleSearch();
    updateStats();
}

void ConsolePage::copySelection()
{
    auto rows = output_->selectionModel()->selectedRows();
    std::ranges::sort(rows, {}, &QModelIndex::row);
    QStringList lines;
    for (const auto &row : rows) {
        const auto entry = model_->at(row.row());
        if (entry)
            lines.append(entry->message);
    }
    if (!lines.isEmpty())
        QApplication::clipboard()->setText(lines.join('\n'));
}

void ConsolePage::showEntry(int row)
{
    const auto entry = model_->at(row);
    if (!entry) return;
    auto *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Log entry"));
    dialog->resize(710, 280);
    auto *layout = new QVBoxLayout(dialog);
    layout->addWidget(label(tr("%1 · %2 · %3").arg(entry->time.toString("HH:mm:ss.zzz"), levelName(entry->level),
        categoryName(entry->category)), "caption"));
    auto *text = new QPlainTextEdit(entry->message);
    text->setReadOnly(true);
    text->setFont(delegate_->consoleFont);
    layout->addWidget(text);
    dialog->open();
}

void ConsolePage::startExport()
{
    if (!server_ || exportWatcher_.isRunning())
        return;
    const QPointer<ServerProcess> target(server_);
    const QStringList scopes{tr("All retained logs"), tr("Filtered view"), tr("Selected entries"),
                             tr("Current server session"), tr("Archived log file")};
    bool accepted = false;
    const auto scope = QInputDialog::getItem(this, tr("Export logs"), tr("Entries"), scopes, 0, false, &accepted);
    if (!accepted || !target || target != server_)
        return;
    const auto run = [this](std::function<QString()> task) {
        exportButton_->setText(tr("Exporting…"));
        exportButton_->setEnabled(false);
        auto *progress = new QProgressDialog(tr("Exporting console logs…"), tr("Cancel"), 0, 0, this);
        progress->setWindowModality(Qt::NonModal);
        progress->setMinimumDuration(300);
        progress->setAttribute(Qt::WA_DeleteOnClose);
        const auto cancel = cancelExport_;
        connect(progress, &QProgressDialog::canceled, this, [cancel] { cancel->store(true); });
        connect(&exportWatcher_, &QFutureWatcher<QString>::finished, progress, &QWidget::close);
        exportWatcher_.setFuture(QtConcurrent::run(std::move(task)));
    };
    if (scope == scopes[4]) {
        const QFileInfo root(target->logDirectory());
        const auto source = QFileDialog::getOpenFileName(this, tr("Select archived log"), root.absoluteFilePath(),
                                                        tr("Manager logs (manager-*.log)"));
        const QFileInfo original(source);
        if (source.isEmpty()) return;
        if (!original.isFile() || original.isSymLink() || !original.fileName().startsWith("manager-")
            || original.dir().canonicalPath() != root.canonicalFilePath()) {
            report(tr("Select an archived manager log for this server."));
            return;
        }
        const auto path = QFileDialog::getSaveFileName(this, tr("Export archived log"),
            original.fileName(), tr("Log (*.log)"));
        if (path.isEmpty()) return;
        cancelExport_ = std::make_shared<std::atomic_bool>(false);
        run([source, path, cancel = cancelExport_] {
            return exportArchive(source, path, [cancel] { return cancel->load(std::memory_order_relaxed); });
        });
        return;
    }
    const auto format = QInputDialog::getItem(this, tr("Export logs"), tr("Content"), {tr("Formatted"), tr("Raw")}, 0, false, &accepted);
    if (!accepted || !target || target != server_) return;
    const auto path = QFileDialog::getSaveFileName(this, tr("Export logs"), "endstone-console.txt",
        tr("Text (*.txt);;Log (*.log);;JSON (*.json);;CSV (*.csv)"));
    if (path.isEmpty() || !target || target != server_) return;
    QList<LogPtr> entries;
    if (scope == scopes[2]) {
        auto rows = output_->selectionModel()->selectedRows();
        std::ranges::sort(rows, {}, &QModelIndex::row);
        for (const auto &row : rows)
            if (const auto value = model_->at(row.row())) entries.append(value);
    } else {
        const auto &items = scope == scopes[1] ? model_->entries() : server_->logs();
        const auto session = scope == scopes[3] ? server_->session() : 0;
        for (const auto &entry : items)
            if (scope != scopes[3] || entry->session == session) entries.append(entry);
    }
    if (entries.isEmpty()) { report(tr("No log entries to export.")); return; }
    cancelExport_ = std::make_shared<std::atomic_bool>(false);
    run([path, entries = std::move(entries), raw = format == tr("Raw"), cancel = cancelExport_] {
        return exportLogs(path, entries, raw, [cancel] { return cancel->load(std::memory_order_relaxed); });
    });
}

QStringList &ConsolePage::history()
{
    const QString id = preferences_.sharedHistory ? QStringLiteral("shared") : key();
    if (!histories_.contains(id))
        histories_.insert(id, preferences_.persistentHistory
            ? QSettings().value("console/history/" + id).toStringList().mid(0, preferences_.historySize) : QStringList{});
    return histories_[id];
}

void ConsolePage::submit(const QString &text, bool confirm)
{
    const auto command = text.trimmed();
    const QPointer<ServerProcess> target(server_);
    if (!target || command.isEmpty()) {
        if (command.isEmpty())
            controls::setValidationState(command_, QStringLiteral("warning"));
        return;
    }
    const auto send = [this, target, command] {
        if (!target || target != server_ || !target->submitCommand(command)) {
            controls::setValidationState(command_, QStringLiteral("error"));
            report(tr("The command could not be sent."));
            return;
        }
        controls::setValidationState(command_, QStringLiteral("valid"));
        QTimer::singleShot(900, command_, [cmd = command_] {
            if (cmd) controls::setValidationState(cmd, {});
        });
        if (!sensitiveCommand(command)) {
            auto &items = history();
            items.removeAll(command);
            items.prepend(command);
            while (items.size() > preferences_.historySize)
                items.removeLast();
            if (preferences_.persistentHistory)
                QSettings().setValue("console/history/" + (preferences_.sharedHistory ? QStringLiteral("shared") : key()), items);
        }
        command_->clear();
        completion_->popup()->hide();
        historyIndex_ = -1;
    };
    if (confirm || destructiveCommand(command.startsWith('/') ? command.mid(1) : command)) {
        auto *dialog = new QMessageBox(QMessageBox::Warning, tr("Confirm command"),
            tr("Run this command on %1?\n\n%2").arg(target->definition().name,
                sensitiveCommand(command) ? tr("[Sensitive command]") : command),
            QMessageBox::Yes | QMessageBox::Cancel, this);
        dialog->setTextFormat(Qt::PlainText);
        dialog->setDefaultButton(QMessageBox::Cancel);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &QMessageBox::finished, this, [send](int result) { if (result == QMessageBox::Yes) send(); });
        dialog->open();
    } else {
        send();
    }
}

void ConsolePage::updateSuggestions(const QString &text, bool show)
{
    if (text.trimmed().isEmpty() || sensitiveCommand(text)) {
        suggestions_->setStringList({});
        completion_->popup()->hide();
        command_->setToolTip({});
        return;
    }
    auto candidates = verifiedCommands.keys();
    candidates.append({"difficulty peaceful", "difficulty easy", "difficulty normal", "difficulty hard",
                       "save hold", "save query", "save resume"});
    const auto normalized = text.startsWith('/') ? text.mid(1) : text;
    const auto commandName = normalized.section(' ', 0, 0).toLower();
    auto description = verifiedCommands.value(commandName).toHtmlEscaped();
    if (server_ && server_->state() == ServerProcess::State::Online && gamerulesSupported(server_->definition())) {
        candidates.append({"gamerule", "kick", "op", "deop"});
        if (commandName == "gamerule")
            description = tr("gamerule <rule> [value]").toHtmlEscaped();
        for (const auto &rule : gameruleDefinitions) {
            const auto syntax = QStringLiteral("gamerule ") + QLatin1String(rule.id);
            candidates.append(syntax);
            if (rule.maximum < 0) candidates.append({syntax + " false", syntax + " true"});
            if (normalized.section(' ', 0, 1).compare(syntax, Qt::CaseInsensitive) == 0 && rule.maximum >= 0)
                description = tr("%1 <0–%2>").arg(syntax).arg(rule.maximum).toHtmlEscaped();
        }
        if (commandName == "kick" || commandName == "op" || commandName == "deop") {
            description = (commandName == "kick" ? tr("kick <player> <reason>")
                                                  : tr("%1 <player>").arg(commandName)).toHtmlEscaped();
            const auto &companion = server_->companion();
            if (companion.supports("players") && !companion.telemetryStale()) {
                static const QRegularExpression namePattern(QStringLiteral(R"(^[A-Za-z0-9_](?:[A-Za-z0-9_ ]{0,30}[A-Za-z0-9_])?$)"));
                for (const auto &player : companion.snapshot().value("players").toArray()) {
                    const auto name = player.toObject().value("name").toString();
                    if (namePattern.match(name).hasMatch()) candidates.append(commandName + " \"" + name + '"');
                }
            }
        }
    }
    if (server_ && server_->companion().supports("commands")) {
        static const QRegularExpression commandPattern("^[a-zA-Z0-9_:.\\-]{1,64}$");
        for (const auto &value : server_->companion().commands()) {
            const auto declared = value.toObject();
            QStringList names{declared.value("name").toString()};
            for (const auto &alias : declared.value("aliases").toArray()) names.append(alias.toString());
            for (const auto &name : names) {
                if (!commandPattern.match(name).hasMatch()) continue;
                candidates.append(name);
                if (name.compare(commandName, Qt::CaseInsensitive) != 0 || !description.isEmpty()) continue;
                QStringList details{declared.value("description").toString().left(128).toHtmlEscaped()};
                for (const auto &usage : declared.value("usages").toArray())
                    details.append(usage.toString().left(96).toHtmlEscaped());
                details.removeAll(QString{});
                description = details.join(QStringLiteral("<br>"));
            }
        }
    }
    if (server_) {
        QStringList onlinePlayers;
        const auto &companion = server_->companion();
        if (companion.supports("players") && !companion.telemetryStale()) {
            for (const auto &player : companion.snapshot().value("players").toArray()) {
                const auto pname = player.toObject().value("name").toString();
                if (!pname.isEmpty()) onlinePlayers.append(pname);
            }
        }
        const auto schemaSuggestions = suggestConsoleCommands(
            server_->definition(), text, onlinePlayers,
            companion.supports("commands") ? companion.commands() : QJsonArray{},
            history().mid(0, 15),
            server_->state() == ServerProcess::State::Online && gamerulesSupported(server_->definition()));
        for (const auto &entry : schemaSuggestions) {
            if (!candidates.contains(entry.command, Qt::CaseInsensitive))
                candidates.append(entry.command);
            if (description.isEmpty() && entry.command.section(' ', 0, 0).compare(commandName, Qt::CaseInsensitive) == 0) {
                description = entry.permissionHint.isEmpty()
                    ? entry.description.toHtmlEscaped()
                    : QStringLiteral("%1 (%2)").arg(entry.description, entry.permissionHint).toHtmlEscaped();
            }
        }
    }
    command_->setToolTip(description.isEmpty() ? QString{} : QStringLiteral("<qt>%1</qt>").arg(description));
    candidates.append(history().mid(0, 30));
    candidates.removeDuplicates();
    if (suggestions_->stringList() != candidates) suggestions_->setStringList(candidates);
    completion_->setCompletionPrefix(normalized);
    if (show && completion_->completionCount())
        completion_->complete();
}

void ConsolePage::recall(int direction)
{
    const auto &items = history();
    if (items.isEmpty()) return;
    if (historyIndex_ < 0) historyDraft_ = command_->text();
    historyIndex_ = qBound(-1, historyIndex_ + direction, static_cast<int>(items.size()) - 1);
    command_->setText(historyIndex_ < 0 ? historyDraft_ : items[historyIndex_]);
}

bool ConsolePage::eventFilter(QObject *object, QEvent *event)
{
    if (object == command_ && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier && !command_->text().isEmpty()) {
            updateSuggestions(command_->text(), false);
            if (completion_->completionCount()) {
                completion_->setCurrentRow(0);
                command_->setText(completion_->currentCompletion());
                completion_->popup()->hide();
            }
            return true;
        }
        if (!completion_->popup()->isVisible() && (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down)) {
            recall(key->key() == Qt::Key_Up ? 1 : -1);
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}

void ConsolePage::searchHistory()
{
    if (!server_) return;
    bool ok = false;
    const auto text = QInputDialog::getText(this, tr("Search history"), tr("Find command"), QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    QStringList matches;
    for (const auto &command : history())
        if (command.contains(text, Qt::CaseInsensitive)) matches.append(command);
    if (matches.isEmpty()) { report(tr("No commands match.")); return; }
    const auto result = QInputDialog::getItem(this, tr("Command history"), tr("Command"), matches, 0, false, &ok);
    if (ok) { command_->setText(result); command_->setFocus(); }
}

void ConsolePage::refreshShortcuts()
{
    auto *layout = static_cast<QHBoxLayout *>(shortcutBar_->layout());
    while (auto *item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const auto &item : readShortcuts()) {
        auto *button = new ActionButton(item.name, item.icon);
        button->setAppearance(theme_, animated_);
        layout->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, item] { submit(item.command, item.confirm); });
    }
    layout->addStretch();
}

void ConsolePage::shortcuts()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Command shortcuts"));
    auto items = readShortcuts();
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget;
    layout->addWidget(list);
    const auto reload = [list, &items](int row) {
        list->clear();
        for (const auto &entry : items) list->addItem(entry.name + QStringLiteral("  ·  ") + entry.command);
        list->setCurrentRow(qBound(0, row, qMax(0, static_cast<int>(items.size()) - 1)));
    };
    auto *buttons = new QHBoxLayout;
    for (const auto &title : {tr("Add"), tr("Edit"), tr("Remove"), tr("Up"), tr("Down"), tr("Done")}) {
        auto *button = new ActionButton(title);
        button->setAppearance(theme_, animated_);
        buttons->addWidget(button);
        connect(button, &QPushButton::clicked, &dialog, [&, title] {
            const int row = list->currentRow();
            if (title == tr("Done")) { dialog.accept(); return; }
            if (title == tr("Add") || (title == tr("Edit") && row >= 0)) {
                const bool adding = title == tr("Add");
                if (adding && items.size() >= 12) return;
                const Shortcut existing = adding ? Shortcut{} : items[row];
                QDialog edit(&dialog);
                edit.setWindowTitle(tr("Edit shortcut"));
                auto *form = new QFormLayout(&edit);
                auto *name = new QLineEdit(existing.name);
                auto *command = new QLineEdit(existing.command);
                auto *icon = new QComboBox;
                icon->addItems({"console", "players", "backups", "clock", "stop", "send"});
                icon->setCurrentText(existing.icon);
                auto *confirm = new QCheckBox;
                confirm->setChecked(existing.confirm);
                form->addRow(tr("Name"), name);
                form->addRow(tr("Command"), command);
                form->addRow(tr("Icon"), icon);
                form->addRow(tr("Ask before sending"), confirm);
                auto *save = new QPushButton(tr("Save"));
                form->addRow(save);
                connect(save, &QPushButton::clicked, &edit, &QDialog::accept);
                if (edit.exec() != QDialog::Accepted || name->text().trimmed().isEmpty()
                    || command->text().trimmed().isEmpty() || sensitiveCommand(command->text()))
                    return;
                Shortcut updated{name->text().trimmed().left(28), command->text().trimmed().left(4096),
                                 icon->currentText(), confirm->isChecked()};
                if (adding) items.append(updated);
                else items[row] = updated;
                reload(adding ? items.size() - 1 : row);
                return;
            }
            if (row < 0) return;
            if (title == tr("Remove")) { items.removeAt(row); reload(row); }
            else {
                const int next = row + (title == tr("Up") ? -1 : 1);
                if (next >= 0 && next < items.size()) { items.move(row, next); reload(next); }
            }
        });
    }
    layout->addLayout(buttons);
    reload(0);
    if (dialog.exec() == QDialog::Accepted) {
        writeShortcuts(items);
        refreshShortcuts();
    }
}

void ConsolePage::report(const QString &text)
{
    if (notify) notify(text);
}

void ConsolePage::adjustFont(int delta)
{
    preferences_.fontSize = delta ? qBound(8, preferences_.fontSize + delta, 28) : 12;
    preferences_.save();
    reloadPreferences();
}
