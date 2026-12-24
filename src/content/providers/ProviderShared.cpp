#include "content/providers/ProviderShared.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>

namespace content::provider {
namespace {

QString gCacheRootOverride;
QString gThumbRootOverride;
constexpr qint64 kMaxThumbDiskBytes = 64LL * 1024 * 1024;
constexpr int kMaxThumbMemoryCount = 120;

QString defaultCacheRoot()
{
    if (!gCacheRootOverride.isEmpty())
        return gCacheRootOverride;
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(base).filePath(QStringLiteral("provider_cache"));
}

QString defaultThumbRoot()
{
    if (!gThumbRootOverride.isEmpty())
        return gThumbRootOverride;
    return QDir(defaultCacheRoot()).filePath(QStringLiteral("thumbnails"));
}

bool isPrivateOrReservedIpv4(const QHostAddress &addr)
{
    const quint32 ip = addr.toIPv4Address();
    const quint8 a = static_cast<quint8>((ip >> 24) & 0xFF);
    const quint8 b = static_cast<quint8>((ip >> 16) & 0xFF);
    if (a == 0 || a == 10 || a == 127)
        return true;
    if (a == 100 && b >= 64 && b <= 127) // CGNAT
        return true;
    if (a == 169 && b == 254) // link-local
        return true;
    if (a == 172 && b >= 16 && b <= 31)
        return true;
    if (a == 192 && b == 168)
        return true;
    if (a == 198 && (b == 18 || b == 19)) // benchmarking
        return true;
    if (a >= 224) // multicast / reserved
        return true;
    return false;
}

bool isPrivateOrReservedIp(const QHostAddress &addr)
{
    if (addr.isNull() || addr.isLoopback() || addr.isLinkLocal() || addr.isMulticast() || addr.isBroadcast())
        return true;
    if (addr.protocol() == QAbstractSocket::IPv4Protocol)
        return isPrivateOrReservedIpv4(addr);
    if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
        bool converted = false;
        const quint32 v4 = addr.toIPv4Address(&converted);
        if (converted)
            return isPrivateOrReservedIpv4(QHostAddress(v4));
        const Q_IPV6ADDR bytes = addr.toIPv6Address();
        // :: unspecified
        bool allZero = true;
        for (int i = 0; i < 16; ++i) {
            if (bytes[i] != 0) { allZero = false; break; }
        }
        if (allZero) return true;
        // fc00::/7 unique local
        if ((bytes[0] & 0xFE) == 0xFC) return true;
        // fe80::/10 link-local
        if (bytes[0] == 0xFE && (bytes[1] & 0xC0) == 0x80) return true;
        // ff00::/8 multicast
        if (bytes[0] == 0xFF) return true;
    }
    return false;
}

QNetworkAccessManager &sharedManager()
{
    static QNetworkAccessManager manager;
    static bool initialized = false;
    if (!initialized) {
        manager.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
        initialized = true;
    }
    return manager;
}

QByteArray userAgentString()
{
    return QByteArrayLiteral("EndstoneManager/" ENDSTONE_VERSION " (+https://github.com/BuilderH7X/endstone-manager)");
}

QString sanitizeProviderKey(const QString &providerId)
{
    QString out;
    out.reserve(providerId.size());
    for (QChar ch : providerId.toLower()) {
        if (ch.isLetterOrNumber() || ch == '-' || ch == '_')
            out.append(ch);
    }
    return out.isEmpty() ? QStringLiteral("default") : out;
}

QString sha256Key(const QString &value)
{
    return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex());
}

} // namespace

ContentDescriptor PortalItem::toContentDescriptor() const
{
    ContentDescriptor d;
    d.providerId = providerId;
    d.itemId = itemId.isEmpty() ? slug : itemId;
    d.title = title;
    d.summary = summary;
    d.author = author;
    d.latestVersion = version;
    d.contentKind = contentKind;
    d.supportedBedrockVersions = supportedBedrockVersions;
    d.pageUrl = pageUrl;
    d.thumbnailUrl = thumbnailUrl;
    return d;
}

