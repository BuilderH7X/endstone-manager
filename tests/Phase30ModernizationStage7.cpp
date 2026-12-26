#include "content/CompatibilityEngine.hpp"
#include "server/ServerDefinition.hpp"
#include "server/ServerManager.hpp"
#include "services/DesktopNotifier.hpp"
#include "services/Maintenance.hpp"
#include "services/NotificationService.hpp"
#include "monitoring/MonitoringService.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/pages/CompatibilityPage.hpp"
#include "ui/pages/ContentWorkspace.hpp"
#include "ui/pages/SoundSettingsPage.hpp"
#include "ui/themes/Theme.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QPixmap>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <miniz.h>

#include <atomic>
#include <cstdio>

namespace {

int failStage7(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 7 test FAILED: %s\n", qPrintable(reason));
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

void saveShot(QWidget *widget, const QString &dir, const QString &fileName)
{
    if (!widget || dir.isEmpty())
        return;
    QDir().mkpath(dir);
    pumpMs(140);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

bool writeTextFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(bytes) == bytes.size();
}

bool writeJsonFile(const QString &path, const QJsonObject &obj)
{
    return writeTextFile(path, QJsonDocument(obj).toJson(QJsonDocument::Indented));
}

bool writeJsonArrayFile(const QString &path, const QJsonArray &arr)
{
    return writeTextFile(path, QJsonDocument(arr).toJson(QJsonDocument::Indented));
}

bool writeZipWithEntries(const QString &zipPath, const QList<QPair<QString, QByteArray>> &entries)
{
    QFile::remove(zipPath);
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_file(&zip, zipPath.toUtf8().constData(), 0))
        return false;
    for (const auto &e : entries) {
        const QByteArray name = e.first.toUtf8();
        if (!mz_zip_writer_add_mem(&zip, name.constData(), e.second.constData(), static_cast<size_t>(e.second.size()),
                                   static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION))) {
            mz_zip_writer_end(&zip);
            return false;
        }
    }
    const bool ok = mz_zip_writer_finalize_archive(&zip);
    mz_zip_writer_end(&zip);
    return ok;
}

QJsonObject makePackManifest(const QString &name,
                             const QString &headerUuid,
                             const QString &moduleUuid,
                             const QString &moduleType,
                             const QJsonArray &version = {1, 0, 0},
                             const QJsonArray &minEngine = {1, 21, 0},
                             const QJsonArray &deps = {},
                             int formatVersion = 2)
{
    QJsonObject header{
        {QStringLiteral("name"), name},
        {QStringLiteral("description"), QStringLiteral("Stage 7 test pack")},
        {QStringLiteral("uuid"), headerUuid},
        {QStringLiteral("version"), version},
    };
    if (!minEngine.isEmpty())
        header.insert(QStringLiteral("min_engine_version"), minEngine);

    QJsonObject mod{
        {QStringLiteral("type"), moduleType},
        {QStringLiteral("uuid"), moduleUuid},
        {QStringLiteral("version"), version}
    };
    if (moduleType == QLatin1String("script")) {
        mod.insert(QStringLiteral("language"), QStringLiteral("javascript"));
        mod.insert(QStringLiteral("entry"), QStringLiteral("scripts/main.js"));
    }

    QJsonObject root{
        {QStringLiteral("format_version"), formatVersion},
        {QStringLiteral("header"), header},
        {QStringLiteral("modules"), QJsonArray{mod}}
    };
    if (!deps.isEmpty())
        root.insert(QStringLiteral("dependencies"), deps);
    return root;
}

bool hasIssueCode(const content::compat::CompatibilityReport &report, const QString &code)
{
    for (const auto &i : report.issues)
        if (i.code == code) return true;
    return false;
}

bool hasItemIssueCode(const content::compat::CompatibilityItemReport &item, const QString &code)
{
    for (const auto &i : item.issues)
        if (i.code == code) return true;
    return false;
}

ServerDefinition makeTestServer(const QString &id, const QString &name, const QString &dir,
                                const QString &mc = QStringLiteral("1.21.50"),
                                const QString &endstone = QStringLiteral("0.5.7"))
{
    ServerDefinition def;
    def.id = id;
    def.name = name;
    def.directory = dir;
    def.minecraft = mc;
    def.endstone = endstone;
    return def;
}

