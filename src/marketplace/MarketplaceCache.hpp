#pragma once

#include "marketplace/MarketplaceModels.hpp"

#include <QCache>
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace marketplace {

struct CachedProviderData {
    bool hit = false;
    bool expired = false;
    bool corrupt = false;
    QDateTime fetchedAt;
    QString etag;
    QString lastModified;
    QList<MarketplaceListing> listings;
};

class MetadataCache final {
public:
    explicit MetadataCache(const QString &rootDirectory);

    QString rootDirectory() const { return root_; }
    void setMaxDiskBytes(qint64 bytes) { maxDiskBytes_ = qMax<qint64>(1024 * 1024, bytes); }
    qint64 maxDiskBytes() const { return maxDiskBytes_; }
    void setExpiryDays(int days) { expiryDays_ = qBound(1, days, 90); }
    int expiryDays() const { return expiryDays_; }

    CachedProviderData load(ProviderId id) const;
    bool save(ProviderId id, const QList<MarketplaceListing> &listings,
              const QString &etag = {}, const QString &lastModified = {});
    bool clearProvider(ProviderId id);
    bool clearAll();
    qint64 currentDiskBytes() const;

private:
    QString fileForProvider(ProviderId id) const;
    void enforceDiskBudget();

    QString root_;
    qint64 maxDiskBytes_ = 64LL * 1024 * 1024;
    int expiryDays_ = 7;
};

class ThumbnailCache final : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const QPixmap &pixmap)>;

    explicit ThumbnailCache(const QString &directory, QObject *parent = nullptr);
    ~ThumbnailCache() override;

    void setMemoryLimitBytes(int bytes);
    void setDiskLimitBytes(qint64 bytes) { diskLimitBytes_ = qMax<qint64>(512 * 1024, bytes); }
    void setMaxCompressedBytes(qint64 bytes) { maxCompressedBytes_ = qBound<qint64>(64 * 1024, bytes, 4LL * 1024 * 1024); }
    int memoryCostBytes() const { return memory_.totalCost(); }
    int cachedItemCount() const { return memory_.count(); }
    qint64 currentDiskBytes() const;

    QPixmap cachedSync(const QUrl &url);
    void fetch(const QUrl &url, bool offlineMode, Callback callback);
    void cancelAll();
    bool clearAll();

    static QImage decodeSafeImage(const QByteArray &bytes, int maxEdge = 256);

private:
    QString diskPathFor(const QUrl &url) const;
    void startNext();
    void completeUrl(const QString &key, const QPixmap &pixmap);
    void enforceDiskLimit();

    QString directory_;
    QNetworkAccessManager *network_ = nullptr;
    QCache<QString, QPixmap> memory_;
    QHash<QString, QList<Callback>> pending_;
    QList<QUrl> queue_;
    QHash<QString, QNetworkReply *> active_;
    qint64 diskLimitBytes_ = 32LL * 1024 * 1024;
    qint64 maxCompressedBytes_ = 1024 * 1024;
    int maxConcurrent_ = 4;
};

} // namespace marketplace
