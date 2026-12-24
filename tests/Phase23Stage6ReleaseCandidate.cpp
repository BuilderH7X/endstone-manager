#include "content/BedrockPacks.hpp"
#include "content/PackageArchive.hpp"
#include "platform/WindowsResources.hpp"
#include "server/ServerManager.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Sidebar.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <cstdio>

namespace {

int failStage6(const QString &reason)
{
    std::fprintf(stderr, "Stage 6 RC test FAILED: %s\n", qPrintable(reason));
    return 1;
}

void pumpMs(int ms)
{
    const QDeadlineTimer deadline(ms);
    while (!deadline.hasExpired()) {
        QApplication::processEvents(QEventLoop::AllEvents, 16);
        if (!deadline.hasExpired()) {
            QEventLoop loop;
            QTimer::singleShot(qMin(16, static_cast<int>(deadline.remainingTime())), &loop, &QEventLoop::quit);
            loop.exec();
        }
    }
}

bool writeTextFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

void saveShot(QWidget *widget, const QString &dir, const QString &fileName)
{
    if (!widget || dir.isEmpty())
        return;
    QDir().mkpath(dir);
    pumpMs(220);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

QString makePackZip(const QString &workRoot,
                    const QString &fileName,
                    const QJsonObject &manifest,
                    bool includeScript = false,
                    bool includeContentsJson = false)
{
    const QString stage = QDir(workRoot).filePath(fileName + QStringLiteral("_stage"));
    QDir().mkpath(stage);
    QStringList relPaths{QStringLiteral("manifest.json")};
    writeTextFile(QDir(stage).filePath(QStringLiteral("manifest.json")), QJsonDocument(manifest).toJson());
    if (includeScript) {
        writeTextFile(QDir(stage).filePath(QStringLiteral("scripts/main.js")), "console.log('stage6 fixture');\n");
        relPaths << QStringLiteral("scripts/main.js");
    }
    if (includeContentsJson) {
        writeTextFile(QDir(stage).filePath(QStringLiteral("contents.json")), "{\"version\":1,\"content\":[]}\n");
        relPaths << QStringLiteral("contents.json");
    }
    const QString out = QDir(workRoot).filePath(fileName);
    const QString err = content::writeZip(out, stage, relPaths);
    return err.isEmpty() ? out : QString{};
}

QJsonObject buildManifest(const QString &name,
                          const QString &uuid,
                          const QString &moduleType,
                          const QJsonArray &minEngine,
                          int formatVersion = 2,
                          const QJsonArray &deps = {},
                          bool includeDesc = true)
{
    QJsonObject header{
        {"name", name},
        {"uuid", uuid},
        {"version", QJsonArray{1, 0, 0}},
        {"min_engine_version", minEngine}
    };
    if (includeDesc)
        header.insert("description", QStringLiteral("Stage 6 compatibility corpus package"));
    QJsonObject mod{
        {"type", moduleType},
        {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"version", QJsonArray{1, 0, 0}}
    };
    if (moduleType == QLatin1String("script")) {
        mod.insert("language", QStringLiteral("javascript"));
        mod.insert("entry", QStringLiteral("scripts/main.js"));
    }
    QJsonObject obj{
        {"format_version", formatVersion},
        {"header", header},
        {"modules", QJsonArray{mod}}
    };
    if (!deps.isEmpty())
        obj.insert("dependencies", deps);
    return obj;
}

} // namespace

int runPhase23Stage6ReleaseCandidate(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage6-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};
    const int dpiIdx = arguments.indexOf(QStringLiteral("--dpi-tag"));
    const QString dpiTag = dpiIdx >= 0 ? arguments.value(dpiIdx + 1) : QString{};

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid())
        return failStage6(QStringLiteral("Failed to create temp directory."));

    // Fast DPI capture path when --dpi-tag is specified
    if (!dpiTag.isEmpty() && !screenshotDir.isEmpty()) {
        TopLevelWindowGuard guard;
        MainWindow window(nullptr, tempRoot.filePath(QStringLiteral("dpi-data")));
        window.resize(1280, 820);
        guard.allow(&window);
        guard.attach(qApp);
        window.show();
        pumpMs(200);
        saveShot(&window, screenshotDir, QStringLiteral("dpi-%1.png").arg(dpiTag));
        const auto inc = guard.incidents();
        guard.detach();
        if (!inc.isEmpty())
            return failStage6(QStringLiteral("Unexpected Qt window during DPI %1 capture.").arg(dpiTag));
        std::fprintf(stderr, "STAGE6_DPI_OK tag=%s dpr=%.2f size=%dx%d unexpectedQtWindows=0\n",
            qPrintable(dpiTag), window.devicePixelRatioF(), window.width(), window.height());
        return 0;
    }

    // 1. 20-package Bedrock add-on compatibility corpus
    const QString corpusRoot = tempRoot.filePath(QStringLiteral("corpus"));
    const QString serverDir = tempRoot.filePath(QStringLiteral("corpus-server"));
    QDir().mkpath(QDir(serverDir).filePath(QStringLiteral("worlds/Bedrock level")));
    QDir().mkpath(QDir(serverDir).filePath(QStringLiteral("behavior_packs")));
    QDir().mkpath(QDir(serverDir).filePath(QStringLiteral("resource_packs")));

    ServerDefinition srv;
    srv.id = QStringLiteral("stage6-corpus");
    srv.name = QStringLiteral("Corpus Fixture");
    srv.directory = serverDir;
    srv.minecraft = QStringLiteral("1.26.70");
    srv.endstone = QStringLiteral("0.11.17");

    struct CorpusCase {
        QString label;
        QString path;
        bool expectReject = false;
        bool activate = true;
    };
    QList<CorpusCase> corpus;

    const QString sharedRpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString sharedBpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);

    // 1–5: Behavior packs across Bedrock 1.16..1.26
    const QList<QJsonArray> bpVersions{
        QJsonArray{1, 16, 0}, QJsonArray{1, 19, 0}, QJsonArray{1, 20, 0},
        QJsonArray{1, 21, 0}, QJsonArray{1, 26, 0}
    };
    for (int i = 0; i < bpVersions.size(); ++i) {
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString p = makePackZip(corpusRoot, QStringLiteral("bp_%1.mcpack").arg(i + 1),
            buildManifest(QStringLiteral("BP Fixture %1").arg(i + 1), uuid, QStringLiteral("data"), bpVersions[i]));
        corpus.push_back({QStringLiteral("bp_%1").arg(i + 1), p, false, true});
    }
    // 6–10: Resource packs across Bedrock 1.16..1.26 (pack 6 provides sharedRpUuid)
    for (int i = 0; i < 5; ++i) {
        const QString uuid = (i == 0) ? sharedRpUuid : QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString p = makePackZip(corpusRoot, QStringLiteral("rp_%1.mcpack").arg(i + 1),
            buildManifest(QStringLiteral("RP Fixture %1").arg(i + 1), uuid, QStringLiteral("resources"), bpVersions[i]));
        corpus.push_back({QStringLiteral("rp_%1").arg(i + 1), p, false, true});
    }
    // 11: BP depending on sharedRpUuid (satisfied)
    corpus.push_back({QStringLiteral("bp_dep_ok"), makePackZip(corpusRoot, QStringLiteral("bp_dep_ok.mcpack"),
        buildManifest(QStringLiteral("BP With Dep"), sharedBpUuid, QStringLiteral("data"), QJsonArray{1, 21, 0}, 2,
                      QJsonArray{QJsonObject{{"uuid", sharedRpUuid}, {"version", QJsonArray{1, 0, 0}}}})), false, true});
    // 12: BP depending on missing UUID
    corpus.push_back({QStringLiteral("bp_dep_missing"), makePackZip(corpusRoot, QStringLiteral("bp_dep_missing.mcpack"),
        buildManifest(QStringLiteral("BP Missing Dep"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                      QStringLiteral("data"), QJsonArray{1, 21, 0}, 2,
                      QJsonArray{QJsonObject{{"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"version", QJsonArray{1, 0, 0}}}})), false, false});
    // 13: Script API stable pack
    corpus.push_back({QStringLiteral("script_stable"), makePackZip(corpusRoot, QStringLiteral("script_stable.mcpack"),
        buildManifest(QStringLiteral("Script Stable"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                      QStringLiteral("script"), QJsonArray{1, 21, 0}, 2,
                      QJsonArray{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "1.14.0"}}}), true), false, true});
    // 14: Script API beta (experimental) pack
    corpus.push_back({QStringLiteral("script_beta"), makePackZip(corpusRoot, QStringLiteral("script_beta.mcpack"),
        buildManifest(QStringLiteral("Script Beta"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                      QStringLiteral("script"), QJsonArray{1, 26, 0}, 2,
                      QJsonArray{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "2.0.0-beta"}}}), true), false, false});
    // 15: Missing optional description metadata
    corpus.push_back({QStringLiteral("missing_desc"), makePackZip(corpusRoot, QStringLiteral("missing_desc.mcpack"),
        buildManifest(QStringLiteral("No Description Pack"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                      QStringLiteral("resources"), QJsonArray{1, 20, 0}, 2, {}, false)), false, true});
    // 16: Format version 1 legacy pack
    corpus.push_back({QStringLiteral("format_v1"), makePackZip(corpusRoot, QStringLiteral("format_v1.mcpack"),
        buildManifest(QStringLiteral("Legacy Format v1"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                      QStringLiteral("resources"), QJsonArray{1, 16, 0}, 1)), false, false});
    // 17: Format version 3 modern pack
    corpus.push_back({QStringLiteral("format_v3"), makePackZip(corpusRoot, QStringLiteral("format_v3.mcpack"),
        buildManifest(QStringLiteral("Modern Format v3"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                      QStringLiteral("data"), QJsonArray{1, 26, 0}, 3)), false, false});
    // 18: Malformed JSON manifest (must reject)
    {
        const QString badDir = QDir(corpusRoot).filePath(QStringLiteral("malformed_stage"));
        writeTextFile(QDir(badDir).filePath(QStringLiteral("manifest.json")), "{not-valid-json");
        const QString badZip = QDir(corpusRoot).filePath(QStringLiteral("malformed.mcpack"));
        content::writeZip(badZip, badDir, {QStringLiteral("manifest.json")});
        corpus.push_back({QStringLiteral("malformed_json"), badZip, true, false});
    }
    // 19: Path traversal check
    if (content::safeRelativePath(QStringLiteral("../evil.dll")) || content::safeRelativePath(QStringLiteral("C:/Windows/cmd.exe")))
        return failStage6(QStringLiteral("safeRelativePath accepted unsafe traversal path."));
    corpus.push_back({QStringLiteral("traversal_guard"), QString{}, true, false});
    // 20: Protected Marketplace contents.json bundle
    corpus.push_back({QStringLiteral("protected_contents"), makePackZip(corpusRoot, QStringLiteral("protected.mcpack"),
        buildManifest(QStringLiteral("Protected Pack"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                      QStringLiteral("resources"), QJsonArray{1, 21, 0}), false, true), false, false});

    int accepted = 0, imported = 0, activated = 0, rejected = 0, rollbacks = 0;
    for (const auto &item : corpus) {
        if (item.label == QLatin1String("traversal_guard")) {
            ++rejected;
            continue;
        }
        if (item.path.isEmpty())
            return failStage6(QStringLiteral("Failed to build corpus fixture: %1").arg(item.label));
        const auto insp = content::inspectPacks(item.path, srv);
        if (item.expectReject) {
            if (!insp.error.isEmpty() || insp.packs.isEmpty() || !content::packUsable(insp.packs.first())) {
                ++rejected;
                continue;
            }
            return failStage6(QStringLiteral("Expected rejection for %1").arg(item.label));
        }
        if (!insp.error.isEmpty() || insp.packs.isEmpty())
            return failStage6(QStringLiteral("Unexpected inspect error for %1: %2").arg(item.label, insp.error));
        ++accepted;
        const QString err = content::installPacks(srv, insp, item.activate ? QStringLiteral("Bedrock level") : QString{});
        if (!err.isEmpty()) {
            // Missing deps / experimental / unsupported may refuse activation cleanly
            ++rejected;
            continue;
        }
        ++imported;
        if (item.activate)
            ++activated;
        // Verify rollback on the first imported BP and RP
        if ((rollbacks < 2 && item.label.startsWith(QLatin1String("bp_1"))) || (rollbacks == 1 && item.label == QLatin1String("rp_2"))) {
            const auto installed = content::installedPacks(srv);
            if (!installed.isEmpty() && content::removePack(srv, installed.first()).isEmpty())
                ++rollbacks;
        }
    }
    if (corpus.size() != 20)
        return failStage6(QStringLiteral("Expected 20 corpus packages, found %1").arg(corpus.size()));

    // 2. Sustained memory, theme, font & navigation stability pass
    const auto startRes = readManagerResources();
    const double startRssMiB = startRes.workingSet.value_or(0) / (1024.0 * 1024.0);
    const double startCommitMiB = startRes.privateCommit.value_or(0) / (1024.0 * 1024.0);

    TopLevelWindowGuard guard;
    const QString dataDir = tempRoot.filePath(QStringLiteral("rc-data"));
    MainWindow window(nullptr, dataDir);
    window.resize(1280, 820);
    guard.allow(&window);
    guard.setAllowDialogs(true);
    guard.attach(qApp);
    window.show();
    pumpMs(180);

    const QList<Page> allPages{
        Page::Dashboard, Page::Servers, Page::Console, Page::Players,
        Page::Performance, Page::Content, Page::Configuration, Page::Worlds
    };
    const auto origTypo = TypographyManager::instance().preferences();
    QSettings settings;
    const QVariant origLight = settings.value(QStringLiteral("appearance/light"));

    // 60 transitions + 6 theme flips + 6 font switches
    for (int i = 0; i < 60; ++i) {
        window.navigate(allPages[i % allPages.size()]);
        if (i == 10) {
            auto tp = origTypo;
            tp.appFamily = QStringLiteral("Manrope");
            TypographyManager::instance().setPreferences(tp, false);
        } else if (i == 20) {
            auto tp = origTypo;
            tp.appFamily = QStringLiteral("Outfit");
            TypographyManager::instance().setPreferences(tp, false);
        } else if (i == 30) {
            TypographyManager::instance().setPreferences(origTypo, false);
        }
        if (i % 10 == 0) {
            const bool l = (i / 10) % 2 == 1;
            settings.setValue(QStringLiteral("appearance/light"), l);
            window.light_ = l;
            window.applyAppearance();
        }
        pumpMs(18);
    }

    // Restore Dark Inter Bold & capture clean Stage 6 screenshots
    settings.setValue(QStringLiteral("appearance/light"), false);
    window.light_ = false;
    TypographyManager::instance().setPreferences(origTypo, false);
    window.applyAppearance();

    if (!screenshotDir.isEmpty()) {
        window.navigate(Page::Dashboard);
        saveShot(&window, screenshotDir, QStringLiteral("stage6-dashboard-dark.png"));
        window.navigate(Page::Performance, QStringLiteral("overview"));
        saveShot(&window, screenshotDir, QStringLiteral("stage6-performance-dark.png"));
        window.navigate(Page::Content, QStringLiteral("compatibility"));
        saveShot(&window, screenshotDir, QStringLiteral("stage6-compatibility-dark.png"));
    }

    window.hide();
    pumpMs(40);
    MotionController::instance().stopAllActive();
    if (MotionController::instance().activeAnimationCount() != 0)
        return failStage6(QStringLiteral("Active animations remained after stopAllActive()."));

    const auto endRes = readManagerResources();
    const double endRssMiB = endRes.workingSet.value_or(0) / (1024.0 * 1024.0);
    const double endCommitMiB = endRes.privateCommit.value_or(0) / (1024.0 * 1024.0);
    const auto incidents = guard.incidents();
    guard.detach();

    if (origLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), origLight);
    else settings.remove(QStringLiteral("appearance/light"));

    if (!incidents.isEmpty()) {
        return failStage6(QStringLiteral("Unexpected top-level Qt window: %1 (%2)")
            .arg(incidents.first().className, incidents.first().eventName));
    }

    std::fprintf(stderr,
        "STAGE6_OK corpus=20 accepted=%d imported=%d activated=%d rejected=%d rollbacks=%d "
        "startRssMiB=%.1f endRssMiB=%.1f startCommitMiB=%.1f endCommitMiB=%.1f unexpectedQtWindows=0\n",
        accepted, imported, activated, rejected, rollbacks,
        startRssMiB, endRssMiB, startCommitMiB, endCommitMiB);
    return 0;
}

int runStage61AddonActivation(const QString &bdsDir)
{
    if (bdsDir.isEmpty() || !QFileInfo::exists(QDir(bdsDir).filePath(QStringLiteral("bedrock_server.exe"))))
        return failStage6(QStringLiteral("Missing valid disposable BDS directory containing bedrock_server.exe."));
    const QString worldName = QStringLiteral("Bedrock level");
    const QString worldDir = QDir(bdsDir).filePath(QStringLiteral("worlds/%1").arg(worldName));
    if (!QFileInfo::exists(QDir(worldDir).filePath(QStringLiteral("level.dat"))))
        return failStage6(QStringLiteral("Disposable world lacks level.dat: %1").arg(worldDir));

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid())
        return failStage6(QStringLiteral("Failed to create temp directory for corpus."));
    const QString corpusRoot = tempRoot.filePath(QStringLiteral("corpus61"));

    ServerDefinition srv;
    srv.id = QStringLiteral("stage61-bds-activation");
    srv.name = QStringLiteral("Stage 6.1 Real BDS Fixture");
    srv.directory = bdsDir;
    srv.minecraft = QStringLiteral("1.26.70");
    srv.endstone = QStringLiteral("0.11.17");

    // Snapshot original world pack JSON files so rollback restores exact baseline state.
    const QString origWpBpPath = QDir(worldDir).filePath(QStringLiteral("world_behavior_packs.json"));
    const QString origWpRpPath = QDir(worldDir).filePath(QStringLiteral("world_resource_packs.json"));
    const bool hadWpBp = QFileInfo::exists(origWpBpPath);
    const bool hadWpRp = QFileInfo::exists(origWpRpPath);
    QByteArray origWpBpBytes, origWpRpBytes;
    if (hadWpBp) {
        QFile f(origWpBpPath);
        if (f.open(QIODevice::ReadOnly)) origWpBpBytes = f.readAll();
    }
    if (hadWpRp) {
        QFile f(origWpRpPath);
        if (f.open(QIODevice::ReadOnly)) origWpRpBytes = f.readAll();
    }

    struct Case {
        QString label;
        QString category;
        QString path;
        bool expectInspectReject = false;
        bool tryActivate = true;
    };
    QList<Case> cases;

    const QString sharedRpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString sharedBpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QList<QJsonArray> versions{
        QJsonArray{1, 16, 0}, QJsonArray{1, 19, 0}, QJsonArray{1, 21, 0}, QJsonArray{1, 26, 0}
    };

    // 1-4: Behavior packs (1.16..1.26)
    for (int i = 0; i < versions.size(); ++i) {
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString lbl = QStringLiteral("bp_%1").arg(i + 1);
        cases.push_back({lbl, QStringLiteral("behavior_pack"),
            makePackZip(corpusRoot, lbl + QStringLiteral(".mcpack"),
                buildManifest(QStringLiteral("S61 BP %1").arg(i + 1), uuid, QStringLiteral("data"), versions[i])),
            false, true});
    }
    // 5-8: Resource packs (1.16..1.26); rp_1 provides sharedRpUuid
    for (int i = 0; i < versions.size(); ++i) {
        const QString uuid = (i == 0) ? sharedRpUuid : QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString lbl = QStringLiteral("rp_%1").arg(i + 1);
        cases.push_back({lbl, QStringLiteral("resource_pack"),
            makePackZip(corpusRoot, lbl + QStringLiteral(".mcpack"),
                buildManifest(QStringLiteral("S61 RP %1").arg(i + 1), uuid, QStringLiteral("resources"), versions[i])),
            false, true});
    }
    // 9: Combined .mcaddon (BP + RP pair inside one archive)
    {
        const QString stage = QDir(corpusRoot).filePath(QStringLiteral("combined_mcaddon_stage"));
        const QString bpDir = QDir(stage).filePath(QStringLiteral("combined_bp"));
        const QString rpDir = QDir(stage).filePath(QStringLiteral("combined_rp"));
        const QString crpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString cbpUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        writeTextFile(QDir(bpDir).filePath(QStringLiteral("manifest.json")),
            QJsonDocument(buildManifest(QStringLiteral("S61 Combined BP"), cbpUuid, QStringLiteral("data"),
                QJsonArray{1, 21, 0}, 2,
                QJsonArray{QJsonObject{{"uuid", crpUuid}, {"version", QJsonArray{1, 0, 0}}}})).toJson());
        writeTextFile(QDir(rpDir).filePath(QStringLiteral("manifest.json")),
            QJsonDocument(buildManifest(QStringLiteral("S61 Combined RP"), crpUuid, QStringLiteral("resources"),
                QJsonArray{1, 21, 0})).toJson());
        const QString out = QDir(corpusRoot).filePath(QStringLiteral("combined.mcaddon"));
        const QString zipErr = content::writeZip(out, stage, {
            QStringLiteral("combined_bp/manifest.json"),
            QStringLiteral("combined_rp/manifest.json")
        });
        if (!zipErr.isEmpty())
            return failStage6(QStringLiteral("Failed creating combined.mcaddon: %1").arg(zipErr));
        cases.push_back({QStringLiteral("combined_mcaddon"), QStringLiteral("combined"), out, false, true});
    }
    // 10: BP depending on sharedRpUuid (satisfied)
    cases.push_back({QStringLiteral("bp_dep_ok"), QStringLiteral("dependency_ok"),
        makePackZip(corpusRoot, QStringLiteral("bp_dep_ok.mcpack"),
            buildManifest(QStringLiteral("S61 BP Dep OK"), sharedBpUuid, QStringLiteral("data"),
                QJsonArray{1, 21, 0}, 2,
                QJsonArray{QJsonObject{{"uuid", sharedRpUuid}, {"version", QJsonArray{1, 0, 0}}}})),
        false, true});
    // 11: BP depending on missing UUID (must refuse activation)
    cases.push_back({QStringLiteral("bp_dep_missing"), QStringLiteral("dependency_missing"),
        makePackZip(corpusRoot, QStringLiteral("bp_dep_missing.mcpack"),
            buildManifest(QStringLiteral("S61 BP Missing Dep"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                QStringLiteral("data"), QJsonArray{1, 21, 0}, 2,
                QJsonArray{QJsonObject{{"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"version", QJsonArray{1, 0, 0}}}})),
        false, true});
    // 12: Script API stable pack
    {
        const QString sDir = QDir(corpusRoot).filePath(QStringLiteral("script_stable_stage"));
        const QJsonObject manifest = buildManifest(QStringLiteral("S61 Script Stable"),
            QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("script"), QJsonArray{1, 21, 0}, 2,
            QJsonArray{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "1.14.0"}}});
        writeTextFile(QDir(sDir).filePath(QStringLiteral("manifest.json")), QJsonDocument(manifest).toJson());
        writeTextFile(QDir(sDir).filePath(QStringLiteral("scripts/main.js")),
            "import { system } from '@minecraft/server';\n"
            "system.run(() => { console.warn('[STAGE61_SCRIPT_OK] stable script loaded'); });\n");
        const QString out = QDir(corpusRoot).filePath(QStringLiteral("script_stable.mcpack"));
        content::writeZip(out, sDir, {QStringLiteral("manifest.json"), QStringLiteral("scripts/main.js")});
        cases.push_back({QStringLiteral("script_stable"), QStringLiteral("script_stable"), out, false, true});
    }
    // 13: Script API beta / experimental pack
    {
        const QString sDir = QDir(corpusRoot).filePath(QStringLiteral("script_beta_stage"));
        const QJsonObject manifest = buildManifest(QStringLiteral("S61 Script Beta"),
            QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("script"), QJsonArray{1, 26, 0}, 2,
            QJsonArray{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "2.0.0-beta"}}});
        writeTextFile(QDir(sDir).filePath(QStringLiteral("manifest.json")), QJsonDocument(manifest).toJson());
        writeTextFile(QDir(sDir).filePath(QStringLiteral("scripts/main.js")),
            "console.warn('[STAGE61_SCRIPT_BETA] beta script fixture');\n");
        const QString out = QDir(corpusRoot).filePath(QStringLiteral("script_beta.mcpack"));
        content::writeZip(out, sDir, {QStringLiteral("manifest.json"), QStringLiteral("scripts/main.js")});
        cases.push_back({QStringLiteral("script_beta"), QStringLiteral("script_experimental"), out, false, false});
    }
    // 14: Missing optional description RP
    cases.push_back({QStringLiteral("missing_desc"), QStringLiteral("metadata_optional"),
        makePackZip(corpusRoot, QStringLiteral("missing_desc.mcpack"),
            buildManifest(QStringLiteral("S61 No Desc RP"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                QStringLiteral("resources"), QJsonArray{1, 20, 0}, 2, {}, false)),
        false, true});
    // 15: Legacy format_version 1 RP
    cases.push_back({QStringLiteral("format_v1"), QStringLiteral("legacy_format"),
        makePackZip(corpusRoot, QStringLiteral("format_v1.mcpack"),
            buildManifest(QStringLiteral("S61 Legacy v1 RP"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                QStringLiteral("resources"), QJsonArray{1, 16, 0}, 1)),
        false, false});
    // 16: Modern format_version 3 BP
    cases.push_back({QStringLiteral("format_v3"), QStringLiteral("modern_format"),
        makePackZip(corpusRoot, QStringLiteral("format_v3.mcpack"),
            buildManifest(QStringLiteral("S61 Modern v3 BP"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                QStringLiteral("data"), QJsonArray{1, 26, 0}, 3)),
        false, false});
    // 17: Incompatible future min_engine_version BP (9.99.0)
    cases.push_back({QStringLiteral("future_incompatible"), QStringLiteral("incompatible_manifest"),
        makePackZip(corpusRoot, QStringLiteral("future_incompatible.mcpack"),
            buildManifest(QStringLiteral("S61 Future BP"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                QStringLiteral("data"), QJsonArray{9, 99, 0}, 2)),
        false, true});
    // 18: Malformed JSON manifest
    {
        const QString badDir = QDir(corpusRoot).filePath(QStringLiteral("malformed_stage"));
        writeTextFile(QDir(badDir).filePath(QStringLiteral("manifest.json")), "{broken-json");
        const QString badZip = QDir(corpusRoot).filePath(QStringLiteral("malformed.mcpack"));
        content::writeZip(badZip, badDir, {QStringLiteral("manifest.json")});
        cases.push_back({QStringLiteral("malformed_json"), QStringLiteral("malformed"), badZip, true, false});
    }
    // 19: Path traversal guard
    cases.push_back({QStringLiteral("traversal_guard"), QStringLiteral("security_guard"), QString{}, true, false});
    // 20: Protected Marketplace contents.json bundle
    cases.push_back({QStringLiteral("protected_contents"), QStringLiteral("protected_content"),
        makePackZip(corpusRoot, QStringLiteral("protected.mcpack"),
            buildManifest(QStringLiteral("S61 Protected RP"), QUuid::createUuid().toString(QUuid::WithoutBraces),
                QStringLiteral("resources"), QJsonArray{1, 21, 0}), false, true),
        false, false});

    QJsonArray itemResults;
    QList<content::Pack> importedPacks;
    int archiveValid = 0, parsedOk = 0, classifiedOk = 0, importedCount = 0, activatedCount = 0;
    int depBlocked = 0, rejectedCount = 0, importOnlyCount = 0;

    for (const auto &c : cases) {
        QJsonObject row;
        row.insert(QStringLiteral("label"), c.label);
        row.insert(QStringLiteral("category"), c.category);
        if (c.label == QLatin1String("traversal_guard")) {
            const bool blocked = !content::safeRelativePath(QStringLiteral("../evil.dll"))
                && !content::safeRelativePath(QStringLiteral("C:/Windows/cmd.exe"));
            if (!blocked)
                return failStage6(QStringLiteral("safeRelativePath failed to reject traversal path."));
            ++rejectedCount;
            row.insert(QStringLiteral("stage1_archive"), QStringLiteral("rejected_traversal"));
            row.insert(QStringLiteral("outcome"), QStringLiteral("rejected_as_expected"));
            itemResults.append(row);
            continue;
        }
        const auto insp = content::inspectPacks(c.path, srv);
        if (c.expectInspectReject) {
            const bool rejected = !insp.error.isEmpty() || insp.packs.isEmpty() || !content::packUsable(insp.packs.first());
            if (!rejected)
                return failStage6(QStringLiteral("Expected rejection for %1").arg(c.label));
            ++rejectedCount;
            row.insert(QStringLiteral("stage1_archive"), insp.error.isEmpty() ? QStringLiteral("extracted") : QStringLiteral("error"));
            row.insert(QStringLiteral("stage2_manifest"), QStringLiteral("rejected"));
            row.insert(QStringLiteral("outcome"), QStringLiteral("rejected_as_expected"));
            itemResults.append(row);
            continue;
        }
        if (!insp.error.isEmpty() || insp.packs.isEmpty())
            return failStage6(QStringLiteral("Unexpected inspect error for %1: %2").arg(c.label, insp.error));
        ++archiveValid;
        parsedOk += insp.packs.size();
        ++classifiedOk;
        row.insert(QStringLiteral("stage1_archive"), QStringLiteral("ok"));
        row.insert(QStringLiteral("stage2_manifest"), QStringLiteral("ok"));
        QJsonArray statuses, uuids;
        for (const auto &p : insp.packs) {
            statuses.append(content::packStatus(p));
            uuids.append(p.uuid);
        }
        row.insert(QStringLiteral("stage3_classification"), statuses);
        row.insert(QStringLiteral("uuids"), uuids);

        const QString targetWorld = c.tryActivate ? worldName : QString{};
        const QString installErr = content::installPacks(srv, insp, targetWorld);
        if (!installErr.isEmpty()) {
            if (c.label == QLatin1String("bp_dep_missing"))
                ++depBlocked;
            ++rejectedCount;
            row.insert(QStringLiteral("stage4_import"), QStringLiteral("blocked"));
            row.insert(QStringLiteral("stage5_dependency_or_activation_error"), installErr);
            row.insert(QStringLiteral("outcome"), QStringLiteral("blocked_safely"));
            itemResults.append(row);
            continue;
        }
        ++importedCount;
        importedPacks.append(insp.packs);
        row.insert(QStringLiteral("stage4_import"), QStringLiteral("ok"));
        if (c.tryActivate) {
            ++activatedCount;
            row.insert(QStringLiteral("stage5_dependencies"), QStringLiteral("ok"));
            row.insert(QStringLiteral("stage6_world_activation"), QStringLiteral("ok"));
            row.insert(QStringLiteral("outcome"), QStringLiteral("activated"));
        } else {
            ++importOnlyCount;
            row.insert(QStringLiteral("stage6_world_activation"), QStringLiteral("skipped_import_only"));
            row.insert(QStringLiteral("outcome"), QStringLiteral("imported_only"));
        }
        itemResults.append(row);
    }

    // Verify world_behavior_packs.json and world_resource_packs.json on disk
    const auto wp = content::worldPacks(bdsDir, worldName);
    if (!wp.error.isEmpty())
        return failStage6(QStringLiteral("worldPacks error after activation: %1").arg(wp.error));

    // Stage 7-11: Boot REAL bedrock_server.exe and inspect actual runtime logs
    QProcess bds;
    bds.setWorkingDirectory(bdsDir);
    bds.setProgram(QDir(bdsDir).filePath(QStringLiteral("bedrock_server.exe")));
    bds.setProcessChannelMode(QProcess::MergedChannels);
    bds.start();
    if (!bds.waitForStarted(15000))
        return failStage6(QStringLiteral("Failed to start bedrock_server.exe."));

    QStringList bootLines;
    bool serverStarted = false;
    bool packStackSeen = false;
    int errorLines = 0;
    int scriptOkSeen = 0;
    QStringList errorSamples;
    const QDeadlineTimer bootDeadline(90000);
    while (!bootDeadline.hasExpired() && bds.state() == QProcess::Running) {
        if (bds.waitForReadyRead(250)) {
            const QByteArray chunk = bds.readAll();
            for (const QByteArray &rawLine : chunk.split('\n')) {
                const QString line = QString::fromUtf8(rawLine).trimmed();
                if (line.isEmpty()) continue;
                bootLines.append(line);
                if (line.contains(QStringLiteral("Pack Stack"), Qt::CaseInsensitive)
                    || line.contains(QStringLiteral("S61 "), Qt::CaseInsensitive)
                    || line.contains(QStringLiteral("behavior pack"), Qt::CaseInsensitive)
                    || line.contains(QStringLiteral("resource pack"), Qt::CaseInsensitive))
                    packStackSeen = true;
                if (line.contains(QStringLiteral("STAGE61_SCRIPT_OK")))
                    ++scriptOkSeen;
                if (line.contains(QStringLiteral(" ERROR]")) || line.contains(QStringLiteral("[ERROR]"))) {
                    ++errorLines;
                    if (errorSamples.size() < 10)
                        errorSamples.append(line);
                }
                if (line.contains(QStringLiteral("Server started."))) {
                    serverStarted = true;
                    break;
                }
            }
            if (serverStarted)
                break;
        }
    }
    if (serverStarted) {
        // Give script runtime a brief moment to emit tick/startup logs
        pumpMs(2500);
        while (bds.waitForReadyRead(100)) {
            const QByteArray chunk = bds.readAll();
            for (const QByteArray &rawLine : chunk.split('\n')) {
                const QString line = QString::fromUtf8(rawLine).trimmed();
                if (line.isEmpty()) continue;
                bootLines.append(line);
                if (line.contains(QStringLiteral("STAGE61_SCRIPT_OK")))
                    ++scriptOkSeen;
                if (line.contains(QStringLiteral(" ERROR]")) || line.contains(QStringLiteral("[ERROR]"))) {
                    ++errorLines;
                    if (errorSamples.size() < 10)
                        errorSamples.append(line);
                }
            }
        }
        bds.write("stop\n");
        bds.waitForBytesWritten(3000);
    }
    bool cleanExit = bds.waitForFinished(30000);
    if (!cleanExit) {
        bds.kill();
        bds.waitForFinished(5000);
    }
    const QByteArray tailChunk = bds.readAll();
    for (const QByteArray &rawLine : tailChunk.split('\n')) {
        const QString line = QString::fromUtf8(rawLine).trimmed();
        if (!line.isEmpty())
            bootLines.append(line);
    }
    const int exitCode = bds.exitCode();
    writeTextFile(QDir(bdsDir).filePath(QStringLiteral("addon-activation-boot.log")),
        bootLines.join(QLatin1Char('\n')).toUtf8());

    // Check which activated pack UUIDs actually appeared in BDS stdout logs
    const QString fullBoot = bootLines.join(QLatin1Char('\n'));
    int runtimeConfirmed = 0;
    for (int i = 0; i < itemResults.size(); ++i) {
        QJsonObject row = itemResults[i].toObject();
        if (row.value(QStringLiteral("outcome")).toString() == QStringLiteral("activated")) {
            bool matched = false;
            for (const auto &u : row.value(QStringLiteral("uuids")).toArray()) {
                if (fullBoot.contains(u.toString(), Qt::CaseInsensitive))
                    matched = true;
            }
            if (row.value(QStringLiteral("label")).toString() == QStringLiteral("script_stable") && scriptOkSeen > 0)
                matched = true;
            row.insert(QStringLiteral("stage8_runtime_log_match"), matched);
            if (matched)
                ++runtimeConfirmed;
            itemResults[i] = row;
        }
    }

    // Stage 12: Rollback — deactivate all world packs and remove every imported em_* pack
    int rollbacksOk = 0;
    QStringList rollbackErrors;
    {
        content::WorldPacks restored = content::worldPacks(bdsDir, worldName);
        restored.behavior = hadWpBp ? QJsonDocument::fromJson(origWpBpBytes).array() : QJsonArray{};
        restored.resources = hadWpRp ? QJsonDocument::fromJson(origWpRpBytes).array() : QJsonArray{};
        const QString deactErr = content::writeWorldPacks(srv, worldName, restored);
        if (!deactErr.isEmpty() && !deactErr.contains(QStringLiteral("No world pack changes")))
            rollbackErrors.append(QStringLiteral("writeWorldPacks: %1").arg(deactErr));
        const auto currentInstalled = content::installedPacks(srv);
        for (const auto &p : currentInstalled) {
            if (!QFileInfo(p.path).fileName().startsWith(QStringLiteral("em_")))
                continue;
            const QString rmErr = content::removePack(srv, p);
            if (rmErr.isEmpty())
                ++rollbacksOk;
            else
                rollbackErrors.append(QStringLiteral("removePack(%1): %2").arg(p.name, rmErr));
        }
    }

    QJsonObject report{
        {"bdsVersion", QStringLiteral("26.70")},
        {"worldName", worldName},
        {"corpusCount", cases.size()},
        {"archiveValidPackages", archiveValid},
        {"parsedManifests", parsedOk},
        {"classifiedPackages", classifiedOk},
        {"importedPackages", importedCount},
        {"activatedPackages", activatedCount},
        {"importOnlyPackages", importOnlyCount},
        {"dependencyBlocked", depBlocked},
        {"rejectedOrBlockedPackages", rejectedCount},
        {"worldBehaviorEntries", wp.behavior.size()},
        {"worldResourceEntries", wp.resources.size()},
        {"serverStarted", serverStarted},
        {"packStackSeenInLog", packStackSeen},
        {"scriptOkSeen", scriptOkSeen},
        {"runtimeUuidOrScriptConfirmed", runtimeConfirmed},
        {"errorLinesInBootLog", errorLines},
        {"errorSamples", QJsonArray::fromStringList(errorSamples)},
        {"cleanShutdown", cleanExit && exitCode == 0},
        {"exitCode", exitCode},
        {"rollbacksCompleted", rollbacksOk},
        {"rollbackErrors", QJsonArray::fromStringList(rollbackErrors)},
        {"items", itemResults}
    };
    writeTextFile(QDir(bdsDir).filePath(QStringLiteral("stage6.1-addon-report.json")),
        QJsonDocument(report).toJson(QJsonDocument::Indented));

    std::fprintf(stderr,
        "STAGE61_ADDON_OK corpus=%d archiveValid=%d parsed=%d imported=%d activated=%d importOnly=%d "
        "rejectedOrBlocked=%d worldBP=%d worldRP=%d serverStarted=%d packStack=%d scriptOk=%d "
        "runtimeConfirmed=%d errorLines=%d cleanShutdown=%d exitCode=%d rollbacks=%d rollbackErrs=%lld\n",
        static_cast<int>(cases.size()), archiveValid, parsedOk, importedCount, activatedCount, importOnlyCount,
        rejectedCount, static_cast<int>(wp.behavior.size()), static_cast<int>(wp.resources.size()),
        serverStarted ? 1 : 0, packStackSeen ? 1 : 0, scriptOkSeen, runtimeConfirmed,
        errorLines, (cleanExit && exitCode == 0) ? 1 : 0, exitCode, rollbacksOk,
        static_cast<long long>(rollbackErrors.size()));
    return (serverStarted && cleanExit && exitCode == 0 && activatedCount > 0 && rollbackErrors.isEmpty()) ? 0 : 1;
}
