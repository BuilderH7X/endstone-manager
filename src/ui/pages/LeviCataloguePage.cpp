#include "ui/pages/LeviCataloguePage.hpp"
#include "content/Plugins.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"

#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

LeviCataloguePage::LeviCataloguePage(ServerManager &manager) : manager_(manager)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(26, 20, 26, 20);
    layout->addWidget(label(tr("LeviMC Catalogue"), "heading"));
    auto *toolbar = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setPlaceholderText(tr("Search server mods"));
    search_->setAccessibleName(search_->placeholderText());
    category_ = new QComboBox;
    category_->setAccessibleName(tr("Mod category"));
    refresh_ = new ActionButton(tr("Refresh"), "restart");
    clear_ = new ActionButton(tr("Clear offline catalogue"));
    toolbar->addWidget(search_, 1);
    toolbar->addWidget(category_);
    toolbar->addWidget(refresh_);
    toolbar->addWidget(clear_);
    layout->addLayout(toolbar);
    status_ = label({}, "caption");
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);
    layout->addWidget(status_);
    auto *content = new QHBoxLayout;
    list_ = new QListWidget;
    list_->setAccessibleName(tr("Available server mods"));
    detail_ = new QPlainTextEdit;
    detail_->setReadOnly(true);
    content->addWidget(list_, 2);
    auto *preview = new QVBoxLayout;
    thumbnailPreview_ = new QLabel;
    thumbnailPreview_->setAccessibleName(tr("Selected project thumbnail"));
    thumbnailPreview_->hide();
    preview->addWidget(thumbnailPreview_, 0, Qt::AlignLeft);
    preview->addWidget(detail_, 1);
    content->addLayout(preview, 3);
    layout->addLayout(content, 1);
    auto *actions = new QHBoxLayout;
    open_ = new ActionButton(tr("Open provider page"), "files");
    versions_ = new ActionButton(tr("Check release candidates"));
    actions->addWidget(open_);
    actions->addWidget(versions_);
    thumbnail_ = new ActionButton(tr("Show thumbnail"));
    actions->addWidget(thumbnail_);
    actions->addStretch();
    layout->addLayout(actions);

    connect(search_, &QLineEdit::textChanged, this, &LeviCataloguePage::filter);
    connect(category_, &QComboBox::currentIndexChanged, this, &LeviCataloguePage::filter);
    connect(list_, &QListWidget::currentItemChanged, this, &LeviCataloguePage::select);
    connect(refresh_, &QPushButton::clicked, this, &LeviCataloguePage::refresh);
    connect(versions_, &QPushButton::clicked, this, &LeviCataloguePage::releases);
    connect(thumbnail_, &QPushButton::clicked, this, &LeviCataloguePage::showThumbnail);
    connect(open_, &QPushButton::clicked, this, [this] {
        const auto index = selectedIndex();
        if (index >= 0) QDesktopServices::openUrl(catalogue_.entries[index].page);
    });
    connect(clear_, &QPushButton::clicked, this, [this] {
        const auto path = cachePath();
        if (path.isEmpty() || (QFile::exists(path) && !QFile::remove(path)) || !clearLeviThumbnailCache(thumbnailCachePath())) {
            status_->setText(tr("Could not clear the offline catalogue."));
            return;
        }
        shownThumbnail_.clear();
        thumbnailPreview_->clear();
        thumbnailPreview_->hide();
        if (catalogue_.offline) { catalogue_ = {}; filter(); }
        status_->setText(tr("Offline catalogue cleared."));
    });
    connect(&manager_, &ServerManager::activeChanged, this, &LeviCataloguePage::updateInstalled);
    updateInstalled();
    refresh();
}

QString LeviCataloguePage::cachePath() const
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return root.isEmpty() ? QString{} : QDir(root).filePath("levimc-catalogue.json");
}

