#include "content/BedrockPacks.hpp"
#include "content/ContentInventory.hpp"
#include "content/ContentTransaction.hpp"
#include "marketplace/MarketplaceCache.hpp"
#include "server/ServerManager.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/pages/ContentPage.hpp"
#include "ui/pages/ContentWorkspace.hpp"
#include "ui/pages/MarketplacePage.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <cstdio>

namespace {
int failStage1(const QString &reason)
{
    std::fprintf(stderr, "Stage 1 Fixes test FAILED: %s\n", qPrintable(reason));
    return 1;
}

bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 8000)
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

void writePackFixture(const QString &packDir, const QString &name, const QString &uuid, const QString &type)
{
    QDir().mkpath(packDir);
    const QByteArray manifest = QJsonDocument(QJsonObject{
        {"format_version", 2},
        {"header", QJsonObject{
            {"name", name},
            {"description", "Stage 1 disposable fixture"},
            {"uuid", uuid},
            {"version", QJsonArray{1, 0, 0}},
            {"min_engine_version", QJsonArray{1, 20, 0}}
        }},
        {"modules", QJsonArray{QJsonObject{
            {"type", type},
            {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"version", QJsonArray{1, 0, 0}}
        }}}
    }).toJson(QJsonDocument::Compact);
    content::saveBytes(QDir(packDir).filePath("manifest.json"), manifest);
}

void writePluginFixture(const QString &serverDir, const QString &stem, bool withConfig)
{
    const QString pluginsDir = QDir(serverDir).filePath("plugins");
    QDir().mkpath(pluginsDir);
    content::saveBytes(QDir(pluginsDir).filePath(stem + ".py"),
        "from endstone.plugin import Plugin\n"
        "class FixturePlugin(Plugin):\n"
        "    api_version = '0.5'\n");
    if (withConfig) {
        const QString cfgDir = QDir(pluginsDir).filePath(stem);
        QDir().mkpath(cfgDir);
        content::saveBytes(QDir(cfgDir).filePath("config.yml"), "enabled: true\n");
    }
}
} // namespace

