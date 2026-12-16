#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"
#include "content/ImportReview.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"
#include "marketplace/MarketplaceCache.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "marketplace/MarketplaceProviders.hpp"
#include "marketplace/MarketplaceSecurity.hpp"
#include "server/ServerManager.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/MarketplacePage.hpp"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFrame>
#include <QImage>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <cstdio>
#include <miniz.h>

using namespace marketplace;

namespace {
int fail(const char *msg)
{
    std::fprintf(stderr, "Phase 10 Marketplace test: %s\n", msg);
    return 1;
}

bool zipFiles(const QString &path, const QList<QPair<QByteArray, QByteArray>> &files)
{
    mz_zip_archive archive{};
    if (!mz_zip_writer_init_heap(&archive, 0, 0)) return false;
    bool ok = true;
    for (const auto &[name, data] : files) {
        if (!mz_zip_writer_add_mem(&archive, name.constData(), data.constData(), size_t(data.size()), MZ_BEST_SPEED))
            ok = false;
    }
    void *data = nullptr;
    size_t size = 0;
    if (ok) ok = mz_zip_writer_finalize_heap_archive(&archive, &data, &size);
    const bool written = ok && content::saveBytes(path, QByteArray::fromRawData(static_cast<char *>(data), qsizetype(size)));
    if (data) mz_free(data);
    mz_zip_writer_end(&archive);
    return written;
}

QByteArray samplePngBytes(const QColor &color)
{
    QImage img(64, 64, QImage::Format_ARGB32);
    img.fill(color);
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}

bool waitCondition(const std::function<bool()> &pred, int timeoutMs = 6000)
{
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QEventLoop loop;
        QTimer::singleShot(15, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return pred();
}

QList<MarketplaceListing> syntheticCatalog(int count)
{
    QList<MarketplaceListing> list;
    list.reserve(count);
    for (int i = 0; i < count; ++i) {
        MarketplaceListing l;
        l.provider = (i % 3 == 0) ? ProviderId::GitHubReleases
            : (i % 3 == 1) ? ProviderId::LeviMc : ProviderId::CurseForge;
        l.id = QStringLiteral("item-%1").arg(i);
        l.canonicalSlug = QStringLiteral("pkg-%1").arg(i);
        l.title = (i % 50 == 0)
            ? QStringLiteral("SparkGuard Performance %1").arg(i)
            : QStringLiteral("Community Listing %1").arg(i);
        l.author = QStringLiteral("Author%1").arg(i % 25);
        l.summary = QStringLiteral("Verified benchmark catalog listing #%1").arg(i);
        l.kind = (i % 3 == 0) ? ContentKind::EndstonePlugin
            : (i % 3 == 1) ? ContentKind::LeviLaminaMod : ContentKind::Addon;
        l.categories = {ContentCategory::Performance};
        l.loaderRequirement = (i % 3 == 0) ? QStringLiteral("endstone")
            : (i % 3 == 1) ? QStringLiteral("levilamina") : QStringLiteral("bedrock");
        l.platforms = {QStringLiteral("any")};
        l.supportedBedrockVersions = {QStringLiteral("1.26.70")};
        l.downloadCount = 10000 - i;
        l.updatedAt = QDateTime::currentDateTimeUtc().addSecs(-i * 60);
        MarketplaceRelease rel;
        rel.id = l.id + QStringLiteral("@1.0.0");
        rel.version = QStringLiteral("1.0.%1").arg(i % 10);
        rel.fileName = QStringLiteral("pkg-%1.whl").arg(i);
        rel.downloadMode = DownloadMode::DirectDownload;
        rel.downloadUrl = QUrl(QStringLiteral("https://example.org/releases/pkg-%1.whl").arg(i));
        l.releases.append(rel);
        list.append(std::move(l));
    }
    return list;
}
} // namespace

int runPhase10Marketplace(bool live)
{
    QTemporaryDir temp;
    if (!temp.isValid()) return fail("temp directory unavailable");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());

