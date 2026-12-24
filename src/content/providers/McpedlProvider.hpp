#pragma once

#include "content/providers/ProviderShared.hpp"

#include <QObject>
#include <atomic>
#include <functional>

namespace content::provider {

class McpedlProvider final : public IContentProvider {
public:
    explicit McpedlProvider(net::AsyncHttpTransport transport = {});

    ProviderMetadata metadata() const override;
    void search(const ContentQuery &query,
                std::function<void(const SearchOutcome &)> callback) override;
    void resolveDownload(const ContentDescriptor &item,
                         const QString &version,
                         std::function<void(const DownloadOutcome &)> callback) override;
    void cancel() override;

    // Portal-grade API used by AddonPortalPage
    void searchPortal(const PortalQuery &query, QObject *owner,
                      std::function<void(const PortalResult &)> callback);
    void fetchFiles(const PortalItem &item, QObject *owner,
                    std::function<void(const QList<PortalFile> &, const ProviderError &)> callback);
    void clearCache();
    void setTransportForTesting(net::AsyncHttpTransport transport);

    static PortalResult parseSearchResponse(const QByteArray &jsonBytes,
                                            const PortalQuery &query,
                                            bool *ok = nullptr);
    static QList<PortalFile> parseFilesResponse(const QByteArray &jsonBytes, bool *ok = nullptr);
    static bool matchesCategory(const PortalItem &item, const QString &categorySlug);

private:
    void fetchPageInternal(const PortalQuery &query,
                           int upstreamPage,
                           int extraPagesLeft,
                           QList<PortalItem> accumulated,
                           std::shared_ptr<std::atomic_uint64_t> genSnapshot,
                           quint64 expectedGen,
                           QObject *owner,
                           std::function<void(const PortalResult &)> callback,
                           bool allowRetry);

    net::AsyncHttpTransport transport_;
    std::shared_ptr<std::atomic_uint64_t> generation_;
    QObject fallbackOwner_;
    QHash<QString, QList<PortalFile>> cachedFilesBySlug_;
};

} // namespace content::provider
