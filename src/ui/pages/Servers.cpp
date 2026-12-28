#include "ui/pages/Servers.hpp"
#include "content/ConfigSchema.hpp"
#include "content/ContentTransaction.hpp"
#include "monitoring/MonitoringService.hpp"
#include "services/LoaderMigration.hpp"
#include "services/ConnectionPreflight.hpp"
#include "services/NetworkDoctor.hpp"
#include "ui/pages/CompanionSettings.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/pages/NetworkDoctorDialog.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QThreadPool>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

namespace {
void showReport(QWidget *owner, const QString &title, std::function<QString()> work, const QUrl &help = {})
{
    auto *dialog = new QDialog(owner);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(title);
    dialog->resize(680, 520);
    auto *layout = new QVBoxLayout(dialog);
    auto *report = new QPlainTextEdit(QObject::tr("Collecting local diagnostics…"), dialog);
    report->setReadOnly(true);
    layout->addWidget(report);
    auto *actions = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    QObject::connect(actions, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    if (help.isValid() && !help.isEmpty()) {
        auto *link = actions->addButton(QObject::tr("Open Microsoft Bedrock setup help"), QDialogButtonBox::HelpRole);
        QObject::connect(link, &QPushButton::clicked, dialog, [help] { QDesktopServices::openUrl(help); });
    }
    layout->addWidget(actions);
    auto *worker = new QFutureWatcher<QString>(dialog);
    QObject::connect(worker, &QFutureWatcher<QString>::finished, report, [report, worker] {
        report->setPlainText(worker->result());
        worker->deleteLater();
    });
    worker->setFuture(QtConcurrent::run(std::move(work)));
    dialog->open();
}
}

class ServerCard final : public QFrame {
public:
    ServerCard(ServerProcess &server, MonitoringService &monitor, QWidget *parent)
        : QFrame(parent), server_(server), monitor_(monitor)
    {
        setObjectName("card");
        setProperty("serverCard", true);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(15, 12, 15, 12);
        layout->setSpacing(9);
        auto *header = new QHBoxLayout;
        pageIcon_ = label({});
        header->addWidget(pageIcon_);
        name_ = label({}, "serverName");
        name_->setWordWrap(true);
        header->addWidget(name_, 1);
        dot_ = new StatusDot;
        header->addWidget(dot_);
        status_ = label({}, "caption");
        header->addWidget(status_);
        select_ = new ActionButton(tr("Select"));
        header->addWidget(select_);
        layout->addLayout(header);
        metadata_ = label({}, "caption");
        metadata_->setWordWrap(true);
        layout->addWidget(metadata_);
        // Phoenix v2.0 4-Card Inset Metrics Row (CPU, RAM, Players, Performance)
        auto *insetRow = new QHBoxLayout;
        insetRow->setSpacing(8);
        auto makeInset = [&](const QString &title, QLabel *&valOut) {
            auto *box = panel("phoenixMetricInset", this);
            box->setObjectName(QStringLiteral("phoenixMetricInset"));
            auto *bl = new QVBoxLayout(box);
            bl->setContentsMargins(10, 7, 10, 7);
            bl->setSpacing(2);
            bl->addWidget(label(title, "caption", box));
            valOut = label(QStringLiteral("—"), "smallStrong", box);
            valOut->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 700;"));
            bl->addWidget(valOut);
            insetRow->addWidget(box, 1);
        };
        makeInset(tr("CPU"), metricCpu_);
        makeInset(tr("RAM"), metricRam_);
        makeInset(tr("Players"), metricPlayers_);
        makeInset(tr("Performance"), metricPerf_);
        layout->addLayout(insetRow);
        resources_ = label({}, "caption");
        resources_->setWordWrap(true);
        resources_->hide();
        layout->addWidget(resources_);
        details_ = label({}, "muted");
        details_->setWordWrap(true);
        details_->hide();
        layout->addWidget(details_);
        lockNotice_ = label(tr("⚠  Cannot start while another server is running"), "caption", this);
        lockNotice_->setStyleSheet(QStringLiteral(
            "color: #F59E0B; background: rgba(245, 158, 11, 0.12); border: 1px solid rgba(245, 158, 11, 0.38);"
            "border-radius: 7px; padding: 5px 10px; font-weight: 600;"));
        lockNotice_->hide();
        layout->addWidget(lockNotice_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(7);
        start_ = new ActionButton(tr("Start Server"), "start", true);
        stop_ = new ActionButton(tr("Stop Server"), "stop");
        stop_->setVariant(ActionButton::Variant::Destructive);
        restart_ = new ActionButton(tr("Restart"), "restart");
        restart_->setVariant(ActionButton::Variant::Warning);
        auto *folder = new ActionButton(tr("Folder"), "files");
        auto *console = new ActionButton(tr("Console"), "console");
        edit_ = new ActionButton(tr("Edit"), "configuration");
        auto *details = new ActionButton(tr("Details"));
        auto *more = new ActionButton(tr("More"));
        buttons_ = {start_, stop_, restart_, folder, console, edit_, details, more, select_};
        for (auto *button : {start_, stop_, restart_, folder, console, edit_, details})
            actions->addWidget(button);
        actions->addStretch();
        actions->addWidget(more);
        layout->addLayout(actions);
        menu_ = new QMenu(this);
        update_ = menu_->addAction(tr("Update Endstone"));
        auto *companion = menu_->addAction(tr("Manage companion…"));
        connect(companion, &QAction::triggered, this, [this] { manageCompanion(server_, this); });
        auto *browseFiles = menu_->addAction(tr("Advanced file browser…"));
        connect(browseFiles, &QAction::triggered, this, [this] {
            if (select) select();
            if (openFiles) openFiles();
        });
        duplicate_ = menu_->addAction(tr("Duplicate configuration"));
        auto *migration = menu_->addAction(tr("Compare server loaders…"));
        connect(migration, &QAction::triggered, this, [this] {
            const auto definition = server_.definition();
            showReport(this, tr("Loader migration report"), [definition] { return loaderMigrationReport(definition); });
        });
        auto *preflight = menu_->addAction(tr("Connection preflight…"));
        connect(preflight, &QAction::triggered, this, [this] {
            const auto definition = server_.definition();
            const bool running = server_.running();
            showReport(this, tr("Connection preflight"), [definition, running] {
                return connectionPreflight(definition, running);
            }, QUrl("https://learn.microsoft.com/minecraft/creator/documents/bedrockserver/getting-started"));
        });
        auto *doctorAction = menu_->addAction(tr("Network Doctor…"));
        connect(doctorAction, &QAction::triggered, this, [this] { if (openNetworkDoctor) openNetworkDoctor(); });
        force_ = menu_->addAction(tr("Force stop"));
        cancelRetry_ = menu_->addAction(tr("Cancel automatic restart"));
        menu_->addSeparator();
        remove_ = menu_->addAction(tr("Remove from manager"));
        erase_ = menu_->addAction(tr("Permanently delete files…"));
        connect(select_, &QPushButton::clicked, this, [this] { if (select) select(); });
        connect(start_, &QPushButton::clicked, &server_, &ServerProcess::start);
        connect(stop_, &QPushButton::clicked, &server_, &ServerProcess::stop);
        connect(restart_, &QPushButton::clicked, &server_, &ServerProcess::restart);
        connect(folder, &QPushButton::clicked, this, [this] {
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(server_.definition().directory)) && report)
                report(tr("Could not open the server folder."));
        });
        connect(console, &QPushButton::clicked, this, [this] { if (openConsole) openConsole(); });
        connect(edit_, &QPushButton::clicked, this, [this] { if (edit) edit(ServerWizard::Mode::Edit); });
        connect(details, &QPushButton::clicked, this, [this, details] {
            const bool expand = details_->isHidden();
            details_->setVisible(expand);
            details->setText(expand ? tr("Hide details") : tr("Details"));
            if (expand)
                fade(details_);
        });
        connect(more, &QPushButton::clicked, this, [this, more] {
            menu_->popup(more->mapToGlobal(QPoint(0, more->height())));
        });
        connect(update_, &QAction::triggered, this, [this] { if (edit) edit(ServerWizard::Mode::Update); });
        connect(duplicate_, &QAction::triggered, this, [this] { if (edit) edit(ServerWizard::Mode::Duplicate); });
        connect(force_, &QAction::triggered, this, [this] { if (forceStop) forceStop(); });
        connect(cancelRetry_, &QAction::triggered, &server_, &ServerProcess::cancelRetry);
        connect(remove_, &QAction::triggered, this, [this] { if (remove) remove(false); });
        connect(erase_, &QAction::triggered, this, [this] { if (remove) remove(true); });
        connect(&server_, &ServerProcess::stateChanged, this, &ServerCard::refresh);
        connect(&server_, &ServerProcess::metadataChanged, this, &ServerCard::refresh);
        connect(&server_, &ServerProcess::tick, this, &ServerCard::updateStatus);
        connect(&monitor_, &MonitoringService::sampled, this, [this] {
            if (!removing_ && isVisible())
                updateResources();
        });
        connect(&monitor_, &MonitoringService::preferencesChanged, this, [this] {
            if (!removing_)
                updateResources();
        });
        connect(&server_.companion(), &CompanionConnection::playerCountChanged, this, [this] {
            if (!removing_ && isVisible())
                updateResources();
        });
        connect(&server_.companion(), &CompanionConnection::snapshotChanged, this, [this] {
            if (!removing_ && isVisible())
                updateResources();
        });
        connect(&server_.bedrockQuery(), &BedrockQuery::changed, this, [this] {
            if (!removing_ && isVisible())
                updateResources();
        });
    }

