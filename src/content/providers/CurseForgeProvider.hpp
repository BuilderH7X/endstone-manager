#pragma once

#include "content/providers/ProviderShared.hpp"

#include <QObject>
#include <atomic>
#include <functional>

namespace content::provider {

class CurseForgeProvider final : public IContentProvider {
public:
    static constexpr int kBedrockGameId = 78022;
    static constexpr int kClassAddons = 4984;
    static constexpr int kClassTexturePacks = 6929;
    static constexpr int kClassWorlds = 6913;
    static constexpr int kClassScripts = 6940;
    static constexpr int kClassSkinsExcluded = 6925;

    static constexpr const char *kSettingsApiKey = "contentProviders/curseforge/apiKey";
    static constexpr const char *kEnvApiKey = "ENDSTONE_CURSEFORGE_API_KEY";
    static constexpr const char *kSettingsGatewayUrl = "contentProviders/curseforge/gatewayUrl";
    static constexpr const char *kEnvGatewayUrl = "ENDSTONE_CURSEFORGE_GATEWAY_URL";
    static constexpr const char *kDefaultGatewayBase = "https://endstone-curseforge-proxy.builderh7x.workers.dev/v1";

    explicit CurseForgeProvider(net::AsyncHttpTransport transport = {});

    ProviderMetadata metadata() const override;
    void search(const ContentQuery &query,
                std::function<void(const SearchOutcome &)> callback) override;
    void resolveDownload(const ContentDescriptor &item,
                         const QString &version,
                         std::function<void(const DownloadOutcome &)> callback) override;
    void cancel() override;

    // Optional personal API key override & built-in caching gateway configuration
    // (zero hardcoded third-party API keys anywhere in source control or binaries).
    static QString configuredApiKey();
    static bool hasApiKey();
    static QString configuredGatewayUrl();
    static bool usingBuiltInGateway();
    static bool isReady();
    static void saveApiKey(const QString &apiKey);
    static void clearApiKey();
    void testConnection(const QString &candidateApiKey, QObject *owner,
                        std::function<void(bool ok, const QString &message)> callback);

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
    static QList<PortalFile> parseFilesResponse(const QByteArray &jsonBytes,
                                                const QUrl &fallbackPageUrl = {},
                                                bool *ok = nullptr);
    static int classIdForCategory(const QString &categorySlug);
    static int sortFieldForKey(const QString &sortKey);

private:
    net::AsyncHttpTransport transport_;
    std::shared_ptr<std::atomic_uint64_t> generation_;
    QObject fallbackOwner_;
};

} // namespace content::provider
