#include "ui/pages/Players.hpp"
#include "players/PlayerRecords.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSaveFile>
#include <QSortFilterProxyModel>
#include <QTabBar>
#include <QTableView>
#include <QVBoxLayout>
#include <cstdio>

namespace {
QString timeText(qint64 time)
{
    return time > 0 ? QDateTime::fromMSecsSinceEpoch(time).toString("yyyy-MM-dd HH:mm:ss") : QStringLiteral("—");
}

const QList<QStringList> fields{
    {"name", "op", "xuid", "ping", "coords"}, {"name", "first", "last", "xuid"},
    {"name", "reason", "expires", "xuid"}, {"name", "xuid", "bypassLimit"}, {"time", "event", "name", "text"},
    {"time", "action", "target", "result", "code"}, {"name", "version", "enabled", "api", "description"}};
}

class RecordModel final : public QAbstractTableModel {
public:
    explicit RecordModel(QObject *parent) : QAbstractTableModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : rows_.size(); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : fields[mode_].size(); }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole || section >= fields[mode_].size()) return {};
        static const QHash<QString, QString> names{{"name", tr("Player")}, {"joined", tr("Session")},
            {"op", tr("Role")}, {"ping", tr("Ping")}, {"coords", tr("Coordinates")}, {"world", tr("World")}, {"first", tr("First observed")},
            {"last", tr("Last observed")}, {"xuid", tr("XUID")}, {"reason", tr("Reason")}, {"expires", tr("Expires")},
            {"time", tr("Time")}, {"event", tr("Event")}, {"id", tr("Player ID")}, {"action", tr("Action")},
            {"target", tr("Target")}, {"result", tr("Result")}, {"code", tr("Details")}, {"version", tr("Version")},
            {"enabled", tr("Enabled")}, {"api", tr("API")}, {"description", tr("Description")},
            {"bypassLimit", tr("Bypass player limit")}, {"text", tr("Chat (opt-in)")}};
        return names.value(fields[mode_][section]);
    }
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= rows_.size() || index.column() >= fields[mode_].size()) return {};
        if (role == Qt::DecorationRole && index.column() == 0 && mode_ <= 3) {
            const auto &obj = rows_[index.row()];
            QString key = obj.value(QStringLiteral("name")).toString().trimmed();
            if (key.isEmpty()) key = obj.value(QStringLiteral("xuid")).toString().trimmed();
            if (key.isEmpty()) key = obj.value(QStringLiteral("id")).toString().trimmed();
            return playerAvatarIcon(key, 30, 2.0);
        }
        const auto &field = fields[mode_][index.column()];
        if (field == QLatin1String("coords")) {
            const auto loc = rows_[index.row()].value(QStringLiteral("location")).toArray();
            if (loc.size() == 3) {
                const QString text = QStringLiteral("%1, %2, %3")
                    .arg(loc[0].toDouble(), 0, 'f', 1)
                    .arg(loc[1].toDouble(), 0, 'f', 1)
                    .arg(loc[2].toDouble(), 0, 'f', 1);
                if (role == Qt::DisplayRole || role == Qt::ToolTipRole || role == Qt::UserRole)
                    return text;
            }
            return (role == Qt::DisplayRole || role == Qt::ToolTipRole) ? QVariant(tr("—")) : QVariant{};
        }
        const auto value = rows_[index.row()].value(field);
        if (role == Qt::UserRole) return value.isUndefined() || value.isNull() ? QVariant{} : value.toVariant();
        if (role != Qt::DisplayRole && role != Qt::ToolTipRole) return {};
        if (mode_ == 0 && field == QLatin1String("op"))
            return value.toBool() ? tr("OPERATOR") : tr("PLAYER");
        if (mode_ == 0 && field == QLatin1String("ping"))
            return value.isDouble() ? tr("%1 ms").arg(qRound(value.toDouble())) : tr("N/A");
        if (mode_ == 0 && field == QLatin1String("xuid")) {
            const QString s = value.toString().trimmed();
            return s.isEmpty() ? tr("—") : s;
        }
        if (field == "joined") {
            const auto when = value.toInteger();
            return when > 0 ? formatUptime(qMax<qint64>(0, (QDateTime::currentMSecsSinceEpoch() - when) / 1000))
                            : tr("Start unknown");
        }
        if (field == "time" || field == "first" || field == "last" || field == "expires")
            return timeText(value.toInteger());
        if (value.isBool()) return value.toBool() ? tr("Yes") : tr("No");
        return value.isUndefined() || value.isNull() ? tr("N/A") : value.toVariant();
    }
    QJsonObject row(int index) const { return index >= 0 && index < rows_.size() ? rows_[index] : QJsonObject{}; }
    void replace(int mode, const QJsonArray &entries)
    {
        if (mode != mode_) {
            beginResetModel();
            mode_ = mode;
            rows_.clear();
            endResetModel();
        }
        const auto key = [mode](const QJsonObject &row) {
            if (mode <= 3 || mode == 6) {
                const auto id = row.value("id").toString();
                return id.isEmpty() ? row.value("name").toString() + QChar::Null + row.value("xuid").toString() : id;
            }
            return QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact));
        };
        QHash<QString, QJsonObject> incoming;
        QList<QString> order;
        for (const auto &value : entries) {
            const auto item = value.toObject();
            const auto id = key(item);
            if (item.isEmpty() || incoming.contains(id)) continue;
            order.append(id);
            incoming.insert(id, item);
        }
        for (int i = rows_.size() - 1; i >= 0; --i) {
            const auto existing = key(rows_[i]);
            auto next = incoming.find(existing);
            if (next == incoming.end()) {
                beginRemoveRows({}, i, i);
                rows_.removeAt(i);
                endRemoveRows();
            } else {
                if (next.value() != rows_[i]) {
                    rows_[i] = next.value();
                    emit dataChanged(index(i, 0), index(i, columnCount() - 1));
                } else if (mode == 0) {
                    emit dataChanged(index(i, 4), index(i, 4), {Qt::DisplayRole});
                }
                incoming.erase(next);
            }
        }
        for (const auto &id : order) {
            const auto found = incoming.constFind(id);
            if (found == incoming.cend()) continue;
            const int at = rows_.size();
            beginInsertRows({}, at, at);
            rows_.append(found.value());
            endInsertRows();
        }
    }