QString LeviCataloguePage::thumbnailCachePath() const
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return root.isEmpty() ? QString{} : QDir(root).filePath("levimc-thumbnails");
}

void LeviCataloguePage::refresh()
{
    if (networkWork_) return;
    ++networkWork_;
    refresh_->setEnabled(false);
    clear_->setEnabled(false);
    versions_->setEnabled(false);
    status_->setText(tr("Loading LeviMC catalogue…"));
    auto *work = new QFutureWatcher<LeviCatalogueResult>(this);
    connect(work, &QFutureWatcher<LeviCatalogueResult>::finished, this, [this, work] {
        const auto result = work->result();
        work->deleteLater();
        --networkWork_;
        refresh_->setEnabled(true);
        clear_->setEnabled(true);
        if (!result.error.isEmpty()) {
            status_->setText(tr("Refresh failed. %1").arg(result.error));
            select();
            return;
        }
        catalogue_ = result;
        QStringList tags;
        for (const auto &item : catalogue_.entries) tags.append(item.tags);
        tags.removeDuplicates();
        tags.sort(Qt::CaseInsensitive);
        const QSignalBlocker updates(category_);
        category_->clear();
        category_->addItem(tr("All categories"));
        category_->addItems(tags);
        status_->setText(result.offline
            ? tr("Offline catalogue from %1").arg(result.fetched.toLocalTime().toString("yyyy-MM-dd HH:mm"))
            : tr("%1 Windows x64 server mods · LeviMC").arg(result.entries.size()));
        filter();
    });
    work->setFuture(QtConcurrent::run([path = cachePath()] { return loadLeviCatalogue(path); }));
}

void LeviCataloguePage::updateInstalled()
{
    installed_.clear();
    filter();
    const auto *active = manager_.active();
    if (!active || active->definition().leviLamina.isEmpty()) return;
    const auto server = active->definition();
    ++pendingInventory_;
    auto *work = new QFutureWatcher<QList<content::PluginInfo>>(this);
    connect(work, &QFutureWatcher<QList<content::PluginInfo>>::finished, this, [this, work, server] {
        const auto mods = work->result();
        work->deleteLater();
        --pendingInventory_;
        const auto *active = manager_.active();
        if (!active || active->definition().id != server.id) return;
        installed_.clear();
        for (const auto &mod : mods)
            if (!mod.packageId.isEmpty() && mod.error.isEmpty())
                installed_.insert(mod.packageId.section('#', 0, 0).toCaseFolded(), mod.version);
        filter();
    });
    work->setFuture(QtConcurrent::run([server] { return content::installedPlugins(server, {}); }));
}

int LeviCataloguePage::selectedIndex() const
{
    const auto *item = list_->currentItem();
    return item ? item->data(Qt::UserRole).toInt() : -1;
}

void LeviCataloguePage::filter()
{
    const auto prior = selectedIndex();
    const auto query = search_->text().simplified().split(' ', Qt::SkipEmptyParts);
    const auto category = category_->currentIndex() > 0 ? category_->currentText() : QString{};
    const QSignalBlocker update(list_);
    list_->clear();
    for (int i = 0; i < catalogue_.entries.size(); ++i) {
        const auto &entry = catalogue_.entries[i];
        const auto haystack = entry.name + ' ' + entry.owner + ' ' + entry.description + ' ' + entry.tags.join(' ');
        if ((!category.isEmpty() && !entry.tags.contains(category))
            || std::any_of(query.cbegin(), query.cend(), [&](const auto &part) { return !haystack.contains(part, Qt::CaseInsensitive); }))
            continue;
        const auto installed = installed_.value(entry.id.toCaseFolded());
        auto *row = new QListWidgetItem(installed.isEmpty() ? entry.name : tr("%1 · installed %2").arg(entry.name, installed), list_);
        row->setData(Qt::UserRole, i);
        if (i == prior) list_->setCurrentItem(row);
    }
    if (list_->currentRow() < 0 && list_->count()) list_->setCurrentRow(0);
    select();
}

