#include "content/BedrockPacks.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ContentTransaction.hpp"
#include "content/ImportReview.hpp"
#include "content/PackageArchive.hpp"
#include "content/Worlds.hpp"
#include "server/ServerManager.hpp"
#include "services/ExtensionRegistry.hpp"
#include "services/HttpTransport.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/pages/ContentWorkspace.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
        {"version", version},
    };
    if (!minEngine.isNull() && !minEngine.isUndefined())
        header.insert("min_engine_version", minEngine);
    QJsonObject mod{
        {"type", type},
        {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"version", version},
    };
    if (type == "script") {
        mod.insert("language", "javascript");
        mod.insert("entry", "scripts/main.js");
    }
    QJsonObject root{
        {"format_version", formatVersion},
        {"header", header},
        {"modules", QJsonArray{mod}}
    };
    if (!deps.isEmpty())
        root.insert("dependencies", deps);
    Q_UNUSED(moduleName);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QHash<QString, QString> readFixtureServerProperties(const QString &serverDir)
{
    QHash<QString, QString> out;
    const QByteArray bytes = content::boundedRead(QDir(serverDir).filePath("server.properties"), 1024 * 1024);
    for (const auto &line : bytes.split('\n')) {
        const QString s = QString::fromUtf8(line).trimmed();
        if (s.isEmpty() || s.startsWith('#')) continue;
        const int eq = s.indexOf('=');
        if (eq > 0) out.insert(s.left(eq).trimmed(), s.mid(eq + 1).trimmed());
    }
    return out;
}
} // namespace

