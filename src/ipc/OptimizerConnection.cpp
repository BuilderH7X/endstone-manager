#include "ipc/OptimizerConnection.hpp"
#include "services/OptimizerIntegration.hpp"
#include "server/ServerDefinition.hpp"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <algorithm>

namespace optimizer_ipc {

QByteArray encodeFrame(const QByteArray &payload)
{
    if (payload.isEmpty() || payload.size() > kMaxMessageBytes)
        return {};
    const auto sz = static_cast<quint32>(payload.size());
    QByteArray out;
    out.reserve(4 + payload.size());
    out.append(static_cast<char>((sz >> 24) & 0xFFU));
    out.append(static_cast<char>((sz >> 16) & 0xFFU));
    out.append(static_cast<char>((sz >> 8) & 0xFFU));
    out.append(static_cast<char>(sz & 0xFFU));
    out.append(payload);
    return out;
}

QString hmacSha256Hex(const QByteArray &keyRaw, const QByteArray &message)
{
    QMessageAuthenticationCode mac(QCryptographicHash::Sha256, keyRaw);
    mac.addData(message);
    return QString::fromLatin1(mac.result().toHex());
}

QByteArray authTranscript(const QByteArray &role,
                          const QByteArray &serverId,
                          const QByteArray &sessionId,
                          const QByteArray &clientNonce,
                          const QByteArray &serverNonce)
{
    QByteArray out("eo-manager-ipc/v1");
    for (const auto *field : {&role, &serverId, &sessionId, &clientNonce, &serverNonce}) {
        out.append('\0');
        out.append(*field);
    }
    return out;
}

bool constantTimeEqualHex(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != 64 || b.size() != 64)
        return false;
    unsigned diff = 0;
    for (int i = 0; i < 64; ++i)
        diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    return diff == 0;
}

QString randomHex(int bytes)
{
    QByteArray buf(qBound(8, bytes, 64), Qt::Uninitialized);
    auto *rng = QRandomGenerator::system();
    for (int i = 0; i < buf.size(); ++i)
        buf[i] = static_cast<char>(rng->bounded(256));
    return QString::fromLatin1(buf.toHex());
}

} // namespace optimizer_ipc

OptimizerConnection::OptimizerConnection(QObject *parent)
    : QObject(parent)
{
    clock_.start();
    timer_.setInterval(250);
    socket_.setReadBufferSize(optimizer_ipc::kMaxMessageBytes + 16);
    connect(&timer_, &QTimer::timeout, this, &OptimizerConnection::onTick);
    connect(&socket_, &QLocalSocket::connected, this, &OptimizerConnection::onConnected);
    connect(&socket_, &QLocalSocket::disconnected, this, &OptimizerConnection::onDisconnected);
    connect(&socket_, &QLocalSocket::readyRead, this, &OptimizerConnection::onReadyRead);
    connect(&socket_, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (socket_.state() == QLocalSocket::UnconnectedState)
            onDisconnected();
    });
}

OptimizerConnection::~OptimizerConnection()
{
    stop();
}

void OptimizerConnection::prepare(QProcessEnvironment &environment, const ServerDefinition &server)
{
    stop();
    for (const auto *key : {optimizer_ipc::kEnvEndpoint, optimizer_ipc::kEnvSecret,
                            optimizer_ipc::kEnvSession, optimizer_ipc::kEnvServer}) {
        environment.remove(QString::fromLatin1(key));
    }
    if (!server.leviLamina.isEmpty()) {
        setState(State::Disabled, tr("Optimizer IPC is for Endstone servers only."));
        return;
    }
    if (!optimizerBinaryPresent(server)) {
        setState(State::NotInstalled, tr("Endstone Optimizer plugin binary not installed."));
        return;
    }
    const QString endpoint = QStringLiteral("eo_ipc_%1").arg(optimizer_ipc::randomHex(12));
    const QString secret = optimizer_ipc::randomHex(32);
    const QString session = optimizer_ipc::randomHex(16);
    const QString serverId = QString::fromLatin1(server.id.toUtf8().toHex().left(128));
    environment.insert(QString::fromLatin1(optimizer_ipc::kEnvEndpoint), endpoint);
    environment.insert(QString::fromLatin1(optimizer_ipc::kEnvSecret), secret);
    environment.insert(QString::fromLatin1(optimizer_ipc::kEnvSession), session);
    environment.insert(QString::fromLatin1(optimizer_ipc::kEnvServer), serverId);

    connectDirect(endpoint, secret, session, serverId);
}

