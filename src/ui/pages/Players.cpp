#include "ui/pages/Players.hpp"
#include "players/PlayerRecords.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPropertyAnimation>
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
    {"name", "op", "ping", "world", "joined"}, {"name", "first", "last", "xuid"},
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
        static const QHash<QString, QString> names{{"name", tr("Name")}, {"joined", tr("Session")},
            {"op", tr("Operator")}, {"ping", tr("Ping (ms)")}, {"world", tr("World")}, {"first", tr("First observed")},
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
        const auto &field = fields[mode_][index.column()];
        const auto value = rows_[index.row()].value(field);
        if (role == Qt::UserRole) return value.isUndefined() || value.isNull() ? QVariant{} : value.toVariant();
        if (role != Qt::DisplayRole && role != Qt::ToolTipRole) return {};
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
    layout->setContentsMargins(28, 23, 28, 24);
    layout->addWidget(label(plugins_ ? tr("Plugins") : tr("Players"), "heading"));
    summary_ = label({}, "caption");
    layout->addWidget(summary_);
    tabs_ = new QTabBar;
    tabs_->setObjectName("playerTabs");
    if (!plugins_) {
        for (const auto &title : {tr("Online"), tr("History"), tr("Banned"), tr("Allowlist"), tr("Activity"), tr("Audit")})
            tabs_->addTab(title);
        layout->addWidget(tabs_);
    } else tabs_->hide();
    search_ = new QLineEdit;
    search_->setPlaceholderText(plugins_ ? tr("Search plugins") : tr("Search current tab"));
    search_->setAccessibleName(search_->placeholderText());
    layout->addWidget(search_);
    table_ = new QTableView;
    table_->setAlternatingRowColors(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setShowGrid(false);
    table_->verticalHeader()->hide();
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
        auto &motion = MotionController::instance();
        if (!animated_ || !motion.shouldAnimateWidget(table_, MotionController::Scope::TabIndicator)) return;
        const int dur = motion.effectiveDuration(design::motion::tabIndicatorMs, MotionController::Scope::TabIndicator);
        if (dur <= 0) return;
        const QRect target = table_->geometry();
        if (!target.isValid()) return;
        auto *animation = new QPropertyAnimation(table_, "geometry", table_);
        animation->setDuration(dur);
        animation->setEasingCurve(motion.effectiveEasing(MotionController::Scope::TabIndicator));
        animation->setStartValue(target.translated(0, 6));
        animation->setEndValue(target);
        motion.trackAnimation(animation);
        animation->start(QAbstractAnimation::DeleteWhenStopped);
    });
    connect(search_, &QLineEdit::textChanged, proxy_, &QSortFilterProxyModel::setFilterFixedString);
    connect(table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { refreshDetails(); });
    tableRefresh_.setSingleShot(true);
    tableRefresh_.setInterval(250);
    connect(&tableRefresh_, &QTimer::timeout, this, [this] {
        if (isVisible()) refresh();
    });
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
    server_ = manager_.active();
    notice_->clear();
    if (server_) {
        auto &companion = server_->companion();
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
    const auto capacity = current.value("capacity").toInt(-1);
    const auto maximum = capacity >= 0 && capacity <= 100000 ? QString::number(capacity) : tr("N/A");
    const auto numbers = count ? tr("%1 / %2 players · Avg ping %3").arg(*count).arg(maximum,
        current.value("ping").isDouble() ? tr("%1 ms").arg(current.value("ping").toDouble(), 0, 'f', 1) : tr("N/A"))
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
        const bool supported = server_ && (action == "copy" || action == "export" || server_->companion().supports(action));
        const bool selected = !target.isEmpty() || action == "broadcast" || action == "export" || action == "refresh"
            || (action.startsWith("allow") && (action != "allowRemove" || !row.value("name").toString().isEmpty()));
        it.value()->setVisible(visible);
        it.value()->setEnabled(supported && selected);
        it.value()->setToolTip(!supported ? tr("The selected server has not advertised this action.") : QString{});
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
    if (!targetServer->companion().supports(action)) return;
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
        || model.index(preserved.row(), 2).data().toInt() != 404 || matching != 1
        || model.index(99, 2).data().toString() != "N/A")
        return 1;
    std::fprintf(stderr, "100 synthetic players: populate %.3f ms, incremental update %.3f ms, search %.3f ms\n",
                 initial, update, search);
    return 0;
}
#endif
