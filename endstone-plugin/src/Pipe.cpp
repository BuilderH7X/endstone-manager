#include "Pipe.hpp"
#include "Version.hpp"

#include "companion/WindowsCrypto.hpp"
#include <array>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

#ifdef _WIN32
#include <sddl.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace bridge {
namespace {

std::string environment(const char *name)
{
#ifdef _WIN32
    std::array<char, 257> value{};
    const auto length = GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
    return length && length < value.size() ? std::string(value.data(), length) : std::string{};
#else
    const char *raw = std::getenv(name);
    if (!raw) return {};
    std::string out(raw);
    return out.size() <= 256 ? out : std::string{};
#endif
}

void clearEnvVar(const char *name)
{
#ifdef _WIN32
    SetEnvironmentVariableA(name, nullptr);
#else
    ::unsetenv(name);
#endif
}

std::optional<std::string> stringAt(const Json &value, const char *name, std::size_t maximum)
{
    auto field = value.find(name);
    if (field == value.end() || !field->is_string()) return {};
    const auto &text = field->get_ref<const std::string &>();
    if (text.size() > maximum || text.find('\0') != std::string::npos) return {};
    return text;
}

bool allowed(std::string_view action)
{
    constexpr std::string_view actions[]{
        "message", "kick", "ban", "unban", "grantOp", "removeOp", "broadcast", "refresh",
        "allowAdd", "allowRemove", "allowOn", "allowOff"};
    for (const auto candidate : actions)
        if (candidate == action) return true;
    return false;
}

Json readAllowlist()
{
    // Read-only view of server-owned allowlist.json without traversing symlinks/reparse points.
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(L"allowlist.json");
    if (attributes == INVALID_FILE_ATTRIBUTES) return {};
    if (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return {};
#else
    struct stat st{};
    if (::lstat("allowlist.json", &st) != 0 || !S_ISREG(st.st_mode)) return {};
#endif
    std::ifstream input(std::filesystem::path("allowlist.json"), std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    if (!input || size <= 0 || size > 128 * 1024) return {};
    std::string bytes(static_cast<std::size_t>(size), '\0');
    input.seekg(0);
    if (!input.read(bytes.data(), size)) return {};
    const auto parsed = Json::parse(bytes, nullptr, false);
    if (!parsed.is_array()) return {};
    Json rows = Json::array();
    for (const auto &row : parsed) {
        if (rows.size() == 300) break;
        if (!row.is_object()) continue;
        const auto name = stringAt(row, "name", 96);
        if (!name || name->empty()) continue;
        rows.push_back({{"name", *name}, {"xuid", stringAt(row, "xuid", 32).value_or("")},
            {"bypassLimit", row.contains("ignoresPlayerLimit") && row["ignoresPlayerLimit"] == true}});
    }
    return rows;
}

#ifdef _WIN32
struct Close {
    void operator()(void *handle) const
    {
        if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
};
using Handle = std::unique_ptr<void, Close>;
struct Free {
    void operator()(void *pointer) const { if (pointer) LocalFree(pointer); }
};

std::unique_ptr<void, Free> userDescriptor()
{
    HANDLE tokenValue = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tokenValue)) return {};
    Handle token(tokenValue);
    DWORD size = 0;
    GetTokenInformation(token.get(), TokenUser, nullptr, 0, &size);
    if (!size || size > 4096) return {};
    std::vector<unsigned char> buffer(size);
    if (!GetTokenInformation(token.get(), TokenUser, buffer.data(), size, &size)) return {};
    LPWSTR user = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid, &user)) return {};
    std::unique_ptr<void, Free> userMemory(user);
    const std::wstring sddl = std::wstring(L"D:P(A;;GA;;;") + user + L")";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1,
                                                               &descriptor, nullptr))
        return {};
    return std::unique_ptr<void, Free>(descriptor);
}

bool complete(HANDLE pipe, OVERLAPPED &op, HANDLE cancel, DWORD timeout, DWORD &transferred)
{
    const HANDLE events[]{cancel, op.hEvent};
    if (WaitForMultipleObjects(2, events, FALSE, timeout) == WAIT_OBJECT_0 + 1)
        return GetOverlappedResult(pipe, &op, &transferred, FALSE) != FALSE;
    CancelIoEx(pipe, &op);
    GetOverlappedResult(pipe, &op, &transferred, TRUE);
    return false;
}

