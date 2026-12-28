#include "ui/MainWindow.hpp"
#include "ipc/CompanionConnection.hpp"
#include "services/ReleaseNotesSanitizer.hpp"
#include "services/SelfUpdater.hpp"
#include "services/ServerHealthSnapshot.hpp"
#include "services/UpdateEngine.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/animations/FeedbackParticles.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/animations/VisualEffects.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/TypographyManager.hpp"
#include "ui/components/Artwork.hpp"
#include "ui/components/CommandPalette.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/NotificationCenter.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/CompanionSettings.hpp"
#include "ui/pages/ConfigurationWorkspace.hpp"
#include "ui/pages/ConsolePage.hpp"
#include "ui/pages/ConsoleSettings.hpp"
#include "ui/pages/ContentWorkspace.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/pages/DiagnosticsCenter.hpp"
#include "ui/pages/DownloadQueue.hpp"
#include "ui/pages/Files.hpp"
#include "ui/pages/MonitoringSettings.hpp"
#include "ui/pages/MotionSettingsPage.hpp"
#include "ui/pages/NetworkDoctorDialog.hpp"
#include "ui/pages/NotificationSettingsPage.hpp"
#include "ui/pages/PerformanceWorkspace.hpp"
#include "ui/pages/Players.hpp"
#include "ui/pages/ReleaseInfo.hpp"
#include "ui/pages/ServerPerformance.hpp"
#include "ui/pages/Servers.hpp"
#include "ui/pages/Settings.hpp"
#include "ui/pages/SettingsWorkspace.hpp"
#include "ui/pages/SoundSettingsPage.hpp"
#include "ui/pages/TypographySettingsPage.hpp"
#include "ui/pages/UpdateCenter.hpp"
#include "ui/pages/UpdatesPage.hpp"
#include "ui/pages/WhatsNewDialog.hpp"
#include "ui/pages/WorldsWorkspace.hpp"
#include "content/ImportReview.hpp"
#include "ui/pages/ImportPage.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QCursor>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFrame>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QParallelAnimationGroup>
#include <QtConcurrentRun>
#include <QPointer>
#include <QProgressBar>
#include <QScrollArea>
#include <QShortcut>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QThreadPool>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

namespace {
constexpr int resizeGrip = 5;
constexpr int responsiveCollapseWidth = 1060;
constexpr int responsiveExpandWidth = 1120;

QString formatUpdateBytes(qint64 bytes)
{
    if (bytes <= 0)
        return {};
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KiB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MiB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}
}

Page MainWindow::migrateLegacyPageName(const QString &legacyName, QString *section)
{
    auto setSection = [section](const QString &value) {
        if (section) *section = value;
    };
    const QString key = legacyName.trimmed();
    bool numeric = false;
    const int index = key.toInt(&numeric);
    if (numeric) {
        // Legacy v1.1.0 Page enum: Dashboard(0), Console(1), Servers(2), Players(3), Plugins(4), Addons(5),
        // Performance(6), Configuration(7), Worlds(8), Files(9), Backups(10), Scheduler(11), Settings(12),
        // ImportCenter(13), Extensions(14), LeviCatalogue(15), Optimization(16), Gamerules(17)
        switch (index) {
        case 0: return Page::Dashboard;
        case 1: return Page::Console;
        case 2: return Page::Servers;
        case 3: return Page::Players;
        case 4: setSection(QStringLiteral("plugins")); return Page::Content;
        case 5: setSection(QStringLiteral("addons")); return Page::Content;
        case 6: setSection(QStringLiteral("metrics")); return Page::Performance;
        case 7: setSection(QStringLiteral("general")); return Page::Configuration;
        case 8: setSection(QStringLiteral("worlds")); return Page::Worlds;
        case 9: setSection(QStringLiteral("advanced")); return Page::Configuration;
        case 10: setSection(QStringLiteral("backups")); return Page::Worlds;
        case 11: setSection(QStringLiteral("scheduler")); return Page::Worlds;
        case 12: return Page::Dashboard;
        case 13: setSection(QStringLiteral("import")); return Page::Content;
        case 14: setSection(QStringLiteral("extensions")); return Page::Content;
        case 15: setSection(QStringLiteral("plugins")); return Page::Content;
        case 16: setSection(QStringLiteral("optimization")); return Page::Performance;
        case 17: setSection(QStringLiteral("gamerules")); return Page::Configuration;
        default: return Page::Dashboard;
        }
    }

    const QString lower = key.toLower();
    if (lower == "servers") return Page::Servers;
    if (lower == "console") return Page::Console;
    if (lower == "players") return Page::Players;
    if (lower == "performance") { setSection(QStringLiteral("metrics")); return Page::Performance; }
    if (lower == "optimization") { setSection(QStringLiteral("optimization")); return Page::Performance; }
    if (lower == "content" || lower == "plugins") { setSection(QStringLiteral("plugins")); return Page::Content; }
    if (lower == "addons") { setSection(QStringLiteral("addons")); return Page::Content; }
    if (lower == "extensions") { setSection(QStringLiteral("extensions")); return Page::Content; }
    if (lower == "importcenter" || lower == "import") { setSection(QStringLiteral("import")); return Page::Content; }
    if (lower == "levicatalogue" || lower == "catalogue" || lower == "marketplace") {
        setSection(QStringLiteral("plugins"));
        return Page::Content;
    }
    if (lower == "configuration") { setSection(QStringLiteral("general")); return Page::Configuration; }
    if (lower == "gamerules") { setSection(QStringLiteral("gamerules")); return Page::Configuration; }
    if (lower == "files") { setSection(QStringLiteral("advanced")); return Page::Configuration; }
    if (lower == "worlds") { setSection(QStringLiteral("worlds")); return Page::Worlds; }
    if (lower == "backups") { setSection(QStringLiteral("backups")); return Page::Worlds; }
    if (lower == "scheduler") { setSection(QStringLiteral("scheduler")); return Page::Worlds; }
    if (lower == "settings") { setSection(QStringLiteral("general")); return Page::Settings; }
    if (lower == "updates") { setSection(QStringLiteral("updates")); return Page::Settings; }
    return Page::Dashboard;
}

void MainWindow::migrateObsoleteMarketplaceSettings(QSettings &settings)
{
    // Narrowly scoped cleanup of obsolete provider-only settings and API keys.
    // Never logs credential values and never touches servers, packs, plugins, worlds, or unrelated preferences.
    settings.remove(QStringLiteral("marketplace"));
    settings.remove(QStringLiteral("extensions/leviCatalogue"));
    for (const char *legacyKey : {"curseforge", "mcpedl", "marketplace", "levimc", "github", "bedrinth"})
        settings.remove(QStringLiteral("extensions/registry/%1").arg(QLatin1String(legacyKey)));
    const QString lastSection = settings.value(QStringLiteral("ui/lastSection")).toString().toLower();
    if (lastSection == QLatin1String("marketplace") || lastSection == QLatin1String("levicatalogue")
        || lastSection == QLatin1String("catalogue")) {
        settings.setValue(QStringLiteral("ui/lastSection"), QStringLiteral("plugins"));
    }
}

void MainWindow::migrateLegacySettings()
{
    const int schema = settings_.value("ui/schemaVersion", 1).toInt();
    if (schema < 2) {
        if (settings_.contains("ui/lastPage")) {
            QString section;
            const Page migrated = migrateLegacyPageName(settings_.value("ui/lastPage").toString(), &section);
            settings_.setValue("ui/lastPage", pageIcon(migrated));
            if (!section.isEmpty())
                settings_.setValue("ui/lastSection", section);
        }
        settings_.setValue("ui/schemaVersion", 2);
    }
    if (schema < 3) {
        migrateObsoleteMarketplaceSettings(settings_);
        settings_.setValue("ui/schemaVersion", 3);
    }
}

