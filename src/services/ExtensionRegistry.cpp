#include "services/ExtensionRegistry.hpp"
#include "marketplace/MarketplaceProviders.hpp"
#include "marketplace/MarketplaceSecurity.hpp"
#include "monitoring/ResourceSample.hpp"
#include "services/Diagnostics.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>

namespace extensions {
namespace {
QString trE(const char *text)
{
    return QCoreApplication::translate("ExtensionRegistry", text);
}

QString legacySettingKey(ExtensionId id)
{
    switch (id) {
    case ExtensionId::AddonManager: return QStringLiteral("extensions/importCenter");
    case ExtensionId::LeviMc: return QStringLiteral("extensions/leviCatalogue");
    default: return {};
    }
}

marketplace::ProviderId toProviderId(ExtensionId id)
{
    switch (id) {
    case ExtensionId::MinecraftMarketplace: return marketplace::ProviderId::OfficialMarketplace;
    case ExtensionId::CurseForge: return marketplace::ProviderId::CurseForge;
    case ExtensionId::Mcpedl: return marketplace::ProviderId::Mcpedl;
    case ExtensionId::LeviMc: return marketplace::ProviderId::LeviMc;
    case ExtensionId::GitHubReleases: return marketplace::ProviderId::GitHubReleases;
    case ExtensionId::BedrinthLip: return marketplace::ProviderId::Bedrinth;
    case ExtensionId::AddonManager:
    default: return marketplace::ProviderId::LeviMc;
    }
}
} // namespace

QList<ExtensionDescriptor> ExtensionRegistry::allDescriptors()
{
    return {
        {
            ExtensionId::AddonManager,
            QStringLiteral("addon-manager"),
            trE("Add-on Manager & Import Center"),
            QStringLiteral("addons"),
            trE("Import .mcaddon, .mcpack, .mcworld, ZIP archives, and unpacked folders with manifest inspection, BP+RP grouping, world activation, and safe rollback."),
            trE("Offline local archives · Folder import · World pack activation · Rollback"),
            QStringLiteral("import"),
            {},
            QStringLiteral("1.3.0"),
            false,
            false,
            true
        },
        {
            ExtensionId::CurseForge,
            QStringLiteral("curseforge"),
            trE("CurseForge (Bedrock)"),
            QStringLiteral("search"),
            trE("Discover Minecraft Bedrock add-ons, resource packs, and worlds via the official CurseForge API using your personal API key."),
            trE("Search · Categories · Pagination · Direct downloads when permitted by author"),
            QStringLiteral("marketplace"),
            QStringLiteral("curseforge"),
            QStringLiteral("1.3.0"),
            true,
            false,
            true
        },
        {
            ExtensionId::Mcpedl,
            QStringLiteral("mcpedl"),
            trE("MCPEDL (Live Community Catalogue)"),
            QStringLiteral("worlds"),
            trE("Browse, search, and install Bedrock add-ons, texture packs, worlds, and scripts via the live MCPEDL submissions API and official CDN downloads."),
            trE("Live catalog search · Categories · Thumbnails & screenshots · Direct CDN download"),
            QStringLiteral("marketplace"),
            QStringLiteral("mcpedl"),
            QStringLiteral("1.3.0"),
            false,
            false,
            true
        },
        {
            ExtensionId::MinecraftMarketplace,
            QStringLiteral("marketplace"),
            trE("Minecraft Marketplace (PlayFab V2)"),
            QStringLiteral("plugins"),
            trE("Browse the Bedrock Marketplace catalog via PlayFab Economy V2 (creators, descriptions, thumbnails, offline cache) with official acquisition links and plain-export import."),
            trE("PlayFab SearchItems · Thumbnails & screenshots · Offline cache · DRM respected"),
            QStringLiteral("marketplace"),
            QStringLiteral("marketplace"),
            QStringLiteral("1.3.0"),
            true,
            false,
            true
        },
        {
            ExtensionId::LeviMc,
            QStringLiteral("levimc"),
            trE("LeviMC Catalogue"),
            QStringLiteral("plugins"),
            trE("Browse native LeviLamina server mods from levimc.org with Windows compatibility metadata, release candidates, and reviewed Lip plans."),
            trE("Native LeviLamina mod catalogue · Release candidates · Offline cache"),
            QStringLiteral("marketplace"),
            QStringLiteral("levimc"),
            QStringLiteral("1.3.0"),
            false,
            false,
            true
        },
        {
            ExtensionId::GitHubReleases,
            QStringLiteral("github"),
            trE("GitHub Releases"),
            QStringLiteral("download"),
            trE("Discover and install Endstone plugins, Endstone Optimizer, and Bedrock releases directly from curated or user-added GitHub repositories."),
            trE("Custom repositories · Checksum inspection · Direct release asset downloads"),
            QStringLiteral("marketplace"),
            QStringLiteral("github"),
            QStringLiteral("1.3.0"),
            false,
            false,
            true
        },
        {
            ExtensionId::BedrinthLip,
            QStringLiteral("bedrinth"),
            trE("Bedrinth / Lip Registry"),
            QStringLiteral("extensions"),
            trE("Optional package mirror for LeviLamina & Lip package manifests, release variants, and dependency resolution plans."),
            trE("Opt-in registry mirror · Dependency graph · Reviewed Lip execution"),
            QStringLiteral("marketplace"),
            QStringLiteral("bedrinth"),
            QStringLiteral("1.3.0"),
            false,
            false,
            false
        }
    };
}

ExtensionDescriptor ExtensionRegistry::descriptor(ExtensionId id)
{
    for (const auto &d : allDescriptors()) {
        if (d.id == id)
            return d;
    }
    return allDescriptors().first();
}

bool ExtensionRegistry::isEnabled(ExtensionId id)
{
    const auto d = descriptor(id);
    const QSettings s;
    if (!d.providerKey.isEmpty()) {
        const QString provKey = QStringLiteral("marketplace/providers/%1/enabled").arg(d.providerKey);
        if (s.contains(provKey))
            return s.value(provKey, d.defaultEnabled).toBool();
    }
    const QString regKey = QStringLiteral("extensions/registry/%1/enabled").arg(d.key);
    if (s.contains(regKey))
        return s.value(regKey, d.defaultEnabled).toBool();

    const QString legacy = legacySettingKey(id);
    if (!legacy.isEmpty() && s.contains(legacy)) {
        const QString val = s.value(legacy).toString();
        if (val == QStringLiteral("disabled") || val == QStringLiteral("removed"))
            return false;
        return d.defaultEnabled || val == QStringLiteral("enabled");
    }
    return d.defaultEnabled;
}

void ExtensionRegistry::setEnabled(ExtensionId id, bool enabled, marketplace::MarketplaceService *service)
{
    const auto d = descriptor(id);
    QSettings s;
    s.setValue(QStringLiteral("extensions/registry/%1/enabled").arg(d.key), enabled);
    if (const QString legacy = legacySettingKey(id); !legacy.isEmpty())
        s.setValue(legacy, enabled ? QStringLiteral("enabled") : QStringLiteral("disabled"));
    if (!d.providerKey.isEmpty()) {
        if (service)
            service->setProviderEnabled(toProviderId(id), enabled);
        else
            s.setValue(QStringLiteral("marketplace/providers/%1/enabled").arg(d.providerKey), enabled);
    }
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-001",
                        enabled ? "An extension was enabled." : "An extension was disabled.");
}