    void setAppearance(const Theme &theme, bool animated)
    {
        theme_ = theme;
        animated_ = animated;
        for (auto *button : buttons_)
            button->setAppearance(theme, animated);
        refresh();
    }

    void setSelected(bool selected)
    {
        select_->setText(selected ? tr("Selected") : tr("Select"));
        select_->setEnabled(!selected);
    }

    void setCompact(bool compact)
    {
        metadata_->setVisible(!compact);
        if (compact)
            name_->setToolTip(metadata_->text());
        else
            name_->setToolTip({});
    }

    void fade(QWidget *target)
    {
        if (!animated_ || !target)
            return;
        AnimationEngine::instance().slide(target, QPoint(0, 7), true,
                                          MotionController::Scope::CardEntrance,
                                          design::motion::cardEntranceMs, QStringLiteral("serverCardIn"));
    }

    void retire()
    {
        removing_ = true;
        setEnabled(false);
        disconnect(&server_, nullptr, this, nullptr);
        disconnect(&server_.companion(), nullptr, this, nullptr);
        disconnect(&server_.bedrockQuery(), nullptr, this, nullptr);
        if (!animated_) {
            hide();
            deleteLater();
            return;
        }
        AnimationEngine::instance().animateHeight(
            this, qMax(1, height()), 0, false, MotionController::Scope::CardEntrance,
            design::motion::expandableMs, QStringLiteral("serverCardRetire"), [this] { deleteLater(); });
    }

