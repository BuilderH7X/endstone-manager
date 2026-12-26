#include "ipc/CompanionConnection.hpp"
#include "TelemetryCadence.hpp"
#include "companion/WindowsCrypto.hpp"
#include "services/Diagnostics.hpp"
#include "services/CompanionInstaller.hpp"

#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStringDecoder>
#include <cmath>

namespace {
QJsonObject parse(std::string_view bytes)
{
    const QByteArray raw = QByteArray::fromRawData(bytes.data(), bytes.size());
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString decoded = utf8(raw);
    if (utf8.hasError() || decoded.size() > qsizetype(bridge::maxMessage)) return {};
    QJsonParseError error{};
    const auto json = QJsonDocument::fromJson(raw, &error);
    return error.error == QJsonParseError::NoError && json.isObject() ? json.object() : QJsonObject{};
}

QString toText(std::string_view text)
{
    return QString::fromLatin1(text.data(), text.size());
}

bool boundedArray(const QJsonValue &value, int maximum)
{
    if (!value.isArray() || value.toArray().size() > maximum) return false;
    for (const auto &entry : value.toArray())
        if (!entry.isObject()) return false;
    return true;
}
}

CompanionConnection::CompanionConnection(QObject *parent) : QObject(parent)
{
    timer_.setInterval(200);
    clock_.start();
    socket_.setReadBufferSize(bridge::maxMessage + 4);
    connect(&timer_, &QTimer::timeout, this, &CompanionConnection::tick);
    connect(&socket_, &QLocalSocket::connected, this, [this] {
        setState(State::Authenticating);
        deadline_ = clock_.elapsed() + 10000;
        if (!send({{"type", "hello"}, {"v", bridge::maxProtocolVersion}, {"nonce", toText(nonce_)}})) disconnected();
    });
    connect(&socket_, &QLocalSocket::disconnected, this, &CompanionConnection::disconnected);
    connect(&socket_, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (socket_.state() == QLocalSocket::UnconnectedState) disconnected();
    });
    connect(&socket_, &QLocalSocket::readyRead, this, &CompanionConnection::read);
}

void CompanionConnection::prepare(QProcessEnvironment &environment, const ServerDefinition &server)
{
    stop();
    for (const auto *key : {bridge::endpointVar, bridge::secretVar, bridge::serverVar, bridge::sessionVar,
                            bridge::intervalVar, bridge::worldVar, bridge::locationVar, bridge::chatVar, bridge::loaderVar})
        environment.remove(QString::fromLatin1(key));
    QSettings settings;
    if (!settings.value("companion/autoConnect", true).toBool() || !companionEnabled(server)) return;
    const auto installation = inspectCompanion(server);
    if (installation != CompanionInstallation::Verified) {
        installationStatus_ = companionInstallationStatus(installation);
        setState(State::NotInstalled);
        return;
    }
    endpoint_ = bridge::randomHex();
    key_ = bridge::randomHex();
    session_ = bridge::randomHex();
    server_ = server.id.toUtf8().toHex().toStdString();
    if (endpoint_.empty() || key_.empty() || session_.empty() || server_.empty() || server_.size() > 128) return;
    environment.insert(bridge::endpointVar, toText(endpoint_));
    environment.insert(bridge::secretVar, toText(key_));
    environment.insert(bridge::serverVar, toText(server_));
    environment.insert(bridge::sessionVar, toText(session_));
    environment.insert(bridge::loaderVar, !server.leviLamina.isEmpty() ? QStringLiteral("levilamina") : QStringLiteral("endstone"));
    requestedInterval_ = telemetry::supportedInterval(settings.value("companion/interval", telemetry::defaultIntervalMs).toInt());
    environment.insert(bridge::intervalVar, QString::number(requestedInterval_));
    environment.insert(bridge::worldVar, settings.value("companion/worlds", false).toBool() ? "1" : "0");
    environment.insert(bridge::locationVar, settings.value("companion/locations", false).toBool() ? "1" : "0");
    environment.insert(bridge::chatVar, settings.value("companion/chat", false).toBool() ? "1" : "0");
    active_ = true;
    nextId_ = 0;
    backoff_ = 250;
    reconnectAttempts_ = 0;
    everConnected_ = false;
    gaveUp_ = false;
    heartbeat_ = qBound(1000, settings.value("companion/heartbeatMs", 2500).toInt(), 5000);
    maxBackoff_ = qBound(1000, settings.value("companion/reconnectMs", 8000).toInt(), 30000);
    nextConnect_ = clock_.elapsed();
    setState(State::Waiting);
    timer_.start();
}

