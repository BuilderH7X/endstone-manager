#include "Pipe.hpp"
#include "Version.hpp"

#include <endstone/plugin/plugin.h>
#include <endstone/event/player/player_join_event.h>
#include <endstone/event/player/player_chat_event.h>
#include <endstone/command/console_command_sender.h>
#include <endstone/event/player/player_kick_event.h>
#include <endstone/event/player/player_quit_event.h>
#include <endstone/level/dimension.h>
#include <endstone/scheduler/scheduler.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace {
using bridge::Clock;
using bridge::Json;

std::int64_t milliseconds()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string limit(std::string value, std::size_t maximum = 256)
{
    if (value.size() > maximum) value.resize(maximum);
    return value;
}

std::string identity(const endstone::Player &player)
{
    return player.getUniqueId().str();
}

std::string banIdentity(const endstone::PlayerBanEntry &entry)
{
    if (const auto uuid = entry.getUniqueId()) return uuid->str();
    if (const auto xuid = entry.getXuid(); xuid && !xuid->empty()) return "xuid:" + *xuid;
    return {};
}

bool gamertag(std::string_view text)
{
    if (text.empty() || text.size() > 32 || text.front() == ' ' || text.back() == ' ') return false;
    return std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
            || c == ' ' || c == '_' || c == '-';
    });
}

Json reading(float value)
{
    return std::isfinite(value) && value >= 0 ? Json(value) : Json(nullptr);
}

class BridgePlugin : public endstone::Plugin {
public:
    void onEnable() override
    {
        const auto &server = getServer();
        if (server.getVersion() != ENDSTONE_MANAGER_SDK || server.getMinecraftVersion() != ENDSTONE_MANAGER_BEDROCK) {
            getLogger().warning("Companion requires Endstone " ENDSTONE_MANAGER_SDK " and Minecraft " ENDSTONE_MANAGER_BEDROCK ".");
            return;
        }
        auto launch = bridge::Launch::load();
        if (!launch) {
            getLogger().info("Companion IPC inactive. Start through a paired local Endstone Manager.");
            return;
        }
        pipe_ = std::make_unique<bridge::Pipe>(std::move(*launch));
        registerEvent(&BridgePlugin::joined, *this, endstone::EventPriority::Monitor);
        registerEvent(&BridgePlugin::quit, *this, endstone::EventPriority::Monitor);
        registerEvent(&BridgePlugin::kicked, *this, endstone::EventPriority::Monitor, true);
        if (pipe_->chat()) registerEvent(&BridgePlugin::chatted, *this, endstone::EventPriority::Monitor, true);
        getServer().getScheduler().runTaskTimer(*this, [this] {
            if (!pipe_ || !pipe_->connected()) return;
            const auto start = Clock::now();
            tick();
            callbacks_[callbackCount_++ % callbacks_.size()] =
                std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        }, 1, 1);
    }