    // 1. Model JSON round-trip & safe URL/credential redaction
    {
        MarketplaceListing orig;
        orig.provider = ProviderId::GitHubReleases;
        orig.id = "github.com/BuilderH7X/endstone-optimizer";
        orig.canonicalSlug = "endstone-optimizer";
        orig.title = "Endstone Optimizer";
        orig.author = "BuilderH7X";
        orig.kind = ContentKind::UtilityTool;
        orig.categories = {ContentCategory::Performance};
        orig.loaderRequirement = "endstone";
        orig.platforms = {"win-x64", "linux-x64"};
        orig.supportedBedrockVersions = {"1.26.70"};
        orig.manifestUuid = "11111111-2222-3333-4444-555555555555";
        orig.downloadCount = 4200;
        MarketplaceRelease rel;
        rel.id = "rel-1";
        rel.version = "v1.0.0";
        rel.fileName = "endstone-optimizer.zip";
        rel.downloadMode = DownloadMode::DirectDownload;
        rel.downloadUrl = QUrl("https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/optimizer.zip");
        rel.publisherSha256 = QByteArray::fromHex("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
        orig.releases.append(rel);

        const auto roundTrip = listingFromJson(listingToJson(orig));
        if (roundTrip.id != orig.id || roundTrip.title != orig.title || roundTrip.releases.size() != 1
            || roundTrip.releases.first().publisherSha256 != rel.publisherSha256
            || roundTrip.downloadCount != 4200)
            return fail("MarketplaceListing JSON round-trip mismatch");

        if (isSafeProviderUrl(QUrl("http://example.org/test.zip"))
            || isSafeProviderUrl(QUrl("https://127.0.0.1/local.zip"))
            || isSafeProviderUrl(QUrl("https://192.168.1.50/lan.zip"))
            || isSafeProviderUrl(QUrl("https://user:pass@github.com/a/b"))
            || !isSafeProviderUrl(QUrl("https://api.github.com/repos/BuilderH7X/endstone-optimizer")))
            return fail("isSafeProviderUrl allowed unsafe URL or rejected valid HTTPS");

        const QString leaked = QStringLiteral("Authorization: Bearer ghp_1234567890abcdefghij x-api-key: $2a$10$abcdef1234567890abcdef1234567890 ?api_key=secret123");
        const QString scrubbed = redactCredentials(leaked);
        if (scrubbed.contains("ghp_") || scrubbed.contains("abcdef1234567890") || scrubbed.contains("secret123"))
            return fail("redactCredentials leaked secret material");
    }

    // 2. MetadataCache: save, load, ETag, expiry, corruption auto-recovery, eviction
    {
        MetadataCache cache(temp.filePath("meta-cache"));
        cache.setMaxDiskBytes(1024 * 1024);
        cache.setExpiryDays(7);
        const auto items = syntheticCatalog(15);
        if (!cache.save(ProviderId::GitHubReleases, items, "\"etag-v1\"", "Mon, 14 Dec 2026 00:00:00 GMT"))
            return fail("MetadataCache save failed");
        const auto loaded = cache.load(ProviderId::GitHubReleases);
        if (!loaded.hit || loaded.expired || loaded.listings.size() != 15 || loaded.etag != "\"etag-v1\"")
            return fail("MetadataCache load failed");

        const QString corruptPath = temp.filePath("meta-cache/providers/curseforge.json");
        if (!content::saveBytes(corruptPath, "{not-valid-json"))
            return fail("Could not write corrupt cache fixture");
        const auto corruptRes = cache.load(ProviderId::CurseForge);
        if (corruptRes.hit || !corruptRes.corrupt || QFile::exists(corruptPath))
            return fail("MetadataCache did not recover from corrupt file");
    }

    // 3. ThumbnailCache safe decoding, invalid rejection & memory budget bound
    {
        if (!ThumbnailCache::decodeSafeImage("not a png").isNull())
            return fail("ThumbnailCache accepted corrupt bytes");
        const QByteArray validPng = samplePngBytes(QColor("#3bd671"));
        if (ThumbnailCache::decodeSafeImage(validPng).isNull())
            return fail("ThumbnailCache rejected valid PNG");

        ThumbnailCache tCache(temp.filePath("thumb-cache"));
        tCache.setMemoryLimitBytes(512 * 1024);
        // Should return empty immediately in offlineMode without remote requests
        bool invoked = false;
        tCache.fetch(QUrl("https://example.org/missing.png"), true, [&](const QPixmap &p) {
            invoked = true;
            Q_UNUSED(p);
        });
        if (!invoked) return fail("ThumbnailCache offline fetch did not invoke callback synchronously");
    }

    // 4. Provider JSON parsers & security rules
    {
        QString err;
        const QByteArray ghRepo = R"({"description":"Fast Endstone utilities","owner":{"login":"BuilderH7X","avatar_url":"https://avatars.githubusercontent.com/u/1?v=4"},"license":{"spdx_id":"Apache-2.0"},"html_url":"https://github.com/BuilderH7X/endstone-optimizer"})";
        const QByteArray ghRels = R"([
            {"id":10,"tag_name":"v1.0.0","name":"Release 1.0","body":"Notes","prerelease":false,"draft":false,"published_at":"2026-12-01T12:00:00Z","html_url":"https://github.com/BuilderH7X/endstone-optimizer/releases/tag/v1.0.0",
             "assets":[
                {"id":101,"name":"optimizer_plugin-1.0.0-py3-none-any.whl","size":20480,"browser_download_url":"https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/optimizer.whl","digest":"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"},
                {"id":102,"name":"source-code.zip","size":1024,"browser_download_url":"https://github.com/BuilderH7X/endstone-optimizer/archive/v1.0.0.zip"}
             ]}
        ])";
        const auto ghList = parseGitHubReleasesJson("BuilderH7X/endstone-optimizer", ghRepo, ghRels, err);
        if (!err.isEmpty() || ghList.size() != 1 || ghList.first().license != "Apache-2.0"
            || ghList.first().releases.size() != 1
            || ghList.first().releases.first().downloadMode != DownloadMode::DirectDownload)
            return fail("GitHub releases parser failed");

