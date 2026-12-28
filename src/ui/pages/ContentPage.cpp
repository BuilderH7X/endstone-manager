#include "ui/pages/ContentPage.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "content/ServerFiles.hpp"
#include "server/ServerManager.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/Downloads.hpp"
#include "services/LeviLaminaPlan.hpp"
#include "services/LipManager.hpp"
#include "services/OptimizerIntegration.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/DownloadQueue.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QListWidget>
#include <QLockFile>
#include <QMessageBox>
#include <QMimeData>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTableView>
#include <QTcpServer>
#include <QTreeWidget>
#include <QUdpSocket>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

namespace {
enum { RowRole = Qt::UserRole + 1 };

QString githubOwnerForPlugin(const content::PluginInfo &p)
{
    static const QRegularExpression ghRe(QStringLiteral(R"(github\.com/([A-Za-z0-9_.-]+))"),
                                         QRegularExpression::CaseInsensitiveOption);
    for (const QString &src : {p.source, p.description}) {
        const auto m = ghRe.match(src);
        if (m.hasMatch())
            return m.captured(1);
    }
    const QString lower = p.name.toLower();
    if (lower.contains(QStringLiteral("endstone optimizer")) || lower.contains(QStringLiteral("optimizer")))
        return QStringLiteral("BuilderH7X");
    if (p.protectedPlugin || lower.contains(QStringLiteral("companion")) || lower.contains(QStringLiteral("endstone manager")))
        return QStringLiteral("BuilderH7X");
    if (lower.contains(QStringLiteral("endkeep")))
        return QStringLiteral("ReallocAll");
    if (lower.contains(QStringLiteral("endweave")))
        return QStringLiteral("EndstoneMC");
    return {};
}

QPixmap smoothRoundedIcon(const QPixmap &src, int px, qreal dpr, qreal radius = 8.0)
{
    if (src.isNull())
        return {};
    const int targetPx = qMax(1, qRound(px * dpr));
    QPixmap out(targetPx, targetPx);
    out.fill(Qt::transparent);
    out.setDevicePixelRatio(dpr);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, px, px), radius, radius);
    p.setClipPath(clip);
    const QPixmap scaled = src.scaled(targetPx, targetPx, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const QPointF offset((px - scaled.width() / dpr) * 0.5, (px - scaled.height() / dpr) * 0.5);
    p.drawPixmap(QRectF(offset.x(), offset.y(), scaled.width() / dpr, scaled.height() / dpr),
                 scaled, QRectF(0, 0, scaled.width(), scaled.height()));
    return out;
}

void applyGithubModIcon(QLabel *target, const QString &owner, int sizePx, const QPixmap &fallback)
{
    if (!target)
        return;
    target->setPixmap(fallback);
    if (owner.isEmpty())
        return;
    static QHash<QString, QPixmap> memCache;
    static QSet<QString> inflight;
    static QNetworkAccessManager *nam = nullptr;
    const QString key = owner.toLower();
    if (memCache.contains(key)) {
        const auto &cached = memCache.value(key);
        if (!cached.isNull())
            target->setPixmap(smoothRoundedIcon(cached, sizePx, target->devicePixelRatioF()));
        return;
    }
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/mod-icons");
    const QString cacheFile = cacheDir + QLatin1Char('/') + key + QStringLiteral(".png");
    if (QFileInfo::exists(cacheFile)) {
        QPixmap diskPix;
        if (diskPix.load(cacheFile) && !diskPix.isNull()) {
            memCache.insert(key, diskPix);
            target->setPixmap(smoothRoundedIcon(diskPix, sizePx, target->devicePixelRatioF()));
            return;
        }
    }
    if (inflight.contains(key) || qEnvironmentVariableIsSet("ENDSTONE_TEST_OFFLINE"))
        return;
    if (!nam)
        nam = new QNetworkAccessManager(QCoreApplication::instance());
    inflight.insert(key);
    QPointer<QLabel> guarded(target);
    QNetworkRequest req(QUrl(QStringLiteral("https://github.com/%1.png?size=96").arg(owner)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto *reply = nam->get(req);
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, key, cacheDir, cacheFile, sizePx, guarded] {
        inflight.remove(key);
        const QByteArray bytes = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();
        if (status >= 200 && status < 300 && !bytes.isEmpty() && bytes.size() < 512 * 1024) {
            QPixmap pix;
            if (pix.loadFromData(bytes) && !pix.isNull()) {
                QDir().mkpath(cacheDir);
                pix.save(cacheFile, "PNG");
                memCache.insert(key, pix);
                if (guarded)
                    guarded->setPixmap(smoothRoundedIcon(pix, sizePx, guarded->devicePixelRatioF()));
            }
        }
    });
}

template<class Work, class Done>
void runAsync(QObject *owner, Work work, Done done)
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

QString packType(content::PackKind type)
{
    switch (type) {
    case content::PackKind::Behavior: return QObject::tr("Behavior");
    case content::PackKind::Resource: return QObject::tr("Resource");
    default: return QObject::tr("Unsupported");
    }
}

QString packDetailsText(const content::Pack &pack)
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

QString pluginDetailsText(const content::PluginInfo &item)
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

NoticeTone originTone(content::ContentOrigin o)
{
    switch (o) {
    case content::ContentOrigin::ManagerInstalled:
    case content::ContentOrigin::MarketplaceInstalled:
    case content::ContentOrigin::ManuallyInstalled:
    case content::ContentOrigin::WorldLocalCustom:
        return NoticeTone::Accent;
    case content::ContentOrigin::VerifiedBuiltinBds:
        return NoticeTone::Muted;
    case content::ContentOrigin::UnverifiedOrigin:
        return NoticeTone::Warning;
    case content::ContentOrigin::InvalidOrConflicting:
        return NoticeTone::Error;
    }
    return NoticeTone::Muted;
}

NoticeTone compatToneFromText(const QString &compat, bool hasError)
{
    if (hasError || compat.contains("Incompatible", Qt::CaseInsensitive)
        || compat.contains("Unsupported", Qt::CaseInsensitive))
        return NoticeTone::Error;
    if (compat.contains("Missing", Qt::CaseInsensitive)
        || compat.contains("Conflict", Qt::CaseInsensitive)
        || compat.contains("Warning", Qt::CaseInsensitive)
        || compat.contains("Requires", Qt::CaseInsensitive)
        || compat.contains("Unknown", Qt::CaseInsensitive))
        return NoticeTone::Warning;
    if (compat.contains("Passed", Qt::CaseInsensitive) || compat.contains("Verified", Qt::CaseInsensitive))
        return NoticeTone::Accent;
    return NoticeTone::Muted;
}

bool isOptimizerPlugin(const content::PluginInfo &p)
{
    const QString id = content::pluginIdentity(p.name).toLower();
    return id.contains("optimizer") || p.source.contains("endstone-optimizer", Qt::CaseInsensitive)
        || p.packageId.contains("endstone-optimizer", Qt::CaseInsensitive);
}

struct ScannedInventory {
    quint64 generation = 0;
    QString serverId;
    QList<content::Pack> packs;
    QList<content::ClassifiedPack> classified;
    QList<content::AddonGroup> groups;
    QHash<QString, content::WorldPacks> worldsData;
    QList<content::PluginInfo> plugins;
    QList<content::ProvenanceReceipt> receipts;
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
} // namespace

ContentPage::ContentPage(ServerManager &manager, bool packs, QWidget *parent)
    : ContentPage(manager, packs, nullptr, parent)
{
}

