#pragma once

#include "content/CompatibilityEngine.hpp"
#include "content/ContentProviderBoundary.hpp"
#include "server/ServerDefinition.hpp"
#include "services/HttpTransport.hpp"

#include <QByteArray>
#include <QCache>
#include <QDateTime>
#include <QJsonDocument>
#include <QList>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

class QObject;

namespace content::provider {

inline constexpr qint64 kMaxJsonResponseBytes = 4LL * 1024 * 1024;
inline constexpr qint64 kMaxThumbnailBytes = 4LL * 1024 * 1024;
inline constexpr qint64 kMaxPackageDownloadBytes = 128LL * 1024 * 1024;
inline constexpr int kDefaultHttpTimeoutMs = 20000;
inline constexpr int kMaxThumbnailDimension = 2048;

struct PortalFile {
    QString id;
    QString name;
    QString fileName;
    QString fileType;       // e.g. "Add-On", "Resource Pack", "Behavior Pack", "World", "Archive"
    QString releaseType;    // e.g. "Release", "Beta", "Alpha"
    QString updatedDate;
    QStringList gameVersions;
    qint64 sizeBytes = 0;
    QString sizeFormatted;
    QUrl downloadUrl;
    QByteArray expectedSha256Hex;
    bool externalOnly = false;
    QUrl externalPageUrl;
};

struct PortalItem {
    QString providerId;     // "mcpedl" | "curseforge"
    QString itemId;
    QString slug;
    QString title;
    QString summary;
    QString author;
    QString version;
    QString categorySlug;   // "addons" | "texture-packs" | "maps" | "scripts"
    QString categoryLabel;  // Display label
    QString contentKind;    // "addon" | "resource_pack" | "behavior_pack" | "world"
    double rating = 0.0;
    qint64 downloadCount = 0;
    QString downloadsFormatted;
    QString updatedDate;
    QString sizeFormatted;
    QStringList tags;
    QStringList supportedBedrockVersions;
    QUrl pageUrl;
    QUrl thumbnailUrl;
    QList<QUrl> galleryUrls;
    QList<PortalFile> files;
    PortalFile primaryFile;
    bool externalOnly = false;
    bool installed = false;

    ContentDescriptor toContentDescriptor() const;
};

struct PortalQuery {
    QString text;
    QString category = QStringLiteral("all"); // "all", "addons", "texture-packs", "maps", "scripts"
    QString sort = QStringLiteral("latest");
    int page = 1;           // 1-based
    int pageSize = 24;
    bool forceRefresh = false;
};

struct PortalResult {
    QList<PortalItem> items;
    int page = 1;
    int totalCount = 0;
    bool hasMore = false;
    bool fromCache = false;
    ProviderError error;
};

struct DownloadProgress {
    qint64 receivedBytes = 0;
    qint64 totalBytes = 0;
};

struct FileDownloadResult {
    QString localPath;
    QByteArray sha256Hex;
    qint64 bytes = 0;
    bool hashVerified = false;
    bool cancelled = false;
    QString error;
};

// URL & host safety helpers (HTTPS only, blocks loopback/RFC1918/userinfo/fragments)
bool isSafeHttpsUrl(const QUrl &url);
bool validateRedirectUrl(const QUrl &base, const QUrl &redirectTarget, QUrl *resolved = nullptr);
QUrl rewriteLegacyMcpedlHost(const QUrl &url);
QString safeFileName(const QString &rawName, const QString &fallback = QStringLiteral("package.mcaddon"));
QString inferPackFileType(const QString &fileName, const QString &label = {});

// Parsing / display formatting helpers
QString stripHtmlAndDecode(const QString &input);
QString formatCompactCount(qint64 count);
QString formatFileSize(qint64 bytes);
QString formatIsoDate(const QString &isoOrDate);
ProviderError classifyHttpError(const net::HttpResponse &resp, const QString &providerLabel);

// Shared async HTTPS transport (Qt Network, bounded body, redirect guard, credential redaction)
net::AsyncHttpTransport defaultHttpTransport();

// Streaming HTTPS file download to disk with redirect check, size cap, SHA-256 hash & cancel token
void downloadHttpsFileAsync(
    const QUrl &url,
    const QString &destinationPath,
    qint64 maxBytes,
    const QByteArray &expectedSha256Hex,
    std::shared_ptr<std::atomic_bool> cancelToken,
    QObject *owner,
    std::function<void(const DownloadProgress &)> onProgress,
    std::function<void(const FileDownloadResult &)> onDone);

bool verifySha256Hex(const QString &filePath, const QByteArray &expectedHex, QByteArray *actualHex = nullptr);

// Safe static compatibility pre-flight scan (delegates to CompatibilityEngine::scanArchiveFile)
content::compat::CompatibilityItemReport scanDownloadedArchive(const QString &archivePath,
                                                               const ServerDefinition &server);

// Bounded on-disk JSON metadata cache with TTL and corrupt-file recovery
class ProviderMetadataCache final {
public:
    static constexpr int kDefaultTtlSeconds = 15 * 60;
    static constexpr int kMaxEntriesPerProvider = 32;
    static constexpr qint64 kMaxEntryBytes = 2LL * 1024 * 1024;

    static QByteArray get(const QString &providerId, const QString &cacheKey,
                          int ttlSeconds = kDefaultTtlSeconds);
    static void put(const QString &providerId, const QString &cacheKey, const QByteArray &jsonBytes);
    static void clear(const QString &providerId);
    static QString cacheDirectory(const QString &providerId);
    static void setRootOverrideForTesting(const QString &rootDir);
};

// Bounded async thumbnail cache (memory + disk PNG/JPEG/WEBP, dimension & byte caps)
class ThumbnailCache final {
public:
    static ThumbnailCache &instance();

    void setTransportForTesting(net::AsyncHttpTransport transport);
    void fetch(const QUrl &url, const QSize &targetSize, QObject *owner,
               std::function<void(const QPixmap &)> callback);
    void clearAll();
    static QString diskDirectory();
    static void setRootOverrideForTesting(const QString &rootDir);

private:
    ThumbnailCache();
    QString keyFor(const QUrl &url) const;
    QPixmap decodeSafe(const QByteArray &bytes, const QSize &targetSize) const;
    void pruneDiskCache();

    QCache<QString, QPixmap> memoryCache_;
    QHash<QString, QList<std::pair<QPointer<QObject>, std::function<void(const QPixmap &)>>>> inflight_;
    net::AsyncHttpTransport transport_;
};

} // namespace content::provider
