#include "ui/pages/Files.hpp"
#include "ui/components/SoundManager.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStringDecoder>
#include <QSvgRenderer>
#include <QPainter>
#include <QDialogButtonBox>
#include <QSyntaxHighlighter>
#include <QTableView>
#include <QTextBlock>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <QtConcurrentRun>

namespace {
constexpr auto namesRole = Qt::UserRole + 3;
constexpr qint64 editorLimit = 2 * 1024 * 1024;

class Syntax final : public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;
    void highlightBlock(const QString &text) override
    {
        static const QRegularExpression syntax(R"re("(?:[^"\\]|\\.)*"|\b(?:true|false|null|function|let|const|return)\b|\b\d+(?:\.\d+)?\b|(?:^\s*#|//).*$)re");
        auto matches = syntax.globalMatch(text);
        while (matches.hasNext()) {
            const auto match = matches.next();
            QTextCharFormat format;
            format.setForeground(match.capturedView().startsWith(u'"') ? QColor("#52b9f5") : QColor("#82bf63"));
            setFormat(int(match.capturedStart()), int(match.capturedLength()), format);
        }
    }
};

template<typename Task, typename Done>
void background(QWidget *parent, Task task, Done done)
{
    using Value = std::invoke_result_t<Task>;
    auto *watcher = new QFutureWatcher<Value>(parent);
    QObject::connect(watcher, &QFutureWatcherBase::finished, parent, [watcher, done] {
        done(watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run(std::move(task)));
}

QString relativeIn(const QString &directory, const QString &name)
{
    return directory.isEmpty() ? name : directory + '/' + name;
}

struct Preview { QString description; QImage image; };

QImage safeSvg(const QString &file)
{
    const auto xml = content::boundedRead(file, 512 * 1024);
    if (xml.isEmpty()) return {};
    static const QSet<QString> elements{"svg", "g", "defs", "title", "desc", "path", "rect", "circle", "ellipse",
        "polygon", "polyline", "line", "linearGradient", "radialGradient", "stop", "clipPath"};
    QXmlStreamReader reader(xml);
    int nodes = 0;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference
            || token == QXmlStreamReader::ProcessingInstruction) return {};
        if (token != QXmlStreamReader::StartElement) continue;
        if (++nodes > 4096 || !elements.contains(reader.name().toString())) return {};
        for (const auto &attribute : reader.attributes()) {
            const auto name = attribute.name();
            const auto value = attribute.value();
            if (name == u"href" || name == u"src" || name == u"style" || name.startsWith(u"on")
                || (value.contains(u"url(", Qt::CaseInsensitive) && !value.startsWith(u"url(#"))) return {};
        }
    }
    if (reader.hasError()) return {};
    QSvgRenderer renderer(xml);
    const auto size = renderer.defaultSize();
    if (!renderer.isValid() || !size.isValid() || size.width() > 4096 || size.height() > 4096) return {};
    QImage image(size.scaled(300, 240, Qt::KeepAspectRatio), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    return image;
}
}

FilesPage::FilesPage(ServerManager &manager, MonitoringService &monitor) : manager_(manager), monitor_(monitor)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->addWidget(label(tr("Files"), "heading"));
    storage_ = label({}, "caption");
    layout->addWidget(storage_);
    auto *toolbar = new QHBoxLayout;
    const auto button = [this, toolbar](QString text, const auto &callback) {
        auto *action = new QPushButton(text);
        toolbar->addWidget(action);
        connect(action, &QPushButton::clicked, this, callback);
    };
    button(tr("Back"), [this] { if (historyIndex_ > 0) navigate(history_[--historyIndex_], false); });
    button(tr("Forward"), [this] { if (historyIndex_ + 1 < history_.size()) navigate(history_[++historyIndex_], false); });
    button(tr("Up"), [this] { navigate(folder_.contains('/') ? folder_.section('/', 0, -2) : QString{}); });
    path_ = new QLineEdit;
    path_->setObjectName("filePath");
    path_->setAccessibleName(tr("Directory relative to server"));
    path_->setPlaceholderText(tr("Server root"));
    toolbar->addWidget(path_, 1);
    connect(path_, &QLineEdit::returnPressed, this, [this] { navigate(path_->text()); });
    button(tr("Refresh"), [this] { refresh(); if (manager_.active()) monitor_.refreshDisk(serverId_); });
    button(tr("Actions"), [this] { menu(table_->viewport()->rect().topLeft()); });
    layout->addLayout(toolbar);
    auto *filters = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setPlaceholderText(tr("Filter files by name"));
    search_->setAccessibleName(search_->placeholderText());
    auto *types = new QComboBox;
    types->addItems({tr("All files"), tr("Directories"), tr("Text"), tr("Archives"), tr("Images")});
    filters->addWidget(search_, 1);
    filters->addWidget(types);
    layout->addLayout(filters);
    auto *split = new QSplitter;
    tree_ = new QTreeWidget;
    tree_->setHeaderLabel(tr("Folders"));
    tree_->setAccessibleName(tr("Visited directory tree"));
    split->addWidget(tree_);
    table_ = new QTableView;
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->hide();
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    model_ = new QStandardItemModel(this);
    proxy_ = new QSortFilterProxyModel(this);
    proxy_->setSourceModel(model_);
    proxy_->setFilterKeyColumn(0);
    proxy_->setFilterCaseSensitivity(Qt::CaseInsensitive);
    proxy_->setSortRole(Qt::UserRole);
    table_->setModel(proxy_);
    table_->setSortingEnabled(true);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setStretchLastSection(true);
    split->addWidget(table_);
    auto *previewPanel = panel();
    auto *previewLayout = new QVBoxLayout(previewPanel);
    previewLayout->addWidget(label(tr("Preview"), "section"));
    previewImage_ = label({});
    previewImage_->hide();
    previewLayout->addWidget(previewImage_);
    preview_ = new QPlainTextEdit;
    preview_->setReadOnly(true);
    preview_->setAccessibleName(tr("File preview"));
    previewLayout->addWidget(preview_, 1);
    split->addWidget(previewPanel);
    split->setSizes({150, 510, 255});
    layout->addWidget(split, 1);
    status_ = label({}, "caption");
    layout->addWidget(status_);
    connect(tree_, &QTreeWidget::itemClicked, this, [this](auto *item) { navigate(item->data(0, namesRole).toString()); });
    connect(table_, &QTableView::customContextMenuRequested, this, &FilesPage::menu);
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &FilesPage::preview);
    connect(table_, &QTableView::doubleClicked, this, [this](const QModelIndex &index) {
        const auto relative = index.siblingAtColumn(0).data(namesRole).toString();
        if (!manager_.active()) return;
        const auto info = QFileInfo(QDir(manager_.active()->definition().directory).filePath(relative));
        if (info.isDir()) navigate(relative);
        else if (content::textFile(relative)) edit(relative);
    });
    const auto filter = [this, types] {
        const auto pattern = QRegularExpression::escape(search_->text());
        const QStringList suffixes{{}, {}, "\\.(txt|json|yml|yaml|toml|ini|log|properties|js|mcfunction|md|csv|cfg|conf|xml)$",
            "\\.(zip|mcworld|mcpack|mcaddon)$", "\\.(png|jpg|jpeg|webp|svg)$"};
        proxy_->setFilterKeyColumn(types->currentIndex() == 1 ? 1 : 0);
        proxy_->setFilterRegularExpression(QRegularExpression(types->currentIndex() == 1 ? "^Folder$"
            : "(?=.*" + pattern + ").*" + suffixes.value(types->currentIndex()), QRegularExpression::CaseInsensitiveOption));
    };
    connect(search_, &QLineEdit::textChanged, this, filter);
    connect(types, &QComboBox::currentIndexChanged, this, filter);
    connect(&manager_, &ServerManager::activeChanged, this, [this] { if (isVisible()) refresh(); });
    connect(&monitor_, &MonitoringService::storageChanged, this, &FilesPage::storage);
}

void FilesPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void FilesPage::refresh()
{
    const auto id = manager_.active() ? manager_.active()->definition().id : QString{};
    if (serverId_ != id || !tree_->topLevelItemCount()) {
        serverId_ = id;
        tree_->clear();
        new QTreeWidgetItem(tree_, {tr("Server root")});
        folder_.clear();
        history_.clear();
        historyIndex_ = -1;
        clipboard_.clear();
    }
    navigate(folder_);
    storage();
}

void FilesPage::navigate(const QString &path, bool addHistory)
{
    const auto *server = manager_.active();
    if (server && !path.isEmpty()
        && (!content::fileAccess(server->definition(), path) || !QFileInfo(QDir(server->definition().directory).filePath(path)).isDir())) {
        status_->setText(tr("Directory is unavailable or protected."));
        return;
    }
    const int request = ++viewRequest_;
    ++previewRequest_;
    model_->clear();
    model_->setHorizontalHeaderLabels({tr("Name"), tr("Type"), tr("Size"), tr("Modified")});
    if (!server) { status_->setText(tr("Select a managed server.")); return; }
    const auto def = server->definition();
    folder_ = path;
    path_->setText(path);
    if (addHistory && (historyIndex_ < 0 || history_.value(historyIndex_) != path)) {
        history_ = history_.mid(0, historyIndex_ + 1);
        history_.append(path);
        historyIndex_ = int(history_.size()) - 1;
    }
    status_->setText(tr("Loading directory…"));
    background(this, [def, path] { return content::serverFiles(def, path); }, [this, request, path](const QFileInfoList &entries) {
        if (request != viewRequest_) return;
        auto *node = tree_->topLevelItem(0);
        QString current;
        for (const auto &part : path.split('/', Qt::SkipEmptyParts)) {
            current = relativeIn(current, part);
            QTreeWidgetItem *child = nullptr;
            for (int i = 0; i < node->childCount(); ++i) if (node->child(i)->text(0) == part) child = node->child(i);
            if (!child) { child = new QTreeWidgetItem(node, {part}); child->setData(0, namesRole, current); }
            node->setExpanded(true);
            node = child;
        }
        while (node->childCount()) delete node->takeChild(0);
        for (const auto &entry : entries) {
            const auto relative = relativeIn(path, entry.fileName());
            auto *name = new QStandardItem(entry.fileName());
            name->setData(relative, namesRole);
            name->setData(entry.fileName().toCaseFolded(), Qt::UserRole);
            auto *type = new QStandardItem(entry.isDir() ? tr("Folder") : entry.suffix().toUpper());
            type->setData(type->text(), Qt::UserRole);
            auto *size = new QStandardItem(entry.isDir() ? QString{} : formatBytes(entry.size()));
            size->setData(entry.size(), Qt::UserRole);
            auto *modified = new QStandardItem(entry.lastModified().toString(Qt::ISODate));
            modified->setData(entry.lastModified(), Qt::UserRole);
            model_->appendRow({name, type, size, modified});
            if (entry.isDir()) {
                auto *item = new QTreeWidgetItem(node, {entry.fileName()});
                item->setData(0, namesRole, relative);
            }
        }
        node->setExpanded(true);
        status_->setText(entries.isEmpty() ? tr("No accessible files found.") : tr("%1 items").arg(entries.size()));
        if (entries.isEmpty()) emptyArtwork(previewImage_, "files", true);
    });
}

QStringList FilesPage::selection() const
{
    QStringList result;
    for (const auto &row : table_->selectionModel()->selectedRows()) result.append(row.data(namesRole).toString());
    return result;
}

void FilesPage::storage()
{
    const auto *data = monitor_.data(serverId_);
    if (!data || !data->disk.total) {
        storage_->setText(tr("Use Refresh to scan server storage."));
        return;
    }
    const auto &disk = data->disk;
    storage_->setWordWrap(true);
    storage_->setText(tr("%1 total  ·  Worlds %2  ·  Plugins %3  ·  Behavior Packs %4  ·  Resource Packs %5\n"
                        "Recovery %6  ·  Other %7  ·  Manager logs %8  ·  %9 available")
        .arg(formatBytes(disk.total), formatBytes(disk.worlds), formatBytes(disk.plugins), formatBytes(disk.behaviorPacks),
             formatBytes(disk.resourcePacks), formatBytes(disk.backups), formatBytes(disk.other), formatBytes(disk.logs),
             formatBytes(disk.available)));
    QStringList largest;
    for (const auto &[name, size] : disk.largest) largest.append(name + "  ·  " + formatBytes(size));
    storage_->setToolTip(tr("Largest entries at the server root\n%1").arg(largest.join('\n')));
}

void FilesPage::preview()
{
    preview_->clear();
    previewImage_->hide();
    const auto files = selection();
    const int request = ++previewRequest_;
    if (files.size() != 1 || !manager_.active()) return;
    const auto def = manager_.active()->definition();
    const auto relative = files.front();
    background(this, [def, relative] {
        Preview result;
        if (!content::fileAccess(def, relative)) return result;
        const QFileInfo info(QDir(def.directory).filePath(relative));
        result.description = info.fileName() + '\n' + formatBytes(info.size()) + '\n' + info.lastModified().toString(Qt::ISODate);
        if (!info.isFile()) return result;
        const auto suffix = info.suffix().toLower();
        if (content::textFile(relative)) {
            QFile input(info.absoluteFilePath());
            if (input.open(QIODevice::ReadOnly)) {
                QStringDecoder decoder(QStringDecoder::Utf8);
                const QString text = decoder(input.read(65536));
                if (!decoder.hasError() && !text.contains(QChar::Null)) result.description += "\n\n" + text;
            }
        } else if (QStringList{"png","jpg","jpeg","webp"}.contains(suffix) && info.size() <= 16 * 1024 * 1024) {
            QImageReader reader(info.absoluteFilePath(), suffix == "jpg" ? QByteArray("jpeg") : suffix.toLatin1());
            reader.setDecideFormatFromContent(false);
            const auto size = reader.size();
            if (size.isValid() && size.width() <= 4096 && size.height() <= 4096) {
                reader.setScaledSize(size.scaled(300, 240, Qt::KeepAspectRatio));
                result.image = reader.read();
            }
        } else if (QStringList{"zip","mcworld","mcpack","mcaddon"}.contains(suffix)) {
            QString error;
            const auto contents = content::zipContents(info.absoluteFilePath(), error, {});
            result.description += "\n\n" + (error.isEmpty() ? contents.mid(0, 250).join('\n') : error);
        } else if (suffix == "svg") result.image = safeSvg(info.absoluteFilePath());
        return result;
    }, [this, request](const Preview &result) {
        if (request != previewRequest_) return;
        preview_->setPlainText(result.description);
        previewImage_->setPixmap(QPixmap::fromImage(result.image));
        previewImage_->setVisible(!result.image.isNull());
    });
}

void FilesPage::operation(content::FileAction action, QStringList sources, const QString &destination)
{
    if (busy() || !manager_.active()) return;
    const auto def = manager_.active()->definition();
    auto *progress = new QProgressDialog(tr("Working with server files…"), tr("Cancel"), 0, 0, this);
    progress->setMinimumDuration(250);
    cancel_ = std::make_shared<std::atomic_bool>(false);
    connect(progress, &QProgressDialog::canceled, this, [flag = cancel_] { flag->store(true); });
    background(this, [def, action, sources = std::move(sources), destination, flag = cancel_] {
        return content::changeServerFiles(def, action, sources, destination, flag.get());
    }, [this, progress, flag = cancel_, action](const QString &error) {
        cancel_.reset();
        progress->deleteLater();
        refresh();
        if (!error.isEmpty()) {
            if (!flag->load()) SoundManager::feedback(this, "notifications/error");
            QMessageBox::warning(this, tr("File operation"), error);
        } else {
            using Action = content::FileAction;
            SoundManager::feedback(this, action == Action::Extract || action == Action::Compress ? "files/archive" : "files/change");
        }
    });
}

void FilesPage::menu(const QPoint &position)
{
    if (!manager_.active() || busy()) return;
    const auto def = manager_.active()->definition();
    const auto files = selection();
    const bool one = files.size() == 1;
    const auto selected = files.value(0);
    QMenu menu;
    const auto named = [&](QString title, content::FileAction action, const QString &suggestion = {}) {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, title, tr("Name"), QLineEdit::Normal, suggestion, &accepted);
        if (accepted && !name.isEmpty() && !name.contains('/')) operation(action, files, relativeIn(folder_, name));
    };
    using A = content::FileAction;
    menu.addAction(tr("New file"), this, [&] { named(tr("New file"), A::CreateFile); });
    menu.addAction(tr("New folder"), this, [&] { named(tr("New folder"), A::CreateFolder); });
    menu.addAction(tr("Import files"), this, [this] {
        const auto paths = QFileDialog::getOpenFileNames(this, tr("Import files"));
        if (!paths.isEmpty()) operation(A::Import, paths, folder_);
    });
    menu.addAction(tr("Import folder"), this, [this] {
        const auto path = QFileDialog::getExistingDirectory(this, tr("Import folder"));
        if (!path.isEmpty()) operation(A::Import, {path}, folder_);
    });
    menu.addAction(tr("Paste"), this, [this] { operation(cut_ ? A::Move : A::Copy, clipboard_, folder_); })->setEnabled(!clipboard_.isEmpty());
    menu.addSeparator();
    menu.addAction(tr("Edit"), this, [&] { edit(selected); })->setEnabled(one && content::textFile(selected));
    menu.addAction(tr("Rename"), this, [&] { named(tr("Rename"), A::Rename, QFileInfo(selected).fileName()); })->setEnabled(one);
    menu.addAction(tr("Duplicate"), this, [&] { named(tr("Duplicate"), A::Duplicate); })->setEnabled(one);
    menu.addAction(tr("Copy"), this, [&] { clipboard_ = files; cut_ = false; })->setEnabled(!files.isEmpty());
    menu.addAction(tr("Cut"), this, [&] { clipboard_ = files; cut_ = true; })->setEnabled(!files.isEmpty());
    menu.addAction(tr("Delete"), this, [&] {
        if (QMessageBox::question(this, tr("Delete files"), tr("Move %1 selected items to the recovery journal?").arg(files.size())) == QMessageBox::Yes)
            operation(A::Remove, files);
    })->setEnabled(!files.isEmpty());
    menu.addAction(tr("Export"), this, [&] {
        const auto dir = QFileDialog::getExistingDirectory(this, tr("Export to folder"));
        if (!dir.isEmpty()) operation(A::Export, files, dir);
    })->setEnabled(!files.isEmpty());
    menu.addAction(tr("Compress to ZIP"), this, [&] { named(tr("Compress"), A::Compress, "archive.zip"); })->setEnabled(!files.isEmpty());
    menu.addAction(tr("Extract ZIP"), this, [&] { named(tr("Extract into new folder"), A::Extract); })->setEnabled(one && selected.endsWith(".zip", Qt::CaseInsensitive));
    menu.addSeparator();
    menu.addAction(tr("Open folder in system file manager"), this, [&] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir(def.directory).filePath(folder_)));
    });
    menu.addAction(tr("Copy path"), this, [&] {
        QApplication::clipboard()->setText(QDir(def.directory).absoluteFilePath(selected));
    })->setEnabled(one);
    menu.addAction(tr("Calculate SHA-256"), this, [&] {
        background(this, [def, selected] {
            return content::fileAccess(def, selected) ? content::sha256File(QDir(def.directory).filePath(selected)) : QByteArray{};
        }, [this](const QByteArray &hash) {
            QMessageBox::information(this, tr("SHA-256"), hash.isEmpty() ? tr("Could not hash this item.") : QString::fromLatin1(hash));
        });
    })->setEnabled(one);
    menu.exec(table_->viewport()->mapToGlobal(position));
}

