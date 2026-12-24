#include "content/BedrockPacks.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ContentTransaction.hpp"
#include "content/ImportReview.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"
#include "content/Worlds.hpp"
#include "marketplace/MarketplaceCache.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "marketplace/MarketplaceProviders.hpp"
#include "marketplace/MarketplaceSecurity.hpp"
#include "monitoring/ResourceSample.hpp"
#include "server/ServerManager.hpp"
#include "services/ExtensionRegistry.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/pages/ContentWorkspace.hpp"
#include "ui/pages/ImportPage.hpp"
#include "ui/pages/MarketplacePage.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <cstdio>
#include <miniz.h>

#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif

namespace {
int failStage2(const QString &reason)
{
    std::fprintf(stderr, "Stage 2 Content Repair test FAILED: %s\n", qPrintable(reason));
    return 1;
}

bool waitUntilS2(const std::function<bool()> &pred, int timeoutMs = 8000)
{
    const QDeadlineTimer deadline(timeoutMs);
    while (!pred() && !deadline.hasExpired()) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        if (!pred()) {
            QEventLoop loop;
            QTimer::singleShot(15, &loop, &QEventLoop::quit);
            loop.exec();
        }
    }
    return pred();
}

quint64 currentProcessRssMiB()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc)))
        return pmc.WorkingSetSize / (1024ULL * 1024ULL);
#elif defined(Q_OS_LINUX)
    QFile f(QStringLiteral("/proc/self/status"));
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray data = f.readAll();
        for (const auto &line : data.split('\n')) {
            if (line.startsWith("VmRSS:")) {
                const QList<QByteArray> parts = line.simplified().split(' ');
                if (parts.size() >= 2)
                    return parts.at(1).toULongLong() / 1024ULL;
            }
        }
    }
#endif
    return 0;
}

bool zipEntries(const QString &path, const QList<QPair<QByteArray, QByteArray>> &entries)
{
    mz_zip_archive archive{};
    if (!mz_zip_writer_init_heap(&archive, 0, 0))
        return false;
    bool ok = true;
    for (const auto &[name, data] : entries) {
        if (!mz_zip_writer_add_mem(&archive, name.constData(), data.constData(), size_t(data.size()), MZ_BEST_SPEED))
            ok = false;
    }
    void *buf = nullptr;
    size_t sz = 0;
    if (ok) ok = mz_zip_writer_finalize_heap_archive(&archive, &buf, &sz);
    const bool saved = ok && content::saveBytes(path, QByteArray::fromRawData(static_cast<char *>(buf), qsizetype(sz)));
    if (buf) mz_free(buf);
    mz_zip_writer_end(&archive);
    return saved;
}

QByteArray packManifestBytes(const QString &name, const QString &uuid, const QString &type,
                              const QJsonValue &minEngine = QJsonArray{1, 20, 0},
                              const QJsonValue &version = QJsonArray{1, 0, 0},
                              int formatVersion = 2,
                              const QJsonArray &deps = {},
                              const QString &moduleName = {})
{
    QJsonObject header{
        {"name", name},
        {"description", QStringLiteral("Stage 2 test fixture")},
        {"uuid", uuid},
        {"version", version}
    };
    if (!minEngine.isNull() && !minEngine.isUndefined())
        header.insert("min_engine_version", minEngine);
    QJsonObject mod{
        {"type", type},
        {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"version", QJsonArray{1, 0, 0}}
    };
    if (!moduleName.isEmpty()) {
        mod.insert("language", QStringLiteral("javascript"));
        mod.insert("entry", QStringLiteral("scripts/main.js"));
    }
    QJsonObject root{
        {"format_version", formatVersion},
        {"header", header},
        {"modules", QJsonArray{mod}}
    };
    if (!deps.isEmpty())
        root.insert("dependencies", deps);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
} // namespace