ContentPage::ContentPage(ServerManager &manager, bool packs, content::ContentInventoryService *inventory, QWidget *parent)
    : QWidget(parent), manager_(manager), inventory_(inventory), packs_(packs)
{
    setAcceptDrops(true);
    setObjectName(packs ? "addonsContentPage" : "pluginsContentPage");

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    pageStack_ = new QStackedWidget(this);
    root->addWidget(pageStack_, 1);

    // -------------------------------------------------------------------------
    // View 0: Catalog & Cards
    // -------------------------------------------------------------------------
    catalogView_ = new QWidget(pageStack_);
    auto *layout = new QVBoxLayout(catalogView_);
    layout->setContentsMargins(4, 6, 4, 10);
    layout->setSpacing(8);

    // Compact inline header row with view controls on the right
    auto *headerRow = new QHBoxLayout;
    headerRow->setSpacing(10);
    heading_ = label(packs ? tr("Add-ons") : tr("Plugins & Mods"), "section", catalogView_);
    status_ = label({}, "caption", catalogView_);
    status_->setWordWrap(true);
    headerRow->addWidget(heading_);
    headerRow->addWidget(status_, 1);

    bulkModeCheck_ = new QCheckBox(tr("Select multiple"), catalogView_);
    bulkModeCheck_->setObjectName(packs ? "addonsBulkCheck" : "pluginsBulkCheck");
    connect(bulkModeCheck_, &QCheckBox::toggled, this, [this](bool on) {
        bulkMode_ = on;
        selectedBulkIds_.clear();
        bulkBar_->setVisible(on);
        applyFiltersAndRender();
    });
    headerRow->addWidget(bulkModeCheck_);

    viewModeBtn_ = new QPushButton(tr("Compact table"), catalogView_);
    viewModeBtn_->setObjectName(packs ? "addonsViewModeButton" : "pluginsViewModeButton");
    viewModeBtn_->setCheckable(true);
    connect(viewModeBtn_, &QPushButton::toggled, this, &ContentPage::setCompactTableMode);
    headerRow->addWidget(viewModeBtn_);
    layout->addLayout(headerRow);

    countsSummary_ = label({}, "caption", catalogView_);
    countsSummary_->setWordWrap(true);
    countsSummary_->setVisible(packs);
    layout->addWidget(countsSummary_);

    // Row 1: Search & Filters
    searchEdit_ = new QLineEdit;
    searchEdit_->setObjectName(packs ? "addonsSearchInput" : "pluginsSearchInput");
    searchEdit_->setPlaceholderText(packs ? tr("Search add-ons, UUIDs, scripts…") : tr("Search plugins or mods, authors, files…"));
    searchEdit_->setAccessibleName(searchEdit_->placeholderText());
    searchEdit_->setClearButtonEnabled(true);
    searchEdit_->setMinimumHeight(32);

    world_ = new QComboBox(catalogView_);
    world_->setObjectName("addonsWorldSelector");
    world_->setAccessibleName(tr("World"));
    filter_ = new QComboBox(catalogView_);
    filter_->setObjectName(packs ? "addonsStateFilter" : "pluginsStateFilter");
    if (packs)
        filter_->addItems({tr("All user & custom"), tr("Active in world"), tr("Inactive in world"), tr("With scripts")});
    else
        filter_->addItems({tr("All states"), tr("Enabled"), tr("Loaded at runtime"), tr("Disabled"), tr("Updates available")});

    originFilter_ = new QComboBox(catalogView_);
    originFilter_->setObjectName("addonsOriginFilter");
    originFilter_->addItems({tr("All origins"), tr("Marketplace"), tr("Manager"), tr("Manual"), tr("World-local"), tr("Unverified"), tr("Invalid / Conflicting")});

    kind_ = new QComboBox(catalogView_);
    kind_->setObjectName("addonsKindFilter");
    kind_->addItems({tr("All types"), tr("Behavior"), tr("Resource"), tr("Combined BP+RP")});

    compatibility_ = new QComboBox(catalogView_);
    compatibility_->setObjectName(packs ? "addonsCompatFilter" : "pluginsCompatFilter");
    if (packs)
        compatibility_->addItems({tr("All checks"), tr("Checks Passed"), tr("Compatible with Warnings"),
                                  tr("Requires Experimental"), tr("Missing Dependency"),
                                  tr("Potential Conflict"), tr("Incompatible"), tr("Unsupported"), tr("Unknown")});
    else
        compatibility_->addItems({tr("All checks"), tr("Compatible / Verified"), tr("Issues or warnings"), tr("Protected")});

    sortCombo_ = new QComboBox(catalogView_);
    sortCombo_->setObjectName(packs ? "addonsSortCombo" : "pluginsSortCombo");
    sortCombo_->addItems({tr("Sort: Name"), tr("Sort: Status"), tr("Sort: Version"), tr("Sort: Size"), tr("Sort: Installed")});

    resetFiltersBtn_ = new QPushButton(tr("Reset"), catalogView_);
    resetFiltersBtn_->setObjectName(packs ? "addonsResetFilters" : "pluginsResetFilters");
    resetFiltersBtn_->setMinimumHeight(30);
    connect(resetFiltersBtn_, &QPushButton::clicked, this, [this] {
        searchEdit_->clear();
        filter_->setCurrentIndex(0);
        originFilter_->setCurrentIndex(0);
        kind_->setCurrentIndex(0);
        compatibility_->setCurrentIndex(0);
        sortCombo_->setCurrentIndex(0);
        if (packs_) showBuiltinCheck_->setChecked(false);
        currentPage_ = 0;
        applyFiltersAndRender();
    });

    auto *filterRow = new QHBoxLayout;
    filterRow->setSpacing(6);
    filterRow->addWidget(searchEdit_, 1);
    if (packs) {
        for (auto *c : {filter_, compatibility_, sortCombo_}) {
            filterRow->addWidget(c);
            connect(c, &QComboBox::currentIndexChanged, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
        }
        filterRow->addWidget(resetFiltersBtn_);
        layout->addLayout(filterRow);

        auto *packFilterRow = new QHBoxLayout;
        packFilterRow->setSpacing(6);
        for (auto *c : {world_, originFilter_, kind_}) {
            c->setVisible(true);
            packFilterRow->addWidget(c);
            connect(c, &QComboBox::currentIndexChanged, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
        }
        showBuiltinCheck_ = new QCheckBox(tr("Show built-in Minecraft packs"), catalogView_);
        showBuiltinCheck_->setObjectName("showBuiltinPacksCheck");
        connect(showBuiltinCheck_, &QCheckBox::toggled, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
        packFilterRow->addWidget(showBuiltinCheck_);
        packFilterRow->addStretch();
        layout->addLayout(packFilterRow);
    } else {
        for (auto *c : {world_, originFilter_, kind_}) {
            c->setVisible(false);
            connect(c, &QComboBox::currentIndexChanged, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
        }
        for (auto *c : {filter_, compatibility_, sortCombo_}) {
            filterRow->addWidget(c);
            connect(c, &QComboBox::currentIndexChanged, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
        }
        filterRow->addWidget(resetFiltersBtn_);
        layout->addLayout(filterRow);

        showBuiltinCheck_ = new QCheckBox(tr("Show built-in Minecraft packs"), catalogView_);
        showBuiltinCheck_->setObjectName("showBuiltinPacksCheck");
        showBuiltinCheck_->setVisible(false);
        connect(showBuiltinCheck_, &QCheckBox::toggled, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
    }

    // Row 2: Action buttons left | Select multiple + Compact table right
    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(6);
    const auto addToolbarBtn = [&](QHBoxLayout *row, const QString &title, const QString &icon, const QString &objName, auto action) {
        auto *control = new ActionButton(title, icon);
        if (!objName.isEmpty()) control->setObjectName(objName);
        buttons_.append(control);
        row->addWidget(control);
        connect(control, &QPushButton::clicked, this, action);
        return control;
    };
    addToolbarBtn(toolbar, tr("Refresh"), "restart", packs ? "addonsRefreshButton" : "pluginsRefreshButton", [this] { refresh(); });
    auto *install = addToolbarBtn(toolbar, packs ? tr("Import archive") : tr("Install package"), "files", {}, [this] { chooseFile(false); });
    if (packs) {
        packToolbarActions_.append(addToolbarBtn(toolbar, tr("Import folder"), "worlds", {}, [this] { chooseFile(true); }));
        packToolbarActions_.append(addToolbarBtn(toolbar, tr("World pack order"), "worlds", "addonsWorldOrderButton", [this] { worldEditor(); }));
        packToolbarActions_.append(addToolbarBtn(toolbar, tr("Scan conflicts"), "search", {}, [this] { examineConflicts(); }));
        packToolbarActions_.append(addToolbarBtn(toolbar, tr("Validate world copy"), "start", {}, [this] { validateRuntime(); }));
    } else {
        endstoneActions_.append(addToolbarBtn(toolbar, tr("Repository / HTTPS"), "search", {}, [this] { chooseRemote(false); }));
        endstoneActions_.append({install});
        endstoneActions_.append(addToolbarBtn(toolbar, tr("Endstone Optimizer…"), "plugins", {}, [this] {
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
        lipUpdate_ = addToolbarBtn(toolbar, tr("Preview Lip updates…"), "restart", {}, [this] { showLipPlan({}); });
        lipUpdate_->hide();
        lipInstall_ = addToolbarBtn(toolbar, tr("Install Lip mod…"), "plugins", "installLipModButton", [this] { promptInstallLipMod(); });
        lipInstall_->hide();
    }
    auto *rollbackAction = addToolbarBtn(toolbar, tr("Rollback"), "restart", packs ? "addonsRollbackButton" : "pluginsRollbackButton", [this] { rollback(); });
    rollbackAction->setToolTip(tr("Rollback latest change"));
    if (!packs) endstoneActions_.append(rollbackAction);
    toolbar->addStretch();
    layout->addLayout(toolbar);

    // Bulk action bar
    bulkBar_ = new QFrame;
    bulkBar_->setObjectName("marketplaceCard");
    auto *bulkLayout = new QHBoxLayout(bulkBar_);
    bulkLayout->setContentsMargins(12, 8, 12, 8);
    bulkLayout->setSpacing(8);
    bulkCountLabel_ = label(tr("0 items selected"), "caption");
    bulkLayout->addWidget(bulkCountLabel_);
    bulkLayout->addStretch();
    const auto addBulkBtn = [&](const QString &text, const QString &opKind, const QString &icon) {
        auto *b = new ActionButton(text, icon);
        buttons_.append(b);
        connect(b, &QPushButton::clicked, this, [this, opKind] { openBulkAction(opKind); });
        bulkLayout->addWidget(b);
    };
    addBulkBtn(packs ? tr("Activate selected") : tr("Enable selected"), QStringLiteral("enable"), "start");
    addBulkBtn(packs ? tr("Deactivate selected") : tr("Disable selected"), QStringLiteral("disable"), "stop");
    addBulkBtn(tr("Export inventory"), QStringLiteral("export"), "files");
    addBulkBtn(tr("Uninstall selected"), QStringLiteral("uninstall"), "trash");
    bulkBar_->hide();
    layout->addWidget(bulkBar_);

    // Cards scroll area
    cardsScroll_ = new QScrollArea;
    cardsScroll_->setObjectName(packs ? "addonsCardsScroll" : "pluginsCardsScroll");
    cardsScroll_->setWidgetResizable(true);
    cardsScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    cardsScroll_->viewport()->setAutoFillBackground(false);

    cardsHost_ = new QWidget;
    cardsHost_->setObjectName("pageRoot");
    cardsHost_->setAttribute(Qt::WA_StyledBackground);
    cardsHost_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::MinimumExpanding);
    auto *hostLayout = new QVBoxLayout(cardsHost_);
    hostLayout->setContentsMargins(0, 4, 4, 12);
    hostLayout->setSpacing(10);

    emptyState_ = new EmptyState(packs ? "addons" : "plugins",
        packs ? tr("No custom add-ons installed") : tr("No plugins or mods installed"),
        packs ? tr("Built-in Minecraft packs are hidden by default. Enable 'Show built-in Minecraft packs' above or import an add-on.")
              : tr("Install compatible Endstone plugins or import a local package to get started."));
    emptyState_->setObjectName(packs ? "addonsEmptyState" : "pluginsEmptyState");
    emptyState_->setPrimaryAction(tr("Import Content"), "download", [this] {
        if (openImport) openImport();
    });
    hostLayout->addWidget(emptyState_);

    cardsGrid_ = new QGridLayout;
    cardsGrid_->setContentsMargins(0, 0, 0, 0);
    cardsGrid_->setSpacing(10);
    cardsGrid_->setAlignment(Qt::AlignTop);
    hostLayout->addLayout(cardsGrid_);

    // Dedicated protected Built-in BDS section (hidden until toggled)
    builtinHeaderWidget_ = new QWidget;
    auto *bHdrLayout = new QVBoxLayout(builtinHeaderWidget_);
    bHdrLayout->setContentsMargins(0, 12, 0, 4);
    bHdrLayout->setSpacing(4);
    bHdrLayout->addWidget(label(tr("Built-in Minecraft Bedrock Server Packs (Protected)"), "section"));
    bHdrLayout->addWidget(label(tr("Verified against official BDS reference manifests. Built-in packs are read-only and cannot be uninstalled."), "caption"));
    builtinHeaderWidget_->hide();
    hostLayout->addWidget(builtinHeaderWidget_);

    builtinGrid_ = new QGridLayout;
    builtinGrid_->setContentsMargins(0, 0, 0, 0);
    builtinGrid_->setSpacing(10);
    builtinGrid_->setAlignment(Qt::AlignTop);
    hostLayout->addLayout(builtinGrid_);
    hostLayout->addStretch(1);
    cardsScroll_->setWidget(cardsHost_);
    layout->addWidget(cardsScroll_, 1);

    // Optional compact table view
    model_ = new QStandardItemModel(this);
    proxy_ = new QSortFilterProxyModel(this);
    proxy_->setSourceModel(model_);
    proxy_->setFilterKeyColumn(-1);
    proxy_->setFilterCaseSensitivity(Qt::CaseInsensitive);
    table_ = new QTableView;
    table_->setObjectName(packs ? "addonsCompactTable" : "pluginsCompactTable");
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setSortingEnabled(true);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->verticalHeader()->hide();
    table_->setModel(proxy_);
    table_->hide();
    layout->addWidget(table_, 1);

    // Pager footer
    auto *pager = new QHBoxLayout;
    prevPageBtn_ = new QPushButton(tr("Previous"));
    prevPageBtn_->setObjectName(packs ? "addonsPrevPage" : "pluginsPrevPage");
    nextPageBtn_ = new QPushButton(tr("Next"));
    nextPageBtn_->setObjectName(packs ? "addonsNextPage" : "pluginsNextPage");
    pageLabel_ = label(tr("Page 1 of 1"), "caption");
    pager->addWidget(prevPageBtn_);
    pager->addWidget(pageLabel_);
    pager->addWidget(nextPageBtn_);
    pager->addStretch();
    layout->addLayout(pager);

    connect(prevPageBtn_, &QPushButton::clicked, this, [this] {
        if (currentPage_ > 0) { --currentPage_; rebuildCards(); }
    });
    connect(nextPageBtn_, &QPushButton::clicked, this, [this] {
        if ((currentPage_ + 1) * 24 < filteredIndices_.size()) { ++currentPage_; rebuildCards(); }
    });
    connect(searchEdit_, &QLineEdit::textChanged, this, [this](const QString &txt) {
        proxy_->setFilterFixedString(txt);
        currentPage_ = 0;
        applyFiltersAndRender();
    });
    connect(table_, &QTableView::doubleClicked, this, [this] {
        const int r = selected();
        if (r >= 0) openDetails(r);
    });

    pageStack_->addWidget(catalogView_);

    // -------------------------------------------------------------------------
    // View 1: Unified Detail Panel
    // -------------------------------------------------------------------------
    detailView_ = new QWidget(pageStack_);
    auto *detailOuter = new QVBoxLayout(detailView_);
    detailOuter->setContentsMargins(20, 12, 20, 14);
    detailOuter->setSpacing(10);

    auto *navBar = new QHBoxLayout;
    detailBackBtn_ = new ActionButton(tr("Back to content"), "chevron");
    detailBackBtn_->setObjectName(packs ? "addonsDetailBack" : "pluginsDetailBack");
    connect(detailBackBtn_, &QPushButton::clicked, this, [this] { pageStack_->setCurrentWidget(catalogView_); });
    buttons_.append(detailBackBtn_);
    navBar->addWidget(detailBackBtn_);
    navBar->addStretch();
    detailOuter->addLayout(navBar);

    auto *detailScroll = new QScrollArea(detailView_);
    detailScroll->setWidgetResizable(true);
    detailScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    detailScroll->viewport()->setAutoFillBackground(false);

    auto *detailBody = new QWidget(detailScroll);
    detailBody->setObjectName("pageRoot");
    detailBody->setAttribute(Qt::WA_StyledBackground);
    auto *dl = new QVBoxLayout(detailBody);
    dl->setContentsMargins(2, 4, 4, 14);
    dl->setSpacing(10);

    auto *hdrCard = panel("card", detailBody);
    auto *hdrLay = new QHBoxLayout(hdrCard);
    hdrLay->setContentsMargins(16, 14, 16, 14);
    hdrLay->setSpacing(12);
    detailIcon_ = label({}, nullptr, hdrCard);
    detailIcon_->setFixedSize(48, 48);
    detailIcon_->setAlignment(Qt::AlignCenter);
    hdrLay->addWidget(detailIcon_, 0, Qt::AlignTop);

    auto *hdrCol = new QVBoxLayout;
    hdrCol->setSpacing(4);
    detailTitle_ = label({}, "heading", hdrCard);
    detailTitle_->setWordWrap(true);
    hdrCol->addWidget(detailTitle_);
    detailMeta_ = label({}, "caption", hdrCard);
    detailMeta_->setWordWrap(true);
    hdrCol->addWidget(detailMeta_);
    auto *hdrBadges = new QHBoxLayout;
    hdrBadges->setSpacing(6);
    detailOriginBadge_ = new StatusBadge({}, NoticeTone::Muted, hdrCard);
    detailCompatBadge_ = new StatusBadge({}, NoticeTone::Muted, hdrCard);
    detailStateBadge_ = new StatusBadge({}, NoticeTone::Muted, hdrCard);
    hdrBadges->addWidget(detailOriginBadge_);
    hdrBadges->addWidget(detailCompatBadge_);
    hdrBadges->addWidget(detailStateBadge_);
    hdrBadges->addStretch();
    hdrCol->addLayout(hdrBadges);
    hdrLay->addLayout(hdrCol, 1);
    dl->addWidget(hdrCard);

    detailNotice_ = new InlineNotice(NoticeTone::Info);
    detailNotice_->hide();
    dl->addWidget(detailNotice_);

    auto *actionsCard = panel("card");
    detailActionsLayout_ = new QHBoxLayout(actionsCard);
    detailActionsLayout_->setContentsMargins(14, 10, 14, 10);
    detailActionsLayout_->setSpacing(8);
    dl->addWidget(actionsCard);

    auto *overviewCard = panel("card");
    auto *ovLay = new QVBoxLayout(overviewCard);
    ovLay->setContentsMargins(14, 12, 14, 12);
    ovLay->addWidget(label(tr("Overview & Compatibility"), "section"));
    detailOverview_ = new QPlainTextEdit;
    detailOverview_->setReadOnly(true);
    detailOverview_->setMaximumHeight(120);
    ovLay->addWidget(detailOverview_);
    dl->addWidget(overviewCard);

    auto *worldsCard = panel("card");
    auto *wLay = new QVBoxLayout(worldsCard);
    wLay->setContentsMargins(14, 12, 14, 12);
    wLay->addWidget(label(packs ? tr("World Activation & Origin") : tr("Runtime State & Installation Source"), "section"));
    detailWorldsRuntime_ = new QPlainTextEdit;
    detailWorldsRuntime_->setReadOnly(true);
    detailWorldsRuntime_->setMaximumHeight(110);
    wLay->addWidget(detailWorldsRuntime_);
    dl->addWidget(worldsCard);

    auto *cfgCard = panel("card");
    auto *cfgLay = new QVBoxLayout(cfgCard);
    cfgLay->setContentsMargins(14, 12, 14, 12);
    cfgLay->addWidget(label(tr("Configuration Files"), "section"));
    detailConfigsLayout_ = new QVBoxLayout;
    cfgLay->addLayout(detailConfigsLayout_);
    dl->addWidget(cfgCard);

    auto *depsCard = panel("card");
    auto *depLay = new QVBoxLayout(depsCard);
    depLay->setContentsMargins(14, 12, 14, 12);
    depLay->setSpacing(8);
    depLay->addWidget(label(tr("Dependency Graph"), "section"));
    detailGraphWidget_ = new content::DependencyGraphWidget;
    depLay->addWidget(detailGraphWidget_);
    detailDepsText_ = new QPlainTextEdit;
    detailDepsText_->setReadOnly(true);
    detailDepsText_->setMaximumHeight(105);
    depLay->addWidget(detailDepsText_);
    dl->addWidget(depsCard);

    detailAdvancedSection_ = new ExpandableSection(tr("Advanced technical details (UUIDs, SHA-256, paths)"), false);
    detailAdvancedText_ = new QPlainTextEdit;
    detailAdvancedText_->setReadOnly(true);
    detailAdvancedText_->setMaximumHeight(150);
    detailAdvancedSection_->bodyLayout()->addWidget(detailAdvancedText_);
    dl->addWidget(detailAdvancedSection_);
    dl->addStretch();

    detailScroll->setWidget(detailBody);
    detailOuter->addWidget(detailScroll, 1);
    pageStack_->addWidget(detailView_);

    if (inventory_) {
        connect(inventory_, &content::ContentInventoryService::snapshotStarted, this, [this](const QString &serverId) {
            auto *active = manager_.active();
            if (syntheticMode_ || !active || active->definition().id != serverId)
                return;
            if (loadedServerId_ != serverId)
                setBusy(true, tr("Scanning %1…").arg(active->definition().name));
        });
        connect(inventory_, &content::ContentInventoryService::snapshotReady, this, [this](const QString &serverId, quint64) {
            auto *active = manager_.active();
            if (syntheticMode_ || !active || active->definition().id != serverId)
                return;
            if (const auto *snap = inventory_->cached(serverId))
                applyInventorySnapshot(*snap);
        });
    } else {
        // Debounced live directory watcher (only when running standalone without shared ContentInventoryService)
        watcherDebounce_.setSingleShot(true);
        watcherDebounce_.setInterval(500);
        connect(&watcherDebounce_, &QTimer::timeout, this, [this] {
            if (isVisible() && !busy_ && !syntheticMode_)
                refresh(true);
        });
        connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
            watcherDebounce_.start();
        });
    }

    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        selectedBulkIds_.clear();
        syntheticMode_ = false;
        lastRenderSignature_.clear();
        if (pageStack_->currentWidget() == detailView_)
            pageStack_->setCurrentWidget(catalogView_);
        if (isVisible()) { syncWatcher(); refresh(false); }
    });
    connect(&manager_, &ServerManager::changed, this, [this] {
        if (isVisible() && !syntheticMode_) {
            if (inventory_) {
                if (auto *active = manager_.active())
                    inventory_->invalidate(active->definition().id);
            }
            refresh(true);
        }
    });
}

void ContentPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    lastRenderSignature_.clear();
    for (auto *b : buttons_) if (b) b->setAppearance(theme, animated);
    if (emptyState_) emptyState_->setAppearance(theme, animated);
    if (detailOriginBadge_) detailOriginBadge_->setAppearance(theme);
    if (detailCompatBadge_) detailCompatBadge_->setAppearance(theme);
    if (detailStateBadge_) detailStateBadge_->setAppearance(theme);
    if (detailNotice_) detailNotice_->setAppearance(theme, animated);
    if (detailGraphWidget_) detailGraphWidget_->setAppearance(theme);
    if (detailAdvancedSection_) detailAdvancedSection_->setAppearance(theme);
    if (!filteredIndices_.isEmpty()) rebuildCards();
}

void ContentPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    syncWatcher();
    if (!syntheticMode_)
        refresh(false);
}

void ContentPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    if (!watcher_.directories().isEmpty())
        watcher_.removePaths(watcher_.directories());
}

void ContentPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int nextCols = responsiveColumns();
    if (nextCols != columns_ && !filteredIndices_.isEmpty())
        rebuildCards();
}