MainWindow::MainWindow(QWidget *parent, const QString &dataDirectory) : QMainWindow(parent), manager_(dataDirectory)
{
    migrateLegacySettings();
    setWindowTitle(tr("Endstone Manager"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint
                   | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setMinimumSize(940, 620);
    resize(1320, 900);
    setAcceptDrops(true);

    auto *diagnosticsShortcut = new QShortcut(QKeySequence(Qt::Key_F12), this);
    connect(diagnosticsShortcut, &QShortcut::activated, this, &MainWindow::openDiagnostics);
    auto *mute = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")), this);
    connect(mute, &QShortcut::activated, [this] { if (sounds_) sounds_->toggleMute(); });
    auto *prefsShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+,")), this);
    connect(prefsShortcut, &QShortcut::activated, this, [this] { openApplicationSettings(); });
    auto *paletteShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), this);
    paletteShortcut->setObjectName(QStringLiteral("commandPaletteShortcut"));
    connect(paletteShortcut, &QShortcut::activated, this, &MainWindow::openCommandPalette);
    for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
        const Page target = static_cast<Page>(i);
        auto *navShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(i + 1)), this);
        connect(navShortcut, &QShortcut::activated, this, [this, target] { navigate(target); });
    }
    sounds_ = new SoundManager(this);

    shell_ = new QWidget;
    shell_->setObjectName("shell");
    shell_->setAttribute(Qt::WA_StyledBackground);
    shell_->setMouseTracking(true);
    shell_->installEventFilter(this);
    setCentralWidget(shell_);
    particles_ = new FeedbackParticles(shell_);
    vfx_ = new VfxOverlay(shell_);
    qApp->installEventFilter(this);
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (!isActiveWindow() || !isVisible() || isMinimized() || !shell_)
            return;
        const QPoint local = shell_->mapFromGlobal(QCursor::pos());
        const QPoint anchor = shell_->rect().contains(local) ? local : shell_->rect().center();
        triggerVfx(VfxKind::CopyFlash, anchor, theme_.accent);
    });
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
        if (!serverMenu_)
            serverMenu_ = new QMenu(this);
        serverMenu_->clear();
        QStringList favs = settings_.value(QStringLiteral("servers/favorites")).toStringList();
        auto sorted = manager_.servers();
        std::stable_sort(sorted.begin(), sorted.end(), [&favs](const ServerProcess *a, const ServerProcess *b) {
            return favs.contains(a->definition().id) && !favs.contains(b->definition().id);
        });
        auto switchTo = [this](const QString &id) {
            if (manager_.active() && manager_.active()->definition().id == id)
                return;
            if (configWorkspace_ && configWorkspace_->hasUnsavedChanges() && !configWorkspace_->confirmBeforeClose(this))
                return;
            manager_.select(id);
        };
        for (const auto *server : sorted) {
            const auto def = server->definition();
            const bool isFav = favs.contains(def.id);
            const QString tag = !def.leviLamina.isEmpty() ? QStringLiteral("LeviLamina")
                : !def.endstone.isEmpty() ? QStringLiteral("Endstone") : QStringLiteral("Bedrock");
            auto *item = serverMenu_->addAction(
                QString("%1%2  ·  %3  ·  %4").arg(isFav ? QStringLiteral("★ ") : QString{}, def.name, tag, server->status()),
                this, [switchTo, id = def.id] { switchTo(id); });
            item->setCheckable(true);
            item->setChecked(server == manager_.active());
        }
        if (!serverMenu_->isEmpty())
            serverMenu_->addSeparator();
        if (auto *active = manager_.active()) {
            const QString activeId = active->definition().id;
            const bool isFav = favs.contains(activeId);
            serverMenu_->addAction(isFav ? tr("Remove from favorites") : tr("Pin as favorite server"), this, [this, activeId, isFav] {
                QStringList list = settings_.value(QStringLiteral("servers/favorites")).toStringList();
                if (isFav) list.removeAll(activeId);
                else if (!list.contains(activeId)) list.push_back(activeId);
                settings_.setValue(QStringLiteral("servers/favorites"), list);
                showToast(isFav ? tr("Removed server from favorites") : tr("Pinned server as favorite"));
            });
            serverMenu_->addAction(tr("Open server folder"), this, [active] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(active->definition().directory));
            });
            serverMenu_->addAction(tr("Advanced file browser…"), this, &MainWindow::openFilesDialog);
            serverMenu_->addSeparator();
        }
        serverMenu_->addAction(tr("Manage servers"), this, [this] { navigate(Page::Servers); });
        serverMenu_->popup(where);
    };
    sidebar_->settingsRequested = [this](const QPoint &where) { openSettingsMenu(where); };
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
    toastCountdown_ = new QWidget(toast_);
    toastCountdown_->setObjectName(QStringLiteral("toastCountdownBar"));
    toastCountdown_->setAttribute(Qt::WA_TransparentForMouseEvents);
    toastCountdown_->setFixedHeight(2);
    toast_->hide();
    toastAnimation_.setTargetObject(toast_);
    toastAnimation_.setPropertyName("pos");
    toastAnimation_.setDuration(design::motion::toastMs);
    toastAnimation_.setEasingCurve(design::motion::standardEase);
    toastTimer_.setSingleShot(true);
    connect(&toastTimer_, &QTimer::timeout, this, [this] {
        if (!toast_ || !toast_->isVisible())
            return;
        if (animationsEnabled())
            AnimationEngine::instance().animateToast(toast_, toastPosition(), false);
        else
            toast_->hide();
    });

    dropOverlay_ = new QFrame(shell_);
    dropOverlay_->setObjectName(QStringLiteral("globalDropOverlay"));
    dropOverlay_->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *dropLay = new QVBoxLayout(dropOverlay_);
    dropLay->setAlignment(Qt::AlignCenter);
    dropLay->setSpacing(10);
    auto *dropTitle = label(tr("Drop content to auto-detect & install"), "heading", dropOverlay_);
    dropTitle->setAlignment(Qt::AlignCenter);
    dropOverlayLabel_ = label(tr("Supports .mcaddon · .mcpack · .mcworld · .mctemplate · .zip · .whl · .dll · .so · pack/world folders"), "caption", dropOverlay_);
    dropOverlayLabel_->setAlignment(Qt::AlignCenter);
    dropLay->addWidget(dropTitle);
    dropLay->addWidget(dropOverlayLabel_);
    dropOverlay_->hide();

    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        if (dashboard_) dashboard_->setServer(manager_.active());
        updateDashboardBackupReadiness();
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
    connect(&maintenance_, &Maintenance::changed, this, [this] {
        updateStatus();
        updateDashboardBackupReadiness();
    });
    connect(&maintenance_, &Maintenance::operationFeedback, this, [this](const QString &id, const QString &action,
                                                                        bool started, bool succeeded) {
        if (!manager_.active() || manager_.active()->definition().id != id) return;
        const bool backup = action == "backup" || action == "restore" || action == "verify";
        if (started) sounds_->play(backup ? "backups/start" : "backups/task");
        else if (!succeeded) sounds_->play("backups/failed");
        else if (action == "restore") {
            sounds_->play("backups/restore");
            triggerVfx(VfxKind::BackupRestoreWave, stack_->mapTo(shell_, QPoint(stack_->width() / 2, stack_->height() / 2)), theme_.info);
        } else if (action == "verify") {
            sounds_->play("backups/verified");
            triggerVfx(VfxKind::BackupVerifyCheck, stack_->mapTo(shell_, QPoint(stack_->width() - 94, 91)), theme_.success);
        } else {
            sounds_->play("backups/completed");
            if (action == "backup")
                triggerVfx(VfxKind::BackupConfetti, stack_->mapTo(shell_, QPoint(stack_->width() - 94, 91)), theme_.accent);
        }
    });
    connect(&maintenance_, &Maintenance::databaseProgressChanged, this, [this](const QString &id, int percent) {
        if (!manager_.active() || id != manager_.active()->definition().id || percent != 100) return;
        const auto anchor = stack_->mapTo(shell_, QPoint(stack_->width() - 94, 91));
        triggerVfx(VfxKind::BackupConfetti, anchor, theme_.accent);
    });
    connect(&maintenance_, &Maintenance::event, this, [this](const QString &id, const QString &text) {
        if (manager_.active() && manager_.active()->definition().id == id) {
            if (dashboard_) dashboard_->activity(text);
            showToast(text);
        }
        if (perfWorkspace_)
            perfWorkspace_->recordMaintenance(id, text);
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

    notificationCenter_ = new NotificationCenter(notifications_, shell_);
    notificationCenter_->openSettingsRequested = [this] { openApplicationSettings(QStringLiteral("notifications")); };
    notificationCenter_->repositionIn(shell_->rect());
    connect(&notifications_, &alerts::NotificationService::changed, this, [this] {
        if (notificationBell_)
            notificationBell_->setUnreadCount(notifications_.unreadCount(), notifications_.activeCriticalCount() > 0);
        syncDashboardAlerts();
    });
    connect(&notifications_, &alerts::NotificationService::toastRequested, this, [this](const alerts::AlertRecord &rec) {
        if (rec.severity == alerts::AlertSeverity::Critical) {
            showDiagnosticToast(rec.title, theme_.error);
            triggerVfx(VfxKind::AlertCriticalPing, QPoint(shell_->width() - 56, 36), theme_.error);
        } else if (rec.severity == alerts::AlertSeverity::Warning)
            showDiagnosticToast(rec.title, theme_.warning);
        else
            showToast(rec.title);
    });
    connect(&notifications_, &alerts::NotificationService::soundCueRequested, this, [this](alerts::AlertSoundCue cue) {
        if (!sounds_) return;
        switch (cue) {
        case alerts::AlertSoundCue::Recovery: sounds_->playEvent(SoundEvent::AlertRecovery); break;
        case alerts::AlertSoundCue::Critical: sounds_->playEvent(SoundEvent::AlertCritical); break;
        case alerts::AlertSoundCue::Warning:  sounds_->playEvent(SoundEvent::AlertWarning); break;
        case alerts::AlertSoundCue::Success:  sounds_->playEvent(SoundEvent::AlertSuccess); break;
        case alerts::AlertSoundCue::Info:     sounds_->playEvent(SoundEvent::AlertInfo); break;
        }
    });
    connect(&notifications_, &alerts::NotificationService::navigationRequested, this,
            [this](alerts::AlertTarget target, const QString &section) {
                if (notificationCenter_) notificationCenter_->setOpen(false, animationsEnabled());
                showNormal();
                raise();
                activateWindow();
                switch (target) {
                case alerts::AlertTarget::Dashboard:     navigate(Page::Dashboard); break;
                case alerts::AlertTarget::Console:       navigate(Page::Console); break;
                case alerts::AlertTarget::Performance:   navigate(Page::Performance, section); break;
                case alerts::AlertTarget::Players:       navigate(Page::Players); break;
                case alerts::AlertTarget::Backups:       navigate(Page::Worlds, QStringLiteral("backups")); break;
                case alerts::AlertTarget::Configuration: navigate(Page::Configuration, section); break;
                case alerts::AlertTarget::Content:       navigate(Page::Content, section.isEmpty() ? QStringLiteral("compatibility") : section); break;
                case alerts::AlertTarget::Diagnostics:   openDiagnostics(); break;
                case alerts::AlertTarget::Settings:      openApplicationSettings(section); break;
                case alerts::AlertTarget::None:          break;
                }
            });

    applyAppearance();
    navigate(Page::Dashboard);
    observeCompanion();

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
    qApp->removeEventFilter(this);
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
    titleBar_ = bar;
    bar->setObjectName("titleBar");
    bar->setFixedHeight(50);
    bar->installEventFilter(this);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(14, 0, 8, 0);
    layout->setSpacing(10);

    // Left drag area with restored crisp version badge (Item 24)
    dragArea_ = new QWidget;
    dragArea_->installEventFilter(this);
    auto *dragLayout = new QHBoxLayout(dragArea_);
    dragLayout->setContentsMargins(2, 0, 0, 0);
    dragLayout->setSpacing(8);
    logo_ = label({});
    logo_->hide();
    auto *verBadge = label(QStringLiteral("v2.0.0-ender-dragon"), "version", dragArea_);
    verBadge->setStyleSheet(QStringLiteral(
        "color: #C77DFF; background: rgba(157, 78, 221, 0.14);"
        "border: 1px solid rgba(157, 78, 221, 0.45); border-radius: 6px;"
        "padding: 2px 8px; font-size: 10px; font-weight: 700;"));
    dragLayout->addWidget(verBadge, 0, Qt::AlignVCenter);
    dragLayout->addStretch();
    for (auto *child : dragArea_->findChildren<QWidget *>())
        child->setAttribute(Qt::WA_TransparentForMouseEvents);
    layout->addWidget(dragArea_, 1);

    // Centered Phoenix v2.0 Global Search Bar pill -> zero overlap (Item 1)
    globalSearchBtn_ = new QPushButton(QString{}, bar);
    globalSearchBtn_->setObjectName(QStringLiteral("globalSearchBar"));
    globalSearchBtn_->setAccessibleName(tr("Search logs, players, commands (Ctrl+K)"));
    globalSearchBtn_->setCursor(Qt::PointingHandCursor);
    globalSearchBtn_->setFixedHeight(34);
    globalSearchBtn_->setMinimumWidth(360);
    globalSearchBtn_->setMaximumWidth(520);
    auto *searchLay = new QHBoxLayout(globalSearchBtn_);
    searchLay->setContentsMargins(12, 0, 8, 0);
    searchLay->setSpacing(8);
    auto *searchIc = label({}, nullptr, globalSearchBtn_);
    searchIc->setObjectName(QStringLiteral("globalSearchIcon"));
    searchIc->setFixedSize(16, 16);
    searchIc->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *searchTxt = label(tr("Search logs, players, commands..."), "caption", globalSearchBtn_);
    searchTxt->setAttribute(Qt::WA_TransparentForMouseEvents);
    searchTxt->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 500;"));
    auto *kbd = label(QStringLiteral("Ctrl+K"), "version", globalSearchBtn_);
    kbd->setAttribute(Qt::WA_TransparentForMouseEvents);
    kbd->setStyleSheet(QStringLiteral(
        "font-size: 10px; padding: 2px 7px; border-radius: 5px;"
        "background: rgba(255,255,255,0.06); border: 1px solid rgba(255,255,255,0.12);"));
    searchLay->addWidget(searchIc);
    searchLay->addWidget(searchTxt, 1);
    searchLay->addWidget(kbd);
    connect(globalSearchBtn_, &QPushButton::clicked, this, &MainWindow::openCommandPalette);
    layout->addWidget(globalSearchBtn_, 2, Qt::AlignCenter);

    auto *rightDrag = new QWidget(bar);
    rightDrag_ = rightDrag;
    rightDrag->installEventFilter(this);
    auto *rightRow = new QHBoxLayout(rightDrag);
    rightRow->setContentsMargins(0, 0, 0, 0);
    rightRow->setSpacing(8);
    rightRow->addStretch();

    globalHealthPill_ = label(tr("● Global Health: Ready"), nullptr, rightDrag);
    globalHealthPill_->setObjectName(QStringLiteral("globalHealthPill"));
    globalHealthPill_->setAttribute(Qt::WA_TransparentForMouseEvents);
    rightRow->addWidget(globalHealthPill_, 0, Qt::AlignVCenter);

    notificationBell_ = new NotificationBellButton(rightDrag);
    connect(notificationBell_, &QToolButton::clicked, this, &MainWindow::toggleNotificationCenter);
    rightRow->addWidget(notificationBell_, 0, Qt::AlignVCenter);
    layout->addWidget(rightDrag, 1);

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
    layout->addWidget(label(tr("Endstone Manager  ·  v%1").arg(ENDSTONE_VERSION), "caption"));
    return bar;
}

QWidget *MainWindow::makePage(Page page)
{
    if (page == Page::Dashboard) {
        auto *scroll = new QScrollArea(stack_);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        dashboard_ = new Dashboard(monitoring_, scroll);
        dashboard_->setObjectName("pageRoot");
        dashboard_->notify = [this](const QString &message) { showToast(message); };
        dashboard_->configureAlerts = [this](const QString &id) { resourceSettings(id); };
        dashboard_->forceStopRequested = [this] { confirmForceStop(manager_.active()); };
        dashboard_->consoleRequested = [this] { navigate(Page::Console); };
        dashboard_->playersRequested = [this] { navigate(Page::Players); };
        dashboard_->performanceRequested = [this] { navigate(Page::Performance, QStringLiteral("overview")); };
        dashboard_->configurationRequested = [this] { navigate(Page::Configuration); };
        dashboard_->contentRequested = [this] { navigate(Page::Content); };
        dashboard_->worldsRequested = [this] { navigate(Page::Worlds); };
        dashboard_->serversRequested = [this] { navigate(Page::Servers); };
        dashboard_->createServerRequested = [this] {
            navigate(Page::Servers);
            if (serversPage_) {
                if (auto *btn = serversPage_->findChild<QPushButton *>(QStringLiteral("createServer")))
                    btn->click();
            }
        };
        dashboard_->importServerRequested = [this] {
            navigate(Page::Servers);
            if (serversPage_) {
                if (auto *btn = serversPage_->findChild<QPushButton *>(QStringLiteral("importServer")))
                    btn->click();
            }
        };
        dashboard_->filesRequested = [this] { openFilesDialog(); };
        dashboard_->companionRequested = [this] {
            if (!editCompanionSettings(this)) return;
            monitoring_.reload();
            showToast(tr("Companion settings saved"));
            triggerVfx(VfxKind::SaveShimmer, shell_->rect().center(), theme_.accent);
        };
        dashboard_->networkDoctorRequested = [this] {
            auto *srv = manager_.active();
            if (!srv) { showToast(tr("Select a server first to run Network Doctor.")); return; }
            auto *dialog = new NetworkDoctorDialog(manager_, srv->definition(), {}, theme_, animationsEnabled(), this);
            dialog->notify = [this](const QString &msg) { showToast(msg); };
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->open();
        };
        dashboard_->healthReportRequested = [this] { openHealthReport(); };
        dashboard_->setServer(manager_.active());
        dashboard_->setAppearance(theme_, animationsEnabled());
        updateDashboardBackupReadiness();
        scroll->setWidget(dashboard_);
        return scroll;
    }
    if (page == Page::Servers) {
        serversPage_ = new ServersPage(manager_, monitoring_, stack_);
        serversPage_->openConsole = [this] { navigate(Page::Console); };
        serversPage_->openFiles = [this] { openFilesDialog(); };
        serversPage_->notify = [this](const QString &text) { showToast(text); };
        serversPage_->forceStop = [this](ServerProcess *server) { confirmForceStop(server); };
        serversPage_->setAppearance(theme_, animationsEnabled());
        return serversPage_;
    }
    if (page == Page::Console) {
        console_ = new ConsolePage(manager_, stack_);
        console_->notify = [this](const QString &message) { showToast(message); };
        console_->forceStop = [this](ServerProcess *server) { confirmForceStop(server); };
        console_->openSettings = [this] { consoleSettings(); };
        console_->fullScreen = [this] { toggleConsoleFullScreen(); };
        console_->setAppearance(theme_, animationsEnabled());
        return console_;
    }
    if (page == Page::Players) {
        auto *players = new PlayersPage(manager_, playerRecords_, false, stack_);
        players->setAppearance(theme_, animationsEnabled());
        return players;
    }
    if (page == Page::Performance) {
        perfWorkspace_ = new PerformanceWorkspace(manager_, monitoring_, stack_);
        perfWorkspace_->setAppearance(theme_, animationsEnabled());
        return perfWorkspace_;
    }
    if (page == Page::Content) {
        contentWorkspace_ = new ContentWorkspace(manager_, stack_);
        contentWorkspace_->setAppearance(theme_, animationsEnabled());
        contentWorkspace_->openPerformance = [this] { navigate(Page::Performance, QStringLiteral("metrics")); };
        contentWorkspace_->openOptimization = [this] { navigate(Page::Performance, QStringLiteral("optimization")); };
        contentWorkspace_->retryCompanion = [this] {
            if (auto *server = manager_.active(); server && server->companion().canRetry()) {
                server->companion().retry();
                showToast(tr("Retrying companion connection…"));
            } else {
                navigate(Page::Dashboard);
            }
        };
        contentWorkspace_->openCompanionSettings = [this] {
            if (!editCompanionSettings(this)) return;
            monitoring_.reload();
            showToast(tr("Companion settings saved"));
            triggerVfx(VfxKind::SaveShimmer, shell_->rect().center(), theme_.accent);
        };
        contentWorkspace_->editPluginConfig = [this] {
            navigate(Page::Configuration, QStringLiteral("advanced"));
            if (configWorkspace_) configWorkspace_->openPluginFile();
        };
        contentWorkspace_->notify = [this](const QString &text) { showToast(text); };
        contentWorkspace_->addonInstalled = [this](const QString &) {
            triggerVfx(VfxKind::AddonInstallPop, stack_->mapTo(shell_, QPoint(stack_->width() / 2, 120)), theme_.success);
        };
        connect(&contentWorkspace_->compatibilityService(), &content::compat::CompatibilityService::scanStarted,
                this, [this] {
                    if (sounds_) sounds_->playEvent(SoundEvent::CompatScanStart);
                    triggerVfx(VfxKind::CompatScanRadar, stack_->mapTo(shell_, QPoint(stack_->width() / 2, stack_->height() / 2)), theme_.info);
                });
        connect(&contentWorkspace_->compatibilityService(), &content::compat::CompatibilityService::scanFinished,
                this, [this](const content::compat::CompatibilityReport &report) {
                    notifications_.syncCompatibilityReport(report);
                    if (report.criticalIssueCount() == 0 && report.errorIssueCount() == 0 && report.warningIssueCount() == 0)
                        triggerVfx(VfxKind::CompatCleanShield, stack_->mapTo(shell_, QPoint(stack_->width() / 2, 140)), theme_.success);
                    if (sounds_) {
                        if (report.criticalIssueCount() > 0 || report.errorIssueCount() > 0)
                            sounds_->playEvent(SoundEvent::CompatScanCritical);
                        else if (report.warningIssueCount() > 0)
                            sounds_->playEvent(SoundEvent::CompatScanWarning);
                        else
                            sounds_->playEvent(SoundEvent::CompatScanClean);
                    }
                });
        return contentWorkspace_;
    }
    if (page == Page::Configuration) {
        configWorkspace_ = new ConfigurationWorkspace(manager_, stack_);
        configWorkspace_->setAppearance(theme_, animationsEnabled());
        configWorkspace_->openAdvancedFiles = [this] { openFilesDialog(); };
        configWorkspace_->openWorlds = [this] { navigate(Page::Worlds, QStringLiteral("worlds")); };
        configWorkspace_->openPlayers = [this] { navigate(Page::Players); };
        configWorkspace_->openOptimization = [this] { navigate(Page::Performance, QStringLiteral("optimization")); };
        configWorkspace_->notify = [this](const QString &text) {
            showToast(text);
            if (text.contains(QLatin1String("saved"), Qt::CaseInsensitive))
                triggerVfx(VfxKind::SaveShimmer, stack_->mapTo(shell_, QPoint(stack_->width() / 2, 92)), theme_.accent);
        };
        return configWorkspace_;
    }
    if (page == Page::Worlds) {
        worldsWorkspace_ = new WorldsWorkspace(manager_, maintenance_, stack_);
        worldsWorkspace_->setAppearance(theme_, animationsEnabled());
        worldsWorkspace_->openWorldPacks = [this](const QString &world) {
            navigate(Page::Content, QStringLiteral("addons"));
            if (contentWorkspace_) contentWorkspace_->selectWorld(world);
        };
        return worldsWorkspace_;
    }
    if (page == Page::Settings) {
        SettingsWorkspace::Callbacks cb;
        cb.onLightChanged = [this](bool light) {
            light_ = light;
            settings_.setValue("appearance/light", light);
            applyAppearance();
            showToast(light ? tr("Light theme applied") : tr("Dark theme applied"));
        };
        cb.onAnimatedChanged = [this](bool animated) {
            animated_ = animated;
            settings_.setValue("appearance/animations", animated);
            MotionController::instance().syncFromLegacyMode(animated ? 2 : 1, true);
            applyAppearance();
            showToast(animated ? tr("Animations on") : tr("Reduced motion on"));
        };
        cb.onConsoleSettings = [this] { consoleSettings(); };
        cb.onResourceSettings = [this] { resourceSettings(); };
        cb.onCompanionSettings = [this] {
            if (!editCompanionSettings(this)) return;
            monitoring_.reload();
            showToast(tr("Companion settings saved"));
        };
        cb.onAppearanceChanged = [this] { applyAppearance(); };
        cb.onTypographyApplied = [this] {
            const auto cp = ConsolePreferences::load();
            for (auto *server : manager_.servers())
                server->setConsolePreferences(cp);
            if (console_)
                console_->reloadPreferences();
            applyAppearance();
        };
        cb.onMotionApplied = [this] {
            animated_ = MotionController::instance().legacyMode() > 0;
            settings_.setValue("appearance/animations", animated_);
            applyAppearance();
        };
        cb.onOpenDiagnostics = [this] { openDiagnostics(); };
        cb.onOpenAbout = [this] { showAbout(this, [this] { checkForManagerUpdates(); }); };
        cb.onOpenDownloads = [this] { showDownloadQueue(this); };
        cb.onOpenServers = [this] { navigate(Page::Servers); };
        cb.onOpenContent = [this] { navigate(Page::Content, QStringLiteral("mcpedl")); };
        cb.onApproveApplicationExit = [this] { return confirmApplicationExit(); };
        cb.onStatusMessage = [this](const QString &msg) { showToast(msg); };

        settingsWorkspace_ = new SettingsWorkspace(manager_, notifications_, *sounds_, light_, animated_, theme_, std::move(cb), stack_);
        settingsTabs_ = settingsWorkspace_->tabs();
        typographyPage_ = settingsWorkspace_->typographyPage();
        motionPage_ = settingsWorkspace_->motionPage();
        notificationSettingsPage_ = settingsWorkspace_->notificationSettingsPage();
        soundSettingsPage_ = settingsWorkspace_->soundSettingsPage();
        updatesPage_ = settingsWorkspace_->updatesPage();
        return settingsWorkspace_;
    }
    Q_UNREACHABLE();
}

void MainWindow::navigate(Page page, const QString &section)
{
    const int idx = static_cast<int>(page);
    if (idx < 0 || idx >= static_cast<int>(Page::Count))
        return;
    if (consoleFullScreen_ && page != Page::Console)
        toggleConsoleFullScreen();
    auto *&selected = pages_[idx];
    const bool switchingPage = !selected || stack_->currentWidget() != selected;
    if (switchingPage) {
        transition_->finish();
        if (!selected) {
            selected = makePage(page);
            selected->setProperty("pageIndex", idx);
            stack_->addWidget(selected);
            controls::enhanceTree(selected, theme_);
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
        sidebar_->select(page);
        transition_->play(outgoing, direction);
        if (animationsEnabled())
            PageTransition::scheduleCardSettle(selected);
    }

    if (!section.isEmpty()) {
        if (page == Page::Performance && perfWorkspace_) perfWorkspace_->openSection(section);
        else if (page == Page::Content && contentWorkspace_) contentWorkspace_->openSection(section);
        else if (page == Page::Configuration && configWorkspace_) configWorkspace_->openSection(section);
        else if (page == Page::Worlds && worldsWorkspace_) worldsWorkspace_->openSection(section);
        else if (page == Page::Settings && settingsWorkspace_) settingsWorkspace_->openSection(section);
    }
}

void MainWindow::openSettingsMenu(const QPoint &where)
{
    if (!settingsMenu_)
        settingsMenu_ = new QMenu(this);
    settingsMenu_->setObjectName("appSettingsMenu");
    settingsMenu_->clear();

    auto *prefs = settingsMenu_->addAction(tr("Application Settings…"), this, [this] { openApplicationSettings(); });
    prefs->setObjectName("openApplicationSettingsAction");
    settingsMenu_->addAction(light_ ? tr("Switch to Dark Theme") : tr("Switch to Light Theme"), this, [this] {
        light_ = !light_;
        settings_.setValue("appearance/light", light_);
        applyAppearance();
        showToast(light_ ? tr("Light theme applied") : tr("Dark theme applied"));
    });
    settingsMenu_->addSeparator();
    auto *updatesAct = settingsMenu_->addAction(tr("Updates…"), this, [this] {
        openApplicationSettings(QStringLiteral("updates"));
    });
    updatesAct->setObjectName(QStringLiteral("openUpdatesSettingsAction"));
    settingsMenu_->addAction(tr("Legacy Update Center…"), this, [this] {
        showUpdateCenter(this, manager_.active(),
            [this] { navigate(Page::Servers); },
            [this] { navigate(Page::Content, QStringLiteral("plugins")); },
            [this] { navigate(Page::Content, QStringLiteral("mcpedl")); },
            [this] { checkForManagerUpdates(); });
    });
    settingsMenu_->addAction(tr("Diagnostics Center (F12)"), this, &MainWindow::openDiagnostics);
    settingsMenu_->addAction(tr("About Endstone Manager"), this, [this] { showAbout(this, [this] { checkForManagerUpdates(); }); });
    settingsMenu_->popup(where);
}

void MainWindow::checkForManagerUpdates()
{
    openApplicationSettings(QStringLiteral("updates"));
    if (updatesPage_)
        updatesPage_->checkAllUpdates(true);
}

void MainWindow::openApplicationSettings(const QString &initialTab)
{
    navigate(Page::Settings, initialTab.isEmpty() ? QStringLiteral("general") : initialTab);
}

void MainWindow::handleDroppedPath(const QString &path)
{
    auto *active = manager_.active();
    if (!active) {
        showToast(tr("Select or create a server first before importing dropped content."));
        return;
    }
    const ServerDefinition def = active->definition();
    const QString fileName = QFileInfo(path).fileName();
    showToast(tr("Inspecting %1…").arg(fileName));
    auto *watcher = new QFutureWatcher<content::ImportReview>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, path, fileName] {
        const content::ImportReview rev = watcher->result();
        watcher->deleteLater();
        if (!rev.error.isEmpty()) {
            showToast(rev.error);
            return;
        }
        QString detected = tr("package");
        if (rev.kind == content::ImportReview::Kind::World)
            detected = tr("Bedrock world");
        else if (rev.kind == content::ImportReview::Kind::Plugin)
            detected = tr("server plugin/mod");
        else if (rev.kind == content::ImportReview::Kind::Packs)
            detected = tr("%1 add-on pack(s)").arg(rev.packs.packs.size());

        navigate(Page::Content, QStringLiteral("import"));
        if (contentWorkspace_ && contentWorkspace_->importPage())
            contentWorkspace_->importPage()->inspectPath(path);
        showToast(tr("Detected %1 — ready to install %2").arg(detected, fileName));
    });
    watcher->setFuture(QtConcurrent::run([path, def] { return content::inspectImport(path, def); }));
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        for (const QUrl &url : event->mimeData()->urls()) {
            if (url.isLocalFile()) {
                event->acceptProposedAction();
                if (dropOverlay_ && shell_) {
                    dropOverlay_->setGeometry(shell_->rect().adjusted(10, 10, -10, -10));
                    dropOverlay_->raise();
                    dropOverlay_->show();
                }
                return;
            }
        }
    }
    QMainWindow::dragEnterEvent(event);
}