bool isSafeHttpsUrl(const QUrl &url)
{
    if (!url.isValid() || url.isEmpty() || url.isRelative())
        return false;
    if (url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0)
        return false;
    if (!url.userInfo().isEmpty() || !url.userName().isEmpty() || !url.password().isEmpty())
        return false;
    if (url.hasFragment())
        return false;
    const int port = url.port();
    if (port != -1 && port != 443)
        return false;
    const QString host = url.host().trimmed().toLower();
    if (host.isEmpty() || host.contains(' ') || host.contains('\\'))
        return false;
    for (QChar ch : host) {
        if (ch.unicode() < 0x21 || ch.unicode() > 0x7E)
            return false;
    }
    if (host == QLatin1String("localhost")
        || host.endsWith(QLatin1String(".localhost"))
        || host.endsWith(QLatin1String(".local"))
        || host.endsWith(QLatin1String(".internal"))) {
        return false;
    }
    // Strip brackets from IPv6 literals before QHostAddress parsing
    QString hostForIp = host;
    if (hostForIp.startsWith('[') && hostForIp.endsWith(']'))
        hostForIp = hostForIp.mid(1, hostForIp.size() - 2);
    QHostAddress parsedIp;
    if (parsedIp.setAddress(hostForIp) && isPrivateOrReservedIp(parsedIp))
        return false;
    return true;
}

bool validateRedirectUrl(const QUrl &base, const QUrl &redirectTarget, QUrl *resolved)
{
    const QUrl target = redirectTarget.isRelative() ? base.resolved(redirectTarget) : redirectTarget;
    if (!isSafeHttpsUrl(target))
        return false;
    if (resolved)
        *resolved = target;
    return true;
}

QUrl rewriteLegacyMcpedlHost(const QUrl &url)
{
    QUrl out = url;
    if (out.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0)
        out.setScheme(QStringLiteral("https"));
    if (out.host().compare(QStringLiteral("edge.mcpedl.com"), Qt::CaseInsensitive) == 0)
        out.setHost(QStringLiteral("edge.forgecdn.net"));
    if (!isSafeHttpsUrl(out))
        return {};
    return out;
}