void ContentPage::syncWatcher()
{
    if (!watcher_.directories().isEmpty())
        watcher_.removePaths(watcher_.directories());
    if (inventory_)
        return;
    const auto *active = manager_.active();
    if (!active || !isVisible()) return;
    const QDir base(active->definition().directory);
    QStringList dirs;
    for (const auto &rel : packs_ ? QStringList{"behavior_packs", "resource_packs", "worlds"}
                                  : QStringList{"plugins", "mods"}) {
        const QString p = base.filePath(rel);
        if (QFileInfo(p).isDir()) dirs.append(p);
    }
    if (!dirs.isEmpty()) watcher_.addPaths(dirs);
}

void ContentPage::selectWorld(const QString &world)
{
    preferredWorld_ = world;
    if (const int index = world_->findText(world); index >= 0) {
        world_->setCurrentIndex(index);
        preferredWorld_.clear();
        applyFiltersAndRender();
    }
}

bool ContentPage::displayingMods() const
{
    const auto *active = manager_.active();
    return !packs_ && active && !active->definition().leviLamina.isEmpty();
}

int ContentPage::responsiveColumns() const
{
    const int w = cardsScroll_ && cardsScroll_->viewport() ? cardsScroll_->viewport()->width() : width();
    if (w >= 1120) return 3;
    if (w >= 640) return 2;
    return 1;
}

int ContentPage::visibleCardCount() const
{
    int count = cardsGrid_ ? cardsGrid_->count() : 0;
    if (builtinGrid_) count += builtinGrid_->count();
    return count;
}

int ContentPage::filteredItemCount() const { return filteredIndices_.size(); }
bool ContentPage::inDetailView() const { return pageStack_ && pageStack_->currentWidget() == detailView_; }
bool ContentPage::showingBuiltinPacks() const { return showBuiltinCheck_ && showBuiltinCheck_->isChecked(); }

void ContentPage::setShowBuiltinPacks(bool show)
{
    if (showBuiltinCheck_) showBuiltinCheck_->setChecked(show);
}

void ContentPage::setCompactTableMode(bool tableMode)
{
    tableMode_ = tableMode;
    cardsScroll_->setVisible(!tableMode);
    table_->setVisible(tableMode);
    if (viewModeBtn_ && viewModeBtn_->isChecked() != tableMode)
        viewModeBtn_->setChecked(tableMode);
    updateTable();
}

void ContentPage::setBusy(bool busy, const QString &status)
{
    busy_ = busy;
    status_->setText(status);
    for (auto *b : buttons_) if (b) b->setEnabled(!busy);
    if (!packs_) {
        const bool mods = displayingMods();
        heading_->setText(mods ? tr("Mods") : tr("Plugins & Mods"));
        for (auto *a : endstoneActions_) if (a) a->setVisible(!mods);
        if (lipUpdate_) lipUpdate_->setVisible(mods);
        if (lipInstall_) lipInstall_->setVisible(mods);
        setAcceptDrops(!mods);
    }
}

void ContentPage::applyInventorySnapshot(const content::ServerInventorySnapshot &res)
{
    auto *current = manager_.active();
    if (syntheticMode_ || !current || current->definition().id != res.serverId)
        return;

    const auto &def = current->definition();
    scanGeneration_ = res.generation;
    loadedServerId_ = res.serverId;
    rawAddons_ = res.packs;
    classifiedAddons_ = res.classifiedPacks;
    addonGroups_ = res.addonGroups;
    worldsData_ = res.worldsData;
    plugins_ = res.plugins;
    pluginConfigFiles_ = res.pluginConfigFiles;
    receipts_ = res.receipts;
    worlds_ = res.worlds;
    lastRenderSignature_.clear();

    if (packs_) {
        const auto selWorld = preferredWorld_.isEmpty() ? world_->currentText() : preferredWorld_;
        preferredWorld_.clear();
        const QSignalBlocker blocking(world_);
        world_->clear();
        world_->addItems(worlds_);
        const auto fallback = readServerProperties(def.directory).value("level-name");
        world_->setCurrentIndex(qMax(0, qMax(world_->findText(selWorld), selWorld.isEmpty() ? world_->findText(fallback) : -1)));
    }

    applyFiltersAndRender();
    setBusy(false, displayingMods()
        ? tr("%1 · %2 mod manifests · Lip managed").arg(def.name).arg(plugins_.size())
        : packs_
            ? tr("%1 · %2 custom add-ons (%3 protected built-in hidden by default)")
                .arg(def.name).arg(addonCounts_.custom + addonCounts_.unverified + addonCounts_.issues).arg(addonCounts_.builtin)
            : tr("%1 · %2 packages · %3").arg(def.name).arg(plugins_.size())
                .arg(current->running() ? tr("Restart may be needed for disk changes") : tr("Offline changes apply on the next launch")));
}

void ContentPage::refresh(bool force)
{
    if (syntheticMode_) return;
    auto *active = manager_.active();
    if (!active) {
        loadedServerId_.clear();
        rawAddons_.clear(); classifiedAddons_.clear(); addonGroups_.clear();
        worldsData_.clear(); plugins_.clear(); pluginConfigFiles_.clear();
        receipts_.clear(); worlds_.clear(); lastRenderSignature_.clear();
        applyFiltersAndRender();
        setBusy(false, tr("Select a managed server."));
        return;
    }

    const auto def = active->definition();
    const QJsonArray companionPlugins = active->companion().supports("plugins") ? active->companion().plugins() : QJsonArray{};

    if (inventory_) {
        if (force)
            inventory_->invalidate(def.id);

        if (const auto *cached = inventory_->cached(def.id)) {
            if (loadedServerId_ != def.id || scanGeneration_ != cached->generation)
                applyInventorySnapshot(*cached);
            if (!force && inventory_->isFresh(def.id))
                return;
        } else if (loadedServerId_ != def.id) {
            rawAddons_.clear(); classifiedAddons_.clear(); addonGroups_.clear();
            worldsData_.clear(); plugins_.clear(); pluginConfigFiles_.clear();
            receipts_.clear(); worlds_.clear(); lastRenderSignature_.clear();
            applyFiltersAndRender();
            setBusy(true, tr("Scanning %1…").arg(def.name));
        }

        inventory_->requestRefresh(def, companionPlugins, force);
        return;
    }

    if (busy_) { rescan_ = true; return; }
    const quint64 gen = ++scanGeneration_;
    const QString cacheDir = content::ContentInventoryService::defaultCacheDirectory();
    setBusy(true, tr("Scanning %1…").arg(def.name));

    runAsync(this, [def, companionPlugins, cacheDir, packs = packs_, gen] {
        Q_UNUSED(cacheDir);
        ScannedInventory out;
        out.generation = gen;
        out.serverId = def.id;
        out.receipts = content::loadProvenanceReceipts(def.directory);

        if (packs) {
            out.packs = content::installedPacks(def);
            out.worlds = content::listWorlds(def.directory);
            for (const auto &w : out.worlds)
                out.worldsData.insert(w, content::worldPacks(def.directory, w));
            content::reconcileProvenanceReceipts(def, out.packs, {});
            out.receipts = content::loadProvenanceReceipts(def.directory);
            out.classified = content::classifyPacks(def, out.packs, out.receipts, out.worldsData);
            out.groups = content::groupRelatedPacks(out.classified);
        } else {
            out.plugins = content::installedPlugins(def, companionPlugins);
            content::reconcileProvenanceReceipts(def, {}, out.plugins);
            out.receipts = content::loadProvenanceReceipts(def.directory);
        }
        return out;
    }, [this, def](const ScannedInventory &res) {
        auto *current = manager_.active();
        // Drop stale scan results cleanly when the user switched servers mid-scan
        if (syntheticMode_ || !current || current->definition().id != res.serverId || res.generation != scanGeneration_) {
            setBusy(false, {});
            if (!syntheticMode_ && current && rescan_) { rescan_ = false; refresh(true); }
            return;
        }
        if (rescan_) { rescan_ = false; setBusy(false, {}); refresh(true); return; }

        loadedServerId_ = res.serverId;
        rawAddons_ = res.packs;
        classifiedAddons_ = res.classified;
        addonGroups_ = res.groups;
        worldsData_ = res.worldsData;
        plugins_ = res.plugins;
        pluginConfigFiles_.clear();
        for (const auto &p : plugins_)
            pluginConfigFiles_.insert(p.path, content::detectPluginConfigFiles(def, p));
        receipts_ = res.receipts;
        worlds_ = res.worlds;
        lastRenderSignature_.clear();

        if (packs_) {
            const auto selWorld = preferredWorld_.isEmpty() ? world_->currentText() : preferredWorld_;
            preferredWorld_.clear();
            const QSignalBlocker blocking(world_);
            world_->clear();
            world_->addItems(worlds_);
            const auto fallback = readServerProperties(def.directory).value("level-name");
            world_->setCurrentIndex(qMax(0, qMax(world_->findText(selWorld), selWorld.isEmpty() ? world_->findText(fallback) : -1)));
        }

        applyFiltersAndRender();
        setBusy(false, displayingMods()
            ? tr("%1 · %2 mod manifests · Lip managed").arg(def.name).arg(plugins_.size())
            : packs_
                ? tr("%1 · %2 custom add-ons (%3 protected built-in hidden by default)")
                    .arg(def.name).arg(addonCounts_.custom + addonCounts_.unverified + addonCounts_.issues).arg(addonCounts_.builtin)
                : tr("%1 · %2 packages · %3").arg(def.name).arg(plugins_.size())
                    .arg(current->running() ? tr("Restart may be needed for disk changes") : tr("Offline changes apply on the next launch")));
    });
}

