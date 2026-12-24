#pragma once

#include "marketplace/MarketplaceCache.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "marketplace/MarketplaceSecurity.hpp"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QUrl>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
struct ServerDefinition;

namespace marketplace {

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
    bool networkTimeout = false;
};

using HttpCallback = std::function<void(const HttpResponse &)>;
using AsyncHttpTransport = std::function<void(const HttpRequest &req, QObject *owner, HttpCallback done)>;

struct ProviderConfig {
    bool enabled = true;
    bool offlineMode = false;
    QString curseForgeApiKey;
    QString githubToken;
    QString playFabEndpoint;
    QString playFabEntityToken;
    QStringList githubRepositories;
};

struct ProviderFetchOutcome {
    ProviderStateInfo state;
    QList<MarketplaceListing> listings;
};

class MarketplaceProvider {
public:
    virtual ~MarketplaceProvider() = default;
    virtual ProviderId id() const = 0;
    virtual ProviderCapabilities capabilities() const = 0;

    virtual void fetchListings(
        const MarketplaceQuery &query,
        const ProviderConfig &config,
        MetadataCache &cache,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(ProviderFetchOutcome)> done) = 0;

    virtual void fetchListingDetails(
        const MarketplaceListing &listing,
        const ProviderConfig &config,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(MarketplaceListing, QString error)> done);
};

QList<MarketplaceListing> parseGitHubReleasesJson(
    const QString &repoSlug,
    const QByteArray &repoJson,
    const QByteArray &releasesJson,
    QString &error);

QList<MarketplaceListing> parseCurseForgeSearchJson(const QByteArray &json, QString &error);
int parseCurseForgePaginationTotal(const QByteArray &json);
QList<MarketplaceRelease> parseCurseForgeFilesJson(const QByteArray &json, const QUrl &projectUrl, QString &error);
QList<MarketplaceListing> parseMcpedlSubmissionsJson(const QByteArray &json, QString &error);
int parseMcpedlSubmissionsTotal(const QByteArray &json);
QList<MarketplaceListing> parsePlayFabCatalogJson(const QByteArray &json, QString &error);
QList<MarketplaceListing> parseBedrinthRegistryJson(const QByteArray &json, QString &error);
QList<MarketplaceRelease> parseLeviModReleasesJson(const QString &modId, const QByteArray &json, QString &error);

class MarketplaceService final : public QObject {
    Q_OBJECT
public:
    explicit MarketplaceService(const QString &cacheDirectory, QObject *parent = nullptr);
    ~MarketplaceService() override;

    void setTransportForTesting(AsyncHttpTransport transport);
    MetadataCache &metadataCache() { return metadataCache_; }
    ThumbnailCache &thumbnailCache() { return thumbnailCache_; }

    ProviderConfig loadConfig() const;
    void saveConfig(const ProviderConfig &config);
    bool isProviderEnabled(ProviderId id) const;
    void setProviderEnabled(ProviderId id, bool enabled);
    QList<ProviderCapabilities> allCapabilities() const;

    QStringList defaultGitHubRepositories() const;
    void addGitHubRepository(const QString &repoInput);
    void removeGitHubRepository(const QString &repoSlug);

    void search(const MarketplaceQuery &query, const ServerDefinition *server,
                const QStringList &installedPackages, const QHash<QString, QString> &pluginVersions,
                const QHash<QString, QString> &packVersions, const QHash<QString, QString> &lipVersions);
    void loadDetails(const MarketplaceListing &listing);
    void testCurseForgeKey(const QString &apiKey, QObject *owner,
                           std::function<void(bool ok, const QString &message)> done);
    void testPlayFabToken(const QString &endpoint, const QString &entityToken, QObject *owner,
                          std::function<void(bool ok, const QString &message)> done);

    QList<MarketplaceListing> filterAndSort(
        const MarketplaceQuery &query,
        const ServerDefinition *server,
        const QStringList &installedPackages,
        const QHash<QString, QString> &pluginVersions,
        const QHash<QString, QString> &packVersions,
        const QHash<QString, QString> &lipVersions,
        const QList<ProvenanceReceipt> &receipts) const;

    QList<ProviderStateInfo> providerStates() const { return states_.values(); }
    ProviderStateInfo providerState(ProviderId id) const { return states_.value(id); }
    int totalUnfilteredListings() const { return catalogByProviderSize(); }
    void setListingsForTesting(ProviderId id, const QList<MarketplaceListing> &listings, const ProviderStateInfo &state);
    void clearProviderCache(ProviderId id);
    void clearAllCaches();
    void cancelAll();

    static QString normalizeGitHubSlug(const QString &input);

signals:
    void searchFinished(quint64 generation);
    void detailsLoaded(const marketplace::MarketplaceListing &listing, const QString &error);

private:
    int catalogByProviderSize() const;
    void defaultHttpGet(const HttpRequest &req, QObject *owner, HttpCallback done);

    MetadataCache metadataCache_;
    ThumbnailCache thumbnailCache_;
    QNetworkAccessManager *network_ = nullptr;
    AsyncHttpTransport customTransport_;
    QList<std::shared_ptr<MarketplaceProvider>> providers_;
    QHash<ProviderId, QList<MarketplaceListing>> listingsByProvider_;
    QHash<ProviderId, ProviderStateInfo> states_;
    quint64 generation_ = 0;
    int pendingProviders_ = 0;
};

} // namespace marketplace
