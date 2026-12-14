#include "marketplace/MarketplaceCache.hpp"
#include "marketplace/MarketplaceSecurity.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <algorithm>

namespace marketplace {
namespace {
constexpr qint64 maxMetadataReadBytes = 16LL * 1024 * 1024;
}

MetadataCache::MetadataCache(const QString &rootDirectory)
    : root_(rootDirectory)
{
}

QString MetadataCache::fileForProvider(ProviderId id) const
{
    return QDir(root_).filePath(QStringLiteral("providers/%1.json").arg(providerKey(id)));
}

CachedProviderData MetadataCache::load(ProviderId id) const
{
    CachedProviderData out;
    const QString path = fileForProvider(id);
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || info.isSymLink())
        return out;

    const QByteArray raw = content::boundedRead(path, maxMetadataReadBytes);
    if (raw.isEmpty()) {
        out.corrupt = true;
        return out;
    }

    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.corrupt = true;
        QFile::remove(path);
        return out;
    }

    const auto obj = doc.object();
    if (obj.value("provider").toString() != providerKey(id) || !obj.value("listings").isArray()) {
        out.corrupt = true;
        QFile::remove(path);
        return out;
    }

    out.fetchedAt = QDateTime::fromString(obj.value("fetchedUtc").toString(), Qt::ISODate);
    out.etag = obj.value("etag").toString();
    out.lastModified = obj.value("lastModified").toString();
    if (!out.fetchedAt.isValid()) {
        out.corrupt = true;
        QFile::remove(path);
        return out;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    out.expired = out.fetchedAt.addDays(expiryDays_) < now;

    const auto arr = obj.value("listings").toArray();
    out.listings.reserve(arr.size());
    for (const auto &entry : arr) {
        if (!entry.isObject()) continue;
        auto listing = listingFromJson(entry.toObject());
        if (!listing.id.isEmpty() && !listing.title.isEmpty())
            out.listings.append(std::move(listing));
    }
    out.hit = true;
    return out;
}

bool MetadataCache::save(ProviderId id, const QList<MarketplaceListing> &listings,
                         const QString &etag, const QString &lastModified)
{
    if (root_.isEmpty()) return false;
    const QString providersDir = QDir(root_).filePath("providers");
    if (!QDir().mkpath(providersDir)) return false;

    QJsonArray arr;
    for (const auto &l : listings)
        arr.append(listingToJson(l));

    const QJsonObject payload{
        {"schemaVersion", 1},
        {"provider", providerKey(id)},
        {"fetchedUtc", QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate)},
        {"etag", etag},
        {"lastModified", lastModified},
        {"listings", arr}
    };
    const QByteArray bytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxMetadataReadBytes)
        return false;

    const bool ok = content::saveBytes(fileForProvider(id), bytes);
    if (ok) enforceDiskBudget();
    return ok;
}

bool MetadataCache::clearProvider(ProviderId id)
{
    const QString path = fileForProvider(id);
    return !QFile::exists(path) || QFile::remove(path);
}

bool MetadataCache::clearAll()
{
    const QDir dir(QDir(root_).filePath("providers"));
    if (!dir.exists()) return true;
    bool ok = true;
    for (const auto &fi : dir.entryInfoList({"*.json"}, QDir::Files | QDir::NoSymLinks))
        if (!QFile::remove(fi.absoluteFilePath())) ok = false;
    return ok;
}

qint64 MetadataCache::currentDiskBytes() const
{
    const QDir dir(QDir(root_).filePath("providers"));
    if (!dir.exists()) return 0;
    qint64 total = 0;
    for (const auto &fi : dir.entryInfoList({"*.json"}, QDir::Files | QDir::NoSymLinks))
        total += fi.size();
    return total;
}

void MetadataCache::enforceDiskBudget()
{
    const QDir dir(QDir(root_).filePath("providers"));
    if (!dir.exists()) return;
    auto files = dir.entryInfoList({"*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
    qint64 total = 0;
    for (const auto &fi : files) total += fi.size();
    for (qsizetype i = files.size() - 1; i >= 0 && total > maxDiskBytes_; --i) {
        const qint64 sz = files.at(i).size();
        if (QFile::remove(files.at(i).absoluteFilePath()))
            total -= sz;
    }
}

ThumbnailCache::ThumbnailCache(const QString &directory, QObject *parent)
    : QObject(parent), directory_(directory), network_(new QNetworkAccessManager(this))
{
    memory_.setMaxCost(12 * 1024 * 1024); // 12 MiB decoded pixmap budget
}

ThumbnailCache::~ThumbnailCache()
{
    cancelAll();
}

void ThumbnailCache::setMemoryLimitBytes(int bytes)
{
    memory_.setMaxCost(qMax(512 * 1024, bytes));
}

QImage ThumbnailCache::decodeSafeImage(const QByteArray &bytes, int maxEdge)
{
    if (bytes.isEmpty() || bytes.size() > 4 * 1024 * 1024)
        return {};
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly))
        return {};
    QImageReader reader(&buffer);
    const QByteArray fmt = reader.format().toLower();
    if (fmt != "png" && fmt != "jpeg" && fmt != "jpg" && fmt != "webp")
        return {};
    const QSize declared = reader.size();
    if (!declared.isValid() || declared.width() <= 0 || declared.height() <= 0
        || declared.width() > 2048 || declared.height() > 2048)
        return {};
    QImage image = reader.read();
    if (image.isNull())
        return {};
    if (image.width() > maxEdge || image.height() > maxEdge)
        image = image.scaled(maxEdge, maxEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image;
}

QString ThumbnailCache::diskPathFor(const QUrl &url) const
{
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha256).toHex());
    return QDir(directory_).filePath(hash + QStringLiteral(".png"));
}

