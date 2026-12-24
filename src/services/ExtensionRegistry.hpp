#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace extensions {

enum class ExtensionId {
    Mcpedl,
    CurseForge,
    AddonManager
};

enum class ExtensionHealth {
    Enabled,
    Disabled,
    AuthRequired,
    NotInstalled,
    Failed
};

struct ExtensionDescriptor {
    ExtensionId id = ExtensionId::AddonManager;
    QString key;
    QString title;
    QString author;
    QString iconName;
    QString accentHex;
    QString summary;
    QString capabilitySummary;
    QStringList tags;
    QString targetSection; // "mcpedl", "curseforge", "import"
    QString version;
    bool defaultEnabled = true;
};

struct ExtensionRuntimeState {
    ExtensionId id = ExtensionId::AddonManager;
    bool installed = true;
    bool enabled = true;
    ExtensionHealth health = ExtensionHealth::Enabled;
    QString badgeText;
    QString statusText;
    QString lastError;
    QDateTime lastRefresh;
};

class ExtensionRegistry final {
public:
    static QList<ExtensionDescriptor> allDescriptors();
    static ExtensionDescriptor descriptor(ExtensionId id);

    static bool isInstalled(ExtensionId id);
    static void setInstalled(ExtensionId id, bool installed);
    static bool isEnabled(ExtensionId id);
    static void setEnabled(ExtensionId id, bool enabled);

    static ExtensionRuntimeState evaluateState(ExtensionId id);
    static bool clearCache(ExtensionId id);
    static QString repair(ExtensionId id);
    static QString diagnosticsReport(ExtensionId id);
    static QString healthLabel(ExtensionHealth health);
};

} // namespace extensions