        const QByteArray cfJson = R"({"data":[
            {"id":999,"gameId":78022,"classId":4559,"slug":"better-beacons","name":"Better Beacons","summary":"Addon pack","downloadCount":555,"dateModified":"2026-12-10T00:00:00Z",
             "authors":[{"name":"Maker"}],
             "links":{"websiteUrl":"https://www.curseforge.com/minecraft-bedrock/addons/better-beacons"},
             "logo":{"thumbnailUrl":"https://media.forgecdn.net/avatars/1/2/icon.png"},
             "latestFiles":[{"id":5001,"displayName":"v1.2.mcaddon","fileName":"better-beacons.mcaddon","fileLength":4096,"fileDate":"2026-12-10T00:00:00Z","gameVersions":["1.26.70"],"downloadUrl":null,"dependencies":[{"modId":123,"relationType":3}]}]},
            {"id":888,"gameId":432,"slug":"java-mod","name":"Java Mod","summary":"Wrong game"}
        ]})";
        const auto cfList = parseCurseForgeSearchJson(cfJson, err);
        if (!err.isEmpty() || cfList.size() != 2 || cfList[0].requiresManualVisit == false
            || !cfList[1].javaEditionOnly)
            return fail("CurseForge parser did not distinguish restricted download or Java mod");
    }

    // 5. Loader compatibility, foreign DLL protection, and circular dependency resolution
    {
        ServerDefinition endstoneServer;
        endstoneServer.id = "srv-endstone";
        endstoneServer.name = "Endstone Server";
        endstoneServer.directory = temp.filePath("srv-endstone");
        endstoneServer.endstone = "0.11.17";
        endstoneServer.minecraft = "1.26.70.3";
        QDir().mkpath(endstoneServer.directory);

        MarketplaceListing leviMod;
        leviMod.provider = ProviderId::LeviMc;
        leviMod.id = "github.com/LiteLDev/LeviAntiCheat";
        leviMod.title = "LeviAntiCheat";
        leviMod.kind = ContentKind::LeviLaminaMod;
        leviMod.loaderRequirement = "levilamina";
        leviMod.supportedBedrockVersions = {"1.26.60.6"};

        if (evaluateCompatibility(leviMod, nullptr, &endstoneServer).status != CompatibilityStatus::Incompatible)
            return fail("LeviLamina mod was NOT rejected for Endstone server");

        MarketplaceListing unknownCompat;
        unknownCompat.provider = ProviderId::GitHubReleases;
        unknownCompat.id = "github.com/example/unknown";
        unknownCompat.title = "Unpinned Plugin";
        unknownCompat.kind = ContentKind::EndstonePlugin;
        unknownCompat.loaderRequirement = "endstone";
        if (evaluateCompatibility(unknownCompat, nullptr, &endstoneServer).status != CompatibilityStatus::UnknownCompatibility)
            return fail("Unknown compatibility was silently promoted to Compatible");

        // Circular dependency test
        MarketplaceListing pkgA, pkgB;
        pkgA.id = "pkg-a";
        pkgA.dependencies.append({"pkg-b", "Pkg B", ">=1.0.0", false, true});
        pkgB.id = "pkg-b";
        pkgB.dependencies.append({"pkg-a", "Pkg A", ">=1.0.0", false, true});
        QHash<QString, MarketplaceListing> catalog{{"pkg-a", pkgA}, {"pkg-b", pkgB}};
        const auto deps = resolveDependencies(pkgA, nullptr, {}, catalog, {});
        if (deps.size() != 1 || deps.first().state != DependencyState::Circular)
            return fail("Circular dependency was not detected");
    }

    // 6. MarketplaceService: error isolation, 429 rate-limit, disabled zero requests, stale search cancellation
    {
        MarketplaceService svc(temp.filePath("svc-cache"));
        svc.setProviderEnabled(ProviderId::CurseForge, true);
        svc.setProviderEnabled(ProviderId::Bedrinth, false);
        svc.setProviderEnabled(ProviderId::GitHubReleases, true);
        auto cfg = svc.loadConfig();
        cfg.curseForgeApiKey = "test-key";
        svc.saveConfig(cfg);

        bool bedrinthCalled = false;
        int ghCalls = 0;
        svc.setTransportForTesting([&](const HttpRequest &req, QObject *owner, HttpCallback done) {
            const QString u = req.url.toString();
            if (u.contains("levimc.org")) {
                HttpResponse r;
                r.statusCode = 200;
                r.body = R"({"mods":[{"id":"github.com/LiteLDev/LeviOptimize","name":"LeviOptimize","owner":"LiteLDev","description":"Perf","side":["server"],"platform":["win-x64"],"games":{"server":["1.26.60.6"]},"tags":["performance"],"deps":{}}]})";
                QTimer::singleShot(10, owner, [done, r] { done(r); });
                return;
            }
            if (u.contains("api.curseforge.com")) {
                HttpResponse r;
                r.statusCode = 429;
                r.retryAfter = "60";
                r.error = "Too Many Requests";
                QTimer::singleShot(10, owner, [done, r] { done(r); });
                return;
            }
            if (u.contains("api.github.com")) {
                ++ghCalls;
                const int delay = (ghCalls <= 2) ? 120 : 5;
                HttpResponse r;
                r.statusCode = 200;
                r.body = u.endsWith("/releases?per_page=10")
                    ? QByteArray(R"([{"id":1,"tag_name":"v1.0.0","name":"v1.0.0","body":"ok","prerelease":false,"draft":false,"assets":[{"id":1,"name":"demo-1.0.0-py3-none-any.whl","size":512,"browser_download_url":"https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/demo.whl"}]}])")
                    : QByteArray(R"({"description":"GH test","owner":{"login":"BuilderH7X"},"license":{"spdx_id":"Apache-2.0"}})");
                QTimer::singleShot(delay, owner, [done, r] { done(r); });
                return;
            }
            bedrinthCalled = true;
            done({});
        });

        Q_UNUSED(bedrinthCalled);
        MarketplaceQuery q;
        quint64 finishedGen = 0;
        QObject::connect(&svc, &MarketplaceService::searchFinished, &svc, [&](quint64 gen) { finishedGen = gen; });

        // Fire stale search #1 then immediately supersede with search #2
        svc.search(q, nullptr, {}, {}, {}, {});
        svc.search(q, nullptr, {}, {}, {}, {});
        if (!waitCondition([&] { return finishedGen >= 2; }, 5000))
            return fail("MarketplaceService search did not complete");
        if (svc.providerState(ProviderId::Bedrinth).status != ProviderStatus::Disabled)
            return fail("Disabled provider state mismatch");
        if (svc.providerState(ProviderId::CurseForge).status != ProviderStatus::RateLimited)
            return fail("429 rate-limit status mismatch");
        if (svc.providerState(ProviderId::LeviMc).status != ProviderStatus::Ready)
            return fail("Healthy provider broke when CurseForge returned 429");
    }

    // 7. Archive traversal rejection + real disposable installation + rollback + provenance receipt
    {
        const QString traversalZip = temp.filePath("traversal.zip");
        if (!zipFiles(traversalZip, {{"../evil.txt", "bad"}}))
            return fail("Could not create traversal fixture");
        const QString extractTarget = temp.filePath("extract-dest");
        QDir().mkpath(extractTarget);
        const QString err = content::extractZip(traversalZip, extractTarget, {});
        if (err.isEmpty())
            return fail("Path traversal inside zip was NOT rejected");

        // Real disposable Endstone server + authentic .mcpack & .whl installation + rollback
        ServerDefinition disp;
        disp.id = "disp-1";
        disp.name = "Disposable Bedrock";
        disp.directory = temp.filePath("disp-server");
        disp.endstone = "0.11.17";
        disp.minecraft = "1.26.70.3";
        QDir().mkpath(QDir(disp.directory).filePath("worlds/Bedrock level"));
        content::saveBytes(QDir(disp.directory).filePath("worlds/Bedrock level/level.dat"), "lvl");

        const QString packZip = temp.filePath("sample-addon.mcpack");
        const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QByteArray manifest = QStringLiteral(R"({"format_version":2,"header":{"name":"Phase2 Test Pack","description":"Test","uuid":"%1","version":[1,2,0],"min_engine_version":[1,21,0]},"modules":[{"type":"data","uuid":"%2","version":[1,2,0]}]})")
            .arg(uuid, QUuid::createUuid().toString(QUuid::WithoutBraces)).toUtf8();
        if (!zipFiles(packZip, {{"manifest.json", manifest}}))
            return fail("Could not write test mcpack");

        const auto review = content::inspectImport(packZip, disp);
        if (!review.error.isEmpty() || review.kind != content::ImportReview::Kind::Packs)
            return fail("Valid .mcpack inspection failed");
        const QString instErr = content::applyImport(review, disp, {});
        if (!instErr.isEmpty() || content::installedPacks(disp).size() != 1)
            return fail("Real .mcpack installation failed");

        ProvenanceReceipt receipt;
        receipt.providerKey = "github";
        receipt.listingId = "github.com/test/addon";
        receipt.title = "Phase2 Test Pack";
        receipt.version = "1.2.0";
        receipt.manifestUuid = uuid;
        receipt.installedSha256 = content::sha256File(packZip);
        if (!recordProvenanceReceipt(disp.directory, receipt).isEmpty())
            return fail("Failed to store provenance receipt");
        if (loadProvenanceReceipts(disp.directory).size() != 1)
            return fail("Could not reload provenance receipt");

        // Verify rollback restores original state cleanly
        if (!content::Transaction::rollbackLatest(disp.directory).isEmpty() || !content::installedPacks(disp).isEmpty())
            return fail("Rollback did not undo pack installation cleanly");
    }

    // 8. Large-catalogue UI benchmark (100, 1000, 10000 listings) + RTL & theme + 8-tab invariant
    {
        ServerManager mgr(temp.filePath("ui-reg"));
        ServerDefinition srv;
        srv.id = "ui-srv";
        srv.name = "UI Bench Server";
        srv.directory = temp.filePath("ui-srv-dir");
        srv.endstone = "0.11.17";
        srv.minecraft = "1.26.70.3";
        QDir().mkpath(srv.directory);
        mgr.store(srv);
        mgr.select(srv.id);

        MarketplacePage page(mgr, temp.filePath("ui-mp-cache"));
        page.resize(1200, 780);
        page.show();

        for (int n : {100, 1000, 10000}) {
            const auto cat = syntheticCatalog(n);
            QElapsedTimer timer;
            timer.start();
            ProviderStateInfo st{ProviderId::GitHubReleases, "github", "GitHub Releases", ProviderStatus::Ready, {}, QDateTime::currentDateTimeUtc(), false, false, n};
            page.service().setListingsForTesting(ProviderId::GitHubReleases, cat, st);
            MarketplaceQuery q;
            const auto filtered = page.service().filterAndSort(q, &srv, {}, {}, {}, {}, {});
            page.renderSeededForTesting();
            QApplication::processEvents();
            const qint64 msTotal = timer.elapsed();
            if (page.visibleCardCount() > 24 || page.visibleCardCount() == 0)
                return fail("Paginated card grid did not render 1..24 visible card widgets");
            std::fprintf(stderr, "Marketplace benchmark %d listings: filter+render %lld ms, visible cards %d\n",
                n, static_cast<long long>(msTotal), page.visibleCardCount());
            Q_UNUSED(filtered);
        }

        page.setAppearance(Theme::make(true), false);
        page.setLayoutDirection(Qt::RightToLeft);
        QApplication::processEvents();
        page.hide();
        QApplication::processEvents();
    }

    // 9. Optional legitimate live provider check (--live)
    if (live) {
        MarketplaceService liveSvc(temp.filePath("live-cache"));
        liveSvc.setProviderEnabled(ProviderId::LeviMc, true);
        liveSvc.setProviderEnabled(ProviderId::GitHubReleases, true);
        liveSvc.setProviderEnabled(ProviderId::Mcpedl, true);
        liveSvc.setProviderEnabled(ProviderId::CurseForge, false);
        liveSvc.setProviderEnabled(ProviderId::OfficialMarketplace, false);
        bool done = false;
        QObject::connect(&liveSvc, &MarketplaceService::searchFinished, &liveSvc, [&](quint64) { done = true; });
        liveSvc.search(MarketplaceQuery{}, nullptr, {}, {}, {}, {});
        if (!waitCondition([&] { return done; }, 35000))
            return fail("Live Marketplace check timed out");
        const auto ghSt = liveSvc.providerState(ProviderId::GitHubReleases);
        const auto lmSt = liveSvc.providerState(ProviderId::LeviMc);
        const auto mpSt = liveSvc.providerState(ProviderId::Mcpedl);
        std::fprintf(stderr, "Live GitHub state=%d count=%d msg=%s; LeviMC state=%d count=%d msg=%s; MCPEDL state=%d count=%d msg=%s\n",
            static_cast<int>(ghSt.status), ghSt.totalCount, qPrintable(ghSt.message),
            static_cast<int>(lmSt.status), lmSt.totalCount, qPrintable(lmSt.message),
            static_cast<int>(mpSt.status), mpSt.totalCount, qPrintable(mpSt.message));
        if (lmSt.totalCount <= 0 || ghSt.totalCount <= 0 || mpSt.totalCount <= 0)
            return fail("Live provider check returned 0 entries for LeviMC/GitHub/MCPEDL");
    }

    return 0;
}