    void setLockedByOtherRunning(bool locked)
    {
        lockedByOther_ = locked;
        if (lockNotice_)
            lockNotice_->setVisible(locked);
        if (locked) {
            start_->setEnabled(false);
            start_->setToolTip(tr("Stop the active server to run this profile."));
        } else {
            start_->setEnabled(server_.canStart());
            start_->setToolTip({});
        }
        const bool isActive = server_.running() || server_.state() == ServerProcess::State::Online;
        const QString obj = isActive ? QStringLiteral("phoenixActiveServerCard") : QStringLiteral("phoenixInactiveServerCard");
        if (objectName() != obj) {
            setObjectName(obj);
            style()->unpolish(this);
            style()->polish(this);
        }
    }

    void refresh()
    {
        const auto &def = server_.definition();
        name_->setText(def.name);
        const QSize size(30, 30);
        auto icon = def.icon.isEmpty() ? QPixmap{} : bundledArtwork(def.icon, size, devicePixelRatioF());
        if (icon.isNull()) icon = bundledArtwork(":/artwork/server_default.png", size, devicePixelRatioF());
        pageIcon_->setPixmap(icon.isNull() ? interfaceIcon("servers", theme_.accent).pixmap(size, devicePixelRatioF()) : icon);
        metadata_->setText(tr("%1    ·    %2    ·    %3")
            .arg(versionSummary(def), def.addressWithPort(), QDir::toNativeSeparators(def.directory)));
        QStringList description{def.description, QDir::toNativeSeparators(def.executable), server_.detail()};
        if (!def.crashHistory.isEmpty())
            description.append(tr("Recent crashes\n%1").arg(def.crashHistory.sliced(qMax(0, def.crashHistory.size() - 5)).join('\n')));
        description.removeAll({});
        details_->setText(description.join('\n'));
        const bool idle = !server_.busy();
        start_->setEnabled(!lockedByOther_ && server_.canStart());
        stop_->setEnabled(server_.canStop() || (server_.state() == ServerProcess::State::Error && server_.running()));
        restart_->setEnabled(server_.canRestart());
        edit_->setEnabled(idle);
        update_->setEnabled(idle && def.leviLamina.isEmpty());
        duplicate_->setEnabled(idle && def.leviLamina.isEmpty());
        force_->setEnabled(server_.running());
        cancelRetry_->setEnabled(server_.retryPending());
        remove_->setEnabled(idle);
        erase_->setEnabled(idle);
        const bool isActive = server_.running() || server_.state() == ServerProcess::State::Online;
        const QString obj = isActive ? QStringLiteral("phoenixActiveServerCard") : QStringLiteral("phoenixInactiveServerCard");
        if (objectName() != obj) {
            setObjectName(obj);
            style()->unpolish(this);
            style()->polish(this);
        }
        updateStatus();
        updateResources();
    }