void FilesPage::edit(const QString &relative)
{
    if (!manager_.active() || busy()) return;
    const auto def = manager_.active()->definition();
    if (!content::fileAccess(def, relative) || !content::textFile(relative)) return;
    QFile input(QDir(def.directory).filePath(relative));
    if (!input.open(QIODevice::ReadOnly) || input.size() > editorLimit) {
        QMessageBox::warning(this, tr("Open file"), tr("Editable files must be readable and at most 2 MiB."));
        return;
    }
    const auto original = input.read(editorLimit + 1);
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(original);
    if (decoder.hasError() || text.contains(QChar::Null)) return;
    QDialog dialog(this);
    dialog.setWindowTitle(relative);
    dialog.resize(780, 550);
    auto *layout = new QVBoxLayout(&dialog);
    auto *toolbar = new QHBoxLayout;
    layout->addLayout(toolbar);
    auto *editor = new QPlainTextEdit(text);
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    new Syntax(editor->document());
    auto *line = label(tr("Line 1"), "caption");
    auto *find = new QLineEdit;
    find->setPlaceholderText(tr("Find text"));
    auto *replacement = new QLineEdit;
    replacement->setPlaceholderText(tr("Replacement"));
    toolbar->addWidget(find);
    toolbar->addWidget(replacement);
    const auto button = [&dialog](QHBoxLayout *row, const QString &name, const auto &action) {
        auto *control = new QPushButton(name);
        row->addWidget(control);
        QObject::connect(control, &QPushButton::clicked, &dialog, action);
    };
    button(toolbar, tr("Find next"), [=] {
        if (!editor->find(find->text())) { editor->moveCursor(QTextCursor::Start); editor->find(find->text()); }
    });
    button(toolbar, tr("Replace"), [=] {
        auto cursor = editor->textCursor();
        if (cursor.hasSelection() && cursor.selectedText() == find->text()) cursor.insertText(replacement->text());
    });
    layout->addWidget(editor, 1);
    auto *footer = new QHBoxLayout;
    layout->addLayout(footer);
    footer->addWidget(line);
    connect(editor, &QPlainTextEdit::cursorPositionChanged, &dialog, [=] {
        line->setText(tr("Line %1").arg(editor->textCursor().blockNumber() + 1));
    });
    connect(editor->document(), &QTextDocument::modificationChanged, &dialog, [&dialog, relative](bool modified) {
        dialog.setWindowTitle(relative + (modified ? " *" : ""));
    });
    button(footer, tr("Go to line"), [&] {
        bool accepted = false;
        const auto position = QInputDialog::getInt(&dialog, tr("Go to line"), tr("Line"), 1, 1, editor->blockCount(), 1, &accepted);
        if (accepted) editor->setTextCursor(QTextCursor(editor->document()->findBlockByNumber(position - 1)));
    });
    button(footer, tr("Wrap"), [=] {
        editor->setLineWrapMode(editor->lineWrapMode() == QPlainTextEdit::NoWrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    });
    button(footer, tr("Compare"), [&] {
        QDialog comparison(&dialog);
        comparison.setWindowTitle(tr("Original and edited text"));
        comparison.resize(740, 420);
        auto *layout = new QHBoxLayout(&comparison);
        for (const auto &entry : {qMakePair(tr("On open"), text), qMakePair(tr("Edited"), editor->toPlainText())}) {
            auto *column = new QVBoxLayout;
            column->addWidget(label(entry.first, "caption"));
            auto *snapshot = new QPlainTextEdit(entry.second);
            snapshot->setReadOnly(true);
            column->addWidget(snapshot);
            layout->addLayout(column);
        }
        comparison.exec();
    });
    footer->addStretch();
    const auto save = [&](bool as) {
        bool accepted = true;
        const auto target = as ? QInputDialog::getText(&dialog, tr("Save as"), tr("Path relative to server root"),
            QLineEdit::Normal, relative, &accepted) : relative;
        if (!accepted) return;
        auto updated = editor->toPlainText().toUtf8();
        if (original.contains("\r\n")) updated.replace("\n", "\r\n");
        const auto error = content::editServerFile(def, target, original, updated, as);
        if (!error.isEmpty()) QMessageBox::warning(&dialog, tr("Save file"), error);
        else dialog.accept();
    };
    button(footer, tr("Save as"), [&] { save(true); });
    button(footer, tr("Save"), [&] { save(false); });
    const auto close = [&] {
        if (!editor->document()->isModified() || QMessageBox::question(&dialog, tr("Discard edits"), tr("Close without saving?")) == QMessageBox::Yes)
            dialog.reject();
    };
    button(footer, tr("Close"), close);
    dialog.setWindowFlag(Qt::WindowCloseButtonHint, false);
    dialog.exec();
    refresh();
}
