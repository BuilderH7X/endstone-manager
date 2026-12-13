#include "companion/Frame.hpp"
#include "ipc/PlayerPresence.hpp"
#include "players/PlayerRecords.hpp"
#include "server/ServerManager.hpp"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QMessageAuthenticationCode>
#include <QSettings>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstdio>
#include <vector>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include "companion/WindowsCrypto.hpp"
#endif

int runPhase5Protocol()
{
    const auto failure = [](const char *message) {
        std::fprintf(stderr, "Phase 5: %s\n", message);
        return 1;
    };
    PlayerPresence presence;
    const QJsonArray roster{QJsonObject{{"id", "fixture-first"}}};
    const auto snapshot = [&](int count, qint64 time) {
        presence.observeSnapshot({{"online", count}, {"time", time}, {"players", roster}});
    };
    const auto event = [&](const char *kind, const char *id, qint64 time) {
        return presence.observeEvent({{"event", kind}, {"id", id}, {"time", time}});
    };
    snapshot(1, 100);
    if (!event("join", "fixture-second", 101) || presence.online() != 2
        || event("join", "fixture-second", 101) || event("kick", "fixture-first", 102))
        return failure("Player join, duplicate event, or pending kick inference.");
    snapshot(1, 101);
    if (presence.online() != 2 || event("quit", "fixture-first", 99)
        || !event("quit", "fixture-first", 102) || presence.online() != 1)
        return failure("Player count regressed to an older observation.");
    snapshot(301, 103);
    if (presence.online() != 301 || event("quit", "fixture-first", 104))
        return failure("Truncated roster authorized a player count delta.");
    snapshot(1, 105);
    if (presence.online() != 1) return failure("Authoritative player count reconciliation failed.");
    const quint64 queryToken = 751;
    QByteArray pong(35, '\0');
    pong[0] = 0x1c;
    qToBigEndian(queryToken, pong.data() + 1);
    pong.replace(17, 16, QByteArray::fromHex("00ffff00fefefefefdfdfdfd12345678"));
    const QByteArray advertisement("MCPE;Local fixture;924;26.70;3;10;");
    qToBigEndian(static_cast<quint16>(advertisement.size()), pong.data() + 33);
    pong += advertisement;
    const auto query = BedrockQuery::decodeReply(pong, queryToken);
    if (!query || query->name != "Local fixture" || query->version != "26.70" || query->protocol != 924
        || query->online != 3 || query->capacity != 10 || BedrockQuery::decodeReply(pong, queryToken + 1)
        || BedrockQuery::decodeReply(QByteArrayView(pong).first(pong.size() - 1), queryToken))
        return failure("Bedrock discovery response, request correlation, or datagram length validation.");
    const auto nether = BedrockQuery::decodeNetherNet(R"({"name":"Fixture","version":"1.26.70","protocol":2235,"players":3,"maxPlayers":10})");
    if (!nether || !nether->netherNet || nether->online != 3 || nether->capacity != 10
        || BedrockQuery::decodeNetherNet(R"({"name":"Fixture","version":"1.26.70","protocol":2235,"players":3.5,"maxPlayers":10})"))
        return failure("NetherNet status metadata validation.");
    if (!BedrockQuery::isPresenceObservation("[INFO] [11:12:13 INFO]: Player Spawned: Fixture player, pfid: 123F")
        || !BedrockQuery::isPresenceObservation("[11:12:13 INFO]: Player disconnected: Fixture player, xuid: 456")
        || BedrockQuery::isPresenceObservation("[INFO] Chat: Player disconnected: Fixture player, xuid: 456")
        || BedrockQuery::isPresenceObservation("Player disconnected: Fixture player, xuid: 456"))
        return failure("Bedrock console observations must match a bounded server presence message.");
    bridge::Decoder decoder;
    const auto first = bridge::frame(R"({"type":"hello"})");
    const auto second = bridge::frame(R"({"type":"ping","v":1})");
    std::vector<std::string> received;
    const auto consume = [&](std::string_view bytes) {
        received.emplace_back(bytes);
        return true;
    };
    if (!decoder.push(std::string_view(first).substr(0, 2), consume) || !received.empty()
        || !decoder.push(std::string_view(first).substr(2, 3), consume) || !received.empty()
        || !decoder.push(first.substr(5) + second, consume) || received.size() != 2
        || received[0] != R"({"type":"hello"})" || received[1] != R"({"type":"ping","v":1})")
        return failure("Fragmentation or multiple frames in one read.");
    const std::string oversized{"\x00\x04\x00\x01", 4};
    const std::string invalid(4, '\0');
    if (bridge::Decoder{}.push(oversized, consume) || bridge::Decoder{}.push(invalid, consume)
        || bridge::Decoder{}.push(first, [](auto) { return false; }) || !bridge::frame({}).empty()
        || !bridge::frame(std::string(bridge::maxMessage + 1, 'x')).empty())
        return failure("Frame bounds and callback rejection.");
#ifdef Q_OS_WIN
    const auto key = bridge::randomHex();
    const auto client = bridge::randomHex();
    const auto server = bridge::randomHex();
    const auto session = bridge::randomHex();
    if (!bridge::hex(key, 64) || !bridge::hex(client, 64) || !bridge::hex(server, 64)
        || !bridge::hex(session, 64) || server == client || !bridge::hex(bridge::randomHex(), 64))
        return failure("CNG credentials were unavailable.");
    const auto transcript = bridge::transcript("server", "fixture", session, client, server);
    const auto proof = bridge::proof(key, transcript);
    const auto independent = QMessageAuthenticationCode::hash(QByteArray(transcript.data(), transcript.size()),
        QByteArray::fromStdString(key), QCryptographicHash::Sha256).toHex().toStdString();
    if (!bridge::equalProof(proof, independent) || bridge::equalProof(proof, "")
        || bridge::equalProof(proof, bridge::proof(key, bridge::transcript("client", "fixture", session, client, server)))
        || bridge::equalProof(proof, bridge::proof(key, bridge::transcript("server", "other", session, client, server)))
        || bridge::equalProof(proof, bridge::proof(key, bridge::transcript("server", "fixture", client, client, server))))
        return failure("HMAC peer role, server, or session binding.");
#endif
    QTemporaryDir temporary;
    if (!temporary.isValid()) return failure("Cannot create the player data fixture.");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    ServerManager manager(temporary.filePath("registry"));
    ServerDefinition definition;
    definition.directory = temporary.filePath("fixture");
    definition.name = "Persistence fixture";
    definition.executable = QCoreApplication::applicationFilePath();
    QDir().mkpath(definition.directory);
    if (!manager.store(definition).isEmpty()) return failure("Cannot register player data fixture.");
    const auto id = manager.active()->definition().id;
    {
        PlayerRecords records(manager);
        auto &connection = manager.active()->companion();
        const auto now = QDateTime::currentMSecsSinceEpoch();
        connection.playerEvent({{"event", "join"}, {"time", now}, {"id", "player-fixture"}, {"name", "Fixture Player"}});
        connection.actionRequested(42, "message", "player-fixture");
        connection.actionResult(42, "message", "player-fixture", false, "timeout_outcome_unknown");
    }
    PlayerRecords reopened(manager);
    const auto *data = reopened.data(id);
    if (!data || data->history.size() != 1 || data->activity.size() != 1 || data->audit.size() != 2
        || data->audit.last().toObject().value("result").toString() != "outcome_unknown")
        return failure("Player history and audit did not survive reopening.");
    return 0;
}