int runPhase18Stage1Fixes()
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return failStage1("Could not create temporary directory");

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    {
        QSettings settings;
        settings.setValue("onboarding/seen", true);
        settings.setValue("appearance/animations", true);
        settings.setValue("appearance/effectsProfile", "balanced");
        settings.setValue("marketplace/offlineMode", true);
    }

    const QString dataDir = temp.filePath("manager-data");
    QDir().mkpath(dataDir);

    // Populate two realistic disposable servers
    ServerDefinition srv1;
    srv1.name = QStringLiteral("Stage 1 Endstone");
    srv1.directory = temp.filePath("srv-endstone");
    srv1.executable = QCoreApplication::applicationFilePath();
    srv1.workingDirectory = srv1.directory;
    srv1.endstone = QStringLiteral("0.11.17");
    srv1.minecraft = QStringLiteral("1.26.70.3");
    QDir().mkpath(QDir(srv1.directory).filePath("worlds/Bedrock level"));
    content::saveBytes(QDir(srv1.directory).filePath("worlds/Bedrock level/level.dat"), "lvl");
    content::saveBytes(QDir(srv1.directory).filePath("server.properties"),
        "server-name=Stage1 Endstone\nlevel-name=Bedrock level\nserver-port=19132\nserver-portv6=19133\n");
    for (int i = 0; i < 6; ++i)
        writePluginFixture(srv1.directory, QStringLiteral("sample_plugin_%1").arg(i), i % 2 == 0);
    for (int i = 0; i < 6; ++i) {
        writePackFixture(QDir(srv1.directory).filePath(QStringLiteral("behavior_packs/custom_bp_%1").arg(i)),
            QStringLiteral("Custom Behavior %1").arg(i),
            QUuid::createUuid().toString(QUuid::WithoutBraces),
            QStringLiteral("data"));
    }
    writePackFixture(QDir(srv1.directory).filePath("behavior_packs/vanilla_1.26"),
        QStringLiteral("Vanilla"), QStringLiteral("fe9f8597-5454-481a-8730-8d070a8e2e58"), QStringLiteral("data"));

    ServerDefinition srv2;
    srv2.name = QStringLiteral("Stage 1 LeviLamina");
    srv2.directory = temp.filePath("srv-levi");
    srv2.executable = QCoreApplication::applicationFilePath();
    srv2.workingDirectory = srv2.directory;
    srv2.leviLamina = QStringLiteral("26.60.14");
    srv2.minecraft = QStringLiteral("1.26.60.6");
    srv2.port = 19142;
    srv2.ipv6Port = 19143;
    QDir().mkpath(QDir(srv2.directory).filePath("worlds/Main"));
    content::saveBytes(QDir(srv2.directory).filePath("worlds/Main/level.dat"), "lvl2");
    content::saveBytes(QDir(srv2.directory).filePath("server.properties"),
        "server-name=Stage1 Levi\nlevel-name=Main\nserver-port=19142\nserver-portv6=19143\n");
    writePackFixture(QDir(srv2.directory).filePath("behavior_packs/levi_only_pack"),
        QStringLiteral("Levi Only Pack"), QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("data"));

    {
        ServerManager setupMgr(dataDir);
        const QString err1 = setupMgr.store(srv1, &srv1.id);
        const QString err2 = setupMgr.store(srv2, &srv2.id);
        if (!err1.isEmpty() || !err2.isEmpty() || srv1.id.isEmpty() || srv2.id.isEmpty())
            return failStage1(QStringLiteral("Failed to store disposable servers: %1 %2").arg(err1, err2));
        setupMgr.select(srv1.id);
    }

    // Seed Marketplace offline cache so cold/warm Marketplace opening uses realistic card data offline
    {
        marketplace::MetadataCache mc(content::ContentInventoryService::defaultCacheDirectory());
        QList<marketplace::MarketplaceListing> listings;
        for (int i = 0; i < 12; ++i) {
            marketplace::MarketplaceListing l;
            l.provider = (i % 2 == 0) ? marketplace::ProviderId::GitHubReleases : marketplace::ProviderId::LeviMc;
            l.id = QStringLiteral("stage1-listing-%1").arg(i);
            l.canonicalSlug = (i == 0) ? QStringLiteral("sample_plugin_0") : l.id;
            l.title = QStringLiteral("Stage 1 Catalog Entry %1").arg(i);
            l.author = QStringLiteral("FixtureAuthor");
            l.summary = QStringLiteral("Stage 1 marketplace benchmark entry #%1").arg(i);
            l.kind = (i % 2 == 0) ? marketplace::ContentKind::EndstonePlugin : marketplace::ContentKind::LeviLaminaMod;
            l.loaderRequirement = (i % 2 == 0) ? QStringLiteral("endstone") : QStringLiteral("levilamina");
            l.supportedBedrockVersions = {QStringLiteral("1.26.70")};
            marketplace::MarketplaceRelease r;
            r.id = l.id + QStringLiteral("@1.0.0");
            r.version = QStringLiteral("1.0.0");
            r.downloadMode = marketplace::DownloadMode::DirectDownload;
            r.downloadUrl = QUrl(QStringLiteral("https://example.invalid/stage1-%1.whl").arg(i));
            l.releases.append(r);
            listings.append(l);
        }
        mc.save(marketplace::ProviderId::GitHubReleases, listings);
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
            std::fprintf(stderr, "Win32 HWND leak at %s: %s\n", step, qPrintable(descs.join(QStringLiteral(" | "))));
            return false;
        }
        return true;
    };

    // 1. TopLevelWindowGuard across ALL 8 pages + internal sections + rapid navigation + resize/theme/maximize
    {
        MainWindow window(nullptr, dataDir);
        TopLevelWindowGuard guard;
        guard.allow(&window);
        guard.setAllowDialogs(false);
        guard.attach(qApp);

        window.show();
        QApplication::processEvents();
        if (!checkNativeWindowCount("MainWindow::show"))
            return failStage1("More than 1 visible Win32 top-level window on MainWindow::show");

        struct Route { Page page; QString section; const char *label; };
        const QList<Route> routes{
            {Page::Dashboard, {}, "Dashboard"},
            {Page::Servers, {}, "Servers"},
            {Page::Console, {}, "Console"},
            {Page::Players, {}, "Players"},
            {Page::Performance, QStringLiteral("overview"), "Performance/overview"},
            {Page::Performance, QStringLiteral("metrics"), "Performance/metrics"},
            {Page::Performance, QStringLiteral("multicore"), "Performance/multicore"},
            {Page::Performance, QStringLiteral("optimization"), "Performance/optimization"},
            {Page::Performance, QStringLiteral("benchmarks"), "Performance/benchmarks"},
            {Page::Content, QStringLiteral("plugins"), "Content/plugins (cold)"},
            {Page::Content, QStringLiteral("addons"), "Content/addons"},
            {Page::Content, QStringLiteral("marketplace"), "Content/marketplace"},
            {Page::Content, QStringLiteral("extensions"), "Content/extensions"},
            {Page::Content, QStringLiteral("import"), "Content/import"},
            {Page::Content, QStringLiteral("plugins"), "Content/plugins (return)"},
            {Page::Configuration, QStringLiteral("general"), "Configuration/general"},
            {Page::Configuration, QStringLiteral("gameplay"), "Configuration/gameplay"},
            {Page::Configuration, QStringLiteral("network"), "Configuration/network"},
            {Page::Configuration, QStringLiteral("performance"), "Configuration/performance"},
            {Page::Configuration, QStringLiteral("gamerules"), "Configuration/gamerules"},
            {Page::Configuration, QStringLiteral("advanced"), "Configuration/advanced"},
            {Page::Worlds, QStringLiteral("worlds"), "Worlds/worlds"},
            {Page::Worlds, QStringLiteral("backups"), "Worlds/backups"},
            {Page::Worlds, QStringLiteral("scheduler"), "Worlds/scheduler"},
            {Page::Worlds, QStringLiteral("recovery"), "Worlds/recovery"}
        };

        QElapsedTimer coldContentTimer;
        qint64 coldContentMs = -1;
        for (const auto &r : routes) {
            if (r.page == Page::Content && coldContentMs < 0)
                coldContentTimer.start();
            window.navigate(r.page, r.section);
            QApplication::processEvents();
            if (r.page == Page::Content && coldContentMs < 0)
                coldContentMs = coldContentTimer.elapsed();
            if (!checkNativeWindowCount(r.label))
                return failStage1(QStringLiteral("More than 1 visible Win32 top-level window at %1").arg(r.label));
        }

        // Wait for initial ContentInventoryService scan to settle
        if (!window.contentWorkspace_)
            return failStage1("ContentWorkspace was not instantiated after navigating to Content");
        auto &inv = window.contentWorkspace_->inventory();
        if (!waitUntil([&] { return inv.cached(srv1.id) != nullptr && !inv.isScanning(srv1.id); }, 8000))
            return failStage1("Shared ContentInventoryService initial scan did not complete");

        const int scansAfterCold = inv.totalScanCount();

        // Warm Content navigation & section deduplication check
        window.navigate(Page::Dashboard);
        QApplication::processEvents();

        QElapsedTimer warmContentTimer;
        warmContentTimer.start();
        window.navigate(Page::Content, QStringLiteral("plugins"));
        QApplication::processEvents();
        const qint64 warmPluginsMs = warmContentTimer.elapsed();

        QElapsedTimer warmAddonsTimer;
        warmAddonsTimer.start();
        window.navigate(Page::Content, QStringLiteral("addons"));
        QApplication::processEvents();
        const qint64 warmAddonsMs = warmAddonsTimer.elapsed();

        QElapsedTimer warmMarketTimer;
        warmMarketTimer.start();
        window.navigate(Page::Content, QStringLiteral("marketplace"));
        QApplication::processEvents();
        const qint64 warmMarketMs = warmMarketTimer.elapsed();

        if (inv.totalScanCount() != scansAfterCold) {
            return failStage1(QStringLiteral("Content tab switches triggered redundant background scans (%1 -> %2)")
                .arg(scansAfterCold).arg(inv.totalScanCount()));
        }

        // Rapid navigation cycles + theme switches + resize + maximize/restore + server switch
        for (int cycle = 0; cycle < 2; ++cycle) {
            for (int p = 0; p < static_cast<int>(Page::Count); ++p) {
                window.navigate(static_cast<Page>(p));
                QApplication::processEvents();
                if (!checkNativeWindowCount("rapid-cycle"))
                    return failStage1("Win32 top-level window flashed during rapid navigation");
            }
        }

        window.resize(1040, 680);
        QApplication::processEvents();
        window.resize(1380, 920);
        QApplication::processEvents();
        window.showMaximized();
        QApplication::processEvents();
        window.showNormal();
        QApplication::processEvents();
        if (!checkNativeWindowCount("resize-maximize-restore"))
            return failStage1("Win32 top-level window flashed during resize/maximize/restore");

        window.light_ = true;
        window.applyAppearance();
        QApplication::processEvents();
        window.light_ = false;
        window.applyAppearance();
        QApplication::processEvents();
        if (!checkNativeWindowCount("theme-toggle"))
            return failStage1("Win32 top-level window flashed during theme toggle");

        // Switch server & verify stale scan suppression and refreshed inventory for srv2
        window.navigate(Page::Content, QStringLiteral("addons"));
        QApplication::processEvents();
        window.manager_.select(srv2.id);
        QApplication::processEvents();
        if (!waitUntil([&] {
                const auto *snap = inv.cached(srv2.id);
                return snap != nullptr && !inv.isScanning(srv2.id);
            }, 8000)) {
            return failStage1("Server switch inside Content did not load second server inventory");
        }
        window.manager_.select(srv1.id);
        QApplication::processEvents();

        // Explicit invalidation triggers a fresh scan cleanly
        const int beforeInvalidate = inv.totalScanCount();
        inv.invalidate(srv1.id);
        window.navigate(Page::Content, QStringLiteral("plugins"));
        QApplication::processEvents();
        if (!waitUntil([&] { return inv.totalScanCount() > beforeInvalidate && !inv.isScanning(srv1.id); }, 8000))
            return failStage1("Inventory invalidation did not trigger fresh scan");

        const auto incidents = guard.incidents();
        if (!incidents.isEmpty()) {
            const auto &first = incidents.first();
            return failStage1(QStringLiteral("Detected %1 unexpected top-level Qt window(s), first: %2 (%3) via %4 parent=%5 visible=%6")
                .arg(incidents.size())
                .arg(first.className, first.objectName, first.eventName)
                .arg(first.hadParent ? 1 : 0).arg(first.visible ? 1 : 0));
        }

        std::fprintf(stderr,
            "Stage 1 Navigation Metrics [%s]: 0 unexpected Qt windows, max Win32 visible HWNDs=%d, "
            "cold Content=%lld ms, warm Plugins=%lld ms, warm Add-ons=%lld ms, warm Marketplace=%lld ms, shared scans=%d\n",
            qPrintable(qApp->platformName()),
            maxWin32Windows,
            static_cast<long long>(coldContentMs),
            static_cast<long long>(warmPluginsMs),
            static_cast<long long>(warmAddonsMs),
            static_cast<long long>(warmMarketMs),
            scansAfterCold);

        if (warmPluginsMs > 100 || warmAddonsMs > 100) {
            return failStage1(QStringLiteral("Warm Content navigation exceeded 100 ms target (plugins=%1 ms, addons=%2 ms)")
                .arg(warmPluginsMs).arg(warmAddonsMs));
        }

        window.close();
        QApplication::processEvents();
    }

    // 2. Non-blocking MarketplacePage cold open + loading skeleton placeholder verification
    {
        QSettings settings;
        settings.setValue("marketplace/offlineMode", false);

        ServerManager mpMgr(dataDir);
        mpMgr.select(srv1.id);

        MarketplacePage mp(mpMgr, temp.filePath("mp-cold-cache"));
        mp.service().setProviderEnabled(marketplace::ProviderId::GitHubReleases, true);
        mp.service().setProviderEnabled(marketplace::ProviderId::LeviMc, false);
        mp.service().setProviderEnabled(marketplace::ProviderId::CurseForge, false);
        mp.service().setProviderEnabled(marketplace::ProviderId::Bedrinth, false);
        mp.service().setProviderEnabled(marketplace::ProviderId::Mcpedl, false);
        mp.service().setProviderEnabled(marketplace::ProviderId::OfficialMarketplace, false);

        mp.service().setTransportForTesting([](const marketplace::HttpRequest &req, QObject *owner, marketplace::HttpCallback done) {
            marketplace::HttpResponse resp;
            resp.statusCode = 200;
            const QString u = req.url.toString();
            if (u.contains(QStringLiteral("/releases"))) {
                resp.body = QByteArray(R"([{"id":1,"tag_name":"v1.0.0","name":"v1.0.0","body":"ok","prerelease":false,"draft":false,"assets":[{"id":1,"name":"demo-1.0.0-py3-none-any.whl","size":256,"browser_download_url":"https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/demo.whl"}]}])");
            } else {
                resp.body = QByteArray(R"({"description":"Mock repo","owner":{"login":"BuilderH7X"},"license":{"spdx_id":"Apache-2.0"}})");
            }
            QTimer::singleShot(140, owner, [done, resp] { done(resp); });
        });

        TopLevelWindowGuard mpGuard;
        mpGuard.allow(&mp);
        mpGuard.setAllowDialogs(false);
        mpGuard.attach(qApp);

        QElapsedTimer coldCallTimer;
        coldCallTimer.start();
        mp.resize(1140, 760);
        mp.show();
        QApplication::processEvents();
        const qint64 mpOpenMs = coldCallTimer.elapsed();

        if (mpOpenMs > 120)
            return failStage1(QStringLiteral("Cold MarketplacePage::show blocked GUI thread (%1 ms)").arg(mpOpenMs));
        if (mp.visibleCardCount() == 0)
            return failStage1("Cold MarketplacePage did not render loading skeleton cards while searching");
        if (!waitUntil([&] { return !mp.busy() && !mp.filteredListings().isEmpty(); }, 6000))
            return failStage1("MarketplacePage async search did not replace skeleton with results");
        if (!mpGuard.incidents().isEmpty())
            return failStage1("MarketplacePage created unexpected top-level window(s)");

        std::fprintf(stderr, "Stage 1 Marketplace async open: %lld ms, final listings=%lld\n",
            static_cast<long long>(mpOpenMs),
            static_cast<long long>(mp.filteredListings().size()));
        mp.close();
    }

    return 0;
}
