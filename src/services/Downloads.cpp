#include "services/Downloads.hpp"
#include "services/Diagnostics.hpp"
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>

NetResult downloadHttps(const QUrl &url, qint64 limit)
{
    if (url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty())
        return {{}, "Enter a public HTTPS address without credentials."};
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "EndstoneManager");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    auto *reply = manager.get(request);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    NetResult result;
    QObject::connect(&timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] {
        while (reply->bytesAvailable() > 0) {
            const auto remaining = limit - result.bytes.size();
            if (!remaining) {
                result.error = "Download exceeds the package size limit.";
                reply->abort();
                return;
            }
            result.bytes += reply->read(qMin<qint64>(65536, remaining));
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timeout.start(150000);
    if (!reply->isFinished()) loop.exec();
    if (reply->error() != QNetworkReply::NoError && result.error.isEmpty()) result.error = reply->errorString();
    if (reply->url().scheme() != "https") result.error = "The final download URL must use HTTPS.";
    if (!result.error.isEmpty()) {
        result.bytes.clear();
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Downloads, "DL-001",
                            "A package download failed. Review the details in the requesting page.");
    }
    return result;
}