int runPhase19Stage2ContentRepair(const QString &screenshotDir)
{
    using namespace marketplace;
    QTemporaryDir temp;
    if (!temp.isValid())
        return failStage2("Could not create temporary directory");

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    {
        QSettings s;
        s.setValue("onboarding/seen", true);
        s.setValue("appearance/animations", false);
        s.setValue("appearance/theme", QStringLiteral("dark"));
    }

    const QString serverDir = temp.filePath("srv-stage2");
    QDir().mkpath(serverDir);
    QDir().mkpath(QDir(serverDir).filePath("behavior_packs"));
    QDir().mkpath(QDir(serverDir).filePath("resource_packs"));
    QDir().mkpath(QDir(serverDir).filePath("plugins"));
    const QString worldDir = QDir(serverDir).filePath("worlds/FixtureWorld/db");
    QDir().mkpath(worldDir);
    const QByteArray validLevelDat("\x0a\x00\x00\x00\x04\x00\x00\x00TEST", 12);
    content::saveBytes(QDir(serverDir).filePath("worlds/FixtureWorld/level.dat"), validLevelDat);
    content::saveBytes(QDir(worldDir).filePath("CURRENT"), "MANIFEST-000001\n");
    const QString altWorldDir = QDir(serverDir).filePath("worlds/SecondaryWorld/db");
    QDir().mkpath(altWorldDir);
    content::saveBytes(QDir(serverDir).filePath("worlds/SecondaryWorld/level.dat"), validLevelDat);
    content::saveBytes(QDir(altWorldDir).filePath("CURRENT"), "MANIFEST-000002\n");
    content::saveBytes(QDir(serverDir).filePath("server.properties"),
                       "server-name=Stage 2 Fixture\nlevel-name=FixtureWorld\n");

    ServerDefinition endstoneSrv;
    endstoneSrv.name = "Stage 2 Endstone";
    endstoneSrv.directory = serverDir;
    endstoneSrv.executable = QCoreApplication::applicationFilePath();
    endstoneSrv.workingDirectory = serverDir;
    endstoneSrv.minecraft = "1.26.70.3";
    endstoneSrv.endstone = "0.11.17";

    ServerDefinition leviSrv = endstoneSrv;
    leviSrv.name = "Stage 2 LeviLamina";
    leviSrv.endstone.clear();
    leviSrv.leviLamina = "26.60.14";
    leviSrv.minecraft = "1.26.60.6";

    // --- PART 1: 20 Representative Compatibility, Add-on & Workflow Scenarios ---

    // 1. Older compatible behavior pack (1.20.0) on BDS 1.26.70.3
    {
        if (content::engineVersion("Bedrock >= v1.20.x").isNull())
            return failStage2("Case 1: engineVersion failed to normalize 'Bedrock >= v1.20.x'");
        if (!content::engineVersion("Java 26.4").isNull())
            return failStage2("Case 1: engineVersion unexpectedly accepted Java Edition string");

        const QString oldPack = temp.filePath("old-bp.mcpack");
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!zipEntries(oldPack, {{"manifest.json", packManifestBytes("Older BP", uuid, "data", QJsonArray{1, 20, 0})}}))
            return failStage2("Case 1: could not write old-bp.mcpack");
        const auto imp = content::inspectPacks(oldPack, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Case 1: older 1.20.0 behavior pack rejected on 1.26.70.3");
        if (content::packStatus(imp.packs.first()) != QStringLiteral("Checks Passed"))
            return failStage2("Case 1: status mismatch: " + content::packStatus(imp.packs.first()));
    }

    // 2. Recent behavior pack (1.26.70)
    {
        MarketplaceListing recent;
        recent.id = "cf-recent-bp";
        recent.provider = ProviderId::CurseForge;
        recent.title = "Modern Survival Add-on";
        recent.kind = ContentKind::Addon;
        recent.loaderRequirement = "bedrock";
        recent.minBedrockVersion = "1.20.0";
        recent.supportedBedrockVersions = {"1.26.70"};
        const auto res = evaluateCompatibility(recent, nullptr, &endstoneSrv);
        if (res.status != CompatibilityStatus::Compatible || !res.installable)
            return failStage2("Case 2: recent Bedrock add-on was not marked Compatible");
    }

    // 3. Legacy format_version: 1 + string prerelease version + RP omitting min_engine_version
    {
        const QString rpZip = temp.filePath("legacy-rp.mcpack");
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!zipEntries(rpZip, {{"manifest.json",
                packManifestBytes("Legacy RP", uuid, "resources", QJsonValue(), QStringLiteral("1.2.3-beta"), 1)}}))
            return failStage2("Case 3: could not write legacy-rp.mcpack");
        const auto imp = content::inspectPacks(rpZip, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Case 3: legacy format_version 1 / string version RP was rejected");
    }

    // 4. Combined BP+RP .mcaddon with cross-dependency
    {
        const QString rpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString bpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray bpDeps{QJsonObject{{"uuid", rpUuid}, {"version", QJsonArray{1, 0, 0}}}};
        const QString addonPath = temp.filePath("combo.mcaddon");
        if (!zipEntries(addonPath, {
                {"behavior/manifest.json", packManifestBytes("Combo BP", bpUuid, "data", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2, bpDeps)},
                {"resource/manifest.json", packManifestBytes("Combo RP", rpUuid, "resources", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2)}
            }))
            return failStage2("Case 4: could not create combo.mcaddon");
        const auto imp = content::inspectPacks(addonPath, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 2
            || !content::packUsable(imp.packs[0]) || !content::packUsable(imp.packs[1]))
            return failStage2("Case 4: combined BP+RP .mcaddon failed inspection");
    }

    // 5. Script API -beta pack -> Requires Experimental (not Incompatible)
    {
        const QString scriptPack = temp.filePath("script-beta.mcpack");
        const QString bpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray deps{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "1.15.0-beta"}}};
        if (!zipEntries(scriptPack, {
                {"manifest.json", packManifestBytes("Script Beta BP", bpUuid, "script", QJsonArray{1, 21, 50}, QJsonArray{1, 0, 0}, 2, deps, "@minecraft/server")},
                {"scripts/main.js", "import { world } from '@minecraft/server';\n"}
            }))
            return failStage2("Case 5: could not create script-beta.mcpack");
        const auto imp = content::inspectPacks(scriptPack, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Case 5: Script API -beta pack was marked non-usable");
        if (content::packStatus(imp.packs.first()) != QStringLiteral("Requires Experimental"))
            return failStage2("Case 5: status mismatch: " + content::packStatus(imp.packs.first()));
    }

    // 6. Older CurseForge Bedrock listing (1.20.80 tested, min 1.20.0) on 1.26.70.3 -> NotTestedOnVersion + installable
    {
        MarketplaceListing older;
        older.id = "cf-old-addon";
        older.provider = ProviderId::CurseForge;
        older.title = "Furniture Pack Classic";
        older.kind = ContentKind::Addon;
        older.loaderRequirement = "bedrock";
        older.minBedrockVersion = "1.20.0";
        older.supportedBedrockVersions = {"1.20.80"};
        const auto res = evaluateCompatibility(older, nullptr, &endstoneSrv);
        if (res.status != CompatibilityStatus::NotTestedOnVersion || !res.installable)
            return failStage2("Case 6: expected NotTestedOnVersion+installable, got: " + res.badgeText);
    }

    // 7. Explicit maxBedrockVersion < server -> Incompatible; Missing dependency -> Finding::Missing
    {
        MarketplaceListing capped;
        capped.id = "cf-capped-addon";
        capped.provider = ProviderId::CurseForge;
        capped.title = "Legacy 1.20 Only";
        capped.kind = ContentKind::Addon;
        capped.loaderRequirement = "bedrock";
        capped.minBedrockVersion = "1.20.0";
        capped.maxBedrockVersion = "1.20.99";
        const auto res = evaluateCompatibility(capped, nullptr, &endstoneSrv);
        if (res.status != CompatibilityStatus::Incompatible || res.installable)
            return failStage2("Case 7: explicit maxBedrockVersion < server was not Incompatible");

        const QString missZip = temp.filePath("missing-dep.mcpack");
        const QString missingUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray deps{QJsonObject{{"uuid", missingUuid}, {"version", QJsonArray{1, 0, 0}}}};
        if (!zipEntries(missZip, {{"manifest.json", packManifestBytes("Missing Dep BP", QUuid::createUuid().toString(QUuid::WithoutBraces), "data", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2, deps)}}))
            return failStage2("Case 7: could not write missing-dep.mcpack");
        const auto imp = content::inspectPacks(missZip, endstoneSrv);
        if (imp.packs.size() != 1 || content::packUsable(imp.packs.first()))
            return failStage2("Case 7: pack with missing dependency was incorrectly usable");
    }

    // 8. Native LeviLamina DLL mod on Endstone server -> strictly Incompatible
    {
        MarketplaceListing leviMod;
        leviMod.id = "levimc-dll";
        leviMod.provider = ProviderId::LeviMc;
        leviMod.title = "LeviNativeMod";
        leviMod.kind = ContentKind::LeviLaminaMod;
        leviMod.loaderRequirement = "levilamina";
        leviMod.supportedBedrockVersions = {"1.26.70"};
        const auto res = evaluateCompatibility(leviMod, nullptr, &endstoneSrv);
        if (res.status != CompatibilityStatus::Incompatible || res.installable)
            return failStage2("Case 8: LeviLamina mod was NOT blocked for Endstone server");
    }

    // 9. Corrupt JSON manifest & protected contents.json rejection
    {
        const QString corruptZip = temp.filePath("corrupt.mcpack");
        if (!zipEntries(corruptZip, {{"manifest.json", "{invalid-json"}}))
            return failStage2("Case 9: could not write corrupt.mcpack");
        const auto imp = content::inspectPacks(corruptZip, endstoneSrv);
        if (imp.packs.size() != 1 || content::packUsable(imp.packs.first()))
            return failStage2("Case 9: corrupt manifest.json was accepted");

        const QString drmZip = temp.filePath("drm.mcaddon");
        if (!zipEntries(drmZip, {{"contents.json", "{}"}}))
            return failStage2("Case 9: could not write drm.mcaddon");
        const auto drmRev = content::inspectImport(drmZip, endstoneSrv);
        if (drmRev.error.isEmpty())
            return failStage2("Case 9: protected contents.json archive was not rejected");
    }

    // 10. Unpacked folder import + target world activation + rollback
    {
        const QString unpackedDir = temp.filePath("unpacked-addon-folder");
        const QString packUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QDir().mkpath(unpackedDir);
        content::saveBytes(QDir(unpackedDir).filePath("manifest.json"),
                           packManifestBytes("Folder BP", packUuid, "data", QJsonArray{1, 20, 0}));

        const auto rev = content::inspectImport(unpackedDir, endstoneSrv);
        if (!rev.error.isEmpty() || rev.kind != content::ImportReview::Kind::Packs || rev.packs.packs.size() != 1)
            return failStage2("Case 10: unpacked folder inspectImport failed: " + rev.error);

        const QString applyErr = content::applyImport(rev, endstoneSrv, "FixtureWorld");
        if (!applyErr.isEmpty())
            return failStage2("Case 10: unpacked folder applyImport failed: " + applyErr);

        if (content::worldPacks(serverDir, "FixtureWorld").behavior.size() != 1)
            return failStage2("Case 10: imported folder pack was not activated on FixtureWorld");

        const QString rbErr = content::Transaction::rollbackLatest(serverDir);
        if (!rbErr.isEmpty())
            return failStage2("Case 10: rollbackLatest failed: " + rbErr);

        if (!content::worldPacks(serverDir, "FixtureWorld").behavior.isEmpty()
            || !content::installedPacks(endstoneSrv).isEmpty())
            return failStage2("Case 10: rollback did not restore clean world & pack tree");
    }

    // 11. Multi-release best-candidate selection (incompatible newest skipped when compatible alternate exists)
    {
        MarketplaceListing multi;
        multi.provider = ProviderId::CurseForge;
        multi.id = "cf-multi-release";
        multi.title = "Multi-Version Bedrock Add-on";
        multi.kind = ContentKind::Addon;
        multi.loaderRequirement = "bedrock";

        MarketplaceRelease newestIncompat;
        newestIncompat.id = "rel-future";
        newestIncompat.version = "2.0.0";
        newestIncompat.fileName = "addon-2.0.0.mcaddon";
        newestIncompat.minBedrockVersion = "1.99.0";
        newestIncompat.downloadMode = DownloadMode::DirectDownload;
        newestIncompat.downloadUrl = QUrl("https://example.invalid/addon-2.0.mcaddon");

        MarketplaceRelease altCompat;
        altCompat.id = "rel-compat";
        altCompat.version = "1.5.0";
        altCompat.fileName = "addon-1.5.0.mcaddon";
        altCompat.minBedrockVersion = "1.20.0";
        altCompat.bedrockVersions = {"1.26.70"};
        altCompat.downloadMode = DownloadMode::DirectDownload;
        altCompat.downloadUrl = QUrl("https://example.invalid/addon-1.5.mcaddon");

        multi.releases = {newestIncompat, altCompat};
        if (selectBestCompatibleRelease(multi, &endstoneSrv) != 1)
            return failStage2("Case 11: selectBestCompatibleRelease did not pick compatible alternate index 1");

        MarketplaceService multiSvc(temp.filePath("multi-cache"));
        multiSvc.setProviderEnabled(ProviderId::CurseForge, true);
        multiSvc.setListingsForTesting(ProviderId::CurseForge, {multi},
            {ProviderId::CurseForge, "curseforge", "CurseForge", ProviderStatus::Ready});
        MarketplaceQuery q;
        q.providerKey = "curseforge";
        q.compatibleOnly = true;
        if (multiSvc.filterAndSort(q, &endstoneSrv, {}, {}, {}, {}, {}).size() != 1)
            return failStage2("Case 11: filterAndSort dropped project despite compatible alternate release");
    }

    // 12. World template (.mctemplate) inspection & import preserves existing level-name
    {
        const QString tplPath = temp.filePath("custom-template.mctemplate");
        if (!zipEntries(tplPath, {
                {"level.dat", validLevelDat},
                {"db/CURRENT", "MANIFEST-000001\n"}
            }))
            return failStage2("Case 12: could not create .mctemplate");
        const auto rev = content::inspectImport(tplPath, endstoneSrv);
        if (!rev.error.isEmpty() || rev.kind != content::ImportReview::Kind::World)
            return failStage2("Case 12: .mctemplate inspectImport failed: " + rev.error);
        const QString err = content::applyImport(rev, endstoneSrv, "TemplateImported");
        if (!err.isEmpty() || !content::isBedrockWorldDirectory(QDir(serverDir).filePath("worlds/TemplateImported")))
            return failStage2("Case 12: .mctemplate applyImport failed: " + err);
        if (readServerProperties(serverDir).value("level-name") != QStringLiteral("FixtureWorld"))
            return failStage2("Case 12: importing template altered active level-name");
    }

    // 13. Duplicate UUID/version conflict detection (Finding::Conflict)
    {
        const QString dupUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString dupPath = temp.filePath("dup-conflict.mcaddon");
        if (!zipEntries(dupPath, {
                {"a/manifest.json", packManifestBytes("Dup A", dupUuid, "data")},
                {"b/manifest.json", packManifestBytes("Dup B", dupUuid, "data")}
            }))
            return failStage2("Case 13: could not create duplicate conflict archive");
        const auto imp = content::inspectPacks(dupPath, endstoneSrv);
        if (imp.packs.size() != 2 || content::packStatus(imp.packs.first()) != QStringLiteral("Potential Conflict"))
            return failStage2("Case 13: duplicate UUID/version conflict not detected");
    }

    // 14. Circular dependency detection (DependencyState::Circular)
    {
        MarketplaceListing a, b;
        a.id = "dep-a";
        a.dependencies.append({"dep-b", "Dep B", ">=1.0.0", false, true});
        b.id = "dep-b";
        b.dependencies.append({"dep-a", "Dep A", ">=1.0.0", false, true});
        const QHash<QString, MarketplaceListing> map{{"dep-a", a}, {"dep-b", b}};
        const auto resolved = resolveDependencies(a, nullptr, {}, map, {});
        if (resolved.size() != 1 || resolved.first().state != DependencyState::Circular)
            return failStage2("Case 14: circular dependency was not detected");
    }

    // 15. Script API stable v2 module (@minecraft/server 2.0.0) -> not flagged Requires Experimental
    {
        const QString scriptStable = temp.filePath("script-stable.mcpack");
        const QString bpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray deps{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "2.0.0"}}};
        if (!zipEntries(scriptStable, {
                {"manifest.json", packManifestBytes("Script Stable BP", bpUuid, "script", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2, deps, "@minecraft/server")},
                {"scripts/main.js", "import { world } from '@minecraft/server';\n"}
            }))
            return failStage2("Case 15: could not create script-stable.mcpack");
        const auto imp = content::inspectPacks(scriptStable, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first())
            || content::packStatus(imp.packs.first()) != QStringLiteral("Checks Passed"))
            return failStage2("Case 15: stable @minecraft/server pack flagged unnecessarily: " + content::packStatus(imp.packs.first()));
    }

    // 16. Modified built-in pack provenance (never hides vanilla UUID when manifest digest differs from baseline)
    {
        content::Pack vanillaPack;
        vanillaPack.uuid = QStringLiteral("fe9f8597-5454-481a-8730-8d070a8e2e58");
        vanillaPack.kind = content::PackKind::Behavior;
        vanillaPack.name = QStringLiteral("Modified Vanilla");
        vanillaPack.path = temp.filePath("mod-vanilla");
        QDir().mkpath(vanillaPack.path);
        content::saveBytes(QDir(vanillaPack.path).filePath("manifest.json"),
                           packManifestBytes("Modified Vanilla", vanillaPack.uuid, "data"));

        content::BaselineInventory base;
        base.bedrockVersion = endstoneSrv.minecraft;
        base.builtinKeys.insert(vanillaPack.uuid + QStringLiteral("|behavior"));
        base.manifestHashes.insert(vanillaPack.uuid + QStringLiteral("|behavior"), QByteArray(64, '0'));
        if (content::isVerifiedBuiltinPack(vanillaPack, endstoneSrv.minecraft, &base))
            return failStage2("Case 16: modified built-in pack with different hash was falsely hidden as built-in");
    }

    // 17. Pack activation preserves order & never changes server.properties level-name
    {
        const QString p1Uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString p2Uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        for (const auto &pair : QList<QPair<QString, QString>>{{"p1", p1Uuid}, {"p2", p2Uuid}}) {
            const QString dir = temp.filePath("ord-" + pair.first);
            QDir().mkpath(dir);
            content::saveBytes(QDir(dir).filePath("manifest.json"),
                               packManifestBytes("Ordered " + pair.first, pair.second, "data"));
            const auto rev = content::inspectImport(dir, endstoneSrv);
            if (!rev.error.isEmpty())
                return failStage2("Case 17: inspect failed");
            if (!content::applyImport(rev, endstoneSrv, "SecondaryWorld").isEmpty())
                return failStage2("Case 17: applyImport into SecondaryWorld failed");
        }
        const auto wp = content::worldPacks(serverDir, "SecondaryWorld");
        if (wp.behavior.size() != 2)
            return failStage2("Case 17: expected 2 activated packs on SecondaryWorld");
        if (readServerProperties(serverDir).value("level-name") != QStringLiteral("FixtureWorld"))
            return failStage2("Case 17: configuring SecondaryWorld packs altered server.properties level-name");
    }

    // 18. Endstone Python .whl vs LeviLamina native .dll cross-loader matrix
    {
        MarketplaceListing pyPlugin;
        pyPlugin.provider = ProviderId::GitHubReleases;
        pyPlugin.id = "gh-py-plugin";
        pyPlugin.title = "Endstone Essentials Python";
        pyPlugin.kind = ContentKind::EndstonePlugin;
        pyPlugin.loaderRequirement = "endstone";
        pyPlugin.supportedBedrockVersions = {"1.26.70"};
        MarketplaceRelease whlRel;
        whlRel.id = "whl";
        whlRel.version = "1.0.0";
        whlRel.fileName = "essentials-1.0.0-py3-none-any.whl";
        whlRel.downloadMode = DownloadMode::DirectDownload;
        whlRel.downloadUrl = QUrl("https://example.invalid/essentials.whl");
        pyPlugin.releases.append(whlRel);

        if (evaluateCompatibility(pyPlugin, &whlRel, &endstoneSrv).status != CompatibilityStatus::Compatible)
            return failStage2("Case 18: Endstone .whl plugin was not Compatible on Endstone server");
        if (evaluateCompatibility(pyPlugin, &whlRel, &leviSrv).status != CompatibilityStatus::Incompatible)
            return failStage2("Case 18: Endstone .whl plugin was not Incompatible on LeviLamina server");
    }

    // 19. CurseForge testCurseForgeKey (mocked 200 & 403) + secret redaction in Extension diagnostics
    {
        MarketplaceService cfSvc(temp.filePath("cf-test-cache"));
        int mode = 200;
        cfSvc.setTransportForTesting([&](const HttpRequest &req, QObject *, HttpCallback done) {
            Q_UNUSED(req);
            HttpResponse r;
            r.statusCode = mode;
            if (mode == 200)
                r.body = R"({"data":[{"id":4559,"name":"Addons"}]})";
            else
                r.error = QStringLiteral("Forbidden x-api-key: $2a$10$secrettestkeyvalue123456789012");
            done(r);
        });
        bool okResult = false;
        QString msg;
        cfSvc.testCurseForgeKey(QStringLiteral("$2a$10$secrettestkeyvalue123456789012"), &cfSvc,
                                [&](bool ok, const QString &m) { okResult = ok; msg = m; });
        if (!okResult)
            return failStage2("Case 19: CurseForge key check failed on 200 OK: " + msg);
        mode = 403;
        cfSvc.testCurseForgeKey(QStringLiteral("$2a$10$secrettestkeyvalue123456789012"), &cfSvc,
                                [&](bool ok, const QString &m) { okResult = ok; msg = m; });
        if (okResult)
            return failStage2("Case 19: CurseForge key check unexpectedly succeeded on 403");
        const QString redacted = redactCredentials(QStringLiteral("Authorization: Bearer ghp_1234567890abcdef123456 x-api-key: $2a$10$abcdefghijklmnopqrstuvwx"));
        if (redacted.contains("ghp_") || redacted.contains("$2a$10$"))
            return failStage2("Case 19: redactCredentials leaked credential");
    }

    // 20. 10,000-record catalog benchmark & timing metrics
    qint64 filter10kMs = -1;
    {
        QList<MarketplaceListing> bigCatalog;
        bigCatalog.reserve(10000);
        for (int i = 0; i < 10000; ++i) {
            MarketplaceListing l;
            l.provider = (i % 2 == 0) ? ProviderId::CurseForge : ProviderId::GitHubReleases;
            l.id = QStringLiteral("bench-%1").arg(i);
            l.title = (i % 40 == 0) ? QStringLiteral("Better Survival Pack %1").arg(i) : QStringLiteral("Addon Entry %1").arg(i);
            l.kind = ContentKind::Addon;
            l.minBedrockVersion = QStringLiteral("1.20.0");
            l.supportedBedrockVersions = {i % 3 == 0 ? QStringLiteral("1.26.70") : QStringLiteral("1.20.80")};
            bigCatalog.append(l);
        }
        MarketplaceService benchSvc(temp.filePath("bench10k"));
        benchSvc.setListingsForTesting(ProviderId::CurseForge, bigCatalog,
            {ProviderId::CurseForge, "curseforge", "CurseForge", ProviderStatus::Ready});
        MarketplaceQuery q;
        q.searchText = QStringLiteral("Survival");
        q.compatibleOnly = true;
        q.sort = SortOrder::Name;
        QElapsedTimer bt;
        bt.start();
        const auto res = benchSvc.filterAndSort(q, &endstoneSrv, {}, {}, {}, {}, {});
        filter10kMs = bt.elapsed();
        if (res.isEmpty())
            return failStage2("Case 20: 10k catalog benchmark returned 0 matches");
    }

    // 21. Native MCPEDL submissions parser (direct CDN downloads, 26.x version tags, skin filtering)
    {
        const QByteArray mcpedlJson = R"({"status":"success","data":[
            {"id":1298992,"slug":"furnicraft-furniture","title":"FURNICRAFT Furniture","short_description":"Over 500 furniture blocks","display_name":"ROBERTGAMER69","type_id":1,"downloads28d":40877,"update_date":"2026-12-15 13:19:51","thumbnails":{"medium":"https://media.forgecdn.net/attachments/1888/533/icon.jpg"},"submission_images":["https://media.forgecdn.net/attachments/1/2/s1.png"],"tags":[{"name":"26.30"}],"categories":[{"name":"Addons"}],"downloads":[{"name":"FURNICRAFT [B].mcpack","filename":"v28.2-FURNICRAFT-B.mcpack","downloadUrl":"https://edge.forgecdn.net/files/10325/731/v28.2-FURNICRAFT-B.mcpack","fileLength":2663937}]},
            {"id":999999,"slug":"skin-pack-only","title":"Some Skin Pack","type_id":5}
        ]})";
        QString err;
        const auto list = parseMcpedlSubmissionsJson(mcpedlJson, err);
        if (!err.isEmpty() || list.size() != 1 || list.first().provider != ProviderId::Mcpedl
            || list.first().releases.isEmpty() || list.first().releases.first().downloadMode != DownloadMode::DirectDownload
            || list.first().supportedBedrockVersions != QStringList{QStringLiteral("26.30")}
            || list.first().screenshotUrls.size() != 1)
            return failStage2("Case 21: parseMcpedlSubmissionsJson failed: " + err);
    }

    // 22. Native PlayFab Marketplace Catalog V2 parser (WorldTemplate / Addon / ResourcePack, skin skip, PDP URL)
    {
        const QByteArray pfJson = R"({"code":200,"data":{"Items":[
            {"Id":"6c3a6979-dc77-41c6-b19e-0071dabedf71","Title":{"NEUTRAL":"Better on Bedrock"},"Description":{"NEUTRAL":"Over 100 quests and bosses"},"DisplayProperties":{"creatorName":"Poggy","packIdentity":[{"type":"world_template","uuid":"091947af-fa63-4416-a846-0986238b2894"}]},"Images":[{"Tag":"Thumbnail","Url":"https://xforgeassets001.xboxlive.com/pf-namespace-b63a0803d3653643/demo/thumb.jpg"}],"Tags":["Marketplace","RPG"]},
            {"Id":"skin-only-1","Title":{"NEUTRAL":"Hero Skin"},"DisplayProperties":{"creatorName":"Artist","packIdentity":[{"type":"skin_pack","uuid":"11111111-1111-1111-1111-111111111111"}]}}
        ]}})";
        QString err;
        const auto list = parsePlayFabCatalogJson(pfJson, err);
        if (!err.isEmpty() || list.size() != 1 || list.first().provider != ProviderId::OfficialMarketplace
            || list.first().kind != ContentKind::WorldTemplate
            || list.first().author != QStringLiteral("Poggy")
            || !list.first().projectUrl.toString().contains(QStringLiteral("marketplace/pdp?id=")))
            return failStage2("Case 22: parsePlayFabCatalogJson failed: " + err);
    }

    // 23. CurseForge live Bedrock classIds (4984/6913/6929/6940, skin 6925 excluded) + /files parser + X-EntityToken redaction
    {
        const QByteArray cfLiveJson = R"({"data":[
            {"id":555,"gameId":78022,"classId":4984,"slug":"live-addon","name":"Live Addon","summary":"Bedrock addon","links":{"websiteUrl":"https://www.curseforge.com/minecraft-bedrock/addons/live-addon"}},
            {"id":556,"gameId":78022,"classId":6925,"slug":"live-skin","name":"Skin Pack","summary":"Skin"}
        ]})";
        QString err;
        const auto mods = parseCurseForgeSearchJson(cfLiveJson, err);
        if (!err.isEmpty() || mods.size() != 1 || mods.first().kind != ContentKind::Addon)
            return failStage2("Case 23: CurseForge live classId 4984 / skin exclusion failed");

        const QByteArray filesJson = R"({"data":[{"id":777,"displayName":"v1.2","fileName":"live-addon-1.2.mcaddon","fileLength":4096,"downloadUrl":"https://edge.forgecdn.net/files/1/2/live-addon.mcaddon","gameVersions":["1.26.70"]}]})";
        const auto files = parseCurseForgeFilesJson(filesJson, mods.first().projectUrl, err);
        if (!err.isEmpty() || files.size() != 1 || files.first().downloadMode != DownloadMode::DirectDownload)
            return failStage2("Case 23: parseCurseForgeFilesJson failed");

        const QString pfRed = redactCredentials(QStringLiteral("X-EntityToken: secretPlayFabTokenValue123"));
        if (pfRed.contains(QStringLiteral("secretPlayFabTokenValue123")))
            return failStage2("Case 23: redactCredentials leaked X-EntityToken");
    }

    // 24. PlayFab testPlayFabToken helper
    {
        MarketplaceService pfSvc(temp.filePath("pf-test-cache"));
        int mode = 200;
        pfSvc.setTransportForTesting([&](const HttpRequest &req, QObject *, HttpCallback done) {
            HttpResponse r;
            r.statusCode = mode;
            if (mode == 200 && req.method == QByteArrayLiteral("POST"))
                r.body = R"({"code":200,"data":{"Items":[]}})";
            else
                r.error = QStringLiteral("X-EntityToken: bad-tok-999 Unauthorized");
            done(r);
        });
        bool ok = false;
        QString msg;
        pfSvc.testPlayFabToken(QStringLiteral("https://20ca2.playfabapi.com"), QStringLiteral("bad-tok-999"), &pfSvc,
                               [&](bool res, const QString &m) { ok = res; msg = m; });
        if (!ok)
            return failStage2("Case 24: testPlayFabToken failed on 200 OK: " + msg);
        mode = 403;
        pfSvc.testPlayFabToken(QStringLiteral("https://20ca2.playfabapi.com"), QStringLiteral("bad-tok-999"), &pfSvc,
                               [&](bool res, const QString &m) { ok = res; msg = m; });
        if (ok || msg.contains(QStringLiteral("bad-tok-999")))
            return failStage2("Case 24: testPlayFabToken leaked token or succeeded on 403");
    }

    // 25. Enhanced MCPEDL/CurseForge/PlayFab parity: ratings, HTML cleanup, CDN host normalization, .jar exclusion, totals, appendPage & details
    {
        QString err;
        const QByteArray richMcpedl = R"({
            "meta":{"total":10000,"current_page":1,"per_page":24},
            "data":[
                {"id":1,"slug":"cool-furniture","title":"<b>Cool</b> &amp; Modern Furniture","short_description":"<p>Over 500 &quot;custom&quot; blocks &#39;today&#39;</p>","display_name":"Maker","type_id":1,"average_rating":4.25,"downloads28d":42000,"update_date":"2026-12-15 10:00:00","categories":[{"name":"Mods &amp; Addons"}],"downloads":[
                    {"name":"Pack [B]","filename":"cool-B.mcpack","downloadUrl":"https://edge.mcpedl.com/files/1/2/cool-B.mcpack","fileLength":1024},
                    {"name":"Pack [R]","filename":"cool-R.mcpack","downloadUrl":"https://edge.forgecdn.net/files/1/3/cool-R.mcpack","fileLength":2048}
                ]},
                {"id":2,"slug":"clean-tex","title":"Clean Textures","type_id":3,"average_rating":"4.8","downloads":[{"name":"Tex","filename":"tex.mcpack","downloadUrl":"https://edge.forgecdn.net/files/2/3/tex.mcpack"}]},
                {"id":3,"slug":"sky-map","title":"Sky Island","type_id":2,"downloads":[{"name":"World","filename":"sky.mcworld","downloadUrl":"https://edge.forgecdn.net/files/3/4/sky.mcworld"}]}
            ]
        })";
        const auto mpItems = parseMcpedlSubmissionsJson(richMcpedl, err);
        if (!err.isEmpty() || mpItems.size() != 3)
            return failStage2("Case 25: rich MCPEDL parse failed: " + err);
        if (mpItems[0].title != QStringLiteral("Cool & Modern Furniture")
            || mpItems[0].summary != QStringLiteral("Over 500 \"custom\" blocks 'today'")
            || qAbs(mpItems[0].rating - 4.25) > 0.001
            || mpItems[0].releases.first().downloadUrl.host() != QStringLiteral("edge.forgecdn.net")
            || mpItems[0].releases.size() != 2)
            return failStage2("Case 25: MCPEDL HTML/rating/CDN normalization mismatch");
        if (mpItems[1].kind != ContentKind::ResourcePack || qAbs(mpItems[1].rating - 4.8) > 0.001)
            return failStage2("Case 25: MCPEDL type_id=3 / string rating failed");
        if (mpItems[2].kind != ContentKind::World)
            return failStage2("Case 25: MCPEDL type_id=2 World detection failed");
        if (parseMcpedlSubmissionsTotal(richMcpedl) != 10000)
            return failStage2("Case 25: parseMcpedlSubmissionsTotal failed");

        const QByteArray cfWithJar = R"({
            "pagination":{"totalCount":456},
            "data":[{"id":701,"gameId":78022,"classId":4984,"slug":"mixed-files","name":"Mixed","summary":"Test",
                "links":{"websiteUrl":"https://www.curseforge.com/minecraft-bedrock/addons/mixed-files"},
                "latestFiles":[
                    {"id":1,"fileName":"java-only.jar","downloadUrl":"https://edge.forgecdn.net/files/1/1/java-only.jar"},
                    {"id":2,"fileName":"bedrock.mcaddon","downloadUrl":"https://edge.forgecdn.net/files/1/2/bedrock.mcaddon"}
                ]}]
        })";
        const auto cfItems = parseCurseForgeSearchJson(cfWithJar, err);
        if (!err.isEmpty() || cfItems.size() != 1 || cfItems.first().releases.size() != 1
            || cfItems.first().releases.first().fileName != QStringLiteral("bedrock.mcaddon")
            || parseCurseForgePaginationTotal(cfWithJar) != 456)
            return failStage2("Case 25: CurseForge .jar filtering or pagination total failed");

        const QByteArray cfFilesJar = R"({"data":[
            {"id":1,"fileName":"bad.jar","downloadUrl":"https://edge.forgecdn.net/files/1/1/bad.jar"},
            {"id":2,"fileName":"good.mcpack","downloadUrl":"https://edge.forgecdn.net/files/1/2/good.mcpack"}
        ]})";
        const auto cfFiles = parseCurseForgeFilesJson(cfFilesJar, cfItems.first().projectUrl, err);
        if (!err.isEmpty() || cfFiles.size() != 1 || cfFiles.first().fileName != QStringLiteral("good.mcpack"))
            return failStage2("Case 25: parseCurseForgeFilesJson did not exclude .jar");

        const QByteArray pfRated = R"({"data":{"Count":120,"Items":[
            {"Id":"pf-1","Title":{"NEUTRAL":"Rated Pack"},"Rating":{"Average":4.6},"DisplayProperties":{"creatorName":"Studio","packIdentity":[{"type":"addon","uuid":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"}]}}
        ]}})";
        const auto pfItems = parsePlayFabCatalogJson(pfRated, err);
        if (!err.isEmpty() || pfItems.size() != 1 || qAbs(pfItems.first().rating - 4.6) > 0.001)
            return failStage2("Case 25: parsePlayFabCatalogJson rating parse failed");

        // Verify sort=popular-week, appendPage deduplication, upstreamTotalCount & fetchListingDetails
        MarketplaceService mpSvc(temp.filePath("mp-append-cache"));
        mpSvc.setProviderEnabled(ProviderId::Mcpedl, true);
        mpSvc.setProviderEnabled(ProviderId::LeviMc, false);
        mpSvc.setProviderEnabled(ProviderId::GitHubReleases, false);
        mpSvc.setProviderEnabled(ProviderId::CurseForge, false);
        mpSvc.setProviderEnabled(ProviderId::OfficialMarketplace, false);
        mpSvc.setProviderEnabled(ProviderId::Bedrinth, false);

        QString lastUrl;
        mpSvc.setTransportForTesting([&](const HttpRequest &req, QObject *, HttpCallback done) {
            lastUrl = req.url.toString();
            HttpResponse r;
            r.statusCode = 200;
            const QUrlQuery rq(req.url);
            if (rq.queryItemValue(QStringLiteral("page")) == QStringLiteral("2")) {
                r.body = R"({"meta":{"total":50},"data":[
                    {"id":10,"slug":"cool-furniture","title":"Cool Furniture","type_id":1,"downloads":[{"name":"f1","filename":"f1.mcaddon","downloadUrl":"https://edge.forgecdn.net/files/1/1/f1.mcaddon"}]},
                    {"id":11,"slug":"page2-addon","title":"Page Two Addon","type_id":1,"downloads":[{"name":"f2","filename":"f2.mcaddon","downloadUrl":"https://edge.forgecdn.net/files/1/2/f2.mcaddon"}]}
                ]})";
            } else if (lastUrl.contains(QStringLiteral("s=page2-addon"))) {
                r.body = R"({"data":[{"id":11,"slug":"page2-addon","title":"Page Two Addon","average_rating":4.9,"summary":"Updated full desc","downloads":[{"name":"v2","filename":"f2-v2.mcaddon","downloadUrl":"https://edge.forgecdn.net/files/2/2/f2-v2.mcaddon"}]}]})";
            } else {
                r.body = R"({"meta":{"total":50},"data":[
                    {"id":10,"slug":"cool-furniture","title":"Cool Furniture","type_id":1,"downloads":[{"name":"f1","filename":"f1.mcaddon","downloadUrl":"https://edge.forgecdn.net/files/1/1/f1.mcaddon"}]}
                ]})";
            }
            done(r);
        });

        int doneCount = 0;
        QObject::connect(&mpSvc, &MarketplaceService::searchFinished, &mpSvc, [&](quint64) { ++doneCount; });
        MarketplaceQuery q1;
        q1.providerKey = QStringLiteral("mcpedl");
        q1.sort = SortOrder::PopularWeek;
        q1.pageSize = 12;
        mpSvc.search(q1, nullptr, {}, {}, {}, {});
        if (!waitUntilS2([&] { return doneCount == 1; }, 3000) || !lastUrl.contains(QStringLiteral("sort=popular-week")))
            return failStage2("Case 25: MCPEDL PopularWeek query param mismatch: " + lastUrl);

        MarketplaceQuery q2 = q1;
        q2.page = 1;
        q2.appendPage = true;
        mpSvc.search(q2, nullptr, {}, {}, {}, {});
        if (!waitUntilS2([&] { return doneCount == 2; }, 3000))
            return failStage2("Case 25: appendPage search timed out");
        const auto merged = mpSvc.filterAndSort(q1, nullptr, {}, {}, {}, {}, {});
        if (merged.size() != 2)
            return failStage2(QString("Case 25: expected 2 deduplicated merged items, got %1").arg(merged.size()));
        const auto mpState = mpSvc.providerState(ProviderId::Mcpedl);
        if (mpState.upstreamTotalCount != 50 || mpState.currentPage != 1)
            return failStage2("Case 25: MCPEDL upstreamTotalCount/currentPage state mismatch");

        MarketplaceListing updatedDetail;
        QString detailErr;
        bool detailDone = false;
        QObject::connect(&mpSvc, &MarketplaceService::detailsLoaded, &mpSvc, [&](const MarketplaceListing &l, const QString &e) {
            updatedDetail = l;
            detailErr = e;
            detailDone = true;
        });
        mpSvc.loadDetails(merged.last().id == QStringLiteral("page2-addon") ? merged.last() : merged.first());
        if (!waitUntilS2([&] { return detailDone; }, 3000) || !detailErr.isEmpty()
            || qAbs(updatedDetail.rating - 4.9) > 0.001 || updatedDetail.fullDescription != QStringLiteral("Updated full desc"))
            return failStage2("Case 25: MCPEDL fetchListingDetails failed");

        // Restore default provider enable flags so Part 2 sees a clean startup QSettings state
        QSettings().remove(QStringLiteral("marketplace/providers"));
    }

    // --- PART 2: ExtensionRegistry & UI Storefront + Screenshots + HWND Guard ---
    {
        using namespace extensions;
        const auto all = ExtensionRegistry::allDescriptors();
        if (all.size() != 7)
            return failStage2(QString("Expected 7 extensions, found %1").arg(all.size()));
        if (!ExtensionRegistry::isEnabled(ExtensionId::AddonManager)
            || !ExtensionRegistry::isEnabled(ExtensionId::CurseForge)
            || !ExtensionRegistry::isEnabled(ExtensionId::Mcpedl)
            || !ExtensionRegistry::isEnabled(ExtensionId::MinecraftMarketplace)
            || !ExtensionRegistry::isEnabled(ExtensionId::LeviMc)
            || !ExtensionRegistry::isEnabled(ExtensionId::GitHubReleases))
            return failStage2("Default-enabled extensions were not active on clean startup");
        if (ExtensionRegistry::isEnabled(ExtensionId::BedrinthLip))
            return failStage2("Bedrinth/Lip should remain opt-in by default");
        if (ExtensionRegistry::evaluateState(ExtensionId::CurseForge).health != ExtensionHealth::AuthRequired)
            return failStage2("CurseForge without API key did not report AuthRequired");
        if (ExtensionRegistry::evaluateState(ExtensionId::Mcpedl).health != ExtensionHealth::Enabled)
            return failStage2("MCPEDL live catalog extension did not report Enabled");
        if (ExtensionRegistry::evaluateState(ExtensionId::MinecraftMarketplace).health != ExtensionHealth::AuthRequired)
            return failStage2("Minecraft Marketplace PlayFab without X-EntityToken did not report AuthRequired");
    }

    // Populate sample custom & built-in packs + release initMgr lock before MainWindow opens so MainWindow selects the server cleanly
    {
        const QString customBp = QDir(serverDir).filePath("behavior_packs/custom_showcase_bp");
        QDir().mkpath(customBp);
        content::saveBytes(QDir(customBp).filePath("manifest.json"),
                           packManifestBytes("Showcase Survival Mechanics", QUuid::createUuid().toString(QUuid::WithoutBraces), "data", QJsonArray{1, 20, 0}));
        const QString vanillaBp = QDir(serverDir).filePath("behavior_packs/vanilla_1.26");
        QDir().mkpath(vanillaBp);
        content::saveBytes(QDir(vanillaBp).filePath("manifest.json"),
                           packManifestBytes("Vanilla", QStringLiteral("fe9f8597-5454-481a-8730-8d070a8e2e58"), "data", QJsonArray{1, 26, 0}));
    }

    const QString dataDir = temp.filePath("mgr-data");
    QDir().mkpath(dataDir);
    {
        ServerManager initMgr(dataDir);
        const QString storeErr = initMgr.store(endstoneSrv, &endstoneSrv.id);
        if (!storeErr.isEmpty())
            return failStage2("Could not store fixture server in ServerManager: " + storeErr);
    }

    const bool checkNativeWin = (qApp->platformName() == QLatin1String("windows"));
    int maxWin32Windows = 0;
    const auto checkNativeWindowCount = [&](const char *step) -> bool {
        if (!checkNativeWin)
            return true;
        const QStringList descs = TopLevelWindowGuard::describeOwnProcessVisibleTopLevelWindows();
        if (descs.size() > maxWin32Windows)
            maxWin32Windows = descs.size();
        if (descs.size() > 1) {
            std::fprintf(stderr, "Win32 HWND leak at %s: %s\n", step, qPrintable(descs.join(" | ")));
            return false;
        }
        return true;
    };

    MainWindow window(nullptr, dataDir);
    window.resize(1380, 900);
    TopLevelWindowGuard guard;
    guard.allow(&window);
    guard.setAllowDialogs(false);
    guard.attach(qApp);
    window.show();
    QApplication::processEvents();
    if (!checkNativeWindowCount("Stage2 MainWindow::show"))
        return failStage2("Multiple Win32 top-level windows on MainWindow::show");

    const auto saveShot = [&](const QString &name) {
        if (screenshotDir.isEmpty()) return;
        QDir().mkpath(screenshotDir);
        const auto clean = [&](QString text) {
            return text.replace(temp.path(), QStringLiteral("C:/Bedrock/FixtureServer"))
                       .replace(QDir::toNativeSeparators(temp.path()), QStringLiteral("C:\\Bedrock\\FixtureServer"));
        };
        for (auto *lbl : window.findChildren<QLabel *>()) {
            const auto safe = clean(lbl->text());
            if (safe != lbl->text()) lbl->setText(safe);
        }
        QApplication::processEvents();
        window.grab().save(QDir(screenshotDir).filePath(name));
    };

    // Extensions view
    QElapsedTimer navTimer;
    navTimer.start();
    window.navigate(Page::Content, QStringLiteral("extensions"));
    QApplication::processEvents();
    const qint64 extOpenMs = navTimer.elapsed();
    if (!checkNativeWindowCount("Content/extensions"))
        return failStage2("Window flash on Content/extensions");

    const char *expectedCards[] = {
        "extensionCard_addon-manager",
        "extensionCard_curseforge",
        "extensionCard_mcpedl",
        "extensionCard_marketplace",
        "extensionCard_levimc",
        "extensionCard_github",
        "extensionCard_bedrinth"
    };
    for (const char *name : expectedCards) {
        if (!window.findChild<QWidget *>(QString::fromLatin1(name)))
            return failStage2(QString("Missing extension card: %1").arg(name));
    }
    saveShot(QStringLiteral("stage2-extensions-dark.png"));

    // CurseForge inline panel + Test Connection + Save Key
    auto *openCf = window.findChild<QPushButton *>("openExtension_curseforge");
    if (!openCf)
        return failStage2("Missing openExtension_curseforge button");
    openCf->click();
    QApplication::processEvents();
    if (!checkNativeWindowCount("Marketplace/CurseForge"))
        return failStage2("Window flash on CurseForge open");

    auto *cfPanel = window.findChild<QWidget *>("curseForgeSetupPanel");
    auto *cfKeyEdit = window.findChild<QLineEdit *>("curseForgeInlineApiKeyEdit");
    auto *cfTestBtn = window.findChild<QPushButton *>("curseForgeTestKeyBtn");
    auto *cfSaveBtn = window.findChild<QPushButton *>("curseForgeSaveKeyBtn");
    auto *cfStatus = window.findChild<QLabel *>("curseForgeTestStatus");
    if (!cfPanel || !cfPanel->isVisibleTo(&window) || !cfKeyEdit || !cfTestBtn || !cfSaveBtn || !cfStatus)
        return failStage2("CurseForge inline API key setup panel controls missing");

    auto *mpPage = dynamic_cast<MarketplacePage *>(window.findChild<QWidget *>("marketplacePage"));
    if (!mpPage)
        return failStage2("MarketplacePage missing");
    mpPage->service().setTransportForTesting([](const HttpRequest &req, QObject *, HttpCallback done) {
        HttpResponse r;
        if (req.url.toString().contains(QStringLiteral("/categories"))) {
            r.statusCode = 200;
            r.body = R"({"data":[]})";
        } else {
            r.statusCode = 200;
            r.body = R"({"data":[]})";
        }
        done(r);
    });

    cfKeyEdit->setText(QStringLiteral("cf-stage2-test-token"));
    cfTestBtn->click();
    QApplication::processEvents();
    if (!cfStatus->isVisibleTo(&window) || !cfStatus->text().contains(QStringLiteral("Connected")))
        return failStage2("CurseForge inline Test Connection did not report success");
    if (auto *provNotice = window.findChild<QWidget *>("marketplaceProviderNotice"); provNotice && provNotice->isVisibleTo(&window))
        return failStage2("Duplicate provider notice should stay hidden while CurseForge inline setup panel is visible");
    saveShot(QStringLiteral("stage2-marketplace-curseforge.png"));

    cfSaveBtn->click();
    QApplication::processEvents();
    if (cfPanel->isVisibleTo(&window)
        || mpPage->service().loadConfig().curseForgeApiKey != QStringLiteral("cf-stage2-test-token"))
        return failStage2("Saved CurseForge API key check failed");

    // Seed Storefront catalog with multi-release & mixed compat items so screenshots showcase real storefront cards & detail panel
    {
        MarketplaceListing a1;
        a1.provider = ProviderId::CurseForge;
        a1.id = "store-demo-1";
        a1.title = "Better Furnaces & Storage";
        a1.author = "CraftStudio";
        a1.summary = "Compatible Bedrock add-on across 1.20+ through 1.26+ servers.";
        a1.kind = ContentKind::Addon;
        a1.categories = {ContentCategory::Addons};
        a1.minBedrockVersion = "1.20.0";
        a1.supportedBedrockVersions = {"1.26.70"};
        a1.downloadCount = 84200;
        MarketplaceRelease rel1;
        rel1.id = "r1";
        rel1.version = "2.4.1";
        rel1.fileName = "better-furnaces-2.4.1.mcaddon";
        rel1.downloadMode = DownloadMode::DirectDownload;
        rel1.downloadUrl = QUrl("https://example.invalid/better-furnaces.mcaddon");
        a1.releases.append(rel1);

        MarketplaceListing a2;
        a2.provider = ProviderId::GitHubReleases;
        a2.id = "store-demo-2";
        a2.title = "Endstone Optimizer";
        a2.author = "BuilderH7X";
        a2.summary = "High-efficiency Endstone runtime tuning and performance helpers.";
        a2.kind = ContentKind::EndstonePlugin;
        a2.categories = {ContentCategory::Performance};
        a2.loaderRequirement = "endstone";
        a2.supportedBedrockVersions = {"1.26.70"};
        a2.downloadCount = 19400;
        MarketplaceRelease rel2;
        rel2.id = "r2";
        rel2.version = "1.1.0";
        rel2.fileName = "endstone_optimizer-1.1.0-py3-none-any.whl";
        rel2.downloadMode = DownloadMode::DirectDownload;
        rel2.downloadUrl = QUrl("https://example.invalid/opt.whl");
        a2.releases.append(rel2);

        MarketplaceListing a3;
        a3.provider = ProviderId::CurseForge;
        a3.id = "store-demo-3";
        a3.title = "Classic Furniture (1.20 Tested)";
        a3.author = "BlockArt";
        a3.summary = "Older tested Bedrock pack shown as Not Tested on Version instead of Incompatible.";
        a3.kind = ContentKind::Addon;
        a3.minBedrockVersion = "1.20.0";
        a3.supportedBedrockVersions = {"1.20.80"};
        a3.downloadCount = 52100;
        MarketplaceRelease rel3;
        rel3.id = "r3";
        rel3.version = "1.3.0";
        rel3.fileName = "classic-furniture.mcaddon";
        rel3.downloadMode = DownloadMode::DirectDownload;
        rel3.downloadUrl = QUrl("https://example.invalid/furniture.mcaddon");
        a3.releases.append(rel3);

        mpPage->service().setListingsForTesting(ProviderId::CurseForge, {a1, a3},
            {ProviderId::CurseForge, "curseforge", "CurseForge", ProviderStatus::Ready});
        mpPage->service().setListingsForTesting(ProviderId::GitHubReleases, {a2},
            {ProviderId::GitHubReleases, "github", "GitHub Releases", ProviderStatus::Ready});
        mpPage->selectProvider({});
        mpPage->renderSeededForTesting();
        QApplication::processEvents();
        saveShot(QStringLiteral("stage2-marketplace-dark.png"));
    }

    // Verify Detail View + Expandable Compatibility Review Section
    if (!mpPage->filteredListings().isEmpty()) {
        for (auto *btn : window.findChildren<QPushButton *>()) {
            if (btn->text() == QStringLiteral("View Details") && btn->isVisibleTo(&window)) {
                btn->click();
                break;
            }
        }
        QApplication::processEvents();
        if (!mpPage->inDetailView())
            return failStage2("Marketplace detail view did not open");
        if (!window.findChild<QWidget *>("marketplaceDetailCompatSection"))
            return failStage2("Expandable Compatibility Review section missing");
        saveShot(QStringLiteral("stage2-marketplace-detail.png"));
        if (auto *back = window.findChild<QPushButton *>("marketplaceDetailBack"))
            back->click();
        QApplication::processEvents();
    }

    // Native MCPEDL Storefront cards (parsed via real submissions schema)
    {
        QString err;
        const QByteArray mcpedlJson = R"({"status":"success","meta":{"total":10000},"data":[
            {"id":26481,"slug":"furnicraft-furniture","title":"FURNICRAFT ~ Furniture","short_description":"500+ interactive decorative blocks &amp; custom seats.","display_name":"ROBERTGAMER69","type_id":1,"average_rating":4.3,"downloads28d":40877,"update_date":"2026-12-15 13:19:51","tags":[{"name":"26.30"}],"categories":[{"name":"Addons"}],"downloads":[{"name":"FURNICRAFT [B].mcpack","filename":"v28.2-FURNICRAFT-B.mcpack","downloadUrl":"https://edge.forgecdn.net/files/10325/731/v28.2-FURNICRAFT-B.mcpack","fileLength":2663937},{"name":"FURNICRAFT [R].mcpack","filename":"v28.2-FURNICRAFT-R.mcpack","downloadUrl":"https://edge.forgecdn.net/files/10325/736/v28.2-FURNICRAFT-R.mcpack","fileLength":27686222}]},
            {"id":31002,"slug":"vein-miner-bedrock","title":"Vein Miner &amp; Tree Capitator","short_description":"Mine whole ore veins while sneaking.","display_name":"BedrockScripts","type_id":1,"average_rating":4.7,"downloads28d":19400,"update_date":"2026-12-14 09:00:00","tags":[{"name":"26.10"}],"categories":[{"name":"Scripts"}],"downloads":[{"name":"VeinMiner.mcpack","filename":"VeinMiner.mcpack","downloadUrl":"https://edge.forgecdn.net/files/8998/305/Vein_Miner_Capitator.mcpack","fileLength":524288}]}
        ]})";
        const auto mcpedlItems = parseMcpedlSubmissionsJson(mcpedlJson, err);
        if (!err.isEmpty() || mcpedlItems.size() != 2)
            return failStage2("Could not seed MCPEDL catalog: " + err);
        mpPage->service().setListingsForTesting(ProviderId::Mcpedl, mcpedlItems,
            {ProviderId::Mcpedl, "mcpedl", "MCPEDL", ProviderStatus::Ready, {}, QDateTime::currentDateTimeUtc(), false, false, static_cast<int>(mcpedlItems.size()), parseMcpedlSubmissionsTotal(mcpedlJson), 0, true});
    }

    auto *mcpedlPill = window.findChild<QPushButton *>("providerPill_mcpedl");
    if (!mcpedlPill)
        return failStage2("Missing providerPill_mcpedl");
    mcpedlPill->click();
    QApplication::processEvents();
    if (mpPage->visibleCardCount() < 2)
        return failStage2("MCPEDL pill did not render native MCPEDL Storefront cards");
    auto *loadMoreBtn = window.findChild<QPushButton *>("marketplaceLoadMoreBtn");
    auto *quickTagFurniture = window.findChild<QPushButton *>("quickTag_furniture");
    if (!loadMoreBtn || !loadMoreBtn->isVisibleTo(&window))
        return failStage2("Load More button not visible when MCPEDL hasMorePages is true");
    if (!quickTagFurniture || !quickTagFurniture->isVisibleTo(&window))
        return failStage2("Quick search tag chip 'Furniture' not visible on MCPEDL");
    saveShot(QStringLiteral("stage2-marketplace-mcpedl.png"));

    // Install MCPEDL mock transport before testing quick tag chips & Load More
    mpPage->service().setTransportForTesting([](const HttpRequest &req, QObject *, HttpCallback done) {
        HttpResponse r;
        r.statusCode = 200;
        const QString u = req.url.toString();
        if (u.contains(QStringLiteral("api.mcpedl.com"))) {
            const QString pageVal = QUrlQuery(req.url).queryItemValue(QStringLiteral("page"));
            if (pageVal == QStringLiteral("2")) {
                r.body = R"({"status":"success","meta":{"total":10000},"data":[
                    {"id":31003,"slug":"backpacks-plus","title":"Backpacks Plus","short_description":"Craftable backpacks.","display_name":"Packer","type_id":1,"average_rating":4.5,"downloads28d":9100,"downloads":[{"name":"BP.mcaddon","filename":"backpacks.mcaddon","downloadUrl":"https://edge.forgecdn.net/files/9/9/backpacks.mcaddon","fileLength":102400}]}
                ]})";
            } else {
                r.body = R"({"status":"success","meta":{"total":10000},"data":[
                    {"id":26481,"slug":"furnicraft-furniture","title":"FURNICRAFT ~ Furniture","short_description":"500+ interactive decorative blocks &amp; custom seats.","display_name":"ROBERTGAMER69","type_id":1,"average_rating":4.3,"downloads28d":40877,"update_date":"2026-12-15 13:19:51","tags":[{"name":"26.30"}],"categories":[{"name":"Addons"}],"downloads":[{"name":"FURNICRAFT [B].mcpack","filename":"v28.2-FURNICRAFT-B.mcpack","downloadUrl":"https://edge.forgecdn.net/files/10325/731/v28.2-FURNICRAFT-B.mcpack","fileLength":2663937},{"name":"FURNICRAFT [R].mcpack","filename":"v28.2-FURNICRAFT-R.mcpack","downloadUrl":"https://edge.forgecdn.net/files/10325/736/v28.2-FURNICRAFT-R.mcpack","fileLength":27686222}]},
                    {"id":31002,"slug":"vein-miner-bedrock","title":"Vein Miner &amp; Tree Capitator","short_description":"Mine whole ore veins while sneaking.","display_name":"BedrockScripts","type_id":1,"average_rating":4.7,"downloads28d":19400,"update_date":"2026-12-14 09:00:00","tags":[{"name":"26.10"}],"categories":[{"name":"Scripts"}],"downloads":[{"name":"VeinMiner.mcpack","filename":"VeinMiner.mcpack","downloadUrl":"https://edge.forgecdn.net/files/8998/305/Vein_Miner_Capitator.mcpack","fileLength":524288}]}
                ]})";
            }
        } else {
            r.body = R"({"data":[]})";
        }
        done(r);
    });

    // Click quick tag chip -> verify search text updates & toggles off cleanly
    quickTagFurniture->click();
    QApplication::processEvents();
    auto *mpSearchEdit = window.findChild<QLineEdit *>("marketplaceSearchEdit");
    if (!mpSearchEdit || mpSearchEdit->text() != QStringLiteral("furniture"))
        return failStage2("Clicking quickTag_furniture did not populate search bar");
    quickTagFurniture->click();
    QApplication::processEvents();
    if (!mpSearchEdit->text().isEmpty())
        return failStage2("Clicking active quickTag_furniture did not clear search bar");

    // Verify Load More appends page 2 cleanly via mock transport
    if (!waitUntilS2([&] { return mpPage->visibleCardCount() >= 2; }, 3000)) {
        const auto st = mpPage->service().providerState(ProviderId::Mcpedl);
        return failStage2(QString("Default MCPEDL catalog did not reload after clearing quickTag_furniture (visible=%1 filtered=%2 search='%3' state=%4 total=%5 upstream=%6 msg='%7' busy=%8)")
            .arg(mpPage->visibleCardCount())
            .arg(mpPage->filteredListings().size())
            .arg(mpSearchEdit->text())
            .arg(static_cast<int>(st.status))
            .arg(st.totalCount)
            .arg(st.upstreamTotalCount)
            .arg(st.message)
            .arg(mpPage->busy() ? 1 : 0));
    }
    loadMoreBtn->click();
    if (!waitUntilS2([&] { return mpPage->visibleCardCount() >= 3; }, 3000))
        return failStage2(QString("Load More did not append MCPEDL page 2 card (visible=%1)").arg(mpPage->visibleCardCount()));

    // PlayFab Minecraft Marketplace setup panel -> Test Connection -> Save Token -> Import Center handoff
    auto *pfPill = window.findChild<QPushButton *>("providerPill_marketplace");
    if (!pfPill)
        return failStage2("Missing providerPill_marketplace");
    pfPill->click();
    QApplication::processEvents();

    auto *pfPanel = window.findChild<QWidget *>("playFabSetupPanel");
    auto *pfTokEdit = window.findChild<QLineEdit *>("playFabTokenEdit");
    auto *pfTestBtn = window.findChild<QPushButton *>("playFabTestBtn");
    auto *pfSaveBtn = window.findChild<QPushButton *>("playFabSaveBtn");
    auto *pfStatus = window.findChild<QLabel *>("playFabTestStatus");
    auto *pfImportBtn = window.findChild<QPushButton *>("playFabImportBtn");
    if (!pfPanel || !pfPanel->isVisibleTo(&window) || !pfTokEdit || !pfTestBtn || !pfSaveBtn || !pfStatus || !pfImportBtn)
        return failStage2("PlayFab Marketplace setup panel controls missing");

    pfTokEdit->setText(QStringLiteral("pf-stage2-test-token"));
    pfTestBtn->click();
    QApplication::processEvents();
    if (!pfStatus->isVisibleTo(&window) || !pfStatus->text().contains(QStringLiteral("Connected")))
        return failStage2("PlayFab Test Connection did not report Connected");
    if (auto *provNotice = window.findChild<QWidget *>("marketplaceProviderNotice"); provNotice && provNotice->isVisibleTo(&window))
        return failStage2("Duplicate provider notice should stay hidden while PlayFab inline setup panel is visible");
    saveShot(QStringLiteral("stage2-marketplace-playfab.png"));

    pfImportBtn->click();
    QApplication::processEvents();
    if (!checkNativeWindowCount("Add-on Manager from PlayFab"))
        return failStage2("Window flash when opening Add-on Manager from PlayFab Marketplace");
    if (!window.findChild<QPlainTextEdit *>("importReviewDetails")
        || !window.findChild<QPushButton *>("rollbackLastImport"))
        return failStage2("Add-on Manager did not open cleanly from Marketplace handoff");
    saveShot(QStringLiteral("stage2-addon-manager.png"));

    // Content -> Add-ons cards
    window.navigate(Page::Content, QStringLiteral("addons"));
    QApplication::processEvents();
    waitUntilS2([] { return false; }, 120);
    saveShot(QStringLiteral("stage2-addons-cards.png"));

    // Light theme + Arabic RTL desktop screenshots
    if (!screenshotDir.isEmpty()) {
        mpPage->selectProvider({});
        window.light_ = true;
        window.applyAppearance();
        window.navigate(Page::Content, QStringLiteral("marketplace"));
        QApplication::processEvents();
        saveShot(QStringLiteral("stage2-marketplace-light.png"));

        qApp->setLayoutDirection(Qt::RightToLeft);
        window.light_ = false;
        window.applyAppearance();
        window.navigate(Page::Content, QStringLiteral("extensions"));
        QApplication::processEvents();
        saveShot(QStringLiteral("stage2-rtl-arabic.png"));
        qApp->setLayoutDirection(Qt::LeftToRight);
        window.applyAppearance();
    }

    // Rapid section switches
    QElapsedTimer mpTimer;
    mpTimer.start();
    for (const QString &sec : {"marketplace", "addons", "plugins", "extensions"}) {
        window.navigate(Page::Content, sec);
        QApplication::processEvents();
        if (!checkNativeWindowCount(qPrintable("Content/" + sec)))
            return failStage2("Window flash switching to Content/" + sec);
    }
    const qint64 rapidCycleMs = mpTimer.elapsed();
    waitUntilS2([] { return false; }, 80);

    QStringList unexpected;
    for (const auto &inc : guard.incidents()) {
        if (!inc.isDialog && !inc.hadParent)
            unexpected << QStringLiteral("%1(%2:%3)").arg(inc.className, inc.objectName, inc.eventName);
    }
    if (!unexpected.isEmpty())
        return failStage2("Unexpected top-level Qt windows: " + unexpected.join(" | "));

    std::fprintf(stderr,
        "Stage 2 metrics: compatibilityChecks=24, extensions=7, filter10kMs=%lld, extOpenMs=%lld, rapidCycleMs=%lld, rssMiB=%llu, unexpectedQtWindows=%d, maxWin32Windows=%d\n",
        static_cast<long long>(filter10kMs),
        static_cast<long long>(extOpenMs),
        static_cast<long long>(rapidCycleMs),
        static_cast<unsigned long long>(currentProcessRssMiB()),
        int(unexpected.size()),
        maxWin32Windows);
    return 0;
}