bool writeFrameWin(HANDLE pipe, HANDLE cancel, HANDLE done, const Json &value)
{
    const auto bytes = frame(value.dump(-1, ' ', false, Json::error_handler_t::replace));
    if (bytes.empty()) return false;
    ResetEvent(done);
    OVERLAPPED op{};
    op.hEvent = done;
    DWORD count = 0;
    const auto size = static_cast<DWORD>(bytes.size());
    if (!WriteFile(pipe, bytes.data(), size, &count, &op)
        && (GetLastError() != ERROR_IO_PENDING || !complete(pipe, op, cancel, 1000, count)))
        return false;
    return count == size;
}
#else
struct FdClose {
    void operator()(int *fd) const
    {
        if (fd) {
            if (*fd >= 0) ::close(*fd);
            delete fd;
        }
    }
};
using UniqueFd = std::unique_ptr<int, FdClose>;

std::string linuxSocketDir()
{
    const char *tmp = std::getenv("TMPDIR");
    if (tmp && tmp[0] == '/' && std::strlen(tmp) < 32)
        return std::string(tmp);
    return "/tmp";
}

bool writeFrameUnix(int fd, const Json &value)
{
    const auto bytes = frame(value.dump(-1, ' ', false, Json::error_handler_t::replace));
    if (bytes.empty()) return false;
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        const ssize_t n = ::send(fd, bytes.data() + sent, bytes.size() - sent, MSG_NOSIGNAL);
        if (n > 0) {
            sent += static_cast<std::size_t>(n);
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            struct pollfd pfd{fd, POLLOUT, 0};
            if (::poll(&pfd, 1, 1000) <= 0) return false;
        } else {
            return false;
        }
    }
    return sent == bytes.size();
}
#endif

} // namespace

std::optional<Launch> Launch::load()
{
    Launch value{environment(endpointVar), environment(secretVar), environment(serverVar), environment(sessionVar)};
    clearEnvVar(secretVar);
    if (!hex(value.pipe, 64) || !hex(value.key, 64) || value.server.empty() || value.server.size() > 128
        || !hex(value.server, value.server.size()) || !hex(value.session, 64))
        return {};
    const auto requestedInterval = environment(intervalVar);
    for (const int interval : telemetry::intervalsMs)
        if (requestedInterval == std::to_string(interval)) value.interval = std::chrono::milliseconds(interval);
    value.worlds = environment(worldVar) == "1";
    value.locations = environment(locationVar) == "1";
    value.chat = environment(chatVar) == "1";
    return value;
}

Pipe::Pipe(Launch launch) : launch_(std::move(launch))
{
#ifdef _WIN32
    cancelEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
#endif
    worker_ = std::thread([this] { run(); });
}

Pipe::~Pipe()
{
    stop_.store(true);
#ifdef _WIN32
    if (cancelEvent_) SetEvent(static_cast<HANDLE>(cancelEvent_));
#endif
    if (worker_.joinable()) worker_.join();
#ifdef _WIN32
    if (cancelEvent_) {
        CloseHandle(static_cast<HANDLE>(cancelEvent_));
        cancelEvent_ = nullptr;
    }
#endif
}

std::optional<Request> Pipe::takeRequest()
{
    std::lock_guard lock(mutex_);
    if (requests_.empty()) return {};
    auto request = std::move(requests_.front());
    requests_.pop_front();
    return request.generation == generation_.load() ? std::optional(std::move(request)) : std::nullopt;
}

void Pipe::publish(Json value)
{
    std::lock_guard lock(mutex_);
    latest_ = std::move(value);
}

void Pipe::event(Json value)
{
    if (!connected()) return;
    std::lock_guard lock(mutex_);
    if (events_.size() == maxQueued) events_.pop_front();
    events_.push_back(std::move(value));
}

void Pipe::respond(const Request &request, bool success, std::string code)
{
    std::lock_guard lock(mutex_);
    if (request.generation != generation_.load()) return;
    if (responses_.size() == maxQueued) {
        overflow_ = true;
        return;
    }
    responses_.push_back({{"type", "response"}, {"id", request.id}, {"ok", success}, {"code", std::move(code)}});
}

