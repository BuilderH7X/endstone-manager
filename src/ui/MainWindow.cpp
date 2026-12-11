#include "ui/MainWindow.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/pages/MonitoringSettings.hpp"
#include "ui/pages/CompanionSettings.hpp"
#include "ui/pages/Players.hpp"
#include "ui/pages/ConsolePage.hpp"
#include "ui/pages/ConsoleSettings.hpp"
#include "ui/pages/Servers.hpp"
#include "ui/pages/Settings.hpp"
#include "ui/pages/ContentPage.hpp"
#include "ui/pages/ConfigurationPage.hpp"
#include "ui/pages/ServerPerformance.hpp"
#include "ui/pages/Files.hpp"
#include "ui/pages/Worlds.hpp"

#include <QDialog>
#include <QCloseEvent>
#include <QPointer>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QParallelAnimationGroup>
#include <QScrollArea>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>

namespace {
constexpr int resizeGrip = 5;

const char *pageDescriptions[] = {
    "", "", "",
    QT_TR_NOOP("View and manage connected players. Planned for Phase 5."),
    QT_TR_NOOP("Install and configure Endstone plugins. Planned for Phase 6."),
    "", "", "",
    "", "",
    QT_TR_NOOP("Create and restore server backups. Planned for Phase 8."),
    QT_TR_NOOP("Automate server commands, restarts and backups. Planned for Phase 8."), ""
};
static_assert(std::size(pageDescriptions) == static_cast<int>(Page::Count));
}

MainWindow::MainWindow(QWidget *parent, const QString &dataDirectory) : QMainWindow(parent), manager_(dataDirectory)
{
    setWindowTitle(tr("Endstone Manager"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint
                   | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setMinimumSize(1010, 620);
    resize(1320, 900);

    shell_ = new QWidget;
    shell_->setObjectName("shell");
    shell_->setMouseTracking(true);
    shell_->installEventFilter(this);
    setCentralWidget(shell_);
    auto *shellLayout = new QVBoxLayout(shell_);
    shellLayout->setContentsMargins(resizeGrip, resizeGrip, resizeGrip, resizeGrip);
    shellLayout->setSpacing(0);
    shellLayout->addWidget(makeTitleBar());
    auto *workspace = new QHBoxLayout;
    workspace->setContentsMargins(0, 0, 0, 0);
    workspace->setSpacing(0);
    sidebar_ = new Sidebar;
    sidebar_->pageRequested = [this](Page page) { navigate(page); };
    sidebar_->serverRequested = [this](const QPoint &where) {
        QMenu menu;
        for (const auto *server : manager_.servers()) {
            const auto def = server->definition();
            auto *item = menu.addAction(def.name + "  ·  " + server->status(), this, [this, id = def.id] { manager_.select(id); });
            item->setCheckable(true);
            item->setChecked(server == manager_.active());
        }
        if (menu.isEmpty()) menu.addAction(tr("Manage servers"), this, [this] { navigate(Page::Servers); });
        menu.exec(where);
    };
    workspace->addWidget(sidebar_);
    auto *pageHost = new QWidget;
    pageHost->setObjectName("pageHost");
    auto *pageLayout = new QVBoxLayout(pageHost);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    stack_ = new QStackedWidget;
    stack_->setObjectName("pageStack");
    pageLayout->addWidget(stack_);
    transition_ = new PageTransition(pageHost);
    workspace->addWidget(pageHost, 1);
    shellLayout->addLayout(workspace, 1);
    shellLayout->addWidget(makeStatusBar());

    toast_ = panel("toast");
    toast_->setParent(shell_);
    toast_->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *toastLayout = new QHBoxLayout(toast_);
    toastLayout->setContentsMargins(14, 9, 14, 9);
    toastMessage_ = label({});
    toastLayout->addWidget(toastMessage_);
    toast_->hide();
    toastAnimation_.setTargetObject(toast_);
    toastAnimation_.setPropertyName("pos");
    toastAnimation_.setDuration(230);
    toastAnimation_.setEasingCurve(QEasingCurve::OutCubic);
    toastTimer_.setSingleShot(true);
    connect(&toastTimer_, &QTimer::timeout, toast_, &QWidget::hide);
    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        dashboard_->setServer(manager_.active());
        updateStatus();
    });
    connect(&manager_, &ServerManager::gameplayChanged, this, [this](const ServerProcess *server) {
        if (server == manager_.active()) updateStatus();
    });
    connect(&manager_, &ServerManager::activityChanged, this, [this] {
        updateStatus();
        if (closePending_ && !manager_.busy())
            QTimer::singleShot(0, this, &QWidget::close);
    });
    connect(&manager_, &ServerManager::message, this, &MainWindow::showToast);
    connect(&monitoring_, &MonitoringService::advisory, this, &MainWindow::showToast);
    connect(&manager_, &ServerManager::decisionRequired, this, [this](ServerProcess *server) {
        const QPointer<ServerProcess> guarded(server);
        confirm(tr("Download Bedrock Dedicated Server"), server->prompt(), tr("Continue download"),
                [guarded](bool accepted) { if (guarded) guarded->answerPrompt(accepted); });
    });
    connect(&manager_, &ServerManager::shutdownTimedOut, this, [this](ServerProcess *server) {
        closePending_ = false;
        confirmForceStop(server);
    });

    navigate(Page::Dashboard);
    applyAppearance();
    if (!manager_.error().isEmpty())
        QTimer::singleShot(0, this, [this] { showToast(manager_.error()); });
}