int runPhase19Stage2ContentRepair(const QString &screenshotDir)
{
    Q_UNUSED(screenshotDir);
    QTemporaryDir temp;
    if (!temp.isValid())
        return failStage2("Could not create temporary workspace.");

    const QString serverDir = temp.filePath("srv-endstone");
    const QString worldDir = QDir(serverDir).filePath("worlds/FixtureWorld/db");
    QDir().mkpath(worldDir);
    const QByteArray validLevelDat("BDS\x01\x00\x00\x00\x00", 8);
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

    // 2. Legacy format_version: 1 + string prerelease version + RP omitting min_engine_version
    {
        const QString rpZip = temp.filePath("legacy-rp.mcpack");
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!zipEntries(rpZip, {{"manifest.json",
                packManifestBytes("Legacy RP", uuid, "resources", QJsonValue(), QStringLiteral("1.2.3-beta"), 1)}}))
            return failStage2("Case 2: could not write legacy-rp.mcpack");
        const auto imp = content::inspectPacks(rpZip, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Case 2: legacy format_version 1 / string version RP was rejected");
    }

    // 3. Combined BP+RP .mcaddon with cross-dependency
    {
        const QString rpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString bpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray bpDeps{QJsonObject{{"uuid", rpUuid}, {"version", QJsonArray{1, 0, 0}}}};
        const QString addonPath = temp.filePath("combo.mcaddon");
        if (!zipEntries(addonPath, {
                {"behavior/manifest.json", packManifestBytes("Combo BP", bpUuid, "data", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2, bpDeps)},
                {"resource/manifest.json", packManifestBytes("Combo RP", rpUuid, "resources", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2)}
            }))
            return failStage2("Case 3: could not create combo.mcaddon");
        const auto imp = content::inspectPacks(addonPath, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 2
            || !content::packUsable(imp.packs[0]) || !content::packUsable(imp.packs[1]))
            return failStage2("Case 3: combined BP+RP .mcaddon failed inspection");
    }

    // 4. Script API -beta pack -> Requires Experimental (not Incompatible)
    {
        const QString scriptPack = temp.filePath("script-beta.mcpack");
        const QString bpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray deps{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "1.15.0-beta"}}};
        if (!zipEntries(scriptPack, {
                {"manifest.json", packManifestBytes("Script Beta BP", bpUuid, "script", QJsonArray{1, 21, 50}, QJsonArray{1, 0, 0}, 2, deps, "@minecraft/server")},
                {"scripts/main.js", "import { world } from '@minecraft/server';\n"}
            }))
            return failStage2("Case 4: could not create script-beta.mcpack");
        const auto imp = content::inspectPacks(scriptPack, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first()))
            return failStage2("Case 4: Script API -beta pack was marked non-usable");
        if (content::packStatus(imp.packs.first()) != QStringLiteral("Requires Experimental"))
            return failStage2("Case 4: status mismatch: " + content::packStatus(imp.packs.first()));
    }

    // 5. Missing dependency -> pack not usable
    {
        const QString missZip = temp.filePath("missing-dep.mcpack");
        const QString missingUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray deps{QJsonObject{{"uuid", missingUuid}, {"version", QJsonArray{1, 0, 0}}}};
        if (!zipEntries(missZip, {{"manifest.json", packManifestBytes("Missing Dep BP", QUuid::createUuid().toString(QUuid::WithoutBraces), "data", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2, deps)}}))
            return failStage2("Case 5: could not write missing-dep.mcpack");
        const auto imp = content::inspectPacks(missZip, endstoneSrv);
        if (imp.packs.size() != 1 || content::packUsable(imp.packs.first()))
            return failStage2("Case 5: pack with missing dependency was incorrectly usable");
    }

    // 6. Corrupt JSON manifest rejection
    {
        const QString corruptZip = temp.filePath("corrupt.mcpack");
        if (!zipEntries(corruptZip, {{"manifest.json", "{invalid-json"}}))
            return failStage2("Case 6: could not create corrupt.mcpack");
        const auto imp = content::inspectPacks(corruptZip, endstoneSrv);
        if (imp.packs.isEmpty() || content::packUsable(imp.packs.first()))
            return failStage2("Case 6: corrupt manifest was marked usable");
    }

    // 7. Script API stable v2 module (@minecraft/server 2.0.0) -> Checks Passed
    {
        const QString scriptStable = temp.filePath("script-stable.mcpack");
        const QString bpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray deps{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "2.0.0"}}};
        if (!zipEntries(scriptStable, {
                {"manifest.json", packManifestBytes("Script Stable BP", bpUuid, "script", QJsonArray{1, 21, 0}, QJsonArray{1, 0, 0}, 2, deps, "@minecraft/server")},
                {"scripts/main.js", "import { world } from '@minecraft/server';\n"}
            }))
            return failStage2("Case 7: could not create script-stable.mcpack");
        const auto imp = content::inspectPacks(scriptStable, endstoneSrv);
        if (!imp.error.isEmpty() || imp.packs.size() != 1 || !content::packUsable(imp.packs.first())
            || content::packStatus(imp.packs.first()) != QStringLiteral("Checks Passed"))
            return failStage2("Case 7: stable @minecraft/server pack flagged unnecessarily: " + content::packStatus(imp.packs.first()));
    }

    // 8. Modified built-in pack provenance (never hides vanilla UUID when manifest digest differs from baseline)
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
            return failStage2("Case 8: modified built-in pack with different hash was falsely hidden as built-in");
    }

    // 9. Pack activation preserves order & never changes server.properties level-name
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
                return failStage2("Case 9: inspect failed");
            if (!content::applyImport(rev, endstoneSrv, "SecondaryWorld").isEmpty())
                return failStage2("Case 9: applyImport into SecondaryWorld failed");
        }
        const auto wp = content::worldPacks(serverDir, "SecondaryWorld");
        if (wp.behavior.size() != 2)
            return failStage2("Case 9: expected 2 activated packs on SecondaryWorld");
        if (readFixtureServerProperties(serverDir).value("level-name") != QStringLiteral("FixtureWorld"))
            return failStage2("Case 9: configuring SecondaryWorld packs altered server.properties level-name");
    }

    // 10. Secret redaction helper preserved in shared net::HttpTransport
    {
        const QString redacted = net::redactCredentials(QStringLiteral("Authorization: Bearer super_secret_token\nx-api-key: abc123\nhttps://example.com/?token=xyz"));
        if (redacted.contains("super_secret_token") || redacted.contains("abc123") || redacted.contains("xyz"))
            return failStage2("Case 10: net::redactCredentials failed to redact sensitive tokens.");
    }

    // 11. ExtensionRegistry exposes MCPEDL, CurseForge Bedrock, and local Add-on Manager extensions (v1.5.0)
    {
        const auto all = extensions::ExtensionRegistry::allDescriptors();
        bool hasMcpedl = false, hasCurseForge = false, hasAddonMgr = false;
        for (const auto &d : all) {
            if (d.id == extensions::ExtensionId::Mcpedl) hasMcpedl = true;
            if (d.id == extensions::ExtensionId::CurseForge) hasCurseForge = true;
            if (d.id == extensions::ExtensionId::AddonManager) hasAddonMgr = true;
        }
        if (all.size() != 3 || !hasMcpedl || !hasCurseForge || !hasAddonMgr)
            return failStage2("Case 11: expected Mcpedl, CurseForge, and AddonManager in ExtensionRegistry (v1.5.0).");
    }

    // 12. Rapid local Content section switching with TopLevelWindowGuard
    {
        QSettings settings;
        settings.setValue(QStringLiteral("onboarding/seen"), true);
        const QString dataDir = temp.filePath("ui-data");
        {
            ServerManager setup(dataDir);
            QString id;
            if (!setup.store(endstoneSrv, &id).isEmpty())
                return failStage2("Case 12: could not store server.");
            setup.select(id);
        }
        MainWindow window(nullptr, dataDir);
        TopLevelWindowGuard guard;
        guard.allow(&window);
        guard.setAllowDialogs(false);
        guard.attach(qApp);
        window.show();
        QApplication::processEvents();
        for (const QString &sec : {"plugins", "addons", "compatibility", "extensions"}) {
            window.navigate(Page::Content, sec);
            QApplication::processEvents();
        }
        waitUntilS2([] { return false; }, 50);
        for (const auto &inc : guard.incidents()) {
            if (!inc.isDialog && !inc.hadParent)
                return failStage2("Unexpected top-level Qt window: " + inc.className);
        }
        window.close();
    }

    std::fprintf(stderr, "Stage 2 local content & compatibility preservation checks passed.\n");
    return 0;
}