private:
    QList<QJsonObject> rows_;
    int mode_ = 0;
};

PlayersPage::PlayersPage(ServerManager &manager, PlayerRecords &records, bool plugins, QWidget *parent)
    : QWidget(parent), manager_(manager), records_(records), plugins_(plugins)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 18);
    layout->setSpacing(10);
    if (!plugins_)
        layout->addWidget(label(tr("Workspace  /  Players"), "caption"));
    auto *headRow = new QHBoxLayout;
    auto *titleCol = new QVBoxLayout;
    titleCol->setSpacing(2);
    titleCol->addWidget(label(plugins_ ? tr("Plugins") : tr("Players"), "heading"));
    summary_ = label({}, "caption");
    titleCol->addWidget(summary_);
    headRow->addLayout(titleCol, 1);
    if (!plugins_) {
        auto *addAllowBtn = new ActionButton(tr("+ Add to Allowlist"), QStringLiteral("plus"));
        addAllowBtn->setAppearance(theme_, animated_);
        connect(addAllowBtn, &QPushButton::clicked, this, [this] { send(QStringLiteral("allowAdd")); });
        auto *announceTopBtn = new ActionButton(tr("Announce to Server"), QStringLiteral("send"), true);
        announceTopBtn->setAppearance(theme_, animated_);
        connect(announceTopBtn, &QPushButton::clicked, this, [this] { send(QStringLiteral("broadcast")); });
        headRow->addWidget(addAllowBtn, 0, Qt::AlignVCenter);
        headRow->addWidget(announceTopBtn, 0, Qt::AlignVCenter);
    }
    layout->addLayout(headRow);
    auto *kpiRow = new QHBoxLayout;
    kpiRow->setSpacing(10);
    auto makePlayerKpi = [&](const QString &title, const QString &initVal, const QString &sub) {
        auto *card = panel("card", this);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(2);
        cl->addWidget(label(title, "caption", card));
        auto *val = label(initVal, "metric", card);
        val->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 800;"));
        cl->addWidget(val);
        cl->addWidget(label(sub, "caption", card));
        kpiRow->addWidget(card, 1);
        return val;
    };
    if (!plugins_) {
        kpiActivePlayers_ = makePlayerKpi(tr("Active Players"), QStringLiteral("0 / 100"), tr("Live Bedrock & Companion"));
        kpiAvgPing_ = makePlayerKpi(tr("Average Ping"), QStringLiteral("—"), tr("Latency quality"));
        kpiStaffOnline_ = makePlayerKpi(tr("Staff Online"), QStringLiteral("0 Operators"), tr("Operator permissions"));
        kpiDimensions_ = makePlayerKpi(tr("Dimensions"), QStringLiteral("Overworld"), tr("Active player regions"));
        layout->addLayout(kpiRow);
    }
    tabs_ = new QTabBar;
    tabs_->setObjectName("playerTabs");
    if (!plugins_) {
        for (const auto &title : {tr("Online"), tr("History"), tr("Banned"), tr("Allowlist"), tr("Activity Logs"), tr("Audit Trail")})
            tabs_->addTab(title);
        layout->addWidget(tabs_);
    } else tabs_->hide();
    search_ = new QLineEdit;
    search_->setObjectName(QStringLiteral("pluginsSearchInput"));
    search_->setPlaceholderText(plugins_ ? tr("Search plugins") : tr("Search current tab"));
    search_->setAccessibleName(search_->placeholderText());
    layout->addWidget(search_);
    table_ = new QTableView;
    table_->setAlternatingRowColors(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setShowGrid(false);
    table_->verticalHeader()->hide();
    if (!plugins_) {
        table_->setIconSize(QSize(30, 30));
        table_->verticalHeader()->setDefaultSectionSize(42);
    }
    table_->horizontalHeader()->setStretchLastSection(true);
    model_ = new RecordModel(this);
    proxy_ = new QSortFilterProxyModel(this);
    proxy_->setSourceModel(model_);
    proxy_->setSortRole(Qt::UserRole);
    proxy_->setFilterCaseSensitivity(Qt::CaseInsensitive);
    proxy_->setFilterKeyColumn(-1);
    table_->setModel(proxy_);
    table_->setSortingEnabled(true);
    layout->addWidget(table_, 1);
    empty_ = label({});
    empty_->hide();
    layout->addWidget(empty_);
    details_ = label({}, "caption");
    details_->setWordWrap(true);
    details_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(details_);
    auto *actions = new QHBoxLayout;
    if (!plugins_) {
        const QList<QPair<QString, QString>> commands{{"message", tr("Message")}, {"kick", tr("Kick")},
            {"ban", tr("Ban")}, {"unban", tr("Unban")}, {"grantOp", tr("Grant op")},
            {"removeOp", tr("Remove op")}, {"broadcast", tr("Announce")}, {"copy", tr("Copy ID")},
            {"export", tr("Export audit")}, {"allowAdd", tr("Add player")}, {"allowRemove", tr("Remove player")},
            {"allowOn", tr("Enable allowlist")}, {"allowOff", tr("Disable allowlist")}, {"refresh", tr("Refresh")}};
        for (const auto &[action, title] : commands) {
            auto *button = new ActionButton(title);
            if (action == QLatin1String("kick")) button->setVariant(ActionButton::Variant::Warning);
            else if (action == QLatin1String("ban") || action == QLatin1String("removeOp")) button->setVariant(ActionButton::Variant::Destructive);
            else if (action == QLatin1String("broadcast")) button->setVariant(ActionButton::Variant::Primary);
            actions_.insert(action, button);
            actions->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this, action] { send(action); });
        }
    }
    actions->addStretch();
    layout->addLayout(actions);
    notice_ = label({}, "caption");
    layout->addWidget(notice_);
    connect(tabs_, &QTabBar::currentChanged, this, [this](int) {
        refresh();
        if (!animated_) return;
        AnimationEngine::instance().slide(table_, QPoint(0, 6), true,
                                          MotionController::Scope::TabIndicator,
                                          design::motion::tabIndicatorMs, QStringLiteral("playersTabIn"));
    });
    connect(search_, &QLineEdit::textChanged, proxy_, &QSortFilterProxyModel::setFilterFixedString);
    connect(table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { refreshDetails(); });
    tableRefresh_.setSingleShot(true);
    tableRefresh_.setInterval(250);
    connect(&tableRefresh_, &QTimer::timeout, this, [this] {
        if (isVisible()) refresh();
    });
    autoRefresh_.setInterval(2000);
    connect(&autoRefresh_, &QTimer::timeout, this, [this] {
        if (isVisible() && !plugins_) refresh();
    });
    autoRefresh_.start();
    connect(&manager_, &ServerManager::activeChanged, this, &PlayersPage::switchServer);
    connect(&records_, &PlayerRecords::changed, this, [this](const QString &id) {
        if (server_ && server_->definition().id == id && tabs_->currentIndex() != 0 && !plugins_) refresh();
    });
    switchServer();
}

void PlayersPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    for (auto *button : actions_) button->setAppearance(theme_, animated_);
}

void PlayersPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void PlayersPage::switchServer()
{
    tableRefresh_.stop();
    if (server_) disconnect(&server_->companion(), nullptr, this, nullptr);
    if (server_) disconnect(&server_->bedrockQuery(), nullptr, this, nullptr);
    server_ = manager_.active();
    notice_->clear();
    if (server_) {
        auto &companion = server_->companion();
        connect(&server_->bedrockQuery(), &BedrockQuery::changed, this, [this] {
            if (isVisible()) refresh();
        });
        connect(&companion, &CompanionConnection::snapshotChanged, this, [this] {
            if (isVisible() && !tableRefresh_.isActive()) tableRefresh_.start();
        });
        connect(&companion, &CompanionConnection::stateChanged, this, &PlayersPage::refresh);
        connect(&companion, &CompanionConnection::healthChanged, this, &PlayersPage::refresh);
        connect(&companion, &CompanionConnection::playerCountChanged, this, [this] {
            if (isVisible()) refreshSummary();
        });
        connect(&companion, &CompanionConnection::actionResult, this,
            [this](quint64, const QString &action, const QString &, bool ok, const QString &code) {
                notice_->setText(ok ? tr("%1 completed").arg(action) : tr("%1 · %2").arg(action, code));
            });
    }
    refresh();
}

