#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QTimer>
#include <functional>

class QProcessEnvironment;
struct ServerDefinition;

namespace optimizer_ipc {
inline constexpr int kProtocolVersion = 1;
inline constexpr qsizetype kMaxMessageBytes = 1024 * 1024; // 1 MiB
inline constexpr const char *kEnvEndpoint = "EO_MANAGER_IPC_ENDPOINT";
inline constexpr const char *kEnvSecret = "EO_MANAGER_IPC_SECRET";
inline constexpr const char *kEnvSession = "EO_MANAGER_IPC_SESSION";
inline constexpr const char *kEnvServer = "EO_MANAGER_IPC_SERVER";

QByteArray encodeFrame(const QByteArray &payload);
QString hmacSha256Hex(const QByteArray &keyRaw, const QByteArray &message);
QByteArray authTranscript(const QByteArray &role,
                          const QByteArray &serverId,
                          const QByteArray &sessionId,
                          const QByteArray &clientNonce,
                          const QByteArray &serverNonce);
bool constantTimeEqualHex(const QByteArray &a, const QByteArray &b);
QString randomHex(int bytes);
} // namespace optimizer_ipc

class OptimizerConnection final : public QObject {
    Q_OBJECT
public:
    enum class State {
        Disabled,
        NotInstalled,
        Waiting,
        Connecting,
        Authenticating,
        Connected,
        Reconnecting,
        Incompatible,
        AuthenticationFailed,
    };

    using Callback = std::function<void(bool ok, const QString &code, const QJsonObject &payload)>;

    explicit OptimizerConnection(QObject *parent = nullptr);
    ~OptimizerConnection() override;

    void prepare(QProcessEnvironment &environment, const ServerDefinition &server);
    void connectDirect(const QString &endpoint,
                       const QString &secretHex,
                       const QString &sessionId,
                       const QString &serverId);
    void notifyServerOnline();
    void retry();
    void stop();

    State state() const { return state_; }
    QString statusText() const;
    bool isConnected() const { return state_ == State::Connected; }
    int protocolVersion() const { return protocolVersion_; }
    QString optimizerVersion() const { return optimizerVersion_; }
    const QJsonObject &readyInfo() const { return readyInfo_; }
    const QJsonObject &snapshot() const { return snapshot_; }

    quint64 request(const QString &action,
                    const QJsonObject &params = {},
                    Callback callback = {},
                    int timeoutMs = 15000);
    void refreshSnapshot();

signals:
    void stateChanged();
    void snapshotUpdated();
    void eventReceived(const QString &topic, const QJsonObject &payload);
    void responseReceived(quint64 id, const QString &action, bool ok, const QString &code, const QJsonObject &payload);

private:
    struct PendingRequest {
        QString action;
        qint64 deadlineMs = 0;
        Callback callback;
    };

    void setState(State next, const QString &detail = {});
    void attemptConnect();
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void onTick();
    bool processFrame(const QByteArray &raw);
    bool sendJson(const QJsonObject &obj);
    void failAllPending(const QString &code);

    QLocalSocket socket_;
    QTimer timer_;
    QElapsedTimer clock_;
    QByteArray readBuffer_;
    quint32 pendingBodyLen_ = 0;

    State state_ = State::Disabled;
    QString detail_;
    QString endpoint_;
    QByteArray secretHex_;
    QByteArray sessionId_;
    QByteArray serverId_;
    QByteArray clientNonce_;
    QByteArray serverNonce_;
    QString optimizerVersion_;
    int protocolVersion_ = 0;
    QJsonObject readyInfo_;
    QJsonObject snapshot_;

    QHash<quint64, PendingRequest> pending_;
    quint64 nextId_ = 1;
    qint64 authDeadlineMs_ = 0;
    qint64 lastActivityMs_ = 0;
    qint64 nextConnectMs_ = 0;
    qint64 nextHeartbeatMs_ = 0;
    int reconnectAttempts_ = 0;
    int backoffMs_ = 300;
    bool active_ = false;
    bool everConnected_ = false;
    bool gaveUp_ = false;
};