    void onDisable() override
    {
        getServer().getScheduler().cancelTasks(*this);
        pipe_.reset();
        joinedAt_.clear();
    }

private:
    void tick()
    {
        if (!pipe_ || !pipe_->connected()) return;
        for (int i = 0; i < 2; ++i) {
            const auto request = pipe_->takeRequest();
            if (!request) break;
            try {
                const auto code = perform(*request);
                pipe_->respond(*request, code.empty(), code);
            } catch (const std::exception &) {
                pipe_->respond(*request, false, "server_error");
            }
        }
        const auto now = Clock::now();
        if (now < nextSample_) return;
        const auto interval = pipe_->interval();
        nextSample_ = now - nextSample_ < interval ? nextSample_ + interval : now + interval;
        auto &server = getServer();
        const auto online = server.getOnlinePlayers();
        auto players = Json::array();
        std::int64_t pingSum = 0;
        unsigned validPings = 0;
        for (const auto *player : online) {
            if (!player) continue;
            const auto ping = player->getPing().count();
            if (ping >= 0) {
                pingSum += ping;
                ++validPings;
            }
            if (players.size() >= 300) continue;
            const auto id = identity(*player);
            auto entry = Json{{"id", id}, {"name", limit(player->getName())}, {"xuid", limit(player->getXuid(), 32)},
                {"op", player->isOp()}, {"ping", ping >= 0 ? Json(ping) : Json(nullptr)},
                {"mode", static_cast<int>(player->getGameMode())}};
            if (pipe_->worlds()) entry["world"] = limit(player->getDimension().getName());
            if (pipe_->locations()) {
                const auto point = player->getLocation();
                if (std::isfinite(point.getX()) && std::isfinite(point.getY()) && std::isfinite(point.getZ()))
                    entry["location"] = {point.getX(), point.getY(), point.getZ()};
            }
            if (const auto found = joinedAt_.find(id); found != joinedAt_.end()) entry["joined"] = found->second;
            players.push_back(std::move(entry));
        }
        // Inventory changes slowly and need not be collected every telemetry interval.
        auto snapshot = Json{{"type", "snapshot"}, {"time", milliseconds()}, {"online", online.size()},
            {"capacity", server.getMaxPlayers()}, {"ping", validPings ? Json(double(pingSum) / validPings) : Json(nullptr)},
            {"tps", reading(server.getCurrentTicksPerSecond())}, {"averageTps", reading(server.getAverageTicksPerSecond())},
            {"mspt", reading(server.getCurrentMillisecondsPerTick())},
            {"averageMspt", reading(server.getAverageMillisecondsPerTick())},
            {"tickUsage", reading(server.getCurrentTickUsage() * 100)},
            {"averageTickUsage", reading(server.getAverageTickUsage() * 100)}, {"players", std::move(players)}};
        snapshot["endstone"] = limit(server.getVersion());
        snapshot["minecraft"] = limit(server.getMinecraftVersion());
        snapshot["sampleIntervalMs"] = interval.count();
        const auto measured = std::min(callbackCount_, callbacks_.size());
        if (measured) {
            auto distribution = callbacks_;
            std::ranges::sort(distribution.begin(), distribution.begin() + measured);
            double elapsed = 0;
            for (std::size_t i = 0; i < measured; ++i) elapsed += distribution[i];
            snapshot["callbackUs"] = {{"average", elapsed / measured},
                {"p95", distribution[(measured - 1) * 95 / 100]}, {"samples", measured}};
        }
        if (now >= nextInventory_) {
            snapshot["bans"] = banSnapshot();
            snapshot["plugins"] = pluginSnapshot();
            snapshot["commands"] = commandSnapshot();
            nextInventory_ = now + std::chrono::seconds(10);
        }
        pipe_->publish(std::move(snapshot));
    }

    Json banSnapshot() const
    {
        auto result = Json::array();
        for (const auto &entry : getServer().getBanList().getEntries()) {
            if (result.size() >= 150) break;
            auto value = Json{{"id", banIdentity(*entry)}, {"name", limit(entry->getName())},
                {"reason", limit(entry->getReason())}, {"xuid", entry->getXuid().value_or("")}};
            if (const auto expires = entry->getExpiration())
                value["expires"] = std::chrono::duration_cast<std::chrono::milliseconds>(expires->time_since_epoch()).count();
            result.push_back(std::move(value));
        }
        return result;
    }

    Json pluginSnapshot() const
    {
        auto result = Json::array();
        for (const auto *plugin : getServer().getPluginManager().getPlugins()) {
            if (result.size() >= 75) break;
            const auto &meta = plugin->getDescription();
            auto authors = meta.getAuthors();
            auto dependencies = meta.getDepend();
            if (authors.size() > 8) authors.resize(8);
            if (dependencies.size() > 12) dependencies.resize(12);
            for (auto &author : authors) author = limit(std::move(author), 64);
            for (auto &dependency : dependencies) dependency = limit(std::move(dependency), 64);
            result.push_back({{"name", limit(meta.getName(), 96)}, {"version", limit(meta.getVersion(), 48)},
                {"description", limit(meta.getDescription(), 192)}, {"api", meta.getAPIVersion()},
                {"authors", std::move(authors)}, {"dependencies", std::move(dependencies)}, {"enabled", plugin->isEnabled()}});
        }
        return result;
    }

    Json commandSnapshot() const
    {
        auto result = Json::array();
        for (const auto *plugin : getServer().getPluginManager().getPlugins()) {
            if (!plugin->isEnabled()) continue;
            for (const auto &command : plugin->getDescription().getCommands()) {
                auto aliases = command.getAliases();
                auto usages = command.getUsages();
                if (aliases.size() > 8) aliases.resize(8);
                if (usages.size() > 8) usages.resize(8);
                for (auto &alias : aliases) alias = limit(std::move(alias), 48);
                for (auto &usage : usages) usage = limit(std::move(usage), 96);
                result.push_back({{"name", limit(command.getName(), 64)}, {"description", limit(command.getDescription(), 128)},
                    {"aliases", std::move(aliases)}, {"usages", std::move(usages)}});
                if (result.size() >= 80) return result;
            }
        }
        return result;
    }