void Pipe::run()
{
    std::uint64_t generation = 0;

    auto handleConnection = [&](auto sendRaw) {
        Decoder decoder;
        auto received = Clock::now();
        std::string clientNonce, serverNonce;
        unsigned handshake = 0;
        int negotiatedVersion = version;
        std::uint64_t sequence = 0;
        std::uint64_t requestHighWater = 0;

        const auto send = [&](Json message) {
            message["v"] = negotiatedVersion;
            message["server"] = launch_.server;
            message["session"] = launch_.session;
            message["seq"] = ++sequence;
            return sendRaw(message);
        };

        const auto consume = [&](std::string_view bytes) -> bool {
            const auto object = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
            if (!object.is_object() || !object.contains("v") || !object["v"].is_number_integer())
                return false;
            const int msgV = object["v"].get<int>();
            if (!isSupportedProtocol(msgV)
                || stringAt(object, "server", 128) != launch_.server
                || stringAt(object, "session", 64) != launch_.session)
                return false;
            const auto type = stringAt(object, "type", 16);
            if (!type) return false;
            received = Clock::now();

            if (handshake == 0 && *type == "hello") {
                negotiatedVersion = msgV;
                clientNonce = stringAt(object, "nonce", 64).value_or("");
                serverNonce = randomHex();
                if (!hex(clientNonce, 64) || serverNonce.empty()) return false;
                handshake = 1;
                const auto digest = proof(launch_.key,
                    transcript("server", launch_.server, launch_.session, clientNonce, serverNonce, negotiatedVersion));
                return !digest.empty() && send({{"type", "challenge"}, {"nonce", serverNonce}, {"proof", digest}});
            }
            if (msgV != negotiatedVersion) return false;
            if (handshake == 1 && *type == "authenticate") {
                if (!equalProof(stringAt(object, "proof", 64).value_or(""),
                    proof(launch_.key, transcript("client", launch_.server, launch_.session, clientNonce, serverNonce, negotiatedVersion))))
                    return false;
                Json readyMsg{
                    {"type", "ready"},
                    {"sdk", ENDSTONE_MANAGER_SDK},
                    {"loader", "endstone"},
                    {"loaderVersion", ENDSTONE_MANAGER_SDK},
                    {"bdsVersion", ENDSTONE_MANAGER_BEDROCK},
                    {"companionVersion", companionProtocolBuild},
                    {"capabilities", {"telemetry", "fast_telemetry", "players", "events", "plugins", "bans", "commands", "allowlist",
                        "message", "kick", "ban", "unban", "grantOp", "removeOp", "broadcast", "refresh",
                        "allowAdd", "allowRemove", "allowOn", "allowOff"}}
                };
                if (!send(std::move(readyMsg)))
                    return false;
                handshake = 2;
                generation_ = ++generation;
                return true;
            }
            if (handshake != 2) return false;
            if (*type == "ping") return send({{"type", "pong"}});
            if (*type != "request" || !object.contains("id") || !object["id"].is_number_unsigned())
                return false;
            const auto id = object["id"].get<std::uint64_t>();
            if (!id || id > 9007199254740991ULL) return false;
            if (id <= requestHighWater)
                return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "duplicate"}});
            requestHighWater = id;
            const auto action = stringAt(object, "action", 24);
            const auto target = stringAt(object, "target", 100);
            const auto text = stringAt(object, "text", 512);
            const auto duration = object.find("durationHours");
            if (!action || !allowed(*action) || !target || !text ||
                (duration != object.end() && (!duration->is_number_unsigned()
                    || duration->get<std::uint64_t>() > 8760 || *action != "ban")))
                return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "invalid_request"}});
            {
                std::lock_guard lock(mutex_);
                if (requests_.size() < maxQueued) {
                    requests_.push_back({*action, *target, *text, id, generation,
                        duration == object.end() ? 0U : duration->get<unsigned>()});
                    return true;
                }
            }
            return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "busy"}});
        };

        return std::tuple{std::move(decoder), received, handshake, send, consume};
    };

