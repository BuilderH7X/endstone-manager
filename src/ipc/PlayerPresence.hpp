#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <optional>

class PlayerPresence {
public:
    std::optional<int> online() const { return online_; }

    void observeSnapshot(const QJsonObject &snapshot)
    {
        const auto time = snapshot.value("time").toInteger();
        if (time < stamp_ || (eventDerived_ && time == stamp_)) return;
        stamp_ = time;
        eventDerived_ = false;
        completeRoster_ = false;
        roster_.clear();
        const auto count = snapshot.value("online").toInt(-1);
        online_ = count >= 0 && count <= 100000 ? std::optional(count) : std::nullopt;
        const auto rows = snapshot.value("players").toArray();
        if (!online_ || rows.size() != *online_ || rows.size() > 300) return;
        for (const auto &row : rows) {
            const auto id = row.toObject().value("id").toString();
            if (id.isEmpty() || id.size() > 128 || roster_.contains(id)) {
                roster_.clear();
                return;
            }
            roster_.insert(id);
        }
        completeRoster_ = true;
    }

    bool observeEvent(const QJsonObject &event)
    {
        const auto time = event.value("time").toInteger();
        if (!completeRoster_ || time < stamp_) return false;
        const auto id = event.value("id").toString();
        const auto kind = event.value("event").toString();
        if (id.isEmpty() || id.size() > 128) return false;
        if (kind == "join" && !roster_.contains(id) && roster_.size() < 300) roster_.insert(id);
        else if (kind != "quit" || !roster_.remove(id)) return false;
        online_ = static_cast<int>(roster_.size());
        stamp_ = time;
        eventDerived_ = true;
        return true;
    }

private:
    QSet<QString> roster_;
    std::optional<int> online_;
    qint64 stamp_ = 0;
    bool eventDerived_ = false, completeRoster_ = false;
};