    std::string perform(const bridge::Request &request)
    {
        auto &server = getServer();
        if (request.action == "refresh") {
            nextSample_ = nextInventory_ = {};
            return {};
        }
        if (request.action == "broadcast") {
            if (request.text.empty()) return "empty_message";
            server.broadcastMessage(request.text);
            return {};
        }
        if (request.action == "allowOn" || request.action == "allowOff" ||
            request.action == "allowAdd" || request.action == "allowRemove") {
            const bool playerAction = request.action == "allowAdd" || request.action == "allowRemove";
            if (playerAction && !gamertag(request.target)) return "invalid_gamertag";
            std::string command = request.action == "allowOn" ? "allowlist on" : request.action == "allowOff" ? "allowlist off"
                : request.action == "allowAdd" ? "allowlist add" : "allowlist remove";
            if (playerAction) command += " \"" + request.target + "\"";
            if (!server.dispatchCommand(server.getCommandSender(), std::move(command))) return "command_rejected";
            nextInventory_ = nextSample_ = {};
            return {};
        }
        auto &bans = server.getBanList();
        if (request.action == "unban") {
            if (request.target.empty()) return "missing_identity";
            for (const auto &entry : bans.getEntries()) {
                if (banIdentity(*entry) != request.target) continue;
                const auto name = entry->getName();
                const auto uuid = entry->getUniqueId();
                const auto xuid = entry->getXuid();
                bans.removeBan(name, uuid, xuid);
                nextInventory_ = {};
                return bans.isBanned(name, uuid, xuid) ? "verification_failed" : "";
            }
            return "not_banned";
        }
        const auto players = server.getOnlinePlayers();
        const auto match = std::ranges::find_if(players, [&](const auto *player) {
            return player && identity(*player) == request.target;
        });
        if (match == players.end()) return "player_offline";
        auto &player = **match;
        if (request.action == "message") {
            if (request.text.empty()) return "empty_message";
            player.sendMessage(request.text);
        } else if (request.action == "kick") {
            player.kick(request.text.empty() ? "Disconnected by a server operator." : request.text);
        } else if (request.action == "grantOp" || request.action == "removeOp") {
            const bool value = request.action == "grantOp";
            player.setOp(value);
            if (player.isOp() != value) return "verification_failed";
        } else if (request.action == "ban") {
            const auto name = player.getName();
            const auto uuid = player.getUniqueId();
            const auto value = player.getXuid();
            const auto xuid = value.empty() ? std::nullopt : std::optional(value);
            const auto reason = request.text.empty() ? std::nullopt : std::optional(request.text);
            if (request.durationHours)
                bans.addBan(name, uuid, xuid, reason, std::chrono::hours(request.durationHours), "Endstone Manager");
            else
                bans.addBan(name, uuid, xuid, reason, std::nullopt, "Endstone Manager");
            nextInventory_ = {};
            if (!bans.isBanned(name, uuid, xuid)) return "verification_failed";
            player.kick(request.text.empty() ? "Banned by a server operator." : request.text);
        } else {
            return "unsupported_action";
        }
        nextSample_ = {};
        return {};
    }

    void publishEvent(std::string_view kind, const endstone::Player &player)
    {
        if (!pipe_) return;
        pipe_->event({{"type", "event"}, {"event", kind}, {"id", identity(player)},
            {"name", limit(player.getName())}, {"time", milliseconds()}});
    }

    void joined(endstone::PlayerJoinEvent &event)
    {
        joinedAt_[identity(event.getPlayer())] = milliseconds();
        publishEvent("join", event.getPlayer());
    }

    void quit(endstone::PlayerQuitEvent &event)
    {
        joinedAt_.erase(identity(event.getPlayer()));
        publishEvent("quit", event.getPlayer());
    }

    void kicked(endstone::PlayerKickEvent &event) { publishEvent("kick", event.getPlayer()); }

    void chatted(endstone::PlayerChatEvent &event)
    {
        const auto &player = event.getPlayer();
        pipe_->event({{"type", "event"}, {"event", "chat"}, {"id", identity(player)},
            {"name", limit(player.getName())}, {"time", milliseconds()}, {"text", limit(event.getMessage())}});
    }

    std::unique_ptr<bridge::Pipe> pipe_;
    std::unordered_map<std::string, std::int64_t> joinedAt_;
    std::array<double, 128> callbacks_{};
    std::size_t callbackCount_ = 0;
    Clock::time_point nextSample_{}, nextInventory_{};
};
}

#ifdef _WIN32
extern "C" __declspec(dllexport) int ENDSTONE_MANAGER_SDK_MARKER() { return 1; }
#else
extern "C" __attribute__((visibility("default"), used)) int ENDSTONE_MANAGER_SDK_MARKER() { return 1; }
#endif

ENDSTONE_PLUGIN("manager_bridge", ENDSTONE_MANAGER_BRIDGE_VERSION, BridgePlugin)
{
    description = "Authenticated local Endstone Manager companion";
    authors = {"Endstone Manager contributors"};
}
