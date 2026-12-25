#include "services/ExtensionRegistry.hpp"

#include "content/providers/CurseForgeProvider.hpp"
#include "content/providers/ProviderShared.hpp"
#include "services/Diagnostics.hpp"

#include <QCoreApplication>
#include <QSettings>

namespace extensions {
namespace {

QString trE(const char *text)
{
    return QCoreApplication::translate("ExtensionRegistry", text);
}

QString enabledSettingKey(const ExtensionDescriptor &d)
{
    if (d.id == ExtensionId::AddonManager)
        return QStringLiteral("extensions/registry/%1/enabled").arg(d.key);
    return QStringLiteral("contentProviders/%1/enabled").arg(d.key);
}

QString installedSettingKey(const ExtensionDescriptor &d)
{
    if (d.id == ExtensionId::AddonManager)
        return QStringLiteral("extensions/importCenter");
    return QStringLiteral("contentProviders/%1/installed").arg(d.key);
}

} // namespace

QList<ExtensionDescriptor> ExtensionRegistry::allDescriptors()
{
    return {
        {
            ExtensionId::Mcpedl,
            QStringLiteral("mcpedl"),
            trE("MCPEDL Add-Ons Portal"),
            QStringLiteral("Endstone Manager"),
            QStringLiteral("catalogue"),
            QStringLiteral("#10B981"),
            trE("Discover, search, preview ratings and multi-file releases, and safely install community-created Minecraft Bedrock add-ons, texture packs, maps, and scripts directly from api.mcpedl.com."),
            trE("Live api.mcpedl.com · No API key required · Multi-file picker · Static scan"),
            {trE("Community"), trE("Add-Ons"), trE("Live Sync"), trE("No Key Required")},
            QStringLiteral("mcpedl"),
            QStringLiteral("1.5.0"),
            true
        },
        {
            ExtensionId::CurseForge,
            QStringLiteral("curseforge"),
            trE("CurseForge Bedrock"),
            QStringLiteral("Endstone Manager"),
            QStringLiteral("plugins"),
            QStringLiteral("#F97316"),
            trE("Explore Bedrock add-ons, texture packs, worlds, and scripts via CurseForge API v1 — built-in caching gateway enabled with no API key required (optional personal key override supported)."),
            trE("CurseForge API v1 · Built-in gateway · Optional BYO key · Static scan"),
            {trE("Bedrock"), trE("Textures"), trE("Worlds"), trE("No Key Required")},
            QStringLiteral("curseforge"),
            QStringLiteral("1.7.1"),
            true
        },
        {
            ExtensionId::AddonManager,
            QStringLiteral("addon-manager"),
            trE("Add-on Manager & Import Center"),
            QStringLiteral("Endstone Manager"),
            QStringLiteral("addons"),
            QStringLiteral("#8B5CF6"),
            trE("Import local .mcaddon, .mcpack, .mcworld, ZIP archives, and unpacked folders with manifest inspection, BP+RP grouping, world activation, and safe rollback."),
            trE("Offline local archives · Folder import · World pack activation · Rollback"),
            {trE("Offline"), trE("Local Import"), trE("Rollback")},
            QStringLiteral("import"),
            QStringLiteral("1.5.0"),
            true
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

bool ExtensionRegistry::isInstalled(ExtensionId id)
{
    const auto d = descriptor(id);
    const QSettings s;
    const QString key = installedSettingKey(d);
    if (d.id == ExtensionId::AddonManager) {
        if (s.contains(key))
            return s.value(key).toString() != QStringLiteral("removed");
        return true;
    }
    return s.value(key, true).toBool();
}

void ExtensionRegistry::setInstalled(ExtensionId id, bool installed)
{
    const auto d = descriptor(id);
    QSettings s;
    if (d.id == ExtensionId::AddonManager) {
        s.setValue(installedSettingKey(d), installed ? QStringLiteral("enabled") : QStringLiteral("removed"));
        s.setValue(enabledSettingKey(d), installed);
    } else {
        s.setValue(installedSettingKey(d), installed);
        s.setValue(enabledSettingKey(d), installed);
    }
    if (!installed)
        clearCache(id);
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-002",
                        installed ? "An extension was installed." : "An extension was removed.");
}

bool ExtensionRegistry::isEnabled(ExtensionId id)
{
    if (!isInstalled(id))
        return false;
    const auto d = descriptor(id);
    const QSettings s;
    const QString regKey = enabledSettingKey(d);
    if (s.contains(regKey))
        return s.value(regKey, d.defaultEnabled).toBool();

    if (d.id == ExtensionId::AddonManager) {
        const QString legacy = QStringLiteral("extensions/importCenter");
        if (s.contains(legacy)) {
            const QString val = s.value(legacy).toString();
            if (val == QStringLiteral("disabled") || val == QStringLiteral("installed") || val == QStringLiteral("removed"))
                return false;
            return val == QStringLiteral("enabled");
        }
    }
    return d.defaultEnabled;
}

void ExtensionRegistry::setEnabled(ExtensionId id, bool enabled)
{
    const auto d = descriptor(id);
    QSettings s;
    if (d.id == ExtensionId::AddonManager) {
        s.setValue(enabledSettingKey(d), enabled);
        s.setValue(installedSettingKey(d), enabled ? QStringLiteral("enabled") : QStringLiteral("installed"));
    } else {
        if (enabled)
            s.setValue(installedSettingKey(d), true);
        s.setValue(enabledSettingKey(d), enabled);
    }
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-001",
                        enabled ? "An extension was enabled." : "An extension was disabled.");
}

QString ExtensionRegistry::healthLabel(ExtensionHealth health)
{
    switch (health) {
    case ExtensionHealth::Enabled: return trE("Active Tab");
    case ExtensionHealth::Disabled: return trE("Disabled");
    case ExtensionHealth::AuthRequired: return trE("API Key Needed");
    case ExtensionHealth::NotInstalled: return trE("Available");
    case ExtensionHealth::Failed: return trE("Error");
    }
    return trE("Active Tab");
}

ExtensionRuntimeState ExtensionRegistry::evaluateState(ExtensionId id)
{
    ExtensionRuntimeState st;
    st.id = id;
    st.installed = isInstalled(id);
    st.enabled = isEnabled(id);

    if (!st.installed) {
        st.health = ExtensionHealth::NotInstalled;
        st.badgeText = healthLabel(st.health);
        st.statusText = trE("Not installed · tab hidden and zero background requests.");
        return st;
    }
    if (!st.enabled) {
        st.health = ExtensionHealth::Disabled;
        st.badgeText = healthLabel(st.health);
        st.statusText = trE("Disabled · tab hidden and no background requests.");
        return st;
    }

    if (id == ExtensionId::CurseForge) {
        if (!content::provider::CurseForgeProvider::isReady()) {
            st.health = ExtensionHealth::AuthRequired;
            st.badgeText = healthLabel(st.health);
            st.statusText = trE("Gateway disabled · configure a personal CurseForge API key to fetch live packs.");
            return st;
        }
        st.health = ExtensionHealth::Enabled;
        st.badgeText = healthLabel(st.health);
        st.statusText = content::provider::CurseForgeProvider::usingBuiltInGateway()
            ? trE("Active · built-in caching CurseForge Bedrock gateway (no API key required).")
            : trE("Connected · personal API key configured (never exported in diagnostics).");
        return st;
    }
    if (id == ExtensionId::Mcpedl) {
        st.health = ExtensionHealth::Enabled;
        st.badgeText = healthLabel(st.health);
        st.statusText = trE("Active · live community browsing via https://api.mcpedl.com.");
        return st;
    }

    st.health = ExtensionHealth::Enabled;
    st.badgeText = healthLabel(st.health);
    st.statusText = trE("Active local inspector for .mcaddon, .mcpack, .mcworld, ZIP archives and folders.");
    return st;
}

bool ExtensionRegistry::clearCache(ExtensionId id)
{
    if (id == ExtensionId::Mcpedl) {
        content::provider::ProviderMetadataCache::clear(QStringLiteral("mcpedl"));
        return true;
    }
    if (id == ExtensionId::CurseForge) {
        content::provider::ProviderMetadataCache::clear(QStringLiteral("curseforge"));
        return true;
    }
    return false;
}

QString ExtensionRegistry::repair(ExtensionId id)
{
    const auto d = descriptor(id);
    clearCache(id);
    setInstalled(id, true);
    setEnabled(id, d.defaultEnabled);
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-003",
                        "Repaired extension state.");
    return trE("%1 cache cleared and reset to a healthy state (default %2).")
        .arg(d.title, d.defaultEnabled ? trE("enabled") : trE("opt-in"));
}

QString ExtensionRegistry::diagnosticsReport(ExtensionId id)
{
    const auto d = descriptor(id);
    const auto st = evaluateState(id);
    QStringList lines{
        trE("Extension: %1 (v%2)").arg(d.title, d.version),
        trE("Identifier: %1").arg(d.key),
        trE("Installed: %1 · Enabled: %2 · Health: %3")
            .arg(st.installed ? trE("Yes") : trE("No"),
                 st.enabled ? trE("Yes") : trE("No"),
                 st.badgeText),
        trE("Capabilities: %1").arg(d.capabilitySummary),
        trE("Status: %1").arg(st.statusText),
        trE("License: Apache-2.0 (Endstone Manager original implementation)")
    };
    if (id == ExtensionId::CurseForge) {
        lines.append(trE("CurseForge API key configured: %1 (value redacted; never exported)")
            .arg(content::provider::CurseForgeProvider::hasApiKey() ? trE("Yes") : trE("No")));
    }
    lines.append(trE("No private tokens, API keys, or DRM decryption logic are included."));
    return lines.join('\n');
}

} // namespace extensions