void MainWindow::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
        return;
    }
    QMainWindow::dragMoveEvent(event);
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent *event)
{
    if (dropOverlay_)
        dropOverlay_->hide();
    QMainWindow::dragLeaveEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (dropOverlay_)
        dropOverlay_->hide();
    if (!event->mimeData() || !event->mimeData()->hasUrls()) {
        QMainWindow::dropEvent(event);
        return;
    }
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            event->acceptProposedAction();
            handleDroppedPath(url.toLocalFile());
            return;
        }
    }
    QMainWindow::dropEvent(event);
}

void MainWindow::startBackgroundAutoDownload(const updates::ManagerReleaseInfo &release)
{
    const auto mode = updates::detectInstallMode();
    if (mode == updates::InstallMode::LinuxSystemManaged)
        return;
    const auto *asset = updates::managerUpdateAsset(release, mode);
    if (!asset)
        return;
    if (!startupSelfUpdater_)
        startupSelfUpdater_ = new updates::SelfUpdateController(this);
    if (startupSelfUpdater_->isPreparedFor(release.version, mode) || startupSelfUpdater_->busy())
        return;
    autoDownloadingVersion_ = release.version;
    const QString tag = release.tagName.isEmpty() ? (QStringLiteral("v") + release.version) : release.tagName;
    connect(startupSelfUpdater_, &updates::SelfUpdateController::stageCompleted, this,
        [this, tag, ver = release.version](bool ok, const QString &, const QString &) {
            if (autoDownloadingVersion_ == ver)
                autoDownloadingVersion_.clear();
            if (ok && (!updateDialog_ || !updateDialog_->isVisible())) {
                showToast(tr("Update %1 downloaded & verified — ready to restart.").arg(tag));
                triggerVfx(VfxKind::UpdateReadySparkles, QPoint(shell_->width() / 2, 110), theme_.accent);
            }
        }, Qt::SingleShotConnection);
    startupSelfUpdater_->downloadAndStage(release, *asset, mode);
}