void ContentPage::renderSyntheticInventoryForTesting(int count)
{
    syntheticMode_ = true;
    ++scanGeneration_;
    rescan_ = false;
    busy_ = false;
    lastRenderSignature_.clear();
    pluginConfigFiles_.clear();
    const QString selectedWorld = world_ ? world_->currentText() : QString{};
    rawAddons_.clear();
    classifiedAddons_.clear();
    addonGroups_.clear();
    plugins_.clear();

    if (packs_) {
        for (int i = 0; i < count; ++i) {
            content::AddonGroup g;
            g.id = QStringLiteral("syn-addon-%1").arg(i);
            g.title = QStringLiteral("Synthetic Add-on %1").arg(i, 4, 10, QLatin1Char('0'));
            g.description = QStringLiteral("Normalized inventory benchmark fixture #%1").arg(i);
            g.version = QStringLiteral("1.0.%1").arg(i % 20);
            g.hasBehavior = true;
            g.hasResource = (i % 3 == 0);
            g.origin = (i % 10 == 0) ? content::ContentOrigin::VerifiedBuiltinBds
                : (i % 7 == 0) ? content::ContentOrigin::MarketplaceInstalled : content::ContentOrigin::ManuallyInstalled;
            g.protectedBuiltin = (g.origin == content::ContentOrigin::VerifiedBuiltinBds);
            g.summaryStatus = QStringLiteral("Checks Passed");
            content::ClassifiedPack cp;
            cp.pack.kind = content::PackKind::Behavior;
            cp.pack.name = g.title;
            cp.pack.uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
            cp.pack.version = g.version;
            cp.origin = g.origin;
            cp.protectedBuiltin = g.protectedBuiltin;
            g.components.append(cp);
            addonGroups_.append(std::move(g));
        }
        Q_UNUSED(selectedWorld);
    } else {
        for (int i = 0; i < count; ++i) {
            content::PluginInfo p;
            p.name = QStringLiteral("synthetic_plugin_%1").arg(i, 4, 10, QLatin1Char('0'));
            p.version = QStringLiteral("1.0.%1").arg(i % 30);
            p.author = QStringLiteral("Benchmark Author");
            p.description = QStringLiteral("Normalized plugin inventory record #%1").arg(i);
            p.type = (i % 4 == 0) ? QStringLiteral("Endstone Python wheel") : QStringLiteral("Endstone Python plugin");
            p.status = (i % 5 == 0) ? QStringLiteral("Disabled") : QStringLiteral("Enabled on disk");
            p.compatibility = QStringLiteral("Checks Passed");
            p.disabled = (i % 5 == 0);
            p.size = 1024 * (1 + (i % 64));
            plugins_.append(std::move(p));
        }
    }
    currentPage_ = 0;
    applyFiltersAndRender();
    setBusy(false, tr("Showing %1 normalized records").arg(count));
}

void ContentPage::applyFiltersAndRender()
{
    filteredIndices_.clear();
    const QString query = searchEdit_ ? searchEdit_->text().trimmed().toCaseFolded() : QString{};
    const QString worldName = world_ ? world_->currentText() : QString{};
    const int fIdx = filter_ ? filter_->currentIndex() : 0;
    const int oIdx = originFilter_ ? originFilter_->currentIndex() : 0;
    const int kIdx = kind_ ? kind_->currentIndex() : 0;
    const int cIdx = compatibility_ ? compatibility_->currentIndex() : 0;
    const int sortIdx = sortCombo_ ? sortCombo_->currentIndex() : 0;
    const bool showBuiltin = packs_ && showBuiltinCheck_ && showBuiltinCheck_->isChecked();

    if (packs_) {
        addonCounts_ = content::computeInventoryCounts(addonGroups_, worldName);
        if (countsSummary_) {
            QStringList parts{
                tr("%1 custom").arg(addonCounts_.custom),
                tr("%1 active").arg(addonCounts_.active),
                tr("%1 inactive").arg(addonCounts_.inactive),
                tr("%1 with issues").arg(addonCounts_.issues)
            };
            if (addonCounts_.unverified > 0) parts << tr("%1 unverified").arg(addonCounts_.unverified);
            if (addonCounts_.builtin > 0)
                parts << (showBuiltin ? tr("%1 built-in shown").arg(addonCounts_.builtin)
                                      : tr("%1 built-in hidden").arg(addonCounts_.builtin));
            countsSummary_->setText(parts.join(QStringLiteral(" · ")));
        }

        for (int i = 0; i < addonGroups_.size(); ++i) {
            const auto &g = addonGroups_[i];
            if (g.origin == content::ContentOrigin::VerifiedBuiltinBds && !showBuiltin)
                continue;

            if (!query.isEmpty()) {
                bool matched = g.title.toCaseFolded().contains(query)
                    || g.description.toCaseFolded().contains(query)
                    || g.version.toCaseFolded().contains(query)
                    || g.id.toCaseFolded().contains(query);
                if (!matched) {
                    for (const auto &c : g.components)
                        if (c.pack.uuid.toCaseFolded().contains(query) || c.pack.path.toCaseFolded().contains(query))
                            { matched = true; break; }
                }
                if (!matched) continue;
            }

            const bool activeInWorld = worldName.isEmpty() ? !g.activeWorlds.isEmpty() : g.activeWorlds.contains(worldName);
            if (g.origin != content::ContentOrigin::VerifiedBuiltinBds) {
                if (fIdx == 1 && !activeInWorld) continue;
                if (fIdx == 2 && activeInWorld) continue;
                if (fIdx == 3 && !g.hasScripts) continue;

                if (oIdx == 1 && g.origin != content::ContentOrigin::MarketplaceInstalled) continue;
                if (oIdx == 2 && g.origin != content::ContentOrigin::ManagerInstalled) continue;
                if (oIdx == 3 && g.origin != content::ContentOrigin::ManuallyInstalled) continue;
                if (oIdx == 4 && g.origin != content::ContentOrigin::WorldLocalCustom) continue;
                if (oIdx == 5 && g.origin != content::ContentOrigin::UnverifiedOrigin) continue;
                if (oIdx == 6 && g.origin != content::ContentOrigin::InvalidOrConflicting) continue;
            }

            if (kIdx == 1 && !g.hasBehavior) continue;
            if (kIdx == 2 && !g.hasResource) continue;
            if (kIdx == 3 && !(g.hasBehavior && g.hasResource)) continue;
            if (cIdx > 0 && compatibility_->currentText() != g.summaryStatus) continue;

            filteredIndices_.append(i);
        }

        std::stable_sort(filteredIndices_.begin(), filteredIndices_.end(), [&](int a, int b) {
            const auto &ga = addonGroups_[a];
            const auto &gb = addonGroups_[b];
            if (sortIdx == 1) return ga.summaryStatus.localeAwareCompare(gb.summaryStatus) < 0;
            if (sortIdx == 2) return QVersionNumber::fromString(ga.version) > QVersionNumber::fromString(gb.version);
            if (sortIdx == 3) return ga.totalBytes > gb.totalBytes;
            if (sortIdx == 4) return ga.installedAt > gb.installedAt;
            return ga.title.localeAwareCompare(gb.title) < 0;
        });
    } else {
        for (int i = 0; i < plugins_.size(); ++i) {
            const auto &p = plugins_[i];
            if (!query.isEmpty()) {
                const bool m = p.name.toCaseFolded().contains(query) || p.author.toCaseFolded().contains(query)
                    || p.description.toCaseFolded().contains(query) || p.version.toCaseFolded().contains(query)
                    || p.path.toCaseFolded().contains(query) || p.packageId.toCaseFolded().contains(query);
                if (!m) continue;
            }
            const bool runtimeLoaded = p.status.contains("Loaded", Qt::CaseInsensitive);
            const bool hasUpdate = false;
            if (fIdx == 1 && p.disabled) continue;
            if (fIdx == 2 && !runtimeLoaded) continue;
            if (fIdx == 3 && !p.disabled) continue;
            if (fIdx == 4 && !hasUpdate) continue;

            const bool hasIssue = !p.error.isEmpty() || !p.warnings.isEmpty();
            if (cIdx == 1 && hasIssue) continue;
            if (cIdx == 2 && !hasIssue) continue;
            if (cIdx == 3 && !p.protectedPlugin) continue;

            filteredIndices_.append(i);
        }

        std::stable_sort(filteredIndices_.begin(), filteredIndices_.end(), [&](int a, int b) {
            const auto &pa = plugins_[a];
            const auto &pb = plugins_[b];
            if (sortIdx == 1) return pa.status.localeAwareCompare(pb.status) < 0;
            if (sortIdx == 2) return QVersionNumber::fromString(pa.version) > QVersionNumber::fromString(pb.version);
            if (sortIdx == 3) return pa.size > pb.size;
            return pa.name.localeAwareCompare(pb.name) < 0;
        });
    }

    if (bulkCountLabel_)
        bulkCountLabel_->setText(tr("%1 items selected").arg(selectedBulkIds_.size()));

    rebuildCards();
    if (tableMode_) updateTable();
}