#ifdef _WIN32
    HANDLE cancel = static_cast<HANDLE>(cancelEvent_);
    Handle done(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    auto descriptor = userDescriptor();
    if (!cancel || !done || !descriptor) return;
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor.get(), FALSE};
    const std::wstring name = L"\\\\.\\pipe\\endstone-manager-" + std::wstring(launch_.pipe.begin(), launch_.pipe.end());
    Handle pipe(CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                 PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                 1, 32768, 32768, 0, &security));
    if (!pipe || pipe.get() == INVALID_HANDLE_VALUE) return;

    while (!stop_.load()) {
        ResetEvent(done.get());
        OVERLAPPED connect{};
        connect.hEvent = done.get();
        const BOOL connecting = ConnectNamedPipe(pipe.get(), &connect);
        const DWORD error = connecting ? ERROR_SUCCESS : GetLastError();
        DWORD transferred = 0;
        if (error == ERROR_NO_DATA) {
            DisconnectNamedPipe(pipe.get());
            continue;
        }
        if (error != ERROR_SUCCESS && error != ERROR_PIPE_CONNECTED
            && (error != ERROR_IO_PENDING || !complete(pipe.get(), connect, cancel, INFINITE, transferred)))
            break;

        auto decoder = Decoder{};
        auto received = Clock::now();
        std::string clientNonce, serverNonce;
        unsigned handshake = 0;
        int negotiatedVersion = version;
        std::uint64_t sequence = 0;
        std::uint64_t requestHighWater = 0;
        const auto send = [&](Json message) {
            message["v"] = negotiatedVersion;
            message["server"] = launch_.server;
            message["session"] = launch_.session;
            message["seq"] = ++sequence;
            return writeFrameWin(pipe.get(), cancel, done.get(), message);
        };
        const auto consume = [&](std::string_view bytes) -> bool {
            const auto object = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
            if (!object.is_object() || !object.contains("v") || !object["v"].is_number_integer())
                return false;
            const int msgV = object["v"].get<int>();
            if (!isSupportedProtocol(msgV)
                || stringAt(object, "server", 128) != launch_.server
                || stringAt(object, "session", 64) != launch_.session)
                return false;
            const auto type = stringAt(object, "type", 16);
            if (!type) return false;
            received = Clock::now();
            if (handshake == 0 && *type == "hello") {
                negotiatedVersion = msgV;
                clientNonce = stringAt(object, "nonce", 64).value_or("");
                serverNonce = randomHex();
                if (!hex(clientNonce, 64) || serverNonce.empty()) return false;
                handshake = 1;
                const auto digest = proof(launch_.key,
                    transcript("server", launch_.server, launch_.session, clientNonce, serverNonce, negotiatedVersion));
                return !digest.empty() && send({{"type", "challenge"}, {"nonce", serverNonce}, {"proof", digest}});
            }
            if (msgV != negotiatedVersion) return false;
            if (handshake == 1 && *type == "authenticate") {
                if (!equalProof(stringAt(object, "proof", 64).value_or(""),
                    proof(launch_.key, transcript("client", launch_.server, launch_.session, clientNonce, serverNonce, negotiatedVersion))))
                    return false;
                if (!send({{"type", "ready"}, {"sdk", ENDSTONE_MANAGER_SDK}, {"loader", "endstone"},
                    {"loaderVersion", ENDSTONE_MANAGER_SDK}, {"bdsVersion", ENDSTONE_MANAGER_BEDROCK}, {"companionVersion", companionProtocolBuild},
                    {"capabilities", {"telemetry", "fast_telemetry", "players", "events", "plugins", "bans", "commands", "allowlist",
                        "message", "kick", "ban", "unban", "grantOp", "removeOp", "broadcast", "refresh",
                        "allowAdd", "allowRemove", "allowOn", "allowOff"}}}))
                    return false;
                handshake = 2;
                generation_ = ++generation;
                return true;
            }
            if (handshake != 2) return false;
            if (*type == "ping") return send({{"type", "pong"}});
            if (*type != "request" || !object.contains("id") || !object["id"].is_number_unsigned())
                return false;
            const auto id = object["id"].get<std::uint64_t>();
            if (!id || id > 9007199254740991ULL) return false;
            if (id <= requestHighWater)
                return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "duplicate"}});
            requestHighWater = id;
            const auto action = stringAt(object, "action", 24);
            const auto target = stringAt(object, "target", 100);
            const auto text = stringAt(object, "text", 512);
            const auto duration = object.find("durationHours");
            if (!action || !allowed(*action) || !target || !text ||
                (duration != object.end() && (!duration->is_number_unsigned()
                    || duration->get<std::uint64_t>() > 8760 || *action != "ban")))
                return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "invalid_request"}});
            {
                std::lock_guard lock(mutex_);
                if (requests_.size() < maxQueued) {
                    requests_.push_back({*action, *target, *text, id, generation,
                        duration == object.end() ? 0U : duration->get<unsigned>()});
                    return true;
                }
            }
            return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "busy"}});
        };
        std::array<char, 16384> bytes{};
        while (!stop_.load() && Clock::now() - received < (handshake == 2 ? std::chrono::seconds(15)
                                                                                 : std::chrono::seconds(4))) {
            DWORD waiting = 0;
            if (!PeekNamedPipe(pipe.get(), nullptr, 0, nullptr, &waiting, nullptr)) break;
            if (waiting) {
                ResetEvent(done.get());
                OVERLAPPED read{};
                read.hEvent = done.get();
                DWORD count = 0;
                if (!ReadFile(pipe.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &count, &read)
                    && (GetLastError() != ERROR_IO_PENDING || !complete(pipe.get(), read, cancel, 1000, count)))
                    break;
                if (!count || !decoder.push({bytes.data(), count}, consume)) break;
            }
            if (handshake == 2) {
                std::deque<Json> replies, events;
                std::optional<Json> snapshot;
                {
                    std::lock_guard lock(mutex_);
                    if (overflow_) break;
                    replies.swap(responses_);
                    events.swap(events_);
                    snapshot.swap(latest_);
                }
                bool success = true;
                for (auto &response : replies) if (!(success = send(std::move(response)))) break;
                if (!success) break;
                for (auto &event : events) if (!(success = send(std::move(event)))) break;
                if (snapshot && snapshot->contains("plugins")) {
                    (*snapshot)["allowlist"] = readAllowlist();
                }
                if (!success || (snapshot && !send(std::move(*snapshot)))) break;
            }
            if (WaitForSingleObject(cancel, 25) == WAIT_OBJECT_0) break;
        }
        generation_ = 0;
        {
            std::lock_guard lock(mutex_);
            requests_.clear();
            responses_.clear();
            events_.clear();
            latest_.reset();
            overflow_ = false;
        }
        DisconnectNamedPipe(pipe.get());
    }
    (void)handleConnection;