void MainWindow::showUpdateAvailableDialog(const updates::ManagerReleaseInfo &release)
{
    const QString installed = QCoreApplication::applicationVersion();
    if (updateDialog_) {
        updateDialog_->raise();
        updateDialog_->activateWindow();
        return;
    }

    if (!startupSelfUpdater_)
        startupSelfUpdater_ = new updates::SelfUpdateController(this);

    const auto mode = updates::detectInstallMode();
    const auto *assetPtr = updates::managerUpdateAsset(release, mode);
    const bool hasAsset = (assetPtr != nullptr && mode != updates::InstallMode::LinuxSystemManaged);
    const updates::ReleaseAssetInfo asset = hasAsset ? *assetPtr : updates::ReleaseAssetInfo{};
    const QString tag = release.tagName.isEmpty() ? (QStringLiteral("v") + release.version) : release.tagName;

    auto *dlg = new QDialog(this);
    updateDialog_ = dlg;
    dlg->setObjectName(QStringLiteral("updateAvailableDialog"));
    dialogs::DialogTransition::attach(dlg, dialogs::Profile::Utility);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("Update Available — Endstone Manager %1").arg(tag));
    dlg->resize(660, 540);

    auto *root = new QVBoxLayout(dlg);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);

    auto *header = new PageHeader(
        tr("A new version of Endstone Manager is available"),
        tr("Installed v%1 → Available %2").arg(installed, tag),
        dlg);
    header->setContextBadge(release.prerelease ? tr("Preview") : tr("Update Available"),
                            release.prerelease ? NoticeTone::Warning : NoticeTone::Accent);
    header->setAppearance(theme_);
    root->addWidget(header);

    // Compact metadata pill row: channel · size · install mode
    QStringList metaParts;
    metaParts << (release.prerelease ? tr("Preview") : tr("Stable"));
    if (release.publishedAt.isValid())
        metaParts << release.publishedAt.toLocalTime().date().toString(QStringLiteral("yyyy-MM-dd"));
    if (hasAsset && asset.sizeBytes > 0)
        metaParts << formatUpdateBytes(asset.sizeBytes);
    metaParts << updates::installModeLabel(mode);
    if (hasAsset)
        metaParts << tr("Seamless in-app update (no Setup window)");
    auto *metaLbl = label(metaParts.join(QStringLiteral(" · ")), "caption", dlg);
    metaLbl->setObjectName(QStringLiteral("updateAvailableMeta"));
    metaLbl->setWordWrap(true);
    root->addWidget(metaLbl);

    auto *notesBrowser = updates::createSafeReleaseNotesBrowser(dlg);
    notesBrowser->setObjectName(QStringLiteral("updateAvailableNotes"));
    const QString fallbackNotes = release.rawNotes.isEmpty()
        ? tr("Download and apply this verified update automatically right inside Endstone Manager.")
        : release.rawNotes;
    updates::setSafeReleaseMarkdown(notesBrowser, fallbackNotes);
    root->addWidget(notesBrowser, 1);

    // Dynamic inline progress bar & live phase status
    auto *progress = new QProgressBar(dlg);
    progress->setObjectName(QStringLiteral("updateAvailableProgress"));
    progress->setTextVisible(false);
    progress->setFixedHeight(8);
    progress->setRange(0, 1000);
    progress->hide();
    const auto paintProgress = [this, progress](bool error) {
        progress->setStyleSheet(QStringLiteral("QProgressBar { background: %1; border: 0; border-radius: 4px; } "
            "QProgressBar::chunk { background: %2; border-radius: 4px; }")
            .arg(theme_.inset.name(), (error ? theme_.error : theme_.accent).name()));
    };
    paintProgress(false);
    controls::attachSmoothProgress(progress, theme_);
    root->addWidget(progress);

    auto *statusLbl = label({}, "caption", dlg);
    statusLbl->setObjectName(QStringLiteral("updateAvailableStatus"));
    statusLbl->setWordWrap(true);
    statusLbl->hide();
    root->addWidget(statusLbl);

    auto *autoDownloadCheck = new QCheckBox(tr("Automatically download future updates in the background"), dlg);
    autoDownloadCheck->setObjectName(QStringLiteral("updateAutoDownloadCheck"));
    autoDownloadCheck->setChecked(updates::UpdatePreferences::load().autoDownload);
    connect(autoDownloadCheck, &QCheckBox::toggled, dlg, [](bool checked) {
        auto p = updates::UpdatePreferences::load();
        p.autoDownload = checked;
        p.save();
    });
    root->addWidget(autoDownloadCheck);

    auto *footer = new QHBoxLayout;
    footer->setSpacing(8);

    auto *skipBtn = new ActionButton(tr("Skip This Version"));
    skipBtn->setObjectName(QStringLiteral("updateSkipVersionButton"));
    skipBtn->setAppearance(theme_, animationsEnabled());
    connect(skipBtn, &QPushButton::clicked, dlg, [dlg, ver = release.version] {
        auto p = updates::UpdatePreferences::load();
        p.dismissedVersion = ver;
        p.save();
        dlg->reject();
    });
    footer->addWidget(skipBtn);
    footer->addStretch();

    auto *laterBtn = new ActionButton(tr("Remind Me Later"));
    laterBtn->setObjectName(QStringLiteral("updateRemindLaterButton"));
    laterBtn->setAppearance(theme_, animationsEnabled());
    footer->addWidget(laterBtn);

    auto *updateBtn = new ActionButton(
        hasAsset ? tr("Update Now") : tr("Open Updates…"), QStringLiteral("updates"), true);
    updateBtn->setObjectName(QStringLiteral("updateNowButton"));
    updateBtn->setAppearance(theme_, animationsEnabled());
    footer->addWidget(updateBtn);
    root->addLayout(footer);

    // State machine for dynamic in-place download → verify → auto-restart
    auto verifiedPath = std::make_shared<QString>();
    auto autoApplyArmed = std::make_shared<bool>(false);
    auto countdownSec = std::make_shared<int>(0);
    auto waitingForServers = std::make_shared<bool>(false);
    auto clock = std::make_shared<QElapsedTimer>();
    auto *restartTimer = new QTimer(dlg);
    restartTimer->setInterval(1000);
    auto *stopPollTimer = new QTimer(dlg);
    stopPollTimer->setInterval(120);
    auto stopDeadline = std::make_shared<QElapsedTimer>();

    const auto cancelCountdown = [restartTimer, stopPollTimer, countdownSec, waitingForServers] {
        restartTimer->stop();
        stopPollTimer->stop();
        *countdownSec = 0;
        *waitingForServers = false;
    };

    const auto handOffInstall = [this, dlg, release, asset, mode, verifiedPath, statusLbl, updateBtn, laterBtn, skipBtn, cancelCountdown] {
        cancelCountdown();
        if (!confirmApplicationExit()) {
            statusLbl->setText(tr("Finish open work, then click Restart Now to apply the verified update."));
            statusLbl->show();
            updateBtn->setText(tr("Restart Now"));
            updateBtn->setEnabled(true);
            laterBtn->setText(tr("Later"));
            laterBtn->setEnabled(true);
            skipBtn->setEnabled(true);
            return;
        }
        statusLbl->setText(tr("Applying verified update and restarting…"));
        statusLbl->show();
        updateBtn->setEnabled(false);
        laterBtn->setEnabled(false);
        skipBtn->setEnabled(false);
        QString error;
        if (!startupSelfUpdater_->applyVerifiedPackage(release, asset, *verifiedPath, mode, &manager_, &error)) {
            statusLbl->setText(error);
            updateBtn->setText(tr("Retry Restart"));
            updateBtn->setEnabled(true);
            laterBtn->setText(tr("Close"));
            laterBtn->setEnabled(true);
            skipBtn->setEnabled(true);
        }
    };

    const auto enterReadyState = [this, hasAsset, statusLbl, progress, paintProgress, updateBtn, laterBtn, skipBtn,
                                  autoApplyArmed, countdownSec, restartTimer, handOffInstall](bool autoRestart) {
        if (!hasAsset)
            return;
        progress->setRange(0, 1000);
        progress->setValue(1000);
        progress->show();
        paintProgress(false);
        statusLbl->show();
        skipBtn->setEnabled(true);

        const QStringList running = updates::activeServerNames(manager_);
        if (!running.isEmpty()) {
            statusLbl->setText(tr("Update verified! Stop running server(s) (%1) before restarting.")
                                   .arg(running.join(QStringLiteral(", "))));
            updateBtn->setText(tr("Stop Servers & Restart"));
            updateBtn->setEnabled(true);
            laterBtn->setText(tr("Later"));
            laterBtn->setEnabled(true);
            return;
        }
        if (autoRestart || *autoApplyArmed) {
            *countdownSec = 2;
            statusLbl->setText(tr("Verified! Restarting automatically in %1 s to install the update…").arg(*countdownSec));
            updateBtn->setText(tr("Restart Now"));
            updateBtn->setEnabled(true);
            laterBtn->setText(tr("Cancel"));
            laterBtn->setEnabled(true);
            restartTimer->start();
        } else {
            statusLbl->setText(tr("Update downloaded & SHA-256 verified — ready to restart and update in place."));
            updateBtn->setText(tr("Restart to Install"));
            updateBtn->setEnabled(true);
            laterBtn->setText(tr("Remind Me Later"));
            laterBtn->setEnabled(true);
        }
        Q_UNUSED(handOffInstall);
    };

    connect(restartTimer, &QTimer::timeout, dlg, [countdownSec, statusLbl, restartTimer, handOffInstall] {
        --(*countdownSec);
        if (*countdownSec <= 0) {
            restartTimer->stop();
            handOffInstall();
            return;
        }
        statusLbl->setText(tr("Verified! Restarting automatically in %1 s to install the update…").arg(*countdownSec));
    });

    connect(stopPollTimer, &QTimer::timeout, dlg, [this, stopPollTimer, stopDeadline, statusLbl, updateBtn, laterBtn, handOffInstall] {
        if (updates::activeServerNames(manager_).isEmpty()) {
            stopPollTimer->stop();
            handOffInstall();
        } else if (stopDeadline->hasExpired(15000)) {
            stopPollTimer->stop();
            statusLbl->setText(tr("Still waiting for servers to stop. Click Stop Servers & Restart to retry."));
            updateBtn->setEnabled(true);
            laterBtn->setEnabled(true);
        }
    });

    connect(laterBtn, &QPushButton::clicked, dlg, [this, dlg, restartTimer, cancelCountdown, statusLbl, updateBtn, laterBtn, skipBtn] {
        if (restartTimer->isActive()) {
            cancelCountdown();
            statusLbl->setText(tr("Auto-restart paused. Update remains downloaded & verified."));
            updateBtn->setText(tr("Restart to Install"));
            updateBtn->setEnabled(true);
            laterBtn->setText(tr("Remind Me Later"));
            skipBtn->setEnabled(true);
            return;
        }
        if (startupSelfUpdater_ && startupSelfUpdater_->busy()) {
            if (!updates::UpdatePreferences::load().autoDownload)
                startupSelfUpdater_->cancelDownload();
        }
        dlg->reject();
    });

    connect(dlg, &QDialog::finished, dlg, [cancelCountdown] { cancelCountdown(); });

    if (hasAsset) {
        using Phase = updates::SelfUpdateController::DownloadPhase;
        connect(startupSelfUpdater_, &updates::SelfUpdateController::downloadPhaseChanged, dlg,
            [this, progress, paintProgress, statusLbl, updateBtn, laterBtn, clock](Phase phase) {
                paintProgress(false);
                progress->show();
                statusLbl->show();
                updateBtn->setEnabled(false);
                laterBtn->setText(phase == Phase::Verifying ? tr("Please Wait…") : tr("Cancel"));
                laterBtn->setEnabled(phase != Phase::Verifying);
                const bool indet = phase == Phase::Preparing && animationsEnabled()
                    && MotionController::instance().shouldAnimateWidget(progress, MotionController::Scope::MicroInteraction);
                progress->setRange(0, indet ? 0 : 1000);
                progress->setValue(phase == Phase::Verifying ? 1000 : 0);
                if (phase == Phase::Downloading)
                    clock->start();
                statusLbl->setText(phase == Phase::Preparing ? tr("Checking official SHA256SUMS manifest…")
                    : phase == Phase::Verifying ? tr("Verifying SHA-256 checksum & staging update…")
                    : tr("Downloading update directly inside Endstone Manager…"));
            });
        connect(startupSelfUpdater_, &updates::SelfUpdateController::downloadProgress, dlg,
            [progress, statusLbl, clock](qint64 received, qint64 total) {
                const int val = total > 0 ? int(qMin(received, total) * 1000 / total) : 0;
                progress->setRange(0, 1000);
                progress->setValue(val);
                const qint64 elapsed = clock->isValid() ? clock->elapsed() : 0;
                const qint64 speed = elapsed > 0 ? received * 1000 / elapsed : 0;
                const QString eta = speed > 0 && total > 0
                    ? tr("%1 s left").arg((qMax<qint64>(0, total - received) + speed - 1) / speed)
                    : tr("Estimating…");
                statusLbl->setText(tr("Downloading %1 of %2 · %3% · %4/s · %5")
                    .arg(formatUpdateBytes(received), formatUpdateBytes(total)).arg(val / 10)
                    .arg(speed ? formatUpdateBytes(speed) : QStringLiteral("—"), eta));
            });
        connect(startupSelfUpdater_, &updates::SelfUpdateController::stageCompleted, dlg,
            [this, verifiedPath, progress, paintProgress, statusLbl, updateBtn, laterBtn, skipBtn,
             enterReadyState, autoApplyArmed](bool ok, const QString &path, const QString &msg) {
                if (ok) {
                    *verifiedPath = path;
                    enterReadyState(*autoApplyArmed);
                    return;
                }
                const bool cancelled = startupSelfUpdater_->wasCancelled();
                progress->setRange(0, 1000);
                progress->setVisible(!cancelled);
                paintProgress(!cancelled);
                statusLbl->setText(msg);
                statusLbl->show();
                updateBtn->setText(tr("Retry Update"));
                updateBtn->setEnabled(true);
                laterBtn->setText(tr("Remind Me Later"));
                laterBtn->setEnabled(true);
                skipBtn->setEnabled(true);
                *autoApplyArmed = false;
            });

        // If already downloaded & verified in background, open straight in Ready state!
        if (startupSelfUpdater_->isPreparedFor(release.version, mode)) {
            *verifiedPath = startupSelfUpdater_->preparedPath();
            enterReadyState(false);
        } else if (startupSelfUpdater_->busy()) {
            progress->show();
            statusLbl->setText(tr("Downloading update in the background…"));
            statusLbl->show();
            updateBtn->setEnabled(false);
            laterBtn->setText(tr("Hide"));
        }
    }

    connect(updateBtn, &QPushButton::clicked, dlg,
        [this, dlg, hasAsset, release, asset, mode, verifiedPath, autoApplyArmed, restartTimer,
         stopPollTimer, stopDeadline, waitingForServers, statusLbl, progress, updateBtn, laterBtn, skipBtn,
         handOffInstall] {
            if (!hasAsset) {
                dlg->accept();
                openApplicationSettings(QStringLiteral("updates"));
                if (updatesPage_)
                    updatesPage_->checkAllUpdates(true);
                return;
            }
            if (restartTimer->isActive()) {
                handOffInstall();
                return;
            }
            if (!verifiedPath->isEmpty() || startupSelfUpdater_->isPreparedFor(release.version, mode)) {
                if (verifiedPath->isEmpty())
                    *verifiedPath = startupSelfUpdater_->preparedPath();
                const QStringList running = updates::activeServerNames(manager_);
                if (running.isEmpty()) {
                    handOffInstall();
                    return;
                }
                *waitingForServers = true;
                updateBtn->setEnabled(false);
                laterBtn->setEnabled(false);
                statusLbl->setText(tr("Stopping %1 gracefully before updating…").arg(running.join(QStringLiteral(", "))));
                statusLbl->show();
                stopDeadline->start();
                for (auto *srv : manager_.servers()) {
                    if (srv && (srv->canStop() || srv->running() || srv->retryPending()))
                        srv->stop();
                }
                stopPollTimer->start();
                return;
            }
            if (startupSelfUpdater_->busy())
                return;
            *autoApplyArmed = true;
            progress->show();
            statusLbl->show();
            statusLbl->setText(tr("Starting seamless in-app update…"));
            updateBtn->setEnabled(false);
            skipBtn->setEnabled(false);
            laterBtn->setText(tr("Cancel"));
            startupSelfUpdater_->downloadAndStage(release, asset, mode);
        });

    theme_.apply(dlg);
    triggerVfx(VfxKind::UpdateReadySparkles, QPoint(shell_->width() / 2, 110), theme_.accent);
    dlg->open();
}