    void updateStatus()
    {
        const auto state = server_.state();
        const auto color = serverStatusColor(state, theme_);
        status_->setText(state == ServerProcess::State::Online
            ? tr("%1 · %2").arg(server_.status(), formatUptime(server_.uptime())) : server_.status());
        status_->setToolTip(server_.detail());
        status_->setStyleSheet(QStringLiteral("color: %1;").arg(color.name()));
        dot_->setStatus(color, animated_ && isVisible() && transitionalStatus(state));
    }

    void updateResources()
    {
        const auto &prefs = monitor_.preferences();
        const auto *data = monitor_.data(server_.definition().id);
        const auto *sample = data && !data->stopped && data->session == server_.session() && server_.running()
            ? data->latest() : nullptr;
        const bool hasSample = sample != nullptr;
        if (metricCpu_)
            metricCpu_->setText(hasSample ? formatPercent(prefs.coreCpu ? sample->coreCpu : sample->cpu) : tr("—"));
        if (metricRam_)
            metricRam_->setText(hasSample ? formatBytes(prefs.privateMemory ? sample->process.privateCommit : sample->process.workingSet) : tr("—"));
        if (metricPlayers_) {
            const bool running = server_.running();
            const auto &companion = server_.companion();
            const auto compCount = (running && companion.supports(QStringLiteral("players")) && !companion.telemetryStale())
                ? companion.onlinePlayers() : std::nullopt;
            const auto &bq = server_.bedrockQuery().latest();
            int curP = 0;
            int capP = (bq && bq->capacity > 0) ? bq->capacity : 100;
            if (compCount) {
                curP = qMax(0, *compCount);
                const int snapCap = companion.snapshot().value(QStringLiteral("capacity")).toInt(-1);
                if (snapCap >= 0 && snapCap <= 100000)
                    capP = snapCap;
            } else if (bq && running) {
                curP = qMax(0, bq->online);
            }
            metricPlayers_->setText(running ? QStringLiteral("%1 / %2").arg(curP).arg(capP) : QStringLiteral("0 / %1").arg(capP));
        }
        if (metricPerf_) {
            const auto *gp = data && !data->gameplayHistory.empty() ? data->gameplayHistory.back().gameplay.get() : nullptr;
            metricPerf_->setText((gp && gp->tps) ? tr("%1 TPS").arg(*gp->tps, 0, 'f', 1)
                : (server_.running() ? tr("Running") : tr("Idle")));
        }
        resources_->setVisible(false);
    }