int testCompatibilityPart()
{
    using namespace content::compat;

    // 1. Rich synthetic server with valid, malformed, incompatible, conflicting, cyclic, and broken-world packs
    QTemporaryDir tmp;
    if (!tmp.isValid()) return failStage7("Could not create temporary directory for compatibility tests.");
    const QString root = tmp.path();
    const ServerDefinition server = makeTestServer(QStringLiteral("s7-srv-1"), QStringLiteral("Stage7 Server"), root);

    // Valid BP
    writeJsonFile(root + "/behavior_packs/valid_bp/manifest.json",
                  makePackManifest("Valid BP",
                                   "11111111-1111-4111-8111-111111111111",
                                   "11111111-1111-4111-8111-111111111112",
                                   "data"));
    // Valid RP
    writeJsonFile(root + "/resource_packs/valid_rp/manifest.json",
                  makePackManifest("Valid RP",
                                   "22222222-2222-4222-8222-222222222221",
                                   "22222222-2222-4222-8222-222222222222",
                                   "resources"));
    // Malformed JSON
    writeTextFile(root + "/behavior_packs/bad_json/manifest.json", "{ not valid json");
    // Missing format_version / invalid UUID
    writeJsonFile(root + "/behavior_packs/bad_hdr/manifest.json", QJsonObject{
        {"format_version", 2},
        {"header", QJsonObject{{"name", "BadHeader"}, {"uuid", "not-a-uuid"}, {"version", QJsonArray{1, 0, 0}}}},
        {"modules", QJsonArray{QJsonObject{{"type", "data"}, {"uuid", "33333333-3333-4333-8333-333333333332"}, {"version", QJsonArray{1, 0, 0}}}}}
    });
    // Folder type mismatch (resource module inside behavior_packs)
    writeJsonFile(root + "/behavior_packs/wrong_folder/manifest.json",
                  makePackManifest("WrongFolder",
                                   "44444444-4444-4444-8444-444444444441",
                                   "44444444-4444-4444-8444-444444444442",
                                   "resources"));
    // Newer min_engine_version than server
    writeJsonFile(root + "/behavior_packs/too_new_engine/manifest.json",
                  makePackManifest("TooNewEngine",
                                   "55555555-5555-4555-8555-555555555551",
                                   "55555555-5555-4555-8555-555555555552",
                                   "data", {1, 0, 0}, {1, 99, 0}));
    // Experimental beta script API
    writeJsonFile(root + "/behavior_packs/beta_script/manifest.json",
                  makePackManifest("BetaScript",
                                   "66666666-6666-4666-8666-666666666661",
                                   "66666666-6666-4666-8666-666666666662",
                                   "script", {1, 0, 0}, {1, 21, 0},
                                   QJsonArray{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "1.12.0-beta"}}}));
    writeTextFile(root + "/behavior_packs/beta_script/scripts/main.js", "// test\n");
    // Internal script API (unsupported/incompatible)
    writeJsonFile(root + "/behavior_packs/internal_script/manifest.json",
                  makePackManifest("InternalScript",
                                   "77777777-7777-4777-8777-777777777771",
                                   "77777777-7777-4777-8777-777777777772",
                                   "script", {1, 0, 0}, {1, 21, 0},
                                   QJsonArray{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "1.0.0-internal"}}}));
    writeTextFile(root + "/behavior_packs/internal_script/scripts/main.js", "// test\n");
    // Missing required dependency
    writeJsonFile(root + "/behavior_packs/missing_dep/manifest.json",
                  makePackManifest("MissingDep",
                                   "88888888-8888-4888-8888-888888888881",
                                   "88888888-8888-4888-8888-888888888882",
                                   "data", {1, 0, 0}, {1, 21, 0},
                                   QJsonArray{QJsonObject{{"uuid", "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"}, {"version", QJsonArray{1, 0, 0}}}}));
    // Dependency version mismatch (requires Valid BP 2.0.0, installed is 1.0.0)
    writeJsonFile(root + "/behavior_packs/ver_mismatch/manifest.json",
                  makePackManifest("VerMismatch",
                                   "99999999-9999-4999-8999-999999999991",
                                   "99999999-9999-4999-8999-999999999992",
                                   "data", {1, 0, 0}, {1, 21, 0},
                                   QJsonArray{QJsonObject{{"uuid", "11111111-1111-4111-8111-111111111111"}, {"version", QJsonArray{2, 0, 0}}}}));
    // Circular dependency A <-> B
    writeJsonFile(root + "/behavior_packs/cycle_a/manifest.json",
                  makePackManifest("CycleA",
                                   "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbb1",
                                   "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbb2",
                                   "data", {1, 0, 0}, {1, 21, 0},
                                   QJsonArray{QJsonObject{{"uuid", "cccccccc-cccc-4ccc-8ccc-ccccccccccc1"}, {"version", QJsonArray{1, 0, 0}}}}));
    writeJsonFile(root + "/behavior_packs/cycle_b/manifest.json",
                  makePackManifest("CycleB",
                                   "cccccccc-cccc-4ccc-8ccc-ccccccccccc1",
                                   "cccccccc-cccc-4ccc-8ccc-ccccccccccc2",
                                   "data", {1, 0, 0}, {1, 21, 0},
                                   QJsonArray{QJsonObject{{"uuid", "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbb1"}, {"version", QJsonArray{1, 0, 0}}}}));
    // Duplicate pack UUID & module UUID
    writeJsonFile(root + "/behavior_packs/dup_copy/manifest.json",
                  makePackManifest("Valid RP Dup",
                                   "22222222-2222-4222-8222-222222222221",
                                   "22222222-2222-4222-8222-222222222222",
                                   "data"));
    // World referencing missing pack
    writeTextFile(root + "/worlds/TestWorld/level.dat", QByteArray("stub", 4));
    writeJsonArrayFile(root + "/worlds/TestWorld/world_behavior_packs.json",
                       QJsonArray{QJsonObject{{"pack_id", "dddddddd-dddd-4ddd-8ddd-dddddddddddd"}, {"version", QJsonArray{1, 0, 0}}}});

    const CompatibilityReport report = scanServerBlocking(server);
    if (report.cancelled) return failStage7("Unexpected cancellation on blocking scan.");
    if (report.totalItems() < 12) return failStage7(QStringLiteral("Expected >= 12 items scanned, got %1").arg(report.totalItems()));
    if (!hasIssueCode(report, QStringLiteral("MANIFEST_MALFORMED_JSON"))) return failStage7("Missing MANIFEST_MALFORMED_JSON");
    if (!hasIssueCode(report, QStringLiteral("MANIFEST_HEADER_INVALID"))) return failStage7("Missing MANIFEST_HEADER_INVALID");
    if (!hasIssueCode(report, QStringLiteral("PACK_FOLDER_TYPE_MISMATCH"))) return failStage7("Missing PACK_FOLDER_TYPE_MISMATCH");
    if (!hasIssueCode(report, QStringLiteral("RUNTIME_ENGINE_TOO_OLD"))) return failStage7("Missing RUNTIME_ENGINE_TOO_OLD");
    if (!hasIssueCode(report, QStringLiteral("SCRIPT_EXPERIMENTAL_API"))) return failStage7("Missing SCRIPT_EXPERIMENTAL_API");
    if (!hasIssueCode(report, QStringLiteral("SCRIPT_INTERNAL_MODULE"))) return failStage7("Missing SCRIPT_INTERNAL_MODULE");
    if (!hasIssueCode(report, QStringLiteral("DEP_MISSING"))) return failStage7("Missing DEP_MISSING");
    if (!hasIssueCode(report, QStringLiteral("DEP_VERSION_MISMATCH"))) return failStage7("Missing DEP_VERSION_MISMATCH");
    if (!hasIssueCode(report, QStringLiteral("DEP_CYCLE"))) return failStage7("Missing DEP_CYCLE");
    if (!hasIssueCode(report, QStringLiteral("CONFLICT_DUPLICATE_UUID"))) return failStage7("Missing CONFLICT_DUPLICATE_UUID");
    if (!hasIssueCode(report, QStringLiteral("CONFLICT_DUPLICATE_MODULE_UUID"))) return failStage7("Missing CONFLICT_DUPLICATE_MODULE_UUID");
    if (!hasIssueCode(report, QStringLiteral("WORLD_REF_MISSING_PACK"))) return failStage7("Missing WORLD_REF_MISSING_PACK");
    if (report.coverage.runtimeDisclaimer.isEmpty()) return failStage7("Missing honest static-vs-runtime disclaimer.");

    // Serialization checks
    const QJsonObject json = report.toJson();
    if (json.value(QStringLiteral("items")).toArray().size() != report.totalItems())
        return failStage7("JSON report item count mismatch.");
    const QString md = report.toMarkdown();
    if (!md.contains(QStringLiteral("# Endstone Manager Compatibility Report")) || !md.contains(QStringLiteral("DEP_CYCLE")))
        return failStage7("Markdown report missing expected sections.");

    // 2. Unknown Bedrock version produces honest Unknown status
    QTemporaryDir tmpUnknown;
    writeJsonFile(tmpUnknown.path() + "/behavior_packs/ok_bp/manifest.json",
                  makePackManifest("OkBP",
                                   "eeeeeeee-eeee-4eee-8eee-eeeeeeeeeee1",
                                   "eeeeeeee-eeee-4eee-8eee-eeeeeeeeeee2",
                                   "data"));
    const ServerDefinition unknownSrv = makeTestServer(QStringLiteral("s7-unk"), QStringLiteral("UnknownSrv"), tmpUnknown.path(), QString{});
    const CompatibilityReport unkReport = scanServerBlocking(unknownSrv);
    if (!hasIssueCode(unkReport, QStringLiteral("ENGINE_UNKNOWN")) || unkReport.unknownCount() < 1)
        return failStage7("Expected ENGINE_UNKNOWN and Unknown status when server Bedrock version is empty.");

    // 3. Untrusted archive security tests
    const QString traversalZip = tmp.filePath("traversal.mcpack");
    if (!writeZipWithEntries(traversalZip, {{"../evil.json", "{}"}})) return failStage7("Failed to create traversal ZIP.");
    if (!hasItemIssueCode(scanArchiveFile(traversalZip, server), QStringLiteral("ARCHIVE_PATH_TRAVERSAL")))
        return failStage7("Traversal archive was not rejected.");

    const QString absZip = tmp.filePath("absolute.mcpack");
    if (!writeZipWithEntries(absZip, {{"Xetc/passwd", "root"}})) return failStage7("Failed to create absolute-path ZIP.");
    {
        QFile f(absZip);
        if (!f.open(QIODevice::ReadWrite)) return failStage7("Failed to patch absolute-path ZIP.");
        QByteArray raw = f.readAll();
        raw.replace("Xetc/passwd", "/etc/passwd");
        f.seek(0);
        f.write(raw);
    }
    if (!hasItemIssueCode(scanArchiveFile(absZip, server), QStringLiteral("ARCHIVE_PATH_TRAVERSAL")))
        return failStage7("Absolute-path archive was not rejected.");

    const QString deepZip = tmp.filePath("deep.mcpack");
    if (!writeZipWithEntries(deepZip, {{"a/b/c/d/e/f/g/h/i/j/k/l/m/n/o/p/q/r/manifest.json", "{}"}}))
        return failStage7("Failed to create deep ZIP.");
    if (!hasItemIssueCode(scanArchiveFile(deepZip, server), QStringLiteral("ARCHIVE_DEPTH_LIMIT")))
        return failStage7("Deeply nested archive was not rejected.");

    ScanLimits tightLimits;
    tightLimits.maxArchiveEntries = 2;
    const QString entryBomZip = tmp.filePath("entries.mcpack");
    if (!writeZipWithEntries(entryBomZip, {{"a.txt", "1"}, {"b.txt", "2"}, {"c.txt", "3"}}))
        return failStage7("Failed to create entry-limit ZIP.");
    if (!hasItemIssueCode(scanArchiveFile(entryBomZip, server, tightLimits), QStringLiteral("ARCHIVE_ENTRY_LIMIT")))
        return failStage7("Entry-limit archive was not rejected.");

    const QString badZip = tmp.filePath("corrupt.mcpack");
    writeTextFile(badZip, "NOT_A_ZIP_HEADER");
    if (!hasItemIssueCode(scanArchiveFile(badZip, server), QStringLiteral("ARCHIVE_CORRUPT")))
        return failStage7("Corrupt archive was not rejected.");

    // 4. Cancellation check
    std::atomic_bool cancelled{true};
    const CompatibilityReport cancelReport = scanServerBlocking(server, {}, {}, &cancelled);
    if (!cancelReport.cancelled)
        return failStage7("Blocking scan did not respect cancellation token.");

    // 5. Malformed world pack config check
    QTemporaryDir tmpWorld;
    writeTextFile(tmpWorld.path() + "/worlds/BadWorld/level.dat", QByteArray("stub", 4));
    writeTextFile(tmpWorld.path() + "/worlds/BadWorld/world_behavior_packs.json", "{ broken");
    const ServerDefinition badWorldSrv = makeTestServer(QStringLiteral("s7-bw"), QStringLiteral("BadWorldSrv"), tmpWorld.path());
    if (!hasIssueCode(scanServerBlocking(badWorldSrv), QStringLiteral("WORLD_CONFIG_MALFORMED")))
        return failStage7("Malformed world_behavior_packs.json was not flagged.");

    // 6. Async CompatibilityService test + stale completion safety
    CompatibilityService asyncSvc;
    int asyncFinishedCount = 0;
    QEventLoop asyncLoop;
    QTimer asyncTimer;
    asyncTimer.setSingleShot(true);
    QObject::connect(&asyncTimer, &QTimer::timeout, &asyncLoop, &QEventLoop::quit);
    QObject::connect(&asyncSvc, &CompatibilityService::scanFinished, &asyncLoop, [&](const CompatibilityReport &) {
        ++asyncFinishedCount;
        asyncLoop.quit();
    });
    asyncTimer.start(10000);
    asyncSvc.requestScan(server, {}, true);
    asyncLoop.exec();
    if (asyncFinishedCount != 1)
        return failStage7("Async CompatibilityService did not complete scan.");
    if (!asyncSvc.hasReport(server.id))
        return failStage7("Async CompatibilityService did not store completed report.");

    // 7. Stage 5 NotificationService integration: raise, deduplicate, and auto-resolve when fixed
    QTemporaryDir tmpNotif;
    ServerManager srvMgr(tmpNotif.path());
    MonitoringService mon(srvMgr);
    Maintenance maint(srvMgr, mon);
    auto *mockNotifier = new alerts::MockDesktopNotifier();
    alerts::NotificationService notifSvc(srvMgr, mon, maint, tmpNotif.filePath("history.json"), mockNotifier);
    mockNotifier->setParent(&notifSvc);

    notifSvc.syncCompatibilityReport(report, 1000);
    int contentAlertsBefore = 0;
    for (const auto &rec : notifSvc.history())
        if (rec.category == alerts::AlertCategory::Content && rec.state == alerts::AlertState::Active)
            ++contentAlertsBefore;
    if (contentAlertsBefore == 0)
        return failStage7("Compatibility issues did not raise Content alerts in NotificationService.");

    // Resync same report -> deduplicated (active count must not double)
    notifSvc.syncCompatibilityReport(report, 2000);
    int contentAlertsDup = 0;
    for (const auto &rec : notifSvc.history())
        if (rec.category == alerts::AlertCategory::Content && rec.state == alerts::AlertState::Active)
            ++contentAlertsDup;
    if (contentAlertsDup != contentAlertsBefore)
        return failStage7("Duplicate compatibility report sync did not deduplicate Content alerts.");

    // Clean report -> previously active Content alerts auto-resolve
    CompatibilityReport cleanReport;
    cleanReport.serverId = report.serverId;
    cleanReport.serverName = report.serverName;
    cleanReport.scannedAtUtc = QDateTime::currentDateTimeUtc();
    notifSvc.syncCompatibilityReport(cleanReport, 3000);
    int contentAlertsAfter = 0;
    for (const auto &rec : notifSvc.history())
        if (rec.category == alerts::AlertCategory::Content && rec.state == alerts::AlertState::Active)
            ++contentAlertsAfter;
    if (contentAlertsAfter != 0)
        return failStage7("Clean rescan did not auto-resolve active Content alerts.");

    std::fprintf(stdout, "[Stage 7] Part A Compatibility Intelligence checks passed (%d items, %d issues).\n",
                 report.totalItems(), report.totalIssues());
    return 0;
}

