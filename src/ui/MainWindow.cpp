#include "ui/MainWindow.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/animations/FeedbackParticles.hpp"
#include "ui/components/SoundManager.hpp"
#include "ipc/CompanionConnection.hpp"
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
#include "ui/pages/ImportPage.hpp"
#include "ui/pages/LeviCataloguePage.hpp"
#include "ui/pages/ConfigurationPage.hpp"
#include "ui/pages/UpdateCenter.hpp"
#include "ui/pages/GamerulesPage.hpp"
#include "ui/pages/ServerPerformance.hpp"
#include "ui/pages/OptimizationPage.hpp"
#include "ui/pages/Files.hpp"
#include "ui/pages/Worlds.hpp"
#include "ui/pages/MaintenancePage.hpp"
#include "ui/pages/DiagnosticsCenter.hpp"
#include "ui/pages/ReleaseInfo.hpp"

#include <QDialog>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QCloseEvent>
#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QPointer>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QParallelAnimationGroup>
#include <QScrollArea>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolButton>
#include <QThreadPool>
#include <QVBoxLayout>
#include <QWindow>

namespace {
constexpr int resizeGrip = 5;

struct BuiltinExtension {
    Page page;
    const char *key;
    const char *objectSuffix;
    const char *permissions;
};

constexpr BuiltinExtension extensions[]{
    {Page::ImportCenter, "extensions/importCenter", "Import",
        QT_TRANSLATE_NOOP("MainWindow", "Reads selected local packages and writes reviewed content to a stopped managed server.")},
    {Page::LeviCatalogue, "extensions/leviCatalogue", "Catalogue",
        QT_TRANSLATE_NOOP("MainWindow", "Reads the public LeviMC catalogue and stores a bounded offline copy on this device.")}
};
}

