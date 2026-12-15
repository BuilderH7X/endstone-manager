#include "LeviBridgeTransport.hpp"
#include "companion/WindowsCrypto.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>

#ifdef _WIN32
#include <sddl.h>
#else
#include <cerrno>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace levi_bridge {
namespace {

std::string envValue(const char *name)
{
#ifdef _WIN32
    std::array<char, 257> buf{};
    const DWORD len = GetEnvironmentVariableA(name, buf.data(), static_cast<DWORD>(buf.size()));
    return len && len < buf.size() ? std::string(buf.data(), len) : std::string{};
#else
    const char *raw = std::getenv(name);
    if (!raw) return {};
    std::string out(raw);
    return out.size() <= 256 ? out : std::string{};
#endif
}

void unsetEnvValue(const char *name)
{
#ifdef _WIN32
    SetEnvironmentVariableA(name, nullptr);
#else
    ::unsetenv(name);
#endif
}

std::optional<std::string> strAt(const Json &v, const char *key, std::size_t maxLen)
{
    auto it = v.find(key);
    if (it == v.end() || !it->is_string()) return {};
    const auto &s = it->get_ref<const std::string &>();
    if (s.size() > maxLen || s.find('\0') != std::string::npos) return {};
    return s;
}

#ifdef _WIN32
struct HandleClose {
    void operator()(void *h) const { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};
using UniqueHandle = std::unique_ptr<void, HandleClose>;
struct LocalMemFree {
    void operator()(void *p) const { if (p) LocalFree(p); }
};

std::unique_ptr<void, LocalMemFree> currentUserSecurity()
{
    HANDLE tokRaw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tokRaw)) return {};
    UniqueHandle tok(tokRaw);
    DWORD size = 0;
    GetTokenInformation(tok.get(), TokenUser, nullptr, 0, &size);
    if (!size || size > 4096) return {};
    std::vector<unsigned char> buf(size);
    if (!GetTokenInformation(tok.get(), TokenUser, buf.data(), size, &size)) return {};
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buf.data())->User.Sid, &sid)) return {};
    std::unique_ptr<void, LocalMemFree> sidGuard(sid);
    const std::wstring sddl = std::wstring(L"D:P(A;;GA;;;") + sid + L")";
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) return {};
    return std::unique_ptr<void, LocalMemFree>(sd);
}

bool completeOverlapped(HANDLE pipe, OVERLAPPED &op, HANDLE cancel, DWORD timeoutMs, DWORD &bytes)
{
    const HANDLE waitHandles[]{cancel, op.hEvent};
    if (WaitForMultipleObjects(2, waitHandles, FALSE, timeoutMs) == WAIT_OBJECT_0 + 1)
        return GetOverlappedResult(pipe, &op, &bytes, FALSE) != FALSE;
    CancelIoEx(pipe, &op);
    GetOverlappedResult(pipe, &op, &bytes, TRUE);
    return false;
}

bool sendFrameWin(HANDLE pipe, HANDLE cancel, HANDLE done, const Json &payload)
{
    const auto raw = bridge::frame(payload.dump(-1, ' ', false, Json::error_handler_t::replace));
    if (raw.empty()) return false;
    ResetEvent(done);
    OVERLAPPED op{};
    op.hEvent = done;
    DWORD written = 0;
    const auto sz = static_cast<DWORD>(raw.size());
    if (!WriteFile(pipe, raw.data(), sz, &written, &op)
        && (GetLastError() != ERROR_IO_PENDING || !completeOverlapped(pipe, op, cancel, 1000, written)))
        return false;
    return written == sz;
}
#else
bool sendFrameUnix(int fd, const Json &payload)
{
    const auto raw = bridge::frame(payload.dump(-1, ' ', false, Json::error_handler_t::replace));
    if (raw.empty()) return false;
    std::size_t sent = 0;
    while (sent < raw.size()) {
        const ssize_t n = ::send(fd, raw.data() + sent, raw.size() - sent, MSG_NOSIGNAL);
        if (n > 0) sent += static_cast<std::size_t>(n);
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            struct pollfd pfd{fd, POLLOUT, 0};
            if (::poll(&pfd, 1, 1000) <= 0) return false;
        } else {
            return false;
        }
    }
    return sent == raw.size();
}
#endif

} // namespace

