#include "Pipe.hpp"
#include "companion/WindowsCrypto.hpp"

#include <array>
#include <cstdio>
#include <memory>

namespace {
using bridge::Json;
using namespace std::chrono_literals;

class Client {
public:
    explicit Client(const bridge::Launch &config) : config_(config)
    {
        const auto name = L"\\\\.\\pipe\\endstone-manager-" + std::wstring(config.pipe.begin(), config.pipe.end());
        for (const auto timeout = bridge::Clock::now() + 2s; bridge::Clock::now() < timeout;) {
            handle_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (connected()) break;
            std::this_thread::sleep_for(20ms);
        }
    }
    ~Client() { if (connected()) CloseHandle(handle_); }
    bool connected() const { return handle_ != INVALID_HANDLE_VALUE; }
    bool send(Json message, bool fragment = false) const
    {
        if (!connected()) return false;
        if (!message.contains("v")) message["v"] = bridge::version;
        if (!message.contains("server")) message["server"] = config_.server;
        if (!message.contains("session")) message["session"] = config_.session;
        const auto bytes = bridge::frame(message.dump());
        if (fragment && !write(std::string_view(bytes).substr(0, 2))) return false;
        return write(std::string_view(bytes).substr(fragment ? 2 : 0));
    }
    Json receive()
    {
        if (!connected()) return {};
        for (const auto timeout = bridge::Clock::now() + 2s; replies_.empty() && bridge::Clock::now() < timeout;) {
            DWORD available = 0;
            if (!PeekNamedPipe(handle_, nullptr, 0, nullptr, &available, nullptr)) break;
            if (!available) {
                std::this_thread::sleep_for(10ms);
                continue;
            }
            std::array<char, 4096> bytes{};
            DWORD count = 0;
            if (!ReadFile(handle_, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr)
                || !decoder_.push({bytes.data(), count}, [&](auto payload) {
                    auto reply = Json::parse(payload.begin(), payload.end(), nullptr, false);
                    if (!reply.is_object()) return false;
                    replies_.push_back(std::move(reply));
                    return true;
                })) break;
        }
        if (replies_.empty()) return {};
        auto result = std::move(replies_.front());
        replies_.pop_front();
        return result;
    }
    bool authenticate(bool validProof = true)
    {
        const auto nonce = bridge::randomHex();
        if (!send({{"type", "hello"}, {"nonce", nonce}}, true)) return false;
        const auto challenge = receive();
        if (!challenge.is_object() || challenge.value("type", "") != "challenge") return false;
        const auto peer = challenge.value("nonce", "");
        if (!bridge::equalProof(challenge.value("proof", ""),
                bridge::proof(config_.key, bridge::transcript("server", config_.server, config_.session, nonce, peer))))
            return false;
        const auto proof = bridge::proof(validProof ? config_.key : std::string(64, '0'),
            bridge::transcript("client", config_.server, config_.session, nonce, peer));
        if (!send({{"type", "authenticate"}, {"proof", proof}})) return false;
        const auto ready = receive();
        return ready.is_object() && ready.value("type", "") == "ready" && ready.contains("capabilities");
    }

private:
    bool write(std::string_view data) const
    {
        DWORD count = 0;
        return !data.empty() && WriteFile(handle_, data.data(), static_cast<DWORD>(data.size()), &count, nullptr)
            && count == data.size();
    }
    bridge::Launch config_;
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    bridge::Decoder decoder_;
    std::deque<Json> replies_;
};
}

int main()
{
    const auto fail = [](const char *text) { std::fprintf(stderr, "%s\n", text); return 1; };
    bridge::Launch config{bridge::randomHex(), bridge::randomHex(), "f17e", bridge::randomHex()};
    bridge::Pipe pipe(config);
    {
        Client client(config);
        if (!client.connected() || !client.send({{"type", "request"}, {"id", 1}, {"action", "kick"},
            {"target", "test"}, {"text", ""}}) || !client.receive().is_null() || pipe.takeRequest())
            return fail("An unauthenticated request reached the server queue.");
    }
    {
        Client client(config);
        if (client.authenticate(false) || pipe.connected()) return fail("An incorrect key authenticated.");
    }
    {
        Client client(config);
        if (!client.connected() || !client.send({{"type", "hello"}, {"session", bridge::randomHex()},
            {"nonce", bridge::randomHex()}}) || !client.receive().is_null())
            return fail("An incorrect session was accepted.");
    }
    {
        Client client(config);
        if (!client.connected() || !client.send({{"type", "hello"}, {"v", 2},
            {"nonce", bridge::randomHex()}}) || !client.receive().is_null())
            return fail("An unsupported version was accepted.");
    }
    const auto sendRequest = [](const Client &client, std::uint64_t id) {
        return client.send({{"type", "request"}, {"id", id}, {"action", "refresh"}, {"target", ""}, {"text", ""}});
    };
    {
        Client client(config);
        if (!client.authenticate() || !sendRequest(client, 1)) return fail("Valid authentication failed.");
        std::optional<bridge::Request> request;
        for (const auto timeout = bridge::Clock::now() + 2s; bridge::Clock::now() < timeout && !request;) {
            request = pipe.takeRequest();
            if (!request) std::this_thread::sleep_for(5ms);
        }
        if (!request || request->id != 1 || request->action != "refresh") return fail("Valid request was lost.");
        pipe.respond(*request, true);
        const auto reply = client.receive();
        if (!reply.is_object() || reply.value("id", 0) != 1 || !reply.value("ok", false)) return fail("Response mismatch.");
        bridge::Launch secondConfig{bridge::randomHex(), bridge::randomHex(), "f17f", bridge::randomHex()};
        bridge::Pipe secondPipe(secondConfig);
        Client second(secondConfig);
        if (!second.authenticate() || !sendRequest(second, 1)) return fail("Independent server authentication failed.");
        const auto began = bridge::Clock::now();
        auto players = Json::array();
        for (int i = 0; i < 100; ++i)
            players.push_back({{"id", "fixture-" + std::to_string(i)}, {"name", "Fixture player"}, {"ping", i}});
        secondPipe.publish({{"type", "snapshot"}, {"players", std::move(players)}});
        const auto snapshot = second.receive();
        if (pipe.takeRequest() || !snapshot.is_object() || snapshot.value("server", "") != secondConfig.server
            || snapshot.value("session", "") != secondConfig.session || snapshot.at("players").size() != 100)
            return fail("Independent session data crossed between named pipes.");
        std::fprintf(stderr, "100 synthetic players: %zu bytes over authenticated pipe in %.2f ms\n",
            snapshot.dump().size(), std::chrono::duration<double, std::milli>(bridge::Clock::now() - began).count());
    }
    {
        Client client(config);
        if (!client.authenticate() || !sendRequest(client, 1)) return fail("Reconnect failed.");
        const auto duplicate = client.receive();
        if (!duplicate.is_object() || duplicate.value("code", "") != "duplicate" || pipe.takeRequest())
            return fail("An administrative request replayed after reconnect.");
        for (std::uint64_t id = 2; id < 2 + bridge::maxQueued + 1; ++id)
            if (!sendRequest(client, id)) return fail("Could not enqueue the bounded test workload.");
        const auto full = client.receive();
        if (!full.is_object() || full.value("code", "") != "busy") return fail("Incoming queue bound was ignored.");
    }
    return 0;
}
