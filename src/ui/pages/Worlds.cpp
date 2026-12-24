#include "ui/pages/Worlds.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/SoundManager.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
const QStringList illustrations{":/artwork/world_overworld.jpg", ":/artwork/world_nether.jpg", ":/artwork/world_end.jpg"};

int artwork(const QString &name)
{
    if (name.contains("nether", Qt::CaseInsensitive)) return 1;
    if (name.contains("the end", Qt::CaseInsensitive)) return 2;
    return 0;
}
}

WorldsPage::WorldsPage(ServerManager &manager) : manager_(manager)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 6, 4, 10);
    layout->setSpacing(8);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addWidget(label(tr("Worlds"), "section"));
    actions->addSpacing(6);
    const auto button = [this, actions](const QString &name, const auto &callback) {
        auto *control = new QPushButton(name);
        actions->addWidget(control);
        connect(control, &QPushButton::clicked, this, callback);
    };
    button(tr("Create world"), [this] { create(); });
    button(tr("Import world"), [this] { importWorld(); });
    button(tr("Refresh"), [this] { refresh(); });
    actions->addStretch();
    layout->addLayout(actions);
    auto *split = new QSplitter;
    list_ = new QListWidget;
    list_->setAccessibleName(tr("Bedrock worlds"));
    list_->setIconSize({76, 48});
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    split->addWidget(list_);
    auto *card = panel();
    auto *detail = new QVBoxLayout(card);
    detail->setContentsMargins(16, 16, 16, 16);
    picture_ = label({});
    picture_->setAlignment(Qt::AlignCenter);
    picture_->setToolTip(tr("Decorative voxel world artwork"));
    detail->addWidget(picture_);
    title_ = label({}, "section");
    detail->addWidget(title_);
    summary_ = label({}, "muted");
    summary_->setTextFormat(Qt::PlainText);
    summary_->setWordWrap(true);
    summary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    detail->addWidget(summary_);
    auto *worldActions = new QHBoxLayout;
    auto *packs = new QPushButton(tr("Manage world packs"));
    auto *options = new QPushButton(tr("World actions"));
    worldActions->addWidget(packs);
    worldActions->addWidget(options);
    worldActions->addStretch();
    detail->addLayout(worldActions);
    detail->addStretch();
    split->addWidget(card);
    split->setSizes({380, 560});
    layout->addWidget(split, 1);
    status_ = label({}, "caption");
    layout->addWidget(status_);
    connect(list_, &QListWidget::currentRowChanged, this, &WorldsPage::details);
    connect(list_, &QListWidget::customContextMenuRequested, this, &WorldsPage::menu);
    connect(options, &QPushButton::clicked, this, [this] { menu(list_->viewport()->rect().center()); });
    connect(packs, &QPushButton::clicked, this, [this] {
        if (list_->currentRow() >= 0 && managePacks) managePacks(worlds_.at(list_->currentRow()).directory);
    });
    connect(&manager_, &ServerManager::activeChanged, this, [this] { if (isVisible()) refresh(); });
}

void WorldsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void WorldsPage::refresh()
{
    if (scan_) scan_->store(true);
    const int request = ++request_;
    const auto *server = manager_.active();
    if (!server) {
        worlds_.clear();
        list_->clear();
        status_->setText(tr("Select a managed server."));
        details();
        return;
    }
    const auto def = server->definition();
    status_->setText(tr("Discovering Bedrock worlds…"));
    scan_ = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<QList<content::BedrockWorld>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request] {
        if (request == request_) {
            const auto old = worlds_.value(list_->currentRow()).directory;
            worlds_ = watcher->result();
            const QSignalBlocker blocker(list_);
            list_->clear();
            int selected = 0;
            for (int i = 0; i < worlds_.size(); ++i) {
                const auto &world = worlds_[i];
                auto *item = new QListWidgetItem(QIcon(bundledArtwork(illustrations[artwork(world.name)], {76, 48}, devicePixelRatioF())),
                    world.name + '\n' + (world.active ? tr("Configured active world") : tr("Inactive world"))
                        + "  ·  " + formatBytes(world.size), list_);
                item->setSizeHint({210, 60});
                if (world.directory == old) selected = i;
            }
            if (!worlds_.isEmpty()) list_->setCurrentRow(selected);
            status_->setText(worlds_.isEmpty() ? tr("No generated Bedrock worlds found.") : tr("%1 worlds").arg(worlds_.size()));
            details();
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([def, flag = scan_] { return content::discoverWorlds(def, flag.get()); }));
}

