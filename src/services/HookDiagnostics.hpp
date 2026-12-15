#pragma once

#include "content/Plugins.hpp"
#include "server/ServerDefinition.hpp"
#include "services/LipManager.hpp"

#include <QList>
#include <QString>
#include <QStringList>

struct HookDiagnosticFinding {
    QString severity; // "critical" | "warning" | "info"
    QString category;
    QString subject;
    QString detail;
};

struct HookConflictReport {
    bool hookTableLiveVisibility = false;
    QString visibilityLimitation;
    QList<HookDiagnosticFinding> findings;
    int criticalCount = 0;
    int warningCount = 0;
};

HookConflictReport diagnoseHookConflicts(
    const ServerDefinition &server,
    const QList<content::PluginInfo> &plugins,
    const QList<LipInstalledPackage> &lipPackages = {});
