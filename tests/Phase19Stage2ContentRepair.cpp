#include "content/BedrockPacks.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ContentTransaction.hpp"
#include "content/ImportReview.hpp"
#include "content/PackageArchive.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "marketplace/MarketplaceProviders.hpp"
#include "marketplace/MarketplaceSecurity.hpp"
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
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <cstdio>
#include <miniz.h>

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

int runPhase19Stage2ContentRepair()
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
    }

    const QString serverDir = temp.filePath("srv-stage2");
    QDir().mkpath(serverDir);
    QDir().mkpath(QDir(serverDir).filePath("behavior_packs"));
    QDir().mkpath(QDir(serverDir).filePath("resource_packs"));
    QDir().mkpath(QDir(serverDir).filePath("plugins"));
    const QString worldDir = QDir(serverDir).filePath("worlds/FixtureWorld/db");
    QDir().mkpath(worldDir);
    content::saveBytes(QDir(serverDir).filePath("worlds/FixtureWorld/level.dat"), "BDFW");
    content::saveBytes(QDir(worldDir).filePath("CURRENT"), "MANIFEST-000001\n");
    content::saveBytes(QDir(serverDir).filePath("server.properties"),
                       "server-name=Stage 2 Fixture\nlevel-name=FixtureWorld\n");

    ServerDefinition endstoneSrv;
    endstoneSrv.name = "Stage 2 Endstone";
    endstoneSrv.directory = serverDir;
    endstoneSrv.executable = QCoreApplication::applicationFilePath();
    endstoneSrv.workingDirectory = serverDir;
    endstoneSrv.minecraft = "1.26.70.3";
    endstoneSrv.endstone = "0.11.17";

    // --- PART 1: 10 Real-World Compatibility & Repair Scenarios ---

    // 1. Older compatible behavior pack (1.20.0) on BDS 1.26.70.3
    {
        if (content::engineVersion("Bedrock >= v1.20.x").isNull())
            return failStage2("engineVersion failed to normalize 'Bedrock >= v1.20.x'");
        if (!content::engineVersion("Java 26.4").isNull())
            return failStage2("engineVersion unexpectedly accepted Java Edition string");

        const QString oldPack = temp.filePath("old-bp.mcpack");
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!zipEntries(oldPack, {{"manifest.json", packManifestBytes("Older BP", uuid, "data", QJsonArray{1, 20, 0})}}))
            return failStage2("Could not write old-bp.mcpack");
        const auto imp = content::inspectPacks(oldPack, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Older 1.20.0 behavior pack was wrongly rejected on 1.26.70.3");
        if (content::packStatus(imp.packs.first()) != QStringLiteral("Checks Passed"))
            return failStage2("Older 1.20.0 behavior pack status was not Checks Passed: " + content::packStatus(imp.packs.first()));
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
            return failStage2("Recent Bedrock add-on was not marked Compatible: " + res.reason);
    }

    // 3. Legacy format_version: 1 + string semver + resource pack without min_engine_version
    {
        const QString rpZip = temp.filePath("legacy-rp.mcpack");
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!zipEntries(rpZip, {{"manifest.json",
                packManifestBytes("Legacy RP", uuid, "resources", QJsonValue(), QStringLiteral("1.2.3-beta"), 1)}}))
            return failStage2("Could not write legacy-rp.mcpack");
        const auto imp = content::inspectPacks(rpZip, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Legacy format_version 1 / string version RP was rejected");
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
            return failStage2("Could not create combo.mcaddon");
        const auto imp = content::inspectPacks(addonPath, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 2
            || !content::packUsable(imp.packs[0]) || !content::packUsable(imp.packs[1]))
            return failStage2("Combined BP+RP .mcaddon failed inspection");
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
            return failStage2("Could not create script-beta.mcpack");
        const auto imp = content::inspectPacks(scriptPack, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Script API -beta pack was marked non-usable");
        if (content::packStatus(imp.packs.first()) != QStringLiteral("Requires Experimental"))
            return failStage2("Script API -beta pack status mismatch: " + content::packStatus(imp.packs.first()));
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
            return failStage2("Older CurseForge Bedrock add-on expected NotTestedOnVersion+installable, got: " + res.badgeText);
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
            return failStage2("Explicit maxBedrockVersion < server was not marked Incompatible");

        const QString missZip = temp.filePath("missing-dep.mcpack");
        const QString missingUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray deps{QJsonObject{{"uuid", missingUuid}, {"version", QJsonArray{1, 0, 0}}}};
        if (!zipEntries(missZip, {{"manifest.json", packManifestBytes("Missing Dep BP", QUuid::createUuid().toString(QUuid::WithoutBraces), "data", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2, deps)}}))
            return failStage2("Could not write missing-dep.mcpack");
        const auto imp = content::inspectPacks(missZip, endstoneSrv);
        if (imp.packs.size() != 1 || content::packUsable(imp.packs.first()))
            return failStage2("Pack with missing dependency was incorrectly usable");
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
            return failStage2("LeviLamina mod was NOT blocked for Endstone server");
    }

    // 9. Corrupt JSON manifest & protected contents.json rejection
    {
        const QString corruptZip = temp.filePath("corrupt.mcpack");
        if (!zipEntries(corruptZip, {{"manifest.json", "{invalid-json"}}))
            return failStage2("Could not write corrupt.mcpack");
        const auto imp = content::inspectPacks(corruptZip, endstoneSrv);
        if (imp.packs.size() != 1 || content::packUsable(imp.packs.first()))
            return failStage2("Corrupt manifest.json was accepted");

        const QString drmZip = temp.filePath("drm.mcaddon");
        if (!zipEntries(drmZip, {{"contents.json", "{}"}}))
            return failStage2("Could not write drm.mcaddon");
        const auto drmRev = content::inspectImport(drmZip, endstoneSrv);
        if (drmRev.error.isEmpty())
            return failStage2("Protected contents.json archive was not rejected");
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
            return failStage2("Unpacked folder inspectImport failed: " + rev.error);

        const QString applyErr = content::applyImport(rev, endstoneSrv, "FixtureWorld");
        if (!applyErr.isEmpty())
            return failStage2("Unpacked folder applyImport + world activation failed: " + applyErr);

        const auto activePacks = content::worldPacks(serverDir, "FixtureWorld");
        if (activePacks.behavior.size() != 1)
            return failStage2("Imported folder pack was not activated on FixtureWorld");

        const QString rbErr = content::Transaction::rollbackLatest(serverDir);
        if (!rbErr.isEmpty())
            return failStage2("Transaction::rollbackLatest failed: " + rbErr);

        const auto afterRollback = content::worldPacks(serverDir, "FixtureWorld");
        if (!afterRollback.behavior.isEmpty() || !content::installedPacks(endstoneSrv).isEmpty())
            return failStage2("Rollback did not cleanly restore FixtureWorld and remove installed pack");
    }

    // --- PART 2: ExtensionRegistry & UI Storefront + TopLevelWindowGuard / Win32 Check ---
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
        if (ExtensionRegistry::evaluateState(ExtensionId::Mcpedl).health != ExtensionHealth::ExternalPortal)
            return failStage2("MCPEDL did not report ExternalPortal");
        if (ExtensionRegistry::repair(ExtensionId::AddonManager).isEmpty()
            || ExtensionRegistry::diagnosticsReport(ExtensionId::CurseForge).isEmpty())
            return failStage2("Extension repair/diagnostics produced empty output");
    }

    const QString dataDir = temp.filePath("mgr-data");
    QDir().mkpath(dataDir);
    ServerManager initMgr(dataDir);
    const QString storeErr = initMgr.store(endstoneSrv, &endstoneSrv.id);
    if (!storeErr.isEmpty())
        return failStage2("Could not store fixture server in ServerManager: " + storeErr);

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
    TopLevelWindowGuard guard;
    guard.allow(&window);
    guard.setAllowDialogs(false);
    guard.attach(qApp);
    window.show();
    QApplication::processEvents();
    if (!checkNativeWindowCount("Stage2 MainWindow::show"))
        return failStage2("Multiple Win32 top-level windows on MainWindow::show");

    // Verify Content -> Extensions renders all 7 extension cards
    window.navigate(Page::Content, QStringLiteral("extensions"));
    QApplication::processEvents();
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

    // Open CurseForge extension -> inline CurseForge key panel shown -> save key -> panel hides
    auto *openCf = window.findChild<QPushButton *>("openExtension_curseforge");
    if (!openCf)
        return failStage2("Missing openExtension_curseforge button");
    openCf->click();
    QApplication::processEvents();
    if (!checkNativeWindowCount("Marketplace/CurseForge"))
        return failStage2("Window flash on CurseForge open");

    auto *cfPanel = window.findChild<QWidget *>("curseForgeSetupPanel");
    auto *cfKeyEdit = window.findChild<QLineEdit *>("curseForgeInlineApiKeyEdit");
    auto *cfSaveBtn = window.findChild<QPushButton *>("curseForgeSaveKeyBtn");
    if (!cfPanel || !cfPanel->isVisibleTo(&window) || !cfKeyEdit || !cfSaveBtn)
        return failStage2("CurseForge inline API key setup panel did not become visible");

    cfKeyEdit->setText(QStringLiteral("cf-stage2-test-token"));
    cfSaveBtn->click();
    QApplication::processEvents();
    if (cfPanel->isVisibleTo(&window))
        return failStage2("CurseForge setup panel stayed visible after saving key");

    auto *mpPage = dynamic_cast<MarketplacePage *>(window.findChild<QWidget *>("marketplacePage"));
    if (!mpPage || mpPage->service().loadConfig().curseForgeApiKey != QStringLiteral("cf-stage2-test-token"))
        return failStage2("Saved CurseForge API key was not persisted");

    // Click MCPEDL provider pill -> externalPortalPanel visible -> click Open Add-on Manager
    auto *mcpedlPill = window.findChild<QPushButton *>("providerPill_mcpedl");
    if (!mcpedlPill)
        return failStage2("Missing providerPill_mcpedl");
    mcpedlPill->click();
    QApplication::processEvents();
    auto *portalPanel = window.findChild<QWidget *>("externalPortalPanel");
    auto *portalImportBtn = window.findChild<QPushButton *>("externalPortalImportBtn");
    if (!portalPanel || !portalPanel->isVisibleTo(&window) || !portalImportBtn)
        return failStage2("MCPEDL guided external portal panel did not open");

    portalImportBtn->click();
    QApplication::processEvents();
    if (!checkNativeWindowCount("Add-on Manager from Portal"))
        return failStage2("Window flash when opening Add-on Manager from MCPEDL portal");
    if (!window.findChild<QPlainTextEdit *>("importReviewDetails")
        || !window.findChild<QPushButton *>("rollbackLastImport"))
        return failStage2("Add-on Manager did not open cleanly from external portal handoff");

    // Rapid section switches across Add-ons, Plugins, Marketplace, Extensions
    for (const QString &sec : {"marketplace", "addons", "plugins", "extensions"}) {
        window.navigate(Page::Content, sec);
        QApplication::processEvents();
        if (!checkNativeWindowCount(qPrintable("Content/" + sec)))
            return failStage2("Window flash switching to Content/" + sec);
    }
    waitUntilS2([] { return false; }, 80);

    QStringList unexpected;
    for (const auto &inc : guard.incidents()) {
        if (!inc.isDialog && !inc.hadParent)
            unexpected << QStringLiteral("%1(%2:%3)").arg(inc.className, inc.objectName, inc.eventName);
    }
    if (!unexpected.isEmpty())
        return failStage2("Unexpected top-level Qt windows: " + unexpected.join(" | "));

    std::fprintf(stderr, "Stage 2 metrics: compatibilityChecks=10, extensions=7, unexpectedQtWindows=%d, maxWin32Windows=%d\n",
                 int(unexpected.size()), maxWin32Windows);
    return 0;
}
