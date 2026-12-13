#pragma once

#include <QByteArrayView>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QObject>
#include <QTimer>
#include <QUdpSocket>
#include <optional>

struct BedrockQueryReading {
    QString name, version;
    int protocol, online, capacity;
    qint64 roundTripMs = 0;
    bool netherNet = false;
};

class BedrockQuery final : public QObject {
    Q_OBJECT
public:
    explicit BedrockQuery(QObject *parent = nullptr);
    void configure(const QString &address, int port, int ipv6Port, const QString &transport);
    void setEnabled(bool enabled);
    void observeConsoleLine(const QString &line);
    static bool isPresenceObservation(const QString &line);
    const std::optional<BedrockQueryReading> &latest() const { return latest_; }
    static std::optional<BedrockQueryReading> decodeReply(QByteArrayView packet, quint64 request);
    static std::optional<BedrockQueryReading> decodeNetherNet(const QByteArray &body);

signals:
    void changed();

private:
    void query();
    void readReplies();
    void queryNetherNet();
    void publish(BedrockQueryReading reading);
    void clearReading();

    QTimer timer_;
    QUdpSocket socket_;
    QNetworkAccessManager http_;
    QPointer<QNetworkReply> pendingHttp_;
    QHostAddress address_;
    bool netherNet_ = false;
    quint16 port_ = 0;
    quint64 request_ = 0, clientId_ = 0;
    QElapsedTimer clock_;
    qint64 sentAt_ = -1, observedAt_ = -1;
    std::optional<BedrockQueryReading> latest_;
};
