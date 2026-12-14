#include "ui/pages/ContentPage.hpp"
#include "ui/pages/DownloadQueue.hpp"
#include "ui/components/SoundManager.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "services/Downloads.hpp"
#include "services/LeviLaminaPlan.hpp"
#include "services/OptimizerIntegration.hpp"
#include "server/ServerManager.hpp"
#include "services/CompanionInstaller.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QHostAddress>
#include <QPlainTextEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSortFilterProxyModel>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QSettings>
#include <QSet>
#include <QTableView>
#include <QTcpServer>
#include <QTreeWidget>
#include <QUdpSocket>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
enum { RowRole = Qt::UserRole + 1 };

template<class Work, class Done>
void run(QObject *owner, Work work, Done done)
{
    using Result = std::invoke_result_t<Work>;
    auto *watcher = new QFutureWatcher<Result>(owner);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, owner, [watcher, done = std::move(done)]() mutable {
        const auto result = watcher->result();
        watcher->deleteLater();
        done(result);
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}

bool confirm(QWidget *parent, const QString &title, const QString &question, const QString &information = {})
{
    QMessageBox dialog(QMessageBox::Question, title, question, QMessageBox::Yes | QMessageBox::Cancel, parent);
    dialog.setTextFormat(Qt::PlainText);
    dialog.setInformativeText(information);
    dialog.setDefaultButton(QMessageBox::Cancel);
    return dialog.exec() == QMessageBox::Yes;
}

QString packType(content::PackKind type)
{
    switch (type) {
    case content::PackKind::Behavior: return QObject::tr("Behavior");
    case content::PackKind::Resource: return QObject::tr("Resource");
    default: return QObject::tr("Unsupported");
    }
}

QString packDetails(const content::Pack &pack)
{
    QStringList detail{pack.name + " " + pack.version, pack.description,
        QObject::tr("Identity %1 · minimum engine %2 · %3").arg(pack.uuid, pack.minimumEngine, content::packStatus(pack)),
        pack.path};
    if (!pack.world.isEmpty()) detail.append(QObject::tr("World-local pack in %1").arg(pack.world));
    if (!pack.scripts.isEmpty()) detail.append(QObject::tr("Scripts: %1").arg(pack.scripts.join(", ")));
    for (const auto &dependency : pack.dependencies)
        detail.append(QObject::tr("Dependency → %1 %2")
            .arg(dependency.uuid.isEmpty() ? dependency.module : dependency.uuid, dependency.version));
    for (const auto &issue : pack.issues)
        detail.append(QStringLiteral("[%1] %2 — %3").arg(issue.code, issue.field, issue.message));
    return detail.join('\n');
}

QString pluginDetails(const content::PluginInfo &item)
{
    QStringList lines{QStringLiteral("%1 %2 · %3").arg(item.name, item.version, item.status),
        item.description, QObject::tr("%1 · %2").arg(item.type, item.compatibility),
        item.author, item.path, item.source};
    if (!item.api.isEmpty()) lines.append(QObject::tr("API %1").arg(item.api));
    if (item.size > 0) lines.append(formatBytes(quint64(item.size)));
    if (!item.hash.isEmpty()) lines.append("SHA-256 " + QString::fromLatin1(item.hash));
    if (!item.requiresPlugins.isEmpty()) lines.append(QObject::tr("Required plugins: %1").arg(item.requiresPlugins.join(", ")));
    if (!item.optionalPlugins.isEmpty()) lines.append(QObject::tr("Optional plugins: %1").arg(item.optionalPlugins.join(", ")));
    if (!item.packages.isEmpty()) lines.append(QObject::tr("Python requirements: %1").arg(item.packages.join(", ")));
    if (!item.imports.isEmpty()) lines.append(QObject::tr("Native imports: %1").arg(item.imports.join(", ")));
    if (!item.error.isEmpty()) lines.append(item.error);
    lines.append(item.warnings);
    lines.removeAll({});
    return lines.join('\n');
}

QString readOnlyReport(QWidget *parent, const QString &title, const QString &text, const QString &apply)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.resize(690, 495);
    auto *layout = new QVBoxLayout(&dialog);
    auto *report = new QPlainTextEdit(text);
    report->setReadOnly(true);
    layout->addWidget(report);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!apply.isEmpty()) {
        auto *ok = buttons->addButton(apply, QDialogButtonBox::AcceptRole);
        QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    }
    layout->addWidget(buttons);
    return dialog.exec() == QDialog::Accepted ? apply : QString{};
}

struct Inventory {
    QList<content::Pack> packs;
    QList<content::PluginInfo> plugins;
    QStringList worlds;
};

QListWidgetItem *packReference(QListWidget &list, const QJsonValue &value, const QList<content::Pack> &inventory)
{
    const auto reference = value.toObject();
    const auto id = reference.value("pack_id").toString();
    QStringList vector;
    for (const auto &part : reference.value("version").toArray()) vector.append(QString::number(part.toInt()));
    auto title = id + "  " + vector.join('.');
    for (const auto &pack : inventory) {
        if (pack.uuid == id && pack.version == vector.join('.')) {
            title = pack.name + "  " + pack.version;
            break;
        }
    }
    auto *item = new QListWidgetItem(title, &list);
    item->setData(Qt::UserRole, QVariant::fromValue(value));
    return item;
}
}

