#include "content/BedrockPacks.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"
#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QToolButton>
#include <QUuid>
#include <cstdio>
#include <miniz.h>

namespace {
bool zip(const QString &path, const QList<QPair<QByteArray, QByteArray>> &files)
{
    mz_zip_archive archive{};
    if (!mz_zip_writer_init_heap(&archive, 0, 0)) return false;
    bool success = true;
    for (const auto &[name, data] : files)
        if (!mz_zip_writer_add_mem(&archive, name.constData(), data.constData(), size_t(data.size()), MZ_BEST_SPEED)) success = false;
    void *data = nullptr;
    size_t size = 0;
    if (success) success = mz_zip_writer_finalize_heap_archive(&archive, &data, &size);
    const auto written = success && content::saveBytes(path, QByteArray::fromRawData(static_cast<char *>(data), qsizetype(size)));
    if (data) mz_free(data);
    mz_zip_writer_end(&archive);
    return written;
}
}

int runPhase6Content()
{
    const auto fail = [](const char *description) {
        std::fprintf(stderr, "Phase 6: %s\n", description);
        return 1;
    };
    QTemporaryDir root;
    if (!root.isValid()) return fail("Could not create fixture.");
    ServerDefinition server;
    server.directory = root.filePath("server");
    server.minecraft = "1.26.65.1";
    server.endstone = "0.11.16";
    QDir().mkpath(QDir(server.directory).filePath("worlds/Test"));
    QDir().mkpath(QDir(server.directory).filePath("worlds/Other"));
    const auto foreignDll = qEnvironmentVariable("ENDSTONE_TEST_FOREIGN_DLL");
    if (!foreignDll.isEmpty()) {
        const auto preview = content::inspectPlugin(foreignDll, server);
        if (preview.error != "The DLL has no exported Endstone plugin entry point."
            || !preview.hash.isEmpty() || content::installPlugin(server, preview, {}, "fixture").isEmpty()
            || QDir(server.directory).exists("plugins"))
            return fail("A valid foreign x64 DLL was not rejected before installation.");
        std::fprintf(stderr, "Foreign x64 DLL rejected before any plugin files were written.\n");
    }
    for (const auto &world : {"Test", "Other"})
        if (!content::saveBytes(QDir(server.directory).filePath("worlds/" + QString(world) + "/level.dat"), "fixture"))
            return fail("Could not write world markers.");
    if (content::engineVersion("26.65") != QVersionNumber(1, 26, 65)
        || !content::engineVersion("Java 26.4").isNull()
        || content::safeRelativePath("../escape") || content::safeRelativePath("pack/COM1.json")
        || content::safeRelativePath("pack/evil:stream") || content::safeRelativePath("C:/absolute")
        || content::safeRelativePath("pack/name.") || !content::safeRelativePath("sounds/normal.json"))
        return fail("Version normalization or path checks.");
    const auto manifest = [](const QString &name, const QString &kind, const QString &id, const QString &dep = {},
                             bool script = false) {
        const QJsonArray version{1, 0, 0};
        QJsonArray modules{QJsonObject{{"type", kind}, {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"version", version}}};
        if (script)
            modules.append(QJsonObject{{"type", "script"}, {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                {"version", version}, {"entry", "scripts/main.js"}, {"language", "javascript"}});
        QJsonArray deps;
        if (!dep.isEmpty()) deps.append(QJsonObject{{"uuid", dep}, {"version", version}});
        if (script) deps.append(QJsonObject{{"module_name", "@minecraft/server"}, {"version", "2.11.0"}});
        return QJsonDocument(QJsonObject{{"format_version", 2}, {"header", QJsonObject{{"name", name},
            {"description", "Fixture"}, {"uuid", id}, {"version", version}, {"min_engine_version", QJsonArray{1, 26, 60}}}},
            {"modules", modules}, {"dependencies", deps}}).toJson(QJsonDocument::Compact);
    };
    const auto behaviorId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto resourceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto behavior = root.filePath("Behavior.mcpack"), resource = root.filePath("Resource.mcpack");
    if (!zip(behavior, {{"manifest.json", manifest("Fixture behavior", "data", behaviorId, resourceId, true)},
                       {"scripts/main.js", "export {};"},
                       {"items/fixture.json", R"({"minecraft:item":{"description":{"identifier":"fixture:item"}}})"}})
        || !zip(resource, {{"manifest.json", manifest("Fixture resource", "resources", resourceId, behaviorId)}}))
        return fail("Could not create fixture packs.");
    const auto bundlePath = root.filePath("Fixture.mcaddon");
    if (!zip(bundlePath, {{"Behavior.mcpack", content::boundedRead(behavior, 1024 * 1024)},
                          {"nested/Resource.mcpack", content::boundedRead(resource, 1024 * 1024)}}))
        return fail("Could not create bundled pack.");
    QElapsedTimer clock;
    clock.start();
    const auto bundle = content::inspectPacks(bundlePath, server);
    if (!bundle.error.isEmpty() || bundle.packs.size() != 2 || !content::packUsable(bundle.packs.front())
        || !content::packUsable(bundle.packs.back()))
        return fail(qPrintable(bundle.error.isEmpty() ? QStringLiteral("Reciprocal bundled dependencies or Script API validation failed: %1").arg(
            bundle.packs.isEmpty() ? QString{} : content::packStatus(bundle.packs.front())) : bundle.error));
    std::fprintf(stderr, "Two-pack nested archive, SHA-256, extraction and analysis: %lld ms\n", static_cast<long long>(clock.elapsed()));
    const auto install = content::installPacks(server, bundle, "Test");
    if (!install.isEmpty()) return fail(qPrintable(install));
    auto inventory = content::installedPacks(server);
    auto active = content::worldPacks(server.directory, "Test");
    if (inventory.size() != 2 || active.behavior.size() != 1 || active.resources.size() != 1
        || !content::worldPacks(server.directory, "Other").behavior.isEmpty())
        return fail("World-specific activation or pack inventory failed.");
    if (content::removePack(server, inventory.front()).isEmpty())
        return fail("Removal of an active pack should be blocked.");
    if (!content::Transaction::rollbackLatest(server.directory).isEmpty() || !content::installedPacks(server).isEmpty()
        || !content::worldPacks(server.directory, "Test").behavior.isEmpty())
        return fail("Content rollback failed.");
    for (const auto &unsafe : {QByteArray("../escape"), QByteArray("AUX.ini"), QByteArray("ordinary.exe")}) {
        const auto file = root.filePath("unsafe.zip");
        if (!zip(file, {{unsafe, "data"}})) return fail("Could not create invalid-path fixture.");
        QTemporaryDir stage;
        if (content::extractPacks(file, stage.path()).isEmpty()) return fail("Unsafe archive was accepted.");
    }
    const auto large = root.filePath("limit.zip");
    QTemporaryDir limited;
    if (!zip(large, {{"data.txt", QByteArray(128, 'x')}})
        || content::extractPacks(large, limited.path(), {10, 64, 100, 1}).isEmpty())
        return fail("Archive expansion limit failed.");
    const auto config = QDir(server.directory).filePath("server.properties");
    const QByteArray before("# comment\r\nserver-name = Test\r\ncustom-field=preserve\r\n");
    if (!content::saveBytes(config, before)) return fail("Could not create configuration fixture.");
    auto original = content::readConfig(server.directory, "server.properties");
    const auto updated = content::patchProperties(before, {{"server-name", "Updated"}});
    if (updated != QByteArray("# comment\r\nserver-name = Updated\r\ncustom-field=preserve\r\n")
        || !content::commitConfig(server, "server.properties", original, updated).isEmpty()
        || content::commitConfig(server, "server.properties", original, updated).isEmpty()
        || content::validateConfig("plugins/config.yaml", "list: [broken").isEmpty()
        || content::validateConfig("plugins/config.toml", "broken = [").isEmpty()
        || content::validateConfig("server.properties", "tick-distance=99").isEmpty())
        return fail("Configuration validation, comments or concurrent edit protection failed.");
    if (!content::Transaction::rollbackLatest(server.directory).isEmpty() || content::boundedRead(config, 1024) != before)
        return fail("Configuration rollback did not restore original bytes.");
    const QString journalRelative = ".endstone-manager-content/interrupted-fixture";
    const auto journalDir = QDir(server.directory).filePath(journalRelative);
    if (!QDir().mkpath(journalDir) || !QDir().rename(config, QDir(journalDir).filePath("saved"))
        || !content::saveBytes(QDir(journalDir).filePath("journal.json"), QJsonDocument(QJsonObject{
            {"state", "applying"}, {"next", 0}, {"moves", QJsonArray{QJsonObject{{"from", "server.properties"},
                {"to", journalRelative + "/saved"}}}}}).toJson())
        || !content::Transaction::needsRecovery(server.directory)
        || !content::Transaction::recover(server.directory).isEmpty()
        || content::boundedRead(config, 1024) != before)
        return fail("Interrupted transaction did not recover from the journal.");
    const auto wheel = root.filePath("endstone_fixture-1.0.0-py3-none-any.whl");
    if (!zip(wheel, {{"endstone_fixture-1.0.0.dist-info/METADATA",
        "Metadata-Version: 2.1\nName: endstone-fixture\nVersion: 1.0.0\nRequires-Python: >=3.11\n"}}))
        return fail("Could not create wheel fixture.");
    const auto plugin = content::inspectPlugin(wheel, server);
    if (!plugin.error.isEmpty() || plugin.hash.size() != 64
        || !content::installPlugin(server, plugin, {}, "fixture").isEmpty())
        return fail(qPrintable("Wheel preview or installation failed: " + plugin.error));
    const auto plugins = content::installedPlugins(server, {});
    if (plugins.size() != 1 || !content::changePlugin(server, plugins.front(), false).isEmpty()
        || !content::installedPlugins(server, {}).front().disabled
        || !content::Transaction::rollbackLatest(server.directory).isEmpty()
        || content::installedPlugins(server, {}).front().disabled)
        return fail("Plugin disable/rollback failed.");
    const auto update = root.filePath("endstone_fixture-1.1.0-py3-none-any.whl");
    if (!zip(update, {{"endstone_fixture-1.1.0.dist-info/METADATA",
        "Metadata-Version: 2.1\nName: endstone-fixture\nVersion: 1.1.0\n"}})
        || !content::changePlugin(server, content::installedPlugins(server, {}).front(), false).isEmpty())
        return fail("Could not prepare disabled plugin update.");
    const auto disabled = content::installedPlugins(server, {}).front();
    if (!content::installPlugin(server, content::inspectPlugin(update, server), disabled.path, "fixture").isEmpty())
        return fail("Could not update disabled plugin.");
    const auto updatedPlugins = content::installedPlugins(server, {});
    if (updatedPlugins.size() != 1 || updatedPlugins.front().version != "1.1.0" || !updatedPlugins.front().disabled
        || !content::Transaction::rollbackLatest(server.directory).isEmpty())
        return fail("Update did not preserve disabled status or could not be rolled back.");
    const auto restored = content::installedPlugins(server, {});
    if (restored.size() != 1 || restored.front().version != "1.0.0" || !restored.front().disabled)
        return fail("Update rollback did not restore the original disabled package.");
    for (const int count : {10, 100, 500}) {
        const auto base = root.filePath(QString::number(count));
        QDir().mkpath(QDir(base).filePath("behavior_packs"));
        for (int i = 0; i < count; ++i) {
            const auto folder = QDir(base).filePath(QStringLiteral("behavior_packs/pack-%1").arg(i));
            QDir().mkpath(folder);
            if (!content::saveBytes(QDir(folder).filePath("manifest.json"),
                manifest(QString::number(i), "data", QUuid::createUuid().toString(QUuid::WithoutBraces))))
                return fail("Could not write inventory fixture.");
        }
        auto selected = server;
        selected.directory = base;
        clock.restart();
        if (content::installedPacks(selected).size() != count) return fail("Synthetic inventory scan failed.");
        std::fprintf(stderr, "%d manifest files, inventory and analysis: %lld ms\n", count, static_cast<long long>(clock.elapsed()));
    }
    MainWindow window(nullptr, root.filePath("registry"));
    window.show();
    for (const auto *name : {"pluginsNav","addonsNav","performanceNav","configurationNav"}) {
        auto *button = window.findChild<QToolButton *>(QString::fromLatin1(name));
        if (!button || !button->isVisible()) return fail("A new navigation page was absent.");
        button->click();
        QApplication::processEvents();
    }
    return 0;
}
