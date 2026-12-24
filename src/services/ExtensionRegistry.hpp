#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

namespace extensions {

enum class ExtensionId {
    AddonManager
};

enum class ExtensionHealth {
    Enabled,
    Disabled,
    Failed
};

struct ExtensionDescriptor {
    ExtensionId id = ExtensionId::AddonManager;
    QString key;
    QString title;
    QString iconName;
    QString summary;
    QString capabilitySummary;
    QString targetSection; // "import"
    QString version;
    bool defaultEnabled = true;
};

struct ExtensionRuntimeState {
    ExtensionId id = ExtensionId::AddonManager;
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

    static bool isEnabled(ExtensionId id);
    static void setEnabled(ExtensionId id, bool enabled);

    static ExtensionRuntimeState evaluateState(ExtensionId id);
    static bool clearCache(ExtensionId id);
    static QString repair(ExtensionId id);
    static QString diagnosticsReport(ExtensionId id);
    static QString healthLabel(ExtensionHealth health);
};

} // namespace extensions