ContentPage::ContentPage(ServerManager &manager, bool packs, QWidget *parent)
    : QWidget(parent), manager_(manager), packs_(packs)
{
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(26, 20, 26, 20);
    heading_ = label(packs ? tr("Add-ons") : tr("Plugins"), "heading");
    layout->addWidget(heading_);
    status_ = label({}, "caption");
    status_->setWordWrap(true);
    layout->addWidget(status_);
    auto *toolbar = new QHBoxLayout;
    const auto button = [&](QHBoxLayout *row, const QString &title, const QString &icon, auto action) {
        auto *control = new ActionButton(title, icon);
        buttons_.append(control);
        row->addWidget(control);
        connect(control, &QPushButton::clicked, this, action);
        return control;
    };
    button(toolbar, tr("Refresh"), "restart", [this] { refresh(); });
    auto *install = button(toolbar, packs ? tr("Import archive") : tr("Install package"), "files", [this] { chooseFile(false); });
    if (packs) button(toolbar, tr("Import folder"), "worlds", [this] { chooseFile(true); });
    else endstoneActions_.append(button(toolbar, tr("Repository or HTTPS"), "files", [this] { chooseRemote(); }));
    auto *rollbackAction = button(toolbar, tr("Rollback latest change"), "restart", [this] { rollback(); });
    if (!packs) {
        endstoneActions_.append({install, rollbackAction});
        endstoneActions_.append(button(toolbar, tr("Endstone Optimizer…"), "plugins", [this] {
            auto *active = manager_.active();
            if (!active || displayingMods()) return;
            if (active->busy()) {
                status_->setText(tr("Stop the server before installing or updating Optimizer."));
                return;
            }
            const auto server = active->definition();
            if (confirm(this, tr("Install or update Endstone Optimizer"),
                        tr("Use the verified Optimizer v1.0.0 package for %1?").arg(server.name),
                        tr("Optimizer provides monitoring, reports and tuning advice. Its configuration and reports stay in place.")))
                mutate([server] { return downloadOptimizer(server, true); });
        }));
    }
    toolbar->addStretch();
    layout->addLayout(toolbar);
    auto *selectors = new QHBoxLayout;
    auto *search = new QLineEdit;
    search->setPlaceholderText(packs ? tr("Search packs") : tr("Search plugins"));
    search->setAccessibleName(search->placeholderText());
    selectors->addWidget(search, 1);
    world_ = new QComboBox;
    world_->setAccessibleName(tr("World"));
    filter_ = new QComboBox;
    filter_->addItems({tr("Installed"), tr("Active in world")});
    kind_ = new QComboBox;
    kind_->addItems({tr("All types"), tr("Behavior"), tr("Resource")});
    compatibility_ = new QComboBox;
    compatibility_->addItems({tr("All checks"), tr("Checks Passed"), tr("Compatible with Warnings"), tr("Missing Dependency"),
                              tr("Potential Conflict"), tr("Incompatible"), tr("Unsupported"), tr("Unknown")});
    for (auto *control : {world_, filter_, kind_, compatibility_}) {
        selectors->addWidget(control);
        control->setVisible(packs);
        connect(control, &QComboBox::currentIndexChanged, this, &ContentPage::updateTable);
    }
    layout->addLayout(selectors);
    model_ = new QStandardItemModel(this);
    proxy_ = new QSortFilterProxyModel(this);
    proxy_->setSourceModel(model_);
    proxy_->setFilterKeyColumn(-1);
    proxy_->setFilterCaseSensitivity(Qt::CaseInsensitive);
    table_ = new QTableView;
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setSortingEnabled(true);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->verticalHeader()->hide();
    table_->setModel(proxy_);
    layout->addWidget(table_, 1);
    empty_ = label({});
    empty_->hide();
    layout->addWidget(empty_);
    detail_ = new QPlainTextEdit;
    detail_->setReadOnly(true);
    detail_->setMaximumHeight(155);
    detail_->setAccessibleName(tr("Package metadata and compatibility report"));
    layout->addWidget(detail_);
    auto *actions = new QHBoxLayout;
    button(actions, tr("Dependencies…"), "plugins", [this] { showDependencies(); });
    if (packs) {
        button(actions, tr("World pack order"), "worlds", [this] { worldEditor(); });
        button(actions, tr("Scan for conflicts"), "search", [this] { examineConflicts(); });
        button(actions, tr("Validate a world copy"), "start", [this] { validateRuntime(); });
        button(actions, tr("Performance"), "dashboard", [this] { if (openPerformance) openPerformance(); });
    } else {
        endstoneActions_.append(button(actions, tr("Update from file"), "refresh", [this] { chooseFile(false, true); }));
        endstoneActions_.append(button(actions, tr("Update from release"), "refresh", [this] { chooseRemote(true); }));
        endstoneActions_.append(button(actions, tr("Enable or disable"), "plugins", [this] { removeSelected(false); }));
        endstoneActions_.append(button(actions, tr("Edit config"), "configuration", [this] { if (editPluginConfig) editPluginConfig(); }));
        modFolder_ = button(actions, tr("Open mod folder"), "files", [this] {
            const auto *active = manager_.active();
            if (!displayingMods() || !active || selected() < 0) return;
            const QDir base(active->definition().directory);
            const auto path = plugins_.value(selected()).path;
            const auto relative = base.relativeFilePath(path);
            if (relative.startsWith("mods/") && content::pathWithoutLinks(base.path(), relative)
                && QFileInfo(path).isDir()) QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        });
        lipUpdate_ = button(actions, tr("Preview Lip updates…"), "refresh", [this] { showLipPlan(false); });
        lipRemove_ = button(actions, tr("Preview mod removal…"), "trash", [this] { showLipPlan(true); });
        for (auto *button : {modFolder_, lipUpdate_, lipRemove_}) button->hide();
    }
    auto *remove = button(actions, tr("Remove"), "trash", [this] { removeSelected(true); });
    if (!packs) endstoneActions_.append(remove);
    actions->addStretch();
    layout->addLayout(actions);
    connect(search, &QLineEdit::textChanged, proxy_, &QSortFilterProxyModel::setFilterFixedString);
    connect(table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { details(); });
    connect(&manager_, &ServerManager::activeChanged, this, [this] { if (isVisible()) refresh(); });
    connect(&manager_, &ServerManager::changed, this, [this] { if (isVisible()) refresh(); });
}

void ContentPage::setAppearance(const Theme &theme, bool animated)
{
    for (auto *button : buttons_) button->setAppearance(theme, animated);
}

void ContentPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void ContentPage::selectWorld(const QString &world)
{
    preferredWorld_ = world;
    if (const int index = world_->findText(world); index >= 0) {
        world_->setCurrentIndex(index);
        preferredWorld_.clear();
    }
}

bool ContentPage::displayingMods() const
{
    const auto *active = manager_.active();
    return !packs_ && active && !active->definition().leviLamina.isEmpty();
}

void ContentPage::setBusy(bool busy, const QString &status)
{
    busy_ = busy;
    status_->setText(status);
    for (auto *button : buttons_) button->setEnabled(!busy);
    if (!packs_) {
        const bool mods = displayingMods();
        heading_->setText(mods ? tr("Mods") : tr("Plugins"));
        for (auto *action : endstoneActions_) action->setVisible(!mods);
        for (auto *action : {modFolder_, lipUpdate_, lipRemove_}) action->setVisible(mods);
        modFolder_->setEnabled(mods && !busy && selected() >= 0);
        lipRemove_->setEnabled(mods && !busy && selected() >= 0 && !plugins_.value(selected()).packageId.isEmpty());
        setAcceptDrops(!mods);
    }
}

void ContentPage::refresh()
{
    if (busy_) { rescan_ = true; return; }
    const auto *active = manager_.active();
    if (!active) {
        addons_.clear(); plugins_.clear(); worlds_.clear(); updateTable();
        setBusy(false, tr("Select a managed server."));
        return;
    }
    const auto def = active->definition();
    const auto metadata = manager_.active()->companion().supports("plugins") ? manager_.active()->companion().plugins() : QJsonArray{};
    setBusy(true, tr("Scanning %1…").arg(def.name));
    run(this, [def, metadata, packs = packs_] {
        Inventory result;
        if (packs) {
            result.packs = content::installedPacks(def);
            result.worlds = content::listWorlds(def.directory);
        } else result.plugins = content::installedPlugins(def, metadata);
        return result;
    }, [this, def](const Inventory &result) {
        auto *current = manager_.active();
        const bool changed = !current || current->definition().id != def.id || rescan_;
        rescan_ = false;
        if (changed) { setBusy(false, {}); refresh(); return; }
        addons_ = result.packs;
        plugins_ = result.plugins;
        worlds_ = result.worlds;
        const auto selectedWorld = preferredWorld_.isEmpty() ? world_->currentText() : preferredWorld_;
        preferredWorld_.clear();
        const QSignalBlocker blocking(world_);
        world_->clear();
        world_->addItems(worlds_);
        const auto fallback = readServerProperties(def.directory).value("level-name");
        world_->setCurrentIndex(qMax(0, qMax(world_->findText(selectedWorld), selectedWorld.isEmpty() ? world_->findText(fallback) : -1)));
        updateTable();
        setBusy(false, displayingMods()
            ? tr("%1 · %2 mod manifests · Managed with Lip").arg(def.name).arg(plugins_.size())
            : tr("%1 · %2 packages · %3").arg(def.name).arg(packs_ ? addons_.size() : plugins_.size())
                .arg(current->running() ? tr("Stop the server to apply changes") : tr("Offline changes apply on the next launch")));
    });
}

void ContentPage::updateTable()
{
    const auto current = table_->currentIndex();
    const auto currentName = current.isValid() ? proxy_->data(proxy_->index(current.row(), 0)).toString() : QString{};
    model_->clear();
    model_->setHorizontalHeaderLabels(packs_ ? QStringList{tr("Name"), tr("Version"), tr("Type"), tr("Compatibility"), tr("Active")}
        : QStringList{tr("Name"), tr("Version"), tr("Type"), tr("Status"), tr("Compatibility")});
    const auto *server = manager_.active();
    const QString worldName = world_->currentText();
    const auto active = packs_ && server && !worldName.isEmpty() ? content::worldPacks(server->definition().directory, worldName) : content::WorldPacks{};
    const auto add = [&](const QStringList &fields, int index) {
        QList<QStandardItem *> items;
        for (const auto &value : fields) {
            auto *item = new QStandardItem(value);
            item->setData(index, RowRole);
            items.append(item);
        }
        model_->appendRow(items);
    };
    if (packs_) {
        for (int i = 0; i < addons_.size(); ++i) {
            const auto &pack = addons_[i];
            const bool used = (pack.world.isEmpty() || pack.world == worldName)
                && content::hasPack(pack.kind == content::PackKind::Behavior ? active.behavior : active.resources, pack);
            const auto type = packType(pack.kind);
            const auto status = content::packStatus(pack);
            if ((filter_->currentIndex() == 1 && !used) || (kind_->currentIndex() > 0 && kind_->currentText() != type)
                || (compatibility_->currentIndex() > 0 && compatibility_->currentText() != status)) continue;
            add({pack.name, pack.version, type, status, used ? tr("Yes") : tr("—")}, i);
        }
    } else {
        for (int i = 0; i < plugins_.size(); ++i) {
            const auto &item = plugins_[i];
            add({item.name, item.version, item.type, item.status, item.error.isEmpty() ? item.compatibility : tr("Incompatible")}, i);
        }
    }
    if (!currentName.isEmpty())
        for (int row = 0; row < proxy_->rowCount(); ++row)
            if (proxy_->index(row, 0).data().toString() == currentName) { table_->selectRow(row); break; }
    emptyArtwork(empty_, packs_ ? "addons" : "plugins", model_->rowCount() == 0);
    details();
}

int ContentPage::selected() const
{
    const auto index = table_->currentIndex();
    return index.isValid() ? index.data(RowRole).toInt() : -1;
}