void MainWindow::triggerVfx(VfxKind kind, const QPoint &anchorInShell, const QColor &color, const QString &labelText)
{
    if (!vfx_ || !shell_ || !animationsEnabled() || isMinimized() || !isVisible())
        return;
    const QPoint pt = anchorInShell.isNull() ? shell_->rect().center() : anchorInShell;
    vfx_->trigger(kind, pt, color.isValid() ? color : theme_.accent, labelText);
}

void MainWindow::runStartupUpdateFlow()
{
    if (Diagnostics::safeMode() || qEnvironmentVariableIsSet("ENDSTONE_SKIP_STARTUP_UPDATES"))
        return;

    // 1. Report any self-update completed by EndstoneManagerUpdater on previous exit + show What's New once.
    const auto prevResult = updates::consumeLastSelfUpdateResult();
    const QString installed = QCoreApplication::applicationVersion();
    const bool updateConfirmed = prevResult.present && prevResult.succeeded && prevResult.newVersion == installed;
    if (updateConfirmed) {
        showToast(tr("Endstone Manager updated to %1.").arg(installed));
    } else if (prevResult.present) {
        if (prevResult.rolledBack)
            showDiagnosticToast(tr("Manager update failed and rolled back to %1.").arg(prevResult.previousVersion), theme_.warning);
        else
            showDiagnosticToast(tr("Manager update needs review. Running %1. %2").arg(installed, prevResult.error), theme_.warning);
    }
    const auto prefs = updates::UpdatePreferences::load();

    if (!startupUpdates_)
        startupUpdates_ = new updates::UpdateEngine(QString{}, this);
    startupUpdates_->loadCache();

    if (updateConfirmed && WhatsNewDialog::shouldShowOnStartup(installed)) {
        updates::ManagerReleaseInfo rel;
        for (const auto &r : startupUpdates_->snapshot().managerReleases) {
            if (r.version == installed) { rel = r; break; }
        }
        if (rel.version.isEmpty()) {
            rel.version = installed;
            rel.tagName = QStringLiteral("v") + installed;
            rel.title = tr("Endstone Manager %1").arg(rel.tagName);
            rel.rawNotes = tr("Endstone Manager has been updated cleanly to %1.").arg(installed);
        }
        auto *dlg = new WhatsNewDialog(rel, theme_, this);
        dlg->onViewFullChangelog = [this] { openApplicationSettings(QStringLiteral("updates")); };
        theme_.apply(dlg);
        dlg->open();
    }

    if (!prefs.autoCheck)
        return;

    // Surface an already-cached newer release immediately so the popup doesn't wait on network latency.
    if (const auto *cached = updates::selectTargetManagerRelease(
            startupUpdates_->snapshot().managerReleases, installed, prefs.channel);
        cached && cached->version != prefs.dismissedVersion && prefs.notifications
        && startupCheckBannerVersion_ != cached->version) {
        startupCheckBannerVersion_ = cached->version;
        if (prefs.autoDownload)
            startBackgroundAutoDownload(*cached);
        showUpdateAvailableDialog(*cached);
    }

    // Always perform a fresh check on startup (never skip due to intervalHours).
    disconnect(startupUpdateConn_);
    startupUpdateConn_ = connect(startupUpdates_, &updates::UpdateEngine::checkFinished, this, [this, installed](bool ok) {
        if (!ok || !startupUpdates_)
            return;
        const auto curPrefs = updates::UpdatePreferences::load();
        const auto *target = updates::selectTargetManagerRelease(
            startupUpdates_->snapshot().managerReleases, installed, curPrefs.channel);
        if (!target || target->version == curPrefs.dismissedVersion)
            return;
        if (curPrefs.autoDownload)
            startBackgroundAutoDownload(*target);
        if (!curPrefs.notifications || startupCheckBannerVersion_ == target->version)
            return;
        startupCheckBannerVersion_ = target->version;
        showUpdateAvailableDialog(*target);
    }, Qt::SingleShotConnection);
    startupUpdates_->checkAll(true, prefs.channel);
}