int testSoundSystemPart()
{
    QSettings settings;
    settings.remove(QStringLiteral("audio"));

    QWidget dummyWindow;
    auto mock = std::make_unique<MockSoundBackend>();
    MockSoundBackend *rawMock = mock.get();
    SoundManager mgr(&dummyWindow, std::move(mock));

    // 1. Verify every SoundEvent maps to an existing bundled manifest asset
    const QStringList assets = mgr.manifestAssets();
    if (assets.isEmpty())
        return failStage7("Sound manifest asset list is empty.");
    for (int i = 0; i < static_cast<int>(SoundEvent::Count); ++i) {
        const QString id = soundEventId(static_cast<SoundEvent>(i));
        if (!assets.contains(id))
            return failStage7(QStringLiteral("SoundEvent %1 maps to missing manifest asset '%2'.").arg(i).arg(id));
    }

    // 2. Defaults check: hover sounds MUST be off by default
    if (mgr.currentSettings().hoverEnabled)
        return failStage7("Hover sounds must be disabled by default.");

    // 3. Normal playback & volume scaling
    SoundSettings s = SoundSettings::defaults();
    s.masterVolume = 80;
    s.categoryVolume[static_cast<size_t>(SoundCategory::ServerLifecycle)] = 50;
    mgr.applySettings(s, true);
    if (!mgr.playEvent(SoundEvent::ServerOnline, false, 1000))
        return failStage7("Expected ServerOnline sound to play.");
    if (rawMock->played().size() != 1)
        return failStage7("Expected 1 recorded mock sound playback.");
    if (qAbs(rawMock->played().first().volume - 0.40) > 0.01)
        return failStage7(QStringLiteral("Unexpected scaled volume: %1").arg(rawMock->played().first().volume));

    // 4. Cooldown / deduplication burst suppression
    if (mgr.playEvent(SoundEvent::ServerOnline, false, 1050))
        return failStage7("Expected duplicate burst event within cooldown to be suppressed.");
    if (!mgr.playEvent(SoundEvent::ServerOnline, false, 1300))
        return failStage7("Expected event after cooldown to play.");

    // 5. Mute & master disable suppress normal events, preview still works
    mgr.toggleMute();
    if (mgr.playEvent(SoundEvent::UiClick, false, 2000))
        return failStage7("Muted SoundManager should suppress non-preview playback.");
    if (!mgr.playEvent(SoundEvent::UiClick, true, 2050))
        return failStage7("Preview playback should bypass mute.");
    mgr.toggleMute();

    // 6. Category disable suppresses only that category
    s = mgr.currentSettings();
    s.categoryEnabled[static_cast<size_t>(SoundCategory::Players)] = false;
    mgr.applySettings(s, true);
    if (mgr.playEvent(SoundEvent::PlayerJoin, false, 3000))
        return failStage7("Disabled Players category should not play.");
    if (!mgr.playEvent(SoundEvent::CompatScanClean, false, 3100))
        return failStage7("Enabled Success category should still play.");

    // 7. Quiet mode suppresses normal playback
    s.quietMode = true;
    mgr.applySettings(s, true);
    if (mgr.playEvent(SoundEvent::AlertInfo, false, 4000))
        return failStage7("Quiet mode should suppress non-preview playback.");
    s.quietMode = false;
    mgr.applySettings(s, true);

    // 8. Simultaneous playback limit (4) drops Normal, allows Critical
    rawMock->setActiveVoiceCount(4);
    if (mgr.playEvent(SoundEvent::UiClick, false, 5000))
        return failStage7("Normal event should be dropped at simultaneous voice cap.");
    if (!mgr.playEvent(SoundEvent::AlertCritical, false, 5100))
        return failStage7("Critical event should bypass normal voice cap check.");
    rawMock->setActiveVoiceCount(0);

    // 9. Missing asset & unavailable device & backend failure handled gracefully
    if (mgr.play("nonexistent/missing_cue", false, 6000))
        return failStage7("Missing asset must fail gracefully.");
    rawMock->setAvailable(false);
    if (mgr.playEvent(SoundEvent::UiClick, false, 7000))
        return failStage7("Unavailable backend must return false gracefully.");
    rawMock->setAvailable(true);
    rawMock->setShouldFail(true, QStringLiteral("Device lost"));
    if (mgr.playEvent(SoundEvent::UiClick, false, 8000))
        return failStage7("Failing backend must return false gracefully.");
    if (mgr.lastError() != QLatin1String("Device lost"))
        return failStage7("Backend error message was not propagated.");
    rawMock->setShouldFail(false);

    // 10. Settings persistence round-trip & reset
    s.masterVolume = 33;
    s.hoverEnabled = true;
    s.save();
    const SoundSettings reloaded = SoundSettings::load();
    if (reloaded.masterVolume != 33 || !reloaded.hoverEnabled)
        return failStage7("SoundSettings persistence round-trip failed.");
    mgr.resetSettings(true);
    if (mgr.currentSettings().hoverEnabled || mgr.currentSettings().masterVolume != 55)
        return failStage7("resetSettings() did not restore defaults.");

    // 11. Safe shutdown calls stopAll()
    int stopBefore = rawMock->stopAllCount();
    mgr.stopAll();
    if (rawMock->stopAllCount() <= stopBefore)
        return failStage7("stopAll() did not forward to backend.");

    // 12. Stage 8 audio priority & severity routing regressions (inspect exact SoundPlayRequest)
    mgr.resetSettings(false);
    rawMock->clear();
    auto checkLast = [&](const QString &label, const char *expectedAsset,
                         SoundCategory expectedCat, SoundPriority expectedPrio) -> bool {
        if (rawMock->played().isEmpty()) {
            failStage7(label + QStringLiteral(": no SoundPlayRequest recorded."));
            return false;
        }
        const auto &req = rawMock->played().last();
        if (req.assetPath != QLatin1String(expectedAsset)) {
            failStage7(label + QStringLiteral(": asset mismatch expected=%1 actual=%2").arg(expectedAsset, req.assetPath));
            return false;
        }
        if (req.category != expectedCat) {
            failStage7(label + QStringLiteral(": category mismatch."));
            return false;
        }
        if (req.priority != expectedPrio) {
            failStage7(label + QStringLiteral(": priority mismatch expected=%1 actual=%2")
                .arg(static_cast<int>(expectedPrio)).arg(static_cast<int>(req.priority)));
            return false;
        }
        return true;
    };

    // Typed CompatScanCritical shares asset "notifications/error" with legacy High,
    // but MUST preserve Critical priority through playInternal().
    if (!mgr.playEvent(SoundEvent::CompatScanCritical, false, 10000)
        || !checkLast("CompatScanCritical", "notifications/error", SoundCategory::WarningsErrors, SoundPriority::Critical))
        return 1;
    // Legacy string call still uses filename inference (High)
    if (!mgr.play("notifications/error", false, 12000)
        || !checkLast("legacy notifications/error", "notifications/error", SoundCategory::WarningsErrors, SoundPriority::High))
        return 1;
    // Repeated critical within cooldown (1000ms) is still suppressed
    if (mgr.playEvent(SoundEvent::CompatScanCritical, false, 10500))
        return failStage7("Duplicate CompatScanCritical within cooldown was not suppressed.");
    if (!mgr.playEvent(SoundEvent::CompatScanWarning, false, 14000)
        || !checkLast("CompatScanWarning", "content/warning", SoundCategory::WarningsErrors, SoundPriority::High))
        return 1;
    if (!mgr.playEvent(SoundEvent::AlertCritical, false, 16000)
        || !checkLast("AlertCritical", "notifications/critical", SoundCategory::WarningsErrors, SoundPriority::Critical))
        return 1;
    if (!mgr.playEvent(SoundEvent::AlertError, false, 18000)
        || !checkLast("AlertError", "notifications/error", SoundCategory::WarningsErrors, SoundPriority::High))
        return 1;
    if (!mgr.playEvent(SoundEvent::AlertWarning, false, 20000)
        || !checkLast("AlertWarning", "notifications/warning", SoundCategory::WarningsErrors, SoundPriority::High))
        return 1;
    if (!mgr.playEvent(SoundEvent::AlertInfo, false, 22000)
        || !checkLast("AlertInfo", "notifications/notice", SoundCategory::Alerts, SoundPriority::Normal))
        return 1;

    // Critical preemption at voice cap (4): allowed when non-critical voices active, blocked when all 4 are critical.
    rawMock->setActiveVoiceCount(4);
    rawMock->setActiveCriticalVoiceCount(1);
    if (!mgr.playEvent(SoundEvent::CompatScanCritical, false, 25000))
        return failStage7("Critical event should preempt non-critical voice at cap 4.");
    rawMock->setActiveCriticalVoiceCount(4);
    if (mgr.playEvent(SoundEvent::AlertCritical, false, 27000))
        return failStage7("Critical event must not overwrite when all 4 active voices are critical.");
    rawMock->setActiveVoiceCount(0);
    rawMock->setActiveCriticalVoiceCount(0);

    // Stage 5 NotificationService soundCueRequested preserves Critical severity with single emit.
    QTemporaryDir tmpAudioNotif;
    ServerManager audioSrvMgr(tmpAudioNotif.path());
    MonitoringService audioMon(audioSrvMgr);
    Maintenance audioMaint(audioSrvMgr, audioMon);
    auto *audioNotifier = new alerts::MockDesktopNotifier();
    alerts::NotificationService audioNotifSvc(audioSrvMgr, audioMon, audioMaint,
                                              tmpAudioNotif.filePath("history.json"), audioNotifier);
    audioNotifier->setParent(&audioNotifSvc);
    auto np = audioNotifSvc.preferences();
    np.enabled = true;
    np.soundEnabled = true;
    np.quietMode = false;
    audioNotifSvc.setPreferences(np, false);

    QList<alerts::AlertSoundCue> emittedCues;
    QObject::connect(&audioNotifSvc, &alerts::NotificationService::soundCueRequested,
                     [&](alerts::AlertSoundCue cue) { emittedCues.append(cue); });
    alerts::AlertEventInput critIn;
    critIn.dedupKey = QStringLiteral("audio-prio-crit");
    critIn.category = alerts::AlertCategory::Content;
    critIn.severity = alerts::AlertSeverity::Critical;
    critIn.title = QStringLiteral("Critical Audio Test");
    critIn.description = QStringLiteral("Testing typed cue routing.");
    audioNotifSvc.ingestEvent(critIn, 30000);
    if (emittedCues.size() != 1 || emittedCues.first() != alerts::AlertSoundCue::Critical)
        return failStage7("Stage 5 critical alert did not emit exactly one AlertSoundCue::Critical.");

    // 13. v1.9.0 audio overhaul: 48 kHz manifest, new WorldPrep/Update events, and schema v3->v4 migration
    {
        QFile manifestFile(QStringLiteral(":/audio/manifest.json"));
        if (!manifestFile.open(QIODevice::ReadOnly))
            return failStage7("Could not open bundled :/audio/manifest.json.");
        const auto mObj = QJsonDocument::fromJson(manifestFile.readAll()).object();
        if (mObj.value(QStringLiteral("sampleRate")).toInt() != 48000)
            return failStage7("Expected bundled sound library sampleRate to be 48000 Hz.");
        for (SoundEvent ev : {SoundEvent::WorldPrepStart, SoundEvent::WorldPrepPause,
                              SoundEvent::WorldPrepComplete, SoundEvent::UpdateAvailable}) {
            if (!mgr.playEvent(ev, false, 40000 + static_cast<int>(ev) * 500))
                return failStage7(QStringLiteral("Expected v1.9.0 SoundEvent %1 to play.").arg(soundEventId(ev)));
        }
        // Simulate schema v3 settings where UI/Nav/Dialogs were forced off, verify v4 migration restores them
        // while preserving user's muted and masterVolume preferences.
        QSettings st;
        st.remove(QStringLiteral("audio"));
        st.beginGroup(QStringLiteral("audio"));
        st.setValue(QStringLiteral("schemaVersion"), 3);
        st.setValue(QStringLiteral("muted"), true);
        st.setValue(QStringLiteral("master"), 42);
        st.setValue(QStringLiteral("catEnabled/ui"), false);
        st.setValue(QStringLiteral("catEnabled/navigation"), false);
        st.setValue(QStringLiteral("catEnabled/dialogs"), false);
        st.setValue(QStringLiteral("catEnabled/backups"), false);
        st.endGroup();
        const SoundSettings migrated = SoundSettings::load();
        if (!migrated.muted || migrated.masterVolume != 42)
            return failStage7("Schema v3->v4 migration lost user muted/masterVolume preferences.");
        if (!migrated.categoryEnabled[static_cast<size_t>(SoundCategory::Interface)]
            || !migrated.categoryEnabled[static_cast<size_t>(SoundCategory::Navigation)]
            || !migrated.categoryEnabled[static_cast<size_t>(SoundCategory::Dialogs)]) {
            return failStage7("Schema v3->v4 migration did not re-enable UI/Navigation/Dialogs cues.");
        }
        if (migrated.categoryEnabled[static_cast<size_t>(SoundCategory::BackgroundOps)])
            return failStage7("Schema v3->v4 migration unexpectedly altered unrelated BackgroundOps preference.");
    }

    std::fprintf(stdout, "[Stage 7] Part B Sound Effects System checks passed (%lld manifest assets verified + priority regressions).\n",
                 static_cast<long long>(assets.size()));
    return 0;
}

} // namespace