void CompanionConnection::stop()
{
    active_ = false;
    everConnected_ = false;
    gaveUp_ = false;
    reconnectAttempts_ = 0;
    timer_.stop();
    socket_.abort();
    const auto requests = pending_.keys();
    for (const auto id : requests) complete(id, false, "outcome_unknown");
    key_.assign(key_.size(), '\0');
    key_.clear();
    endpoint_.clear();
    nonce_.clear();
    snapshot_ = {};
    presence_ = {};
    installationStatus_.clear();
    bans_ = {};
    plugins_ = {};
    commands_ = {};
    allowlist_ = {};
    capabilities_.clear();
    peerLoader_.clear();
    peerLoaderVersion_.clear();
    peerBdsVersion_.clear();
    peerCompanionVersion_.clear();
    negotiatedVersion_ = bridge::version;
    setState(State::Disabled);
}

QString CompanionConnection::status() const
{
    switch (state_) {
    case State::Disabled: return tr("Companion disabled");
    case State::NotInstalled: return installationStatus_;
    case State::Waiting: return tr("Waiting for companion");
    case State::Connecting: return tr("Connecting to companion");
    case State::Authenticating: return tr("Authenticating companion");
    case State::Connected:
        if (telemetryStale_) return tr("Companion authenticated. Telemetry is stale.");
        if (requestedInterval_ < 500 && !supports("fast_telemetry"))
            return tr("Companion connected. Update the companion to use the selected telemetry cadence.");
        return tr("Companion connected");
    case State::Reconnecting:
        return gaveUp_
            ? tr("Companion unreachable · stopped retrying. Click Retry or restart the server.")
            : tr("Companion disconnected · reconnecting (%1/%2)")
                .arg(qMin(reconnectAttempts_, everConnected_ ? kMaxReconnectAttempts : kMaxInitialAttempts))
                .arg(everConnected_ ? kMaxReconnectAttempts : kMaxInitialAttempts);
    case State::Incompatible: return tr("Incompatible companion protocol or SDK");
    case State::AuthenticationFailed: return tr("Companion authentication failed. Check the trusted DLL and restart the server.");
    }
    return {};
}

bool CompanionConnection::canRetry() const
{
    return (active_ && (state_ == State::Waiting || state_ == State::Reconnecting
        || (state_ == State::Connected && telemetryStale_)))
        || (gaveUp_ && !endpoint_.empty());
}

void CompanionConnection::retry()
{
    if (!canRetry()) return;
    if (state_ == State::Connected) disconnected();
    else socket_.abort();
    gaveUp_ = false;
    active_ = true;
    reconnectAttempts_ = 0;
    backoff_ = 250;
    nextConnect_ = clock_.elapsed();
    setState(State::Waiting);
    if (!timer_.isActive())
        timer_.start();
}

void CompanionConnection::notifyServerOnline()
{
    if (endpoint_.empty()) return;
    if (state_ == State::Connected || state_ == State::Connecting || state_ == State::Authenticating
        || state_ == State::Incompatible || state_ == State::AuthenticationFailed)
        return;
    // Server just finished booting; give the newly initialized companion plugin an immediate connect attempt.
    gaveUp_ = false;
    active_ = true;
    reconnectAttempts_ = 0;
    backoff_ = 250;
    nextConnect_ = clock_.elapsed();
    setState(State::Waiting);
    if (!timer_.isActive())
        timer_.start();
}

void CompanionConnection::setState(State state)
{
    if (state_ == state) return;
    if (state == State::Incompatible)
        Diagnostics::record(Diagnostics::Level::Error, Diagnostics::Area::Companion, "IPC-001",
                            "Companion protocol or SDK verification failed.");
    if (state == State::AuthenticationFailed)
        Diagnostics::record(Diagnostics::Level::Error, Diagnostics::Area::Companion, "IPC-002",
                            "Companion authentication proof was rejected.");
    state_ = state;
    if (state_ != State::Connected) telemetryStale_ = false;
    emit stateChanged();
}

void CompanionConnection::connectToPipe()
{
    nonce_ = bridge::randomHex();
    if (nonce_.empty()) {
        disconnected();
        return;
    }
    expectedSequence_ = 1;
    negotiatedVersion_ = bridge::version;
    decoder_ = {};
    sentProof_ = false;
    deadline_ = clock_.elapsed() + 10000;
    setState(State::Connecting);
    socket_.connectToServer(QStringLiteral("endstone-manager-") + toText(endpoint_));
}