void MainWindow::openFilesDialog()
{
    if (filesDialog_) {
        filesDialog_->show();
        filesDialog_->raise();
        filesDialog_->activateWindow();
        return;
    }

    auto *dialog = new QDialog(this);
    filesDialog_ = dialog;
    dialog->setObjectName("advancedFilesDialog");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Advanced File Browser"));
    dialog->resize(960, 640);

    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(8, 8, 8, 8);
    filesPage_ = new FilesPage(manager_, monitoring_);
    layout->addWidget(filesPage_, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    connect(buttons, &QDialogButtonBox::rejected, dialog, [this, dialog] {
        if (filesPage_ && filesPage_->busy()) {
            showToast(tr("Wait for the active file operation to finish."));
            return;
        }
        dialog->close();
    });
    layout->addWidget(buttons);

    theme_.apply(dialog);
    dialog->show();
}

void MainWindow::applyAppearance()
{
    transition_->finish();
    particles_->stop();
    lowResource_ = settings_.value("appearance/lowResource", false).toBool();
    const auto profile = settings_.value("appearance/effectsProfile", "balanced").toString();
    particleCount_ = profile == "minimal" ? 0 : profile == "cinematic" ? 32 : profile == "extreme" ? 48 : 20;
    if (!settings_.value("appearance/particles", true).toBool()) particleCount_ = 0;

    const bool useGradients = settings_.value("appearance/gradients", true).toBool()
        && !lowResource_ && !Diagnostics::safeMode();
    const bool useArtwork = settings_.value("appearance/artwork", true).toBool()
        && !lowResource_ && !Diagnostics::safeMode();
    const QString accentPreset = Theme::savedAccentPreset();
    const QColor customAccent = Theme::savedCustomAccent();
    const QString typoSig = TypographyManager::instance().styleTokenSignature();
    const auto &motionPrefs = MotionController::instance().preferences();
    const bool anim = animationsEnabled() && MotionController::instance().isMotionEnabled(MotionController::Scope::MicroInteraction);
    const QString appearanceKey = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8")
        .arg(light_ ? '1' : '0')
        .arg(useGradients ? '1' : '0')
        .arg(useArtwork ? '1' : '0')
        .arg(accentPreset, customAccent.name())
        .arg(anim ? '1' : '0')
        .arg(static_cast<int>(motionPrefs.quality))
        .arg(typoSig);
    if (lastAppearanceKey_ == appearanceKey) {
        if (settingsDialog_) theme_.apply(settingsDialog_);
        if (typographyPage_) typographyPage_->setAppearance(theme_);
        if (motionPage_) motionPage_->setAppearance(theme_);
        if (updatesPage_) updatesPage_->setAppearance(theme_, anim);
        if (filesDialog_) theme_.apply(filesDialog_);
        updateStatus();
        return;
    }
    const QString accentKey = accentPreset + QLatin1Char('|') + customAccent.name();
    const bool themeFlipped = hasAppliedAppearance_ && (light_ != lastLight_);
    const bool accentFlipped = hasAppliedAppearance_ && !themeFlipped && (accentKey != lastAccentKey_);
    hasAppliedAppearance_ = true;
    lastLight_ = light_;
    lastAccentKey_ = accentKey;
    lastAppearanceKey_ = appearanceKey;

    theme_ = Theme::make(light_, accentPreset, customAccent);
    theme_.gradients = useGradients;
    theme_.artwork = useArtwork;
    theme_.apply(this);
    if (themeFlipped)
        triggerVfx(VfxKind::ThemeCrossfade, shell_->rect().center(), theme_.accent);
    else if (accentFlipped)
        triggerVfx(VfxKind::AccentBloom, shell_->rect().center(), theme_.accent);
    if (settingsDialog_) {
        theme_.apply(settingsDialog_);
        if (settingsTabs_)
            settingsTabs_->setAppearance(theme_);
    }
    if (typographyPage_) typographyPage_->setAppearance(theme_);
    if (motionPage_) motionPage_->setAppearance(theme_);
    if (notificationSettingsPage_) notificationSettingsPage_->setAppearance(theme_);
    if (soundSettingsPage_) soundSettingsPage_->setAppearance(theme_);
    if (updatesPage_) updatesPage_->setAppearance(theme_, anim);
    if (filesDialog_) theme_.apply(filesDialog_);
    if (notificationBell_) {
        notificationBell_->setAppearance(theme_);
        notificationBell_->setUnreadCount(notifications_.unreadCount(), notifications_.activeCriticalCount() > 0);
    }
    if (notificationCenter_) notificationCenter_->setAppearance(theme_, anim);
    if (logo_)
        logo_->setPixmap(QIcon(":/branding/logo.svg").pixmap(QSize(24, 24), devicePixelRatioF()));
    if (globalSearchBtn_) {
        if (auto *ic = globalSearchBtn_->findChild<QLabel *>(QStringLiteral("globalSearchIcon")))
            ic->setPixmap(interfaceIcon(QStringLiteral("search"), theme_.muted, 15).pixmap(QSize(15, 15), devicePixelRatioF()));
    }
    minimize_->setIcon(interfaceIcon("minimize", theme_.muted));
    close_->setIcon(interfaceIcon("close", theme_.muted));
    updateMaximizeButton();
    sidebar_->setAppearance(theme_, anim);
    if (dashboard_) dashboard_->setAppearance(theme_, anim);
    if (console_) console_->setAppearance(theme_, anim);
    if (serversPage_) serversPage_->setAppearance(theme_, anim);
    if (auto *players = static_cast<PlayersPage *>(pages_[static_cast<int>(Page::Players)]))
        players->setAppearance(theme_, anim);
    if (perfWorkspace_) perfWorkspace_->setAppearance(theme_, anim);
    if (contentWorkspace_) contentWorkspace_->setAppearance(theme_, anim);
    if (configWorkspace_) configWorkspace_->setAppearance(theme_, anim);
    if (worldsWorkspace_) worldsWorkspace_->setAppearance(theme_, anim);
    if (settingsWorkspace_) settingsWorkspace_->setAppearance(theme_, anim);
    if (dropOverlay_) {
        const QColor ac = theme_.accent;
        dropOverlay_->setStyleSheet(QStringLiteral(
            "QFrame#globalDropOverlay { background: rgba(%1,%2,%3,0.92); border: 2px dashed %4; border-radius: 16px; }")
            .arg(theme_.background.red()).arg(theme_.background.green()).arg(theme_.background.blue())
            .arg(ac.name()));
    }
    updateStatus();
}

void MainWindow::resourceSettings(const QString &serverId)
{
    if (editMonitoringSettings(monitoring_, manager_, serverId, this)) {
        showToast(tr("Resource monitoring settings saved"));
        triggerVfx(VfxKind::SaveShimmer, shell_->rect().center(), theme_.accent);
    }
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
    triggerVfx(VfxKind::SaveShimmer, shell_->rect().center(), theme_.accent);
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
    auto *server = manager_.active();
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
    const bool online = (state == ServerProcess::State::Online);
    const auto &bq = server ? server->bedrockQuery().latest() : std::optional<BedrockQueryReading>{};
    const int curPlayers = (gameplay && gameplay->players && online) ? qRound(*gameplay->players)
        : (bq && online ? bq->online : 0);
    const int maxPlayers = (gameplay && gameplay->capacity && *gameplay->capacity > 0) ? qRound(*gameplay->capacity)
        : (bq && bq->capacity > 0 ? bq->capacity : 100);
    const QString pingStr = online
        ? (gameplay && gameplay->ping ? QStringLiteral("%1ms").arg(qRound(*gameplay->ping))
            : (bq && bq->roundTripMs > 0 ? QStringLiteral("%1ms").arg(bq->roundTripMs) : QString{}))
        : QString{};
    sidebar_->setServerStatus(server ? server->definition().name : tr("No server selected"), status, online, pingStr);
    sidebar_->setPlayerCountBadge(curPlayers, maxPlayers);
    if (globalHealthPill_) {
        if (online && gameplay && gameplay->tps) {
            const double pct = std::clamp((*gameplay->tps / 20.0) * 100.0, 0.0, 100.0);
            globalHealthPill_->setText(tr("● Global Health: %1%").arg(pct, 0, 'f', 1));
        } else if (online) {
            globalHealthPill_->setText(tr("● Global Health: Online"));
        } else if (state == ServerProcess::State::Starting || state == ServerProcess::State::Restarting) {
            globalHealthPill_->setText(tr("● Global Health: Starting…"));
        } else {
            globalHealthPill_->setText(tr("● Global Health: Ready"));
        }
    }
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
    Q_UNUSED(inward);
    const auto vfxAnchor = stack_->mapTo(shell_, QPoint(stack_->width() - 94, 91));
    switch (state) {
    case State::Starting:
        triggerVfx(VfxKind::ServerLaunchBurst, vfxAnchor, serverStatusColor(state, theme_));
        break;
    case State::Online:
        triggerVfx(VfxKind::ServerOnlineHalo, vfxAnchor, theme_.success);
        break;
    case State::Restarting:
        triggerVfx(VfxKind::ServerRestartArc, vfxAnchor, theme_.warning);
        break;
    case State::Stopping:
    case State::Offline:
        triggerVfx(VfxKind::ServerStopImplosion, vfxAnchor, theme_.muted);
        break;
    case State::Crashed:
    case State::Error:
        triggerVfx(VfxKind::ServerCrashShockwave, vfxAnchor, theme_.error);
        break;
    case State::Installing:
        break;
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
        const QPoint statusAnchor(110, shell_->height() - 18);
        if (companion->state() == CompanionConnection::State::Connected) {
            sounds_->play("server/connected");
            triggerVfx(VfxKind::CompanionLinkBeam, statusAnchor, theme_.success);
        } else if (companion->state() == CompanionConnection::State::Reconnecting && !companion->snapshot().isEmpty()) {
            sounds_->play("server/disconnected");
            triggerVfx(VfxKind::CompanionDropPulse, statusAnchor, theme_.warning);
        }
    });
    companionPlayer_ = connect(companion, &CompanionConnection::playerEvent, this, [this](const QJsonObject &event) {
        const auto kind = event.value("event").toString();
        const QPoint playerAnchor(180, shell_->height() - 18);
        if (kind == "join") {
            sounds_->play("players/join");
            triggerVfx(VfxKind::PlayerJoinSpark, playerAnchor, theme_.success);
        } else if (kind == "quit") {
            sounds_->play("players/leave");
            triggerVfx(VfxKind::PlayerLeaveFade, playerAnchor, theme_.muted);
        } else if (kind == "kick") {
            sounds_->play("players/moderation");
            triggerVfx(VfxKind::PlayerLeaveFade, playerAnchor, theme_.warning);
        }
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

bool MainWindow::confirmApplicationExit()
{
    if (maintenance_.busy()) {
        showToast(tr("Finish or cancel the maintenance operation before closing."));
        return false;
    }
    if ((filesPage_ && filesPage_->busy())
        || (worldsWorkspace_ && worldsWorkspace_->busy())
        || (contentWorkspace_ && contentWorkspace_->busy())
        || (perfWorkspace_ && perfWorkspace_->applying())) {
        showToast(tr("Finish or cancel the file or world operation before closing."));
        return false;
    }
    if (serversPage_ && serversPage_->operationInProgress()) {
        showToast(tr("Finish or cancel the server operation before closing."));
        return false;
    }
    return !configWorkspace_ || configWorkspace_->confirmBeforeClose(this);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!confirmApplicationExit()) {
        event->ignore();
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
    dialogs::DialogTransition::attach(dialog, dialogs::Profile::Confirmation);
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
    if (animationsEnabled())
        AnimationEngine::instance().animateDialogOpen(dialog);
}

QPoint MainWindow::toastPosition() const
{
    // Keep Notification Center open cleanly without toast overlapping it when anchored right.
    if (notificationCenter_ && notificationCenter_->isVisible())
        return {shell_->width() - notificationCenter_->width() - toast_->width() - 36, shell_->height() - toast_->height() - 45};
    return {shell_->width() - toast_->width() - 23, shell_->height() - toast_->height() - 45};
}

void MainWindow::showToast(const QString &text)
{
    toastDetails_->hide();
    toastMessage_->setStyleSheet({});
    toastMessage_->setTextFormat(Qt::PlainText);
    toastMessage_->setText(text);
    toast_->adjustSize();
    const QPoint target = toastPosition();
    toastAnimation_.stop();
    if (animationsEnabled()) {
        AnimationEngine::instance().animateToast(toast_, target, true);
    } else {
        AnimationEngine::instance().cancel(toast_, QStringLiteral("toastPos"));
        AnimationEngine::instance().cancel(toast_, QStringLiteral("toastFade"));
        toast_->move(target);
        toast_->raise();
        toast_->show();
    }
    const auto startCountdown = [this](int durationMs, const QColor &barColor) {
        if (!toastCountdown_ || !toast_)
            return;
        AnimationEngine::instance().cancel(toastCountdown_, QStringLiteral("toastCountdown"));
        toastCountdown_->setStyleSheet(QStringLiteral("background: %1; border-radius: 1px;").arg(barColor.name()));
        const int w = qMax(0, toast_->width() - 4);
        toastCountdown_->setGeometry(2, qMax(0, toast_->height() - 3), w, 2);
        toastCountdown_->show();
        toastCountdown_->raise();
        if (animationsEnabled() && durationMs > 0) {
            QPointer<QWidget> bar(toastCountdown_);
            QPointer<QWidget> host(toast_);
            AnimationEngine::instance().animateScalar(
                toastCountdown_, QStringLiteral("toastCountdown"), 1.0, 0.0,
                MotionController::Scope::MicroInteraction, durationMs,
                [bar, host](double frac) {
                    if (!bar || !host)
                        return;
                    const int curW = qMax(0, static_cast<int>(std::lround((host->width() - 4) * std::clamp(frac, 0.0, 1.0))));
                    bar->setGeometry(2, qMax(0, host->height() - 3), curW, 2);
                },
                [bar] {
                    if (bar)
                        bar->hide();
                });
        }
    };
    toastTimer_.start(2400);
    startCountdown(2400, theme_.accent);
}

void MainWindow::showDiagnosticToast(const QString &text, const QColor &color)
{
    if (lastDiagnosticToast_.isValid() && lastDiagnosticToast_.elapsed() < 3500) return;
    lastDiagnosticToast_.start();
    toastMessage_->setTextFormat(Qt::PlainText);
    toastMessage_->setText(text);
    toastMessage_->setStyleSheet(QString("color: %1").arg(color.name()));
    toastDetails_->setAppearance(theme_, animationsEnabled());
    toastDetails_->show();
    toast_->adjustSize();
    const QPoint target = toastPosition();
    toastAnimation_.stop();
    if (animationsEnabled()) {
        AnimationEngine::instance().animateToast(toast_, target, true);
    } else {
        AnimationEngine::instance().cancel(toast_, QStringLiteral("toastPos"));
        AnimationEngine::instance().cancel(toast_, QStringLiteral("toastFade"));
        toast_->move(target);
        toast_->raise();
        toast_->show();
    }
    if (toastCountdown_) {
        AnimationEngine::instance().cancel(toastCountdown_, QStringLiteral("toastCountdown"));
        toastCountdown_->setStyleSheet(QStringLiteral("background: %1; border-radius: 1px;").arg(color.name()));
        toastCountdown_->setGeometry(2, qMax(0, toast_->height() - 3), qMax(0, toast_->width() - 4), 2);
        if (animationsEnabled()) {
            QPointer<QWidget> bar(toastCountdown_);
            QPointer<QWidget> host(toast_);
            AnimationEngine::instance().animateScalar(
                toastCountdown_, QStringLiteral("toastCountdown"), 1.0, 0.0,
                MotionController::Scope::MicroInteraction, 6500,
                [bar, host](double frac) {
                    if (!bar || !host)
                        return;
                    const int curW = qMax(0, static_cast<int>(std::lround((host->width() - 4) * std::clamp(frac, 0.0, 1.0))));
                    bar->setGeometry(2, qMax(0, host->height() - 3), curW, 2);
                },
                [bar] {
                    if (bar)
                        bar->hide();
                });
        }
    }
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
    if (event->type() == QEvent::MouseButtonRelease && shell_ && isVisible() && !isMinimized()) {
        if (auto *btn = qobject_cast<QAbstractButton *>(object); btn && btn->window() == this && btn->isEnabled()) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const QPoint localPt = mouse->position().toPoint();
            if (mouse->button() == Qt::LeftButton && btn->rect().contains(localPt)) {
                const QPoint posInShell = btn->mapTo(shell_, localPt);
                if (btn->objectName() == QLatin1String("sectionTab")) {
                    if (!btn->property("activeTab").toBool())
                        triggerVfx(VfxKind::TabSwitchSweep, btn->mapTo(shell_, btn->rect().center()), theme_.accent);
                } else {
                    triggerVfx(VfxKind::ClickRipple, posInShell, theme_.accent);
                }
            }
        }
    }
    if (manualDragging_) {
        if (event->type() == QEvent::MouseMove) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            move(mouse->globalPosition().toPoint() - manualDragOffset_);
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            manualDragging_ = false;
            return true;
        }
    }
    const bool isTitleDrag = (object == dragArea_ || object == rightDrag_ || object == titleBar_);
    if (isTitleDrag && event->type() == QEvent::MouseButtonDblClick) {
        if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
            maximize_->click();
            return true;
        }
    }
    if (isTitleDrag && event->type() == QEvent::MouseButtonPress) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            if (windowHandle() && windowHandle()->startSystemMove())
                return true;
            manualDragging_ = true;
            manualDragOffset_ = mouse->globalPosition().toPoint() - frameGeometry().topLeft();
            return true;
        }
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
    } else if (object == shell_ && event->type() == QEvent::Leave) {
        shell_->unsetCursor();
    } else if (event->type() == QEvent::MouseMove && shell_ && shell_->testAttribute(Qt::WA_SetCursor)) {
        if (auto *w = qobject_cast<QWidget *>(object); w && w != shell_ && shell_->isAncestorOf(w)) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const QPoint inShell = w->mapTo(shell_, mouse->position().toPoint());
            if (!resizeEdges(inShell))
                shell_->unsetCursor();
        }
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
            if (vfx_) vfx_->clearAll();
            toastAnimation_.stop();
            AnimationEngine::instance().cancel(toast_, QStringLiteral("toastPos"));
        }
        const int margin = isMaximized() ? 0 : resizeGrip;
        shell_->layout()->setContentsMargins(margin, margin, margin, margin);
        updateMaximizeButton();
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (sidebar_) {
        if (width() < responsiveCollapseWidth && sidebar_->isExpanded())
            sidebar_->setExpanded(false, false);
        else if (width() >= responsiveExpandWidth && !settings_.value("sidebar/compact", false).toBool()
                 && !sidebar_->isExpanded())
            sidebar_->setExpanded(true, false);
    }
    if (transition_)
        transition_->finish();
    if (toast_ && toast_->isVisible()) {
        toastAnimation_.stop();
        AnimationEngine::instance().cancel(toast_, QStringLiteral("toastPos"));
        toast_->move(toastPosition());
    }
    if (notificationCenter_ && shell_)
        notificationCenter_->repositionIn(shell_->rect());
    if (dropOverlay_ && shell_ && dropOverlay_->isVisible())
        dropOverlay_->setGeometry(shell_->rect().adjusted(10, 10, -10, -10));
}

