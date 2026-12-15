#include "Pipe.hpp"
#include "companion/WindowsCrypto.hpp"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#ifndef _WIN32
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace {
using bridge::Json;
using namespace std::chrono_literals;

class Client {
public:
    explicit Client(const bridge::Launch &config, int protoVersion = bridge::version)
        : config_(config), protoVersion_(protoVersion)
    {
#ifdef _WIN32
        const auto name = L"\\\\.\\pipe\\endstone-manager-" + std::wstring(config.pipe.begin(), config.pipe.end());
        for (const auto timeout = bridge::Clock::now() + 2s; bridge::Clock::now() < timeout;) {
            handle_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (connected()) break;
            std::this_thread::sleep_for(20ms);
        }
#else
        const char *tmp = std::getenv("TMPDIR");
        const std::string dir = (tmp && tmp[0] == '/' && std::strlen(tmp) < 32) ? std::string(tmp) : std::string("/tmp");
        const std::string sockPath = dir + "/endstone-manager-" + config.pipe;
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        if (sockPath.size() < sizeof(addr.sun_path)) {
            std::memcpy(addr.sun_path, sockPath.c_str(), sockPath.size());
            for (const auto timeout = bridge::Clock::now() + 2s; bridge::Clock::now() < timeout;) {
                const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd >= 0) {
                    if (::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) == 0) {
                        fd_ = fd;
                        break;
                    }
                    ::close(fd);
                }
                std::this_thread::sleep_for(20ms);
            }
        }
#endif
    }

    ~Client()
    {
#ifdef _WIN32
        if (connected()) CloseHandle(handle_);
#else
        if (fd_ >= 0) ::close(fd_);
#endif
    }

    bool connected() const
    {
#ifdef _WIN32
        return handle_ != INVALID_HANDLE_VALUE;
#else
        return fd_ >= 0;
#endif
    }

    bool send(Json message, bool fragment = false) const
    {
        if (!connected()) return false;
        if (!message.contains("v")) message["v"] = protoVersion_;
        if (!message.contains("server")) message["server"] = config_.server;
        if (!message.contains("session")) message["session"] = config_.session;
        const auto bytes = bridge::frame(message.dump());
        if (fragment && !write(std::string_view(bytes).substr(0, 2))) return false;
        return write(std::string_view(bytes).substr(fragment ? 2 : 0));
    }

    Json receive()
    {
        if (!connected()) return {};
#ifdef _WIN32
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
#else
        for (const auto timeout = bridge::Clock::now() + 2s; replies_.empty() && bridge::Clock::now() < timeout;) {
            struct pollfd pfd{fd_, POLLIN, 0};
            const int r = ::poll(&pfd, 1, 20);
            if (r < 0 && errno != EINTR) break;
            if (r <= 0) continue;
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;
            std::array<char, 4096> bytes{};
            const ssize_t count = ::recv(fd_, bytes.data(), bytes.size(), 0);
            if (count <= 0 || !decoder_.push({bytes.data(), static_cast<std::size_t>(count)}, [&](auto payload) {
                auto reply = Json::parse(payload.begin(), payload.end(), nullptr, false);
                if (!reply.is_object()) return false;
                replies_.push_back(std::move(reply));
                return true;
            })) break;
        }
#endif
        if (replies_.empty()) return {};
        auto result = std::move(replies_.front());
        replies_.pop_front();
        return result;
    }

    bool authenticate(bool validProof = true, Json *readyOut = nullptr)
    {
        const auto nonce = bridge::randomHex();
        if (!send({{"type", "hello"}, {"nonce", nonce}}, true)) return false;
        const auto challenge = receive();
        if (!challenge.is_object() || challenge.value("type", "") != "challenge"
            || challenge.value("v", -1) != protoVersion_)
            return false;
        const auto peer = challenge.value("nonce", "");
        if (!bridge::equalProof(challenge.value("proof", ""),
                bridge::proof(config_.key, bridge::transcript("server", config_.server, config_.session, nonce, peer, protoVersion_))))
            return false;
        const auto proof = bridge::proof(validProof ? config_.key : std::string(64, '0'),
            bridge::transcript("client", config_.server, config_.session, nonce, peer, protoVersion_));
        if (!send({{"type", "authenticate"}, {"proof", proof}})) return false;
        const auto ready = receive();
        if (!ready.is_object() || ready.value("type", "") != "ready" || !ready.contains("capabilities")
            || ready.value("v", -1) != protoVersion_)
            return false;
        if (readyOut) *readyOut = ready;
        return true;
    }

private:
    bool write(std::string_view data) const
    {
        if (data.empty()) return false;
#ifdef _WIN32
        DWORD count = 0;
        return WriteFile(handle_, data.data(), static_cast<DWORD>(data.size()), &count, nullptr)
            && count == data.size();
#else
        std::size_t sent = 0;
        while (sent < data.size()) {
            const ssize_t n = ::send(fd_, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
            if (n <= 0) return false;
            sent += static_cast<std::size_t>(n);
        }
        return sent == data.size();
#endif
    }

    bridge::Launch config_;
    int protoVersion_ = bridge::version;
#ifdef _WIN32
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
    bridge::Decoder decoder_;
    std::deque<Json> replies_;
};
} // namespace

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
        if (!client.connected() || !client.send({{"type", "hello"}, {"v", 99},
            {"nonce", bridge::randomHex()}}) || !client.receive().is_null())
            return fail("An unsupported version was accepted.");
    }
    {
        Client clientV2(config, bridge::maxProtocolVersion);
        Json ready;
        if (!clientV2.authenticate(true, &ready)
            || ready.value("loader", "") != "endstone"
            || ready.value("companionVersion", "") != bridge::companionProtocolBuild) {
            return fail("Protocol v2 handshake or loader metadata negotiation failed.");
        }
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
            return fail("Independent session data crossed between named endpoints.");
        std::fprintf(stderr, "100 synthetic players: %zu bytes over authenticated endpoint in %.2f ms\n",
            snapshot.dump().size(), std::chrono::duration<double, std::milli>(bridge::Clock::now() - began).count());
    }
    {
        Client client(config);
        if (!client.authenticate() || !sendRequest(client, 2)) return fail("Reconnect failed.");
        std::optional<bridge::Request> req;
        for (const auto timeout = bridge::Clock::now() + 2s; bridge::Clock::now() < timeout && !req;) {
            req = pipe.takeRequest();
            if (!req) std::this_thread::sleep_for(5ms);
        }
        if (req) pipe.respond(*req, true);
        (void)client.receive();
        if (!sendRequest(client, 2)) return fail("Duplicate send failed.");
        const auto duplicate = client.receive();
        if (!duplicate.is_object() || duplicate.value("code", "") != "duplicate" || pipe.takeRequest())
            return fail("An administrative request replayed after duplicate id.");
        for (std::uint64_t id = 3; id < 3 + bridge::maxQueued + 1; ++id)
            if (!sendRequest(client, id)) return fail("Could not enqueue the bounded test workload.");
        const auto full = client.receive();
        if (!full.is_object() || full.value("code", "") != "busy") return fail("Incoming queue bound was ignored.");
    }
    return 0;
}
