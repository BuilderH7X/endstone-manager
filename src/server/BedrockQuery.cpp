#include "server/BedrockQuery.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkDatagram>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QtEndian>

namespace {
constexpr int pollMs = 2000;
constexpr int maxPacket = 2048;
constexpr int freshnessMs = 6000;
const auto &offlineMagic()
{
    static const auto magic = QByteArray::fromHex("00ffff00fefefefefdfdfdfd12345678");
    return magic;
}
}

BedrockQuery::BedrockQuery(QObject *parent) : QObject(parent)
{
    clock_.start();
    http_.setProxy(QNetworkProxy::NoProxy);
    timer_.setInterval(pollMs);
    connect(&timer_, &QTimer::timeout, this, &BedrockQuery::query);
    connect(&socket_, &QUdpSocket::readyRead, this, &BedrockQuery::readReplies);
}

void BedrockQuery::configure(const QString &address, int port, int ipv6Port, const QString &transport)
{
    setEnabled(false);
    port_ = 0;
    netherNet_ = transport == "nethernet";
    if (!transport.isEmpty() && transport != "raknet" && !netherNet_) return;
    const auto configured = QHostAddress(address);
    if (!address.isEmpty() && configured.isNull()) return;
    if (configured == QHostAddress::AnyIPv6) address_ = QHostAddress::LocalHostIPv6;
    else if (configured.isNull() || configured == QHostAddress::AnyIPv4 || configured == QHostAddress::Any)
        address_ = QHostAddress::LocalHost;
    else address_ = configured;
    if (!address_.isLoopback() && !QNetworkInterface::allAddresses().contains(address_)) return;
    const int selected = !netherNet_ && address_.protocol() == QAbstractSocket::IPv6Protocol ? ipv6Port : port;
    if (selected > 0 && selected <= 65535) port_ = static_cast<quint16>(selected);
}

void BedrockQuery::setEnabled(bool enabled)
{
    if (enabled && port_) {
        if (timer_.isActive()) return;
        clientId_ = QRandomGenerator::global()->generate64();
        if (!netherNet_ && !socket_.bind(address_, 0)) return;
        timer_.start();
        query();
        return;
    }
    timer_.stop();
    socket_.abort();
    if (pendingHttp_) pendingHttp_->abort();
    sentAt_ = -1;
    clearReading();
}

bool BedrockQuery::isPresenceObservation(const QString &line)
{
    static const QRegularExpression presence(QStringLiteral(
        R"(^(?:\[(?:[\d. /:-]+\s+)?INFO\]:?\s*)+Player (?:Spawned: [^,\p{Cc}]{1,64}, pfid: [0-9A-Fa-f]{1,32}|disconnected: [^,\p{Cc}]{1,64}, xuid: [0-9]{1,20})\s*$)"));
    return line.size() <= 256 && presence.match(line).hasMatch();
}

void BedrockQuery::observeConsoleLine(const QString &line)
{
    constexpr int minRefreshGapMs = 250;
    if (!timer_.isActive() || timer_.remainingTime() > pollMs - minRefreshGapMs
        || !isPresenceObservation(line))
        return;
    timer_.start();
    query();
}

void BedrockQuery::query()
{
    const auto now = clock_.elapsed();
    if (observedAt_ >= 0 && now - observedAt_ >= freshnessMs) clearReading();
    if (netherNet_) {
        queryNetherNet();
        return;
    }
    request_ = QRandomGenerator::global()->generate64();
    QByteArray packet(33, '\0');
    packet[0] = 0x01;
    qToBigEndian(request_, packet.data() + 1);
    packet.replace(9, 16, offlineMagic());
    qToBigEndian(clientId_, packet.data() + 25);
    sentAt_ = socket_.writeDatagram(packet, address_, port_) == packet.size() ? now : -1;
}

void BedrockQuery::queryNetherNet()
{
    if (pendingHttp_) return;
    QUrl url;
    url.setScheme("http");
    url.setHost(address_.toString());
    url.setPort(port_);
    url.setPath("/v1/join");
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(pollMs);
    auto *reply = http_.get(request);
    reply->setReadBufferSize(maxPacket + 1);
    pendingHttp_ = reply;
    sentAt_ = clock_.elapsed();
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > maxPacket) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        pendingHttp_.clear();
        reply->deleteLater();
        if (!timer_.isActive() || reply->error() != QNetworkReply::NoError
            || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
            || clock_.elapsed() - sentAt_ >= pollMs)
            return;
        if (auto reading = decodeNetherNet(reply->read(maxPacket + 1)))
            publish(std::move(*reading));
    });
}

void BedrockQuery::publish(BedrockQueryReading reading)
{
    const auto now = clock_.elapsed();
    reading.roundTripMs = now - sentAt_;
    sentAt_ = -1;
    observedAt_ = now;
    latest_ = std::move(reading);
    emit changed();
}

void BedrockQuery::readReplies()
{
    for (int i = 0; i < 32 && socket_.hasPendingDatagrams(); ++i) {
        const auto size = socket_.pendingDatagramSize();
        const auto datagram = socket_.receiveDatagram(maxPacket);
        if (size > maxPacket || sentAt_ < 0 || datagram.senderAddress() != address_ || datagram.senderPort() != port_)
            continue;
        const auto now = clock_.elapsed();
        if (now - sentAt_ >= pollMs) continue;
        auto reading = decodeReply(datagram.data(), request_);
        if (!reading) continue;
        publish(std::move(*reading));
    }
}

void BedrockQuery::clearReading()
{
    observedAt_ = -1;
    if (!latest_) return;
    latest_.reset();
    emit changed();
}

std::optional<BedrockQueryReading> BedrockQuery::decodeNetherNet(const QByteArray &body)
{
    if (body.size() > maxPacket) return {};
    const auto payload = QJsonDocument::fromJson(body).object();
    const auto name = payload.value("name").toString();
    const auto version = payload.value("version").toString();
    const int protocol = payload.value("protocol").toInt(-1);
    const int players = payload.value("players").toInt(-1);
    const int maximum = payload.value("maxPlayers").toInt(-1);
    if (name.size() > 256 || version.isEmpty() || version.size() > 64 || protocol < 1
        || players < 0 || players > 100000 || maximum < 0 || maximum > 100000)
        return {};
    return BedrockQueryReading{name, version, protocol, players, maximum, 0, true};
}

std::optional<BedrockQueryReading> BedrockQuery::decodeReply(QByteArrayView packet, quint64 request)
{
    if (packet.size() < 35 || packet.size() > maxPacket || packet[0] != 0x1c
        || qFromBigEndian<quint64>(packet.data() + 1) != request
        || packet.sliced(17, 16) != QByteArrayView(offlineMagic())
        || qFromBigEndian<quint16>(packet.data() + 33) != packet.size() - 35)
        return {};
    QStringDecoder decode(QStringDecoder::Utf8);
    const auto fields = QString(decode(packet.sliced(35))).split(';');
    if (decode.hasError() || fields.size() < 6 || fields[0] != "MCPE"
        || fields[1].size() > 256 || fields[3].isEmpty() || fields[3].size() > 64) return {};
    bool protocolOk = false, playersOk = false, maximumOk = false;
    const auto protocol = fields[2].toInt(&protocolOk);
    const auto players = fields[4].toInt(&playersOk);
    const auto maximum = fields[5].toInt(&maximumOk);
    if (!protocolOk || !playersOk || !maximumOk || protocol < 1 || players < 0 || players > 100000
        || maximum < 0 || maximum > 100000) return {};
    return BedrockQueryReading{fields[1], fields[3], protocol, players, maximum};
}
