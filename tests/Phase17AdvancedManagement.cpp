#include "content/BedrockPacks.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ContentTransaction.hpp"
#include "content/WorldDatabase.hpp"
#include "services/CommandSchema.hpp"
#include "services/HookDiagnostics.hpp"
#include "services/LoaderMigration.hpp"
#include "services/UpdateRegistry.hpp"
#include "ui/Language.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QUuid>
#include <cstdio>

namespace {
int failPhase9(const QString &reason)
{
    std::fprintf(stderr, "Phase 17 (AdvancedManagement) FAILED: %s\n", qPrintable(reason));
    return 1;
}

QSet<QString> extractPlaceholders(const QString &s)
{
    QSet<QString> out;
    static const QRegularExpression re(QStringLiteral("%[0-9]+"));
    auto it = re.globalMatch(s);
    while (it.hasNext()) out.insert(it.next().captured(0));
    return out;
}
} // namespace

int runPhase17AdvancedManagement()
{
    QTemporaryDir root;
    if (!root.isValid()) return failPhase9("Could not create temporary directory");

    // 1. Safe Loader Migration: block downgrade + isolate staging + rollback without mutating source
    {
        ServerDefinition endstoneSrv;
        endstoneSrv.id = "migr-src";
        endstoneSrv.name = "Migration Fixture";
        endstoneSrv.directory = root.filePath("endstone-srv");
        endstoneSrv.endstone = "0.11.17";
        endstoneSrv.minecraft = "1.26.70.3";
        QDir().mkpath(QDir(endstoneSrv.directory).filePath("worlds/Main"));
        content::saveBytes(QDir(endstoneSrv.directory).filePath("server.properties"), "server-name=MigrTest\nserver-port=19132\n");
        content::saveBytes(QDir(endstoneSrv.directory).filePath("worlds/Main/level.dat"), "world-bytes");

        // Endstone 1.26.70.3 -> LeviLamina 1.26.60.6 must be flagged as downgradeBlocked
        const auto toLeviPlan = planLoaderMigration(endstoneSrv, MigrationTarget::LeviLamina);
        if (!toLeviPlan.downgradeBlocked || toLeviPlan.eligible)
            return failPhase9("BDS 1.26.70.3 -> 1.26.60.6 downgrade was not blocked");

        // Endstone -> Vanilla BDS stages cleanly into isolated directory with receipt & rollback
        const auto toVanillaPlan = planLoaderMigration(endstoneSrv, MigrationTarget::VanillaBds);
        if (toVanillaPlan.downgradeBlocked || !toVanillaPlan.eligible)
            return failPhase9("Endstone -> Vanilla BDS migration plan rejected unexpectedly");

        const QString stageDir = root.filePath("staged-vanilla");
        const auto stage = stageLoaderMigration(endstoneSrv, toVanillaPlan, stageDir);
        if (!stage.ok || !QFile::exists(stage.receiptPath)
            || !QFile::exists(QDir(stageDir).filePath("worlds/Main/level.dat"))) {
            return failPhase9("stageLoaderMigration did not produce staged files + receipt: " + stage.error);
        }
        // Attempting to stage inside source directory must be blocked
        if (stageLoaderMigration(endstoneSrv, toVanillaPlan, QDir(endstoneSrv.directory).filePath("sub")).ok)
            return failPhase9("Staging inside live server directory was not rejected");

        if (!rollbackLoaderMigration(stageDir).isEmpty() || QDir(stageDir).exists())
            return failPhase9("rollbackLoaderMigration did not clean up staged copy");
        if (!QFile::exists(QDir(endstoneSrv.directory).filePath("worlds/Main/level.dat")))
            return failPhase9("Source world file missing after staged rollback");
    }

    // 2. LeviLamina Live Database Backup Guard
    {
        ServerDefinition levi;
        levi.leviLamina = "26.60.14";
        levi.minecraft = "1.26.60.6";
        const auto leviGuard = content::liveBackupEligibility(levi);
        if (leviGuard.supported || leviGuard.safeAlternative.isEmpty())
            return failPhase9("LeviLamina live database backup was falsely marked supported");

        ServerDefinition endstone;
        endstone.endstone = "0.11.17";
        endstone.minecraft = "1.26.70.3";
        if (!content::liveBackupEligibility(endstone).supported)
            return failPhase9("Endstone live database backup was unexpectedly disabled");
    }

    // 3. Unified UpdateRegistry covering all 9 categories
    {
        ServerDefinition srv;
        srv.name = "Update Fixture";
        srv.directory = root.filePath("upd-srv");
        srv.endstone = "0.11.16";
        srv.minecraft = "1.26.65.1";
        QDir().mkpath(srv.directory);
        QList<LipInstalledPackage> mockLip{{QStringLiteral("github.com/LiteLDev/LeviOptimize"), QStringLiteral("0.18.0"), false, true}};
        const auto entries = inspectServerUpdates(srv, mockLip, QStringLiteral("99.0.0"));
        QSet<int> cats;
        for (const auto &e : entries) cats.insert(static_cast<int>(e.category));
        if (!cats.contains(static_cast<int>(UpdateCategory::EndstoneManager))
            || !cats.contains(static_cast<int>(UpdateCategory::EndstoneRuntime))
            || !cats.contains(static_cast<int>(UpdateCategory::BedrockServer))
            || !cats.contains(static_cast<int>(UpdateCategory::CompanionPackage))
            || !cats.contains(static_cast<int>(UpdateCategory::EndstoneOptimizer))
            || !cats.contains(static_cast<int>(UpdateCategory::LipMod))) {
            return failPhase9("UpdateRegistry missing expected update categories");
        }
    }

    // 4. Advanced Console CommandSchema
    {
        ServerDefinition srv;
        srv.endstone = "0.11.17";
        const QJsonArray compCmds{
            QJsonObject{{"name", "myplugin"}, {"description", "Custom plugin cmd"}, {"aliases", QJsonArray{"mp"}}}
        };
        const auto playerSugg = suggestConsoleCommands(srv, "kick ", {"Alex", "Steve Two"}, compCmds, {"list"});
        bool hasPlayer = false;
        for (const auto &s : playerSugg) {
            if (s.command == R"(kick "Alex")") hasPlayer = true;
        }
        if (!hasPlayer) return failPhase9("CommandSchema missed live player suggestion for kick");

        const auto customSugg = suggestConsoleCommands(srv, "myplug", {}, compCmds);
        if (customSugg.isEmpty() || customSugg.first().command != "myplugin")
            return failPhase9("CommandSchema missed companion plugin command");
    }

    // 5. HookDiagnostics conflict detection & honest visibility limit
    {
        ServerDefinition srv;
        srv.name = "Hook Fixture";
        content::PluginInfo a, b;
        a.name = "endstone-same-plugin";
        a.path = "plugins/same_a.whl";
        a.compatibility = QStringLiteral("Blocked (LeviLamina Native Binary)");
        b.name = "same.plugin";
        b.path = "plugins/same_b.whl";
        QList<LipInstalledPackage> lips{
            {QStringLiteral("github.com/LiteLDev/LeviOptimize"), QStringLiteral("0.18.0"), false, true},
            {QStringLiteral("github.com/LiteLDev/LeviAntiCheat"), QStringLiteral("0.18.0"), false, true},
        };
        const auto report = diagnoseHookConflicts(srv, {a, b}, lips);
        if (report.hookTableLiveVisibility || report.criticalCount < 2 || report.warningCount < 1)
            return failPhase9("HookDiagnostics failed conflict/visibility checks");
    }

    // 6. ContentProvenance modified-vanilla-UUID & exact runtime baseline matching
    {
        ServerDefinition srv;
        srv.id = "prov-hardening";
        srv.directory = root.filePath("prov-srv");
        srv.minecraft = "1.26.70.3";
        const QString vanillaUuid = "fe9f8597-5454-481a-8730-8d070a8e2e58";
        const QString bpDir = QDir(srv.directory).filePath("behavior_packs/vanilla_modified");
        QDir().mkpath(bpDir);
        content::saveBytes(QDir(bpDir).filePath("manifest.json"),
            R"({"format_version":2,"header":{"name":"vanilla_modified","description":"Edited","uuid":"fe9f8597-5454-481a-8730-8d070a8e2e58","version":[1,26,70],"min_engine_version":[1,26,70]},"modules":[{"type":"data","uuid":"11111111-1111-4111-8111-111111111111","version":[1,26,70]}]})");

        content::BaselineInventory bl;
        bl.bedrockVersion = "1.26.70.3";
        bl.builtinKeys.insert(QStringLiteral("%1|behavior").arg(vanillaUuid));
        bl.manifestHashes.insert(QStringLiteral("%1|behavior").arg(vanillaUuid), "0000deadbeef"); // Does NOT match edited manifest

        const auto packs = content::installedPacks(srv);
        const auto classified = content::classifyPacks(srv, packs, {}, {}, &bl);
        if (classified.size() != 1 || classified.first().origin == content::ContentOrigin::VerifiedBuiltinBds)
            return failPhase9("Modified vanilla pack sharing official UUID was falsely hidden as VerifiedBuiltinBds");

        // Exact stale baseline version mismatch must NOT match built-in inventory
        content::BaselineInventory staleBl = bl;
        staleBl.bedrockVersion = "1.20.0.0";
        staleBl.manifestHashes.clear();
        if (content::hasVerifiedBuiltinInventory(srv.minecraft, &staleBl))
            return failPhase9("Stale BaselineInventory for wrong BDS version was accepted as exact baseline");
    }

    // 7. 12-Language localization coverage & placeholder parity
    {
        const auto langs = interfaceLanguages();
        if (langs.size() != 12) return failPhase9("Expected 12 supported languages");
        QFile f(QStringLiteral(":/translations/interface.json"));
        if (!f.open(QIODevice::ReadOnly)) return failPhase9("Missing :/translations/interface.json");
        const auto rootObj = QJsonDocument::fromJson(f.readAll()).object();
        const QStringList requiredKeys{
            "Dashboard", "Servers", "Console", "Players", "Performance",
            "Content", "Configuration", "Worlds & Backups", "Settings & Tools",
            "Create Server", "Quick Setup", "Advanced Setup", "Update Center",
            "Kick", "Ban", "Rollback", "Overview", "Live Metrics", "Multicore", "Benchmarks"
        };
        for (const auto &lang : langs) {
            if (lang.code == "en") continue;
            const auto obj = rootObj.value(lang.code).toObject();
            if (obj.isEmpty()) return failPhase9("Missing translation catalog for " + lang.code);
            for (const auto &rk : requiredKeys) {
                if (obj.value(rk).toString().trimmed().isEmpty())
                    return failPhase9(QStringLiteral("Translation key '%1' missing in %2").arg(rk, lang.code));
            }
            for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                const auto srcPh = extractPlaceholders(it.key());
                const auto trPh = extractPlaceholders(it.value().toString());
                if (srcPh != trPh) {
                    return failPhase9(QStringLiteral("Placeholder mismatch in %1 for '%2'").arg(lang.code, it.key()));
                }
            }
        }
    }

    std::fprintf(stderr, "Phase 17 AdvancedManagement PASSED (migration, live DB guard, updates, command schema, hooks, provenance & 12-lang parity).\n");
    return 0;
}
