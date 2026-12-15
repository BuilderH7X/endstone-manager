#include "LeviBridgeTransport.hpp"
#include "companion/WindowsCrypto.hpp"

#include <cstdio>

int main()
{
    const auto fail = [](const char *msg) {
        std::fprintf(stderr, "LeviBridgeTest FAILED: %s\n", msg);
        return 1;
    };

    // 1. Verify honest unavailable metric representation (never invent MSPT from CPU)
    levi_bridge::TickMeasurement emptyTick{};
    emptyTick.timeUtcMs = 1765760000000LL;
    emptyTick.onlinePlayers = 2;
    emptyTick.maxPlayers = 10;
    const auto snap = levi_bridge::LeviBridgeServer::buildSnapshotJson(emptyTick, "26.60.14", "1.26.60.6");
    if (!snap["mspt"].is_null() || !snap["tps"].is_null()
        || snap["online"].get<int>() != 2 || snap["loader"] != "levilamina") {
        return fail("LeviBridge snapshot did not preserve null unavailable TPS/MSPT or loader metadata");
    }

    // 2. Verify measured tick values populate cleanly
    levi_bridge::TickMeasurement activeTick = emptyTick;
    activeTick.tps = 19.95;
    activeTick.mspt = 14.2;
    const auto snap2 = levi_bridge::LeviBridgeServer::buildSnapshotJson(activeTick, "26.60.14", "1.26.60.6");
    if (snap2["mspt"].get<double>() < 14.0 || snap2["tickUsage"].get<double>() < 28.0) {
        return fail("Measured MSPT/tickUsage failed conversion");
    }

#ifdef _WIN32
    // 3. Full live Named Pipe Protocol v2 handshake & authentication test
    levi_bridge::LaunchConfig cfg;
    cfg.pipe = bridge::randomHex();
    cfg.key = bridge::randomHex();
    cfg.server = "beef";
    cfg.session = bridge::randomHex();
    levi_bridge::LeviBridgeServer server(cfg);

    const std::wstring pipeName = L"\\\\.\\pipe\\endstone-manager-" + std::wstring(cfg.pipe.begin(), cfg.pipe.end());
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 60 && h == INVALID_HANDLE_VALUE; ++i) {
        h = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) Sleep(25);
    }
    if (h == INVALID_HANDLE_VALUE) return fail("Could not connect to LeviBridgeServer named pipe");

    auto sendMsg = [&](const levi_bridge::Json &j) {
        auto copy = j;
        copy["v"] = bridge::maxProtocolVersion;
        copy["server"] = cfg.server;
        copy["session"] = cfg.session;
        const auto bytes = bridge::frame(copy.dump());
        DWORD written = 0;
        return WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
            && written == bytes.size();
    };

    bridge::Decoder decoder;
    std::deque<levi_bridge::Json> q;
    auto recvMsg = [&]() -> levi_bridge::Json {
        char buf[4096];
        for (int tries = 0; tries < 60 && q.empty(); ++tries) {
            DWORD avail = 0;
            if (!PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr)) break;
            if (!avail) { Sleep(15); continue; }
            DWORD n = 0;
            if (!ReadFile(h, buf, sizeof(buf), &n, nullptr) || !n) break;
            decoder.push({buf, n}, [&](std::string_view p) {
                q.push_back(levi_bridge::Json::parse(p.begin(), p.end(), nullptr, false));
                return true;
            });
        }
        if (q.empty()) return {};
        auto r = q.front();
        q.pop_front();
        return r;
    };

    const std::string cNonce = bridge::randomHex();
    if (!sendMsg({{"type", "hello"}, {"nonce", cNonce}})) { CloseHandle(h); return fail("hello write failed"); }
    const auto ch = recvMsg();
    if (ch.value("type", "") != "challenge" || ch.value("v", -1) != 2) { CloseHandle(h); return fail("v2 challenge failed"); }
    const std::string sNonce = ch.value("nonce", "");
    const std::string cProof = bridge::proof(cfg.key, bridge::transcript("client", cfg.server, cfg.session, cNonce, sNonce, 2));
    if (!sendMsg({{"type", "authenticate"}, {"proof", cProof}})) { CloseHandle(h); return fail("auth write failed"); }
    const auto rdy = recvMsg();
    if (rdy.value("type", "") != "ready" || rdy.value("loader", "") != "levilamina" || rdy.value("v", -1) != 2) {
        CloseHandle(h);
        return fail("LeviLamina Protocol v2 ready response invalid");
    }
    CloseHandle(h);
#endif

    std::fprintf(stderr, "LeviBridgeTest PASSED (Protocol v2, loader=levilamina, null-metric honesty & auth handshake verified).\n");
    return 0;
}