void OptimizerConnection::connectDirect(const QString &endpoint,
                                        const QString &secretHex,
                                        const QString &sessionId,
                                        const QString &serverId)
{
    stop();
    endpoint_ = endpoint;
    secretHex_ = secretHex.toLatin1().toLower();
    sessionId_ = sessionId.toLatin1().toLower();
    serverId_ = serverId.toLatin1().toLower();
    active_ = true;
    everConnected_ = false;
    gaveUp_ = false;
    reconnectAttempts_ = 0;
    backoffMs_ = 300;
    nextConnectMs_ = clock_.elapsed();
    setState(State::Waiting, tr("Waiting for Optimizer IPC endpoint…"));
    timer_.start();
}

void OptimizerConnection::notifyServerOnline()
{
    if (!active_ || state_ == State::Connected)
        return;
    gaveUp_ = false;
    reconnectAttempts_ = 0;
    backoffMs_ = 300;
    nextConnectMs_ = clock_.elapsed();
    if (!timer_.isActive())
        timer_.start();
    if (state_ == State::Waiting || state_ == State::Reconnecting)
        attemptConnect();
}

void OptimizerConnection::retry()
{
    if (!active_)
        return;
    const bool wasConnected = (state_ == State::Connected) || everConnected_;
    // Always tear down any active or half-open socket before attempting a fresh handshake.
    if (socket_.state() != QLocalSocket::UnconnectedState) {
        socket_.abort();
    }
    readBuffer_.clear();
    pendingBodyLen_ = 0;
    clientNonce_.clear();
    serverNonce_.clear();
    failAllPending(QStringLiteral("reconnecting"));
    gaveUp_ = false;
    reconnectAttempts_ = 0;
    backoffMs_ = 300;
    nextConnectMs_ = clock_.elapsed();
    if (!timer_.isActive())
        timer_.start();
    setState(wasConnected ? State::Reconnecting : State::Waiting, tr("Retrying Optimizer IPC connection…"));
    attemptConnect();
}

void OptimizerConnection::stop()
{
    active_ = false;
    everConnected_ = false;
    gaveUp_ = false;
    reconnectAttempts_ = 0;
    timer_.stop();
    socket_.abort();
    readBuffer_.clear();
    pendingBodyLen_ = 0;
    if (!secretHex_.isEmpty()) {
        secretHex_.fill('\0');
        secretHex_.clear();
    }
    endpoint_.clear();
    sessionId_.clear();
    serverId_.clear();
    clientNonce_.clear();
    serverNonce_.clear();
    optimizerVersion_.clear();
    protocolVersion_ = 0;
    readyInfo_ = {};
    snapshot_ = {};
    failAllPending(QStringLiteral("disconnected"));
    if (state_ != State::Disabled)
        setState(State::Disabled);
}

QString OptimizerConnection::statusText() const
{
    switch (state_) {
    case State::Disabled: return detail_.isEmpty() ? tr("Disconnected") : detail_;
    case State::NotInstalled: return tr("Optimizer plugin not installed");
    case State::Waiting: return detail_.isEmpty() ? tr("Waiting for Optimizer…") : detail_;
    case State::Connecting: return tr("Connecting to Optimizer…");
    case State::Authenticating: return tr("Authenticating Optimizer IPC…");
    case State::Connected: return tr("Connected · Optimizer v%1 (IPC v%2)").arg(optimizerVersion_).arg(protocolVersion_);
    case State::Reconnecting: return tr("Reconnecting to Optimizer…");
    case State::Incompatible: return detail_.isEmpty() ? tr("Incompatible Optimizer protocol") : detail_;
    case State::AuthenticationFailed: return tr("Optimizer IPC authentication failed");
    }
    return tr("Unknown");
}

void OptimizerConnection::setState(State next, const QString &detail)
{
    if (state_ == next && detail_ == detail)
        return;
    state_ = next;
    detail_ = detail;
    emit stateChanged();
}

void OptimizerConnection::attemptConnect()
{
    if (!active_ || socket_.state() != QLocalSocket::UnconnectedState)
        return;
    readBuffer_.clear();
    pendingBodyLen_ = 0;
    clientNonce_.clear();
    serverNonce_.clear();
    setState(everConnected_ ? State::Reconnecting : State::Connecting);
#ifdef Q_OS_WIN
    socket_.connectToServer(endpoint_, QIODevice::ReadWrite);
#else
    socket_.connectToServer(QStringLiteral("/tmp/eo-ipc-%1.sock").arg(endpoint_), QIODevice::ReadWrite);
#endif
}

