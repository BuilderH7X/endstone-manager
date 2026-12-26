#pragma once

#include "companion/Frame.hpp"
#include "ipc/PlayerPresence.hpp"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSet>
#include <QTimer>

class QProcessEnvironment;
struct ServerDefinition;

class CompanionConnection final : public QObject {
    Q_OBJECT
public:
    enum class State {
        Disabled, NotInstalled, Waiting, Connecting, Authenticating, Connected, Reconnecting, Incompatible, AuthenticationFailed
    };

    explicit CompanionConnection(QObject *parent = nullptr);
    void prepare(QProcessEnvironment &environment, const ServerDefinition &server);
    void stop();
    State state() const { return state_; }
    QString status() const;
    bool canRetry() const;
    void retry();
    /// Resets startup retry exhaustion when the server finishes booting and reports Online.
    void notifyServerOnline();
    bool telemetryStale() const { return telemetryStale_; }
    bool supports(const QString &capability) const { return state_ == State::Connected && capabilities_.contains(capability); }
    int protocolVersion() const { return negotiatedVersion_; }
    QString peerLoader() const { return peerLoader_; }
    QString peerLoaderVersion() const { return peerLoaderVersion_; }
    QString peerBdsVersion() const { return peerBdsVersion_; }
    QString peerCompanionVersion() const { return peerCompanionVersion_; }
    const QJsonObject &snapshot() const { return snapshot_; }
    std::optional<int> onlinePlayers() const { return presence_.online(); }
    const QJsonArray &bans() const { return bans_; }
    const QJsonArray &plugins() const { return plugins_; }
    const QJsonArray &commands() const { return commands_; }
    const QJsonValue &allowlist() const { return allowlist_; }
    quint64 request(const QString &action, const QString &target = {}, const QString &text = {}, unsigned durationHours = 0);

signals:
    void stateChanged();
    void healthChanged();
    void snapshotChanged();
    void playerCountChanged();
    void playerEvent(const QJsonObject &event);
    void actionResult(quint64 id, const QString &action, const QString &target, bool ok, const QString &code);
    void actionRequested(quint64 id, const QString &action, const QString &target);

private:
#ifdef ENDSTONE_SMOKE_TEST
    friend int runPhase35UxPolishVfx(const QStringList &arguments);
#endif
    struct Pending { QString action, target; qint64 deadline; };
    void setState(State state);
    void connectToPipe();
    void disconnected();
    void tick();
    void read();
    bool receive(std::string_view bytes);
    bool send(QJsonObject object);
    void complete(quint64 id, bool ok, const QString &code);

    QLocalSocket socket_;
    QTimer timer_;
    QElapsedTimer clock_;
    bridge::Decoder decoder_;
    State state_ = State::Disabled;
    std::string endpoint_, key_, server_, session_, nonce_;
    QSet<QString> capabilities_;
    QJsonObject snapshot_;
    PlayerPresence presence_;
    QJsonArray bans_, plugins_;
    QJsonArray commands_;
    QJsonValue allowlist_;
    QHash<quint64, Pending> pending_;
    quint64 expectedSequence_ = 1, nextId_ = 0;
    qint64 deadline_ = 0, nextConnect_ = 0, nextHeartbeat_ = 0, lastTelemetry_ = 0;
    QString installationStatus_;
    QString peerLoader_, peerLoaderVersion_, peerBdsVersion_, peerCompanionVersion_;
    int negotiatedVersion_ = bridge::version;
    int backoff_ = 250, heartbeat_ = 2500, maxBackoff_ = 8000, requestedInterval_ = 1000;
    int reconnectAttempts_ = 0;
    static constexpr int kMaxInitialAttempts = 30;
    static constexpr int kMaxReconnectAttempts = 30;
    bool active_ = false, sentProof_ = false, telemetryStale_ = false, everConnected_ = false, gaveUp_ = false;
};