void ContentPage::details()
{
    const auto row = selected();
    if (modFolder_) {
        modFolder_->setEnabled(displayingMods() && !busy_ && row >= 0);
        lipRemove_->setEnabled(modFolder_->isEnabled() && !plugins_.value(row).packageId.isEmpty());
    }
    if (packs_ && row >= 0 && row < addons_.size()) detail_->setPlainText(packDetails(addons_[row]));
    else if (!packs_ && row >= 0 && row < plugins_.size()) detail_->setPlainText(pluginDetails(plugins_[row]));
    else detail_->clear();
}

void ContentPage::chooseFile(bool directory, bool update)
{
    if (busy_ || !manager_.active()) return;
    const auto row = selected();
    if (update && (row < 0 || plugins_.value(row).path.isEmpty())) { status_->setText(tr("Select an installed package to update.")); return; }
    const auto path = directory ? QFileDialog::getExistingDirectory(this, tr("Select an unpacked Bedrock pack"))
        : QFileDialog::getOpenFileName(this, packs_ ? tr("Select a Bedrock bundle") : tr("Select an Endstone plugin"), {},
            packs_ ? tr("Bedrock packages (*.mcaddon *.mcpack *.zip)") : tr("Endstone packages (*.dll *.whl *.so)"));
    if (!path.isEmpty()) openPackage(path, update ? plugins_.value(row).path : QString{});
}

void ContentPage::openPackage(const QString &file, const QString &replace, const QString &source,
                              const QByteArray &expected, std::shared_ptr<QTemporaryDir> temporary)
{
    auto *server = manager_.active();
    if (!server || busy_) return;
    const auto def = server->definition();
    setBusy(true, tr("Inspecting package…"));
    if (packs_) {
        run(this, [def, file] { return content::inspectPacks(file, def); }, [this, def](const content::PackImport &bundle) {
            setBusy(false, bundle.error);
            if (!bundle.error.isEmpty() || !manager_.active() || manager_.active()->definition().id != def.id) return;
            QStringList reports{tr("Destination server %1").arg(def.name), bundle.source};
            if (!bundle.digest.isEmpty()) reports.append("SHA-256 " + QString::fromLatin1(bundle.digest));
            for (const auto &pack : bundle.packs) reports.append(packDetails(pack));
            reports.append(tr("Bedrock may execute pack scripts when the selected world starts."));
            if (readOnlyReport(this, tr("Review add-on import"), reports.join("\n\n"), tr("Choose destination")).isEmpty()) return;
            QString targetWorld;
            if (!worlds_.isEmpty()) {
                bool accepted = false;
                const auto installOnly = tr("Install only");
                auto choices = worlds_;
                choices.prepend(installOnly);
                const auto choice = QInputDialog::getItem(this, tr("Install add-on"),
                    tr("Select a world to activate packs and dependencies, or install only."), choices, 0, false, &accepted);
                if (!accepted) return;
                if (choice != installOnly) targetWorld = choice;
            }
            if (!confirm(this, tr("Install add-on"), tr("Install %1 pack(s) on %2?").arg(bundle.packs.size()).arg(def.name),
                targetWorld.isEmpty() ? tr("Activate the installed packs later in World pack order.")
                    : tr("The installer will back up %1 before updating its active packs.").arg(targetWorld))) return;
            mutate([def, bundle, targetWorld] { return content::installPacks(def, bundle, targetWorld); });
        });
    } else {
        run(this, [file, def] { return content::inspectPlugin(file, def); },
            [this, def, replace, source, expected, temporary](const content::PluginInfo &package) {
                setBusy(false, package.error);
                if (!package.error.isEmpty() || !manager_.active() || manager_.active()->definition().id != def.id) {
                    if (!package.error.isEmpty()) detail_->setPlainText(pluginDetails(package));
                    return;
                }
                if (!expected.isEmpty() && package.hash != expected) {
                    status_->setText(tr("Published checksum does not match the downloaded asset."));
                    return;
                }
                if (package.protectedPlugin) { status_->setText(tr("Use Servers → More → Manage companion.")); return; }
                const auto origin = source.isEmpty() ? QStringLiteral("Local package: ") + package.path : source;
                const auto parent = replace.isEmpty() ? QDir(def.directory).filePath("plugins") : QFileInfo(replace).absolutePath();
                const auto destination = QDir(parent).filePath(QFileInfo(package.path).fileName());
                const auto message = pluginDetails(package) + '\n' + origin
                    + tr("\nDestination: %1\nThe plugin runs with the server’s permissions. Wheel dependencies can be installed by Endstone’s loader on startup.")
                        .arg(destination);
                if (readOnlyReport(this, tr("Review executable plugin installation"), message, tr("Approve and install")).isEmpty()) return;
                mutate([def, package, replace, origin, temporary] { return content::installPlugin(def, package, replace, origin); });
            });
    }
}