void WorldsPage::details()
{
    const int index = list_->currentRow();
    if (index < 0 || index >= worlds_.size()) {
        emptyArtwork(picture_, "worlds", true);
        title_->setText(tr("No world selected"));
        summary_->clear();
        return;
    }
    const auto &world = worlds_[index];
    picture_->show();
    if (isVisible() && MotionController::instance().shouldAnimateWidget(picture_, MotionController::Scope::MicroInteraction)) {
        AnimationEngine::instance().fade(picture_, 0.72, 1.0, MotionController::Scope::MicroInteraction, 160, QStringLiteral("worldPreviewFade"));
        AnimationEngine::instance().fade(summary_, 0.72, 1.0, MotionController::Scope::MicroInteraction, 150, QStringLiteral("worldSummaryFade"));
    }
    picture_->setPixmap(bundledArtwork(illustrations[artwork(world.name)], {410, 164}, devicePixelRatioF()));
    title_->setText(world.name);
    title_->setTextFormat(Qt::PlainText);
    summary_->setText(tr("Directory  %1\nStorage  %2\nModified  %3\nBehavior Packs  %4  ·  Resource Packs  %5\nSafety snapshots  %6")
        .arg(world.directory, formatBytes(world.size), world.modified.toString(Qt::ISODate))
        .arg(world.behaviors).arg(world.resources).arg(world.snapshots)
        + (world.gameMode.isEmpty() ? QString{} : tr("\nConfigured game mode  %1").arg(world.gameMode))
        + (world.difficulty.isEmpty() ? QString{} : tr("\nConfigured difficulty  %1").arg(world.difficulty))
        + (world.warning.isEmpty() ? QString{} : "\n" + world.warning));
}

void WorldsPage::operation(content::WorldAction action, const QString &world, const QString &argument,
                           const ServerProperties &settings, bool start)
{
    if (busy() || !manager_.active()) return;
    const auto def = manager_.active()->definition();
    const auto flag = cancel_ = std::make_shared<std::atomic_bool>(false);
    auto *progress = new QProgressDialog(tr("Working with Bedrock world data…"), tr("Cancel"), 0, 0, this);
    progress->setMinimumDuration(200);
    connect(progress, &QProgressDialog::canceled, this, [flag] { flag->store(true); });
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, progress, def, start, flag, world, action] {
        const auto error = watcher->result();
        watcher->deleteLater();
        progress->deleteLater();
        cancel_.reset();
        refresh();
        if (!error.isEmpty()) {
            if (!flag->load()) SoundManager::feedback(this, "notifications/error");
            QMessageBox::warning(this, tr("World operation"), error);
            return;
        }
        SoundManager::feedback(this, action == content::WorldAction::Activate ? "files/world_switch" : "files/world_transfer");
        if (auto *server = manager_.find(def.id); server && start) {
            status_->setText(tr("Starting the server with %1…").arg(world));
            auto connection = std::make_shared<QMetaObject::Connection>();
            *connection = connect(server, &ServerProcess::stateChanged, this, [this, server, connection, world] {
                if (server->state() != ServerProcess::State::Online && server->state() != ServerProcess::State::Error
                    && server->state() != ServerProcess::State::Crashed) return;
                disconnect(*connection);
                refresh();
                if (server->state() != ServerProcess::State::Online
                    || readServerProperties(server->definition().directory).value("level-name") != world)
                    QMessageBox::warning(this, tr("World startup"), tr("The new world configuration was saved. Check Console for the server startup result."));
            });
            server->start();
        }
    });
    watcher->setFuture(QtConcurrent::run([def, action, world, argument, settings, flag] {
        return content::changeWorld(def, action, world, argument, settings, flag.get());
    }));
}

void WorldsPage::create()
{
    if (!manager_.active() || busy()) return;
    QDialog wizard(this);
    wizard.setWindowTitle(tr("Configure a new Bedrock world"));
    auto *form = new QFormLayout(&wizard);
    auto *name = new QLineEdit;
    auto *seed = new QLineEdit;
    auto *mode = new QComboBox;
    auto *difficulty = new QComboBox;
    mode->addItems({"survival","creative","adventure"});
    difficulty->addItems({"easy","normal","hard","peaceful"});
    form->addRow(tr("World directory"), name);
    form->addRow(tr("Seed"), seed);
    form->addRow(tr("Game mode"), mode);
    form->addRow(tr("Difficulty"), difficulty);
    auto *notice = label(tr("Bedrock generates the world when the server next starts. Manage add-ons after the first start."), "caption");
    notice->setWordWrap(true);
    notice->setMinimumWidth(340);
    form->addRow(notice);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &wizard, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &wizard, &QDialog::reject);
    if (wizard.exec() != QDialog::Accepted || name->text().isEmpty()) return;
    const auto response = QMessageBox::question(this, tr("Generate world now?"),
        tr("Start the server immediately after saving the new world configuration?"), QMessageBox::Yes | QMessageBox::No);
    operation(content::WorldAction::ConfigureNew, name->text(), {},
        {{"level-seed", seed->text()}, {"gamemode", mode->currentText()}, {"difficulty", difficulty->currentText()}},
        response == QMessageBox::Yes);
}