void CompanionConnection::disconnected()
{
    if (!active_ || state_ == State::Reconnecting || state_ == State::Incompatible
        || state_ == State::AuthenticationFailed) return;
    socket_.abort();
    const auto requests = pending_.keys();
    for (const auto id : requests) complete(id, false, "outcome_unknown");
    capabilities_.clear();
    presence_ = {};

    const int maxAttempts = everConnected_ ? kMaxReconnectAttempts : kMaxInitialAttempts;
    ++reconnectAttempts_;
    if (reconnectAttempts_ >= maxAttempts) {
        // Stop infinite Reconnecting loop cleanly; user can manually Retry after restarting server.
        active_ = false;
        gaveUp_ = true;
        timer_.stop();
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Companion, "IPC-003",
                            "Companion unreachable after maximum retry attempts; stopped reconnecting loop.");
        setState(State::Reconnecting);
        return;
    }
    nextConnect_ = clock_.elapsed() + backoff_;
    backoff_ = qMin(backoff_ * 2, maxBackoff_);
    setState(State::Reconnecting);
}

void CompanionConnection::tick()
{
    const auto now = clock_.elapsed();
    const auto requests = pending_.keys();
    for (const auto id : requests)
        if (pending_.value(id).deadline <= now) complete(id, false, "timeout_outcome_unknown");
    switch (state_) {
    case State::Waiting:
    case State::Reconnecting:
        if (now >= nextConnect_) connectToPipe();
        break;
    case State::Connected:
        if (!telemetryStale_ && supports("telemetry") && now - lastTelemetry_ >= 25000) {
            telemetryStale_ = true;
            emit healthChanged();
        }
        if (now >= nextHeartbeat_) {
            nextHeartbeat_ = now + heartbeat_;
            if (!send({{"type", "ping"}})) disconnected();
        }
        [[fallthrough]];
    case State::Connecting:
    case State::Authenticating:
        if (now >= deadline_) disconnected();
        break;
    default: break;
    }
}

void CompanionConnection::read()
{
    while (socket_.bytesAvailable() > 0) {
        const auto raw = socket_.read(16384);
        if (raw.isEmpty()) break;
        if (!decoder_.push({raw.constData(), static_cast<std::size_t>(raw.size())},
                           [this](std::string_view payload) { return receive(payload); })) {
            socket_.abort();
            disconnected();
            return;
        }
    }
}

