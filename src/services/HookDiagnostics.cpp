#include "services/HookDiagnostics.hpp"
#include "services/CompatibilityBridge.hpp"
#include "services/OptimizerIntegration.hpp"

#include <QCoreApplication>
#include <QHash>

namespace {
QString trH(const char *msg)
{
    return QCoreApplication::translate("DiagnosticsCenter", msg);
}
} // namespace

HookConflictReport diagnoseHookConflicts(
    const ServerDefinition &server,
    const QList<content::PluginInfo> &plugins,
    const QList<LipInstalledPackage> &lipPackages)
{
    HookConflictReport report;
    report.hookTableLiveVisibility = false;
    report.visibilityLimitation = trH(
        "Third-party engine hook-table introspection is not exposed by upstream loaders; findings below reflect verified static binary imports, Lip packages, and declared dependencies.");

    QHash<QString, QStringList> identityPaths;
    bool hasLeviOptimize = false;
    bool hasLeviAntiCheat = false;
    bool hasForeignNativeBinary = false;

    for (const auto &p : plugins) {
        const QString id = content::pluginIdentity(p.name);
        identityPaths[id].append(p.path);
        if (!p.error.isEmpty()) {
            report.findings.append({QStringLiteral("critical"), QStringLiteral("Binary / Initialization"),
                                    p.name, p.error});
            ++report.criticalCount;
        }
        if (p.compatibility.contains("Blocked", Qt::CaseInsensitive)) {
            hasForeignNativeBinary = true;
            report.findings.append({QStringLiteral("critical"), QStringLiteral("Native ABI Boundary"),
                                    p.name, trH("Foreign native loader binary blocked on Endstone due to unverified hook and allocator isolation.")});
            ++report.criticalCount;
        }
        for (const auto &w : p.warnings) {
            report.findings.append({QStringLiteral("warning"), QStringLiteral("Dependency / Import"),
                                    p.name, w});
            ++report.warningCount;
        }
        if (p.name.compare("LeviOptimize", Qt::CaseInsensitive) == 0) hasLeviOptimize = true;
        if (p.name.compare("LeviAntiCheat", Qt::CaseInsensitive) == 0) hasLeviAntiCheat = true;
    }

    for (const auto &lip : lipPackages) {
        if (lip.spec.contains("LeviOptimize", Qt::CaseInsensitive)) hasLeviOptimize = true;
        if (lip.spec.contains("LeviAntiCheat", Qt::CaseInsensitive)) hasLeviAntiCheat = true;
    }

    for (auto it = identityPaths.cbegin(); it != identityPaths.cend(); ++it) {
        if (it.value().size() > 1) {
            report.findings.append({QStringLiteral("critical"), QStringLiteral("Duplicate Target"),
                                    it.key(), trH("Multiple packages share normalized identity '%1' (%2 entries).")
                                        .arg(it.key()).arg(it.value().size())});
            ++report.criticalCount;
        }
    }

    if (hasLeviOptimize && hasLeviAntiCheat) {
        report.findings.append({QStringLiteral("warning"), QStringLiteral("Native Hook Overlap"),
                                QStringLiteral("LeviOptimize + LeviAntiCheat"),
                                trH("Both mods hook Bedrock tick/movement/entity subsystems on LeviLamina; verify initialization order and load behavior in a disposable session.")});
        ++report.warningCount;
    }

    if (optimizerBinaryPresent(server) && hasForeignNativeBinary) {
        report.findings.append({QStringLiteral("warning"), QStringLiteral("Optimizer Coexistence"),
                                QStringLiteral("Endstone Optimizer"),
                                trH("Foreign native binaries present alongside Endstone Optimizer should remain disabled unless source-adapted for Endstone.")});
        ++report.warningCount;
    }

    if (report.findings.isEmpty()) {
        report.findings.append({QStringLiteral("info"), QStringLiteral("Static Audit"),
                                server.name.isEmpty() ? QStringLiteral("Server") : server.name,
                                trH("No static dependency or known hook-overlap conflicts detected.")});
    }
    return report;
}