    std::function<void()> select, openConsole, openFiles, openNetworkDoctor, forceStop;
    std::function<void(ServerWizard::Mode)> edit;
    std::function<void(bool)> remove;
    std::function<void(const QString &)> report;

protected:
    void showEvent(QShowEvent *event) override
    {
        QFrame::showEvent(event);
        if (!removing_) {
            updateStatus();
            updateResources();
        }
    }
    void hideEvent(QHideEvent *event) override
    {
        if (!removing_)
            dot_->setStatus(serverStatusColor(server_.state(), theme_), false);
        QFrame::hideEvent(event);
    }

private:
    ServerProcess &server_;
    MonitoringService &monitor_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    bool removing_ = false;
    bool lockedByOther_ = false;
    QLabel *pageIcon_, *name_, *status_, *metadata_, *details_, *resources_;
    QLabel *metricCpu_ = nullptr, *metricRam_ = nullptr, *metricPlayers_ = nullptr, *metricPerf_ = nullptr;
    QLabel *lockNotice_ = nullptr;
    StatusDot *dot_;
    QList<ActionButton *> buttons_;
    ActionButton *select_, *start_, *stop_, *restart_, *edit_;
    QMenu *menu_;
    QAction *update_, *duplicate_, *force_, *cancelRetry_, *remove_, *erase_;
};