MainWindow::~MainWindow()
{
    disconnect(&manager_, nullptr, this, nullptr);
    const auto dialogs = findChildren<QDialog *>(QString{}, Qt::FindDirectChildrenOnly);
    for (auto *dialog : dialogs) {
        dialog->disconnect(this);
        delete dialog;
    }
    auto *contents = takeCentralWidget();
    contents->removeEventFilter(this);
    delete contents;
}

QWidget *MainWindow::makeTitleBar()
{
    auto *bar = new QWidget;
    bar->setObjectName("titleBar");
    bar->setFixedHeight(49);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 5, 0);
    layout->setSpacing(3);
    dragArea_ = new QWidget;
    dragArea_->installEventFilter(this);
    auto *dragLayout = new QHBoxLayout(dragArea_);
    dragLayout->setContentsMargins(13, 0, 0, 0);
    dragLayout->setSpacing(9);
    auto *mark = panel("iconTile");
    mark->setFixedSize(29, 29);
    auto *markLayout = new QHBoxLayout(mark);
    markLayout->setContentsMargins(0, 0, 0, 0);
    logo_ = label({});
    markLayout->addWidget(logo_, 0, Qt::AlignCenter);
    dragLayout->addWidget(mark);
    dragLayout->addWidget(label(tr("Endstone Manager"), "brand"));
    dragLayout->addWidget(label(QStringLiteral("v" ENDSTONE_VERSION), "version"), 0, Qt::AlignVCenter);
    dragLayout->addStretch();
    for (auto *child : dragArea_->findChildren<QWidget *>())
        child->setAttribute(Qt::WA_TransparentForMouseEvents);
    layout->addWidget(dragArea_, 1);

    minimize_ = iconButton("minimize", tr("Minimize"), theme_.muted);
    maximize_ = iconButton("maximize", tr("Maximize"), theme_.muted);
    close_ = iconButton("close", tr("Close"), theme_.muted);
    layout->addWidget(minimize_);
    layout->addWidget(maximize_);
    layout->addWidget(close_);
    connect(minimize_, &QToolButton::clicked, this, &QWidget::showMinimized);
    connect(maximize_, &QToolButton::clicked, this, [this] {
        isMaximized() ? showNormal() : showMaximized();
    });
    connect(close_, &QToolButton::clicked, this, &QWidget::close);
    return bar;
}

QWidget *MainWindow::makeStatusBar()
{
    auto *bar = new QWidget;
    bar->setObjectName("statusBar");
    bar->setFixedHeight(32);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(13, 0, 13, 0);
    layout->setSpacing(7);
    statusDot_ = new StatusDot;
    serverStatus_ = label({}, "caption");
    layout->addWidget(statusDot_);
    layout->addWidget(serverStatus_);
    layout->addSpacing(5);
    statusName_ = label({}, "caption");
    layout->addWidget(statusName_);
    layout->addStretch();
    layout->addWidget(label(tr("Local management  ·  C++ / Qt 6  ·  v%1").arg(ENDSTONE_VERSION), "caption"));
    return bar;
}