QString safeFileName(const QString &rawName, const QString &fallback)
{
    QString name = QFileInfo(rawName.trimmed()).fileName();
    name.replace(QRegularExpression(QStringLiteral(R"([<>:"/\\|?*\x00-\x1F])")), QStringLiteral("_"));
    name = name.trimmed();
    while (name.endsWith('.') || name.endsWith(' '))
        name.chop(1);
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        return fallback;
    if (name.size() > 140) {
        const QString ext = QFileInfo(name).suffix();
        const int keep = qMax(16, 130 - ext.size());
        name = ext.isEmpty() ? name.left(keep) : (name.left(keep) + QLatin1Char('.') + ext);
    }
    return name;
}

QString inferPackFileType(const QString &fileName, const QString &label)
{
    const QString lower = (fileName + QLatin1Char(' ') + label).toLower();
    if (lower.endsWith(QLatin1String(".mcworld")) || lower.contains(QLatin1String("world")) || lower.contains(QLatin1String("map")))
        return QStringLiteral("World");
    if (lower.endsWith(QLatin1String(".mcaddon")) || lower.contains(QLatin1String("mcaddon")))
        return QStringLiteral("Add-On");
    if (lower.contains(QLatin1String("[r]")) || lower.contains(QLatin1String("resource"))
        || lower.contains(QLatin1String("texture")) || lower.contains(QLatin1String("shader")))
        return QStringLiteral("Resource Pack");
    if (lower.contains(QLatin1String("[b]")) || lower.contains(QLatin1String("behavior"))
        || lower.contains(QLatin1String("behaviour")) || lower.contains(QLatin1String("script")))
        return QStringLiteral("Behavior Pack");
    if (lower.endsWith(QLatin1String(".mcpack")))
        return QStringLiteral("Pack");
    return QStringLiteral("Archive");
}

QString stripHtmlAndDecode(const QString &input)
{
    if (input.isEmpty())
        return {};
    QString text = input;
    static const QRegularExpression scriptStyleRe(QStringLiteral(R"(<(script|style)[^>]*>.*?</\1>)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression tagRe(QStringLiteral(R"(<[^>]+>)"));
    static const QRegularExpression numericEntityRe(QStringLiteral(R"(&#(x?)([0-9A-Fa-f]+);)"));
    static const QRegularExpression wsRe(QStringLiteral(R"(\s+)"));

    text.replace(scriptStyleRe, QStringLiteral(" "));
    text.replace(tagRe, QStringLiteral(" "));
    text.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
    text.replace(QLatin1String("&amp;"), QLatin1String("&"));
    text.replace(QLatin1String("&lt;"), QLatin1String("<"));
    text.replace(QLatin1String("&gt;"), QLatin1String(">"));
    text.replace(QLatin1String("&quot;"), QLatin1String("\""));
    text.replace(QLatin1String("&#39;"), QLatin1String("'"));
    text.replace(QLatin1String("&apos;"), QLatin1String("'"));
    text.replace(QLatin1String("&ndash;"), QString::fromUtf8("\xE2\x80\x93"));
    text.replace(QLatin1String("&mdash;"), QString::fromUtf8("\xE2\x80\x94"));
    text.replace(QLatin1String("&hellip;"), QString::fromUtf8("\xE2\x80\xA6"));

    QRegularExpressionMatchIterator it = numericEntityRe.globalMatch(text);
    struct Repl { qsizetype start, len; QString val; };
    QList<Repl> repls;
    while (it.hasNext()) {
        const auto m = it.next();
        bool ok = false;
        const int base = m.captured(1).isEmpty() ? 10 : 16;
        const uint cp = m.captured(2).toUInt(&ok, base);
        if (ok && cp > 0 && cp <= 0x10FFFF) {
            repls.append({m.capturedStart(), m.capturedLength(), QString::fromUcs4(reinterpret_cast<const char32_t *>(&cp), 1)});
        }
    }
    for (qsizetype i = repls.size() - 1; i >= 0; --i)
        text.replace(repls[i].start, repls[i].len, repls[i].val);

    text.replace(wsRe, QStringLiteral(" "));
    return text.trimmed();
}

QString formatCompactCount(qint64 count)
{
    if (count < 0)
        count = 0;
    if (count >= 1'000'000)
        return QString::number(static_cast<double>(count) / 1'000'000.0, 'f', count >= 10'000'000 ? 0 : 1) + QLatin1Char('M');
    if (count >= 1'000)
        return QString::number(static_cast<double>(count) / 1'000.0, 'f', count >= 10'000 ? 0 : 1) + QLatin1Char('K');
    return QString::number(count);
}

QString formatFileSize(qint64 bytes)
{
    if (bytes <= 0)
        return {};
    if (bytes >= 1024LL * 1024 * 1024)
        return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 'f', 2) + QStringLiteral(" GB");
    if (bytes >= 1024LL * 1024)
        return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f', 1) + QStringLiteral(" MB");
    if (bytes >= 1024LL)
        return QString::number(static_cast<double>(bytes) / 1024.0, 'f', 0) + QStringLiteral(" KB");
    return QString::number(bytes) + QStringLiteral(" B");
}

QString formatIsoDate(const QString &isoOrDate)
{
    const QString trimmed = isoOrDate.trimmed();
    if (trimmed.isEmpty())
        return {};
    QDateTime dt = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
    if (!dt.isValid())
        dt = QDateTime::fromString(trimmed, Qt::ISODate);
    if (!dt.isValid())
        dt = QDateTime::fromString(trimmed, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (dt.isValid())
        return dt.date().toString(QStringLiteral("yyyy-MM-dd"));
    return trimmed.left(10);
}

ProviderError classifyHttpError(const net::HttpResponse &resp, const QString &providerLabel)
{
    ProviderError err;
    const QString safeErr = net::redactCredentials(resp.error);
    if (resp.networkTimeout) {
        err.code = ProviderErrorCode::NetworkError;
        err.message = QObject::tr("%1 request timed out. Check your connection and try again.").arg(providerLabel);
        return err;
    }
    if (resp.statusCode == 0) {
        err.code = ProviderErrorCode::Offline;
        err.message = safeErr.isEmpty()
            ? QObject::tr("Could not reach %1. You may be offline or behind a firewall.").arg(providerLabel)
            : QObject::tr("Could not reach %1: %2").arg(providerLabel, safeErr);
        return err;
    }
    if (resp.statusCode == 401 || resp.statusCode == 403) {
        err.code = ProviderErrorCode::AuthRequired;
        err.message = QObject::tr("%1 rejected authorization (HTTP %2). Verify your API key.").arg(providerLabel).arg(resp.statusCode);
        return err;
    }
    if (resp.statusCode == 429) {
        err.code = ProviderErrorCode::RateLimited;
        const QString wait = resp.retryAfter.trimmed();
        err.message = wait.isEmpty()
            ? QObject::tr("%1 rate limit reached. Wait a moment and retry.").arg(providerLabel)
            : QObject::tr("%1 rate limit reached. Retry after %2 seconds.").arg(providerLabel, wait);
        return err;
    }
    if (resp.statusCode < 200 || resp.statusCode >= 300) {
        err.code = ProviderErrorCode::NetworkError;
        err.message = QObject::tr("%1 returned HTTP %2.").arg(providerLabel).arg(resp.statusCode);
        return err;
    }
    return err;
}

net::AsyncHttpTransport defaultHttpTransport()
{
    return [](const net::HttpRequest &req, QObject *owner, net::HttpCallback done) {
        if (!done)
            return;
        if (!isSafeHttpsUrl(req.url)) {
            net::HttpResponse r;
            r.error = QStringLiteral("Blocked unsafe or non-HTTPS URL.");
            done(r);
            return;
        }
        QNetworkRequest nreq(req.url);
        nreq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        nreq.setRawHeader("User-Agent", userAgentString());
        nreq.setRawHeader("Accept", "application/json, */*;q=0.5");
        for (const auto &hdr : req.headers)
            nreq.setRawHeader(hdr.first, hdr.second);

        auto dispatch = std::make_shared<std::function<void(const QUrl &, int)>>();
        QPointer<QObject> ownerPtr(owner);

        *dispatch = [dispatch, nreq, req, ownerPtr, done](const QUrl &url, int redirectsLeft) {
            if (ownerPtr.isNull())
                return;
            QNetworkRequest stepReq(nreq);
            stepReq.setUrl(url);
            QNetworkReply *reply = nullptr;
            const QByteArray method = req.method.toUpper();
            if (method == "POST")
                reply = sharedManager().post(stepReq, req.body);
            else if (method == "HEAD")
                reply = sharedManager().head(stepReq);
            else
                reply = sharedManager().get(stepReq);

            auto finishedFlag = std::make_shared<bool>(false);
            auto timedOut = std::make_shared<bool>(false);
            auto overflow = std::make_shared<bool>(false);
            auto buffer = std::make_shared<QByteArray>();
            QPointer<QNetworkReply> replyPtr(reply);

            auto *timer = new QTimer(reply);
            timer->setSingleShot(true);
            QObject::connect(timer, &QTimer::timeout, reply, [replyPtr, timedOut] {
                if (replyPtr) {
                    *timedOut = true;
                    replyPtr->abort();
                }
            });
            timer->start(qBound(1000, req.timeoutMs, 60000));

            QObject::connect(reply, &QNetworkReply::readyRead, reply, [replyPtr, buffer, overflow] {
                if (!replyPtr || *overflow)
                    return;
                const QByteArray chunk = replyPtr->readAll();
                if (buffer->size() + chunk.size() > kMaxJsonResponseBytes) {
                    *overflow = true;
                    replyPtr->abort();
                    return;
                }
                buffer->append(chunk);
            });

            QObject::connect(reply, &QNetworkReply::finished, reply,
                [replyPtr, ownerPtr, done, timer, finishedFlag, timedOut, overflow, buffer, url, redirectsLeft, dispatch] {
                    if (!replyPtr)
                        return;
                    timer->stop();
                    const QScopedPointer<QNetworkReply, QScopedPointerDeleteLater> guard(replyPtr.data());
                    if (*finishedFlag)
                        return;
                    *finishedFlag = true;
                    if (ownerPtr.isNull())
                        return;

                    const int status = replyPtr->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const QVariant redirectVar = replyPtr->attribute(QNetworkRequest::RedirectionTargetAttribute);
                    if (redirectVar.isValid() && status >= 300 && status < 400) {
                        if (redirectsLeft <= 0) {
                            net::HttpResponse r;
                            r.statusCode = status;
                            r.error = QStringLiteral("Too many redirects.");
                            done(r);
                            return;
                        }
                        QUrl resolved;
                        if (!validateRedirectUrl(url, redirectVar.toUrl(), &resolved)) {
                            net::HttpResponse r;
                            r.statusCode = status;
                            r.error = QStringLiteral("Blocked unsafe redirect target.");
                            done(r);
                            return;
                        }
                        (*dispatch)(resolved, redirectsLeft - 1);
                        return;
                    }

                    if (!*overflow) {
                        const QByteArray tail = replyPtr->readAll();
                        if (buffer->size() + tail.size() > kMaxJsonResponseBytes)
                            *overflow = true;
                        else
                            buffer->append(tail);
                    }

                    net::HttpResponse out;
                    out.statusCode = status;
                    out.finalUrl = replyPtr->url().isValid() ? replyPtr->url() : url;
                    out.etag = QString::fromLatin1(replyPtr->rawHeader("ETag"));
                    out.lastModified = QString::fromLatin1(replyPtr->rawHeader("Last-Modified"));
                    out.retryAfter = QString::fromLatin1(replyPtr->rawHeader("Retry-After"));
                    out.rateLimitRemaining = QString::fromLatin1(replyPtr->rawHeader("X-RateLimit-Remaining"));
                    out.notModified = (status == 304);
                    out.networkTimeout = *timedOut;

                    if (*overflow) {
                        out.error = QStringLiteral("Response exceeded safety size limit.");
                    } else if (*timedOut) {
                        out.error = QStringLiteral("Request timed out.");
                    } else if (replyPtr->error() != QNetworkReply::NoError && status == 0) {
                        out.error = net::redactCredentials(replyPtr->errorString());
                    } else {
                        out.body = *buffer;
                    }
                    done(out);
                });
        };

        (*dispatch)(req.url, 5);
    };
}

void downloadHttpsFileAsync(
    const QUrl &url,
    const QString &destinationPath,
    qint64 maxBytes,
    const QByteArray &expectedSha256Hex,
    std::shared_ptr<std::atomic_bool> cancelToken,
    QObject *owner,
    std::function<void(const DownloadProgress &)> onProgress,
    std::function<void(const FileDownloadResult &)> onDone)
{
    if (!onDone)
        return;
    const auto fail = [&](const QString &msg, bool cancelled = false) {
        QFile::remove(destinationPath);
        FileDownloadResult res;
        res.error = net::redactCredentials(msg);
        res.cancelled = cancelled;
        onDone(res);
    };
    if (!isSafeHttpsUrl(url)) {
        fail(QObject::tr("Blocked non-HTTPS or unsafe download URL."));
        return;
    }
    if (maxBytes <= 0)
        maxBytes = kMaxPackageDownloadBytes;

    QDir().mkpath(QFileInfo(destinationPath).absolutePath());
    auto outFile = std::make_shared<QFile>(destinationPath);
    if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(QObject::tr("Could not create temporary download file."));
        return;
    }
    auto hasher = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    auto written = std::make_shared<qint64>(0);
    auto dispatch = std::make_shared<std::function<void(const QUrl &, int)>>();
    QPointer<QObject> ownerPtr(owner);

    *dispatch = [dispatch, outFile, hasher, written, destinationPath, maxBytes, expectedSha256Hex,
                 cancelToken, ownerPtr, onProgress, onDone](const QUrl &stepUrl, int redirectsLeft) {
        if (cancelToken && cancelToken->load()) {
            outFile->close();
            QFile::remove(destinationPath);
            FileDownloadResult r;
            r.cancelled = true;
            r.error = QObject::tr("Download cancelled.");
            if (!ownerPtr.isNull())
                onDone(r);
            return;
        }
        QNetworkRequest nreq(stepUrl);
        nreq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        nreq.setRawHeader("User-Agent", userAgentString());
        nreq.setRawHeader("Accept", "application/octet-stream, */*;q=0.5");

        QNetworkReply *reply = sharedManager().get(nreq);
        QPointer<QNetworkReply> replyPtr(reply);
        auto abortReason = std::make_shared<QString>();
        auto cancelledFlag = std::make_shared<bool>(false);
        auto redirecting = std::make_shared<bool>(false);

        auto *timer = new QTimer(reply);
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, reply, [replyPtr, abortReason] {
            if (replyPtr) {
                *abortReason = QObject::tr("Download timed out.");
                replyPtr->abort();
            }
        });
        timer->start(60000);

        auto *cancelPoll = new QTimer(reply);
        cancelPoll->setInterval(100);
        QObject::connect(cancelPoll, &QTimer::timeout, reply, [replyPtr, cancelToken, cancelledFlag, abortReason] {
            if (replyPtr && cancelToken && cancelToken->load()) {
                *cancelledFlag = true;
                *abortReason = QObject::tr("Download cancelled.");
                replyPtr->abort();
            }
        });
        cancelPoll->start();

        QObject::connect(reply, &QNetworkReply::downloadProgress, reply,
            [onProgress, ownerPtr, timer](qint64 rec, qint64 tot) {
                timer->start(60000);
                if (onProgress && !ownerPtr.isNull())
                    onProgress({rec, tot});
            });

        QObject::connect(reply, &QNetworkReply::readyRead, reply,
            [replyPtr, outFile, hasher, written, maxBytes, abortReason, redirecting] {
                if (!replyPtr || *redirecting)
                    return;
                const int status = replyPtr->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (status >= 300 && status < 400) {
                    *redirecting = true;
                    return;
                }
                const QByteArray chunk = replyPtr->readAll();
                if (chunk.isEmpty())
                    return;
                if (*written + chunk.size() > maxBytes) {
                    *abortReason = QObject::tr("Package exceeded maximum allowed download size (%1).")
                        .arg(formatFileSize(maxBytes));
                    replyPtr->abort();
                    return;
                }
                if (outFile->write(chunk) != chunk.size()) {
                    *abortReason = QObject::tr("Disk write failed while saving package.");
                    replyPtr->abort();
                    return;
                }
                hasher->addData(chunk);
                *written += chunk.size();
            });

        QObject::connect(reply, &QNetworkReply::finished, reply,
            [replyPtr, timer, cancelPoll, outFile, hasher, written, destinationPath,
             expectedSha256Hex, abortReason, cancelledFlag, stepUrl, redirectsLeft,
             ownerPtr, onDone, dispatch] {
                if (!replyPtr)
                    return;
                timer->stop();
                cancelPoll->stop();
                const QScopedPointer<QNetworkReply, QScopedPointerDeleteLater> guard(replyPtr.data());
                if (ownerPtr.isNull()) {
                    outFile->close();
                    QFile::remove(destinationPath);
                    return;
                }
                const int status = replyPtr->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QVariant redirectVar = replyPtr->attribute(QNetworkRequest::RedirectionTargetAttribute);
                if (redirectVar.isValid() && status >= 300 && status < 400) {
                    if (redirectsLeft <= 0) {
                        outFile->close();
                        QFile::remove(destinationPath);
                        FileDownloadResult r;
                        r.error = QObject::tr("Too many redirects while downloading package.");
                        onDone(r);
                        return;
                    }
                    QUrl resolved;
                    if (!validateRedirectUrl(stepUrl, redirectVar.toUrl(), &resolved)) {
                        outFile->close();
                        QFile::remove(destinationPath);
                        FileDownloadResult r;
                        r.error = QObject::tr("Blocked unsafe or non-HTTPS redirect during download.");
                        onDone(r);
                        return;
                    }
                    outFile->seek(0);
                    outFile->resize(0);
                    hasher->reset();
                    *written = 0;
                    (*dispatch)(resolved, redirectsLeft - 1);
                    return;
                }

                if (!abortReason->isEmpty() || replyPtr->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
                    outFile->close();
                    QFile::remove(destinationPath);
                    FileDownloadResult r;
                    r.cancelled = *cancelledFlag;
                    r.error = !abortReason->isEmpty()
                        ? *abortReason
                        : (status >= 400
                            ? QObject::tr("Download failed with HTTP %1.").arg(status)
                            : net::redactCredentials(replyPtr->errorString()));
                    onDone(r);
                    return;
                }

                const QByteArray tail = replyPtr->readAll();
                if (!tail.isEmpty()) {
                    outFile->write(tail);
                    hasher->addData(tail);
                    *written += tail.size();
                }
                outFile->flush();
                outFile->close();

                const QByteArray actualHex = hasher->result().toHex().toLower();
                const QByteArray expHex = expectedSha256Hex.trimmed().toLower();
                FileDownloadResult r;
                r.localPath = destinationPath;
                r.sha256Hex = actualHex;
                r.bytes = *written;
                if (!expHex.isEmpty()) {
                    if (actualHex != expHex) {
                        QFile::remove(destinationPath);
                        r.localPath.clear();
                        r.error = QObject::tr("SHA-256 integrity mismatch. The downloaded file was discarded.");
                        onDone(r);
                        return;
                    }
                    r.hashVerified = true;
                }
                onDone(r);
            });
    };

    (*dispatch)(url, 6);
}

bool verifySha256Hex(const QString &filePath, const QByteArray &expectedHex, QByteArray *actualHex)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f))
        return false;
    const QByteArray digest = h.result().toHex().toLower();
    if (actualHex)
        *actualHex = digest;
    const QByteArray expected = expectedHex.trimmed().toLower();
    return !expected.isEmpty() && digest == expected;
}

