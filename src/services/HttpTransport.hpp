#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>

#include <functional>

class QObject;

namespace net {

struct HttpRequest {
    QByteArray method = QByteArrayLiteral("GET");
    QUrl url;
    QList<QPair<QByteArray, QByteArray>> headers;
    QByteArray body;
    int timeoutMs = 20000;
};

struct HttpResponse {
    int statusCode = 0;
    QByteArray body;
    QString error;
    QString etag;
    QString lastModified;
    QString retryAfter;
    QString rateLimitRemaining;
    QUrl finalUrl;
    bool notModified = false;
    bool networkTimeout = false;
};

using HttpCallback = std::function<void(const HttpResponse &)>;
using AsyncHttpTransport = std::function<void(const HttpRequest &req, QObject *owner, HttpCallback done)>;

QString redactCredentials(QString text);

} // namespace net
