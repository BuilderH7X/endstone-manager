#pragma once

#include "marketplace/MarketplaceModels.hpp"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace marketplace {
class MarketplaceService;
}

namespace extensions {

enum class ExtensionId {
    AddonManager,
    MinecraftMarketplace,
    CurseForge,
    Mcpedl,
    LeviMc,
    GitHubReleases,
    BedrinthLip
};

enum class ExtensionHealth {
    Enabled,
    Disabled,
    AuthRequired,
    Offline,
    ExternalPortal,
    Unavailable,
    Failed
};

struct ExtensionDescriptor {
    ExtensionId id = ExtensionId::AddonManager;
    QString key;
    QString title;
    QString iconName;
    QString summary;
    QString capabilitySummary;
    QString targetSection; // "import" or "marketplace"
    QString providerKey;   // "" for Add-on Manager, or provider key for Marketplace providers
    QString version;
    bool requiresAuth = false;
    bool externalPortalOnly = false;
    bool defaultEnabled = true;
};

struct ExtensionRuntimeState {
    ExtensionId id = ExtensionId::AddonManager;
    bool enabled = true;
    ExtensionHealth health = ExtensionHealth::Enabled;
    QString badgeText;
    QString statusText;
    QString lastError;
    int listingCount = 0;
    qint64 cacheBytes = 0;
    QDateTime lastRefresh;
};

class ExtensionRegistry final {
public:
    static QList<ExtensionDescriptor> allDescriptors();
    static ExtensionDescriptor descriptor(ExtensionId id);

    static bool isEnabled(ExtensionId id);
    static void setEnabled(ExtensionId id, bool enabled, marketplace::MarketplaceService *service = nullptr);

    static ExtensionRuntimeState evaluateState(ExtensionId id, marketplace::MarketplaceService *service = nullptr);
    static bool clearCache(ExtensionId id, marketplace::MarketplaceService *service = nullptr);
    static QString repair(ExtensionId id, marketplace::MarketplaceService *service = nullptr);
    static QString diagnosticsReport(ExtensionId id, marketplace::MarketplaceService *service = nullptr);
    static QString healthLabel(ExtensionHealth health);
};

} // namespace extensions