ServersPage::ServersPage(ServerManager &manager, MonitoringService &monitor, QWidget *parent)
    : QWidget(parent), manager_(manager), monitor_(monitor)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 18);
    layout->setSpacing(12);
    auto *crumb = label(tr("Workspace  /  Servers"), "caption");
    layout->addWidget(crumb);
    auto *heading = new QHBoxLayout;
    auto *titleCol = new QVBoxLayout;
    titleCol->setSpacing(4);
    titleCol->addWidget(label(tr("Servers"), "heading"));
    countBadge_ = label(tr("0 Running  ·  0 Inactive  ·  (BDS Limit: 1 Active Server Max)"), "caption");
    countBadge_->setStyleSheet(QStringLiteral("color: #22C55E; font-weight: 700;"));
    titleCol->addWidget(countBadge_);
    heading->addLayout(titleCol, 1);
    import_ = new ActionButton(tr("Import Server"), "files");
    create_ = new ActionButton(tr("+ Create Server"), "start", true);
    import_->setObjectName("importServer");
    create_->setObjectName("createServer");
    heading->addWidget(import_, 0, Qt::AlignVCenter);
    heading->addWidget(create_, 0, Qt::AlignVCenter);
    layout->addLayout(heading);

    // Amber BDS 1-Active-Server restriction banner
    auto *banner = panel("phoenixAmberBanner", this);
    banner->setObjectName(QStringLiteral("phoenixAmberBanner"));
    auto *bannerRow = new QHBoxLayout(banner);
    bannerRow->setContentsMargins(14, 10, 14, 10);
    bannerRow->setSpacing(10);
    auto *warnIcon = label(QStringLiteral("ⓘ"), nullptr, banner);
    warnIcon->setStyleSheet(QStringLiteral("color: #F59E0B; font-size: 16px; font-weight: 800;"));
    restrictionText_ = label(tr("Bedrock Dedicated Server restriction: Only 1 server can be active at a time. Stop the currently running server before launching another profile."), "caption", banner);
    restrictionText_->setWordWrap(true);
    restrictionText_->setStyleSheet(QStringLiteral("color: #FCD34D; font-weight: 600;"));
    bannerRow->addWidget(warnIcon);
    bannerRow->addWidget(restrictionText_, 1);
    layout->addWidget(banner);
    connect(import_, &QPushButton::clicked, this, [this] { wizard(ServerWizard::Mode::Import); });
    connect(create_, &QPushButton::clicked, this, [this] { wizard(ServerWizard::Mode::Create); });
    auto *controls = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setObjectName("serverSearch");
    search_->setPlaceholderText(tr("Search servers"));
    search_->setAccessibleName(tr("Search servers"));
    filter_ = new QComboBox;
    filter_->setAccessibleName(tr("Server status filter"));
    filter_->addItems({tr("All statuses"), tr("Online"), tr("Offline"), tr("In progress"), tr("Errors")});
    sort_ = new QComboBox;
    sort_->setAccessibleName(tr("Sort servers"));
    sort_->addItems({tr("Name"), tr("Newest first")});
    layoutChoice_ = new QComboBox;
    layoutChoice_->setAccessibleName(tr("Server layout"));
    layoutChoice_->addItems({tr("Cards"), tr("List")});
    controls->addWidget(search_, 1);
    controls->addWidget(filter_);
    controls->addWidget(sort_);
    controls->addWidget(layoutChoice_);
    layout->addLayout(controls);
    connect(search_, &QLineEdit::textChanged, this, &ServersPage::applyFilters);
    for (auto *combo : {filter_, sort_, layoutChoice_})
        connect(combo, &QComboBox::currentIndexChanged, this, &ServersPage::applyFilters);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->viewport()->setAutoFillBackground(false);
    content_ = new QWidget;
    content_->setObjectName("pageRoot");
    content_->setAttribute(Qt::WA_StyledBackground);
    cardsLayout_ = new QVBoxLayout(content_);
    cardsLayout_->setContentsMargins(0, 0, 4, 0);
    cardsLayout_->setSpacing(12);
    empty_ = label({}, "muted");
    emptyArt_ = label({});
    cardsLayout_->addWidget(emptyArt_);
    cardsLayout_->addWidget(empty_);
    cardsLayout_->addStretch();
    scroll->setWidget(content_);
    layout->addWidget(scroll, 1);
    connect(&manager_, &ServerManager::changed, this, &ServersPage::refresh);
    connect(&manager_, &ServerManager::activeChanged, this, &ServersPage::applyFilters);
    connect(&manager_, &ServerManager::activityChanged, this, &ServersPage::applyFilters);
    refresh();
}

void ServersPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    create_->setAppearance(theme, animated);
    import_->setAppearance(theme, animated);
    for (auto *card : cards_)
        card->setAppearance(theme, animated);
}

bool ServersPage::operationInProgress() const
{
    return dialog_ || deleting_;
}

void ServersPage::refresh()
{
    const auto old = cards_.keys();
    for (const auto &id : old) {
        if (!manager_.find(id)) {
            cards_.take(id)->retire();
        }
    }
    QList<ServerCard *> appeared;
    for (auto *server : manager_.servers()) {
        const auto id = server->definition().id;
        if (cards_.contains(id))
            continue;
        auto *card = new ServerCard(*server, monitor_, content_);
        cards_.insert(id, card);
        card->setAppearance(theme_, animated_);
        card->select = [this, id] { manager_.select(id); };
        card->openConsole = [this, id] {
            manager_.select(id);
            if (manager_.active() == manager_.find(id) && openConsole)
                openConsole();
        };
        card->openFiles = [this] { if (openFiles) openFiles(); };
        card->openNetworkDoctor = [this, server] {
            auto *dialog = new NetworkDoctorDialog(manager_, server->definition(), {}, theme_, animated_, this);
            dialog->notify = [this](const QString &msg) { report(msg); };
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->open();
        };
        card->forceStop = [this, server] { if (forceStop) forceStop(server); };
        card->edit = [this, server](ServerWizard::Mode mode) { wizard(mode, server); };
        card->remove = [this, server](bool permanent) { remove(server, permanent); };
        card->report = [this](const QString &text) { report(text); };
        appeared.append(card);
    }
    applyFilters();
    for (auto *card : appeared)
        card->fade(card);
}