void ContentPage::rebuildCards()
{
    auto *server = manager_.active();
    const ServerDefinition def = server ? server->definition() : ServerDefinition{};
    const QString selectedWorld = world_ ? world_->currentText() : QString{};
    const bool companionConnected = server && server->companion().state() == CompanionConnection::State::Connected;
    const bool mods = displayingMods();
    const int targetCols = responsiveColumns();

    const QString renderSig = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12")
        .arg(loadedServerId_)
        .arg(scanGeneration_)
        .arg(syntheticMode_ ? addonGroups_.size() + plugins_.size() : 0)
        .arg(currentPage_)
        .arg(targetCols)
        .arg(bulkMode_ ? 1 : 0)
        .arg(companionConnected ? 1 : 0)
        .arg(mods ? 1 : 0)
        .arg(selectedWorld)
        .arg(filteredIndices_.size())
        .arg(theme_.background.rgb(), 0, 16)
        .arg(theme_.accent.rgb(), 0, 16)
        + QStringLiteral("|%1|%2|%3|%4|%5|%6|%7")
            .arg(searchEdit_ ? searchEdit_->text() : QString{})
            .arg(filter_ ? filter_->currentIndex() : 0)
            .arg(originFilter_ ? originFilter_->currentIndex() : 0)
            .arg(kind_ ? kind_->currentIndex() : 0)
            .arg(compatibility_ ? compatibility_->currentIndex() : 0)
            .arg(sortCombo_ ? sortCombo_->currentIndex() : 0)
            .arg(packs_ && showBuiltinCheck_ && showBuiltinCheck_->isChecked() ? 1 : 0);
    if (!renderSig.isEmpty() && renderSig == lastRenderSignature_)
        return;
    lastRenderSignature_ = renderSig;

    cardsHost_->setUpdatesEnabled(false);

    const auto clearGrid = [](QGridLayout *grid) {
        while (QLayoutItem *child = grid->takeAt(0)) {
            if (auto *w = child->widget()) {
                w->hide();
                w->deleteLater();
            }
            delete child;
        }
    };
    clearGrid(cardsGrid_);
    clearGrid(builtinGrid_);

    QList<int> primaryIndices;
    QList<int> builtinIndices;
    if (packs_) {
        for (int idx : filteredIndices_) {
            if (addonGroups_[idx].origin == content::ContentOrigin::VerifiedBuiltinBds)
                builtinIndices.append(idx);
            else
                primaryIndices.append(idx);
        }
    } else {
        primaryIndices = filteredIndices_;
    }

    // Strict 24-card pagination ceiling across total visible cards
    const int total = filteredIndices_.size();
    const int totalPages = qMax(1, (total + 23) / 24);
    if (currentPage_ >= totalPages) currentPage_ = totalPages - 1;
    const int start = currentPage_ * 24;
    const int end = qMin(total, start + 24);

    if (pageLabel_) pageLabel_->setText(tr("Page %1 of %2").arg(currentPage_ + 1).arg(totalPages));
    if (prevPageBtn_) prevPageBtn_->setEnabled(currentPage_ > 0);
    if (nextPageBtn_) nextPageBtn_->setEnabled(end < total);

    const bool hasAnyVisible = (start < end);
    emptyState_->setVisible(!hasAnyVisible && (!packs_ || builtinIndices.isEmpty()));
    builtinHeaderWidget_->setVisible(false);

    if (!hasAnyVisible) {
        cardsHost_->setMinimumHeight(0);
        cardsHost_->updateGeometry();
        cardsHost_->setUpdatesEnabled(true);
        return;
    }

    columns_ = targetCols;

    int primarySlot = 0;
    int builtinSlot = 0;

    for (int pos = start; pos < end; ++pos) {
        const int idx = filteredIndices_[pos];
        const bool isBuiltinCard = packs_ && addonGroups_[idx].origin == content::ContentOrigin::VerifiedBuiltinBds;

        auto *card = new QFrame(cardsHost_);
        card->setObjectName("marketplaceCard");
        card->setProperty("marketplaceCard", true);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        card->setMinimumHeight(192);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 12, 14, 12);
        cl->setSpacing(8);

        if (packs_) {
            const auto &g = addonGroups_[idx];
            auto *head = new QHBoxLayout;
            head->setSpacing(10);

            if (bulkMode_ && !g.protectedBuiltin) {
                auto *chk = new QCheckBox(card);
                chk->setChecked(selectedBulkIds_.contains(g.id));
                chk->setAccessibleName(tr("Select %1").arg(g.title));
                connect(chk, &QCheckBox::toggled, this, [this, id = g.id](bool checked) {
                    if (checked) selectedBulkIds_.insert(id);
                    else selectedBulkIds_.remove(id);
                    if (bulkCountLabel_) bulkCountLabel_->setText(tr("%1 items selected").arg(selectedBulkIds_.size()));
                });
                head->addWidget(chk, 0, Qt::AlignTop);
            }

            auto *icon = label({}, nullptr, card);
            icon->setFixedSize(40, 40);
            icon->setAlignment(Qt::AlignCenter);
            icon->setPixmap(interfaceIcon("addons", theme_.accent).pixmap(QSize(26, 26), devicePixelRatioF()));
            head->addWidget(icon, 0, Qt::AlignTop);

            auto *metaCol = new QVBoxLayout;
            metaCol->setSpacing(2);
            auto *titleLbl = label(g.title, "section", card);
            titleLbl->setWordWrap(true);
            metaCol->addWidget(titleLbl);
            const QString typeStr = (g.hasBehavior && g.hasResource)
                ? tr("Combined Behavior + Resource (%1 packs)").arg(g.components.size())
                : g.hasBehavior ? tr("Behavior pack") : g.hasResource ? tr("Resource pack") : tr("Unsupported pack");
            metaCol->addWidget(label(g.version.isEmpty() ? typeStr : QStringLiteral("%1 · v%2").arg(typeStr, g.version), "caption", card));
            head->addLayout(metaCol, 1);
            cl->addLayout(head);

            if (!g.description.isEmpty()) {
                auto *desc = label(g.description.left(140), "caption", card);
                desc->setWordWrap(true);
                cl->addWidget(desc);
            }

            auto *badges = new QHBoxLayout;
            badges->setSpacing(5);
            auto *originBadge = new StatusBadge(content::originLabel(g.origin), originTone(g.origin), card);
            originBadge->setAppearance(theme_);
            badges->addWidget(originBadge);

            auto *compatBadge = new StatusBadge(g.summaryStatus, compatToneFromText(g.summaryStatus, g.origin == content::ContentOrigin::InvalidOrConflicting), card);
            compatBadge->setAppearance(theme_);
            badges->addWidget(compatBadge);

            const bool activeHere = selectedWorld.isEmpty() ? !g.activeWorlds.isEmpty() : g.activeWorlds.contains(selectedWorld);
            if (!g.protectedBuiltin) {
                auto *worldBadge = new StatusBadge(activeHere ? tr("Active") : tr("Inactive"), activeHere ? NoticeTone::Accent : NoticeTone::Muted, card);
                worldBadge->setAppearance(theme_);
                badges->addWidget(worldBadge);
            } else {
                auto *protBadge = new StatusBadge(tr("Protected BDS"), NoticeTone::Muted, card);
                protBadge->setAppearance(theme_);
                badges->addWidget(protBadge);
            }
            if (g.hasScripts) {
                auto *scr = new StatusBadge(tr("Scripts"), NoticeTone::Info, card);
                scr->setAppearance(theme_);
                badges->addWidget(scr);
            }
            badges->addStretch();
            cl->addLayout(badges);

            QStringList infoLine;
            if (!g.activeWorlds.isEmpty()) infoLine << tr("Worlds: %1").arg(g.activeWorlds.join(", "));
            if (g.totalBytes > 0) infoLine << formatBytes(quint64(g.totalBytes));
            if (!infoLine.isEmpty()) cl->addWidget(label(infoLine.join(QStringLiteral(" · ")), "muted", card));

            auto *actions = new QHBoxLayout;
            actions->setSpacing(6);
            auto *detBtn = new ActionButton(tr("View Details"), "search");
            detBtn->setAppearance(theme_, animated_);
            connect(detBtn, &QPushButton::clicked, this, [this, idx] { openDetails(idx); });
            actions->addStretch();
            actions->addWidget(detBtn);

            if (g.origin == content::ContentOrigin::UnverifiedOrigin) {
                auto *confirmBtn = new ActionButton(tr("Confirm as custom"), "plugins", true);
                confirmBtn->setAppearance(theme_, animated_);
                connect(confirmBtn, &QPushButton::clicked, this, [this, g] { confirmUnverifiedGroup(g); });
                actions->addWidget(confirmBtn);
            } else if (!g.protectedBuiltin) {
                auto *toggleBtn = new ActionButton(activeHere ? tr("Deactivate") : tr("Activate"),
                    activeHere ? "stop" : "start", !activeHere);
                toggleBtn->setAppearance(theme_, animated_);
                connect(toggleBtn, &QPushButton::clicked, this, [this, g, activeHere] { togglePackActivation(g, !activeHere); });
                actions->addWidget(toggleBtn);
            }
            cl->addLayout(actions);
        } else {
            const auto &p = plugins_[idx];
            const bool optimizer = isOptimizerPlugin(p);
            const bool companion = p.protectedPlugin;
            const QString idKey = p.packageId.isEmpty() ? content::pluginIdentity(p.name) : p.packageId;
            const QString updateVer;
            const QStringList cfgFiles = pluginConfigFiles_.contains(p.path)
                ? pluginConfigFiles_.value(p.path)
                : ((syntheticMode_ || def.directory.isEmpty()) ? QStringList{} : content::detectPluginConfigFiles(def, p));

            auto *head = new QHBoxLayout;
            head->setSpacing(10);
            if (bulkMode_ && !companion) {
                auto *chk = new QCheckBox(card);
                chk->setChecked(selectedBulkIds_.contains(p.path));
                chk->setAccessibleName(tr("Select %1").arg(p.name));
                connect(chk, &QCheckBox::toggled, this, [this, path = p.path](bool checked) {
                    if (checked) selectedBulkIds_.insert(path);
                    else selectedBulkIds_.remove(path);
                    if (bulkCountLabel_) bulkCountLabel_->setText(tr("%1 items selected").arg(selectedBulkIds_.size()));
                });
                head->addWidget(chk, 0, Qt::AlignTop);
            }

            auto *icon = label({}, nullptr, card);
            icon->setFixedSize(40, 40);
            icon->setAlignment(Qt::AlignCenter);
            const QPixmap fallback = interfaceIcon(optimizer ? "performance" : "plugins", theme_.accent).pixmap(QSize(26, 26), devicePixelRatioF());
            applyGithubModIcon(icon, githubOwnerForPlugin(p), 34, fallback);
            head->addWidget(icon, 0, Qt::AlignTop);

            auto *metaCol = new QVBoxLayout;
            metaCol->setSpacing(2);
            auto *titleLbl = label(p.name, "section", card);
            titleLbl->setWordWrap(true);
            metaCol->addWidget(titleLbl);
            const QString auth = p.author.isEmpty() ? p.type : QStringLiteral("%1 · %2").arg(p.author, p.type);
            metaCol->addWidget(label(p.version.isEmpty() ? auth : QStringLiteral("%1 · v%2").arg(auth, p.version), "caption", card));
            head->addLayout(metaCol, 1);
            cl->addLayout(head);

            if (!p.description.isEmpty()) {
                auto *desc = label(p.description.left(140), "caption", card);
                desc->setWordWrap(true);
                cl->addWidget(desc);
            }

            auto *badges = new QHBoxLayout;
            badges->setSpacing(5);
            const bool runtimeLoaded = p.status.contains("Loaded", Qt::CaseInsensitive);
            QString stateStr = p.disabled ? tr("Disabled on disk")
                : runtimeLoaded ? tr("Loaded at runtime")
                : tr("Enabled on disk (not loaded)");
            NoticeTone stTone = p.disabled ? NoticeTone::Muted : runtimeLoaded ? NoticeTone::Accent : NoticeTone::Info;
            if (companion) {
                auto *activeSrv = manager_.active();
                const auto srvState = activeSrv ? activeSrv->state() : ServerProcess::State::Offline;
                const auto cState = activeSrv ? activeSrv->companion().state() : CompanionConnection::State::NotInstalled;
                if (companionConnected) {
                    stateStr = tr("Companion Connected");
                    stTone = NoticeTone::Accent;
                } else if (srvState == ServerProcess::State::Starting || srvState == ServerProcess::State::Restarting
                           || cState == CompanionConnection::State::Waiting
                           || cState == CompanionConnection::State::Connecting
                           || cState == CompanionConnection::State::Authenticating) {
                    stateStr = tr("Companion Connecting…");
                    stTone = NoticeTone::Info;
                } else if (srvState == ServerProcess::State::Online) {
                    stateStr = tr("Companion Offline (Click Retry)");
                    stTone = NoticeTone::Warning;
                } else {
                    stateStr = tr("Bridge DLL Ready (Server Offline)");
                    stTone = NoticeTone::Muted;
                }
            }
            auto *stBadge = new StatusBadge(stateStr, stTone, card);
            stBadge->setAppearance(theme_);
            badges->addWidget(stBadge);

            const QString compatText = p.error.isEmpty() ? p.compatibility : tr("Incompatible");
            auto *compatBadge = new StatusBadge(compatText, compatToneFromText(compatText, !p.error.isEmpty()), card);
            compatBadge->setAppearance(theme_);
            badges->addWidget(compatBadge);

            if (companion) {
                auto *prot = new StatusBadge(tr("Protected"), NoticeTone::Muted, card);
                prot->setAppearance(theme_);
                badges->addWidget(prot);
            }
            if (!updateVer.isEmpty()) {
                auto *upd = new StatusBadge(tr("Update %1").arg(updateVer), NoticeTone::Warning, card);
                upd->setAppearance(theme_);
                badges->addWidget(upd);
            }
            if (!p.warnings.isEmpty()) {
                auto *warn = new StatusBadge(tr("%1 warning(s)").arg(p.warnings.size()), NoticeTone::Warning, card);
                warn->setAppearance(theme_);
                badges->addWidget(warn);
            }
            badges->addStretch();
            cl->addLayout(badges);

            QStringList infoParts;
            if (!p.api.isEmpty()) infoParts << tr("API %1").arg(p.api);
            if (!p.packageId.isEmpty()) infoParts << p.packageId;
            if (p.size > 0) infoParts << formatBytes(quint64(p.size));
            if (!cfgFiles.isEmpty()) infoParts << tr("%1 config file(s)").arg(cfgFiles.size());
            if (!infoParts.isEmpty()) cl->addWidget(label(infoParts.join(QStringLiteral(" · ")), "muted", card));

            auto *actions = new QHBoxLayout;
            actions->setSpacing(6);
            auto *detBtn = new ActionButton(tr("View Details"), "search");
            detBtn->setAppearance(theme_, animated_);
            connect(detBtn, &QPushButton::clicked, this, [this, idx] { openDetails(idx); });
            actions->addStretch();
            actions->addWidget(detBtn);

            if (companion) {
                const bool autoOn = QSettings().value(QStringLiteral("companion/autoConnect"), true).toBool();
                auto *toggleBtn = new ActionButton(autoOn ? tr("Turn Off") : tr("Turn On"), autoOn ? "stop" : "start", !autoOn);
                toggleBtn->setObjectName(QStringLiteral("companionCardToggleBtn"));
                toggleBtn->setAppearance(theme_, animated_);
                connect(toggleBtn, &QPushButton::clicked, this, [this, autoOn] {
                    QSettings().setValue(QStringLiteral("companion/autoConnect"), !autoOn);
                    if (!autoOn) {
                        if (auto *srv = manager_.active())
                            installBundledCompanionByDefault(*srv);
                    }
                    lastRenderSignature_.clear();
                    rebuildCards();
                    if (notify)
                        notify(!autoOn ? tr("Companion enabled (applies on next start/retry)") : tr("Companion disabled (applies on next start)"));
                });
                actions->addWidget(toggleBtn);

                auto *settingsBtn = new ActionButton(tr("Settings…"), "settings");
                settingsBtn->setObjectName(QStringLiteral("companionCardSettingsBtn"));
                settingsBtn->setAppearance(theme_, animated_);
                connect(settingsBtn, &QPushButton::clicked, this, [this] {
                    if (openCompanionSettings) openCompanionSettings();
                });
                actions->addWidget(settingsBtn);

                if (autoOn && !companionConnected) {
                    auto *retryBtn = new ActionButton(tr("Retry"), "restart", true);
                    retryBtn->setAppearance(theme_, animated_);
                    connect(retryBtn, &QPushButton::clicked, this, [this] {
                        auto *srv = manager_.active();
                        if (!srv || !srv->running()) {
                            if (notify) notify(tr("Start the server first to connect Manager Companion."));
                            return;
                        }
                        if (!srv->companion().canRetry()) {
                            if (notify) notify(tr("Companion IPC was inactive at server start. Restart the server so Manager can pair with Endstone Manager Bridge."));
                            return;
                        }
                        if (retryCompanion) retryCompanion();
                        if (notify) notify(tr("Retrying Manager Companion connection…"));
                    });
                    actions->addWidget(retryBtn);
                }
            } else if (optimizer) {
                auto *optBtn = new ActionButton(tr("Optimization Center"), "performance", true);
                optBtn->setAppearance(theme_, animated_);
                connect(optBtn, &QPushButton::clicked, this, [this] {
                    if (openOptimization) openOptimization();
                    else if (openPerformance) openPerformance();
                });
                actions->addWidget(optBtn);
            } else if (mods) {
                auto *lipBtn = new ActionButton(tr("Lip Plan"), "files");
                lipBtn->setAppearance(theme_, animated_);
                connect(lipBtn, &QPushButton::clicked, this, [this, pkg = p.packageId] { showLipPlan(pkg); });
                actions->addWidget(lipBtn);
            } else {
                if (!cfgFiles.isEmpty()) {
                    auto *cfgBtn = new ActionButton(tr("Configure"), "configuration");
                    cfgBtn->setAppearance(theme_, animated_);
                    connect(cfgBtn, &QPushButton::clicked, this, [this, f = cfgFiles.first()] { openConfigEditor(f); });
                    actions->addWidget(cfgBtn);
                }
                auto *toggleBtn = new ActionButton(p.disabled ? tr("Enable") : tr("Disable"), p.disabled ? "start" : "stop", p.disabled);
                toggleBtn->setAppearance(theme_, animated_);
                connect(toggleBtn, &QPushButton::clicked, this, [this, p] { removePluginOrToggle(p, false); });
                actions->addWidget(toggleBtn);
            }
            cl->addLayout(actions);
        }

        if (isBuiltinCard) {
            builtinHeaderWidget_->setVisible(true);
            builtinGrid_->addWidget(card, builtinSlot / columns_, builtinSlot % columns_);
            ++builtinSlot;
        } else {
            cardsGrid_->addWidget(card, primarySlot / columns_, primarySlot % columns_);
            ++primarySlot;
        }
    }

    for (int c = 0; c < columns_; ++c) {
        cardsGrid_->setColumnStretch(c, 1);
        builtinGrid_->setColumnStretch(c, 1);
    }
    cardsGrid_->invalidate();
    builtinGrid_->invalidate();

    if (auto *hostLayout = cardsHost_->layout()) {
        hostLayout->invalidate();
        const int vpW = cardsScroll_->viewport() ? cardsScroll_->viewport()->width() : cardsHost_->width();
        const int targetW = qMax(320, vpW > 0 ? vpW : 900);
        const int minH = hostLayout->hasHeightForWidth()
            ? hostLayout->totalHeightForWidth(targetW)
            : hostLayout->totalMinimumSize().height();
        cardsHost_->setMinimumHeight(minH);
        if (cardsScroll_->viewport())
            cardsHost_->resize(targetW, qMax(cardsScroll_->viewport()->height(), minH));
        hostLayout->activate();
    }
    cardsHost_->updateGeometry();
    cardsHost_->setUpdatesEnabled(true);
}

