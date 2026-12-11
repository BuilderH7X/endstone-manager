#include "players/PlayerRecords.hpp"
#include "server/ServerManager.hpp"

#include <QDir>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

namespace {
qint64 utcNow() { return QDateTime::currentMSecsSinceEpoch(); }

void appendBounded(QJsonArray &array, QJsonObject value, int cap, qint64 oldest = 0)
{
    array.append(std::move(value));
    while (!array.isEmpty() && (array.size() > cap || array.first().toObject().value("time").toInteger() < oldest))
        array.removeFirst();
}

QJsonObject identity(const QJsonObject &event)
{
    return {{"id", event.value("id").toString().left(100)}, {"name", event.value("name").toString().left(256)},
        {"xuid", event.value("xuid").toString().left(32)}};
}
}

PlayerRecords::PlayerRecords(ServerManager &manager) : manager_(manager)
{
    timer_.setSingleShot(true);
    timer_.setInterval(2000);
    connect(&timer_, &QTimer::timeout, this, &PlayerRecords::save);
    connect(&manager_, &ServerManager::changed, this, &PlayerRecords::attach);
    attach();
}

PlayerRecords::~PlayerRecords() { save(); }

const PlayerRecords::Data *PlayerRecords::data(const QString &id) const
{
    const auto found = data_.constFind(id);
    return found == data_.cend() ? nullptr : &found.value();
}

QString PlayerRecords::filePath(const QString &id) const
{
    const auto base = QDir(manager_.dataDirectory()).filePath("player-records");
    return QDir(base).filePath(QString::fromLatin1(id.toUtf8().toHex()) + ".json");
}

void PlayerRecords::attach()
{
    for (auto *server : manager_.servers()) {
        const auto id = server->definition().id;
        if (attached_.contains(id)) continue;
        attached_.insert(id);
        connect(server, &QObject::destroyed, this, [this, id] { attached_.remove(id); });
        auto *connection = &server->companion();
        connect(connection, &CompanionConnection::snapshotChanged, this, [this, id, connection] {
            const auto now = utcNow();
            load(id);
            auto &record = data_[id];
            if (now - record.lastObserved < 30000) return;
            record.lastObserved = now;
            for (const auto &entry : connection->snapshot().value("players").toArray()) {
                auto player = identity(entry.toObject());
                const auto target = player.value("id").toString();
                if (target.isEmpty()) continue;
                const auto first = record.history.value(target).value("first").toInteger(now);
                player.insert("first", first);
                player.insert("last", now);
                if (record.history.size() >= 2000 && !record.history.contains(target)) continue;
                record.history.insert(target, std::move(player));
            }
            mark(id);
        });
        connect(connection, &CompanionConnection::playerEvent, this, [this, id](const QJsonObject &event) {
            load(id);
            auto item = identity(event);
            const auto now = utcNow();
            auto &record = data_[id];
            item.insert("event", event.value("event").toString());
            item.insert("time", event.value("time").toInteger(now));
            if (event.value("event").toString() == "chat") {
                item.insert("text", event.value("text").toString().left(256));
                appendBounded(record.activity, item, 500);
                mark(id);
                return;
            }
            const auto target = item.value("id").toString();
            if (record.history.contains(target) || record.history.size() < 2000) {
                auto player = record.history.value(target);
                player.insert("id", target);
                player.insert("name", item.value("name"));
                player.insert("first", player.value("first").toInteger(now));
                player.insert("last", now);
                record.history.insert(target, std::move(player));
            }
            appendBounded(record.activity, item, 500);
            mark(id);
        });
        connect(connection, &CompanionConnection::stateChanged, this, [this, id, connection] {
            const auto state = connection->state();
            if (state != CompanionConnection::State::Connected && state != CompanionConnection::State::Reconnecting) return;
            if (state == CompanionConnection::State::Reconnecting && connection->snapshot().isEmpty()) return;
            load(id);
            appendBounded(data_[id].activity, {{"time", utcNow()}, {"event", state == CompanionConnection::State::Connected
                ? "connected" : "disconnected"}}, 500);
            mark(id);
        });
        const auto audit = [this, id, server](quint64 request, const QString &action, const QString &target,
                                             const QString &result, const QString &code) {
            if (!QSettings().value("companion/audit", true).toBool()) return;
            load(id);
            const auto now = utcNow();
            auto &record = data_[id];
            appendBounded(record.audit, {{"time", now}, {"server", id}, {"session", qint64(server->session())},
                {"request", qint64(request)}, {"action", action}, {"target", target}, {"result", result}, {"code", code}}, 3000);
            if (result == "completed" && action != "refresh")
                appendBounded(record.activity, {{"time", now}, {"event", action}, {"id", target}}, 500);
            mark(id);
        };
        connect(connection, &CompanionConnection::actionRequested, this,
            [audit](quint64 request, const QString &action, const QString &target) {
                audit(request, action, target, "requested", {});
            });
        connect(connection, &CompanionConnection::actionResult, this,
            [audit](quint64 request, const QString &action, const QString &target, bool ok, const QString &code) {
                audit(request, action, target, ok ? "completed" : code.endsWith("outcome_unknown")
                    ? "outcome_unknown" : "failed", code);
            });
        if (QFileInfo::exists(filePath(id))) load(id);
    }
}

void PlayerRecords::load(const QString &id)
{
    if (data_.contains(id)) return;
    auto &record = data_[id];
    QFile input(filePath(id));
    if (!input.open(QIODevice::ReadOnly) || input.size() > 4 * 1024 * 1024) return;
    const auto root = QJsonDocument::fromJson(input.readAll()).object();
    const auto days = qBound(1, QSettings().value("companion/historyDays", 90).toInt(), 365);
    const auto oldest = utcNow() - days * 86400000LL;
    for (const auto &value : root.value("history").toArray()) {
        const auto entry = value.toObject();
        const auto target = entry.value("id").toString();
        if (!target.isEmpty() && entry.value("last").toInteger() >= oldest && record.history.size() < 2000)
            record.history.insert(target, entry);
    }
    for (const auto &value : root.value("activity").toArray())
        appendBounded(record.activity, value.toObject(), 500, oldest);
    for (const auto &value : root.value("audit").toArray())
        appendBounded(record.audit, value.toObject(), 3000, oldest);
}

void PlayerRecords::mark(const QString &id)
{
    dirty_.insert(id);
    if (!timer_.isActive()) timer_.start();
    emit changed(id);
}

void PlayerRecords::save()
{
    const auto paths = dirty_;
    for (const auto &id : paths) {
        const auto *record = data(id);
        if (!record) continue;
        const auto name = filePath(id);
        if (!QDir().mkpath(QFileInfo(name).absolutePath())) continue;
        auto history = QJsonArray{};
        for (const auto &player : record->history) history.append(player);
        const auto bytes = QJsonDocument(QJsonObject{{"history", history}, {"activity", record->activity},
                                                    {"audit", record->audit}}).toJson(QJsonDocument::Compact);
        QSaveFile file(name);
        if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit()) dirty_.remove(id);
    }
    if (!dirty_.isEmpty())
        emit manager_.message(tr("Some player records could not be saved."));
}