void PlayersPage::refreshSummary()
{
    if (!server_) {
        summary_->setText(tr("Select a managed server"));
        return;
    }
    const auto &companion = server_->companion();
    const auto &current = companion.snapshot();
    const auto count = companion.supports("players") && !companion.telemetryStale()
        ? companion.onlinePlayers() : std::nullopt;
    const auto &bq = server_->bedrockQuery().latest();
    const bool online = server_->running();
    const int shownCount = count ? *count : (bq && online ? bq->online : 0);
    const int capVal = current.value("capacity").toInt(-1);
    const int shownCap = (capVal >= 0 && capVal <= 100000) ? capVal : (bq && bq->capacity > 0 ? bq->capacity : 100);
    const QString pingStr = current.value("ping").isDouble()
        ? tr("%1 ms").arg(current.value("ping").toDouble(), 0, 'f', 1)
        : (bq && online && bq->roundTripMs > 0 ? tr("%1 ms").arg(bq->roundTripMs) : tr("—"));
    if (kpiActivePlayers_)
        kpiActivePlayers_->setText(online ? QStringLiteral("%1 / %2").arg(shownCount).arg(shownCap) : QStringLiteral("0 / %1").arg(shownCap));
    if (kpiAvgPing_)
        kpiAvgPing_->setText(pingStr);
    if (kpiStaffOnline_) {
        int ops = 0;
        if (count) {
            for (const auto &v : current.value("players").toArray()) {
                if (v.toObject().value("op").toBool()) ++ops;
            }
        }
        kpiStaffOnline_->setText(tr("%1 Operators").arg(ops));
    }
    if (kpiDimensions_) {
        if (!online) {
            kpiDimensions_->setText(tr("Offline"));
        } else if (!count || shownCount == 0) {
            kpiDimensions_->setText(tr("None"));
        } else {
            QHash<QString, int> dimCounts;
            for (const auto &v : current.value("players").toArray()) {
                const QString rawDim = v.toObject().value(QStringLiteral("dimension")).toString().trimmed().toLower();
                QString friendly = tr("Overworld");
                if (rawDim.contains(QLatin1String("nether"))) friendly = tr("Nether");
                else if (rawDim.contains(QLatin1String("end"))) friendly = tr("End");
                else if (!rawDim.isEmpty() && !rawDim.contains(QLatin1String("overworld"))) {
                    friendly = rawDim;
                    friendly[0] = friendly[0].toUpper();
                }
                dimCounts[friendly] += 1;
            }
            if (dimCounts.isEmpty()) {
                kpiDimensions_->setText(tr("Overworld"));
            } else {
                QStringList parts;
                for (auto it = dimCounts.cbegin(); it != dimCounts.cend(); ++it)
                    parts << (dimCounts.size() == 1 ? it.key() : QStringLiteral("%1 (%2)").arg(it.key()).arg(it.value()));
                parts.sort();
                kpiDimensions_->setText(parts.join(QStringLiteral(" · ")));
            }
        }
    }
    const auto maximum = QString::number(shownCap);
    const auto numbers = (count || (bq && online))
        ? tr("%1 / %2 players · Avg ping %3").arg(shownCount).arg(maximum, pingStr)
        : tr("Player telemetry unavailable");
    summary_->setText(tr("%1 · %2 · %3").arg(server_->definition().name, companion.status(), numbers));
}