#else
    (void)handleConnection;
    const std::string sockPath = linuxSocketDir() + "/endstone-manager-" + launch_.pipe;
    if (sockPath.size() >= sizeof(sockaddr_un::sun_path)) return;

    const int rawListen = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (rawListen < 0) return;
    UniqueFd listenFd(new int(rawListen));

    ::unlink(sockPath.c_str());
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, sockPath.c_str(), sockPath.size());
    if (::bind(*listenFd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) != 0) return;
    ::chmod(sockPath.c_str(), 0600);
    if (::listen(*listenFd, 2) != 0) {
        ::unlink(sockPath.c_str());
        return;
    }

    const uid_t myUid = ::geteuid();
    while (!stop_.load()) {
        struct pollfd lpfd{*listenFd, POLLIN, 0};
        const int pr = ::poll(&lpfd, 1, 50);
        if (pr <= 0) continue;
        const int rawClient = ::accept4(*listenFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (rawClient < 0) continue;
        UniqueFd clientFd(new int(rawClient));

        struct ucred cred{};
        socklen_t credLen = sizeof(cred);
        if (::getsockopt(*clientFd, SOL_SOCKET, SO_PEERCRED, &cred, &credLen) != 0 || cred.uid != myUid)
            continue;

        Decoder decoder;
        auto received = Clock::now();
        std::string clientNonce, serverNonce;
        unsigned handshake = 0;
        int negotiatedVersion = version;
        std::uint64_t sequence = 0;
        std::uint64_t requestHighWater = 0;

        const auto send = [&](Json message) {
            message["v"] = negotiatedVersion;
            message["server"] = launch_.server;
            message["session"] = launch_.session;
            message["seq"] = ++sequence;
            return writeFrameUnix(*clientFd, message);
        };
        const auto consume = [&](std::string_view bytes) -> bool {
            const auto object = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
            if (!object.is_object() || !object.contains("v") || !object["v"].is_number_integer())
                return false;
            const int msgV = object["v"].get<int>();
            if (!isSupportedProtocol(msgV)
                || stringAt(object, "server", 128) != launch_.server
                || stringAt(object, "session", 64) != launch_.session)
                return false;
            const auto type = stringAt(object, "type", 16);
            if (!type) return false;
            received = Clock::now();
            if (handshake == 0 && *type == "hello") {
                negotiatedVersion = msgV;
                clientNonce = stringAt(object, "nonce", 64).value_or("");
                serverNonce = randomHex();
                if (!hex(clientNonce, 64) || serverNonce.empty()) return false;
                handshake = 1;
                const auto digest = proof(launch_.key,
                    transcript("server", launch_.server, launch_.session, clientNonce, serverNonce, negotiatedVersion));
                return !digest.empty() && send({{"type", "challenge"}, {"nonce", serverNonce}, {"proof", digest}});
            }
            if (msgV != negotiatedVersion) return false;
            if (handshake == 1 && *type == "authenticate") {
                if (!equalProof(stringAt(object, "proof", 64).value_or(""),
                    proof(launch_.key, transcript("client", launch_.server, launch_.session, clientNonce, serverNonce, negotiatedVersion))))
                    return false;
                if (!send({{"type", "ready"}, {"sdk", ENDSTONE_MANAGER_SDK}, {"loader", "endstone"},
                    {"loaderVersion", ENDSTONE_MANAGER_SDK}, {"bdsVersion", ENDSTONE_MANAGER_BEDROCK}, {"companionVersion", companionProtocolBuild},
                    {"capabilities", {"telemetry", "fast_telemetry", "players", "events", "plugins", "bans", "commands", "allowlist",
                        "message", "kick", "ban", "unban", "grantOp", "removeOp", "broadcast", "refresh",
                        "allowAdd", "allowRemove", "allowOn", "allowOff"}}}))
                    return false;
                handshake = 2;
                generation_ = ++generation;
                return true;
            }
            if (handshake != 2) return false;
            if (*type == "ping") return send({{"type", "pong"}});
            if (*type != "request" || !object.contains("id") || !object["id"].is_number_unsigned())
                return false;
            const auto id = object["id"].get<std::uint64_t>();
            if (!id || id > 9007199254740991ULL) return false;
            if (id <= requestHighWater)
                return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "duplicate"}});
            requestHighWater = id;
            const auto action = stringAt(object, "action", 24);
            const auto target = stringAt(object, "target", 100);
            const auto text = stringAt(object, "text", 512);
            const auto duration = object.find("durationHours");
            if (!action || !allowed(*action) || !target || !text ||
                (duration != object.end() && (!duration->is_number_unsigned()
                    || duration->get<std::uint64_t>() > 8760 || *action != "ban")))
                return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "invalid_request"}});
            {
                std::lock_guard lock(mutex_);
                if (requests_.size() < maxQueued) {
                    requests_.push_back({*action, *target, *text, id, generation,
                        duration == object.end() ? 0U : duration->get<unsigned>()});
                    return true;
                }
            }
            return send({{"type", "response"}, {"id", id}, {"ok", false}, {"code", "busy"}});
        };

        std::array<char, 16384> bytes{};
        while (!stop_.load() && Clock::now() - received < (handshake == 2 ? std::chrono::seconds(15)
                                                                                 : std::chrono::seconds(4))) {
            struct pollfd cpfd{*clientFd, POLLIN, 0};
            const int cr = ::poll(&cpfd, 1, 25);
            if (cr < 0 && errno != EINTR) break;
            if (cr > 0) {
                if (cpfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;
                if (cpfd.revents & POLLIN) {
                    const ssize_t n = ::recv(*clientFd, bytes.data(), bytes.size(), 0);
                    if (n <= 0) break;
                    if (!decoder.push({bytes.data(), static_cast<std::size_t>(n)}, consume)) break;
                }
            }
            if (handshake == 2) {
                std::deque<Json> replies, events;
                std::optional<Json> snapshot;
                {
                    std::lock_guard lock(mutex_);
                    if (overflow_) break;
                    replies.swap(responses_);
                    events.swap(events_);
                    snapshot.swap(latest_);
                }
                bool success = true;
                for (auto &response : replies) if (!(success = send(std::move(response)))) break;
                if (!success) break;
                for (auto &event : events) if (!(success = send(std::move(event)))) break;
                if (snapshot && snapshot->contains("plugins")) {
                    (*snapshot)["allowlist"] = readAllowlist();
                }
                if (!success || (snapshot && !send(std::move(*snapshot)))) break;
            }
        }
        generation_ = 0;
        {
            std::lock_guard lock(mutex_);
            requests_.clear();
            responses_.clear();
            events_.clear();
            latest_.reset();
            overflow_ = false;
        }
    }
    ::unlink(sockPath.c_str());
#endif
}

} // namespace bridge