void OptimizerConnection::onConnected()
{
    setState(State::Authenticating);
    authDeadlineMs_ = clock_.elapsed() + 12000;
    lastActivityMs_ = clock_.elapsed();
    clientNonce_ = optimizer_ipc::randomHex(32).toLatin1();
    const QJsonObject hello{
        {"type", "hello"},
        {"v", optimizer_ipc::kProtocolVersion},
        {"manager_version", QStringLiteral(ENDSTONE_VERSION)},
        {"client_nonce", QString::fromLatin1(clientNonce_)},
    };
    if (!sendJson(hello))
        socket_.abort();
}

void OptimizerConnection::onDisconnected()
{
    failAllPending(QStringLiteral("disconnected"));
    readBuffer_.clear();
    pendingBodyLen_ = 0;
    if (!active_)
        return;
    if (state_ == State::Incompatible || state_ == State::AuthenticationFailed) {
        active_ = false;
        timer_.stop();
        return;
    }
    const int limit = everConnected_ ? 30 : 30;
    if (++reconnectAttempts_ > limit) {
        gaveUp_ = true;
        setState(State::Waiting, tr("Optimizer IPC unreachable (v1.1.0 or older standalone plugin?)"));
        timer_.stop();
        return;
    }
    backoffMs_ = std::min(backoffMs_ * 2, 5000);
    nextConnectMs_ = clock_.elapsed() + backoffMs_;
    setState(everConnected_ ? State::Reconnecting : State::Waiting);
}

void OptimizerConnection::onTick()
{
    const qint64 now = clock_.elapsed();
    // Timeout pending requests.
    QList<quint64> expired;
    for (auto it = pending_.constBegin(); it != pending_.constEnd(); ++it) {
        if (now >= it.value().deadlineMs)
            expired.append(it.key());
    }
    for (const auto id : expired) {
        auto p = pending_.take(id);
        if (p.callback)
            p.callback(false, QStringLiteral("timeout"), {{"error", tr("Request timed out")}});
        emit responseReceived(id, p.action, false, QStringLiteral("timeout"), {});
    }

    if (!active_)
        return;
    if (state_ == State::Authenticating && now >= authDeadlineMs_) {
        socket_.abort();
        return;
    }
    if (state_ == State::Connected) {
        if (lastActivityMs_ > 0 && now - lastActivityMs_ >= 30000) {
            socket_.abort();
            return;
        }
        if (now >= nextHeartbeatMs_) {
            nextHeartbeatMs_ = now + 5000;
            if (!sendJson({{"type", "ping"}}))
                socket_.abort();
        }
        return;
    }
    if ((state_ == State::Waiting || state_ == State::Reconnecting) && !gaveUp_ && now >= nextConnectMs_) {
        attemptConnect();
    }
}

void OptimizerConnection::onReadyRead()
{
    readBuffer_.append(socket_.readAll());
    if (readBuffer_.size() > optimizer_ipc::kMaxMessageBytes + 16 && pendingBodyLen_ == 0) {
        socket_.abort();
        return;
    }
    while (!readBuffer_.isEmpty()) {
        if (pendingBodyLen_ == 0) {
            if (readBuffer_.size() < 4)
                return;
            const auto *b = reinterpret_cast<const unsigned char *>(readBuffer_.constData());
            pendingBodyLen_ = (quint32(b[0]) << 24) | (quint32(b[1]) << 16) | (quint32(b[2]) << 8) | quint32(b[3]);
            readBuffer_.remove(0, 4);
            if (pendingBodyLen_ == 0 || pendingBodyLen_ > optimizer_ipc::kMaxMessageBytes) {
                socket_.abort();
                return;
            }
        }
        if (static_cast<quint32>(readBuffer_.size()) < pendingBodyLen_)
            return;
        const QByteArray body = readBuffer_.left(static_cast<qsizetype>(pendingBodyLen_));
        readBuffer_.remove(0, static_cast<qsizetype>(pendingBodyLen_));
        pendingBodyLen_ = 0;
        if (!processFrame(body)) {
            socket_.abort();
            return;
        }
    }
}

