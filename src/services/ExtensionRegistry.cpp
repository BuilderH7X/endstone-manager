#include "services/ExtensionRegistry.hpp"
#include "services/Diagnostics.hpp"

#include <QCoreApplication>
#include <QSettings>

namespace extensions {
namespace {
QString trE(const char *text)
{
    return QCoreApplication::translate("ExtensionRegistry", text);
}

QString legacySettingKey(ExtensionId id)
{
    if (id == ExtensionId::AddonManager)
        return QStringLiteral("extensions/importCenter");
    return {};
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
            QStringLiteral("1.3.0"),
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

bool ExtensionRegistry::isEnabled(ExtensionId id)
{
    const auto d = descriptor(id);
    const QSettings s;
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

void ExtensionRegistry::setEnabled(ExtensionId id, bool enabled)
{
    const auto d = descriptor(id);
    QSettings s;
    s.setValue(QStringLiteral("extensions/registry/%1/enabled").arg(d.key), enabled);
    if (const QString legacy = legacySettingKey(id); !legacy.isEmpty())
        s.setValue(legacy, enabled ? QStringLiteral("enabled") : QStringLiteral("disabled"));
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-001",
                        enabled ? "An extension was enabled." : "An extension was disabled.");
}

QString ExtensionRegistry::healthLabel(ExtensionHealth health)
{
    switch (health) {
    case ExtensionHealth::Enabled: return trE("Ready");
    case ExtensionHealth::Disabled: return trE("Disabled");
    case ExtensionHealth::Failed: return trE("Error");
    }
    return trE("Ready");
}

ExtensionRuntimeState ExtensionRegistry::evaluateState(ExtensionId id)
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

    st.health = ExtensionHealth::Enabled;
    st.badgeText = healthLabel(st.health);
    st.statusText = trE("Active local inspector for .mcaddon, .mcpack, .mcworld, ZIP archives and folders.");
    return st;
}

bool ExtensionRegistry::clearCache(ExtensionId)
{
    return false;
}

QString ExtensionRegistry::repair(ExtensionId id)
{
    const auto d = descriptor(id);
    setEnabled(id, d.defaultEnabled);
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-REG-003",
                        "Repaired extension state.");
    return trE("%1 reset to a healthy state (default %2).").arg(d.title, d.defaultEnabled ? trE("enabled") : trE("opt-in"));
}

QString ExtensionRegistry::diagnosticsReport(ExtensionId id)
{
    const auto d = descriptor(id);
    const auto st = evaluateState(id);
    QStringList lines{
        trE("Extension: %1 (v%2)").arg(d.title, d.version),
        trE("Identifier: %1").arg(d.key),
        trE("Health: %1 · Enabled: %2").arg(st.badgeText, st.enabled ? trE("Yes") : trE("No")),
        trE("Capabilities: %1").arg(d.capabilitySummary),
        trE("Status: %1").arg(st.statusText),
        trE("No private tokens or API keys are included in this report.")
    };
    return lines.join('\n');
}

} // namespace extensions