void PlayersPage::refresh()
{
    refreshSummary();
    const int tab = plugins_ ? 6 : qMax(0, tabs_->currentIndex());
    QJsonArray entries;
    if (server_) {
        auto &companion = server_->companion();
        const auto current = companion.supports("players") && !companion.telemetryStale()
            ? companion.snapshot() : QJsonObject{};
        if (tab == 0) entries = current.value("players").toArray();
        if (tab == 2 && companion.supports("bans")) entries = companion.bans();
        if (tab == 3 && companion.supports("allowlist")) entries = companion.allowlist().toArray();
        if (tab == 6 && companion.supports("plugins")) entries = companion.plugins();
        if (const auto *record = records_.data(server_->definition().id)) {
            if (tab == 1) for (const auto &player : record->history) entries.append(player);
            if (tab == 4) entries = record->activity;
            if (tab == 5) entries = record->audit;
        }
    }
    model_->replace(tab, entries);
    if (auto *hdr = table_->horizontalHeader()) {
        if (tab == 0 && model_->columnCount() == 5) {
            hdr->setStretchLastSection(false);
            hdr->setSectionResizeMode(0, QHeaderView::Stretch);
            hdr->setSectionResizeMode(1, QHeaderView::Interactive);
            hdr->setSectionResizeMode(2, QHeaderView::Interactive);
            hdr->setSectionResizeMode(3, QHeaderView::Interactive);
            hdr->setSectionResizeMode(4, QHeaderView::Stretch);
            if (table_->property("emOnlineColsSized").toInt() != 1) {
                table_->setColumnWidth(1, 110);
                table_->setColumnWidth(2, 185);
                table_->setColumnWidth(3, 95);
                table_->setProperty("emOnlineColsSized", 1);
            }
        } else {
            table_->setProperty("emOnlineColsSized", 0);
            hdr->setStretchLastSection(true);
            for (int c = 0; c < model_->columnCount(); ++c)
                hdr->setSectionResizeMode(c, QHeaderView::Interactive);
        }
    }
    emptyArtwork(empty_, server_ && !server_->companion().supports("players") ? "companion" : "players", entries.isEmpty());
    refreshDetails();
}

