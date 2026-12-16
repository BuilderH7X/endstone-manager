#include "content/ContentTransaction.hpp"
#include "content/ImportReview.hpp"
#include "content/PackageArchive.hpp"
#include "content/ServerFiles.hpp"
#include "content/Worlds.hpp"
#include "content/Plugins.hpp"
#include "services/ServerInstaller.hpp"
#include "services/LeviLaminaPlan.hpp"
#include "services/LeviCatalogue.hpp"
#include "services/OptimizerIntegration.hpp"
#include "services/LoaderMigration.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/components/Artwork.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtEndian>
#include <algorithm>
#include <cstdio>

namespace {
int fail(const QString &error)
{
    std::fprintf(stderr, "Phase 7: %s\n", qPrintable(error));
    return 1;
}

bool createWorldFixture(const QDir &root, const QString &name)
{
    const QDir world(root.filePath("worlds/" + name));
    QByteArray level(12, '\0');
    qToLittleEndian<quint32>(10, level.data());
    qToLittleEndian<quint32>(4, level.data() + 4);
    level[8] = char(10);
    return QDir().mkpath(world.filePath("db"))
        && content::saveBytes(world.filePath("level.dat"), level)
        && content::saveBytes(world.filePath("levelname.txt"), name.toUtf8())
        && content::saveBytes(world.filePath("db/CURRENT"), "MANIFEST-000001\n");
}
}