content::compat::CompatibilityItemReport scanDownloadedArchive(const QString &archivePath,
                                                               const ServerDefinition &server)
{
    return content::compat::scanArchiveFile(archivePath, server);
}

// --- ProviderMetadataCache ---

QString ProviderMetadataCache::cacheDirectory(const QString &providerId)
{
    return QDir(defaultCacheRoot()).filePath(sanitizeProviderKey(providerId));
}

void ProviderMetadataCache::setRootOverrideForTesting(const QString &rootDir)
{
    gCacheRootOverride = rootDir;
}

QByteArray ProviderMetadataCache::get(const QString &providerId, const QString &cacheKey, int ttlSeconds)
{
    const QString path = QDir(cacheDirectory(providerId)).filePath(sha256Key(cacheKey) + QStringLiteral(".json"));
    QFileInfo info(path);
    if (!info.exists() || !info.isFile() || info.size() <= 0 || info.size() > kMaxEntryBytes)
        return {};
    if (ttlSeconds > 0 && info.lastModified().secsTo(QDateTime::currentDateTime()) > ttlSeconds)
        return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray data = f.readAll();
    QJsonParseError err;
    QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError) {
        QFile::remove(path);
        return {};
    }
    return data;
}

void ProviderMetadataCache::put(const QString &providerId, const QString &cacheKey, const QByteArray &jsonBytes)
{
    if (jsonBytes.isEmpty() || jsonBytes.size() > kMaxEntryBytes)
        return;
    const QString dirPath = cacheDirectory(providerId);
    QDir().mkpath(dirPath);
    const QString path = QDir(dirPath).filePath(sha256Key(cacheKey) + QStringLiteral(".json"));
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(jsonBytes);

    QDir dir(dirPath);
    auto entries = dir.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files, QDir::Time);
    while (entries.size() > kMaxEntriesPerProvider) {
        QFile::remove(entries.takeLast().absoluteFilePath());
    }
}