void LeviCataloguePage::select()
{
    const auto index = selectedIndex();
    open_->setEnabled(index >= 0);
    versions_->setEnabled(index >= 0 && networkWork_ == 0);
    const auto chosen = index >= 0 ? catalogue_.entries[index].thumbnail : QUrl{};
    thumbnail_->setEnabled(!chosen.isEmpty() && networkWork_ == 0);
    if (chosen.isEmpty() || shownThumbnail_ != chosen) {
        shownThumbnail_.clear();
        thumbnailPreview_->clear();
        thumbnailPreview_->hide();
    }
    if (index < 0) { detail_->clear(); return; }
    const auto &entry = catalogue_.entries[index];
    QStringList info{entry.name, tr("Creator: %1").arg(entry.owner), {}, entry.description};
    if (!entry.bedrockVersions.isEmpty()) info << tr("Declared Bedrock versions: %1").arg(entry.bedrockVersions.join(", "));
    if (!entry.dependencies.isEmpty()) info << tr("Declared package requirements:") << entry.dependencies;
    if (const auto installed = installed_.value(entry.id.toCaseFolded()); !installed.isEmpty())
        info << tr("Installed manifest version: %1").arg(installed);
    detail_->setPlainText(info.join('\n'));
}

void LeviCataloguePage::showThumbnail()
{
    const auto index = selectedIndex();
    if (index < 0 || networkWork_) return;
    const auto url = catalogue_.entries[index].thumbnail;
    if (url.isEmpty()) return;
    ++networkWork_;
    clear_->setEnabled(false);
    refresh_->setEnabled(false);
    select();
    auto *work = new QFutureWatcher<QImage>(this);
    connect(work, &QFutureWatcher<QImage>::finished, this, [this, work, url] {
        const auto image = work->result();
        work->deleteLater();
        --networkWork_;
        clear_->setEnabled(true);
        refresh_->setEnabled(true);
        select();
        const auto index = selectedIndex();
        if (index < 0 || catalogue_.entries[index].thumbnail != url) return;
        if (image.isNull()) {
            detail_->appendPlainText(tr("Thumbnail unavailable."));
            return;
        }
        shownThumbnail_ = url;
        thumbnailPreview_->setPixmap(QPixmap::fromImage(image));
        thumbnailPreview_->show();
    });
    work->setFuture(QtConcurrent::run([url, path = thumbnailCachePath(), offline = catalogue_.offline] {
        return loadLeviThumbnail(url, path, offline);
    }));
}

void LeviCataloguePage::releases()
{
    const auto index = selectedIndex();
    if (index < 0 || networkWork_) return;
    ++networkWork_;
    refresh_->setEnabled(false);
    versions_->setEnabled(false);
    const auto id = catalogue_.entries[index].id;
    const auto *server = manager_.active();
    const auto bedrock = server && !server->definition().leviLamina.isEmpty() ? server->definition().minecraft : QString{};
    using Result = QPair<QStringList, QString>;
    auto *work = new QFutureWatcher<Result>(this);
    connect(work, &QFutureWatcher<Result>::finished, this, [this, work, id] {
        const auto result = work->result();
        work->deleteLater();
        --networkWork_;
        refresh_->setEnabled(true);
        select();
        const auto index = selectedIndex();
        if (index < 0 || catalogue_.entries[index].id != id) return;
        detail_->appendPlainText(result.second.isEmpty() ? tr("\nMatching Windows x64 releases") : result.second);
        if (!result.first.isEmpty()) detail_->appendPlainText(result.first.join('\n'));
        else if (result.second.isEmpty()) detail_->appendPlainText(tr("No stable releases matched the declared Bedrock version."));
    });
    work->setFuture(QtConcurrent::run([id, bedrock] {
        Result result;
        result.first = leviCatalogueReleases(id, bedrock, result.second);
        return result;
    }));
}
