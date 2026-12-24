#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace marketplace {

enum class ProviderId {
    LeviMc,
    GitHubReleases,
    CurseForge,
    Bedrinth,
    Mcpedl,
    OfficialMarketplace
};

enum class ContentKind {
    Unknown,
    EndstonePlugin,
    LeviLaminaMod,
    BehaviorPack,
    ResourcePack,
    Addon,
    World,
    WorldTemplate,
    UtilityTool,
    Unsupported
};

enum class ContentCategory {
    All,
    EndstonePlugins,
    LeviLaminaMods,
    BehaviorPacks,
    ResourcePacks,
    Addons,
    Worlds,
    WorldTemplates,
    Performance,
    Administration,
    ProtectionAntiCheat,
    Gameplay,
    Utilities,
    QualityOfLife,
    DevelopmentTools
};

enum class CompatibilityStatus {
    Compatible,
    CompatibleWithWarnings,
    DependencyRequired,
    RequiresExperimental,
    NotTestedOnVersion,
    UnknownCompatibility,
    ManualReviewRequired,
    Incompatible
};

enum class DownloadMode {
    DirectDownload,
    ExternalBrowserOnly,
    LipPlanOnly,
    Unavailable
};

enum class ProviderStatus {
    Ready,
    Disabled,
    Offline,
    NetworkUnavailable,
    AuthRequired,
    InvalidAuth,
    RateLimited,
    UnsupportedApi,
    InvalidResponse,
    Error
};

enum class SortOrder {
    Relevance,
    Name,
    Updated,
    Downloads,
    PopularWeek,
    PopularMonth
};

struct ProviderCapabilities {
    ProviderId id = ProviderId::LeviMc;
    QString key;
    QString displayName;
    bool supportsSearch = true;
    bool supportsCategories = true;
    bool supportsPagination = true;
    bool supportsReleaseDetails = true;
    bool supportsDirectDownload = false;
    bool supportsConditionalRequests = false;
    bool requiresAuth = false;
    bool readOnlyExternalOnly = false;
};

struct MarketplaceDependency {
    QString id;
    QString name;
    QString versionConstraint;
    bool optional = false;
    bool supported = true;
};

struct MarketplaceRelease {
    QString id;
    QString version;
    QString title;
    QString changelog;
    QString fileName;
    QString variant;
    QStringList bedrockVersions;
    QString apiVersion;
    QString loaderRequirement; // "endstone", "levilamina", "bedrock", ""
    QStringList platforms;     // e.g. "win-x64", "linux-x64", "any"
    QList<MarketplaceDependency> dependencies;
    QUrl downloadUrl;
    QUrl externalPageUrl;
    QByteArray publisherSha256;
    qint64 fileSizeBytes = -1;
    QDateTime publishedAt;
    bool prerelease = false;
    bool sourceArchive = false;
    bool requiresExperimental = false;
    QString minBedrockVersion;
    QString maxBedrockVersion;
    DownloadMode downloadMode = DownloadMode::ExternalBrowserOnly;
};

struct MarketplaceListing {
    ProviderId provider = ProviderId::LeviMc;
    QString id;              // Stable provider-scoped or canonical ID
    QString canonicalSlug;
    QString title;
    QString author;
    QString summary;
    QString fullDescription;
    QString license;
    ContentKind kind = ContentKind::Unknown;
    QList<ContentCategory> categories;
    QStringList tags;
    QStringList supportedBedrockVersions;
    QString loaderRequirement; // "endstone", "levilamina", "bedrock", ""
    QStringList platforms;
    QList<MarketplaceDependency> dependencies;
    QList<MarketplaceRelease> releases;
    QUrl projectUrl;
    QUrl thumbnailUrl;
    QList<QUrl> screenshotUrls;
    QDateTime updatedAt;
    qint64 downloadCount = -1; // -1 when provider does not supply genuine download count
    bool isFeatured = false;
    bool isEditorial = false;
    bool requiresManualVisit = false;
    bool requiresExperimental = false;
    bool javaEditionOnly = false;
    bool clientOnly = false;
    QString minBedrockVersion;
    QString maxBedrockVersion;
    QString manifestUuid;
    QString lipPackageId;
    double rating = -1.0; // -1 when provider does not supply a genuine rating (0.0..5.0)
};

struct CompatibilityResult {
    CompatibilityStatus status = CompatibilityStatus::UnknownCompatibility;
    QString badgeText;
    QString reason;
    bool installable = false;
    bool restartLikely = true;
};

struct MarketplaceQuery {
    QString searchText;
    QString providerKey; // empty = all enabled
    ContentKind kindFilter = ContentKind::Unknown; // Unknown = all
    ContentCategory category = ContentCategory::All;
    bool compatibleOnly = false;
    bool installedOnly = false;
    QString bedrockVersionFilter;
    QString loaderFilter;
    QString platformFilter;
    SortOrder sort = SortOrder::Relevance;
    int page = 0;
    int pageSize = 24;
    bool offlineMode = false;
    bool appendPage = false;
};

struct ProviderStateInfo {
    ProviderId id = ProviderId::LeviMc;
    QString key;
    QString displayName;
    ProviderStatus status = ProviderStatus::Ready;
    QString message;
    QDateTime lastRefresh;
    bool fromCache = false;
    bool staleCache = false;
    int totalCount = 0;
    int upstreamTotalCount = -1;
    int currentPage = 0;
    bool hasMorePages = false;
};

struct ProvenanceReceipt {
    QString providerKey;
    QString listingId;
    QString title;
    QString version;
    QString manifestUuid;
    QString packageId;
    QString lipPackageId;
    QString installMethod;       // "marketplace", "import", "manual", "manager"
    QString targetServerId;
    QStringList relatedPackIds;  // Linked companion pack UUIDs from same bundle/source
    QString installedPath;
    QString downloadUrl;
    QByteArray publisherSha256;
    QByteArray installedSha256;
    bool publisherHashVerified = false;
    QDateTime installedAt;
};

QString removeProvenanceReceipts(const QString &serverDirectory, const QStringList &keysOrPaths);

struct InstalledMatch {
    bool installed = false;
    QString installedVersion;
    bool updateAvailable = false;
    QString availableVersion;
    QString matchBasis; // "manifestUuid", "packageId", "lipPackageId", "provenance"
};

QString providerKey(ProviderId id);
QString providerDisplayName(ProviderId id);
ProviderId providerFromKey(const QString &key);
QString contentKindLabel(ContentKind kind);
QString categoryLabel(ContentCategory category);
QString compatibilityLabel(CompatibilityStatus status);
QString providerStatusLabel(ProviderStatus status);
ContentCategory inferCategory(const QStringList &tags, ContentKind kind, const QString &text = {});

QJsonObject listingToJson(const MarketplaceListing &listing);
MarketplaceListing listingFromJson(const QJsonObject &obj);

QList<ProvenanceReceipt> loadProvenanceReceipts(const QString &serverDirectory);
QString recordProvenanceReceipt(const QString &serverDirectory, const ProvenanceReceipt &receipt);

} // namespace marketplace