void ProviderMetadataCache::clear(const QString &providerId)
{
    QDir dir(cacheDirectory(providerId));
    if (dir.exists())
        dir.removeRecursively();
}

// --- ThumbnailCache ---

ThumbnailCache::ThumbnailCache()
    : memoryCache_(kMaxThumbMemoryCount)
    , transport_(defaultHttpTransport())
{}

ThumbnailCache &ThumbnailCache::instance()
{
    static ThumbnailCache cache;
    return cache;
}

void ThumbnailCache::setTransportForTesting(net::AsyncHttpTransport transport)
{
    transport_ = transport ? std::move(transport) : defaultHttpTransport();
}

QString ThumbnailCache::diskDirectory()
{
    return defaultThumbRoot();
}

void ThumbnailCache::setRootOverrideForTesting(const QString &rootDir)
{
    gThumbRootOverride = rootDir;
}

QString ThumbnailCache::keyFor(const QUrl &url) const
{
    return sha256Key(url.toString(QUrl::FullyEncoded));
}

QPixmap ThumbnailCache::decodeSafe(const QByteArray &bytes, const QSize &targetSize) const
{
    if (bytes.isEmpty() || bytes.size() > kMaxThumbnailBytes)
        return {};
    QBuffer buf;
    buf.setData(bytes);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf);
    const QByteArray fmt = reader.format().toLower();
    if (fmt != "png" && fmt != "jpg" && fmt != "jpeg" && fmt != "webp" && fmt != "gif")
        return {};
    const QSize sz = reader.size();
    if (sz.isValid() && (sz.width() > kMaxThumbnailDimension || sz.height() > kMaxThumbnailDimension
                         || sz.width() <= 0 || sz.height() <= 0)) {
        return {};
    }
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull() || img.width() > kMaxThumbnailDimension || img.height() > kMaxThumbnailDimension)
        return {};
    QImage scaled = img;
    if (targetSize.isValid() && targetSize.width() > 0 && targetSize.height() > 0) {
        const QSize cap = targetSize * 2;
        if (img.width() > cap.width() || img.height() > cap.height())
            scaled = img.scaled(cap, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    }
    return QPixmap::fromImage(scaled);
}

