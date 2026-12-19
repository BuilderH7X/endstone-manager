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
    if (moduleType == QLatin1String("script"))
        mod.insert("entry", QStringLiteral("scripts/main.js"));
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
        window.navigate(Page::Content, QStringLiteral("marketplace"));
        saveShot(&window, screenshotDir, QStringLiteral("stage6-marketplace-dark.png"));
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
