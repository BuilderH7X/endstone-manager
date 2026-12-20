#include "ui/pages/ImportPage.hpp"
#include "ui/pages/DownloadQueue.hpp"
#include "content/ContentInventory.hpp"
#include "content/ContentTransaction.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QVBoxLayout>
#include <QtConcurrentRun>

ImportPage::ImportPage(ServerManager &manager, content::ContentInventoryService *inventory, QWidget *parent)
    : manager_(manager), inventory_(inventory)
{
    if (parent)
        setParent(parent);
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(26, 20, 26, 20);
    layout->setSpacing(10);
    layout->addWidget(label(tr("Add-on Manager & Import Center"), "heading", this));
    destination_ = label({}, "caption", this);
    destination_->setTextFormat(Qt::PlainText);
    layout->addWidget(destination_);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    browse_ = new ActionButton(tr("Choose package…"), "files", false);
    browseFolder_ = new ActionButton(tr("Import folder…"), "files", false);
    apply_ = new ActionButton(tr("Import reviewed package"), "start", true);
    apply_->setObjectName("importReviewedPackage");
    actions->addWidget(browse_);
    actions->addWidget(browseFolder_);

    auto *sources = new ActionButton(tr("Browse content…"), "search", false);
    auto *links = new QMenu(sources);
    const auto addLink = [links](const QString &text, const QString &address) {
        links->addAction(text, links, [address] { QDesktopServices::openUrl(QUrl(address)); });
    };
    addLink(tr("Minecraft Marketplace"), "https://www.minecraft.net/en-us/marketplace");
    addLink(QStringLiteral("CurseForge (Bedrock)"), "https://www.curseforge.com/minecraft-bedrock");
    addLink(QStringLiteral("MCPEDL"), "https://mcpedl.com/");
    addLink(tr("Endstone plugin catalogue"), "https://next.endstone.dev/plugins");
    links->addSeparator();
    addLink(tr("Export an authorized world or template"),
        "https://learn.microsoft.com/en-us/minecraft/creator/documents/createaworldtemplate?view=minecraft-bedrock-stable");
    sources->setMenu(links);
    actions->addWidget(sources);

    auto *downloads = new ActionButton(tr("Downloads…"), "download", false);
    connect(downloads, &QPushButton::clicked, this, [this] { showDownloadQueue(window()); });
    actions->addWidget(downloads);

    rollback_ = new ActionButton(tr("Rollback last import"), "reset", false);
    rollback_->setObjectName("rollbackLastImport");
    actions->addWidget(rollback_);

    actions->addStretch();
    actions->addWidget(apply_);
    layout->addLayout(actions);

    worldName_ = new QLineEdit(this);
    worldName_->setPlaceholderText(tr("New world directory name"));
    worldName_->setAccessibleName(worldName_->placeholderText());
    worldName_->setMaxLength(120);
    layout->addWidget(worldName_);

    auto *worldActivationRow = new QHBoxLayout;
    worldActivationRow->setSpacing(8);
    activateWorldCheck_ = new QCheckBox(tr("Activate imported packs in world:"), this);
    activateWorldCheck_->setObjectName("importActivateWorldCheck");
    targetWorld_ = new QComboBox(this);
    targetWorld_->setObjectName("importTargetWorldCombo");
    targetWorld_->setMinimumWidth(200);
    worldActivationRow->addWidget(activateWorldCheck_);
    worldActivationRow->addWidget(targetWorld_);
    worldActivationRow->addStretch();
    layout->addLayout(worldActivationRow);

    details_ = new QPlainTextEdit(this);
    details_->setObjectName("importReviewDetails");
    details_->setReadOnly(true);
    details_->setPlaceholderText(tr("Drop a local Bedrock world (.mcworld/.mctemplate), add-on (.mcaddon/.mcpack), unpacked pack folder, or Endstone plugin here."));
    layout->addWidget(details_, 1);

    status_ = label({}, "caption", this);
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    layout->addWidget(status_);

    connect(browse_, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Choose an authorized content package"), {},
            tr("Bedrock and Endstone packages (*.mcaddon *.mcpack *.mcworld *.mctemplate *.whl *.dll *.so *.zip)"));
        if (!path.isEmpty()) inspect(path);
    });
    connect(browseFolder_, &QPushButton::clicked, this, [this] {
        const auto dir = QFileDialog::getExistingDirectory(this, tr("Choose an unpacked Bedrock pack folder"));
        if (!dir.isEmpty()) inspect(dir);
    });
    connect(apply_, &QPushButton::clicked, this, &ImportPage::apply);
    connect(rollback_, &QPushButton::clicked, this, &ImportPage::rollbackLatest);
    connect(worldName_, &QLineEdit::textChanged, this, &ImportPage::refreshControls);
    connect(activateWorldCheck_, &QCheckBox::toggled, this, &ImportPage::refreshControls);
    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        review_ = {};
        details_->clear();
        status_->clear();
        refreshWorlds();
        refreshControls();
    });
    connect(&manager_, &ServerManager::activityChanged, this, &ImportPage::refreshControls);
    refreshWorlds();
    refreshControls();
}

void ImportPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    for (auto *btn : {browse_, browseFolder_, rollback_, apply_}) {
        if (btn)
            btn->setAppearance(theme, animated);
    }
}

void ImportPage::refreshWorlds()
{
    targetWorld_->clear();
    const auto *server = manager_.active();
    if (!server) return;
    const auto worlds = content::listWorlds(server->definition().directory);
    for (const auto &w : worlds)
        targetWorld_->addItem(w);
    const QString activeWorld = readServerProperties(server->definition().directory).value(QStringLiteral("level-name"));
    if (!activeWorld.isEmpty()) {
        const int idx = targetWorld_->findText(activeWorld);
        if (idx >= 0) targetWorld_->setCurrentIndex(idx);
    }
}