void ThumbnailCache::pruneDiskCache()
{
    const QString dirPath = defaultThumbRoot();
    QDir dir(dirPath);
    if (!dir.exists())
        return;
    auto files = dir.entryInfoList(QDir::Files, QDir::Time);
    qint64 total = 0;
    for (const auto &fi : files)
        total += fi.size();
    while (total > kMaxThumbDiskBytes && !files.isEmpty()) {
        const auto oldest = files.takeLast();
        total -= oldest.size();
        QFile::remove(oldest.absoluteFilePath());
    }
}

void ThumbnailCache::fetch(const QUrl &url, const QSize &targetSize, QObject *owner,
                           std::function<void(const QPixmap &)> callback)
{
    if (!callback || !owner)
        return;
    const QUrl safeUrl = rewriteLegacyMcpedlHost(url);
    if (!isSafeHttpsUrl(safeUrl)) {
        callback({});
        return;
    }
    const QString key = keyFor(safeUrl);
    if (QPixmap *hit = memoryCache_.object(key)) {
        callback(*hit);
        return;
    }
    const QString diskPath = QDir(defaultThumbRoot()).filePath(key + QStringLiteral(".img"));
    if (QFileInfo::exists(diskPath)) {
        QFile f(diskPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.readAll();
            const QPixmap pm = decodeSafe(raw, targetSize);
            if (!pm.isNull()) {
                memoryCache_.insert(key, new QPixmap(pm));
                callback(pm);
                return;
            }
            QFile::remove(diskPath);
        }
    }

    auto &waiters = inflight_[key];
    const bool first = waiters.isEmpty();
    waiters.append({QPointer<QObject>(owner), std::move(callback)});
    if (!first)
        return;

    net::HttpRequest req;
    req.url = safeUrl;
    req.timeoutMs = 15000;
    req.headers.append({QByteArrayLiteral("Accept"), QByteArrayLiteral("image/webp,image/png,image/jpeg,image/*;q=0.8")});
    transport_(req, owner, [this, key, diskPath, targetSize](const net::HttpResponse &resp) {
        const auto waitersCopy = inflight_.take(key);
        QPixmap pm;
        if (resp.statusCode >= 200 && resp.statusCode < 300 && resp.error.isEmpty()) {
            pm = decodeSafe(resp.body, targetSize);
            if (!pm.isNull()) {
                QDir().mkpath(defaultThumbRoot());
                QFile f(diskPath);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    f.write(resp.body);
                pruneDiskCache();
                memoryCache_.insert(key, new QPixmap(pm));
            }
        }
        for (const auto &w : waitersCopy) {
            if (w.first && w.second)
                w.second(pm);
        }
    });
}

void ThumbnailCache::clearAll()
{
    memoryCache_.clear();
    inflight_.clear();
    QDir dir(defaultThumbRoot());
    if (dir.exists())
        dir.removeRecursively();
}

} // namespace content::provider