void WorldsPage::importWorld()
{
    if (!manager_.active() || busy()) return;
    const auto type = QMessageBox::question(this, tr("Import Bedrock world"),
        tr("Import a .mcworld or ZIP archive? Choose No for an unpacked folder."),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (type == QMessageBox::Cancel) return;
    const auto source = type == QMessageBox::Yes
        ? QFileDialog::getOpenFileName(this, tr("Import world archive"), {}, tr("Bedrock worlds (*.mcworld *.zip)"))
        : QFileDialog::getExistingDirectory(this, tr("Import world folder"));
    if (source.isEmpty()) return;
    bool accepted = false;
    const auto name = QInputDialog::getText(this, tr("World destination"), tr("New world directory"), QLineEdit::Normal,
        QFileInfo(source).completeBaseName(), &accepted);
    if (accepted) operation(content::WorldAction::Import, name, source);
}

void WorldsPage::switchTo(const QString &world, const QString &review)
{
    auto *server = manager_.active();
    if (!server || busy()) return;
    const bool running = server->running();
    if (QMessageBox::question(this, tr("Activate world"), tr("Set the server's level-name to %1?\n%2\n%3")
        .arg(world, review, running ? tr("The server will stop gracefully first.") : tr("The prior world is saved in the recovery journal."))) != QMessageBox::Yes)
        return;
    const bool start = QMessageBox::question(this, tr("Start after activation?"),
        tr("Start the server after the active world configuration is saved?")) == QMessageBox::Yes;
    if (!running) { operation(content::WorldAction::Activate, world, {}, {}, start); return; }
    const auto id = server->definition().id;
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(server, &ServerProcess::stateChanged, this, [this, server, connection, id, world, start] {
        if (server->state() != ServerProcess::State::Offline) return;
        disconnect(*connection);
        if (manager_.active() && manager_.active()->definition().id == id)
            operation(content::WorldAction::Activate, world, {}, {}, start);
    });
    server->stop();
}

void WorldsPage::menu(const QPoint &position)
{
    const int row = list_->currentRow();
    if (row < 0 || row >= worlds_.size() || !manager_.active() || busy()) return;
    const auto server = manager_.active()->definition();
    const auto world = worlds_[row];
    using A = content::WorldAction;
    QMenu actions;
    actions.addAction(tr("Activate"), this, [&] {
        const auto review = tr("Behavior Packs %1 · Resource Packs %2").arg(world.behaviors).arg(world.resources);
        const auto warnings = content::worldPackWarnings(server, world.directory);
        switchTo(world.directory, warnings.isEmpty() ? review : review + '\n' + warnings.mid(0, 8).join('\n'));
    })->setEnabled(!world.active);
    const auto named = [&](const QString &title, A action) {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, title, tr("New directory name"), QLineEdit::Normal, {}, &accepted);
        if (accepted) operation(action, world.directory, name);
    };
    actions.addAction(tr("Duplicate"), this, [&] { named(tr("Duplicate world"), A::Duplicate); });
    actions.addAction(tr("Rename"), this, [&] { named(tr("Rename world"), A::Rename); });
    actions.addAction(tr("Export archive"), this, [&] {
        const auto external = content::worldPackWarnings(server, world.directory, true);
        if (!external.isEmpty() && QMessageBox::question(this, tr("External pack references"),
            tr("The exported world needs packs supplied separately. Continue?\n%1").arg(external.mid(0, 8).join('\n'))) != QMessageBox::Yes) return;
        const auto path = QFileDialog::getSaveFileName(this, tr("Export world"), world.directory + ".mcworld",
            tr("Bedrock world (*.mcworld);;ZIP archive (*.zip)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty()) operation(A::Export, world.directory, path);
    });
    actions.addAction(tr("Export as folder"), this, [&] {
        const auto parent = QFileDialog::getExistingDirectory(this, tr("Export outside server"));
        if (!parent.isEmpty()) operation(A::Export, world.directory, QDir(parent).filePath(world.directory));
    });
    actions.addAction(tr("Create safety snapshot"), this, [&] { operation(A::Snapshot, world.directory); });
    actions.addAction(tr("Restore snapshot"), this, [&] {
        bool accepted = false;
        const auto snapshot = QInputDialog::getItem(this, tr("Restore world snapshot"), tr("Snapshot UTC"),
            content::worldSnapshots(server, world.directory), 0, false, &accepted);
        if (accepted && QMessageBox::question(this, tr("Restore snapshot"),
            tr("Replace the selected world's current data? The current data goes into the recovery journal.")) == QMessageBox::Yes)
            operation(A::Restore, world.directory, snapshot);
    })->setEnabled(world.snapshots > 0);
    actions.addAction(tr("Open folder"), this, [&] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir(server.directory).filePath("worlds/" + world.directory)));
    });
    actions.addAction(tr("Delete world"), this, [&] {
        if (QMessageBox::question(this, tr("Delete world"), tr("Move %1 to the recovery journal?").arg(world.name)) == QMessageBox::Yes)
            operation(A::Remove, world.directory);
    })->setEnabled(!world.active);
    actions.exec(list_->viewport()->mapToGlobal(position));
}