void ImportPage::refreshControls()
{
    const auto *server = manager_.active();
    destination_->setText(server ? tr("Import into %1").arg(server->definition().name) : tr("Select a managed server."));
    const bool busy = inspecting_ || applying_;
    const bool world = review_.kind == content::ImportReview::Kind::World && review_.error.isEmpty();
    const bool packs = review_.kind == content::ImportReview::Kind::Packs && review_.error.isEmpty();
    worldName_->setVisible(world);
    worldName_->setEnabled(!busy);
    activateWorldCheck_->setVisible(packs && targetWorld_->count() > 0);
    targetWorld_->setVisible(packs && targetWorld_->count() > 0);
    targetWorld_->setEnabled(!busy && activateWorldCheck_->isChecked());
    browse_->setEnabled(server && !busy);
    browseFolder_->setEnabled(server && !busy);
    rollback_->setEnabled(server && !server->busy() && !busy
                          && !content::Transaction::history(server->definition().directory).isEmpty());
    apply_->setEnabled(server && !server->busy() && !busy && review_.kind != content::ImportReview::Kind::Unknown
        && review_.error.isEmpty() && (!world || !worldName_->text().trimmed().isEmpty()));
}

void ImportPage::inspect(const QString &path)
{
    const auto *current = manager_.active();
    if (!current || inspecting_ || applying_) return;
    target_ = current->definition();
    review_ = {};
    inspecting_ = true;
    details_->clear();
    status_->setText(tr("Reading and validating the package…"));
    refreshControls();
    auto *worker = new QFutureWatcher<content::ImportReview>(this);
    connect(worker, &QFutureWatcher<content::ImportReview>::finished, this, [this, worker] {
        const auto plan = worker->result();
        worker->deleteLater();
        inspecting_ = false;
        const auto *target = manager_.active();
        if (target && target->definition().id == target_.id) {
            review_ = plan;
            details_->setPlainText(QDir::toNativeSeparators(review_.source) + "\n\n" + review_.details.join('\n'));
            worldName_->setText(review_.worldName);
            status_->setText(review_.error.isEmpty()
                ? tr("Review the destination and package details. Stop the server before importing.") : review_.error);
        }
        refreshControls();
    });
    worker->setFuture(QtConcurrent::run([path, server = target_] { return content::inspectImport(path, server); }));
}

void ImportPage::apply()
{
    const auto *current = manager_.active();
    if (!current || !apply_->isEnabled()) return;
    const auto server = current->definition();
    if (server.id != target_.id || server.minecraft != target_.minecraft || server.endstone != target_.endstone
        || server.leviLamina != target_.leviLamina || server.directory != target_.directory) {
        status_->setText(tr("The server or runtime changed. Review the package again."));
        return;
    }
    applying_ = true;
    status_->setText(tr("Importing the reviewed package…"));
    refreshControls();
    QString selectedWorld;
    if (review_.kind == content::ImportReview::Kind::World)
        selectedWorld = worldName_->text().trimmed();
    else if (review_.kind == content::ImportReview::Kind::Packs && activateWorldCheck_->isChecked())
        selectedWorld = targetWorld_->currentText().trimmed();
    auto *worker = new QFutureWatcher<QString>(this);
    connect(worker, &QFutureWatcher<QString>::finished, this, [this, worker, server] {
        const auto error = worker->result();
        worker->deleteLater();
        applying_ = false;
        if (const auto *active = manager_.active(); active && active->definition().id == server.id) {
            status_->setText(error.isEmpty() ? tr("Import completed. The original package is preserved.") : error);
            if (error.isEmpty()) {
                review_ = {};
                if (inventory_)
                    inventory_->invalidate(server.id);
                refreshWorlds();
            }
        }
        refreshControls();
    });
    worker->setFuture(QtConcurrent::run([review = review_, server, name = selectedWorld] {
        return content::applyImport(review, server, name);
    }));
}

void ImportPage::rollbackLatest()
{
    const auto *current = manager_.active();
    if (!current || current->busy() || inspecting_ || applying_) return;
    const auto server = current->definition();
    applying_ = true;
    status_->setText(tr("Rolling back the latest content transaction…"));
    refreshControls();
    auto *worker = new QFutureWatcher<QString>(this);
    connect(worker, &QFutureWatcher<QString>::finished, this, [this, worker, server] {
        const auto error = worker->result();
        worker->deleteLater();
        applying_ = false;
        if (const auto *active = manager_.active(); active && active->definition().id == server.id) {
            status_->setText(error.isEmpty() ? tr("Rolled back the latest content transaction.") : error);
            if (error.isEmpty() && inventory_)
                inventory_->invalidate(server.id);
            refreshWorlds();
        }
        refreshControls();
    });
    worker->setFuture(QtConcurrent::run([dir = server.directory] {
        return content::Transaction::rollbackLatest(dir);
    }));
}

void ImportPage::dragEnterEvent(QDragEnterEvent *event)
{
    const auto items = event->mimeData()->urls();
    if (browse_->isEnabled() && items.size() == 1 && items.first().isLocalFile()) event->acceptProposedAction();
}

void ImportPage::dropEvent(QDropEvent *event)
{
    const auto items = event->mimeData()->urls();
    if (!browse_->isEnabled() || items.size() != 1 || !items.first().isLocalFile()) return;
    event->acceptProposedAction();
    inspect(items.first().toLocalFile());
}