MainWindow::MainWindow(QWidget *parent, const QString &dataDirectory) : QMainWindow(parent), manager_(dataDirectory)
{
    setWindowTitle(tr("Endstone Manager"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint
                   | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setMinimumSize(1010, 620);
    resize(1320, 900);
    auto *diagnosticsShortcut = new QShortcut(QKeySequence(Qt::Key_F12), this);
    connect(diagnosticsShortcut, &QShortcut::activated, this, &MainWindow::openDiagnostics);
    sounds_ = new SoundManager(this);
    auto *mute = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")), this);
    connect(mute, &QShortcut::activated, sounds_, &SoundManager::toggleMute);

    shell_ = new QWidget;
    shell_->setObjectName("shell");
    shell_->setAttribute(Qt::WA_StyledBackground);
    shell_->setMouseTracking(true);
    shell_->installEventFilter(this);
    setCentralWidget(shell_);
    particles_ = new FeedbackParticles(shell_);
    auto *shellLayout = new QVBoxLayout(shell_);
    shellLayout->setContentsMargins(resizeGrip, resizeGrip, resizeGrip, resizeGrip);
    shellLayout->setSpacing(0);
    shellLayout->addWidget(makeTitleBar());
    auto *workspace = new QHBoxLayout;
    workspace->setContentsMargins(0, 0, 0, 0);
    workspace->setSpacing(0);
    sidebar_ = new Sidebar;
    for (const auto &extension : extensions)
        sidebar_->setPageAvailable(extension.page, settings_.value(extension.key).toString() == "enabled");
    sidebar_->setPageAvailable(Page::Optimization, false);
    sidebar_->setPageAvailable(Page::Gamerules, false);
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
    pageHost->setAttribute(Qt::WA_StyledBackground);
    auto *pageLayout = new QVBoxLayout(pageHost);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    stack_ = new QStackedWidget;
    stack_->setObjectName("pageStack");
    stack_->setAttribute(Qt::WA_StyledBackground);
    pageLayout->addWidget(stack_);
    transition_ = new PageTransition(pageHost);
    transition_->setObjectName("pageTransition");
    workspace->addWidget(pageHost, 1);
    shellLayout->addLayout(workspace, 1);
    shellLayout->addWidget(makeStatusBar());

    toast_ = panel("toast");
    toast_->setParent(shell_);
    auto *toastLayout = new QHBoxLayout(toast_);
    toastLayout->setContentsMargins(14, 9, 14, 9);
    toastMessage_ = label({});
    toastLayout->addWidget(toastMessage_);
    toastDetails_ = new ActionButton(tr("Details"));
    toastLayout->addWidget(toastDetails_);
    toastDetails_->hide();
    connect(toastDetails_, &QPushButton::clicked, this, &MainWindow::openDiagnostics);
    toast_->hide();
    toastAnimation_.setTargetObject(toast_);
    toastAnimation_.setPropertyName("pos");
    toastAnimation_.setDuration(230);
    toastAnimation_.setEasingCurve(QEasingCurve::OutCubic);
    toastTimer_.setSingleShot(true);
    connect(&toastTimer_, &QTimer::timeout, toast_, &QWidget::hide);
    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        dashboard_->setServer(manager_.active());
        observeCompanion();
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
    connect(&maintenance_, &Maintenance::changed, this, &MainWindow::updateStatus);
    connect(&maintenance_, &Maintenance::operationFeedback, this, [this](const QString &id, const QString &action,
                                                                        bool started, bool succeeded) {
        if (!manager_.active() || manager_.active()->definition().id != id) return;
        const bool backup = action == "backup" || action == "restore" || action == "verify";
        if (started) sounds_->play(backup ? "backups/start" : "backups/task");
        else if (!succeeded) sounds_->play("backups/failed");
        else if (action == "restore") sounds_->play("backups/restore");
        else if (action == "verify") sounds_->play("backups/verified");
        else sounds_->play("backups/completed");
    });
    connect(&maintenance_, &Maintenance::databaseProgressChanged, this, [this](const QString &id, int percent) {
        if (!manager_.active() || id != manager_.active()->definition().id || percent != 100) return;
        if (animationsEnabled() && particleCount_ > 0) {
            const auto anchor = stack_->mapTo(shell_, QPoint(stack_->width() - 94, 91));
            particles_->burst(anchor, theme_.accent, particleCount_, false);
        }
    });
    connect(&maintenance_, &Maintenance::event, this, [this](const QString &id, const QString &text) {
        if (manager_.active() && manager_.active()->definition().id == id) {
            dashboard_->activity(text);
            showToast(text);
        }
        if (auto *page = static_cast<ServerPerformance *>(pages_[static_cast<int>(Page::Performance)]))
            page->recordMaintenance(id,text);
    });
    connect(&monitoring_, &MonitoringService::advisory, this, [this](const QString &text) {
        sounds_->play("notifications/performance");
        showDiagnosticToast(text, theme_.warning);
    });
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
    observeCompanion();
    applyAppearance();
    if (dataDirectory.isEmpty() && !Diagnostics::safeMode() && manager_.error().isEmpty()
        && !settings_.value("onboarding/seen", false).toBool()
        && !QDir(manager_.dataDirectory()).exists("servers.json"))
        QTimer::singleShot(0, this, [this] {
            auto *welcome = new QDialog(this);
            welcome->setObjectName("productDialog");
            welcome->setWindowTitle(tr("Welcome to Endstone Manager"));
            welcome->setAttribute(Qt::WA_DeleteOnClose);
            auto *layout = new QVBoxLayout(welcome);
            auto *mark = label({});
            mark->setPixmap(windowIcon().pixmap(72, 72));
            layout->addWidget(mark);
            layout->addWidget(label(tr("Your server. Your world. Your control."), "section"));
            layout->addWidget(label(tr("Create a Bedrock server with Quick Setup or import an existing server.\n"
                                       "Configure regular backups after your first successful start."), "caption"));
            auto *light = new QCheckBox(tr("Use light theme"));
            light->setChecked(light_);
            layout->addWidget(light);
            auto *sound = new QCheckBox(tr("Enable sound effects"));
            sound->setChecked(settings_.value("audio/enabled", true).toBool());
            layout->addWidget(sound);
            auto *effects = new QComboBox;
            effects->setAccessibleName(tr("Effects profile"));
            effects->addItem(tr("Minimal"), "minimal");
            effects->addItem(tr("Balanced"), "balanced");
            effects->addItem(tr("Cinematic"), "cinematic");
            effects->addItem(tr("Extreme"), "extreme");
            effects->setCurrentIndex(qMax(0, effects->findData(settings_.value("appearance/effectsProfile", "balanced"))));
            layout->addWidget(effects);
            auto *actions = new QDialogButtonBox;
            auto *create = actions->addButton(tr("Quick Setup"), QDialogButtonBox::AcceptRole);
            auto *import = actions->addButton(tr("Import server"), QDialogButtonBox::AcceptRole);
            auto *skip = actions->addButton(tr("Skip"), QDialogButtonBox::RejectRole);
            layout->addWidget(actions);
            connect(skip, &QPushButton::clicked, welcome, &QDialog::reject);
            connect(welcome, &QDialog::finished, this, [this] { settings_.setValue("onboarding/seen", true); });
            const auto begin = [=, this](const char *button) {
                light_ = light->isChecked();
                settings_.setValue("appearance/light", light_);
                settings_.setValue("appearance/effectsProfile", effects->currentData());
                settings_.setValue("audio/enabled", sound->isChecked());
                sounds_->reload();
                welcome->accept();
                applyAppearance();
                navigate(Page::Servers);
                if (auto *action = serversPage_->findChild<QPushButton *>(button)) action->click();
            };
            connect(create, &QPushButton::clicked, welcome, [begin] { begin("createServer"); });
            connect(import, &QPushButton::clicked, welcome, [begin] { begin("importServer"); });
            welcome->open();
        });
    if (!manager_.error().isEmpty())
        QTimer::singleShot(0, this, [this] { showToast(manager_.error()); });
    if (Diagnostics::active() && Diagnostics::active()->recoveredSession())
        QTimer::singleShot(0, this, [this] { showToast(tr("Previous session ended unexpectedly. Press F12 for diagnostics.")); });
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
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->setWidget(new SettingsPage(light_, animated_, [this](bool light) {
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
            [this] {
                if (!editCompanionSettings(this)) return;
                monitoring_.reload();
                showToast(tr("Companion settings saved"));
            },
            [this] { applyAppearance(); }, [this] { sounds_->settings(); }, [this] { openDiagnostics(); },
            [this] { showAbout(this); }, [this] {
                showUpdateCenter(this, manager_.active(), [this] { navigate(Page::Servers); },
                    [this] { navigate(Page::Plugins); }, [this] { navigate(Page::Extensions); });
            }));
        return scroll;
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
    if (page == Page::Configuration) {
        auto *configuration = new ConfigurationPage(manager_);
        configuration->openGamerules = [this] { navigate(Page::Gamerules); };
        return configuration;
    }
    if (page == Page::Gamerules)
        return new GamerulesPage(manager_);
    if (page == Page::Files)
        return new FilesPage(manager_, monitoring_);
    if (page == Page::Backups || page == Page::Scheduler)
        return new MaintenancePage(manager_,maintenance_,page == Page::Scheduler);
    if (page == Page::Worlds) {
        auto *worlds = new WorldsPage(manager_);
        worlds->managePacks = [this](const QString &world) {
            navigate(Page::Addons);
            static_cast<ContentPage *>(pages_[static_cast<int>(Page::Addons)])->selectWorld(world);
        };
        return worlds;
    }
    if (page == Page::Performance) {
        auto *performance = new ServerPerformance(manager_, monitoring_);
        performance->setAppearance(theme_, animationsEnabled());
        performance->openOptimization = [this] { navigate(Page::Optimization); };
        return performance;
    }
    if (page == Page::Optimization)
        return new OptimizationPage(manager_, monitoring_);
    if (page == Page::Extensions) {
        auto *center = new QWidget;
        auto *layout = new QVBoxLayout(center);
        layout->setContentsMargins(26, 20, 26, 20);
        layout->addWidget(label(tr("Extensions"), "heading"));
        for (const auto extension : extensions) {
            auto *card = panel("card");
            auto *module = new QVBoxLayout(card);
            module->addWidget(label(pageTitle(extension.page), "section"));
            auto *status = label({}, "caption");
            auto *details = label(tr("Bundled extension 1.0 · Manager extension API %1\n%2\nUpdates come with Endstone Manager.")
                .arg(ExtensionPage::interfaceVersion).arg(tr(extension.permissions)), "muted");
            details->setWordWrap(true);
            module->addWidget(details);
            module->addWidget(status);
            auto *choices = new QHBoxLayout;
            auto *change = new ActionButton(tr("Enable"), {}, true);
            auto *remove = new ActionButton(tr("Remove"));
            change->setObjectName("change" + QString::fromLatin1(extension.objectSuffix) + "Extension");
            remove->setObjectName("remove" + QString::fromLatin1(extension.objectSuffix) + "Extension");
            choices->addWidget(change);
            choices->addWidget(remove);
            choices->addStretch();
            module->addLayout(choices);
            layout->addWidget(card);
            const auto state = [this, extension] { return settings_.value(extension.key, "installed").toString(); };
            const auto render = [=, this] {
                const auto value = state();
                change->setText(value == "removed" ? tr("Install") : value == "enabled" ? tr("Disable") : tr("Enable"));
                remove->setVisible(value != "removed");
                status->setText(value == "removed" ? tr("Available") : value == "enabled" ? tr("Enabled") : tr("Installed · disabled"));
            };
            const auto apply = [=, this](const QString &value) {
                auto *&page = pages_[static_cast<int>(extension.page)];
                if (value != "enabled" && page && static_cast<ExtensionPage *>(page)->busy()) {
                    status->setText(tr("Wait for the current extension operation to finish."));
                    Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Extensions, "EXT-001",
                                        "An extension state change was deferred during active work.");
                    return;
                }
                if (value != "enabled" && page) {
                    stack_->removeWidget(page);
                    page->deleteLater();
                    page = nullptr;
                }
                settings_.setValue(extension.key, value);
                Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-002",
                                    "A bundled extension state changed.");
                sidebar_->setPageAvailable(extension.page, value == "enabled");
                render();
            };
            connect(change, &QPushButton::clicked, center, [=] {
                const auto value = state();
                apply(value == "installed" ? QStringLiteral("enabled") : QStringLiteral("installed"));
            });
            connect(remove, &QPushButton::clicked, center, [=] { apply("removed"); });
            render();
        }
        layout->addStretch();
        return center;
    }
    if (page == Page::LeviCatalogue)
        return new LeviCataloguePage(manager_);
    if (page == Page::ImportCenter) {
        auto *imports = new ImportPage(manager_);
        imports->setAppearance(theme_, animationsEnabled());
        return imports;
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
    Q_UNREACHABLE();
}

void MainWindow::navigate(Page page)
{
    for (const auto &extension : extensions)
        if (page == extension.page && settings_.value(extension.key).toString() != "enabled") return;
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
    const auto pixels = qreal(stack_->width()) * stack_->height() * devicePixelRatioF() * devicePixelRatioF();
    QPixmap outgoing;
    if (animationsEnabled() && isVisible() && !isMinimized() && pixels <= 4500000) {
        QElapsedTimer timer;
        timer.start();
        outgoing = stack_->grab();
        Diagnostics::record(Diagnostics::Level::Debug, Diagnostics::Area::Interface, "UI-002",
                            "Captured a page transition frame.", timer.elapsed());
    }
    page_ = page;
    stack_->setCurrentWidget(selected);
    auto sidebarPage = page;
    if (page == Page::Optimization) sidebarPage = Page::Performance;
    if (page == Page::Gamerules) sidebarPage = Page::Configuration;
    sidebar_->select(sidebarPage);
    transition_->play(outgoing, direction);
}

void MainWindow::applyAppearance()
{
    transition_->finish();
    particles_->stop();
    lowResource_ = settings_.value("appearance/lowResource", false).toBool();
    const auto profile = settings_.value("appearance/effectsProfile", "balanced").toString();
    particleCount_ = profile == "minimal" ? 0 : profile == "cinematic" ? 32 : profile == "extreme" ? 48 : 20;
    if (!settings_.value("appearance/particles", true).toBool()) particleCount_ = 0;
    theme_ = Theme::make(light_);
    theme_.gradients = settings_.value("appearance/gradients", true).toBool()
        && !lowResource_ && !Diagnostics::safeMode();
    theme_.artwork = settings_.value("appearance/artwork", true).toBool()
        && !lowResource_ && !Diagnostics::safeMode();
    const auto accent = settings_.value("appearance/accent").toString();
    if (accent == "blue" || accent == "purple") {
        theme_.accent = accent == "blue" ? theme_.info : QColor(light_ ? "#6940A0" : "#A994F5");
        theme_.hoverAccent = theme_.accent.lighter(112);
    }
    theme_.apply(this);
    logo_->setPixmap(QIcon(":/branding/logo.svg").pixmap(QSize(24, 24), devicePixelRatioF()));
    minimize_->setIcon(interfaceIcon("minimize", theme_.muted));
    close_->setIcon(interfaceIcon("close", theme_.muted));
    updateMaximizeButton();
    sidebar_->setAppearance(theme_, animationsEnabled());
    dashboard_->setAppearance(theme_, animationsEnabled());
    if (console_)
        console_->setAppearance(theme_, animationsEnabled());
    if (serversPage_)
        serversPage_->setAppearance(theme_, animationsEnabled());
    if (auto *players = static_cast<PlayersPage *>(pages_[static_cast<int>(Page::Players)]))
        players->setAppearance(theme_, animationsEnabled());
    for (const auto page : {Page::Plugins, Page::Addons})
        if (auto *content = dynamic_cast<ContentPage *>(pages_[static_cast<int>(page)]))
            content->setAppearance(theme_, animationsEnabled());
    if (auto *imports = static_cast<ImportPage *>(pages_[static_cast<int>(Page::ImportCenter)]))
        imports->setAppearance(theme_, animationsEnabled());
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
    if (dashboard_) dashboard_->setMaintenanceSummary(server ? maintenance_.summary(server->definition().id) : QString{});
    const auto state = server ? server->state() : ServerProcess::State::Offline;
    const auto id = server ? server->definition().id : QString{};
    if (id == feedbackServer_ && state != feedbackState_) lifecycleFeedback(state);
    if (id != feedbackServer_) restartFeedback_ = false;
    feedbackServer_ = id;
    feedbackState_ = state;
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

void MainWindow::lifecycleFeedback(ServerProcess::State state)
{
    using State = ServerProcess::State;
    const char *effect = nullptr;
    bool inward = false;
    switch (state) {
    case State::Starting: effect = "server/start"; break;
    case State::Online: effect = restartFeedback_ ? "server/recovery" : "server/online"; break;
    case State::Restarting: effect = "server/restart"; restartFeedback_ = true; break;
    case State::Stopping: effect = "server/shutdown"; inward = true; break;
    case State::Offline:
        if (feedbackState_ == State::Stopping || feedbackState_ == State::Online) effect = "server/offline";
        inward = true;
        break;
    case State::Crashed: effect = "server/crash"; break;
    case State::Error: effect = "server/failure"; break;
    case State::Installing: break;
    }
    if (state == State::Online || state == State::Crashed || state == State::Error) restartFeedback_ = false;
    if (!effect) return;
    sounds_->play(effect);
    if (state == State::Error || state == State::Crashed)
        showDiagnosticToast(tr("Server operation failed. Review the console and diagnostics."), theme_.error);
    if (animationsEnabled() && particleCount_ > 0) {
        const auto anchor = stack_->mapTo(shell_, QPoint(stack_->width() - 94, 91));
        particles_->burst(anchor, serverStatusColor(state, theme_), particleCount_, inward);
    }
}

void MainWindow::openDiagnostics()
{
    showDiagnosticsCenter(this, [this] {
        const auto data = monitoring_.diagnostics();
        auto *server = manager_.active();
        const auto manager = tr("Manager %1 · CPU %2 · RAM %3 · Workers %4 · Sampling %5 ms · Audio %6")
            .arg(QCoreApplication::applicationVersion(), formatPercent(data.cpu), formatBytes(data.manager.workingSet))
            .arg(QThreadPool::globalInstance()->activeThreadCount()).arg(data.workerMs, 0, 'f', 1)
            .arg(sounds_->available() ? tr("available") : tr("unavailable"));
        if (!server) return manager + '\n' + tr("No server selected");
        const auto &definition = server->definition();
        const auto loader = !definition.leviLamina.isEmpty() ? tr("LeviLamina %1").arg(definition.leviLamina)
            : !definition.endstone.isEmpty() ? tr("Endstone %1").arg(definition.endstone) : tr("Loader unavailable");
        const auto bedrock = definition.minecraft.isEmpty() ? tr("Bedrock version unavailable")
                                                            : tr("Bedrock %1").arg(definition.minecraft);
        return manager + '\n' + tr("%1 · %2 · %3 · Companion %4\n%5")
            .arg(loader, bedrock, server->status(), server->companion().status(), maintenance_.summary(definition.id));
    });
}

void MainWindow::observeCompanion()
{
    disconnect(companionState_);
    disconnect(companionPlayer_);
    disconnect(companionAction_);
    auto *server = manager_.active();
    if (!server) return;
    auto *companion = &server->companion();
    companionState_ = connect(companion, &CompanionConnection::stateChanged, this, [this, companion] {
        if (companion->state() == CompanionConnection::State::Connected) sounds_->play("server/connected");
        else if (companion->state() == CompanionConnection::State::Reconnecting && !companion->snapshot().isEmpty())
            sounds_->play("server/disconnected");
    });
    companionPlayer_ = connect(companion, &CompanionConnection::playerEvent, this, [this](const QJsonObject &event) {
        const auto kind = event.value("event").toString();
        if (kind == "join") sounds_->play("players/join");
        else if (kind == "quit") sounds_->play("players/leave");
        else if (kind == "kick") sounds_->play("players/moderation");
    });
    companionAction_ = connect(companion, &CompanionConnection::actionResult, this,
        [this](quint64, const QString &action, const QString &, bool success, const QString &) {
            if (action == "refresh") return;
            sounds_->play(success ? "players/moderation" : "notifications/error");
        });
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
    if (maintenance_.busy()) {
        event->ignore();
        showToast(tr("Finish or cancel the maintenance operation before closing."));
        return;
    }
    const auto *files = static_cast<FilesPage *>(pages_[static_cast<int>(Page::Files)]);
    const auto *worlds = static_cast<WorldsPage *>(pages_[static_cast<int>(Page::Worlds)]);
    const auto *imports = static_cast<ImportPage *>(pages_[static_cast<int>(Page::ImportCenter)]);
    const auto *optimization = static_cast<OptimizationPage *>(pages_[static_cast<int>(Page::Optimization)]);
    if ((files && files->busy()) || (worlds && worlds->busy()) || (imports && imports->applying())
        || (optimization && optimization->applying())) {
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
    dialog->setAttribute(Qt::WA_StyledBackground);
    theme_.apply(dialog);
    auto *outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *content = new QWidget(dialog);
    outer->addWidget(content);
    auto *layout = new QVBoxLayout(content);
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
        auto *opacity = new QGraphicsOpacityEffect(content);
        content->setGraphicsEffect(opacity);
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
        connect(group, &QParallelAnimationGroup::finished, content, [content] {
            content->setGraphicsEffect(nullptr);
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
    toastDetails_->hide();
    toastMessage_->setStyleSheet({});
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

void MainWindow::showDiagnosticToast(const QString &text, const QColor &color)
{
    if (lastDiagnosticToast_.isValid() && lastDiagnosticToast_.elapsed() < 3500) return;
    lastDiagnosticToast_.start();
    showToast(text);
    toastMessage_->setStyleSheet(QString("color: %1").arg(color.name()));
    toastDetails_->setAppearance(theme_, animationsEnabled());
    toastDetails_->show();
    toast_->adjustSize();
    toastAnimation_.stop();
    toast_->move(toastPosition());
    toastTimer_.start(6500);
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
        monitoring_.setWindowMinimized(isMinimized());
        if (isMinimized()) {
            transition_->finish();
            particles_->stop();
            toastAnimation_.stop();
        }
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