void ContentPage::chooseRemote(bool update)
{
    if (busy_ || !manager_.active()) return;
    const auto row = selected();
    const auto replace = update && row >= 0 ? plugins_.value(row).path : QString{};
    if (update && replace.isEmpty()) { status_->setText(tr("Select an installed package to update.")); return; }
    bool accepted = false;
    const QUrl url(QInputDialog::getText(this, tr("Find a plugin package"), tr("Public GitHub repository or direct HTTPS package URL"),
                                       QLineEdit::Normal, {}, &accepted).trimmed());
    if (!accepted) return;
    const auto serverId = manager_.active()->definition().id;
    const auto pick = [this, serverId, replace](QUrl download, QByteArray expected, QString source) {
        if (!manager_.active() || manager_.active()->definition().id != serverId) return;
        const auto filename = download.fileName(QUrl::FullyDecoded);
        if (!content::safeRelativePath(filename) || filename.contains('/')) {
            status_->setText(tr("Unsafe or missing download filename."));
            return;
        }
        const auto directory = std::make_shared<QTemporaryDir>();
        if (!directory->isValid()) {
            status_->setText(tr("Could not stage the plugin download."));
            return;
        }
        const auto target = directory->filePath(filename);
        setBusy(true, tr("Queued %1 for download…").arg(filename));
        const auto error = queuePluginDownload(window(), download, expected.toLower(), target, this,
            [this, directory, target, expected, source, serverId, replace](const QString &result) {
                setBusy(false, result);
                if (result.isEmpty() && manager_.active() && manager_.active()->definition().id == serverId)
                    openPackage(target, replace, source, expected.toLower(), directory);
            });
        if (!error.isEmpty()) setBusy(false, error);
    };
    static const QRegularExpression repository("^/([A-Za-z0-9_.-]+)/([A-Za-z0-9_.-]+)/?$");
    const auto path = repository.match(url.path());
    if (url.scheme() == "https" && url.host() == "github.com" && url.userInfo().isEmpty() && path.hasMatch()) {
        setBusy(true, tr("Checking public GitHub releases…"));
        const QUrl api("https://api.github.com/repos/" + path.captured(1) + '/' + path.captured(2) + "/releases?per_page=20");
        run(this, [api] { return downloadHttps(api, 4 * 1024 * 1024); }, [this, pick](const NetResult &response) {
            setBusy(false, response.error);
            if (!response.error.isEmpty()) return;
            QStringList choices;
            QList<QJsonObject> assets;
            for (const auto &value : QJsonDocument::fromJson(response.bytes).array()) {
                const auto release = value.toObject();
                for (const auto &asset : release.value("assets").toArray()) {
                    auto item = asset.toObject();
                    const auto name = item.value("name").toString();
                    if (!name.endsWith(".dll", Qt::CaseInsensitive) && !name.endsWith(".whl", Qt::CaseInsensitive)
                        && !name.endsWith(".so", Qt::CaseInsensitive)) continue;
                    choices.append(release.value("tag_name").toString() + " · " + name);
                    item.insert("releaseNotes", release.value("body").toString().left(5000));
                    assets.append(std::move(item));
                }
            }
            if (choices.isEmpty()) { status_->setText(tr("No supported plugin assets in recent public releases.")); return; }
            bool accepted = false;
            const auto choice = QInputDialog::getItem(this, tr("Public release assets"), tr("Version and file"), choices, 0, false, &accepted);
            if (!accepted) return;
            const auto asset = assets.value(choices.indexOf(choice));
            if (readOnlyReport(this, tr("Release notes"), asset.value("releaseNotes").toString(), tr("Download for inspection")).isEmpty()) return;
            const QUrl download(asset.value("browser_download_url").toString());
            if (download.scheme() != "https" || download.host() != "github.com" || !download.userInfo().isEmpty()) {
                status_->setText(tr("The release did not provide a public GitHub asset URL."));
                return;
            }
            const auto hash = asset.value("digest").toString();
            pick(download, hash.startsWith("sha256:") ? hash.sliced(7).toLatin1() : QByteArray{},
                download.toDisplayString(QUrl::RemoveQuery | QUrl::RemoveFragment));
        });
    } else {
        pick(url, {}, url.toDisplayString(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment));
    }
}

void ContentPage::mutate(std::function<QString()> work)
{
    if (busy_) return;
    if (!manager_.active() || manager_.active()->busy()) { status_->setText(tr("Stop the server before applying changes.")); return; }
    setBusy(true, tr("Applying offline changes…"));
    run(this, std::move(work), [this](const QString &error) {
        setBusy(false, error.isEmpty() ? tr("Changes committed. Restart required.") : error);
        SoundManager::feedback(this, error.isEmpty() ? "content/install" : "notifications/error");
        if (!error.isEmpty()) { detail_->setPlainText(error); return; }
        refresh();
    });
}

void ContentPage::showLipPlan(bool removal)
{
    const auto *active = manager_.active();
    if (!active || busy_ || !displayingMods()) return;
    const auto package = removal ? plugins_.value(selected()).packageId : QString{};
    if (removal && package.isEmpty()) return;
    const auto directory = active->definition().directory;
    const auto cache = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("runtimes");
    setBusy(true, tr("Resolving the Lip change plan…"));
    run(this, [cache, directory, package] { return previewLeviLaminaChanges(cache, directory, package); },
        [this, removal](const NetResult &result) {
            const auto title = removal ? tr("Lip removal plan") : tr("Lip update plan");
            const auto report = result.error.isEmpty() ? QString::fromUtf8(result.bytes) : result.error;
            setBusy(false, result.error);
            readOnlyReport(this, title, report, {});
            refresh();
        });
}

void ContentPage::removeSelected(bool remove)
{
    const auto row = selected();
    if (row < 0 || !manager_.active()) return;
    const auto server = manager_.active()->definition();
    if (packs_) {
        const auto pack = addons_.value(row);
        if (confirm(this, tr("Remove Bedrock pack"), tr("Remove %1 from %2?").arg(pack.name, server.name),
            tr("A world or dependent pack referencing this version blocks removal. The package remains recoverable through Rollback.")))
            mutate([server, pack] { return content::removePack(server, pack); });
    } else {
        const auto plugin = plugins_.value(row);
        if (plugin.protectedPlugin) { status_->setText(tr("Use the separate companion workflow.")); return; }
        const auto title = remove ? tr("Remove plugin") : plugin.disabled ? tr("Enable plugin") : tr("Disable plugin");
        QStringList dependents;
        if (remove || !plugin.disabled) {
            const auto identity = content::pluginIdentity(plugin.name);
            for (const auto &other : plugins_) {
                if (other.path == plugin.path || other.disabled) continue;
                for (const auto &dependency : content::pluginDependencies(other)) {
                    if (!dependency.optional && content::pluginIdentity(dependency.name) == identity) {
                        dependents.append(other.name);
                        break;
                    }
                }
            }
        }
        auto impact = tr("Plugin configuration and data stay in place.");
        if (!dependents.isEmpty())
            impact += '\n' + tr("These installed plugins declare this dependency and may fail to load: %1.").arg(dependents.join(", "));
        if (confirm(this, title, tr("%1 on %2?").arg(plugin.name, server.name), impact))
            mutate([server, plugin, remove] { return content::changePlugin(server, plugin, remove); });
    }
}

