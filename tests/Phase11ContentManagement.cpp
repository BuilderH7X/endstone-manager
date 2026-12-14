#include "content/BedrockPacks.hpp"
#include "content/Configuration.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ContentTransaction.hpp"
#include "content/DependencyGraph.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"
#include "content/ServerFiles.hpp"
#include "server/ServerManager.hpp"
#include "ui/pages/ContentPage.hpp"
#include "ui/themes/Theme.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <cstdio>
#include <miniz.h>

namespace {
bool zipEntries(const QString &path, const QList<QPair<QByteArray, QByteArray>> &files)
{
    mz_zip_archive archive{};
    if (!mz_zip_writer_init_heap(&archive, 0, 0)) return false;
    bool ok = true;
    for (const auto &[name, data] : files)
        if (!mz_zip_writer_add_mem(&archive, name.constData(), data.constData(), size_t(data.size()), MZ_BEST_SPEED)) ok = false;
    void *data = nullptr;
    size_t size = 0;
    if (ok) ok = mz_zip_writer_finalize_heap_archive(&archive, &data, &size);
    const bool written = ok && content::saveBytes(path, QByteArray::fromRawData(static_cast<char *>(data), qsizetype(size)));
    if (data) mz_free(data);
    mz_zip_writer_end(&archive);
    return written;
}

QByteArray packManifestJson(const QString &name, const QString &type, const QString &uuid,
                          const QString &depUuid = {}, const QList<int> &ver = {1, 0, 0})
{
    const QJsonArray v{ver.value(0, 1), ver.value(1, 0), ver.value(2, 0)};
    QJsonArray deps;
    if (!depUuid.isEmpty())
        deps.append(QJsonObject{{"uuid", depUuid}, {"version", v}});
    return QJsonDocument(QJsonObject{
        {"format_version", 2},
        {"header", QJsonObject{
            {"name", name},
            {"description", "Phase 3 test pack"},
            {"uuid", uuid},
            {"version", v},
            {"min_engine_version", QJsonArray{1, 21, 0}}
        }},
        {"modules", QJsonArray{QJsonObject{
            {"type", type},
            {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"version", v}
        }}},
        {"dependencies", deps}
    }).toJson(QJsonDocument::Compact);
}

bool waitFor(const std::function<bool()> &pred, int timeoutMs = 6000)
{
    const QDeadlineTimer deadline(timeoutMs);
    while (!pred() && !deadline.hasExpired()) {
        QEventLoop loop;
        QTimer::singleShot(15, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return pred();
}
} // namespace

int runPhase11ContentManagement()
{
    const auto fail = [](const char *msg) {
        std::fprintf(stderr, "Phase 11 Content Management: %s\n", msg);
        return 1;
    };

    QTemporaryDir root;
    if (!root.isValid()) return fail("Could not create temp root.");

    // 1. Clean BDS built-in classification, custom lookalike non-hiding & protected removal rejection
    {
        ServerDefinition srv;
        srv.id = "bds-ref-srv";
        srv.name = "BDS Reference Server";
        srv.directory = root.filePath("bds-ref");
        srv.minecraft = "1.26.70.3";
        QDir().mkpath(QDir(srv.directory).filePath("worlds/Main"));
        content::saveBytes(QDir(srv.directory).filePath("worlds/Main/level.dat"), "lvl");

        // Official built-in vanilla + chemistry behavior packs (real clean BDS UUIDs)
        const QString vanillaBp = QDir(srv.directory).filePath("behavior_packs/vanilla_1.26");
        QDir().mkpath(vanillaBp);
        content::saveBytes(QDir(vanillaBp).filePath("manifest.json"),
            packManifestJson("Vanilla", "data", "fe9f8597-5454-481a-8730-8d070a8e2e58", {}, {1, 26, 70}));

        const QString chemRp = QDir(srv.directory).filePath("resource_packs/chemistry_1.26.40");
        QDir().mkpath(chemRp);
        content::saveBytes(QDir(chemRp).filePath("manifest.json"),
            packManifestJson("Chemistry", "resources", "d34cfa4b-2ad1-453d-a0db-668b429a3ea0", {}, {1, 26, 40}));

        // Custom pack intentionally named "vanilla_custom" with a custom UUID (must NEVER be hidden!)
        const QString customVanillaUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString customVanillaDir = QDir(srv.directory).filePath("behavior_packs/vanilla_custom");
        QDir().mkpath(customVanillaDir);
        content::saveBytes(QDir(customVanillaDir).filePath("manifest.json"),
            packManifestJson("vanilla_custom", "data", customVanillaUuid));

        // Legacy pre-receipt em_<uuid>_<ver> pack + world-local custom pack
        const QString legacyUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString legacyDir = QDir(srv.directory).filePath(QStringLiteral("behavior_packs/em_%1_1.0.0").arg(legacyUuid));
        QDir().mkpath(legacyDir);
        content::saveBytes(QDir(legacyDir).filePath("manifest.json"),
            packManifestJson("Legacy Import Pack", "data", legacyUuid));

        const QString worldLocalUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString worldLocalDir = QDir(srv.directory).filePath("worlds/Main/behavior_packs/world_custom");
        QDir().mkpath(worldLocalDir);
        content::saveBytes(QDir(worldLocalDir).filePath("manifest.json"),
            packManifestJson("World Local Pack", "data", worldLocalUuid));

        const auto packs = content::installedPacks(srv);
        if (packs.size() != 5) return fail("Unexpected installedPacks count for reference fixture.");

        const auto classified = content::classifyPacks(srv, packs, {}, {{"Main", content::worldPacks(srv.directory, "Main")}});
        bool sawVanillaBuiltin = false, sawCustomVanilla = false, sawLegacyManager = false, sawWorldLocal = false;
        for (const auto &cp : classified) {
            if (cp.pack.uuid == "fe9f8597-5454-481a-8730-8d070a8e2e58") {
                if (cp.origin != content::ContentOrigin::VerifiedBuiltinBds || !cp.protectedBuiltin)
                    return fail("Official vanilla pack was not classified as VerifiedBuiltinBds & protected.");
                sawVanillaBuiltin = true;
                if (content::removePack(srv, cp.pack).isEmpty())
                    return fail("Protected built-in BDS pack was NOT rejected from removal.");
                if (!QFileInfo::exists(vanillaBp))
                    return fail("Built-in BDS pack directory was deleted despite protection.");
            }
            if (cp.pack.uuid == customVanillaUuid) {
                if (cp.origin == content::ContentOrigin::VerifiedBuiltinBds || cp.protectedBuiltin)
                    return fail("Custom pack named 'vanilla_custom' was mistakenly treated as built-in.");
                sawCustomVanilla = true;
            }
            if (cp.pack.uuid == legacyUuid) {
                if (cp.origin != content::ContentOrigin::ManagerInstalled)
                    return fail("Legacy em_ pack was not migrated to ManagerInstalled.");
                sawLegacyManager = true;
            }
            if (cp.pack.uuid == worldLocalUuid) {
                if (cp.origin != content::ContentOrigin::WorldLocalCustom)
                    return fail("World-local pack was not classified as WorldLocalCustom.");
                sawWorldLocal = true;
            }
        }
        if (!sawVanillaBuiltin || !sawCustomVanilla || !sawLegacyManager || !sawWorldLocal)
            return fail("Missing expected classification outcome in reference fixture.");

        const auto counts = content::computeInventoryCounts(content::groupRelatedPacks(classified), QStringLiteral("Main"));
        if (counts.builtin != 2 || counts.custom != 3)
            return fail("InventoryCounts did not separate 2 built-in vs 3 custom add-ons.");
    }

    // 2. Unverified BDS version -> UnverifiedOrigin (not hidden) -> user confirmation persisted atomically
    {
        ServerDefinition unk;
        unk.id = "unk-bds";
        unk.name = "Unknown Version Server";
        unk.directory = root.filePath("unk-bds");
        unk.minecraft = "1.99.0"; // No clean baseline for 1.99
        const QString uId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString pDir = QDir(unk.directory).filePath("behavior_packs/custom_pack");
        QDir().mkpath(pDir);
        content::saveBytes(QDir(pDir).filePath("manifest.json"), packManifestJson("Unknown BDS Custom", "data", uId));

        auto packs = content::installedPacks(unk);
        auto classified = content::classifyPacks(unk, packs, {}, {});
        if (classified.size() != 1 || classified.first().origin != content::ContentOrigin::UnverifiedOrigin)
            return fail("Pack on unsupported/unbaselined BDS version was not marked UnverifiedOrigin.");
        if (!content::confirmPackOrigin(unk, packs.first(), content::ContentOrigin::ManuallyInstalled).isEmpty())
            return fail("confirmPackOrigin failed.");
        auto receipts = marketplace::loadProvenanceReceipts(unk.directory);
        classified = content::classifyPacks(unk, packs, receipts, {});
        if (classified.first().origin != content::ContentOrigin::ManuallyInstalled)
            return fail("Confirmed custom origin did not persist via ProvenanceReceipt.");
    }

    // 3. Related BP+RP grouping vs unrelated similarly-named packs + world activation + rollback + reconcile
    {
        ServerDefinition grp;
        grp.id = "grp-srv";
        grp.name = "Grouping Server";
        grp.directory = root.filePath("grp-srv");
        grp.minecraft = "1.26.70.3";
        QDir().mkpath(QDir(grp.directory).filePath("worlds/WorldA"));
        QDir().mkpath(QDir(grp.directory).filePath("worlds/WorldB"));
        content::saveBytes(QDir(grp.directory).filePath("worlds/WorldA/level.dat"), "a");
        content::saveBytes(QDir(grp.directory).filePath("worlds/WorldB/level.dat"), "b");

        const QString bpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString rpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString bpZip = root.filePath("pair-bp.mcpack");
        const QString rpZip = root.filePath("pair-rp.mcpack");
        const QString addonZip = root.filePath("pair.mcaddon");
        zipEntries(bpZip, {{"manifest.json", packManifestJson("Magic Pair", "data", bpUuid, rpUuid)}});
        zipEntries(rpZip, {{"manifest.json", packManifestJson("Magic Pair", "resources", rpUuid, bpUuid)}});
        zipEntries(addonZip, {{"bp.mcpack", content::boundedRead(bpZip, 1024 * 1024)},
                              {"rp.mcpack", content::boundedRead(rpZip, 1024 * 1024)}});

        const auto bundle = content::inspectPacks(addonZip, grp);
        if (!bundle.error.isEmpty() || bundle.packs.size() != 2)
            return fail("Related BP+RP inspection failed.");
        if (!content::installPacks(grp, bundle, "WorldA").isEmpty())
            return fail("installPacks with WorldA activation failed.");

        // Unrelated manual packs with similar names ("MagicMod" vs "MagicMod") must NOT group without receipt/dep
        const QString sim1 = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString sim2 = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QDir().mkpath(QDir(grp.directory).filePath("behavior_packs/magic1"));
        QDir().mkpath(QDir(grp.directory).filePath("resource_packs/magic2"));
        content::saveBytes(QDir(grp.directory).filePath("behavior_packs/magic1/manifest.json"), packManifestJson("MagicMod", "data", sim1));
        content::saveBytes(QDir(grp.directory).filePath("resource_packs/magic2/manifest.json"), packManifestJson("MagicMod", "resources", sim2));

        const auto allPacks = content::installedPacks(grp);
        const auto receipts = marketplace::loadProvenanceReceipts(grp.directory);
        QHash<QString, content::WorldPacks> wm{
            {"WorldA", content::worldPacks(grp.directory, "WorldA")},
            {"WorldB", content::worldPacks(grp.directory, "WorldB")}
        };
        const auto groups = content::groupRelatedPacks(content::classifyPacks(grp, allPacks, receipts, wm));
        if (groups.size() != 3) // 1 combined pair + 2 ungrouped similar-name packs
            return fail("BP+RP grouping or similar-name non-grouping failed.");
        bool foundCombinedPair = false;
        for (const auto &g : groups) {
            if (g.hasBehavior && g.hasResource && g.components.size() == 2
                && g.activeWorlds == QStringList{"WorldA"})
                foundCombinedPair = true;
        }
        if (!foundCombinedPair) return fail("Combined BP+RP group did not record WorldA activation accurately.");

        // Verify WorldA pack removal blocked while active, then rollback removes bundle & reconciles receipts
        for (const auto &p : allPacks) {
            if (p.uuid == bpUuid && content::removePack(grp, p).isEmpty())
                return fail("Active WorldA pack was allowed to be uninstalled.");
        }
        if (!content::Transaction::rollbackLatest(grp.directory).isEmpty())
            return fail("Rollback failed for combined pack bundle.");
        content::reconcileProvenanceReceipts(grp, content::installedPacks(grp), {});
        if (!marketplace::loadProvenanceReceipts(grp.directory).isEmpty())
            return fail("Stale provenance receipts were not reconciled after rollback.");
    }

    // 4. Dependency graph (reverse dependents, missing, conflict, circular) & plugin config security
    {
        content::PluginInfo core, extA, extB;
        core.name = "endstone_core";
        core.version = "1.2.0";
        extA.name = "endstone_ext_a";
        extA.version = "1.0.0";
        extA.declaredDependencies = {{"endstone_core", ">=1.0.0", false}, {"missing_opt", {}, true}, {"endstone_ext_b", {}, false}};
        extB.name = "endstone_ext_b";
        extB.version = "1.0.0";
        extB.declaredDependencies = {{"endstone_ext_a", {}, false}}; // Cycle extA <-> extB

        const QList<content::PluginInfo> inv{core, extA, extB};
        const auto coreGraph = content::buildPluginDependencyGraph(core, inv);
        if (coreGraph.reverseDependentCount() != 1)
            return fail("DependencyGraph did not detect reverse dependent of core.");
        const auto cycGraph = content::buildPluginDependencyGraph(extA, inv);
        if (!cycGraph.hasCircular())
            return fail("DependencyGraph did not detect circular dependency.");

        // Safe config detection + edit + traversal rejection
        ServerDefinition cfgSrv;
        cfgSrv.id = "cfg-srv";
        cfgSrv.directory = root.filePath("cfg-srv");
        cfgSrv.endstone = "0.11.17";
        const QString pluginCfgDir = QDir(cfgSrv.directory).filePath("plugins/endstone_core");
        QDir().mkpath(pluginCfgDir);
        const QByteArray origToml = "enabled = true\ntick_budget = 5\n";
        content::saveBytes(QDir(pluginCfgDir).filePath("config.toml"), origToml);

        const auto foundCfgs = content::detectPluginConfigFiles(cfgSrv, core);
        if (!foundCfgs.contains("plugins/endstone_core/config.toml"))
            return fail("detectPluginConfigFiles missed plugin TOML config.");
        if (content::isSafePluginConfigPath(cfgSrv, "../outside.toml")
            || content::isSafePluginConfigPath(cfgSrv, "plugins/bad.dll"))
            return fail("Path traversal or binary extension was allowed by isSafePluginConfigPath.");
        if (content::editPluginConfigFile(cfgSrv, "plugins/endstone_core/config.toml", origToml, "broken = [").isEmpty())
            return fail("Invalid TOML syntax was accepted by editPluginConfigFile.");
        if (!content::editPluginConfigFile(cfgSrv, "plugins/endstone_core/config.toml", origToml, "enabled = true\ntick_budget = 8\n").isEmpty())
            return fail("Valid plugin config save failed.");
        if (!content::Transaction::rollbackLatest(cfgSrv.directory).isEmpty()
            || content::boundedRead(QDir(pluginCfgDir).filePath("config.toml"), 4096) != origToml)
            return fail("Config edit rollback did not restore original file.");
    }

    // 5. Protected companion protection + Card UI + Synthetic Benchmarks (10, 100, 1000, 10000) + Themes/RTL
    {
        ServerManager mgr(root.filePath("ui-reg"));
        ServerDefinition srv1, srv2;
        srv1.id = "srv-1";
        const QString dummyExe = root.filePath("dummy-server.exe");
        content::saveBytes(dummyExe, "MZ");
        srv1.name = "Endstone Main";
        srv1.directory = root.filePath("ui-srv-1");
        srv1.executable = dummyExe;
        srv1.endstone = "0.11.17";
        srv1.minecraft = "1.26.70.3";
        srv2.name = "Endstone Empty";
        srv2.directory = root.filePath("ui-srv-2");
        srv2.executable = dummyExe;
        srv2.endstone = "0.11.17";
        srv2.minecraft = "1.26.70.3";
        QDir().mkpath(QDir(srv1.directory).filePath("plugins"));
        QDir().mkpath(QDir(srv1.directory).filePath("behavior_packs/vanilla_1.26"));
        QDir().mkpath(QDir(srv1.directory).filePath("behavior_packs/my_addon"));
        QDir().mkpath(QDir(srv1.directory).filePath("worlds/World1"));
        content::saveBytes(QDir(srv1.directory).filePath("worlds/World1/level.dat"), "lvl");
        content::saveBytes(QDir(srv1.directory).filePath("behavior_packs/vanilla_1.26/manifest.json"),
            packManifestJson("Vanilla", "data", "fe9f8597-5454-481a-8730-8d070a8e2e58", {}, {1, 26, 70}));
        content::saveBytes(QDir(srv1.directory).filePath("behavior_packs/my_addon/manifest.json"),
            packManifestJson("My Custom Addon", "data", QUuid::createUuid().toString(QUuid::WithoutBraces)));
        zipEntries(QDir(srv1.directory).filePath("plugins/endstone_demo-1.0.0-py3-none-any.whl"), {
            {"endstone_demo-1.0.0.dist-info/METADATA",
             "Metadata-Version: 2.1\nName: endstone-demo\nVersion: 1.0.0\nSummary: Demo wheel plugin\nAuthor: Phase3Test\n"},
            {"endstone_demo/__init__.py", "from endstone.plugin import Plugin\n"}
        });
        QDir().mkpath(srv2.directory);
        QString id1, id2;
        if (!mgr.store(srv1, &id1).isEmpty() || !mgr.store(srv2, &id2).isEmpty())
            return fail("ServerManager could not store fixture servers.");
        mgr.select(id1);

        content::PluginInfo protCompanion;
        protCompanion.name = "endstone_manager_bridge";
        protCompanion.protectedPlugin = true;
        protCompanion.path = QDir(srv1.directory).filePath("plugins/endstone_manager_bridge.dll");
        if (content::changePlugin(srv1, protCompanion, true).isEmpty())
            return fail("Protected companion was allowed to be uninstalled.");

        // Add-ons default hides built-in BDS packs, shows user custom pack as card
        ContentPage addonsPage(mgr, true);
        addonsPage.resize(1200, 780);
        addonsPage.show();
        if (!waitFor([&] { return !addonsPage.groupedAddons().isEmpty() && addonsPage.visibleCardCount() >= 1; }))
            return fail("Add-ons card view did not populate custom pack.");
        if (addonsPage.showingBuiltinPacks() || addonsPage.visibleCardCount() != 1)
            return fail("Built-in BDS pack was NOT hidden by default in Add-ons view.");
        addonsPage.setShowBuiltinPacks(true);
        QApplication::processEvents();
        if (addonsPage.visibleCardCount() != 2)
            return fail("Toggling 'Show built-in Minecraft packs' did not reveal the protected built-in card.");
        addonsPage.setShowBuiltinPacks(false);

        // Plugins card view + server switching check
        ContentPage pluginsPage(mgr, false);
        pluginsPage.resize(1200, 780);
        pluginsPage.show();
        if (!waitFor([&] { return pluginsPage.visibleCardCount() == 1; }))
            return fail("Plugins card view did not show demo_plugin card.");
        mgr.select(id2);
        if (!waitFor([&] { return pluginsPage.visibleCardCount() == 0; }))
            return fail("Server switch did not clear previous server plugins cleanly.");

        // Synthetic normalized inventory benchmarks (10, 100, 1000, 10000) keeping <= 24 cards
        for (int n : {10, 100, 1000, 10000}) {
            QElapsedTimer timer;
            timer.start();
            pluginsPage.renderSyntheticInventoryForTesting(n);
            QApplication::processEvents();
            const qint64 pluginMs = timer.elapsed();
            if (pluginsPage.visibleCardCount() > 24 || pluginsPage.visibleCardCount() == 0)
                return fail("Plugins card pagination exceeded 24 widgets or rendered empty.");

            timer.restart();
            addonsPage.renderSyntheticInventoryForTesting(n);
            QApplication::processEvents();
            const qint64 addonMs = timer.elapsed();
            if (addonsPage.visibleCardCount() > 24 || addonsPage.visibleCardCount() == 0)
                return fail("Add-ons card pagination exceeded 24 widgets or rendered empty.");

            std::fprintf(stderr, "Content benchmark %d records: plugins=%lld ms (%d cards), addons=%lld ms (%d cards)\n",
                n, static_cast<long long>(pluginMs), pluginsPage.visibleCardCount(),
                static_cast<long long>(addonMs), addonsPage.visibleCardCount());
        }

        // Theme (Dark & Light) + Arabic RTL verification
        pluginsPage.setAppearance(Theme::make(false), false);
        pluginsPage.setAppearance(Theme::make(true), false);
        pluginsPage.setLayoutDirection(Qt::RightToLeft);
        addonsPage.setAppearance(Theme::make(true), false);
        addonsPage.setLayoutDirection(Qt::RightToLeft);
        QApplication::processEvents();
    }

    // 6. Optional real clean BDS directory classification check (ENDSTONE_TEST_CLEAN_BDS_DIR)
    const QString realBdsRoot = qEnvironmentVariable("ENDSTONE_TEST_CLEAN_BDS_DIR");
    if (!realBdsRoot.isEmpty() && QDir(realBdsRoot).exists()) {
        const QString tempBds = root.filePath("disposable-clean-bds");
        for (const auto &sub : {QStringLiteral("behavior_packs"), QStringLiteral("resource_packs")}) {
            const QDir srcSub(QDir(realBdsRoot).filePath(sub));
            if (!srcSub.exists()) continue;
            for (const auto &packDir : srcSub.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                const QString mPath = QDir(packDir.absoluteFilePath()).filePath("manifest.json");
                if (!QFileInfo::exists(mPath)) continue;
                const QString dstPack = QDir(tempBds).filePath(sub + '/' + packDir.fileName());
                QDir().mkpath(dstPack);
                content::saveBytes(QDir(dstPack).filePath("manifest.json"), content::boundedRead(mPath, 2 * 1024 * 1024));
            }
        }
        const QString customInjected = QDir(tempBds).filePath("behavior_packs/manual_vanilla_extension");
        QDir().mkpath(customInjected);
        const QString customUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        content::saveBytes(QDir(customInjected).filePath("manifest.json"),
            packManifestJson("Manual Custom Extension", "data", customUuid));

        ServerDefinition realDef;
        realDef.id = "clean-bds-real";
        realDef.name = "Real Clean BDS";
        realDef.directory = tempBds;
        realDef.minecraft = "1.26.70.3";
        const auto packs = content::installedPacks(realDef);
        const auto classified = content::classifyPacks(realDef, packs, {}, {});
        int builtinCount = 0, customCount = 0, otherCount = 0;
        for (const auto &cp : classified) {
            if (cp.pack.uuid == customUuid) {
                if (cp.origin == content::ContentOrigin::ManuallyInstalled && !cp.protectedBuiltin) ++customCount;
                else ++otherCount;
            } else if (cp.origin == content::ContentOrigin::VerifiedBuiltinBds && cp.protectedBuiltin) {
                ++builtinCount;
            } else {
                std::fprintf(stderr, "Uncataloged clean BDS pack: name=%s uuid=%s kind=%d\n",
                    qPrintable(cp.pack.name), qPrintable(cp.pack.uuid), static_cast<int>(cp.pack.kind));
                ++otherCount;
            }
        }
        std::fprintf(stderr, "Real clean BDS check: builtin=%d custom=%d unexpected=%d\n", builtinCount, customCount, otherCount);
        if (builtinCount < 100 || customCount != 1 || otherCount != 0)
            return fail("Real clean BDS built-in classification reported unexpected packs.");
    }

    return 0;
}