int runPhase7Workspace()
{
    const QTemporaryDir temp;
    if (!temp.isValid()) return fail("Temporary workspace unavailable.");
    QElapsedTimer clock;
    clock.start();
    const QDir root(temp.filePath("Server"));
    if (!QDir().mkdir(root.absolutePath())) return fail("Could not prepare the server fixture.");
    ServerDefinition server;
    server.name = "Harbor Workshop";
    server.directory = root.absolutePath();
    server.executable = QApplication::applicationFilePath();
    server.id = "phase7-fixture";
    {
        ServerManager manager(temp.filePath("registry"));
        if (const auto error = manager.store(server); !error.isEmpty()) return fail(error);
    }
    using F = content::FileAction;
    const auto file = [&](F action, const QStringList &sources, const QString &dest = {}) {
        const auto error = content::changeServerFiles(server, action, sources, dest);
        if (!error.isEmpty()) std::fprintf(stderr, "File fixture: %s\n", qPrintable(error));
        return error.isEmpty();
    };
    const QString unicode = QString::fromUtf8("notes/世界.json");
    if (!file(F::CreateFolder, {}, "notes") || !file(F::CreateFolder, {}, "copy")
        || !file(F::CreateFile, {}, unicode)
        || !content::editServerFile(server, unicode, {}, "{\"test\":true}").isEmpty()
        || content::editServerFile(server, unicode, {}, "{\"stale\":true}").isEmpty()
        || content::editServerFile(server, unicode, "{\"test\":true}", "invalid").isEmpty()
        || !file(F::Copy, {unicode}, "copy") || !file(F::Rename, {unicode}, "notes/renamed.json")
        || !file(F::Move, {"notes/renamed.json"}, "copy")
        || !file(F::Duplicate, {"copy/renamed.json"}, "notes/duplicate.json")
        || !file(F::Compress, {"copy"}, "archive.zip")
        || !file(F::Extract, {"archive.zip"}, "expanded")
        || !QFileInfo(root.filePath("expanded/copy/renamed.json")).isFile()
        || !file(F::Remove, {"expanded"})
        || !content::Transaction::rollbackLatest(server.directory).isEmpty()
        || !QFileInfo(root.filePath("expanded/copy/renamed.json")).isFile())
        return fail("File operation, validation, ZIP round trip, or recovery failed.");
    const QDir levi(temp.filePath("levi-layout"));
    const auto manifest = levi.filePath("mods/LeviLamina/manifest.json");
    if (!QDir().mkpath(levi.filePath("mods/LeviLamina"))
        || !content::saveBytes(levi.filePath("mods/LeviLamina/LeviLamina.dll"), "layout fixture")
        || !content::saveBytes(manifest, R"({"name":"LeviLamina","entry":"LeviLamina.dll","version":"26.60.14","type":"preload-native"})")
        || !ServerInstaller::leviLaminaVersion(levi.path()).isEmpty()
        || !content::saveBytes(levi.filePath("bedrock_server_mod.exe"), "layout fixture")
        || ServerInstaller::leviLaminaVersion(levi.path()) != "26.60.14"
        || !content::saveBytes(manifest, R"({"name":"LeviLamina","entry":"../invalid.dll","version":"26.60.14","type":"preload-native"})")
        || !ServerInstaller::leviLaminaVersion(levi.path()).isEmpty())
        return fail("LeviLamina layout detection accepted incomplete or malformed metadata.");
    auto leviDefinition = server;
    leviDefinition.leviLamina = "26.60.14";
    const auto restored = ServerDefinition::fromJson(leviDefinition.toJson());
    if (restored.leviLamina != leviDefinition.leviLamina || !versionSummary(restored).startsWith("LeviLamina 26.60.14")
        || !ServerDefinition::fromJson(server.toJson()).leviLamina.isEmpty())
        return fail("LeviLamina version metadata did not preserve existing registry compatibility.");
    const auto modDirectory = levi.filePath("mods/FixtureMod");
    QByteArray dll(90, '\0');
    dll.replace(0, 2, "MZ");
    qToLittleEndian<quint32>(64, dll.data() + 60);
    dll.replace(64, 4, QByteArray("PE\0\0", 4));
    qToLittleEndian<quint16>(0x8664, dll.data() + 68);
    qToLittleEndian<quint16>(0x2000, dll.data() + 86);
    qToLittleEndian<quint16>(0x20b, dll.data() + 88);
    leviDefinition.directory = levi.path();
    if (!QDir().mkpath(modDirectory) || !QDir().mkpath(levi.filePath(".lip"))
        || !content::saveBytes(QDir(modDirectory).filePath("test.dll"), dll)
        || !content::saveBytes(QDir(modDirectory).filePath("manifest.json"),
            R"({"name":"FixtureMod","entry":"test.dll","version":"1.2.3","type":"native","dependencies":[{"name":"MissingMod","version":"^2.0.0"}]})")
        || !content::saveBytes(levi.filePath(".lip/state.json"),
            R"({"format":4,"side":"server","platform":"win-x64","packages":[{"manifest":{"id":"github.com/example/FixtureMod"},"files":["mods/FixtureMod/manifest.json"]}]})"))
        return fail("Could not write the LeviLamina inventory fixture.");
    const auto mods = content::installedPlugins(leviDefinition, {});
    const auto match = std::ranges::find_if(mods, [](const auto &mod) { return mod.name == "FixtureMod"; });
    if (match == mods.end() || match->version != "1.2.3" || !match->error.isEmpty()
        || match->source != "github.com/example/FixtureMod" || match->compatibility != "Requires Runtime Verification"
        || match->requiresPlugins != QStringList{"MissingMod ^2.0.0"} || match->warnings.isEmpty())
        return fail("LeviLamina inventory lost on-disk metadata or overstated verification.");
    auto migrationSource = server;
    migrationSource.endstone = "0.11.17";
    migrationSource.minecraft = "1.26.70.3";
    const auto migration = loaderMigrationReport(migrationSource);
    if (!migration.contains("Blocked: the target is older") || !migration.contains("LeviLamina 26.60.14"))
        return fail("Loader migration accepted a Bedrock downgrade.");
    if (installLeviLaminaSetup(temp.filePath("unused-cache"), root.path(), {}, false).isEmpty()
        || QFileInfo::exists(temp.filePath("unused-cache")))
        return fail("LeviLamina setup touched disk before terms acceptance.");
    const auto catalogue = parseLeviCatalogue(R"({"mods":[
        {"id":"github.com/example/server","name":"Manager fixture","owner":"example","side":["server"],
         "platform":["win-x64"],"games":{"server":["1.26.60"]},"url":"https://example.invalid/fake"},
        {"id":"github.com/example/client","name":"Client fixture","side":["client"],"platform":["win-x64"]},
        {"id":"github.com/example/..","name":"Malformed fixture","side":["server"],"platform":["win-x64"]}
    ]})");
    if (!catalogue.error.isEmpty() || catalogue.entries.size() != 1 || catalogue.entries.first().page.host() != "levimc.org"
        || catalogue.entries.first().bedrockVersions != QStringList{"1.26.60"} || parseLeviCatalogue("{}").error.isEmpty())
        return fail("The LeviMC catalogue lost declared compatibility or accepted an unsafe provider link.");
    const QByteArray reviewedPlan(
        "Dry run: would install bds 1.26.60 (3382 files)\n"
        "Dry run: would install bedrock-runtime-data 26.60.6-server.21 (1 file)\n"
        "Dry run: would install CrashLogger 1.4.0 (1 file)\n"
        "Dry run: would install levilamina-loc 1.7.0 (15 files)\n"
        "Dry run: would install PeEditor 3.9.3 (1 file)\n"
        "Dry run: would install PreLoader 1.16.8 (1 file)\n"
        "Dry run: would install LeviLamina 26.60.14 (3 files)\n"
        "Dry run: would create the directory mods/\n"
        "Dry run: nothing was changed.\n");
    if (reviewLeviLaminaPlan(reviewedPlan).packages.size() != 7
        || reviewLeviLaminaPlan(QByteArray(reviewedPlan).replace("3.9.3", "3.9.4")).error.isEmpty()
        || reviewLeviLaminaPlan(reviewedPlan + "Dry run: would uninstall ExistingMod 1.0.0 (1 file)\n").error.isEmpty())
        return fail("Lip preview accepted an unreviewed change.");
    auto tuningServer = server;
    tuningServer.endstone = "0.11.17";
    tuningServer.minecraft = "26.70";
    const QByteArray properties("max-threads=2\nmax-players=10\nunknown=keep\n");
    const auto configPath = root.filePath("server.properties");
    const QJsonArray settingsPlan{QJsonObject{{"property", "max-threads"}, {"original", 2}, {"proposed", 0}}};
    const QJsonObject tuning{{"schema_version", 1}, {"recommendations", settingsPlan}};
    const OptimizerAdvisorExport proposal{{}, {}, QJsonObject{
        {"schema_version", 1}, {"kind", "advisor"}, {"plugin", "1.0.0"}, {"endstone", "0.11.17"}, {"bedrock", "26.70"},
        {"tuning", tuning}}};
    if (!content::saveBytes(configPath, properties) || !applyOptimizerTuning(tuningServer, proposal).isEmpty()
        || content::boundedRead(configPath, 512) != "max-threads=0\nmax-players=10\nunknown=keep\n"
        || applyOptimizerTuning(tuningServer, proposal).isEmpty()
        || !content::Transaction::rollbackLatest(server.directory).isEmpty()
        || content::boundedRead(configPath, 512) != properties)
        return fail("Optimizer tuning ignored stale settings or lost rollback and unrelated configuration.");
    const auto importDirectory = temp.filePath("external-import");
    const auto importFile = temp.filePath("external.txt");
    if (!QDir().mkdir(importDirectory) || !content::saveBytes(importDirectory + "/readme.txt", "folder import")
        || !content::saveBytes(importFile, "file import")
        || !file(F::Import, {importFile, importDirectory}, "notes")
        || content::boundedRead(root.filePath("notes/external.txt"), 64) != "file import"
        || content::boundedRead(root.filePath("notes/external-import/readme.txt"), 64) != "folder import"
        || content::changeServerFiles(server, F::Import, {temp.path()}, "notes").isEmpty())
        return fail("External file and folder import regression.");
    if (content::fileAccess(server, "../outside") || content::fileAccess(server, "worlds/Level/db")
        || content::fileAccess(server, ".endstone-manager-content/credential") || content::fileAccess(server, "notes/password.txt"))
        return fail("The file manager accepted a protected path.");
    const std::atomic_bool cancelled{true};
    if (content::changeServerFiles(server, F::Copy, {"expanded"}, {}, &cancelled).isEmpty())
        return fail("Cancelled copy succeeded.");