QWidget *MainWindow::makePage(Page page)
{
    if (page == Page::Servers) {
        serversPage_ = new ServersPage(manager_, monitoring_);
        serversPage_->openConsole = [this] { navigate(Page::Console); };
        serversPage_->notify = [this](const QString &text) { showToast(text); };
        serversPage_->forceStop = [this](ServerProcess *server) { confirmForceStop(server); };
        serversPage_->setAppearance(theme_, animationsEnabled());
        return serversPage_;
    }
    if (page == Page::Settings) {
        return new SettingsPage(light_, animated_, [this](bool light) {
            light_ = light;
            settings_.setValue("appearance/light", light);
            applyAppearance();
            showToast(light ? tr("Light theme applied") : tr("Dark theme applied"));
        }, [this](bool animated) {
            animated_ = animated;
            settings_.setValue("appearance/animations", animated);
            applyAppearance();
            showToast(animated ? tr("Animations on") : tr("Reduced motion on"));
        }, [this] { consoleSettings(); }, [this] { resourceSettings(); },
            [this] { if (editCompanionSettings(this)) showToast(tr("Companion settings saved")); },
            [this] { applyAppearance(); });
    }
    if (page == Page::Dashboard) {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        dashboard_ = new Dashboard(monitoring_);
        dashboard_->notify = [this](const QString &message) { showToast(message); };
        dashboard_->configureAlerts = [this](const QString &id) { resourceSettings(id); };
        dashboard_->setServer(manager_.active());
        dashboard_->setObjectName("pageRoot");
        dashboard_->forceStopRequested = [this] { confirmForceStop(manager_.active()); };
        dashboard_->consoleRequested = [this] { navigate(Page::Console); };
        dashboard_->performanceRequested = [this] { navigate(Page::Performance); };
        scroll->setWidget(dashboard_);
        return scroll;
    }

    if (page == Page::Console) {
        console_ = new ConsolePage(manager_);
        console_->notify = [this](const QString &message) { showToast(message); };
        console_->forceStop = [this](ServerProcess *server) { confirmForceStop(server); };
        console_->openSettings = [this] { consoleSettings(); };
        console_->fullScreen = [this] { toggleConsoleFullScreen(); };
        console_->setAppearance(theme_, animationsEnabled());
        return console_;
    }
    if (page == Page::Players) {
        auto *players = new PlayersPage(manager_, playerRecords_);
        players->setAppearance(theme_, animationsEnabled());
        return players;
    }
    if (page == Page::Configuration)
        return new ConfigurationPage(manager_);
    if (page == Page::Files)
        return new FilesPage(manager_, monitoring_);
    if (page == Page::Worlds) {
        auto *worlds = new WorldsPage(manager_);
        worlds->managePacks = [this](const QString &world) {
            navigate(Page::Addons);
            static_cast<ContentPage *>(pages_[static_cast<int>(Page::Addons)])->selectWorld(world);
        };
        return worlds;
    }
    if (page == Page::Performance) {
        auto *page = new ServerPerformance(manager_, monitoring_);
        page->setAppearance(theme_, animationsEnabled());
        return page;
    }
    if (page == Page::Plugins || page == Page::Addons) {
        auto *content = new ContentPage(manager_, page == Page::Addons);
        content->setAppearance(theme_, animationsEnabled());
        content->openPerformance = [this] { navigate(Page::Performance); };
        content->editPluginConfig = [this] {
            navigate(Page::Configuration);
            static_cast<ConfigurationPage *>(pages_[static_cast<int>(Page::Configuration)])->openPluginFile();
        };
        return content;
    }
    auto *root = new QWidget;
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(28, 23, 28, 24);
    layout->setSpacing(14);
    layout->addWidget(label(pageTitle(page), "heading"));
    if (page == Page::Backups) {
        auto *art = label({});
        layout->addWidget(art);
        emptyArtwork(art, "backups", true);
    }
        auto *card = panel();
        auto *cardLayout = new QHBoxLayout(card);
        cardLayout->setContentsMargins(17, 16, 17, 16);
        auto *description = label(tr(pageDescriptions[static_cast<int>(page)]), "muted");
        description->setWordWrap(true);
        cardLayout->addWidget(description);
        layout->addWidget(card);
        layout->addStretch();
    return root;
}