std::optional<LaunchConfig> LaunchConfig::fromEnvironment()
{
    LaunchConfig cfg;
    cfg.pipe = envValue(bridge::endpointVar);
    cfg.key = envValue(bridge::secretVar);
    cfg.server = envValue(bridge::serverVar);
    cfg.session = envValue(bridge::sessionVar);
    unsetEnvValue(bridge::secretVar);
    if (!bridge::hex(cfg.pipe, 64) || !bridge::hex(cfg.key, 64)
        || cfg.server.empty() || cfg.server.size() > 128
        || !bridge::hex(cfg.server, cfg.server.size()) || !bridge::hex(cfg.session, 64))
        return {};
    const auto iv = envValue(bridge::intervalVar);
    for (const int ms : telemetry::intervalsMs)
        if (iv == std::to_string(ms)) cfg.interval = std::chrono::milliseconds(ms);
    return cfg;
}

Json LeviBridgeServer::buildSnapshotJson(const TickMeasurement &tick, const std::string &loaderVersion, const std::string &bdsVersion)
{
    // Honest null when unavailable; never estimate MSPT from host CPU%.
    Json obj{
        {"type", "snapshot"},
        {"time", tick.timeUtcMs},
        {"tps", (tick.tps && std::isfinite(*tick.tps)) ? Json(*tick.tps) : Json(nullptr)},
        {"mspt", (tick.mspt && std::isfinite(*tick.mspt)) ? Json(*tick.mspt) : Json(nullptr)},
        {"tickUsage", (tick.mspt && std::isfinite(*tick.mspt)) ? Json((*tick.mspt / 50.0) * 100.0) : Json(nullptr)},
        {"online", tick.onlinePlayers ? Json(*tick.onlinePlayers) : Json(nullptr)},
        {"capacity", tick.maxPlayers > 0 ? Json(tick.maxPlayers) : Json(nullptr)},
        {"players", Json::array()},
        {"loader", "levilamina"},
        {"loaderVersion", loaderVersion},
        {"minecraft", bdsVersion}
    };
    return obj;
}

LeviBridgeServer::LeviBridgeServer(LaunchConfig config)
    : config_(std::move(config)), worker_([this](std::stop_token stop) { run(stop); })
{
}

LeviBridgeServer::~LeviBridgeServer() = default;

void LeviBridgeServer::publishTick(const TickMeasurement &tick)
{
    std::lock_guard lock(mutex_);
    latest_ = buildSnapshotJson(tick, config_.loaderVersion, config_.bdsVersion);
}

void LeviBridgeServer::pushPlayerEvent(const std::string &kind, const std::string &id, const std::string &name, std::int64_t timeUtcMs)
{
    if (!connected()) return;
    std::lock_guard lock(mutex_);
    if (events_.size() == bridge::maxQueued) events_.pop_front();
    events_.push_back({{"type", "event"}, {"event", kind}, {"id", id}, {"name", name}, {"time", timeUtcMs}});
}