#ifndef Q_OS_WIN
    if (!QFile::link(temp.path(), root.filePath("notes/external"))
        || content::fileAccess(server, "notes/external") || content::fileAccess(server, "notes/external/server.properties"))
        return fail("A linked path crossed the server file boundary.");
#endif
    if (!QDir().mkdir(root.filePath("large"))) return fail("Could not create large inventory fixture.");
    for (int i = 0; i < 1800; ++i)
        if (!content::saveBytes(root.filePath("large/" + QString::number(i) + ".txt"), {})) return fail("Inventory file creation failed.");
    clock.restart();
    if (content::serverFiles(server, "large").size() != 1800) return fail("Large directory listing omitted files.");
    std::fprintf(stderr, "File discovery: 1800 entries in %lld ms\n", static_cast<long long>(clock.elapsed()));
    using W = content::WorldAction;
    const auto world = [&](W action, const QString &name, const QString &target = {}) {
        const auto error = content::changeWorld(server, action, name, target);
        if (!error.isEmpty()) std::fprintf(stderr, "World fixture: %s\n", qPrintable(error));
        return error.isEmpty();
    };
    if (!createWorldFixture(root, QString::fromUtf8("Old 世界"))
        || !content::saveBytes(root.filePath("server.properties"), "level-name=Old 世界\nserver-port=19132\nserver-portv6=19133\n"))
        return fail("Bedrock directory fixture failed.");
    const QString original = QString::fromUtf8("Old 世界");
    clock.restart();
    if (content::discoverWorlds(server).size() != 1 || !world(W::Snapshot, original)) return fail("World discovery or snapshot failed.");
    const auto snapshots = content::worldSnapshots(server, original);
    const auto destination = temp.filePath("roundtrip.mcworld");
    if (snapshots.size() != 1 || !world(W::Export, original, destination)
        || !world(W::Import, "Imported", destination)
        || !world(W::Duplicate, "Imported", "Cloned")
        || !world(W::Activate, "Cloned")
        || !world(W::Rename, "Cloned", "Renamed")
        || !content::saveBytes(root.filePath("worlds/Old 世界/db/CURRENT"), "modified")
        || !world(W::Restore, original, snapshots.front())
        || content::boundedRead(root.filePath("worlds/Old 世界/db/CURRENT"), 640) != "MANIFEST-000001\n"
        || !world(W::Remove, "Imported")
        || readServerProperties(server.directory).value("level-name") != "Renamed"
        || content::discoverWorlds(server).size() != 2)
        return fail("World export/import, activation, rename, snapshot restore, or removal failed.");
    std::fprintf(stderr, "Synthetic world discovery, transfer and snapshot operations: %lld ms\n", static_cast<long long>(clock.elapsed()));
    const auto templatePath = temp.filePath("reviewed-template.mctemplate");
    if (!QFile::copy(destination, templatePath)) return fail("Could not copy the world template fixture.");
    const auto originalHash = content::sha256File(templatePath);
    const auto inspected = content::inspectImport(templatePath, server);
    if (inspected.kind != content::ImportReview::Kind::World || !inspected.error.isEmpty()
        || !content::applyImport(inspected, server, "Reviewed template").isEmpty()
        || !content::isBedrockWorldDirectory(root.filePath("worlds/Reviewed template"))
        || content::applyImport(inspected, server, "Reviewed template").isEmpty()
        || content::sha256File(templatePath) != originalHash
        || readServerProperties(server.directory).value("level-name") != "Renamed")
        return fail("Template review did not preserve the source and existing active world.");
    const auto protectedBundle = temp.filePath("protected-index-fixture.zip");
    const auto marker = temp.filePath("contents.json");
    if (!content::saveBytes(marker, "{}") || !content::writeZip(protectedBundle, temp.path(), {"contents.json"}).isEmpty()
        || content::inspectImport(protectedBundle, server).error.isEmpty())
        return fail("The universal review accepted an archive with a protected-content index.");
    clock.restart();
    if (bundledArtwork(":/artwork/dashboard_landscape.jpg", {780, 260}, 2.0).isNull()
        || !bundledArtwork(":/artwork/missing.jpg", {200, 200}).isNull())
        return fail("Artwork loading or missing-asset fallback failed.");
    std::fprintf(stderr, "High-DPI bundle artwork decode and resize: %lld ms\n", static_cast<long long>(clock.elapsed()));

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    const auto screenshots = qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS");
    const auto capture = [&](MainWindow &window, const QString &name) {
        if (screenshots.isEmpty()) return true;
        const auto clean = [&](QString text) {
            return text.replace(temp.path(), "D:/Bedrock/Fixture")
                .replace(QDir::toNativeSeparators(temp.path()), "D:\\Bedrock\\Fixture");
        };
        for (auto *entry : window.findChildren<QLabel *>()) {
            const auto safe = clean(entry->text());
            if (safe != entry->text()) entry->setText(safe);
        }
        for (auto *entry : window.findChildren<QLineEdit *>()) {
            const auto safe = clean(entry->text());
            if (safe != entry->text()) entry->setText(safe);
        }
        return window.grab().save(QDir(screenshots).filePath("phase7-" + name + ".png"));
    };
    QSettings().setValue("appearance/animations", false);
    MainWindow window(nullptr, temp.filePath("registry"));
    window.resize(1600, 900);
    window.show();
    QApplication::processEvents();
    const Page pages[]{Page::Dashboard, Page::Servers, Page::Console, Page::Players, Page::Performance,
        Page::Content, Page::Configuration, Page::Worlds};
    for (const auto page : pages) {
        auto *nav = window.findChild<QToolButton *>(pageIcon(page) + "Nav");
        if (!nav || !nav->isVisible()) return fail("Navigation button unavailable.");
        nav->click();
        QEventLoop events;
        QTimer::singleShot(160, &events, &QEventLoop::quit);
        events.exec();
        if (!capture(window, pageIcon(page))) return fail("Could not capture the UI page.");
    }
    window.findChild<QToolButton *>("performanceNav")->click();
    auto *perfTabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("performanceSectionTabs"));
    if (!perfTabs) return fail("Performance section tabs missing.");
    perfTabs->setCurrentId("metrics", true);
    auto *optimization = window.findChild<QPushButton *>("openOptimizationCenter");
    if (!optimization) return fail("Optimization Center entry point is missing.");
    optimization->click();
    if (!window.findChild<QPlainTextEdit *>("optimizationAdvisorReport")) return fail("Optimization Center did not open.");
    window.findChild<QToolButton *>("contentNav")->click();
    auto *contentTabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("contentSectionTabs"));
    if (!contentTabs) return fail("Content section tabs missing.");
    contentTabs->setCurrentId("extensions", true);
    auto *importButton = window.findChild<QPushButton *>("importContentButton");
    auto *enable = window.findChild<QPushButton *>("changeImportExtension");
    if (!importButton || !enable) return fail("Extension controls or contextual import action missing.");
    importButton->click();
    if (!window.findChild<QPlainTextEdit *>("importReviewDetails")) return fail("Default-enabled Add-on Manager did not open ImportPage.");
    contentTabs->setCurrentId("extensions", true);
    enable->click();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    if (window.findChild<QPlainTextEdit *>("importReviewDetails"))
        return fail("Disabling the import extension retained its page.");
    importButton->click();
    if (window.findChild<QPlainTextEdit *>("importReviewDetails")) return fail("Disabled import extension unexpectedly loaded ImportPage.");
    contentTabs->setCurrentId("extensions", true);
    enable->click();
    importButton->click();
    if (!window.findChild<QPlainTextEdit *>("importReviewDetails")) return fail("Import extension page was not created lazily.");
    contentTabs->setCurrentId("extensions", true);
    enable->click();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    if (window.findChild<QPlainTextEdit *>("importReviewDetails"))
        return fail("Disabling the import extension retained its page.");
    auto *remove = window.findChild<QPushButton *>("removeImportExtension");
    if (!remove) return fail("Built-in extension removal control is missing.");
    remove->click();
    if (enable->text() != "Install") return fail("Removing the import extension did not reset its installed state.");
    enable->click();
    if (enable->text() != "Enable" || window.findChild<QPlainTextEdit *>("importReviewDetails"))
        return fail("Installing the module unexpectedly enabled it.");
    window.findChild<QToolButton *>("dashboardNav")->click();
    window.resize(1280, 720);
    QApplication::processEvents();
    if (!capture(window, "compact-layout")) return fail("Could not capture compact layout.");
    auto *toggle = window.findChild<QToolButton *>("sidebarToggle");
    if (!toggle) return fail("Compact sidebar toggle missing.");
    toggle->click();
    QApplication::processEvents();
    if (!capture(window, "compact-sidebar")) return fail("Could not capture compact sidebar.");
    if (!screenshots.isEmpty()) {
        MainWindow empty(nullptr, temp.filePath("empty-registry"));
        empty.resize(1536, 1024);
        empty.show();
        QApplication::processEvents();
        if (!capture(empty, "no-server")) return fail("Could not capture dashboard with no server.");
    }
    return 0;
}
