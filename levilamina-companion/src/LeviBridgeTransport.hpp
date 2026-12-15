#pragma once

#include "companion/Frame.hpp"
#include "TelemetryCadence.hpp"

#include <nlohmann/json.hpp>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace levi_bridge {

using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

struct TickMeasurement {
    std::int64_t timeUtcMs = 0;
    std::optional<double> tps;
    std::optional<double> mspt;
    std::optional<int> onlinePlayers;
    int maxPlayers = 0;
    std::vector<std::string> capabilities;
};

struct LaunchConfig {
    std::string pipe;
    std::string key;
    std::string server;
    std::string session;
    std::string loaderVersion = "26.60.14";
    std::string bdsVersion = "1.26.60.6";
    std::chrono::milliseconds interval{telemetry::defaultIntervalMs};

    static std::optional<LaunchConfig> fromEnvironment();
};

class LeviBridgeServer {
public:
    explicit LeviBridgeServer(LaunchConfig config);
    ~LeviBridgeServer();
    LeviBridgeServer(const LeviBridgeServer &) = delete;
    LeviBridgeServer &operator=(const LeviBridgeServer &) = delete;

    bool connected() const { return generation_.load() != 0; }
    void publishTick(const TickMeasurement &tick);
    void pushPlayerEvent(const std::string &kind, const std::string &id, const std::string &name, std::int64_t timeUtcMs);

    static Json buildSnapshotJson(const TickMeasurement &tick, const std::string &loaderVersion, const std::string &bdsVersion);

private:
    void run(std::stop_token stop);

    LaunchConfig config_;
    std::atomic_uint64_t generation_{0};
    std::mutex mutex_;
    std::optional<Json> latest_;
    std::deque<Json> events_;
    std::jthread worker_;
};

} // namespace levi_bridge