void MainWindow::navigate(Page page)
{
    if (consoleFullScreen_ && page != Page::Console)
        toggleConsoleFullScreen();
    auto *&selected = pages_[static_cast<int>(page)];
    if (selected && stack_->currentWidget() == selected)
        return;
    transition_->finish();
    if (!selected) {
        selected = makePage(page);
        selected->setProperty("pageIndex", static_cast<int>(page));
        stack_->addWidget(selected);
    }
    const int direction = page >= page_ ? 1 : -1;
    page_ = page;
    stack_->setCurrentWidget(selected);
    sidebar_->select(page);
    if (animationsEnabled() && isVisible())
        transition_->play(stack_->grab(), theme_.background, direction);
}

void MainWindow::applyAppearance()
{
    transition_->finish();
    theme_ = Theme::make(light_);
    theme_.gradients = settings_.value("appearance/gradients", true).toBool()
        && !settings_.value("appearance/lowResource", false).toBool();
    theme_.artwork = settings_.value("appearance/artwork", true).toBool()
        && !settings_.value("appearance/lowResource", false).toBool();
    const auto accent = settings_.value("appearance/accent").toString();
    if (accent == "blue" || accent == "purple") {
        theme_.accent = accent == "blue" ? theme_.info : QColor(light_ ? "#6940A0" : "#A994F5");
        theme_.hoverAccent = theme_.accent.lighter(112);
    }
    theme_.apply(this);
    setWindowIcon(QIcon(":/icons/app_logo.svg"));
    logo_->setPixmap(windowIcon().pixmap(QSize(24, 24), devicePixelRatioF()));
    minimize_->setIcon(interfaceIcon("minimize", theme_.muted));
    close_->setIcon(interfaceIcon("close", theme_.muted));
    updateMaximizeButton();
    sidebar_->setAppearance(theme_, animationsEnabled());
    dashboard_->setAppearance(theme_, animationsEnabled());
    if (console_)
        console_->setAppearance(theme_, animationsEnabled());
    if (serversPage_)
        serversPage_->setAppearance(theme_, animationsEnabled());
    for (const auto page : {Page::Players, Page::Plugins})
        if (auto *players = dynamic_cast<PlayersPage *>(pages_[static_cast<int>(page)]))
            players->setAppearance(theme_, animationsEnabled());
    for (const auto page : {Page::Plugins, Page::Addons})
        if (auto *content = dynamic_cast<ContentPage *>(pages_[static_cast<int>(page)]))
            content->setAppearance(theme_, animationsEnabled());
    if (auto *performance = dynamic_cast<ServerPerformance *>(pages_[static_cast<int>(Page::Performance)]))
        performance->setAppearance(theme_, animationsEnabled());
    updateStatus();
}

void MainWindow::resourceSettings(const QString &serverId)
{
    if (editMonitoringSettings(monitoring_, manager_, serverId, this))
        showToast(tr("Resource monitoring settings saved"));
}

void MainWindow::consoleSettings()
{
    if (!editConsolePreferences(this))
        return;
    const auto preferences = ConsolePreferences::load();
    for (auto *server : manager_.servers())
        server->setConsolePreferences(preferences);
    if (console_)
        console_->reloadPreferences();
    showToast(tr("Console settings saved"));
}

void MainWindow::toggleConsoleFullScreen()
{
    consoleFullScreen_ = !consoleFullScreen_;
    if (consoleFullScreen_)
        beforeConsoleMaximized_ = isMaximized();
    sidebar_->setVisible(!consoleFullScreen_);
    shell_->findChild<QWidget *>("titleBar")->setVisible(!consoleFullScreen_);
    shell_->findChild<QWidget *>("statusBar")->setVisible(!consoleFullScreen_);
    if (consoleFullScreen_)
        showFullScreen();
    else if (beforeConsoleMaximized_)
        showMaximized();
    else
        showNormal();
}

