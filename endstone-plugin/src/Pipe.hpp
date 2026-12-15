#pragma once

#include "companion/Frame.hpp"
#include "TelemetryCadence.hpp"
#include <nlohmann/json.hpp>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

namespace bridge {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

struct Launch {
    std::string pipe, key, server, session;
    std::chrono::milliseconds interval{telemetry::defaultIntervalMs};
    bool worlds = false, locations = false, chat = false;
    static std::optional<Launch> load();
};

struct Request {
    std::string action, target, text;
    std::uint64_t id = 0, generation = 0;
    unsigned durationHours = 0;
};

class Pipe {
public:
    explicit Pipe(Launch launch);
    ~Pipe();
    Pipe(const Pipe &) = delete;
    Pipe &operator=(const Pipe &) = delete;
    bool connected() const { return generation_.load() != 0; }
    std::chrono::milliseconds interval() const { return launch_.interval; }
    bool worlds() const { return launch_.worlds; }
    bool locations() const { return launch_.locations; }
    bool chat() const { return launch_.chat; }
    std::optional<Request> takeRequest();
    void publish(Json value);
    void event(Json value);
    void respond(const Request &request, bool success, std::string code = {});

private:
    void run();
    Launch launch_;
    std::atomic_uint64_t generation_ = 0;
    std::atomic_bool stop_{false};
    std::mutex mutex_;
    std::deque<Request> requests_;
    std::deque<Json> responses_, events_;
    std::optional<Json> latest_;
    bool overflow_ = false;
#ifdef _WIN32
    void *cancelEvent_ = nullptr;
#endif
    std::thread worker_;
};
}