qint64 ThumbnailCache::currentDiskBytes() const
{
    const QDir dir(directory_);
    if (!dir.exists()) return 0;
    qint64 total = 0;
    for (const auto &fi : dir.entryInfoList({"*.png"}, QDir::Files | QDir::NoSymLinks))
        total += fi.size();
    return total;
}

QPixmap ThumbnailCache::cachedSync(const QUrl &url)
{
    if (!isSafeProviderUrl(url)) return {};
    const QString key = url.toString();
    if (auto *mem = memory_.object(key))
        return *mem;

    if (directory_.isEmpty()) return {};
    const QString path = diskPathFor(url);
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile() || fi.isSymLink())
        return {};
    const QByteArray raw = content::boundedRead(path, maxCompressedBytes_);
    const QImage img = decodeSafeImage(raw, 256);
    if (img.isNull()) {
        QFile::remove(path);
        return {};
    }
    const QPixmap pix = QPixmap::fromImage(img);
    const int cost = qMax(1, static_cast<int>(pix.width() * pix.height() * 4));
    memory_.insert(key, new QPixmap(pix), cost);
    return pix;
}

void ThumbnailCache::fetch(const QUrl &url, bool offlineMode, Callback callback)
{
    if (!callback) return;
    if (!isSafeProviderUrl(url)) {
        callback({});
        return;
    }
    const QPixmap existing = cachedSync(url);
    if (!existing.isNull() || offlineMode) {
        callback(existing);
        return;
    }

    const QString key = url.toString();
    const bool alreadyQueued = pending_.contains(key);
    pending_[key].append(std::move(callback));
    if (alreadyQueued)
        return;
    queue_.append(url);
    startNext();
}

void ThumbnailCache::startNext()
{
    while (active_.size() < maxConcurrent_ && !queue_.isEmpty()) {
        const QUrl url = queue_.takeFirst();
        const QString key = url.toString();
        if (!pending_.contains(key))
            continue;

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("EndstoneManager/1.2"));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setTransferTimeout(15000);

        auto *reply = network_->get(req);
        active_.insert(key, reply);
        connect(reply, &QNetworkReply::finished, this, [this, key, url, reply] {
            active_.remove(key);
            QPixmap result;
            const QUrl finalUrl = reply->url();
            if (reply->error() == QNetworkReply::NoError && isSafeProviderUrl(finalUrl)) {
                const QByteArray bytes = reply->read(maxCompressedBytes_ + 1);
                if (bytes.size() <= maxCompressedBytes_) {
                    const QImage img = decodeSafeImage(bytes, 256);
                    if (!img.isNull()) {
                        result = QPixmap::fromImage(img);
                        const int cost = qMax(1, static_cast<int>(result.width() * result.height() * 4));
                        memory_.insert(key, new QPixmap(result), cost);
                        if (!directory_.isEmpty() && QDir().mkpath(directory_)) {
                            QByteArray out;
                            QBuffer buf(&out);
                            if (buf.open(QIODevice::WriteOnly) && img.save(&buf, "PNG")
                                && out.size() <= maxCompressedBytes_) {
                                content::saveBytes(diskPathFor(url), out);
                                enforceDiskLimit();
                            }
                        }
                    }
                }
            }
            reply->deleteLater();
            completeUrl(key, result);
            startNext();
        });
    }
}

void ThumbnailCache::completeUrl(const QString &key, const QPixmap &pixmap)
{
    const auto callbacks = pending_.take(key);
    for (const auto &cb : callbacks) {
        if (cb) cb(pixmap);
    }
}

void ThumbnailCache::cancelAll()
{
    queue_.clear();
    const auto keys = active_.keys();
    for (const auto &k : keys) {
        if (auto *reply = active_.take(k)) {
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
    }
    const auto pendingCallbacks = pending_;
    pending_.clear();
    for (const auto &list : pendingCallbacks) {
        for (const auto &cb : list) {
            if (cb) cb({});
        }
    }
}

bool ThumbnailCache::clearAll()
{
    cancelAll();
    memory_.clear();
    const QDir dir(directory_);
    if (!dir.exists()) return true;
    bool ok = true;
    for (const auto &fi : dir.entryInfoList({"*.png"}, QDir::Files | QDir::NoSymLinks))
        if (!QFile::remove(fi.absoluteFilePath())) ok = false;
    return ok;
}

void ThumbnailCache::enforceDiskLimit()
{
    if (directory_.isEmpty()) return;
    const QDir dir(directory_);
    if (!dir.exists()) return;
    auto files = dir.entryInfoList({"*.png"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
    qint64 total = 0;
    for (const auto &fi : files) total += fi.size();
    for (qsizetype i = files.size() - 1; i >= 0 && total > diskLimitBytes_; --i) {
        const qint64 sz = files.at(i).size();
        if (QFile::remove(files.at(i).absoluteFilePath()))
            total -= sz;
    }
}

} // namespace marketplace