void MainWindow::toggleNotificationCenter()
{
    if (!notificationCenter_)
        return;
    notificationCenter_->setOpen(!notificationCenter_->isOpen(), animationsEnabled());
}

void MainWindow::syncDashboardAlerts()
{
    if (!dashboard_)
        return;
    const auto *active = manager_.active();
    const QString activeId = active ? active->definition().id : QString{};
    QVector<DashboardAlertItem> out;
    for (const auto &rec : notifications_.history()) {
        if (rec.state != alerts::AlertState::Active)
            continue;
        if (!activeId.isEmpty() && !rec.serverId.isEmpty() && rec.serverId != activeId)
            continue;
        NoticeTone tone = NoticeTone::Info;
        if (rec.severity == alerts::AlertSeverity::Critical) tone = NoticeTone::Error;
        else if (rec.severity == alerts::AlertSeverity::Warning) tone = NoticeTone::Warning;
        else if (rec.severity == alerts::AlertSeverity::Success) tone = NoticeTone::Accent;
        out.push_back({
            rec.id, tone, alerts::categoryLabel(rec.category),
            rec.title, rec.description,
            rec.lastSeenUtc.toLocalTime().toString(QStringLiteral("HH:mm:ss")),
            true,
            rec.target == alerts::AlertTarget::None ? QStringLiteral("View") : QStringLiteral("Open"),
            [this, target = rec.target, sec = rec.targetSection] {
                if (target == alerts::AlertTarget::None) toggleNotificationCenter();
                else notifications_.requestNavigation(target, sec);
            }
        });
        if (out.size() >= 6)
            break;
    }
    dashboard_->setExternalAlerts(out);
}