void PlayersPage::refreshDetails()
{
    const int tab = plugins_ ? 6 : qMax(0, tabs_->currentIndex());
    const auto row = model_->row(proxy_->mapToSource(table_->currentIndex()).row());
    const auto target = row.value("id").toString();
    details_->setText(tab == 3 ? server_ && server_->companion().supports("allowlist")
        ? (server_->companion().allowlist().isArray() ? tr("Saved allowlist entries") : tr("Waiting for the server’s saved allowlist"))
        : tr("The selected server has not advertised allowlist management.")
        : row.isEmpty() ? QString{} : plugins_
        ? tr("%1. API %2. %3").arg(row.value("name").toString(), row.value("api").toString(), row.value("description").toString())
        : tr("%1 · ID %2 · XUID %3 · %4").arg(row.value("name").toString(), target,
             row.value("xuid").toString(tr("N/A")),
             tab == 0 && row.value("mode").isDouble()
                 ? QStringList{tr("Survival"), tr("Creative"), tr("Adventure"), tr("Spectator")}.value(row.value("mode").toInt(), tr("N/A"))
                 : QString{}));
    if (tab == 0 && server_ && !target.isEmpty()) {
        auto details = details_->text();
        if (const auto *record = records_.data(server_->definition().id)) {
            const auto player = record->history.value(target);
            if (!player.isEmpty())
                details += tr("\nFirst observed %1 · Last observed %2")
                    .arg(timeText(player.value("first").toInteger()), timeText(player.value("last").toInteger()));
        }
        if (const auto location = row.value("location").toArray(); location.size() == 3)
            details += tr("\nLocation %1, %2, %3").arg(location[0].toDouble(), 0, 'f', 1)
                .arg(location[1].toDouble(), 0, 'f', 1).arg(location[2].toDouble(), 0, 'f', 1);
        details_->setText(details);
    }
    for (auto it = actions_.begin(); it != actions_.end(); ++it) {
        const auto &action = it.key();
        const bool visible = action == "export" ? tab == 5 : action == "unban" ? tab == 2
            : action == "copy" ? tab <= 2 : action.startsWith("allow") || action == "refresh" ? tab == 3 : tab == 0;
        const bool isConsoleFallback = action == "broadcast" || action == "allowAdd" || action == "allowRemove"
            || action == "allowOn" || action == "allowOff" || action == "kick" || action == "grantOp"
            || action == "removeOp" || action == "message";
        const bool supported = server_ && (action == "copy" || action == "export"
            || server_->companion().supports(action)
            || (isConsoleFallback && server_->running()));
        const bool selected = !target.isEmpty() || !row.value("name").toString().isEmpty()
            || action == "broadcast" || action == "export" || action == "refresh"
            || action == "allowAdd" || action == "allowOn" || action == "allowOff";
        it.value()->setVisible(visible);
        it.value()->setEnabled(supported && selected);
        it.value()->setToolTip(!supported ? tr("Start the server or connect Companion to use this action.") : QString{});
    }
}