QString ExtensionRegistry::healthLabel(ExtensionHealth health)
{
    switch (health) {
    case ExtensionHealth::Enabled: return trE("Ready");
    case ExtensionHealth::Disabled: return trE("Disabled");
    case ExtensionHealth::AuthRequired: return trE("Authentication Required");
    case ExtensionHealth::Offline: return trE("Offline (Cached)");
    case ExtensionHealth::ExternalPortal: return trE("External Website");
    case ExtensionHealth::Unavailable: return trE("Unavailable");
    case ExtensionHealth::Failed: return trE("Error");
    }
    return trE("Ready");
}

ExtensionRuntimeState ExtensionRegistry::evaluateState(ExtensionId id, marketplace::MarketplaceService *service)
{
    const auto d = descriptor(id);
    ExtensionRuntimeState st;
    st.id = id;
    st.enabled = isEnabled(id);

    if (!st.enabled) {
        st.health = ExtensionHealth::Disabled;
        st.badgeText = healthLabel(st.health);
        st.statusText = trE("Disabled — no background requests or active allocations.");
        return st;
    }

    if (id == ExtensionId::AddonManager) {
        st.health = ExtensionHealth::Enabled;
        st.badgeText = healthLabel(st.health);
        st.statusText = trE("Active local inspector for .mcaddon, .mcpack, .mcworld, ZIP archives and folders.");
        return st;
    }

    const QSettings s;
    const marketplace::ProviderId pid = toProviderId(id);

    if (d.externalPortalOnly) {
        st.health = ExtensionHealth::ExternalPortal;
        st.badgeText = healthLabel(st.health);
        st.statusText = id == ExtensionId::Mcpedl
            ? trE("External portal — search MCPEDL in browser, then import downloaded packs cleanly.")
            : trE("External portal — respects official Marketplace licensing; import plain exports only.");
        return st;
    }

    if (id == ExtensionId::CurseForge && s.value("marketplace/auth/curseforgeKey").toString().trimmed().isEmpty()) {
        st.health = ExtensionHealth::AuthRequired;
        st.badgeText = healthLabel(st.health);
        st.statusText = trE("Personal CurseForge API key required. Open Settings or Marketplace → CurseForge to configure.");
        if (service)
            st.listingCount = service->providerState(pid).totalCount;
        return st;
    }

    if (id == ExtensionId::MinecraftMarketplace) {
        const QString pfEp = s.value("marketplace/auth/playfabEndpoint", QStringLiteral("https://20ca2.playfabapi.com")).toString();
        const QString pfTok = s.value("marketplace/auth/playfabEntityToken").toString().trimmed();
        if (pfTok.isEmpty() && pfEp.contains(QStringLiteral("playfabapi.com"), Qt::CaseInsensitive)) {
            st.health = ExtensionHealth::AuthRequired;
            st.badgeText = healthLabel(st.health);
            st.statusText = trE("PlayFab X-EntityToken (or catalog relay URL) required for live SearchItems. Configure in Marketplace.");
            if (service)
                st.listingCount = service->providerState(pid).totalCount;
            return st;
        }
    }

    if (service) {
        const auto pst = service->providerState(pid);
        st.listingCount = pst.totalCount;
        st.lastRefresh = pst.lastRefresh;
        st.lastError = pst.message;
        st.cacheBytes = service->metadataCache().currentDiskBytes();

        switch (pst.status) {
        case marketplace::ProviderStatus::AuthRequired:
        case marketplace::ProviderStatus::InvalidAuth:
            st.health = ExtensionHealth::AuthRequired;
            st.badgeText = trE("Authentication Required");
            st.statusText = pst.message.isEmpty() ? trE("Valid credentials required.") : pst.message;
            return st;
        case marketplace::ProviderStatus::Offline:
            st.health = ExtensionHealth::Offline;
            st.badgeText = healthLabel(st.health);
            st.statusText = trE("Offline mode active (%1 cached listings available).").arg(pst.totalCount);
            return st;
        case marketplace::ProviderStatus::NetworkUnavailable:
        case marketplace::ProviderStatus::RateLimited:
            st.health = pst.fromCache ? ExtensionHealth::Offline : ExtensionHealth::Unavailable;
            st.badgeText = healthLabel(st.health);
            st.statusText = pst.message.isEmpty() ? trE("Upstream provider temporarily unreachable.") : pst.message;
            return st;
        case marketplace::ProviderStatus::InvalidResponse:
        case marketplace::ProviderStatus::Error:
            st.health = ExtensionHealth::Failed;
            st.badgeText = healthLabel(st.health);
            st.statusText = pst.message.isEmpty() ? trE("Provider returned an error response.") : pst.message;
            return st;
        case marketplace::ProviderStatus::Disabled:
            st.health = ExtensionHealth::Disabled;
            st.badgeText = healthLabel(st.health);
            st.statusText = trE("Provider disabled.");
            return st;
        case marketplace::ProviderStatus::UnsupportedApi:
            st.health = ExtensionHealth::ExternalPortal;
            st.badgeText = healthLabel(st.health);
            st.statusText = pst.message;
            return st;
        case marketplace::ProviderStatus::Ready:
        default:
            break;
        }
    }

    st.health = ExtensionHealth::Enabled;
    st.badgeText = healthLabel(st.health);
    st.statusText = st.listingCount > 0
        ? trE("Operational · %1 catalog entries indexed.").arg(st.listingCount)
        : trE("Enabled · ready for discovery and updates.");
    return st;
}