void ServersPage::applyFilters()
{
    const auto search = search_->text().trimmed();
    const int filter = filter_->currentIndex();
    auto servers = manager_.servers();
    std::ranges::sort(servers, [this](const ServerProcess *left, const ServerProcess *right) {
        const auto &a = left->definition();
        const auto &b = right->definition();
        if (sort_->currentIndex() == 1 && a.created != b.created)
            return a.created > b.created;
        return QString::localeAwareCompare(a.name.toCaseFolded(), b.name.toCaseFolded()) < 0;
    });
    int runningCount = 0;
    QString activeRunningId;
    for (auto *s : servers) {
        if (s->running() || s->state() == ServerProcess::State::Online
            || s->state() == ServerProcess::State::Starting || s->state() == ServerProcess::State::Restarting) {
            ++runningCount;
            if (activeRunningId.isEmpty())
                activeRunningId = s->definition().id;
        }
    }
    const int inactiveCount = qMax(0, int(servers.size()) - runningCount);
    if (countBadge_) {
        countBadge_->setText(tr("%1 Running  ·  %2 Inactive  ·  (BDS Limit: 1 Active Server Max)")
            .arg(runningCount).arg(inactiveCount));
    }

    int row = 0;
    for (auto *server : servers) {
        const auto &definition = server->definition();
        auto *card = cards_.value(definition.id);
        if (!card)
            continue;
        const bool lockedByOther = !activeRunningId.isEmpty() && definition.id != activeRunningId;
        card->setLockedByOtherRunning(lockedByOther);
        const auto state = server->state();
        const bool matches = filter == 0 || (filter == 1 && state == ServerProcess::State::Online)
            || (filter == 2 && state == ServerProcess::State::Offline) || (filter == 3 && transitionalStatus(state))
            || (filter == 4 && (state == ServerProcess::State::Error || state == ServerProcess::State::Crashed));
        const bool visible = matches && (definition.name.contains(search, Qt::CaseInsensitive)
            || definition.directory.contains(search, Qt::CaseInsensitive));
        card->setVisible(visible);
        if (!visible)
            continue;
        if (cardsLayout_->indexOf(card) != row) {
            cardsLayout_->removeWidget(card);
            cardsLayout_->insertWidget(row, card);
        }
        card->setSelected(manager_.active() == server);
        card->setCompact(layoutChoice_->currentIndex() == 1);
        ++row;
    }
    empty_->setText(servers.isEmpty() ? tr("Create a server or import an existing Endstone directory.")
                                     : tr("No servers match your filters."));
    empty_->setVisible(row == 0);
    emptyArtwork(emptyArt_, "servers", servers.isEmpty());
}

void ServersPage::wizard(ServerWizard::Mode mode, ServerProcess *server)
{
    if (operationInProgress() || (server && server->busy()))
        return;
    auto definition = server ? server->definition() : ServerDefinition{};
    if (mode == ServerWizard::Mode::Duplicate) {
        definition.name += tr(" copy");
        definition.id.clear();
        definition.address.clear();
        definition.lastStarted = {};
        definition.crashHistory.clear();
        QMap<QString, QString> cleanEnv;
        for (auto it = definition.environment.cbegin(); it != definition.environment.cend(); ++it) {
            if (!content::isSensitiveKeyName(it.key())
                && !it.key().startsWith(QLatin1String("ENDSTONE_MANAGER_"), Qt::CaseInsensitive)
                && !it.key().startsWith(QLatin1String("DDNS_"), Qt::CaseInsensitive))
                cleanEnv.insert(it.key(), it.value());
        }
        definition.environment = cleanEnv;
    }
    auto *dialog = new ServerWizard(manager_, mode, definition, theme_, animated_, this);
    dialog_ = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this] { report(tr("Server configuration saved.")); });
    dialog->open();
}