void ContentPage::updateTable()
{
    model_->clear();
    model_->setHorizontalHeaderLabels(packs_
        ? QStringList{tr("Name"), tr("Version"), tr("Type"), tr("Origin"), tr("Compatibility"), tr("Active worlds")}
        : QStringList{tr("Name"), tr("Version"), tr("Type"), tr("Status"), tr("Compatibility")});
    for (int idx : filteredIndices_) {
        QList<QStandardItem *> items;
        if (packs_) {
            const auto &g = addonGroups_[idx];
            const QString t = (g.hasBehavior && g.hasResource) ? tr("BP+RP") : g.hasBehavior ? tr("Behavior") : tr("Resource");
            for (const auto &v : {g.title, g.version, t, content::originLabel(g.origin), g.summaryStatus,
                                  g.activeWorlds.isEmpty() ? QStringLiteral("—") : g.activeWorlds.join(", ")}) {
                auto *it = new QStandardItem(v);
                it->setData(idx, RowRole);
                items.append(it);
            }
        } else {
            const auto &p = plugins_[idx];
            for (const auto &v : {p.name, p.version, p.type, p.status, p.error.isEmpty() ? p.compatibility : tr("Incompatible")}) {
                auto *it = new QStandardItem(v);
                it->setData(idx, RowRole);
                items.append(it);
            }
        }
        model_->appendRow(items);
    }
}

int ContentPage::selected() const
{
    const auto index = table_->currentIndex();
    return index.isValid() ? index.data(RowRole).toInt() : -1;
}

void ContentPage::openDetails(int index)
{
    activeDetailIndex_ = index;
    renderDetails();
    pageStack_->setCurrentWidget(detailView_);
}

void ContentPage::renderDetails()
{
    const auto *server = manager_.active();
    const ServerDefinition def = server ? server->definition() : ServerDefinition{};
    while (QLayoutItem *ch = detailActionsLayout_->takeAt(0)) {
        if (auto *w = ch->widget()) w->deleteLater();
        delete ch;
    }
    while (QLayoutItem *ch = detailConfigsLayout_->takeAt(0)) {
        if (auto *w = ch->widget()) w->deleteLater();
        delete ch;
    }

    if (packs_) {
        if (activeDetailIndex_ < 0 || activeDetailIndex_ >= addonGroups_.size()) return;
        const auto &g = addonGroups_[activeDetailIndex_];
        const QString selectedWorld = world_ ? world_->currentText() : QString{};
        const bool activeHere = selectedWorld.isEmpty() ? !g.activeWorlds.isEmpty() : g.activeWorlds.contains(selectedWorld);

        detailIcon_->setPixmap(interfaceIcon("addons", theme_.accent).pixmap(QSize(32, 32), devicePixelRatioF()));
        detailTitle_->setText(g.title);
        detailMeta_->setText(tr("Version %1 · %2 component(s) · %3")
            .arg(g.version.isEmpty() ? tr("unknown") : g.version).arg(g.components.size()).arg(formatBytes(quint64(g.totalBytes))));
        detailOriginBadge_->setBadge(content::originLabel(g.origin), originTone(g.origin));
        detailCompatBadge_->setBadge(g.summaryStatus, compatToneFromText(g.summaryStatus, g.origin == content::ContentOrigin::InvalidOrConflicting));
        detailStateBadge_->setBadge(g.protectedBuiltin ? tr("Protected") : activeHere ? tr("Active") : tr("Inactive"),
            g.protectedBuiltin ? NoticeTone::Muted : activeHere ? NoticeTone::Accent : NoticeTone::Info);
        detailOriginBadge_->setAppearance(theme_);
        detailCompatBadge_->setAppearance(theme_);
        detailStateBadge_->setAppearance(theme_);

        detailNotice_->setNotice(originTone(g.origin), content::originLabel(g.origin), g.originDetail);
        detailNotice_->setAppearance(theme_, animated_);
        detailNotice_->show();

        QStringList ov{g.description.isEmpty() ? tr("No description in pack manifest.") : g.description};
        for (const auto &c : g.components) {
            for (const auto &iss : c.pack.issues)
                ov.append(QStringLiteral("[%1] %2 — %3").arg(iss.code, iss.field, iss.message));
        }
        detailOverview_->setPlainText(ov.join('\n'));

        QStringList wr{
            tr("Active worlds: %1").arg(g.activeWorlds.isEmpty() ? tr("None") : g.activeWorlds.join(", ")),
            tr("Origin evidence: %1").arg(g.originDetail)
        };
        if (g.hasScripts) wr << tr("Contains Bedrock JavaScript scripts (verified at server runtime).");
        detailWorldsRuntime_->setPlainText(wr.join('\n'));

        // Actions
        const auto addDetBtn = [&](const QString &txt, const QString &icon, bool primary, auto cb) {
            auto *b = new ActionButton(txt, icon, primary);
            b->setAppearance(theme_, animated_);
            connect(b, &QPushButton::clicked, this, cb);
            detailActionsLayout_->addWidget(b);
            return b;
        };
        if (g.origin == content::ContentOrigin::UnverifiedOrigin)
            addDetBtn(tr("Confirm as custom pack"), "plugins", true, [this, g] { confirmUnverifiedGroup(g); });
        if (!g.protectedBuiltin) {
            addDetBtn(activeHere ? tr("Deactivate in %1").arg(selectedWorld) : tr("Activate in %1").arg(selectedWorld),
                activeHere ? "stop" : "start", !activeHere, [this, g, activeHere] { togglePackActivation(g, !activeHere); });
            addDetBtn(tr("World pack order"), "worlds", false, [this] { worldEditor(); });
            addDetBtn(tr("Uninstall"), "trash", false, [this, g] { uninstallAddonGroup(g); });
        }
        addDetBtn(tr("Open folder"), "files", false, [g] {
            if (!g.components.isEmpty())
                QDesktopServices::openUrl(QUrl::fromLocalFile(g.components.first().pack.path));
        });
        detailActionsLayout_->addStretch();

        // Config files (check for any json/settings files in pack dirs)
        detailConfigsLayout_->addWidget(label(tr("Bedrock add-on settings are configured per world or via pack subpack manifests."), "caption"));

        const auto depModel = g.components.isEmpty() ? content::DependencyGraphModel{}
            : content::buildPackDependencyGraph(g.components.first().pack, rawAddons_);
        detailGraphWidget_->setModel(depModel);
        detailDepsText_->setPlainText(depModel.plainTextSummary());

        QStringList adv;
        for (const auto &c : g.components)
            adv << packDetailsText(c.pack);
        detailAdvancedText_->setPlainText(adv.join("\n---\n"));
    } else {
        if (activeDetailIndex_ < 0 || activeDetailIndex_ >= plugins_.size()) return;
        const auto &p = plugins_[activeDetailIndex_];
        const bool optimizer = isOptimizerPlugin(p);
        const bool companion = p.protectedPlugin;
        const bool mods = displayingMods();
        const QString idKey = p.packageId.isEmpty() ? content::pluginIdentity(p.name) : p.packageId;
        const QString updateVer;
        const QStringList cfgFiles = def.directory.isEmpty() ? QStringList{} : content::detectPluginConfigFiles(def, p);

        const QPixmap detFallback = interfaceIcon(optimizer ? "performance" : "plugins", theme_.accent).pixmap(QSize(32, 32), devicePixelRatioF());
        applyGithubModIcon(detailIcon_, githubOwnerForPlugin(p), 42, detFallback);
        detailTitle_->setText(p.name);
        detailMeta_->setText(tr("Version %1 · %2 · %3").arg(p.version.isEmpty() ? tr("unknown") : p.version, p.author.isEmpty() ? tr("Author not listed") : p.author, p.type));
        detailOriginBadge_->setBadge(p.source.isEmpty() ? tr("Local directory") : p.source, NoticeTone::Info);
        detailCompatBadge_->setBadge(p.error.isEmpty() ? p.compatibility : tr("Incompatible"), compatToneFromText(p.compatibility, !p.error.isEmpty()));
        detailStateBadge_->setBadge(p.status, p.disabled ? NoticeTone::Muted : p.status.contains("Loaded") ? NoticeTone::Accent : NoticeTone::Warning);
        detailOriginBadge_->setAppearance(theme_);
        detailCompatBadge_->setAppearance(theme_);
        detailStateBadge_->setAppearance(theme_);

        if (!p.error.isEmpty() || !p.warnings.isEmpty()) {
            detailNotice_->setNotice(!p.error.isEmpty() ? NoticeTone::Error : NoticeTone::Warning,
                !p.error.isEmpty() ? tr("Package error") : tr("Warnings present"),
                !p.error.isEmpty() ? p.error : p.warnings.join('\n'));
            detailNotice_->setAppearance(theme_, animated_);
            detailNotice_->show();
        } else {
            detailNotice_->hide();
        }

        if (companion) {
            auto *srv = manager_.active();
            const QString instText = companionInstallationStatus(inspectCompanion(def));
            const QString ipcText = srv ? srv->companion().status() : tr("Server offline");
            const QString dllPath = companionPath(def);
            detailOverview_->setPlainText(tr(
                "Endstone Manager Bridge (Companion) provides authenticated local IPC telemetry between your Bedrock Dedicated Server and Endstone Manager.\n\n"
                "• Live TPS, MSPT, tick budget, and lag-spike detection\n"
                "• Real-time player roster, ping, XUID, dimensions, and operators\n"
                "• Remote kick, ban, allowlist, announcement, and message actions\n"
                "• Automatic SHA-256 verification against the bundled Manager package"));
            detailWorldsRuntime_->setPlainText(QStringList{
                tr("Verification: %1").arg(instText),
                tr("Target Endstone SDK: %1").arg(def.endstone.isEmpty() ? tr("Unknown") : def.endstone),
                tr("DLL path: %1").arg(QDir::toNativeSeparators(dllPath)),
                tr("IPC status: %1").arg(ipcText),
                tr("Auto-connect: %1").arg(QSettings().value(QStringLiteral("companion/autoConnect"), true).toBool() ? tr("Enabled") : tr("Disabled")),
                srv && srv->running() && !srv->companion().canRetry()
                    ? tr("Note: Restart the server if Companion IPC was inactive at boot.")
                    : QString{}
            }.join('\n'));
        } else {
            detailOverview_->setPlainText(p.description.isEmpty() ? tr("No description provided by package metadata.") : p.description);
            detailWorldsRuntime_->setPlainText(QStringList{
                tr("Disk state: %1").arg(p.disabled ? tr("Disabled") : tr("Enabled")),
                tr("Runtime companion state: %1").arg(p.status),
                tr("Source: %1").arg(p.source.isEmpty() ? tr("Unknown / pre-receipt") : p.source)
            }.join('\n'));
        }

        const auto addDetBtn = [&](const QString &txt, const QString &icon, bool primary, auto cb) {
            auto *b = new ActionButton(txt, icon, primary);
            b->setAppearance(theme_, animated_);
            connect(b, &QPushButton::clicked, this, cb);
            detailActionsLayout_->addWidget(b);
            return b;
        };
        if (companion) {
            addDetBtn(tr("Companion Settings…"), "settings", true, [this] {
                if (openCompanionSettings) openCompanionSettings();
            });
            addDetBtn(tr("Retry companion connection"), "restart", false, [this] {
                auto *srv = manager_.active();
                if (!srv || !srv->running()) {
                    if (notify) notify(tr("Start the server first to connect Manager Companion."));
                    return;
                }
                if (!srv->companion().canRetry()) {
                    if (notify) notify(tr("Companion IPC was inactive at server start. Restart the server so Manager can pair with Endstone Manager Bridge."));
                    return;
                }
                if (retryCompanion) retryCompanion();
                if (notify) notify(tr("Retrying Manager Companion connection…"));
            });
            addDetBtn(tr("Diagnostics"), "performance", false, [this] {
                if (openPerformance) openPerformance();
            });
        } else if (mods) {
            addDetBtn(tr("Review Lip Plan…"), "files", true, [this, id = p.packageId] { showLipPlan(id); });
            addDetBtn(tr("Open mod folder"), "files", false, [p] {
                if (!p.path.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(p.path));
            });
        } else {
            addDetBtn(p.disabled ? tr("Enable") : tr("Disable"), p.disabled ? "start" : "stop", p.disabled,
                [this, p] { removePluginOrToggle(p, false); });
            addDetBtn(tr("Update from file"), "files", false, [this, p] {
                const auto path = QFileDialog::getOpenFileName(this, tr("Select updated plugin"), {}, tr("Endstone packages (*.dll *.whl *.so)"));
                if (!path.isEmpty()) openPackage(path, p.path);
            });
            addDetBtn(tr("Update from HTTPS"), "search", false, [this, p] {
                activeDetailIndex_ = -1;
                openPackage(p.path, p.path); // fallback
            });
            addDetBtn(tr("Uninstall"), "trash", false, [this, p] { removePluginOrToggle(p, true); });
            addDetBtn(tr("Open folder"), "files", false, [p] {
                const QString dir = QFileInfo(p.path).isDir() ? p.path : QFileInfo(p.path).absolutePath();
                QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
            });
        }
        if (optimizer && openOptimization)
            addDetBtn(tr("Optimization Center"), "performance", true, [this] { openOptimization(); });
        detailActionsLayout_->addStretch();

        if (cfgFiles.isEmpty()) {
            detailConfigsLayout_->addWidget(label(tr("No plugin configuration files detected in server folders."), "caption"));
        } else {
            for (const auto &rel : cfgFiles) {
                auto *row = new QHBoxLayout;
                row->addWidget(label(rel, "caption"), 1);
                auto *ed = new ActionButton(tr("Edit config"), "configuration");
                ed->setAppearance(theme_, animated_);
                connect(ed, &QPushButton::clicked, this, [this, rel] { openConfigEditor(rel); });
                row->addWidget(ed);
                detailConfigsLayout_->addLayout(row);
            }
        }

        const auto depModel = content::buildPluginDependencyGraph(p, plugins_, mods);
        detailGraphWidget_->setModel(depModel);
        detailDepsText_->setPlainText(depModel.plainTextSummary());
        detailAdvancedText_->setPlainText(pluginDetailsText(p));
    }
}

