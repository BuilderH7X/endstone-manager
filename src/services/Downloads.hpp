#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

struct NetResult { QByteArray bytes; QString error; };
NetResult downloadHttps(const QUrl &url, qint64 limit);
