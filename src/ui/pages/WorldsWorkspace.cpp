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
#include <QHeaderView>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTableWidget>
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

    recoveryNotice_ = new InlineNotice(NoticeTone::Info, page);
    recoveryNotice_->hide();

    restoreCard_ = new ContentCard(tr("Stored Backups & Recovery"),
        tr("Select any stored backup below to review or restore from Backups. Live Endstone backups coordinate save hold/query/resume automatically."));
    auto *goBackups = new ActionButton(tr("Open Backups & Restore"), "backups", true);
    auto *refreshRec = new ActionButton(tr("Refresh"), "refresh");
    connect(goBackups, &QPushButton::clicked, this, [this] { openSection("backups"); });
    connect(refreshRec, &QPushButton::clicked, this, &WorldsWorkspace::refreshRecoveryBackups);
    restoreCard_->addAction(goBackups);
    restoreCard_->addAction(refreshRec);

    recoveryTable_ = new QTableWidget(0, 4, restoreCard_);
    recoveryTable_->setObjectName(QStringLiteral("recoveryBackupsTable"));
    recoveryTable_->setHorizontalHeaderLabels({tr("Backup"), tr("Created"), tr("Size"), tr("Verification")});
    recoveryTable_->verticalHeader()->setVisible(false);
    recoveryTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    recoveryTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    recoveryTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    recoveryTable_->setMinimumHeight(210);
    static_cast<QVBoxLayout *>(restoreCard_->layout())->insertWidget(2, recoveryTable_);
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
        worlds_->setAppearance(theme_, animated_);
        worlds_->managePacks = [this](const QString &world) {
            if (openWorldPacks) openWorldPacks(world);
        };
        worlds_->useBackup = [this] { openSection(QStringLiteral("backups")); };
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
    else if (id == "recovery") {
        target = recovery_;
        refreshRecoveryBackups();
    }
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

void WorldsWorkspace::refreshRecoveryBackups()
{
    if (!recoveryTable_) return;
    recoveryTable_->setRowCount(0);
    auto *server = manager_.active();
    if (!server) return;
    QString err;
    const auto list = content::BackupRepository(maintenance_.repository(server->definition().id))
                          .backups(server->definition().id, &err);
    recoveryTable_->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto obj = list[i].toObject();
        const QString desc = obj.value(QStringLiteral("description")).toString();
        const QString labelText = desc.isEmpty() ? obj.value(QStringLiteral("id")).toString() : desc;
        const qint64 created = obj.value(QStringLiteral("created")).toInteger();
        const QString whenStr = created > 0
            ? QDateTime::fromMSecsSinceEpoch(created).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"))
            : QStringLiteral("—");
        const qint64 bytes = obj.value(QStringLiteral("bytes")).toInteger();
        const QString sizeStr = bytes < 1024 ? QStringLiteral("%1 B").arg(bytes)
            : bytes < 1024 * 1024 ? QStringLiteral("%1 KiB").arg(bytes / 1024.0, 0, 'f', 1)
            : QStringLiteral("%1 MiB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
        const QString ver = obj.value(QStringLiteral("verification")).toString();
        recoveryTable_->setItem(i, 0, new QTableWidgetItem(labelText));
        recoveryTable_->setItem(i, 1, new QTableWidgetItem(whenStr));
        recoveryTable_->setItem(i, 2, new QTableWidgetItem(sizeStr));
        recoveryTable_->setItem(i, 3, new QTableWidgetItem(ver));
    }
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
    if (livePolicyCard_) livePolicyCard_->setVisible(isLevi);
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
    if (worlds_) worlds_->setAppearance(theme, animated);
    if (backups_) backups_->setAppearance(theme, animated);
    if (scheduler_) scheduler_->setAppearance(theme, animated);
}

void WorldsWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateContext();
}
