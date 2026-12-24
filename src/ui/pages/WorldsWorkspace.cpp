#include "ui/pages/WorldsWorkspace.hpp"
#include "server/ServerManager.hpp"
#include "services/Maintenance.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/MaintenancePage.hpp"
#include "ui/pages/Worlds.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QScrollArea>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

WorldsWorkspace::WorldsWorkspace(ServerManager &manager, Maintenance &maintenance, QWidget *parent)
    : QWidget(parent), manager_(manager), maintenance_(maintenance)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 16);
    layout->setSpacing(10);

    header_ = new PageHeader(tr("Worlds & Backups"),
        tr("Manage worlds, verified backups, automated schedules and safe recovery workflows."));
    openWorldsFolder_ = new ActionButton(tr("Open worlds folder"), "files");
    openWorldsFolder_->setObjectName("openWorldsFolderButton");
    connect(openWorldsFolder_, &QPushButton::clicked, this, [this] {
        if (auto *server = manager_.active()) {
            const QString worldsDir = QDir(server->definition().directory).filePath("worlds");
            QDesktopServices::openUrl(QUrl::fromLocalFile(QDir(worldsDir).exists() ? worldsDir : server->definition().directory));
        }
    });
    header_->addAction(openWorldsFolder_);
    layout->addWidget(header_);

    tabs_ = new SectionTabs;
    tabs_->setObjectName("worldsSectionTabs");
    tabs_->addTab("worlds", tr("Worlds"), "worlds", tr("Switch, create, import and manage active Bedrock worlds"));
    tabs_->addTab("backups", tr("Backups"), "backups", tr("Create offline or supported Endstone live backups and restore archives"));
    tabs_->addTab("scheduler", tr("Scheduled tasks"), "scheduler", tr("Automate recurring backups, commands and restarts"));
    tabs_->addTab("recovery", tr("Recovery"), "restart", tr("Safe world recovery verification and loader backup policy"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    stack_ = new QStackedWidget;
    stack_->setObjectName("worldsWorkspaceStack");
    layout->addWidget(stack_, 1);

    recovery_ = buildRecoveryView();
    stack_->addWidget(recovery_);

    connect(&manager_, &ServerManager::activeChanged, this, &WorldsWorkspace::updateContext);
    connect(&manager_, &ServerManager::activityChanged, this, &WorldsWorkspace::updateContext);

    tabs_->setCurrentId("worlds", false);
    switchTab("worlds");
    updateContext();
}

QWidget *WorldsWorkspace::buildRecoveryView()
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    auto *page = new QWidget;
    page->setObjectName("pageRoot");
    page->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 6, 2, 12);
    layout->setSpacing(10);

    recoveryNotice_ = new InlineNotice(NoticeTone::Info);
    recoveryNotice_->setNotice(NoticeTone::Info, tr("Safe world recovery guarantee"),
        tr("Archives are checksum-verified before touching live world files, and a pre-restore rollback point is retained automatically."));
    layout->addWidget(recoveryNotice_);

    restoreCard_ = new ContentCard(tr("Offline & Live Backup Policy"),
        tr("Stop the server for full cold backups on any loader. Live Endstone backups coordinate save hold/query/resume automatically."));
    auto *goBackups = new ActionButton(tr("Open Backups & Restore"), "backups", true);
    auto *goScheduler = new ActionButton(tr("Open Scheduled Tasks"), "scheduler");
    connect(goBackups, &QPushButton::clicked, this, [this] { openSection("backups"); });
    connect(goScheduler, &QPushButton::clicked, this, [this] { openSection("scheduler"); });
    restoreCard_->addAction(goBackups);
    restoreCard_->addAction(goScheduler);
    layout->addWidget(restoreCard_);

    livePolicyCard_ = new ContentCard(tr("LeviLamina Live Backup Status"),
        tr("Live database backup on LeviLamina servers remains disabled until upstream command flush semantics are verified. Stop LeviLamina servers before taking world backups."));
    livePolicyCard_->setBadge(tr("Offline only for LeviLamina"), NoticeTone::Warning);
    layout->addWidget(livePolicyCard_);
    layout->addStretch();

    scroll->setWidget(page);
    return scroll;
}

void WorldsWorkspace::ensureSection(const QString &id)
{
    if (id == "worlds" && !worlds_) {
        worlds_ = new WorldsPage(manager_);
        worlds_->managePacks = [this](const QString &world) {
            if (openWorldPacks) openWorldPacks(world);
        };
        stack_->addWidget(worlds_);
    } else if (id == "backups" && !backups_) {
        backups_ = new MaintenancePage(manager_, maintenance_, false);
        backups_->setAppearance(theme_, animated_);
        stack_->addWidget(backups_);
    } else if (id == "scheduler" && !scheduler_) {
        scheduler_ = new MaintenancePage(manager_, maintenance_, true);
        scheduler_->setAppearance(theme_, animated_);
        stack_->addWidget(scheduler_);
    }
}

void WorldsWorkspace::switchTab(const QString &id)
{
    ensureSection(id);
    QWidget *target = worlds_;
    if (id == "backups" && backups_)
        target = backups_;
    else if (id == "scheduler" && scheduler_)
        target = scheduler_;
    else if (id == "recovery")
        target = recovery_;
    if (target)
        PageTransition::transitionTo(stack_, target, animated_, MotionController::Scope::PageTransition,
                                     design::motion::workspaceTab().distancePx);
    updateContext();
}

void WorldsWorkspace::openSection(const QString &section)
{
    tabs_->setCurrentId(section, false);
    if (tabs_->currentId() == section)
        switchTab(section);
}

QString WorldsWorkspace::currentSection() const
{
    return tabs_->currentId();
}

bool WorldsWorkspace::busy() const
{
    return worlds_ && worlds_->busy();
}

void WorldsWorkspace::updateContext()
{
    auto *server = manager_.active();
    openWorldsFolder_->setEnabled(server != nullptr);
    if (!server) {
        header_->setContextBadge(tr("No server selected"), NoticeTone::Muted);
        return;
    }
    const auto &def = server->definition();
    const bool isLevi = !def.leviLamina.isEmpty();
    header_->setContextBadge(def.name, isLevi ? NoticeTone::Warning : NoticeTone::Accent);
}

void WorldsWorkspace::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme);
    if (tabs_) tabs_->setAppearance(theme);
    if (openWorldsFolder_) openWorldsFolder_->setAppearance(theme, animated);
    if (recoveryNotice_) recoveryNotice_->setAppearance(theme, animated);
    if (restoreCard_) restoreCard_->setAppearance(theme);
    if (livePolicyCard_) livePolicyCard_->setAppearance(theme);
    if (backups_) backups_->setAppearance(theme, animated);
    if (scheduler_) scheduler_->setAppearance(theme, animated);
}

void WorldsWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateContext();
}