int runPhase30ModernizationStage7(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage7-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QSettings settings;
    const auto savedLight = settings.value(QStringLiteral("appearance/light"));
    const auto savedOnboarding = settings.value(QStringLiteral("onboarding/seen"));
    settings.beginGroup(QStringLiteral("audio"));
    const QStringList audioKeys = settings.allKeys();
    QHash<QString, QVariant> savedAudio;
    for (const QString &k : audioKeys)
        savedAudio.insert(k, settings.value(k));
    settings.endGroup();

    struct RestoreGuard {
        QSettings &s;
        QVariant light, onboarding;
        QHash<QString, QVariant> audio;
        ~RestoreGuard() {
            if (light.isValid()) s.setValue(QStringLiteral("appearance/light"), light);
            else s.remove(QStringLiteral("appearance/light"));
            if (onboarding.isValid()) s.setValue(QStringLiteral("onboarding/seen"), onboarding);
            else s.remove(QStringLiteral("onboarding/seen"));
            s.remove(QStringLiteral("audio"));
            s.beginGroup(QStringLiteral("audio"));
            for (auto it = audio.cbegin(); it != audio.cend(); ++it)
                s.setValue(it.key(), it.value());
            s.endGroup();
        }
    } guard{settings, savedLight, savedOnboarding, savedAudio};

    if (const int rc = testCompatibilityPart(); rc != 0)
        return rc;
    if (const int rc = testSoundSystemPart(); rc != 0)
        return rc;

    QTemporaryDir dataDir;
    if (!dataDir.isValid()) return failStage7("Could not create temporary UI test directory.");

    // Seed a server with realistic packs so the Compatibility tab screenshots are rich and genuine.
    const QString srvDir = dataDir.filePath("demo-server");
    writeJsonFile(srvDir + "/behavior_packs/ok_bp/manifest.json",
                  makePackManifest("Survival QoL Pack",
                                   "10101010-1010-4010-8010-101010101010",
                                   "10101010-1010-4010-8010-101010101011",
                                   "data"));
    writeJsonFile(srvDir + "/behavior_packs/broken_bp/manifest.json",
                  makePackManifest("Outdated Script Pack",
                                   "20202020-2020-4020-8020-202020202020",
                                   "20202020-2020-4020-8020-202020202021",
                                   "script", {1, 0, 0}, {1, 99, 0},
                                   QJsonArray{QJsonObject{{"uuid", "30303030-3030-4030-8030-303030303030"}, {"version", QJsonArray{1, 0, 0}}}}));
    writeTextFile(srvDir + "/behavior_packs/broken_bp/scripts/main.js", "// test\n");
    writeJsonFile(srvDir + "/behavior_packs/beta_bp/manifest.json",
                  makePackManifest("Experimental Tools",
                                   "40404040-4040-4040-8040-404040404040",
                                   "40404040-4040-4040-8040-404040404041",
                                   "script", {1, 2, 0}, {1, 21, 0},
                                   QJsonArray{QJsonObject{{"module_name", "@minecraft/server"}, {"version", "1.14.0-beta"}}}));
    writeTextFile(srvDir + "/behavior_packs/beta_bp/scripts/main.js", "// test\n");

    ServerDefinition def = makeTestServer(QStringLiteral("ui-srv"), QStringLiteral("Main Survival"), srvDir);
    writeJsonFile(dataDir.filePath("servers.json"), QJsonObject{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("activeServer"), def.id},
        {QStringLiteral("servers"), QJsonArray{def.toJson()}}
    });

    settings.setValue(QStringLiteral("appearance/light"), false);
    settings.setValue(QStringLiteral("onboarding/seen"), true);

    MainWindow window(nullptr, dataDir.path());
    window.resize(1320, 860);
    window.show();
    pumpMs(120);

    // Compatibility tab
    window.navigate(Page::Content, QStringLiteral("compatibility"));
    pumpMs(120);
    if (!window.contentWorkspace_ || !window.contentWorkspace_->compatibilityPage())
        return failStage7("CompatibilityPage was not created inside ContentWorkspace.");

    saveShot(&window, screenshotDir, QStringLiteral("04-compat-empty.png"));

    int uiScanCount = 0;
    QEventLoop uiScanLoop;
    QTimer uiScanTimer;
    uiScanTimer.setSingleShot(true);
    QObject::connect(&uiScanTimer, &QTimer::timeout, &uiScanLoop, &QEventLoop::quit);
    QObject::connect(&window.contentWorkspace_->compatibilityService(),
                     &content::compat::CompatibilityService::scanFinished,
                     &uiScanLoop,
                     [&](const content::compat::CompatibilityReport &) {
                         ++uiScanCount;
                         uiScanLoop.quit();
                     });
    uiScanTimer.start(10000);
    window.contentWorkspace_->compatibilityPage()->startScan(true);
    uiScanLoop.exec();
    if (uiScanCount < 1)
        return failStage7("UI Compatibility scan did not finish.");
    pumpMs(150);

    saveShot(&window, screenshotDir, QStringLiteral("01-compat-dark.png"));

    // Select incompatible item to show rich diagnostics
    if (auto *list = window.contentWorkspace_->compatibilityPage()->findChild<QListWidget *>(QStringLiteral("compatItemList"))) {
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->text().contains(QStringLiteral("Outdated Script Pack"))) {
                list->setCurrentRow(i);
                break;
            }
        }
    }
    saveShot(&window, screenshotDir, QStringLiteral("03-compat-detail-issues.png"));

    // Light theme compatibility
    window.light_ = true;
    window.applyAppearance();
    saveShot(&window, screenshotDir, QStringLiteral("02-compat-light.png"));

    // Narrow layout compatibility
    window.resize(940, 700);
    saveShot(&window, screenshotDir, QStringLiteral("05-compat-narrow.png"));

    // Sound & Audio settings tab
    window.resize(1320, 860);
    window.light_ = false;
    window.applyAppearance();
    window.openApplicationSettings(QStringLiteral("audio"));
    pumpMs(320);
    if (!window.soundSettingsPage_)
        return failStage7("SoundSettingsPage was not created inside Settings workspace.");
    saveShot(&window, screenshotDir, QStringLiteral("06-sound-settings-dark.png"));

    // Muted state
    window.sounds_->toggleMute();
    window.soundSettingsPage_->loadFromManager();
    saveShot(&window, screenshotDir, QStringLiteral("08-sound-settings-muted.png"));
    window.sounds_->toggleMute();

    // Light theme sound settings
    window.light_ = true;
    window.applyAppearance();
    saveShot(&window, screenshotDir, QStringLiteral("07-sound-settings-light.png"));

    // Narrow sound settings
    window.resize(940, 720);
    saveShot(&window, screenshotDir, QStringLiteral("09-sound-settings-narrow.png"));

    window.close();

    std::fprintf(stdout, "[Stage 7] ALL Modernization Stage 7 tests PASSED.\n");
    return 0;
}