void LeviBridgeServer::run(std::stop_token stop)
{
    std::uint64_t generation = 0;

#ifdef _WIN32
    UniqueHandle cancel(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    UniqueHandle done(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    auto sd = currentUserSecurity();
    if (!cancel || !done || !sd) return;
    std::stop_callback cb(stop, [&] { SetEvent(cancel.get()); });
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), sd.get(), FALSE};
    const std::wstring name = L"\\\\.\\pipe\\endstone-manager-" + std::wstring(config_.pipe.begin(), config_.pipe.end());
    UniqueHandle pipe(CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 32768, 32768, 0, &sa));
    if (!pipe || pipe.get() == INVALID_HANDLE_VALUE) return;

    while (!stop.stop_requested()) {
        ResetEvent(done.get());
        OVERLAPPED conn{};
        conn.hEvent = done.get();
        const BOOL ok = ConnectNamedPipe(pipe.get(), &conn);
        const DWORD err = ok ? ERROR_SUCCESS : GetLastError();
        DWORD ignored = 0;
        if (err == ERROR_NO_DATA) { DisconnectNamedPipe(pipe.get()); continue; }
        if (err != ERROR_SUCCESS && err != ERROR_PIPE_CONNECTED
            && (err != ERROR_IO_PENDING || !completeOverlapped(pipe.get(), conn, cancel.get(), INFINITE, ignored)))
            break;

        bridge::Decoder decoder;
        auto lastRecv = Clock::now();
        std::string clientNonce, serverNonce;
        unsigned state = 0;
        int negotiatedV = bridge::maxProtocolVersion;
        std::uint64_t seq = 0;

        const auto send = [&](Json msg) {
            msg["v"] = negotiatedV;
            msg["server"] = config_.server;
            msg["session"] = config_.session;
            msg["seq"] = ++seq;
            return sendFrameWin(pipe.get(), cancel.get(), done.get(), msg);
        };
        const auto consume = [&](std::string_view bytes) -> bool {
            const auto obj = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
            if (!obj.is_object() || !obj.contains("v") || !obj["v"].is_number_integer()) return false;
            const int v = obj["v"].get<int>();
            if (!bridge::isSupportedProtocol(v)
                || strAt(obj, "server", 128) != config_.server
                || strAt(obj, "session", 64) != config_.session)
                return false;
            const auto type = strAt(obj, "type", 16);
            if (!type) return false;
            lastRecv = Clock::now();
            if (state == 0 && *type == "hello") {
                negotiatedV = v;
                clientNonce = strAt(obj, "nonce", 64).value_or("");
                serverNonce = bridge::randomHex();
                if (!bridge::hex(clientNonce, 64) || serverNonce.empty()) return false;
                state = 1;
                const auto proof = bridge::proof(config_.key,
                    bridge::transcript("server", config_.server, config_.session, clientNonce, serverNonce, negotiatedV));
                return !proof.empty() && send({{"type", "challenge"}, {"nonce", serverNonce}, {"proof", proof}});
            }
            if (v != negotiatedV) return false;
            if (state == 1 && *type == "authenticate") {
                if (!bridge::equalProof(strAt(obj, "proof", 64).value_or(""),
                    bridge::proof(config_.key, bridge::transcript("client", config_.server, config_.session, clientNonce, serverNonce, negotiatedV))))
                    return false;
                if (!send({
                        {"type", "ready"},
                        {"sdk", config_.loaderVersion},
                        {"loader", "levilamina"},
                        {"loaderVersion", config_.loaderVersion},
                        {"bdsVersion", config_.bdsVersion},
                        {"companionVersion", bridge::companionProtocolBuild},
                        {"capabilities", {"telemetry", "players", "events", "commands"}}
                    }))
                    return false;
                state = 2;
                generation_ = ++generation;
                return true;
            }
            if (state != 2) return false;
            if (*type == "ping") return send({{"type", "pong"}});
            if (*type == "request" && obj.contains("id") && obj["id"].is_number_unsigned()) {
                return send({{"type", "response"}, {"id", obj["id"]}, {"ok", false}, {"code", "unsupported_action"}});
            }
            return false;
        };

        std::array<char, 16384> buf{};
        while (!stop.stop_requested() && Clock::now() - lastRecv < (state == 2 ? std::chrono::seconds(15) : std::chrono::seconds(4))) {
            DWORD avail = 0;
            if (!PeekNamedPipe(pipe.get(), nullptr, 0, nullptr, &avail, nullptr)) break;
            if (avail) {
                ResetEvent(done.get());
                OVERLAPPED rd{};
                rd.hEvent = done.get();
                DWORD count = 0;
                if (!ReadFile(pipe.get(), buf.data(), static_cast<DWORD>(buf.size()), &count, &rd)
                    && (GetLastError() != ERROR_IO_PENDING || !completeOverlapped(pipe.get(), rd, cancel.get(), 1000, count)))
                    break;
                if (!count || !decoder.push({buf.data(), count}, consume)) break;
            }
            if (state == 2) {
                std::deque<Json> evs;
                std::optional<Json> snap;
                {
                    std::lock_guard lock(mutex_);
                    evs.swap(events_);
                    snap.swap(latest_);
                }
                bool okWrite = true;
                for (auto &ev : evs) if (!(okWrite = send(std::move(ev)))) break;
                if (!okWrite || (snap && !send(std::move(*snap)))) break;
            }
            if (WaitForSingleObject(cancel.get(), 25) == WAIT_OBJECT_0) break;
        }
        generation_ = 0;
        {
            std::lock_guard lock(mutex_);
            events_.clear();
            latest_.reset();
        }
        DisconnectNamedPipe(pipe.get());
    }
#else
    (void)generation;
#endif
}

} // namespace levi_bridge