bool OptimizerConnection::processFrame(const QByteArray &raw)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const auto obj = doc.object();
    const QString type = obj.value("type").toString();
    lastActivityMs_ = clock_.elapsed();

    if (type == "error") {
        const QString code = obj.value("code").toString();
        if (code == "incompatible_protocol") {
            setState(State::Incompatible, tr("Incompatible Optimizer IPC protocol version."));
            return false;
        }
        if (code == "auth_failed") {
            setState(State::AuthenticationFailed, tr("Optimizer IPC HMAC authentication failed."));
            return false;
        }
        return true;
    }

    if (type == "challenge" && state_ == State::Authenticating) {
        const int v = obj.value("v").toInt();
        if (v != optimizer_ipc::kProtocolVersion) {
            setState(State::Incompatible, tr("Optimizer reported unsupported IPC protocol v%1.").arg(v));
            return false;
        }
        serverNonce_ = obj.value("server_nonce").toString().toLatin1();
        const QByteArray srvProof = obj.value("proof").toString().toLatin1();
        const QByteArray keyRaw = QByteArray::fromHex(secretHex_);
        const QByteArray expectedSrv = optimizer_ipc::hmacSha256Hex(
            keyRaw, optimizer_ipc::authTranscript("server", serverId_, sessionId_, clientNonce_, serverNonce_)).toLatin1();
        if (!optimizer_ipc::constantTimeEqualHex(srvProof, expectedSrv)) {
            setState(State::AuthenticationFailed, tr("Server HMAC proof verification failed."));
            return false;
        }
        const QString cliProof = optimizer_ipc::hmacSha256Hex(
            keyRaw, optimizer_ipc::authTranscript("client", serverId_, sessionId_, clientNonce_, serverNonce_));
        return sendJson({
            {"type", "auth"},
            {"server", QString::fromLatin1(serverId_)},
            {"session", QString::fromLatin1(sessionId_)},
            {"proof", cliProof},
        });
    }

    if (type == "ready" && state_ == State::Authenticating) {
        protocolVersion_ = obj.value("v").toInt(optimizer_ipc::kProtocolVersion);
        optimizerVersion_ = obj.value("optimizer_version").toString(QStringLiteral("unknown"));
        readyInfo_ = obj.value("info").toObject();
        everConnected_ = true;
        reconnectAttempts_ = 0;
        backoffMs_ = 300;
        lastActivityMs_ = clock_.elapsed();
        nextHeartbeatMs_ = clock_.elapsed() + 5000;
        setState(State::Connected);
        refreshSnapshot();
        return true;
    }

    if (type == "pong")
        return true;

    if (type == "event") {
        const QString topic = obj.value("topic").toString();
        const QJsonObject payload = obj.value("payload").toObject();
        if (topic == "snapshot") {
            snapshot_ = payload;
            emit snapshotUpdated();
        }
        emit eventReceived(topic, payload);
        return true;
    }

    if (type == "response") {
        const quint64 id = static_cast<quint64>(obj.value("id").toInteger());
        const bool ok = obj.value("ok").toBool();
        const QString code = obj.value("code").toString();
        const QJsonObject payload = obj.value("payload").toObject();
        if (pending_.contains(id)) {
            auto p = pending_.take(id);
            if (p.action == "snapshot.get" && ok) {
                snapshot_ = payload;
                emit snapshotUpdated();
            }
            if (p.callback)
                p.callback(ok, code, payload);
            emit responseReceived(id, p.action, ok, code, payload);
        }
        return true;
    }
    return true;
}

bool OptimizerConnection::sendJson(const QJsonObject &obj)
{
    if (socket_.state() != QLocalSocket::ConnectedState)
        return false;
    const QByteArray framed = optimizer_ipc::encodeFrame(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    if (framed.isEmpty())
        return false;
    return socket_.write(framed) == framed.size();
}

quint64 OptimizerConnection::request(const QString &action,
                                     const QJsonObject &params,
                                     Callback callback,
                                     int timeoutMs)
{
    if (state_ != State::Connected) {
        if (callback)
            callback(false, QStringLiteral("disconnected"), {{"error", tr("Optimizer IPC not connected")}});
        return 0;
    }
    if (pending_.size() >= 64) {
        if (callback)
            callback(false, QStringLiteral("queue_full"), {{"error", tr("Too many pending requests")}});
        return 0;
    }
    const quint64 id = nextId_++;
    pending_.insert(id, PendingRequest{action, clock_.elapsed() + qBound(500, timeoutMs, 60000), std::move(callback)});
    if (!sendJson({{"type", "request"}, {"id", static_cast<qint64>(id)}, {"action", action}, {"params", params}})) {
        auto p = pending_.take(id);
        if (p.callback)
            p.callback(false, QStringLiteral("send_failed"), {{"error", tr("Failed sending IPC request")}});
        return 0;
    }
    return id;
}

void OptimizerConnection::refreshSnapshot()
{
    if (state_ == State::Connected)
        (void)request(QStringLiteral("snapshot.get"));
}

void OptimizerConnection::failAllPending(const QString &code)
{
    const auto all = pending_;
    pending_.clear();
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        if (it.value().callback)
            it.value().callback(false, code, {{"error", code}});
        emit responseReceived(it.key(), it.value().action, false, code, {});
    }
}