void MainWindow::updateDashboardBackupReadiness()
{
    if (!dashboard_)
        return;
    const auto *active = manager_.active();
    if (!active) {
        dashboard_->setBackupReadiness(tr("Backups: —"), NoticeTone::Muted, tr("Select a server to view backup readiness"));
        return;
    }
    const QString repoDir = maintenance_.repository(active->definition().id);
    const auto summary = health::summarizeBackupReadiness(repoDir, active->definition().id);
    NoticeTone tone = NoticeTone::Muted;
    switch (summary.state) {
    case health::BackupReadinessState::Fresh:              tone = NoticeTone::Accent; break;
    case health::BackupReadinessState::Aging:              tone = NoticeTone::Warning; break;
    case health::BackupReadinessState::Stale:              tone = NoticeTone::Error; break;
    case health::BackupReadinessState::VerificationFailed: tone = NoticeTone::Error; break;
    case health::BackupReadinessState::Missing:            tone = NoticeTone::Warning; break;
    case health::BackupReadinessState::Unavailable:        tone = NoticeTone::Muted; break;
    }
    dashboard_->setBackupReadiness(tr("Backups: %1").arg(summary.label()), tone,
                                   summary.detail() + QStringLiteral("\n") + tr("Click to open Worlds & Backups"));
}

void MainWindow::openHealthReport()
{
    auto *active = manager_.active();
    const QString repoDir = active ? maintenance_.repository(active->definition().id) : QString{};
    const auto snapshot = health::buildServerHealthSnapshot(
        active, monitoring_, &notifications_, nullptr, repoDir);
    health::showServerHealthReportDialog(this, snapshot, theme_, animationsEnabled(), [this] {
        navigate(Page::Worlds, QStringLiteral("backups"));
    });
}

void MainWindow::openCommandPalette()
{
    if (!commandPalette_) {
        commandPalette_ = new CommandPalette(this);
    }
    commandPalette_->setAppearance(theme_, animationsEnabled());

    QVector<PaletteCommand> cmds;
    const auto addNav = [&](const QString &id, const QString &title, Page page, const QString &section, const QString &keywords, const QString &shortcut = {}) {
        cmds.push_back({id, title, tr("Go to"), shortcut, keywords, [this, page, section] {
            navigate(page, section);
        }});
    };
    addNav(QStringLiteral("nav:dashboard"), tr("Dashboard"), Page::Dashboard, {}, QStringLiteral("home overview status kpi"), QStringLiteral("Ctrl+1"));
    addNav(QStringLiteral("nav:servers"), tr("Servers"), Page::Servers, {}, QStringLiteral("create import manage list"), QStringLiteral("Ctrl+2"));
    addNav(QStringLiteral("nav:console"), tr("Console"), Page::Console, {}, QStringLiteral("logs terminal command"), QStringLiteral("Ctrl+3"));
    addNav(QStringLiteral("nav:players"), tr("Players"), Page::Players, {}, QStringLiteral("roster allowlist bans"), QStringLiteral("Ctrl+4"));
    addNav(QStringLiteral("nav:performance"), tr("Performance"), Page::Performance, QStringLiteral("overview"), QStringLiteral("tps mspt cpu memory lag"), QStringLiteral("Ctrl+5"));
    addNav(QStringLiteral("nav:content"), tr("Content & Add-ons"), Page::Content, QStringLiteral("plugins"), QStringLiteral("plugins mods packs"), QStringLiteral("Ctrl+6"));
    addNav(QStringLiteral("nav:compat"), tr("Compatibility Check"), Page::Content, QStringLiteral("compatibility"), QStringLiteral("scan conflicts dependencies"));
    addNav(QStringLiteral("nav:config"), tr("Configuration"), Page::Configuration, QStringLiteral("general"), QStringLiteral("properties settings gamerules"), QStringLiteral("Ctrl+7"));
    addNav(QStringLiteral("nav:worlds"), tr("Worlds & Backups"), Page::Worlds, QStringLiteral("worlds"), QStringLiteral("backups restore scheduler"), QStringLiteral("Ctrl+8"));
    addNav(QStringLiteral("nav:backups"), tr("Backups"), Page::Worlds, QStringLiteral("backups"), QStringLiteral("snapshot verify restore"));

    for (const auto *srv : manager_.servers()) {
        const auto def = srv->definition();
        cmds.push_back({
            QStringLiteral("srv:%1").arg(def.id),
            tr("Switch to %1").arg(def.name),
            tr("Server"),
            {},
            def.addressWithPort() + QLatin1Char(' ') + srv->status(),
            [this, id = def.id] {
                if (configWorkspace_ && configWorkspace_->hasUnsavedChanges() && !configWorkspace_->confirmBeforeClose(this))
                    return;
                manager_.select(id);
            }
        });
    }

    if (auto *active = manager_.active()) {
        if (active->canStart()) {
            cmds.push_back({QStringLiteral("act:start"), tr("Start %1").arg(active->definition().name), tr("Action"), {}, QStringLiteral("run boot"), [this] {
                if (auto *s = manager_.active()) s->start();
            }});
        }
        if (active->canStop()) {
            cmds.push_back({QStringLiteral("act:stop"), tr("Stop %1").arg(active->definition().name), tr("Action"), {}, QStringLiteral("shutdown halt"), [this] {
                if (auto *s = manager_.active()) s->stop();
            }});
        }
        if (active->canRestart()) {
            cmds.push_back({QStringLiteral("act:restart"), tr("Restart %1").arg(active->definition().name), tr("Action"), {}, QStringLiteral("reboot"), [this] {
                if (auto *s = manager_.active()) s->restart();
            }});
        }
    }

    cmds.push_back({QStringLiteral("act:health"), tr("Open Server Health Report"), tr("Action"), {}, QStringLiteral("diagnostics score backup export markdown json"), [this] {
        openHealthReport();
    }});
    cmds.push_back({QStringLiteral("act:diagnostics"), tr("Open Diagnostics Center"), tr("Action"), QStringLiteral("F12"), QStringLiteral("logs trace bundle errors"), [this] {
        openDiagnostics();
    }});
    cmds.push_back({QStringLiteral("act:theme"), light_ ? tr("Switch to Dark Theme") : tr("Switch to Light Theme"), tr("Appearance"), {}, QStringLiteral("dark light mode color"), [this] {
        light_ = !light_;
        settings_.setValue(QStringLiteral("appearance/light"), light_);
        applyAppearance();
    }});
    cmds.push_back({QStringLiteral("act:settings"), tr("Open Application Settings"), tr("Settings"), QStringLiteral("Ctrl+,"), QStringLiteral("preferences audio motion fonts updates"), [this] {
        openApplicationSettings();
    }});
    cmds.push_back({QStringLiteral("act:mute"), tr("Toggle Audio Mute"), tr("Audio"), QStringLiteral("Ctrl+Shift+M"), QStringLiteral("sound mute unmute"), [this] {
        if (sounds_) sounds_->toggleMute();
    }});

    commandPalette_->setCommands(std::move(cmds));
    commandPalette_->openCentered();
    triggerVfx(VfxKind::CommandPaletteAura, shell_->rect().center(), theme_.accent);
}