void MainWindow::updateStatus()
{
    const auto *server = manager_.active();
    const auto state = server ? server->state() : ServerProcess::State::Offline;
    const auto status = server ? server->status() : tr("Offline");
    statusDot_->setStatus(serverStatusColor(state, theme_), transitionalStatus(state) && animationsEnabled());
    serverStatus_->setText(status);
    statusName_->setText(server ? QStringLiteral("·  ") + server->definition().name : QString{});
    const auto *measurements = server ? monitoring_.data(server->definition().id) : nullptr;
    const auto *gameplay = measurements && !measurements->gameplayHistory.empty() ? measurements->gameplayHistory.back().gameplay.get() : nullptr;
    const auto sidebarStatus = gameplay && gameplay->players && state == ServerProcess::State::Online
        ? tr("%1 · %2 players").arg(status).arg(*gameplay->players, 0, 'f', 0) : status;
    sidebar_->setServerStatus(server ? server->definition().name : tr("No server selected"), sidebarStatus);
}

void MainWindow::updateMaximizeButton()
{
    const bool maximized = isMaximized();
    const QString description = maximized ? tr("Restore window") : tr("Maximize");
    maximize_->setIcon(interfaceIcon(maximized ? "restore" : "maximize", theme_.muted));
    maximize_->setToolTip(description);
    maximize_->setAccessibleName(description);
}

void MainWindow::confirmForceStop(ServerProcess *server)
{
    if (!server || !server->running())
        return;
    const QPointer<ServerProcess> guarded(server);
    const auto message = server->detail();
    const auto warning = tr("Force stopping %1 can corrupt the world or lose unsaved data.").arg(server->definition().name);
    confirm(tr("Force stop server"), message.isEmpty() ? warning : message + "\n\n" + warning, tr("Force stop"),
            [guarded](bool accepted) { if (accepted && guarded) guarded->forceStop(); });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    const auto *files = static_cast<FilesPage *>(pages_[static_cast<int>(Page::Files)]);
    const auto *worlds = static_cast<WorldsPage *>(pages_[static_cast<int>(Page::Worlds)]);
    if ((files && files->busy()) || (worlds && worlds->busy())) {
        event->ignore();
        showToast(tr("Finish or cancel the file or world operation before closing."));
        return;
    }
    if (serversPage_ && serversPage_->operationInProgress()) {
        event->ignore();
        showToast(tr("Finish or cancel the server operation before closing."));
        return;
    }
    if (!manager_.busy()) {
        manager_.stopAll();
        event->accept();
        return;
    }
    event->ignore();
    if (closePending_ || closeConfirmation_)
        return;
    closeConfirmation_ = true;
    confirm(tr("Servers are running"), tr("Stop all servers gracefully before exiting?"), tr("Stop all and exit"),
        [this](bool accepted) {
            closeConfirmation_ = false;
            if (accepted) {
                closePending_ = true;
                manager_.stopAll();
                if (!manager_.busy())
                    QTimer::singleShot(0, this, &QWidget::close);
            }
        });
}

