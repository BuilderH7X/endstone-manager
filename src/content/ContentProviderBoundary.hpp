#pragma once

#include <QByteArray>
#include <QFlags>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

namespace content::provider {

/**
 * @brief Provider-independent integration boundary for future content discovery.
 *
 * Endstone Manager ships ZERO built-in marketplace providers after Stage 8.
 * A future contributor may implement IContentProvider in a separate contribution
 * and register it with ContentProviderRegistry. Downloaded packages must always
 * be handed off to existing local inspection, CompatibilityEngine, and import
 * transaction workflows rather than bypassing them.
 *
 * License requirement: Apache-2.0 compatible original implementation only.
 * Do not copy GPL-licensed code, assets, or bundled catalogues.
 */

enum class ProviderCapability : unsigned int {
    None           = 0,
    Search         = 1u << 0,
    Categories     = 1u << 1,
    Versions       = 1u << 2,
    DirectDownload = 1u << 3,
    IntegrityHash  = 1u << 4,
    RequiresAuth   = 1u << 5
};
Q_DECLARE_FLAGS(ProviderCapabilities, ProviderCapability)
Q_DECLARE_OPERATORS_FOR_FLAGS(ProviderCapabilities)

enum class ProviderErrorCode {
    None,
    Offline,
    AuthRequired,
    RateLimited,
    NetworkError,
    InvalidResponse,
    Cancelled,
    Unsupported
};

struct ProviderError {
    ProviderErrorCode code = ProviderErrorCode::None;
    QString message; // Must never contain secrets, tokens, or API keys.
    bool isError() const { return code != ProviderErrorCode::None; }
};

struct ProviderMetadata {
    QString id;              // Stable lowercase identifier, e.g. "example-provider"
    QString displayName;
    QString description;
    QString version;
    QString licenseNotice;   // Provenance / SPDX identifier
    ProviderCapabilities capabilities = ProviderCapability::None;
};

struct ContentQuery {
    QString text;
    QString category;
    QString targetBedrockVersion;
    QString targetLoader;    // "endstone", "levilamina", or "bedrock"
    int page = 0;
    int pageSize = 20;
};

struct ContentDescriptor {
    QString providerId;
    QString itemId;
    QString title;
    QString summary;
    QString author;
    QString latestVersion;
    QString contentKind;     // "behavior_pack", "resource_pack", "addon", "plugin", "world"
    QStringList supportedBedrockVersions;
    QUrl pageUrl;
    QUrl thumbnailUrl;
};

struct DownloadDescriptor {
    QString providerId;
    QString itemId;
    QString version;
    QString fileName;
    QUrl downloadUrl;        // Must be HTTPS and validated before fetching
    qint64 expectedBytes = 0;
    QByteArray expectedSha256Hex; // Optional; integrity check does NOT prove trustworthiness
};

struct SearchOutcome {
    QList<ContentDescriptor> items;
    bool hasMore = false;
    int totalCount = 0;
    ProviderError error;
};

struct DownloadOutcome {
    DownloadDescriptor descriptor;
    ProviderError error;
};

class IContentProvider {
public:
    virtual ~IContentProvider() = default;
    virtual ProviderMetadata metadata() const = 0;

    // Implementations MUST be non-blocking on the GUI thread and cancellable via cancel().
    virtual void search(const ContentQuery &query,
                        std::function<void(const SearchOutcome &)> callback) = 0;
    virtual void resolveDownload(const ContentDescriptor &item,
                                 const QString &version,
                                 std::function<void(const DownloadOutcome &)> callback) = 0;
    virtual void cancel() = 0;
};

/**
 * @brief Lightweight registry for future contributor-supplied content providers.
 *
 * Intentionally starts EMPTY with zero built-in providers.
 */
class ContentProviderRegistry final {
public:
    static ContentProviderRegistry &instance()
    {
        static ContentProviderRegistry registry;
        return registry;
    }

    void registerProvider(std::shared_ptr<IContentProvider> provider)
    {
        if (!provider) return;
        const QString id = provider->metadata().id.trimmed().toLower();
        if (id.isEmpty()) return;
        unregisterProvider(id);
        providers_.append(std::move(provider));
    }

    bool unregisterProvider(const QString &id)
    {
        const QString target = id.trimmed().toLower();
        const auto removed = providers_.removeIf([&target](const std::shared_ptr<IContentProvider> &p) {
            return p && p->metadata().id.trimmed().toLower() == target;
        });
        return removed > 0;
    }

    void clear() { providers_.clear(); }

    QList<std::shared_ptr<IContentProvider>> providers() const { return providers_; }

    std::shared_ptr<IContentProvider> find(const QString &id) const
    {
        const QString target = id.trimmed().toLower();
        for (const auto &p : providers_) {
            if (p && p->metadata().id.trimmed().toLower() == target)
                return p;
        }
        return {};
    }

private:
    ContentProviderRegistry() = default;
    QList<std::shared_ptr<IContentProvider>> providers_;
};

} // namespace content::provider