void ContentPage::openConfigEditor(const QString &relativePath)
{
    auto *active = manager_.active();
    if (!active) return;
    const auto def = active->definition();
    if (!content::isSafePluginConfigPath(def, relativePath)) {
        QMessageBox::warning(this, tr("Unsafe config path"), tr("Cannot edit %1 outside the approved server configuration paths.").arg(relativePath));
        return;
    }
    const auto original = content::boundedRead(QDir(def.directory).filePath(relativePath), 2 * 1024 * 1024);

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit %1 · %2").arg(relativePath, def.name));
    dlg.resize(700, 500);
    auto *lay = new QVBoxLayout(&dlg);
    auto *notice = new InlineNotice(NoticeTone::Warning);
    notice->setNotice(NoticeTone::Warning, tr("Backup & validation active"),
        tr("Syntax is checked before writing, original bytes are snapshotted via ContentTransaction, and server restart is usually required."));
    notice->setAppearance(theme_, animated_);
    lay->addWidget(notice);

    auto *editor = new QPlainTextEdit(QString::fromUtf8(original));
    lay->addWidget(editor, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, [&] {
        if (editor->toPlainText().toUtf8() != original) {
            if (!confirm(&dlg, tr("Unsaved changes"), tr("Discard unsaved edits to %1?").arg(relativePath)))
                return;
        }
        dlg.reject();
    });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        const QByteArray updated = editor->toPlainText().toUtf8();
        const QString err = content::editPluginConfigFile(def, relativePath, original, updated);
        if (!err.isEmpty()) {
            QMessageBox::warning(&dlg, tr("Validation or save failed"), err);
            return;
        }
        if (inventory_) inventory_->invalidate(def.id);
        if (notify) notify(tr("Saved %1 safely (restart server if already running).").arg(relativePath));
        dlg.accept();
    });
    lay->addWidget(buttons);
    dlg.exec();
}

void ContentPage::togglePackActivation(const content::AddonGroup &group, bool activate)
{
    auto *server = manager_.active();
    const QString worldName = world_ ? world_->currentText() : QString{};
    if (!server || worldName.isEmpty() || group.protectedBuiltin) {
        status_->setText(tr("Select an existing world and non-built-in add-on."));
        return;
    }
    const auto def = server->definition();
    if (!confirm(this, activate ? tr("Activate add-on") : tr("Deactivate add-on"),
        tr("%1 %2 on world %3?").arg(activate ? tr("Activate") : tr("Deactivate"), group.title, worldName),
        tr("The selected world will be backed up cleanly before modifying world pack references.")))
        return;

    mutate([def, worldName, group, activate, allPacks = rawAddons_] {
        auto world = content::worldPacks(def.directory, worldName);
        if (!world.error.isEmpty()) return world.error;
        if (activate) {
            for (const auto &cp : group.components) {
                if (const auto err = content::activatePack(world, cp.pack, allPacks, true); !err.isEmpty())
                    return err;
            }
        } else {
            for (const auto &cp : group.components) {
                auto &arr = (cp.pack.kind == content::PackKind::Behavior) ? world.behavior : world.resources;
                for (int i = arr.size() - 1; i >= 0; --i) {
                    const auto obj = arr.at(i).toObject();
                    if (obj.value("pack_id").toString().compare(cp.pack.uuid, Qt::CaseInsensitive) == 0)
                        arr.removeAt(i);
                }
            }
        }
        return content::writeWorldPacks(def, worldName, world);
    });
}

void ContentPage::uninstallAddonGroup(const content::AddonGroup &group)
{
    auto *server = manager_.active();
    if (!server || group.protectedBuiltin) return;
    const auto def = server->definition();
    const QString worldWarn = group.activeWorlds.isEmpty() ? QString{}
        : tr("\nActive in worlds: %1 (must be deactivated first).").arg(group.activeWorlds.join(", "));
    if (!confirm(this, tr("Uninstall add-on"), tr("Remove %1 from %2?").arg(group.title, def.name),
        tr("Dependencies and world references are checked before removal. Rollback stays available.") + worldWarn))
        return;

    mutate([def, group] {
        for (const auto &cp : group.components) {
            if (const auto err = content::removePack(def, cp.pack); !err.isEmpty())
                return err;
        }
        return QString{};
    });
}

void ContentPage::confirmUnverifiedGroup(const content::AddonGroup &group)
{
    auto *server = manager_.active();
    if (!server) return;
    const auto def = server->definition();
    if (!confirm(this, tr("Confirm custom origin"),
        tr("Mark %1 as manually installed custom content?").arg(group.title),
        tr("Confirmed origin is stored atomically in server provenance without altering pack files.")))
        return;
    for (const auto &cp : group.components)
        content::confirmPackOrigin(def, cp.pack, content::ContentOrigin::ManuallyInstalled);
    refresh();
}

void ContentPage::openBulkAction(const QString &actionKind)
{
    if (selectedBulkIds_.isEmpty()) {
        QMessageBox::information(this, tr("No items selected"), tr("Select one or more non-protected items first."));
        return;
    }
    auto *server = manager_.active();
    if (!server) return;
    const auto def = server->definition();

    if (actionKind == "export") {
        QJsonArray arr;
        if (packs_) {
            for (const auto &g : addonGroups_)
                if (selectedBulkIds_.contains(g.id))
                    arr.append(QJsonObject{{"id", g.id}, {"title", g.title}, {"version", g.version}, {"origin", content::originLabel(g.origin)}});
        } else {
            for (const auto &p : plugins_)
                if (selectedBulkIds_.contains(p.path))
                    arr.append(QJsonObject{{"name", p.name}, {"version", p.version}, {"status", p.status}, {"path", p.path}});
        }
        const QString out = QFileDialog::getSaveFileName(this, tr("Export selected inventory"), "content-inventory.json", tr("JSON (*.json)"));
        if (!out.isEmpty() && content::saveBytes(out, QJsonDocument(arr).toJson(QJsonDocument::Indented)))
            if (notify) notify(tr("Exported %1 selected inventory records.").arg(arr.size()));
        return;
    }

    QStringList names;
    if (packs_) {
        for (const auto &g : addonGroups_)
            if (selectedBulkIds_.contains(g.id) && !g.protectedBuiltin) names << g.title;
    } else {
        for (const auto &p : plugins_)
            if (selectedBulkIds_.contains(p.path) && !p.protectedPlugin) names << p.name;
    }
    if (names.isEmpty()) return;

    const QString planText = tr("Pending bulk action (%1) for %2 item(s) on %3:\n\n%4\n\nProtected built-in and companion packages are always excluded. Partial failures will be reported per item.")
        .arg(actionKind).arg(names.size()).arg(def.name, names.join('\n'));
    if (readOnlyReport(this, tr("Review bulk operation plan"), planText, tr("Apply reviewed changes")).isEmpty())
        return;

    const bool removeOp = (actionKind == "uninstall");
    const bool wantEnable = (actionKind == "enable");
    const QString worldName = world_ ? world_->currentText() : QString{};

    mutate([this, def, removeOp, wantEnable, worldName, bulkIds = selectedBulkIds_, addons = addonGroups_, rawPacks = rawAddons_, plugs = plugins_] {
        QStringList errors;
        if (packs_) {
            if (!removeOp && worldName.isEmpty())
                return tr("Select a target world before activating or deactivating packs.");
            for (const auto &g : addons) {
                if (!bulkIds.contains(g.id) || g.protectedBuiltin) continue;
                if (removeOp) {
                    for (const auto &cp : g.components) {
                        if (const auto err = content::removePack(def, cp.pack); !err.isEmpty())
                            errors << QStringLiteral("%1: %2").arg(g.title, err);
                    }
                } else {
                    auto w = content::worldPacks(def.directory, worldName);
                    if (!w.error.isEmpty()) { errors << QStringLiteral("%1: %2").arg(g.title, w.error); continue; }
                    for (const auto &cp : g.components) {
                        if (wantEnable) {
                            const auto e = content::activatePack(w, cp.pack, rawPacks, true);
                            if (!e.isEmpty()) errors << QStringLiteral("%1: %2").arg(g.title, e);
                        } else {
                            auto &arr = (cp.pack.kind == content::PackKind::Behavior) ? w.behavior : w.resources;
                            for (int i = arr.size() - 1; i >= 0; --i)
                                if (arr.at(i).toObject().value("pack_id").toString().compare(cp.pack.uuid, Qt::CaseInsensitive) == 0)
                                    arr.removeAt(i);
                        }
                    }
                    const auto we = content::writeWorldPacks(def, worldName, w);
                    if (!we.isEmpty() && we != "No world pack changes are pending.")
                        errors << QStringLiteral("%1: %2").arg(g.title, we);
                }
            }
        } else {
            for (const auto &p : plugs) {
                if (!bulkIds.contains(p.path) || p.protectedPlugin) continue;
                if (!removeOp && p.disabled == !wantEnable) continue;
                if (const auto err = content::changePlugin(def, p, removeOp); !err.isEmpty())
                    errors << QStringLiteral("%1: %2").arg(p.name, err);
            }
        }
        return errors.isEmpty() ? QString{} : errors.join('\n');
    });
}