void MainWindow::confirm(const QString &title, const QString &body, const QString &action,
                         std::function<void(bool)> decision)
{
    auto *dialog = new QDialog(this, Qt::Dialog | Qt::FramelessWindowHint);
    dialog->setObjectName("confirmation");
    dialog->setWindowTitle(title);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(14);
    layout->addWidget(label(title, "section"));
    auto *description = label(body, "muted");
    description->setWordWrap(true);
    description->setFixedWidth(410);
    layout->addWidget(description);
    auto *actions = new QHBoxLayout;
    auto *cancel = new ActionButton(tr("Cancel"));
    cancel->setObjectName("cancelForceStop");
    auto *confirm = new ActionButton(action, {}, true);
    confirm->setObjectName("confirmForceStop");
    cancel->setAppearance(theme_, animationsEnabled());
    confirm->setAppearance(theme_, animationsEnabled());
    actions->addStretch();
    actions->addWidget(cancel);
    actions->addWidget(confirm);
    layout->addLayout(actions);
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(confirm, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(dialog, &QDialog::finished, this, [decision = std::move(decision)](int result) {
        decision(result == QDialog::Accepted);
    });
    dialog->open();
    cancel->setFocus();
    cancel->setDefault(true);
    if (animationsEnabled()) {
        const QPoint center = dialog->pos();
        auto *opacity = new QGraphicsOpacityEffect(dialog);
        dialog->setGraphicsEffect(opacity);
        auto *group = new QParallelAnimationGroup(dialog);
        auto *slide = new QPropertyAnimation(dialog, "pos", group);
        slide->setStartValue(center + QPoint(0, 10));
        slide->setEndValue(center);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->setDuration(165);
        auto *fade = new QPropertyAnimation(opacity, "opacity", group);
        fade->setStartValue(0.4);
        fade->setEndValue(1.0);
        fade->setDuration(165);
        connect(group, &QParallelAnimationGroup::finished, dialog, [dialog] {
            dialog->setGraphicsEffect(nullptr);
        });
        group->start(QAbstractAnimation::DeleteWhenStopped);
    }
}

QPoint MainWindow::toastPosition() const
{
    return {shell_->width() - toast_->width() - 19, shell_->height() - toast_->height() - 48};
}

void MainWindow::showToast(const QString &text)
{
    toastAnimation_.stop();
    toastMessage_->setText(text);
    toast_->adjustSize();
    const QPoint target = toastPosition();
    toast_->move(animationsEnabled() ? target + QPoint(0, 13) : target);
    toast_->raise();
    toast_->show();
    if (animationsEnabled()) {
        toastAnimation_.setStartValue(toast_->pos());
        toastAnimation_.setEndValue(target);
        toastAnimation_.start();
    }
    toastTimer_.start(2400);
}

Qt::Edges MainWindow::resizeEdges(const QPoint &point) const
{
    Qt::Edges edges;
    if (isMaximized())
        return edges;
    if (point.x() < resizeGrip)
        edges |= Qt::LeftEdge;
    else if (point.x() >= shell_->width() - resizeGrip)
        edges |= Qt::RightEdge;
    if (point.y() < resizeGrip)
        edges |= Qt::TopEdge;
    else if (point.y() >= shell_->height() - resizeGrip)
        edges |= Qt::BottomEdge;
    return edges;
}

bool MainWindow::eventFilter(QObject *object, QEvent *event)
{
    if (object == dragArea_ && event->type() == QEvent::MouseButtonDblClick) {
        if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
            maximize_->click();
            return true;
        }
    }
    if (object == dragArea_ && event->type() == QEvent::MouseButtonPress && windowHandle()) {
        if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton)
            return windowHandle()->startSystemMove();
    }
    if (object == shell_ && (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonPress)) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const Qt::Edges edges = resizeEdges(mouse->position().toPoint());
        if (edges && event->type() == QEvent::MouseButtonPress
            && mouse->button() == Qt::LeftButton && windowHandle())
            return windowHandle()->startSystemResize(edges);
        if ((edges.testFlag(Qt::TopEdge) && edges.testFlag(Qt::LeftEdge))
            || (edges.testFlag(Qt::BottomEdge) && edges.testFlag(Qt::RightEdge)))
            shell_->setCursor(Qt::SizeFDiagCursor);
        else if ((edges.testFlag(Qt::TopEdge) && edges.testFlag(Qt::RightEdge))
                 || (edges.testFlag(Qt::BottomEdge) && edges.testFlag(Qt::LeftEdge)))
            shell_->setCursor(Qt::SizeBDiagCursor);
        else if (edges.testFlag(Qt::LeftEdge) || edges.testFlag(Qt::RightEdge))
            shell_->setCursor(Qt::SizeHorCursor);
        else if (edges)
            shell_->setCursor(Qt::SizeVerCursor);
        else
            shell_->unsetCursor();
    }
    return QMainWindow::eventFilter(object, event);
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && shell_ && maximize_) {
        const int margin = isMaximized() ? 0 : resizeGrip;
        shell_->layout()->setContentsMargins(margin, margin, margin, margin);
        updateMaximizeButton();
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (transition_)
        transition_->finish();
    if (toast_ && toast_->isVisible()) {
        toastAnimation_.stop();
        toast_->move(toastPosition());
    }
}