void ContentPage::worldEditor()
{
    auto *active = manager_.active();
    const auto name = world_->currentText();
    if (!active || name.isEmpty()) { status_->setText(tr("Select an existing world.")); return; }
    const auto server = active->definition();
    auto pending = content::worldPacks(server.directory, name);
    if (!pending.error.isEmpty()) { status_->setText(pending.error); return; }
    const auto inventory = addons_;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Pending pack order · %1").arg(name));
    dialog.resize(650, 390);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(label(tr("Drag to reorder. Review dependencies before applying changes."), "caption"));
    auto *columns = new QHBoxLayout;
    auto *behavior = new QListWidget;
    auto *resources = new QListWidget;
    for (auto *list : {behavior, resources}) {
        list->setDragDropMode(QAbstractItemView::InternalMove);
        auto *column = new QVBoxLayout;
        column->addWidget(label(list == behavior ? tr("Behavior packs") : tr("Resource packs")));
        column->addWidget(list);
        auto *remove = new ActionButton(tr("Deactivate selected"));
        column->addWidget(remove);
        connect(remove, &QPushButton::clicked, &dialog, [list] { delete list->takeItem(list->currentRow()); });
        columns->addLayout(column, 1);
    }
    layout->addLayout(columns, 1);
    const auto fill = [&] {
        behavior->clear();
        resources->clear();
        for (const auto &value : pending.behavior) packReference(*behavior, value, inventory);
        for (const auto &value : pending.resources) packReference(*resources, value, inventory);
    };
    const auto remember = [&] {
        pending.behavior = {};
        pending.resources = {};
        for (int i = 0; i < behavior->count(); ++i)
            pending.behavior.append(behavior->item(i)->data(Qt::UserRole).value<QJsonValue>());
        for (int i = 0; i < resources->count(); ++i)
            pending.resources.append(resources->item(i)->data(Qt::UserRole).value<QJsonValue>());
    };
    fill();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto *activate = buttons->addButton(tr("Activate installed pack"), QDialogButtonBox::ActionRole);
    auto *restore = buttons->addButton(tr("Restore original"), QDialogButtonBox::ResetRole);
    layout->addWidget(buttons);
    const auto original = pending;
    connect(restore, &QPushButton::clicked, &dialog, [&] { pending = original; fill(); });
    connect(activate, &QPushButton::clicked, &dialog, [&] {
        QStringList names;
        QList<content::Pack> choices;
        for (const auto &pack : inventory)
            if ((pack.world.isEmpty() || pack.world == name) && content::packUsable(pack)) {
                names.append(tr("%1 %2 · %3").arg(pack.name, pack.version, pack.uuid));
                choices.append(pack);
            }
        if (choices.isEmpty()) return;
        bool accepted = false;
        const auto choice = QInputDialog::getItem(&dialog, tr("Activate installed pack"), tr("Pack and required dependencies"),
                                               names, 0, false, &accepted);
        if (!accepted) return;
        remember();
        const auto error = content::activatePack(pending, choices.value(names.indexOf(choice)), choices, true);
        if (error.isEmpty()) fill();
        else QMessageBox::warning(&dialog, tr("Activation blocked"), error);
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    remember();
    if (confirm(this, tr("Apply world pack changes"), tr("Apply changes to %1?").arg(name),
        tr("A consistent offline world backup is required. Removing behaviors can affect existing blocks, items, and entities.")))
        mutate([server, name, pending] { return content::writeWorldPacks(server, name, pending); });
}

void ContentPage::showDependencies()
{
    const auto row = selected();
    if (row < 0 || busy_) {
        status_->setText(tr("Select an installed package."));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Dependencies"));
    dialog.resize(810, 460);
    auto *layout = new QVBoxLayout(&dialog);
    auto *tree = new QTreeWidget;
    tree->setAccessibleName(tr("Installed package dependencies"));
    tree->setHeaderLabels({tr("Package or dependency"), tr("Version or constraint"), tr("Status")});
    tree->header()->setSectionResizeMode(QHeaderView::Stretch);
    tree->setUniformRowHeights(true);
    layout->addWidget(tree, 1);
    const auto group = [tree](const QString &name, const QString &version = {}, const QString &state = {}) {
        return new QTreeWidgetItem(tree, {name, version, state});
    };
    const auto packageName = packs_ ? addons_.at(row).name : plugins_.at(row).name;
    auto *title = label({}, "heading");
    title->setTextFormat(Qt::PlainText);
    title->setText(packageName);
    layout->insertWidget(0, title);
    auto *requirements = group(tr("Required dependencies"));
    auto *optional = group(tr("Optional dependencies"));
    auto *dependents = group(tr("Removal impact"));
    auto *issues = group(tr("Compatibility and conflicts"));

    if (packs_) {
        const auto &pack = addons_.at(row);
        QMultiHash<QString, int> providers;
        QHash<QString, int> consumers;
        for (qsizetype index = 0; index < addons_.size(); ++index) {
            const auto &candidate = addons_.at(index);
            if (!candidate.uuid.isEmpty()) providers.insert(candidate.uuid, static_cast<int>(index));
            QSet<QString> seen;
            for (const auto &dependency : candidate.dependencies) {
                const auto key = dependency.uuid + '/' + dependency.version;
                if (dependency.uuid.isEmpty() || seen.contains(key)) continue;
                seen.insert(key);
                ++consumers[key];
                if (index != row && key == pack.key())
                    new QTreeWidgetItem(dependents, {candidate.name, candidate.version, tr("Requires this version")});
            }
        }
        for (const auto &dependency : pack.dependencies) {
            const auto identity = dependency.uuid.isEmpty() ? dependency.module : dependency.uuid;
            auto *edge = new QTreeWidgetItem(requirements, {identity, dependency.version});
            if (dependency.uuid.isEmpty()) {
                edge->setText(2, tr("Script API availability requires runtime verification"));
                continue;
            }
            int matches = 0;
            for (int provider : providers.values(dependency.uuid)) {
                const auto &candidate = addons_.at(provider);
                const bool exact = candidate.version == dependency.version && content::packUsable(candidate);
                matches += exact;
                new QTreeWidgetItem(edge, {candidate.name, candidate.version,
                    exact ? tr("Matching installed version") : tr("Different version or unavailable")});
            }
            const auto uses = consumers.value(dependency.uuid + '/' + dependency.version);
            edge->setText(2, matches == 0 ? tr("Required version missing")
                : matches > 1 ? tr("Multiple copies of required version") : tr("Required by %1 installed packages").arg(uses));
        }
        for (const auto &issue : pack.issues)
            new QTreeWidgetItem(issues, {issue.field, {}, issue.message});
    } else {
        const auto &plugin = plugins_.at(row);
        const bool mods = displayingMods();
        const auto identity = [mods](const QString &name) { return mods ? name : content::pluginIdentity(name); };
        QMultiHash<QString, int> providers;
        QHash<QString, int> consumers;
        for (qsizetype index = 0; index < plugins_.size(); ++index) {
            const auto &candidate = plugins_.at(index);
            providers.insert(identity(candidate.name), static_cast<int>(index));
            QSet<QString> seen;
            for (const auto &dependency : content::pluginDependencies(candidate)) {
                const auto key = identity(dependency.name);
                if (dependency.optional || key.isEmpty() || seen.contains(key)) continue;
                seen.insert(key);
                ++consumers[key];
                if (index != row && key == identity(plugin.name))
                    new QTreeWidgetItem(dependents, {candidate.name, candidate.version,
                        candidate.disabled ? tr("Disabled package declares this dependency") : tr("Installed package requires this dependency")});
            }
        }
        for (const auto &dependency : content::pluginDependencies(plugin)) {
            const auto key = identity(dependency.name);
            auto *edge = new QTreeWidgetItem(dependency.optional ? optional : requirements,
                {dependency.name, dependency.constraint});
            int available = 0;
            for (int provider : providers.values(key)) {
                const auto &candidate = plugins_.at(provider);
                if (!candidate.disabled && candidate.error.isEmpty()) ++available;
                new QTreeWidgetItem(edge, {candidate.name, candidate.version,
                    candidate.disabled ? tr("Disabled") : candidate.error.isEmpty() ? tr("Present") : tr("Invalid package")});
            }
            if (available == 0)
                edge->setText(2, dependency.optional ? tr("Optional package unavailable") : tr("Required package unavailable"));
            else if (available > 1)
                edge->setText(2, tr("Multiple installed providers"));
            else if (!dependency.constraint.isEmpty())
                edge->setText(2, tr("Present · version constraint requires loader validation"));
            else
                edge->setText(2, tr("Required by %1 installed packages").arg(consumers.value(key)));
        }
        for (const auto &dependency : plugin.packages)
            new QTreeWidgetItem(requirements, {dependency, {}, tr("Python package · resolved by Endstone")});
        if (!plugin.error.isEmpty()) new QTreeWidgetItem(issues, {plugin.name, plugin.version, plugin.error});
        for (const auto &warning : plugin.warnings)
            new QTreeWidgetItem(issues, {plugin.name, plugin.version, warning});
    }
    for (auto *node : {requirements, optional, dependents, issues}) {
        if (!node->childCount()) new QTreeWidgetItem(node, {tr("None recorded")});
        node->setExpanded(true);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

void ContentPage::examineConflicts()
{
    if (busy_) return;
    setBusy(true, tr("Scanning pack content identifiers…"));
    run(this, [packs = addons_] { return content::contentConflicts(packs); }, [this](const QStringList &issues) {
        setBusy(false, tr("%1 potential overlaps").arg(issues.size()));
        readOnlyReport(this, tr("Potential content conflicts"),
            issues.isEmpty() ? tr("No overlaps detected by the supported checks.") : issues.join('\n'), {});
    });
}

void ContentPage::rollback()
{
    if (!manager_.active()) return;
    const auto root = manager_.active()->definition().directory;
    const auto history = content::Transaction::history(root);
    QString description;
    for (const auto &entry : history) {
        if (entry.toObject().value("state") != "committed") continue;
        description = entry.toObject().value("description").toString();
        break;
    }
    if (description.isEmpty()) { status_->setText(tr("No committed content transaction.")); return; }
    if (confirm(this, tr("Rollback content change"), description, tr("The rollback restores affected files and references. World backups are retained separately.")))
        mutate([root] { return content::Transaction::rollbackLatest(root); });
}

void ContentPage::validateRuntime()
{
    auto *selectedServer = manager_.active();
    const auto world = world_->currentText();
    if (!selectedServer || world.isEmpty() || selectedServer->busy() || busy_) {
        status_->setText(tr("Select a world and stop its server before copying it for validation."));
        return;
    }
    auto definition = selectedServer->definition();
    const auto root = definition.directory;
    if (!confirm(this, tr("Run isolated world validation"),
        tr("Start a temporary copy of %1 using the selected Endstone executable?").arg(world),
        tr("The copy runs Bedrock add-on scripts with your account’s permissions. A world copy is a data isolation measure. Review the packs and launcher first.")))
        return;
    for (const auto &argument : definition.arguments) {
        if (argument == "--server-folder" || argument.startsWith("--server-folder=")) {
            if (argument == "--server-folder") continue;
            if (argument == "--server-folder=.") continue;
            status_->setText(tr("Validation requires a launcher that uses its temporary working directory."));
            return;
        }
    }
    for (int index = 0; index < definition.arguments.size(); ++index)
        if (definition.arguments[index] == "--server-folder" && definition.arguments.value(index + 1) != ".") {
            status_->setText(tr("Validation requires --server-folder ."));
            return;
        }
    if (QFileInfo(definition.executable).fileName().startsWith("bedrock_server")) {
        status_->setText(tr("Choose an Endstone launcher that provisions Bedrock in the working directory."));
        return;
    }
    setBusy(true, tr("Preparing an offline world copy…"));
    run(this, [definition, world] {
        auto temporary = std::make_shared<QTemporaryDir>();
        const auto root = definition.directory;
        QString error;
        QLockFile lock(QDir(root).filePath(".endstone-manager.lock"));
        lock.setStaleLockTime(0);
        if (!temporary->isValid() || !content::pathWithoutLinks(root, ".endstone-manager.lock")
            || !lock.tryLock() || ServerManager::directoryInUse(root))
            return std::pair{temporary, QStringLiteral("Could not lock the source world for a consistent copy.")};
        if (!QDir().mkpath(temporary->filePath("worlds")) ||
            !content::copyTree(QDir(root).filePath("worlds/" + world), temporary->filePath("worlds/" + world), error))
            return std::pair{temporary, error.isEmpty() ? QStringLiteral("Could not copy the selected world.") : error};
        for (const auto &folder : {QStringLiteral("behavior_packs"), QStringLiteral("resource_packs")}) {
            const auto from = QDir(root).filePath(folder);
            if (QFileInfo(from).isDir() && !content::copyTree(from, temporary->filePath(folder), error))
                return std::pair{temporary, error};
        }
        return std::pair{temporary, QString{}};
    }, [this, definition, root, world](const auto &result) mutable {
        if (!result.second.isEmpty()) { setBusy(false, result.second); return; }
        const auto &temporary = result.first;
        int port4 = 0, port6 = 0;
        QUdpSocket first, second;
        QTcpServer tcp;
        for (int attempt = 0; attempt < 10 && !port4; ++attempt) {
            if (first.bind(QHostAddress::LocalHost, quint16(0), QUdpSocket::DontShareAddress)
                && tcp.listen(QHostAddress::LocalHost, first.localPort()))
                port4 = first.localPort();
            else { first.close(); tcp.close(); }
        }
        if (second.bind(QHostAddress::AnyIPv6, quint16(0), QUdpSocket::DontShareAddress)) port6 = second.localPort();
        if (!port4 || !port6 || port4 == port6) { setBusy(false, tr("Could not reserve isolated test ports.")); return; }
        definition.directory = temporary->path();
        definition.workingDirectory = definition.directory;
        definition.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        definition.autoRestart = false;
        definition.port = port4;
        definition.ipv6Port = port6;
        definition.environment.clear();
        auto props = readServerProperties(root);
        props.insert("level-name", world);
        props.insert("server-port", QString::number(port4));
        props.insert("server-portv6", QString::number(port6));
        props.insert("server-ip", "127.0.0.1");
        props.insert("enable-lan-visibility", "false");
        props.insert("online-mode", "true");
        props.insert("allow-list", "true");
        props.insert("content-log-console-output-enabled", "true");
        if (const auto error = writeServerProperties(definition.directory, props); !error.isEmpty()) { setBusy(false, error); return; }
        QDialog report(this);
        report.setWindowTitle(tr("Bedrock runtime validation"));
        report.resize(730, 480);
        auto *layout = new QVBoxLayout(&report);
        auto *output = new QPlainTextEdit;
        output->setReadOnly(true);
        output->setMaximumBlockCount(800);
        layout->addWidget(output);
        auto *stop = new ActionButton(tr("Stop validation"));
        layout->addWidget(stop);
        // The dialog owns the instance and the temporary directory outlives the process.
        ServerProcess validation(definition);
        QTimer observe;
        observe.setSingleShot(true);
        quint64 lastLog = 0;
        bool ready = false;
        connect(&validation, &ServerProcess::logsChanged, &report, [&] {
            for (const auto &log : validation.logs()) {
                if (log->sequence <= lastLog) continue;
                lastLog = log->sequence;
                output->appendPlainText(log->message);
            }
        });
        connect(&validation, &ServerProcess::stateChanged, &report, [&] {
            if (validation.state() == ServerProcess::State::Online && !ready) {
                ready = true;
                output->appendPlainText(tr("Bedrock reported readiness. Observing content messages for 15 seconds."));
                observe.start(15000);
            }
            if (validation.state() == ServerProcess::State::Offline || validation.state() == ServerProcess::State::Crashed
                || (validation.state() == ServerProcess::State::Error && !validation.running())) {
                output->appendPlainText(tr("Validation process ended. Review the content messages above."));
                stop->setText(tr("Close report"));
            }
        });
        connect(&validation, &ServerProcess::decisionRequired, &report, [&] {
            validation.answerPrompt(QMessageBox::question(&report, tr("Download Bedrock"),
                tr("Allow Endstone to download Bedrock for this temporary copy?")) == QMessageBox::Yes);
        });
        connect(&observe, &QTimer::timeout, &validation, &ServerProcess::stop);
        connect(stop, &QPushButton::clicked, &report, [&] {
            if (!validation.running()) report.accept();
            else validation.stop();
        });
        QTimer::singleShot(0, &validation, [&] {
            first.close();
            second.close();
            tcp.close();
            validation.start();
        });
        report.exec();
        setBusy(false, ready ? tr("The staged Bedrock process reached readiness. See its runtime log for content warnings.")
                             : tr("The validation did not reach Bedrock readiness."));
    });
}

void ContentPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (!displayingMods() && event->mimeData()->hasUrls() && event->mimeData()->urls().size() == 1
        && event->mimeData()->urls().front().isLocalFile())
        event->acceptProposedAction();
}

void ContentPage::dropEvent(QDropEvent *event)
{
    const auto items = event->mimeData()->urls();
    if (!displayingMods() && items.size() == 1 && items.front().isLocalFile()) {
        event->acceptProposedAction();
        openPackage(items.front().toLocalFile());
    }
}