void ContentPage::removePluginOrToggle(const content::PluginInfo &plugin, bool remove)
{
    if (!manager_.active()) return;
    const auto server = manager_.active()->definition();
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

void ContentPage::chooseFile(bool directory, bool update)
{
    if (busy_ || !manager_.active()) return;
    const auto path = directory ? QFileDialog::getExistingDirectory(this, tr("Select an unpacked Bedrock pack"))
        : QFileDialog::getOpenFileName(this, packs_ ? tr("Select a Bedrock bundle") : tr("Select an Endstone plugin"), {},
            packs_ ? tr("Bedrock packages (*.mcaddon *.mcpack *.zip)") : tr("Endstone packages (*.dll *.whl *.so)"));
    Q_UNUSED(update);
    if (!path.isEmpty()) openPackage(path);
}

void ContentPage::openPackage(const QString &file, const QString &replace, const QString &source,
                              const QByteArray &expected, std::shared_ptr<QTemporaryDir> temporary)
{
    auto *server = manager_.active();
    if (!server || busy_) return;
    const auto def = server->definition();
    setBusy(true, tr("Inspecting package…"));
    if (packs_) {
        runAsync(this, [def, file] { return content::inspectPacks(file, def); }, [this, def](const content::PackImport &bundle) {
            setBusy(false, bundle.error);
            if (!bundle.error.isEmpty() || !manager_.active() || manager_.active()->definition().id != def.id) return;
            QStringList reports{tr("Destination server %1").arg(def.name), bundle.source};
            if (!bundle.digest.isEmpty()) reports.append("SHA-256 " + QString::fromLatin1(bundle.digest));
            for (const auto &pack : bundle.packs) reports.append(packDetailsText(pack));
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
        runAsync(this, [file, def] { return content::inspectPlugin(file, def); },
            [this, def, replace, source, expected, temporary](const content::PluginInfo &package) {
                setBusy(false, package.error);
                if (!package.error.isEmpty() || !manager_.active() || manager_.active()->definition().id != def.id) return;
                if (!expected.isEmpty() && package.hash != expected) {
                    status_->setText(tr("Published checksum does not match the downloaded asset."));
                    return;
                }
                if (package.protectedPlugin) { status_->setText(tr("Use Companion settings for the bridge plugin.")); return; }
                const auto origin = source.isEmpty() ? QStringLiteral("Local package: ") + package.path : source;
                const auto message = pluginDetailsText(package) + '\n' + origin;
                if (readOnlyReport(this, tr("Review executable plugin installation"), message, tr("Approve and install")).isEmpty()) return;
                mutate([def, package, replace, origin, temporary] { return content::installPlugin(def, package, replace, origin); });
            });
    }
}

void ContentPage::chooseRemote(bool update)
{
    Q_UNUSED(update);
    if (busy_ || !manager_.active()) return;
    bool accepted = false;
    const QUrl url(QInputDialog::getText(this, tr("Find a plugin package"), tr("Public GitHub repository or direct HTTPS package URL"),
                                       QLineEdit::Normal, {}, &accepted).trimmed());
    if (!accepted) return;
    const auto serverId = manager_.active()->definition().id;
    const auto pick = [this, serverId](QUrl download, QByteArray expected, QString source) {
        if (!manager_.active() || manager_.active()->definition().id != serverId) return;
        const auto filename = download.fileName(QUrl::FullyDecoded);
        if (!content::safeRelativePath(filename) || filename.contains('/')) {
            status_->setText(tr("Unsafe or missing download filename."));
            return;
        }
        const auto directory = std::make_shared<QTemporaryDir>();
        if (!directory->isValid()) { status_->setText(tr("Could not stage the plugin download.")); return; }
        const auto target = directory->filePath(filename);
        setBusy(true, tr("Queued %1 for download…").arg(filename));
        const auto error = queuePluginDownload(window(), download, expected.toLower(), target, this,
            [this, directory, target, expected, source, serverId](const QString &result) {
                setBusy(false, result);
                if (result.isEmpty() && manager_.active() && manager_.active()->definition().id == serverId)
                    openPackage(target, {}, source, expected.toLower(), directory);
            });
        if (!error.isEmpty()) setBusy(false, error);
    };
    static const QRegularExpression repository("^/([A-Za-z0-9_.-]+)/([A-Za-z0-9_.-]+)/?$");
    const auto path = repository.match(url.path());
    if (url.scheme() == "https" && url.host() == "github.com" && url.userInfo().isEmpty() && path.hasMatch()) {
        setBusy(true, tr("Checking public GitHub releases…"));
        const QUrl api("https://api.github.com/repos/" + path.captured(1) + '/' + path.captured(2) + "/releases?per_page=20");
        runAsync(this, [api] { return downloadHttps(api, 4 * 1024 * 1024); }, [this, pick](const NetResult &response) {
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
            bool ok = false;
            const auto choice = QInputDialog::getItem(this, tr("Public release assets"), tr("Version and file"), choices, 0, false, &ok);
            if (!ok) return;
            const auto asset = assets.value(choices.indexOf(choice));
            const QUrl download(asset.value("browser_download_url").toString());
            if (download.scheme() != "https" || download.host() != "github.com" || !download.userInfo().isEmpty()) return;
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
    runAsync(this, std::move(work), [this](const QString &error) {
        setBusy(false, error.isEmpty() ? tr("Changes committed. Restart required.") : error);
        SoundManager::feedback(this, error.isEmpty() ? "content/install" : "notifications/error");
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Content operation notice"), error);
        }
        if (inventory_) {
            if (auto *cur = manager_.active())
                inventory_->invalidate(cur->definition().id);
        }
        refresh(true);
    });
}

void ContentPage::showLipPlan(const QString &packageId, int actionMode)
{
    const auto *active = manager_.active();
    if (!active || busy_ || !displayingMods()) return;
    const auto server = active->definition();
    const auto directory = server.directory;
    const auto cache = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("runtimes");
    LipOperationPlan::Action action = LipOperationPlan::Action::Update;
    if (actionMode >= 0) {
        action = static_cast<LipOperationPlan::Action>(actionMode);
    } else if (!packageId.isEmpty()) {
        action = LipOperationPlan::Action::Uninstall;
    }

    setBusy(true, tr("Resolving reviewed Lip dry-run plan…"));
    runAsync(this, [cache, directory, action, packageId] {
        return previewLipOperation(cache, directory, action, packageId);
    }, [this, cache, server, action, packageId](const LipOperationPlan &plan) {
        setBusy(false, plan.error);
        const auto title = action == LipOperationPlan::Action::Install
            ? tr("Review Lip install plan · %1").arg(packageId)
            : (action == LipOperationPlan::Action::Uninstall
                ? tr("Review Lip removal plan · %1").arg(packageId)
                : tr("Review Lip update plan"));
        if (!plan.error.isEmpty()) {
            readOnlyReport(this, title, plan.error, {});
            refresh();
            return;
        }
        QDialog dlg(this);
        dlg.setWindowTitle(title);
        dlg.resize(680, 440);
        auto *lay = new QVBoxLayout(&dlg);
        auto *note = label(tr("Dry-run plan resolved safely via verified lip.exe. Review changes before executing. Existing configuration and core bds/LeviLamina files remain protected."), "caption");
        note->setWordWrap(true);
        lay->addWidget(note);
        auto *out = new QPlainTextEdit;
        out->setReadOnly(true);
        out->setPlainText(plan.dryRunOutput);
        lay->addWidget(out, 1);
        auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
        auto *execBtn = box->addButton(tr("Confirm & apply Lip change"), QDialogButtonBox::AcceptRole);
        execBtn->setEnabled(manager_.active() && manager_.active()->definition().id == server.id && !manager_.active()->busy());
        lay->addWidget(box);
        connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        bool applyRequested = false;
        connect(execBtn, &QPushButton::clicked, &dlg, [&] {
            if (QMessageBox::question(&dlg, title,
                    tr("Execute this Lip operation on %1? (.lip/state.json is backed up automatically before applying.)")
                        .arg(server.name),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
                applyRequested = true;
                dlg.accept();
            }
        });
        dlg.exec();
        if (applyRequested) {
            setBusy(true, tr("Applying verified Lip plan…"));
            runAsync(this, [cache, dir = server.directory, plan] {
                return executeLipPlan(cache, dir, plan, true);
            }, [this](const QString &execErr) {
                setBusy(false, execErr);
                if (!execErr.isEmpty())
                    QMessageBox::warning(this, tr("Lip operation failed"), execErr);
                else if (notify)
                    notify(tr("Applied reviewed Lip package changes cleanly."));
                refresh();
            });
        } else {
            refresh();
        }
    });
}

void ContentPage::promptInstallLipMod()
{
    const auto *active = manager_.active();
    if (!active || busy_ || !displayingMods()) return;

    QStringList choices;
    const auto curated = curatedLeviLaminaMods();
    for (const auto &c : curated) {
        choices << QStringLiteral("%1 (%2) — %3").arg(c.id, c.category, c.notes);
    }
    choices << tr("Custom GitHub Lip repository…");

    bool ok = false;
    const QString picked = QInputDialog::getItem(this, tr("Install verified LeviLamina mod via Lip"),
        tr("Choose a reviewed mod (LeviOptimize, LeviAntiCheat, LeviStone Python-only bridge) or enter a github.com/owner/repo spec:"),
        choices, 0, false, &ok);
    if (!ok || picked.isEmpty()) return;

    QString spec;
    const int idx = choices.indexOf(picked);
    if (idx >= 0 && idx < curated.size()) {
        spec = curated.at(idx).id;
    } else {
        bool okSpec = false;
        spec = QInputDialog::getText(this, tr("Custom Lip package"),
            tr("Enter exact github.com/owner/repo[#variant][@version] package identifier:"),
            QLineEdit::Normal, QStringLiteral("github.com/"), &okSpec).trimmed();
        if (!okSpec || spec.isEmpty()) return;
    }
    QString err;
    if (!validateLipPackageSpec(spec, &err)) {
        QMessageBox::warning(this, tr("Invalid Lip package"), err);
        return;
    }
    showLipPlan(spec, int(LipOperationPlan::Action::Install));
}

void ContentPage::worldEditor()
{
    auto *active = manager_.active();
    const auto name = world_->currentText();
    if (!active || name.isEmpty()) { status_->setText(tr("Select an existing world.")); return; }
    const auto server = active->definition();
    auto pending = content::worldPacks(server.directory, name);
    if (!pending.error.isEmpty()) { status_->setText(pending.error); return; }
    const auto inventory = rawAddons_;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Pending pack order · %1").arg(name));
    dialog.resize(700, 440);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(label(tr("Drag items or use Move Up / Move Down to set load priority. Server restart is required after saving."), "caption"));
    auto *columns = new QHBoxLayout;
    auto *behavior = new QListWidget;
    auto *resources = new QListWidget;
    for (auto *list : {behavior, resources}) {
        list->setDragDropMode(QAbstractItemView::InternalMove);
        auto *column = new QVBoxLayout;
        column->addWidget(label(list == behavior ? tr("Behavior packs") : tr("Resource packs")));
        column->addWidget(list);
        auto *moveRow = new QHBoxLayout;
        auto *upBtn = new ActionButton(tr("Move Up"));
        auto *downBtn = new ActionButton(tr("Move Down"));
        auto *remove = new ActionButton(tr("Deactivate"));
        moveRow->addWidget(upBtn);
        moveRow->addWidget(downBtn);
        moveRow->addWidget(remove);
        column->addLayout(moveRow);
        connect(upBtn, &QPushButton::clicked, &dialog, [list] {
            const int r = list->currentRow();
            if (r > 0) { auto *it = list->takeItem(r); list->insertItem(r - 1, it); list->setCurrentRow(r - 1); }
        });
        connect(downBtn, &QPushButton::clicked, &dialog, [list] {
            const int r = list->currentRow();
            if (r >= 0 && r + 1 < list->count()) { auto *it = list->takeItem(r); list->insertItem(r + 1, it); list->setCurrentRow(r + 1); }
        });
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
        bool ok = false;
        const auto choice = QInputDialog::getItem(&dialog, tr("Activate installed pack"), tr("Pack and required dependencies"), names, 0, false, &ok);
        if (!ok) return;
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
        tr("A consistent offline world backup is required before saving updated pack order.")))
        mutate([server, name, pending] { return content::writeWorldPacks(server, name, pending); });
}

void ContentPage::examineConflicts()
{
    if (busy_) return;
    setBusy(true, tr("Scanning pack content identifiers…"));
    runAsync(this, [packs = rawAddons_] { return content::contentConflicts(packs); }, [this](const QStringList &issues) {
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

void ContentPage::showDependenciesDialog(int index)
{
    if (index >= 0) openDetails(index);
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
        tr("The copy runs Bedrock add-on scripts in an isolated temporary folder.")))
        return;
    if (QFileInfo(definition.executable).fileName().startsWith("bedrock_server")) {
        status_->setText(tr("Choose an Endstone launcher that provisions Bedrock in the working directory."));
        return;
    }
    setBusy(true, tr("Preparing an offline world copy…"));
    runAsync(this, [definition, world] {
        auto temporary = std::make_shared<QTemporaryDir>();
        const auto rootDir = definition.directory;
        QString error;
        QLockFile lock(QDir(rootDir).filePath(".endstone-manager.lock"));
        lock.setStaleLockTime(0);
        if (!temporary->isValid() || !content::pathWithoutLinks(rootDir, ".endstone-manager.lock")
            || !lock.tryLock() || ServerManager::directoryInUse(rootDir))
            return std::pair{temporary, QStringLiteral("Could not lock the source world for a consistent copy.")};
        if (!QDir().mkpath(temporary->filePath("worlds")) ||
            !content::copyTree(QDir(rootDir).filePath("worlds/" + world), temporary->filePath("worlds/" + world), error))
            return std::pair{temporary, error.isEmpty() ? QStringLiteral("Could not copy the selected world.") : error};
        for (const auto &folder : {QStringLiteral("behavior_packs"), QStringLiteral("resource_packs")}) {
            const auto from = QDir(rootDir).filePath(folder);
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
        props.insert("content-log-console-output-enabled", "true");
        if (const auto error = writeServerProperties(definition.directory, props); !error.isEmpty()) { setBusy(false, error); return; }
        QDialog report(this);
        report.setWindowTitle(tr("Bedrock runtime validation"));
        report.resize(730, 480);
        auto *lay = new QVBoxLayout(&report);
        auto *output = new QPlainTextEdit;
        output->setReadOnly(true);
        output->setMaximumBlockCount(800);
        lay->addWidget(output);
        auto *stop = new ActionButton(tr("Stop validation"));
        lay->addWidget(stop);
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
                output->appendPlainText(tr("Validation process ended."));
                stop->setText(tr("Close report"));
            }
        });
        connect(&observe, &QTimer::timeout, &validation, &ServerProcess::stop);
        connect(stop, &QPushButton::clicked, &report, [&] {
            if (!validation.running()) report.accept();
            else validation.stop();
        });
        QTimer::singleShot(0, &validation, [&] {
            first.close(); second.close(); tcp.close();
            validation.start();
        });
        report.exec();
        setBusy(false, ready ? tr("Staged Bedrock process reached readiness.") : tr("Validation did not reach readiness."));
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