void ServersPage::remove(ServerProcess *server, bool permanent)
{
    if (operationInProgress() || server->busy() || manager_.maintenanceReserved(server->definition().id))
        return;
    const auto id = server->definition().id;
    if (!permanent) {
        const auto error = manager_.remove(id);
        report(error.isEmpty() ? tr("Server removed from the manager.") : error);
        return;
    }
    const auto directory = server->definition().directory;
    auto *confirm = new QMessageBox(QMessageBox::Warning, tr("Permanently delete server"),
        tr("Permanently delete %1 and all worlds, plugins and files in %2?")
            .arg(server->definition().name, QDir::toNativeSeparators(directory)),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    confirm->setTextFormat(Qt::PlainText);
    confirm->setDefaultButton(QMessageBox::Cancel);
    confirm->setAttribute(Qt::WA_DeleteOnClose);
    const QPointer<ServerProcess> guarded(server);
    connect(confirm, &QMessageBox::finished, this, [this, guarded, id, directory](int result) {
        if (result != QMessageBox::Yes || !guarded || guarded->busy() || manager_.maintenanceReserved(id))
            return;
        if (ServerManager::directoryInUse(directory)) {
            report(tr("Stop the external server before deleting its files."));
            return;
        }
        const auto resolved = canonicalServerPath(directory);
        const QFileInfo info(directory);
        if (resolved.isEmpty() || !info.isDir() || info.isSymLink() || serverPathKey(resolved) != serverPathKey(directory)
            || QDir(resolved).isRoot() || serverPathKey(QDir::homePath()).startsWith(serverPathKey(resolved) + '/')
            || serverPathKey(QDir::homePath()) == serverPathKey(resolved)) {
            report(tr("This directory cannot be safely deleted."));
            return;
        }
        auto lock = content::lockOfflineDirectory(resolved);
        if (!lock) { report(tr("Another operation is using this server directory.")); return; }
        QDir parent = QFileInfo(resolved).absoluteDir();
        const auto leaf = QFileInfo(resolved).fileName();
        const auto staging = QStringLiteral(".endstone-delete-%1").arg(id);
#ifdef Q_OS_WIN
        // An open QLockFile handle blocks renaming its parent on Windows.
        // A competing operation that opens the lock again also prevents the move.
        lock.reset();
        if (QFileInfo::exists(QDir(resolved).filePath(".endstone-manager.lock"))) {
            report(tr("Another operation is using this server directory."));
            return;
        }
#endif
        if (parent.exists(staging) || !parent.rename(leaf, staging)) {
            report(tr("Could not move the server directory into deletion staging."));
            return;
        }
        const auto path = parent.filePath(staging);
        const auto error = manager_.remove(id);
        if (!error.isEmpty()) {
            if (!parent.rename(staging, leaf))
                report(tr("Registry write failed. Server data is intact at %1.").arg(path));
            else report(error);
            return;
        }
        lock.reset();
        deleting_ = true;
        QThreadPool::globalInstance()->start([this, path] {
            const QFileInfo staging(path);
            const bool deleted = staging.isDir() && !staging.isSymLink() && !staging.isJunction()
                && staging.canonicalFilePath() == staging.absoluteFilePath() && QDir(path).removeRecursively();
            QMetaObject::invokeMethod(this, [this, deleted, path] {
                deleting_ = false;
                report(deleted ? tr("Server directory deleted.")
                    : tr("Registry entry removed. Files remain in deletion staging at %1.").arg(path));
            }, Qt::QueuedConnection);
        });
    });
    confirm->open();
}

void ServersPage::report(const QString &message)
{
    if (notify)
        notify(message);
}