bool ExtensionRegistry::clearCache(ExtensionId id, marketplace::MarketplaceService *service)
{
    if (!service || id == ExtensionId::AddonManager)
        return false;
    service->clearProviderCache(toProviderId(id));
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-002",
                        "Cleared extension metadata cache.");
    return true;
}

QString ExtensionRegistry::repair(ExtensionId id, marketplace::MarketplaceService *service)
{
    const auto d = descriptor(id);
    if (service && id != ExtensionId::AddonManager) {
        service->clearProviderCache(toProviderId(id));
        service->cancelAll();
    }
    setEnabled(id, d.defaultEnabled, service);
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-003",
                        "Repaired extension state and cleared stale cache.");
    return trE("%1 reset to a healthy state (default %2).").arg(d.title, d.defaultEnabled ? trE("enabled") : trE("opt-in"));
}

QString ExtensionRegistry::diagnosticsReport(ExtensionId id, marketplace::MarketplaceService *service)
{
    const auto d = descriptor(id);
    const auto st = evaluateState(id, service);
    QStringList lines{
        trE("Extension: %1 (v%2)").arg(d.title, d.version),
        trE("Identifier: %1").arg(d.key),
        trE("Health: %1 · Enabled: %2").arg(st.badgeText, st.enabled ? trE("Yes") : trE("No")),
        trE("Capabilities: %1").arg(d.capabilitySummary),
        trE("Status: %1").arg(st.statusText)
    };
    if (st.listingCount > 0)
        lines << trE("Indexed Listings: %1").arg(st.listingCount);
    if (st.cacheBytes > 0)
        lines << trE("Cache Size: %1").arg(formatBytes(quint64(st.cacheBytes)));
    if (st.lastRefresh.isValid())
        lines << trE("Last Refresh (UTC): %1").arg(st.lastRefresh.toUTC().toString(Qt::ISODate));
    if (!st.lastError.isEmpty())
        lines << trE("Last Notice: %1").arg(marketplace::redactCredentials(st.lastError));
    lines << trE("No private tokens or API keys are included in this report.");
    return lines.join('\n');
}

} // namespace extensions