void PlayersPage::send(const QString &action)
{
    const QPointer<ServerProcess> targetServer = server_;
    if (!targetServer) return;
    const auto row = model_->row(proxy_->mapToSource(table_->currentIndex()).row());
    auto target = row.value("id").toString();
    if (action == "copy") {
        QApplication::clipboard()->setText(target);
        return;
    }
    if (action == "export") {
        exportAudit();
        return;
    }
    const bool useCompanion = targetServer->companion().supports(action);
    const bool useConsoleFallback = !useCompanion && targetServer->running() && (
        action == "broadcast" || action == "allowAdd" || action == "allowRemove"
        || action == "allowOn" || action == "allowOff" || action == "kick"
        || action == "grantOp" || action == "removeOp" || action == "message");
    if (!useCompanion && !useConsoleFallback) {
        notice_->setText(tr("Start the server or connect Companion to run this action."));
        return;
    }
    QString message;
    unsigned banHours = 0;
    if (action == "allowAdd") {
        bool accepted = false;
        target = QInputDialog::getText(this, tr("Add to allowlist"), tr("Xbox gamertag"),
                                      QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || target.isEmpty()) return;
    }
    if (action == "allowRemove") target = row.value("name").toString();
    if (action == "message" || action == "broadcast" || action == "kick" || action == "ban") {
        bool accepted = false;
        message = QInputDialog::getText(this, tr("Player action"), tr("%1 · %2")
            .arg(targetServer->definition().name, row.value("name").toString(tr("Announcement"))),
            QLineEdit::Normal, {}, &accepted);
        if (!accepted) return;
    }
    if (action == "ban") {
        bool accepted = false;
        banHours = QInputDialog::getInt(this, tr("Ban duration"), tr("Hours (0 for permanent ban)"),
                                       0, 0, 8760, 1, &accepted);
        if (!accepted) return;
    }
    if ((action == "ban" || action == "unban" || action == "kick" || action == "grantOp" || action == "removeOp"
         || action.startsWith("allow"))
        && (!targetServer || QMessageBox::question(this, tr("Confirm player action"),
            tr("Run %1 on %2? %3").arg(action, targetServer->definition().name,
                action.startsWith("allow") ? target : row.value("name").toString()),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)) return;
    if (!targetServer || targetServer != server_) return;
    if (useConsoleFallback) {
        const QString playerName = row.value("name").toString().trimmed();
        const QString who = target.isEmpty() ? playerName : target;
        QString cmd;
        if (action == "broadcast") cmd = QStringLiteral("say %1").arg(message);
        else if (action == "allowAdd") cmd = QStringLiteral("allowlist add \"%1\"").arg(target);
        else if (action == "allowRemove") cmd = QStringLiteral("allowlist remove \"%1\"").arg(who);
        else if (action == "allowOn") cmd = QStringLiteral("allowlist on");
        else if (action == "allowOff") cmd = QStringLiteral("allowlist off");
        else if (action == "kick") cmd = QStringLiteral("kick \"%1\" %2").arg(playerName, message).trimmed();
        else if (action == "grantOp") cmd = QStringLiteral("op \"%1\"").arg(playerName);
        else if (action == "removeOp") cmd = QStringLiteral("deop \"%1\"").arg(playerName);
        else if (action == "message") cmd = QStringLiteral("tell \"%1\" %2").arg(playerName, message);
        if (!cmd.isEmpty()) {
            targetServer->submitCommand(cmd);
            notice_->setText(tr("Sent command to server console: %1").arg(cmd));
        }
        return;
    }
    notice_->setText(tr("Waiting for server response"));
    if (!targetServer->companion().request(action, action == "broadcast" ? QString{} : target, message, banHours))
        notice_->setText(tr("The action could not be queued."));
}

void PlayersPage::exportAudit()
{
    const auto *record = records_.data(server_->definition().id);
    if (!record) return;
    const auto audit = record->audit;
    const auto path = QFileDialog::getSaveFileName(this, tr("Export audit log"), "administrative-audit.json", tr("JSON (*.json)"));
    if (path.isEmpty()) return;
    QSaveFile file(path);
    const auto bytes = QJsonDocument(audit).toJson();
    const bool saved = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    notice_->setText(saved ? tr("Audit exported") : file.errorString());
}

#ifdef ENDSTONE_SMOKE_TEST
int runPhase5PlayerModel()
{
    RecordModel model(nullptr);
    QSortFilterProxyModel proxy;
    proxy.setSourceModel(&model);
    proxy.setFilterCaseSensitivity(Qt::CaseInsensitive);
    proxy.setFilterKeyColumn(-1);
    QJsonArray players;
    for (int count = 0; count < 100; ++count)
        players.append(QJsonObject{{"id", QString("fixture-%1").arg(count)},
            {"name", QString("Fixture player %1").arg(count)}, {"ping", count}});
    QElapsedTimer timer;
    timer.start();
    model.replace(0, players);
    const auto initial = timer.nsecsElapsed() / 1e6;
    const QPersistentModelIndex preserved(model.index(60, 0));
    players.removeFirst();
    auto changed = players.at(59).toObject();
    changed.insert("ping", 404);
    players.replace(59, changed);
    players.append(QJsonObject{{"id", "fixture-100"}, {"name", "Fixture player 100"}});
    timer.restart();
    model.replace(0, players);
    const auto update = timer.nsecsElapsed() / 1e6;
    timer.restart();
    proxy.setFilterFixedString("fixture player 60");
    const auto matching = proxy.rowCount();
    const auto search = timer.nsecsElapsed() / 1e6;
    if (!preserved.isValid() || model.rowCount() != 100 || preserved.data().toString() != "Fixture player 60"
        || model.index(preserved.row(), 3).data(Qt::UserRole).toInt() != 404 || matching != 1
        || model.index(99, 3).data().toString() != "N/A")
        return 1;
    std::fprintf(stderr, "100 synthetic players: populate %.3f ms, incremental update %.3f ms, search %.3f ms\n",
                 initial, update, search);
    return 0;
}
#endif