bool CompanionConnection::receive(std::string_view bytes)
{
    const auto value = parse(bytes);
    if (value.isEmpty() || value.value("server").toString() != toText(server_)
        || value.value("session").toString() != toText(session_)) return false;
    const int peerVersion = value.value("v").toInt(-1);
    if (!bridge::isSupportedProtocol(peerVersion)) {
        setState(State::Incompatible);
        return false;
    }
    if (value.value("seq").toInteger(-1) != static_cast<qint64>(expectedSequence_++)) return false;
    const auto type = value.value("type").toString();
    if (state_ == State::Authenticating && !sentProof_ && type == "challenge") {
        negotiatedVersion_ = peerVersion;
        const auto peer = value.value("nonce").toString().toStdString();
        if (!bridge::hex(peer, 64) || !bridge::equalProof(value.value("proof").toString().toStdString(),
            bridge::proof(key_, bridge::transcript("server", server_, session_, nonce_, peer, negotiatedVersion_)))) {
            setState(State::AuthenticationFailed);
            return false;
        }
        const auto proof = bridge::proof(key_, bridge::transcript("client", server_, session_, nonce_, peer, negotiatedVersion_));
        sentProof_ = true;
        return !proof.empty() && send({{"type", "authenticate"}, {"proof", toText(proof)}});
    }
    if (state_ == State::Authenticating && sentProof_ && type == "ready") {
        if (peerVersion != negotiatedVersion_) {
            setState(State::Incompatible);
            return false;
        }
        const auto caps = value.value("capabilities").toArray();
        const QString sdk = value.value("sdk").toString();
        const QString loader = value.value("loader").toString(QStringLiteral("endstone"));
        if ((loader == QLatin1String("endstone") && !companionSdkSupported(sdk)) || caps.size() > 32) {
            setState(State::Incompatible);
            return false;
        }
        peerLoader_ = loader.left(32);
        peerLoaderVersion_ = value.value("loaderVersion").toString().left(48);
        peerBdsVersion_ = value.value("bdsVersion").toString().left(48);
        peerCompanionVersion_ = value.value("companionVersion").toString().left(32);
        for (const auto &capability : caps)
            if (capability.isString() && capability.toString().size() <= 32) capabilities_.insert(capability.toString());
        const auto now = clock_.elapsed();
        deadline_ = now + 30000;
        nextHeartbeat_ = now + heartbeat_;
        lastTelemetry_ = now;
        snapshot_ = {};
        backoff_ = 250;
        reconnectAttempts_ = 0;
        everConnected_ = true;
        gaveUp_ = false;
        setState(State::Connected);
        return true;
    }
    if (state_ != State::Connected) return false;
    deadline_ = clock_.elapsed() + 30000;
    if (type == "pong") return true;
    if (type == "snapshot") {
        if (!boundedArray(value.value("players"), 300) || value.value("time").toInteger() <= 0) return false;
        if (value.contains("bans")) {
            if (!boundedArray(value.value("bans"), 150)) return false;
            bans_ = value.value("bans").toArray();
        }
        if (value.contains("plugins")) {
            if (!boundedArray(value.value("plugins"), 75)) return false;
            plugins_ = value.value("plugins").toArray();
        }
        if (value.contains("commands")) {
            if (!boundedArray(value.value("commands"), 80)) return false;
            commands_ = value.value("commands").toArray();
        }
        if (value.contains("allowlist")) {
            if (!value.value("allowlist").isNull() && !boundedArray(value.value("allowlist"), 300)) return false;
            allowlist_ = value.value("allowlist");
        }
        snapshot_ = value;
        presence_.observeSnapshot(snapshot_);
        lastTelemetry_ = clock_.elapsed();
        const auto recovered = telemetryStale_;
        telemetryStale_ = false;
        emit snapshotChanged();
        if (recovered) emit healthChanged();
        return true;
    }
    if (type == "event") {
        const auto category = value.value("event").toString();
        if ((category != "join" && category != "quit" && category != "kick" && category != "chat")
            || value.value("time").toInteger() <= 0 || value.value("id").toString().isEmpty()) return false;
        const auto countChanged = presence_.observeEvent(value);
        emit playerEvent(value);
        if (countChanged) emit playerCountChanged();
        return true;
    }
    if (type == "response") {
        const auto id = value.value("id").toInteger();
        if (id <= 0 || !value.value("ok").isBool()) return false;
        complete(id, value.value("ok").toBool(), value.value("code").toString().left(64));
        return true;
    }
    return false;
}

bool CompanionConnection::send(QJsonObject object)
{
    if (socket_.state() != QLocalSocket::ConnectedState || socket_.bytesToWrite() > qint64(bridge::maxMessage))
        return false;
    object.insert("v", state_ == State::Connected ? negotiatedVersion_ : bridge::maxProtocolVersion);
    object.insert("server", toText(server_));
    object.insert("session", toText(session_));
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    const auto packet = bridge::frame({bytes.constData(), static_cast<std::size_t>(bytes.size())});
    return !packet.empty() && socket_.write(packet.data(), packet.size()) == qint64(packet.size());
}

quint64 CompanionConnection::request(const QString &action, const QString &target, const QString &text, unsigned durationHours)
{
    if (!supports(action) || pending_.size() >= qsizetype(bridge::maxQueued)
        || target.toUtf8().size() > 100 || text.toUtf8().size() > 512
        || target.contains(QChar::Null) || text.contains(QChar::Null)
        || (durationHours && (action != "ban" || durationHours > 8760)))
        return 0;
    const auto id = ++nextId_;
    pending_.insert(id, {action, target, clock_.elapsed() + 5000});
    emit actionRequested(id, action, target);
    auto request = QJsonObject{{"type", "request"}, {"id", qint64(id)}, {"action", action},
        {"target", target}, {"text", text}};
    if (durationHours) request.insert("durationHours", int(durationHours));
    if (!send(std::move(request)))
        complete(id, false, "send_failed");
    return id;
}

void CompanionConnection::complete(quint64 id, bool ok, const QString &code)
{
    const auto found = pending_.find(id);
    if (found == pending_.end()) return;
    const auto request = found.value();
    pending_.erase(found);
    emit actionResult(id, request.action, request.target, ok, code);
}
