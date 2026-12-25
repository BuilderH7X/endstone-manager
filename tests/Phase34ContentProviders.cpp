#include "content/CompatibilityEngine.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ContentProviderBoundary.hpp"
#include "content/ImportReview.hpp"
#include "content/providers/CurseForgeProvider.hpp"
#include "content/providers/McpedlProvider.hpp"
#include "content/providers/ProviderShared.hpp"
#include "server/ServerDefinition.hpp"
#include "services/ExtensionRegistry.hpp"
#include "services/HttpTransport.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/AddonPortalPage.hpp"
#include "ui/pages/ContentWorkspace.hpp"

#include <QApplication>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>

#include <miniz.h>

#include <cstdio>
#include <memory>

namespace {

int failP34(const QString &reason)
{
    std::fprintf(stderr, "Phase 34 Content Providers test FAILED: %s\n", qPrintable(reason));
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
    pumpMs(260);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

QByteArray makeTestPng(const QColor &c1, const QColor &c2)
{
    QImage img(320, 140, QImage::Format_RGB32);
    for (int y = 0; y < img.height(); ++y) {
        const double t = static_cast<double>(y) / qMax(1, img.height() - 1);
        const QColor row(
            qRound(c1.red() * (1.0 - t) + c2.red() * t),
            qRound(c1.green() * (1.0 - t) + c2.green() * t),
            qRound(c1.blue() * (1.0 - t) + c2.blue() * t));
        for (int x = 0; x < img.width(); ++x)
            img.setPixelColor(x, y, row);
    }
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}

bool writeZipArchive(const QString &path, const QList<QPair<QString, QByteArray>> &entries)
{
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_file(&zip, path.toUtf8().constData(), 0))
        return false;
    bool ok = true;
    for (const auto &e : entries) {
        if (!mz_zip_writer_add_mem(&zip, e.first.toUtf8().constData(),
                                   e.second.constData(), static_cast<size_t>(e.second.size()),
                                   static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION))) {
            ok = false;
            break;
        }
    }
    if (!mz_zip_writer_finalize_archive(&zip))
        ok = false;
    mz_zip_writer_end(&zip);
    return ok;
}

bool writeJsonFile(const QString &path, const QJsonObject &obj)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    return f.write(bytes) == bytes.size();
}

QByteArray sampleMcpedlJson(int page)
{
    QJsonArray data;
    if (page == 1) {
        data.append(QJsonObject{
            {QStringLiteral("id"), 101},
            {QStringLiteral("slug"), QStringLiteral("furnicraft-bedrock")},
            {QStringLiteral("title"), QStringLiteral("FURNICRAFT <b>Addon</b> &amp; Decor")},
            {QStringLiteral("short_description"), QStringLiteral("<p>Adds 500+ interactive furniture blocks &amp; props for Bedrock survival worlds.</p>")},
            {QStringLiteral("display_name"), QStringLiteral("ROBERTGAMER69")},
            {QStringLiteral("average_rating"), QStringLiteral("4.72")},
            {QStringLiteral("downloads28d"), 148200},
            {QStringLiteral("update_date"), QStringLiteral("2026-12-15T10:00:00Z")},
            {QStringLiteral("type_id"), 1},
            {QStringLiteral("thumbnails"), QJsonObject{{QStringLiteral("medium"), QStringLiteral("https://edge.mcpedl.com/img/furni.png")}}},
            {QStringLiteral("categories"), QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Addons")}}}},
            {QStringLiteral("tags"), QJsonArray{QStringLiteral("1.21.50"), QStringLiteral("Furniture")}},
            {QStringLiteral("downloads"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("FURNICRAFT Behavior Pack [B]")},
                    {QStringLiteral("filename"), QStringLiteral("FURNICRAFT_B.mcpack")},
                    {QStringLiteral("downloadUrl"), QStringLiteral("https://edge.mcpedl.com/files/furni_b.mcpack")},
                    {QStringLiteral("fileLength"), 4200000}
                },
                QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("FURNICRAFT Resource Pack [R]")},
                    {QStringLiteral("filename"), QStringLiteral("FURNICRAFT_R.mcpack")},
                    {QStringLiteral("downloadUrl"), QStringLiteral("https://edge.forgecdn.net/files/furni_r.mcpack")},
                    {QStringLiteral("fileLength"), 18500000}
                }
            }}
        });
        data.append(QJsonObject{
            {QStringLiteral("id"), 102},
            {QStringLiteral("slug"), QStringLiteral("bare-bones-textures")},
            {QStringLiteral("title"), QStringLiteral("Bare Bones Texture Pack")},
            {QStringLiteral("short_description"), QStringLiteral("Clean trailer-inspired textures for Bedrock.")},
            {QStringLiteral("display_name"), QStringLiteral("RobotPants")},
            {QStringLiteral("average_rating"), 4.9},
            {QStringLiteral("downloads28d"), 92500},
            {QStringLiteral("update_date"), QStringLiteral("2026-12-10T08:00:00Z")},
            {QStringLiteral("type_id"), 3},
            {QStringLiteral("thumbnails"), QJsonObject{{QStringLiteral("medium"), QStringLiteral("https://edge.forgecdn.net/img/bare.png")}}},
            {QStringLiteral("downloads"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("Bare Bones RP")},
                    {QStringLiteral("filename"), QStringLiteral("bare-bones.mcpack")},
                    {QStringLiteral("downloadUrl"), QStringLiteral("https://edge.forgecdn.net/files/bare.mcpack")},
                    {QStringLiteral("fileLength"), 6300000}
                }
            }}
        });
        // Skin pack (type_id == 5) must be skipped
        data.append(QJsonObject{
            {QStringLiteral("id"), 103},
            {QStringLiteral("slug"), QStringLiteral("random-skin-pack")},
            {QStringLiteral("title"), QStringLiteral("Random Skin Pack")},
            {QStringLiteral("type_id"), 5}
        });
        data.append(QJsonObject{
            {QStringLiteral("id"), 104},
            {QStringLiteral("slug"), QStringLiteral("skyblock-survival-map")},
            {QStringLiteral("title"), QStringLiteral("Classic SkyBlock Island")},
            {QStringLiteral("short_description"), QStringLiteral("Floating island survival challenge with quests.")},
            {QStringLiteral("display_name"), QStringLiteral("SkyBuilder")},
            {QStringLiteral("average_rating"), 4.4},
            {QStringLiteral("downloads28d"), 41200},
            {QStringLiteral("update_date"), QStringLiteral("2026-11-28T12:00:00Z")},
            {QStringLiteral("type_id"), 2},
            {QStringLiteral("thumbnails"), QJsonObject{{QStringLiteral("medium"), QStringLiteral("https://edge.forgecdn.net/img/sky.png")}}},
            {QStringLiteral("downloads"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("SkyBlock World")},
                    {QStringLiteral("filename"), QStringLiteral("skyblock.mcworld")},
                    {QStringLiteral("downloadUrl"), QStringLiteral("https://edge.forgecdn.net/files/skyblock.mcworld")},
                    {QStringLiteral("fileLength"), 9100000}
                }
            }}
        });
    } else {
        // Duplicate slug from page 1 must be deduplicated when appending page 2
        data.append(QJsonObject{
            {QStringLiteral("id"), 101},
            {QStringLiteral("slug"), QStringLiteral("furnicraft-bedrock")},
            {QStringLiteral("title"), QStringLiteral("FURNICRAFT Addon")},
            {QStringLiteral("type_id"), 1}
        });
        data.append(QJsonObject{
            {QStringLiteral("id"), 201},
            {QStringLiteral("slug"), QStringLiteral("travelers-backpacks")},
            {QStringLiteral("title"), QStringLiteral("Traveler's Backpacks")},
            {QStringLiteral("short_description"), QStringLiteral("Craftable wearable backpacks with extra inventory slots.")},
            {QStringLiteral("display_name"), QStringLiteral("PackMaker")},
            {QStringLiteral("average_rating"), 4.6},
            {QStringLiteral("downloads28d"), 55000},
            {QStringLiteral("update_date"), QStringLiteral("2026-12-01T00:00:00Z")},
            {QStringLiteral("type_id"), 1},
            {QStringLiteral("thumbnails"), QJsonObject{{QStringLiteral("medium"), QStringLiteral("https://edge.forgecdn.net/img/bp.png")}}},
            {QStringLiteral("downloads"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("Backpacks Add-On")},
                    {QStringLiteral("filename"), QStringLiteral("backpacks.mcaddon")},
                    {QStringLiteral("downloadUrl"), QStringLiteral("https://edge.forgecdn.net/files/backpacks.mcaddon")},
                    {QStringLiteral("fileLength"), 2100000}
                }
            }}
        });
    }
    return QJsonDocument(QJsonObject{
        {QStringLiteral("data"), data},
        {QStringLiteral("meta"), QJsonObject{
            {QStringLiteral("current_page"), page},
            {QStringLiteral("per_page"), 24},
            {QStringLiteral("total"), 48}
        }}
    }).toJson(QJsonDocument::Compact);
}

QByteArray sampleCurseForgeJson()
{
    QJsonArray data;
    data.append(QJsonObject{
        {QStringLiteral("id"), 777001},
        {QStringLiteral("slug"), QStringLiteral("actions-and-stuff")},
        {QStringLiteral("name"), QStringLiteral("Actions & Stuff")},
        {QStringLiteral("summary"), QStringLiteral("Enhanced player and mob animations for Bedrock Edition.")},
        {QStringLiteral("classId"), 6929},
        {QStringLiteral("downloadCount"), 2450000},
        {QStringLiteral("dateModified"), QStringLiteral("2026-12-18T14:22:00Z")},
        {QStringLiteral("authors"), QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Oreville")}}}},
        {QStringLiteral("logo"), QJsonObject{{QStringLiteral("thumbnailUrl"), QStringLiteral("https://edge.forgecdn.net/img/as.png")}}},
        {QStringLiteral("links"), QJsonObject{{QStringLiteral("websiteUrl"), QStringLiteral("https://www.curseforge.com/minecraft-bedrock/texture-packs/actions-and-stuff")}}},
        {QStringLiteral("categories"), QJsonArray{
            QJsonObject{{QStringLiteral("name"), QStringLiteral("Animations")}},
            QJsonObject{{QStringLiteral("name"), QStringLiteral("16x")}}
        }},
        {QStringLiteral("latestFiles"), QJsonArray{
            QJsonObject{
                {QStringLiteral("id"), 9901},
                {QStringLiteral("displayName"), QStringLiteral("Actions & Stuff 1.3")},
                {QStringLiteral("fileName"), QStringLiteral("actions-stuff-1.3.mcpack")},
                {QStringLiteral("fileLength"), 12400000},
                {QStringLiteral("fileDate"), QStringLiteral("2026-12-18T14:00:00Z")},
                {QStringLiteral("releaseType"), 1},
                {QStringLiteral("downloadUrl"), QStringLiteral("https://edge.forgecdn.net/files/9901/actions-stuff.mcpack")},
                {QStringLiteral("gameVersions"), QJsonArray{QStringLiteral("1.21.50")}}
            }
        }}
    });
    // Author-restricted third-party download (null downloadUrl -> external browser button)
    data.append(QJsonObject{
        {QStringLiteral("id"), 777002},
        {QStringLiteral("slug"), QStringLiteral("restricted-pack")},
        {QStringLiteral("name"), QStringLiteral("Author Restricted Pack")},
        {QStringLiteral("summary"), QStringLiteral("Downloadable directly from CurseForge website only.")},
        {QStringLiteral("classId"), 4984},
        {QStringLiteral("downloadCount"), 18400},
        {QStringLiteral("dateModified"), QStringLiteral("2026-12-12T10:00:00Z")},
        {QStringLiteral("authors"), QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("IndieDev")}}}},
        {QStringLiteral("links"), QJsonObject{{QStringLiteral("websiteUrl"), QStringLiteral("https://www.curseforge.com/minecraft-bedrock/addons/restricted-pack")}}},
        {QStringLiteral("latestFiles"), QJsonArray{
            QJsonObject{
                {QStringLiteral("id"), 9902},
                {QStringLiteral("displayName"), QStringLiteral("Restricted v2.0")},
                {QStringLiteral("fileName"), QStringLiteral("restricted.mcaddon")},
                {QStringLiteral("fileLength"), 3400000},
                {QStringLiteral("downloadUrl"), QJsonValue::Null}
            }
        }}
    });
    // Skin classId (6925) and .jar-only mod must both be filtered out
    data.append(QJsonObject{
        {QStringLiteral("id"), 777003},
        {QStringLiteral("name"), QStringLiteral("Excluded Skin Pack")},
        {QStringLiteral("classId"), 6925}
    });
    data.append(QJsonObject{
        {QStringLiteral("id"), 777004},
        {QStringLiteral("name"), QStringLiteral("Java Jar Mod")},
        {QStringLiteral("classId"), 4984},
        {QStringLiteral("latestFiles"), QJsonArray{
            QJsonObject{
                {QStringLiteral("id"), 9904},
                {QStringLiteral("fileName"), QStringLiteral("fabric-mod.jar")},
                {QStringLiteral("downloadUrl"), QStringLiteral("https://edge.forgecdn.net/files/9904/mod.jar")}
            }
        }}
    });
    return QJsonDocument(QJsonObject{
        {QStringLiteral("data"), data},
        {QStringLiteral("pagination"), QJsonObject{
            {QStringLiteral("index"), 0},
            {QStringLiteral("pageSize"), 24},
            {QStringLiteral("resultCount"), 4},
            {QStringLiteral("totalCount"), 2}
        }}
    }).toJson(QJsonDocument::Compact);
}

} // namespace

int runPhase34ContentProviders(const QStringList &arguments)
{
    using namespace content::provider;

    const int ssIdx = arguments.indexOf(QStringLiteral("--content-providers-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};
    const bool runLive = arguments.contains(QStringLiteral("--live"));

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid())
        return failP34("Could not allocate temporary root directory.");

    ProviderMetadataCache::setRootOverrideForTesting(tempRoot.filePath(QStringLiteral("cache")));
    ThumbnailCache::setRootOverrideForTesting(tempRoot.filePath(QStringLiteral("thumbs")));

    // Guard QSettings so user preferences stay pristine
    QSettings settings;
    const QStringList trackedKeys{
        QStringLiteral("appearance/light"),
        QStringLiteral("onboarding/seen"),
        QStringLiteral("contentProviders/mcpedl/enabled"),
        QStringLiteral("contentProviders/mcpedl/installed"),
        QStringLiteral("contentProviders/curseforge/enabled"),
        QStringLiteral("contentProviders/curseforge/installed"),
        QStringLiteral("contentProviders/curseforge/apiKey"),
        QStringLiteral("contentProviders/curseforge/gatewayUrl")
    };
    QHash<QString, QVariant> saved;
    for (const auto &k : trackedKeys)
        if (settings.contains(k)) saved.insert(k, settings.value(k));
    struct Guard {
        QSettings &s;
        QStringList keys;
        QHash<QString, QVariant> vals;
        ~Guard() {
            for (const auto &k : keys) {
                if (vals.contains(k)) s.setValue(k, vals.value(k));
                else s.remove(k);
            }
            ContentProviderRegistry::instance().clear();
            ProviderMetadataCache::setRootOverrideForTesting({});
            ThumbnailCache::setRootOverrideForTesting({});
            ThumbnailCache::instance().setTransportForTesting({});
        }
    } guard{settings, trackedKeys, saved};

    settings.remove(QStringLiteral("contentProviders/curseforge/apiKey"));

    // 1. Registry register / lookup / unregister
    {
        auto &reg = ContentProviderRegistry::instance();
        reg.clear();
        auto mp = std::make_shared<McpedlProvider>();
        auto cf = std::make_shared<CurseForgeProvider>();
        reg.registerProvider(mp);
        reg.registerProvider(cf);
        if (reg.providers().size() != 2 || !reg.find(QStringLiteral("mcpedl")) || !reg.find(QStringLiteral("curseforge")))
            return failP34("Registry failed to register/find mcpedl and curseforge.");
        if (!reg.unregisterProvider(QStringLiteral("mcpedl")) || !reg.unregisterProvider(QStringLiteral("curseforge")) || !reg.providers().isEmpty())
            return failP34("Registry failed to unregister providers cleanly.");
    }

    // 2. Security boundaries (HTTPS-only, loopback/RFC1918/userinfo/fragment, redirect guard, redaction)
    {
        if (isSafeHttpsUrl(QUrl(QStringLiteral("http://api.mcpedl.com/api/submissions"))))
            return failP34("Accepted insecure HTTP URL.");
        if (isSafeHttpsUrl(QUrl(QStringLiteral("https://localhost/api"))))
            return failP34("Accepted localhost URL.");
        if (isSafeHttpsUrl(QUrl(QStringLiteral("https://127.0.0.1/api"))))
            return failP34("Accepted loopback IPv4 URL.");
        if (isSafeHttpsUrl(QUrl(QStringLiteral("https://192.168.1.10/pack.mcaddon"))))
            return failP34("Accepted RFC1918 private URL.");
        if (isSafeHttpsUrl(QUrl(QStringLiteral("https://10.0.0.5/pack.mcaddon"))))
            return failP34("Accepted 10/8 private URL.");
        if (isSafeHttpsUrl(QUrl(QStringLiteral("https://user:pass@edge.forgecdn.net/a.mcpack"))))
            return failP34("Accepted URL with embedded credentials.");
        if (isSafeHttpsUrl(QUrl(QStringLiteral("https://edge.forgecdn.net/a.mcpack#frag"))))
            return failP34("Accepted URL with fragment.");
        if (!isSafeHttpsUrl(QUrl(QStringLiteral("https://edge.forgecdn.net/files/a.mcpack"))))
            return failP34("Rejected valid HTTPS CDN URL.");
        if (validateRedirectUrl(QUrl(QStringLiteral("https://api.mcpedl.com/")), QUrl(QStringLiteral("http://edge.forgecdn.net/a.mcpack"))))
            return failP34("Allowed HTTPS->HTTP redirect downgrade.");
        const QUrl rewritten = rewriteLegacyMcpedlHost(QUrl(QStringLiteral("http://edge.mcpedl.com/files/x.mcpack")));
        if (rewritten.scheme() != QLatin1String("https") || rewritten.host() != QLatin1String("edge.forgecdn.net"))
            return failP34("Failed to rewrite legacy edge.mcpedl.com host to HTTPS edge.forgecdn.net.");
        const QString redacted = net::redactCredentials(QStringLiteral("x-api-key: $2a$10$abcdefghijklmnopqrstuvwxyz0123456789ABCDEF"));
        if (redacted.contains(QStringLiteral("abcdefg")))
            return failP34("Credential redaction leaked API key material.");
    }

    // 3. Parsing & malformed JSON handling for MCPEDL and CurseForge
    {
        bool ok = true;
        const auto badM = McpedlProvider::parseSearchResponse(QByteArrayLiteral("{broken"), {}, &ok);
        if (ok || badM.error.code != ProviderErrorCode::InvalidResponse)
            return failP34("MCPEDL did not reject malformed JSON.");
        const auto badC = CurseForgeProvider::parseSearchResponse(QByteArrayLiteral("[]"), {}, &ok);
        if (ok || badC.error.code != ProviderErrorCode::InvalidResponse)
            return failP34("CurseForge did not reject non-object JSON.");

        PortalQuery mq;
        mq.page = 1;
        const auto mRes = McpedlProvider::parseSearchResponse(sampleMcpedlJson(1), mq, &ok);
        if (!ok || mRes.items.size() != 3) // skin pack skipped
            return failP34("MCPEDL parser returned unexpected item count.");
        if (mRes.items.first().title != QLatin1String("FURNICRAFT Addon & Decor"))
            return failP34("MCPEDL HTML tag/entity stripping failed on title.");
        if (mRes.items.first().thumbnailUrl.host() != QLatin1String("edge.forgecdn.net"))
            return failP34("MCPEDL thumbnail host rewrite failed.");
        if (mRes.items.first().files.size() != 2 || qAbs(mRes.items.first().rating - 4.72) > 0.01)
            return failP34("MCPEDL multi-file or rating parsing failed.");

        PortalQuery cq;
        cq.page = 1;
        const auto cRes = CurseForgeProvider::parseSearchResponse(sampleCurseForgeJson(), cq, &ok);
        if (!ok || cRes.items.size() != 2) // skin + .jar excluded
            return failP34("CurseForge parser did not exclude skins/.jar entries properly.");
        if (cRes.items.at(0).externalOnly || !cRes.items.at(1).externalOnly)
            return failP34("CurseForge externalOnly flag mismatch.");
        if (CurseForgeProvider::sortFieldForKey(QStringLiteral("downloads")) != 6)
            return failP34("CurseForge sortField for downloads must be 6 (TotalDownloads).");
    }

    // 4. Offline, timeout, 403 auth, 429 rate-limit, cancellation & stale-response rejection
    {
        auto respondWith = [](int status, bool timeout, const QByteArray &body, const QString &retryAfter = {}) {
            return [status, timeout, body, retryAfter](const net::HttpRequest &, QObject *, net::HttpCallback done) {
                net::HttpResponse r;
                r.statusCode = status;
                r.networkTimeout = timeout;
                r.body = body;
                r.retryAfter = retryAfter;
                done(r);
            };
        };
        QObject owner;
        ProviderErrorCode gotCode = ProviderErrorCode::None;
        McpedlProvider mp(respondWith(0, false, {}));
        mp.searchPortal({.forceRefresh = true}, &owner, [&](const PortalResult &r) { gotCode = r.error.code; });
        if (gotCode != ProviderErrorCode::Offline)
            return failP34("Status 0 did not classify as Offline.");

        mp.setTransportForTesting(respondWith(0, true, {}));
        mp.searchPortal({.forceRefresh = true}, &owner, [&](const PortalResult &r) { gotCode = r.error.code; });
        if (gotCode != ProviderErrorCode::NetworkError)
            return failP34("Timeout did not classify as NetworkError.");

        mp.setTransportForTesting(respondWith(429, false, {}, QStringLiteral("30")));
        mp.searchPortal({.forceRefresh = true}, &owner, [&](const PortalResult &r) { gotCode = r.error.code; });
        if (gotCode != ProviderErrorCode::RateLimited)
            return failP34("HTTP 429 did not classify as RateLimited.");

        // Default keyless gateway mode calls the caching Bedrock Worker with zero x-api-key header
        {
            QUrl seenUrl;
            bool sawApiKey = false;
            CurseForgeProvider cfGw([&](const net::HttpRequest &req, QObject *, net::HttpCallback done) {
                seenUrl = req.url;
                for (const auto &hdr : req.headers) {
                    if (hdr.first.compare("x-api-key", Qt::CaseInsensitive) == 0)
                        sawApiKey = true;
                }
                net::HttpResponse r;
                r.statusCode = 200;
                r.body = sampleCurseForgeJson();
                done(r);
            });
            PortalResult gwRes;
            cfGw.searchPortal({.forceRefresh = true}, &owner, [&](const PortalResult &r) { gwRes = r; });
            if (gwRes.error.isError() || gwRes.items.size() != 2 || sawApiKey
                || seenUrl.host() != QLatin1String("endstone-curseforge-proxy.builderh7x.workers.dev")) {
                return failP34(QStringLiteral("Default CurseForge gateway mode failed: host=%1 sawKey=%2 items=%3 err=%4")
                    .arg(seenUrl.host()).arg(sawApiKey).arg(gwRes.items.size()).arg(gwRes.error.message));
            }
        }

        // Disabling the gateway with no personal key yields AuthRequired
        settings.setValue(QStringLiteral("contentProviders/curseforge/gatewayUrl"), QStringLiteral("off"));
        CurseForgeProvider cf(respondWith(403, false, {}));
        cf.searchPortal({.forceRefresh = true}, &owner, [&](const PortalResult &r) { gotCode = r.error.code; });
        settings.remove(QStringLiteral("contentProviders/curseforge/gatewayUrl"));
        if (gotCode != ProviderErrorCode::AuthRequired)
            return failP34("Missing CurseForge key with gateway disabled did not yield AuthRequired.");

        // Stale response / cancel test
        net::HttpCallback staleCb;
        int callbackCount = 0;
        McpedlProvider mpCancel([&](const net::HttpRequest &, QObject *, net::HttpCallback done) {
            staleCb = done;
        });
        mpCancel.searchPortal({.forceRefresh = true}, &owner, [&](const PortalResult &) { ++callbackCount; });
        mpCancel.cancel();
        if (staleCb) {
            net::HttpResponse r;
            r.statusCode = 200;
            r.body = sampleMcpedlJson(1);
            staleCb(r);
        }
        if (callbackCount != 0)
            return failP34("Cancelled provider delivered a stale callback.");
    }

    // 5. SHA-256 integrity check + traversal archive rejection + CompatibilityEngine scan + transactional install + ProvenanceReceipt
    {
        const QString goodPath = tempRoot.filePath(QStringLiteral("sample_good.mcpack"));
        const QByteArray manifest = QJsonDocument(QJsonObject{
            {QStringLiteral("format_version"), 2},
            {QStringLiteral("header"), QJsonObject{
                {QStringLiteral("name"), QStringLiteral("Test Provider BP")},
                {QStringLiteral("description"), QStringLiteral("Phase 34 test behavior pack")},
                {QStringLiteral("uuid"), QStringLiteral("22334455-1234-4234-8234-1234567890ab")},
                {QStringLiteral("version"), QJsonArray{1, 0, 0}},
                {QStringLiteral("min_engine_version"), QJsonArray{1, 21, 0}}
            }},
            {QStringLiteral("modules"), QJsonArray{QJsonObject{
                {QStringLiteral("type"), QStringLiteral("data")},
                {QStringLiteral("uuid"), QStringLiteral("22334455-1234-4234-8234-1234567890ac")},
                {QStringLiteral("version"), QJsonArray{1, 0, 0}}
            }}}
        }).toJson(QJsonDocument::Compact);
        if (!writeZipArchive(goodPath, {{QStringLiteral("manifest.json"), manifest}}))
            return failP34("Could not create valid test .mcpack archive.");

        QByteArray actualHex;
        if (!verifySha256Hex(goodPath, QByteArrayLiteral("0000"), &actualHex) && actualHex.size() != 64)
            return failP34("SHA-256 digest computation failed.");
        if (!verifySha256Hex(goodPath, actualHex))
            return failP34("SHA-256 verification failed on matching digest.");
        if (verifySha256Hex(goodPath, QByteArray(64, 'a')))
            return failP34("SHA-256 verification accepted a mismatched digest.");

        const QString badZip = tempRoot.filePath(QStringLiteral("evil.mcpack"));
        if (!writeZipArchive(badZip, {{QStringLiteral("../escape.txt"), QByteArrayLiteral("nope")}}))
            return failP34("Could not create traversal test archive.");
        ServerDefinition srv;
        srv.id = QStringLiteral("p34-srv");
        srv.name = QStringLiteral("P34 Test Server");
        srv.directory = tempRoot.filePath(QStringLiteral("srv"));
        srv.minecraft = QStringLiteral("1.21.50");
        QDir().mkpath(srv.directory);
        const auto badReview = content::inspectImport(badZip, srv);
        if (badReview.error.isEmpty() && badReview.kind != content::ImportReview::Kind::Unknown)
            return failP34("Path-traversal archive was NOT rejected by inspectImport.");

        const auto compatReport = scanDownloadedArchive(goodPath, srv);
        if (compatReport.status == content::compat::CompatibilityStatus::NotScanned)
            return failP34("CompatibilityEngine::scanArchiveFile did not scan archive.");

        const auto goodReview = content::inspectImport(goodPath, srv);
        if (!goodReview.error.isEmpty() || goodReview.kind != content::ImportReview::Kind::Packs)
            return failP34("Valid test .mcpack failed inspectImport: " + goodReview.error);
        const QString applyErr = content::applyImport(goodReview, srv, {});
        if (!applyErr.isEmpty())
            return failP34("Valid test .mcpack failed applyImport: " + applyErr);

        content::ProvenanceReceipt rc;
        rc.providerKey = QStringLiteral("mcpedl");
        rc.listingId = QStringLiteral("101");
        rc.title = QStringLiteral("Test Provider BP");
        rc.version = QStringLiteral("1.0.0");
        rc.manifestUuid = QStringLiteral("22334455-1234-4234-8234-1234567890ab");
        rc.installMethod = QStringLiteral("marketplace");
        rc.targetServerId = srv.id;
        rc.installedSha256 = actualHex;
        rc.installedAt = QDateTime::currentDateTimeUtc();
        const QString rcErr = content::recordProvenanceReceipt(srv.directory, rc);
        if (!rcErr.isEmpty())
            return failP34("recordProvenanceReceipt failed: " + rcErr);
        const auto loaded = content::loadProvenanceReceipts(srv.directory);
        if (loaded.isEmpty() || loaded.first().providerKey != QLatin1String("mcpedl"))
            return failP34("Recorded provenance receipt could not be reloaded.");
    }

    // 6. Optional --live check against real api.mcpedl.com
    if (runLive) {
        QObject owner;
        McpedlProvider liveMp;
        PortalResult liveRes;
        bool done = false;
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        liveMp.searchPortal({.page = 1, .pageSize = 24, .forceRefresh = true}, &owner,
                            [&](const PortalResult &r) { liveRes = r; done = true; loop.quit(); });
        timer.start(20000);
        loop.exec();
        if (!done || liveRes.error.isError() || liveRes.items.isEmpty())
            return failP34(QStringLiteral("Live MCPEDL check failed: %1").arg(liveRes.error.message));
        std::fprintf(stdout, "[Phase 34] Live MCPEDL fetched %d items (total=%d, first='%s').\n",
                     static_cast<int>(liveRes.items.size()), liveRes.totalCount,
                     qPrintable(liveRes.items.first().title));
    }

    // 7. UI integration, extension tab toggling, Files modal, Load More, CurseForge setup panel & screenshots
    {
        const QByteArray thumbGreen = makeTestPng(QColor("#0F766E"), QColor("#064E3B"));
        const QByteArray thumbBlue = makeTestPng(QColor("#1D4ED8"), QColor("#1E1B4B"));
        const QByteArray thumbOrange = makeTestPng(QColor("#EA580C"), QColor("#431407"));
        ThumbnailCache::instance().setTransportForTesting(
            [&](const net::HttpRequest &req, QObject *, net::HttpCallback done) {
                net::HttpResponse r;
                r.statusCode = 200;
                const QString p = req.url.path();
                if (p.contains(QLatin1String("bare"))) r.body = thumbBlue;
                else if (p.contains(QLatin1String("as.png"))) r.body = thumbOrange;
                else r.body = thumbGreen;
                done(r);
            });

        const QString dataDir = tempRoot.filePath(QStringLiteral("ui"));
        const QString srvDir = dataDir + QStringLiteral("/srv");
        QDir().mkpath(srvDir);
        ServerDefinition def;
        def.id = QStringLiteral("p34-ui-srv");
        def.name = QStringLiteral("Survival Realm");
        def.directory = srvDir;
        def.minecraft = QStringLiteral("1.21.50");
        def.endstone = QStringLiteral("0.5.7");
        writeJsonFile(dataDir + QStringLiteral("/servers.json"), QJsonObject{
            {QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("activeServer"), def.id},
            {QStringLiteral("servers"), QJsonArray{def.toJson()}}
        });

        settings.setValue(QStringLiteral("appearance/light"), false);
        settings.setValue(QStringLiteral("onboarding/seen"), true);
        settings.setValue(QStringLiteral("contentProviders/mcpedl/installed"), true);
        settings.setValue(QStringLiteral("contentProviders/mcpedl/enabled"), true);
        settings.setValue(QStringLiteral("contentProviders/curseforge/installed"), true);
        settings.setValue(QStringLiteral("contentProviders/curseforge/enabled"), true);

        MainWindow window(nullptr, dataDir);
        window.resize(1360, 880);
        window.show();
        pumpMs(120);

        // Extensions view
        window.navigate(Page::Content, QStringLiteral("extensions"));
        pumpMs(150);
        saveShot(&window, screenshotDir, QStringLiteral("01-extensions-dark.png"));

        // Verify diagnostics report contains no secret values
        const QString diag = extensions::ExtensionRegistry::diagnosticsReport(extensions::ExtensionId::CurseForge);
        if (!diag.contains(QStringLiteral("No private tokens")))
            return failP34("CurseForge diagnostics report missing redaction assurance.");

        // MCPEDL portal with mock live data + thumbnails
        window.navigate(Page::Content, QStringLiteral("mcpedl"));
        pumpMs(60);
        auto *mpPage = window.contentWorkspace_->mcpedlPage();
        if (!mpPage)
            return failP34("MCPEDL portal page was not created.");
        mpPage->setTransportForTesting([](const net::HttpRequest &req, QObject *, net::HttpCallback done) {
            net::HttpResponse r;
            r.statusCode = 200;
            const int pg = QUrlQuery(req.url).queryItemValue(QStringLiteral("page")).toInt();
            r.body = sampleMcpedlJson(pg == 2 ? 2 : 1);
            done(r);
        });
        mpPage->reloadLive(true);
        pumpMs(180);
        if (mpPage->displayedCardCount() != 3)
            return failP34(QStringLiteral("MCPEDL displayed %1 cards, expected 3.").arg(mpPage->displayedCardCount()));
        saveShot(&window, screenshotDir, QStringLiteral("02-mcpedl-dark.png"));

        // Load More appends page 2 and deduplicates overlapping slug
        mpPage->loadNextPageForTesting();
        pumpMs(120);
        if (mpPage->displayedCardCount() != 4)
            return failP34(QStringLiteral("MCPEDL Load More produced %1 cards, expected 4 (deduped).").arg(mpPage->displayedCardCount()));

        // Open Files modal & screenshot it
        mpPage->openFilesModalForFirstItem();
        pumpMs(160);
        if (auto *modal = mpPage->findChild<QDialog *>(QStringLiteral("portalFilesDialog"))) {
            saveShot(modal, screenshotDir, QStringLiteral("03-mcpedl-files-modal.png"));
            modal->reject();
        } else {
            return failP34("MCPEDL Files modal did not open.");
        }

        // Quick tag toggle sets and clears
        mpPage->triggerQuickTagForTesting(QStringLiteral("furniture"));
        pumpMs(80);
        mpPage->triggerQuickTagForTesting(QStringLiteral("furniture"));
        pumpMs(80);

        // CurseForge setup panel (when gateway disabled & no API key — hides duplicate notice, skeletons, quick tags)
        settings.setValue(QStringLiteral("contentProviders/curseforge/gatewayUrl"), QStringLiteral("off"));
        window.navigate(Page::Content, QStringLiteral("curseforge"));
        pumpMs(120);
        auto *cfPage = window.contentWorkspace_->curseForgePage();
        if (!cfPage || !cfPage->isSetupPanelVisible())
            return failP34("CurseForge inline BYO API key setup panel should be visible when unconfigured.");
        if (auto *errN = cfPage->findChild<QWidget *>(QStringLiteral("portalErrorNotice")); errN && !errN->isHidden())
            return failP34("Duplicate error notice must be hidden while CurseForge setup panel is open.");
        saveShot(&window, screenshotDir, QStringLiteral("04-curseforge-setup-dark.png"));

        // CurseForge populated cards (enter key through real inline setup UI & click Save & Connect)
        cfPage->setTransportForTesting([](const net::HttpRequest &, QObject *, net::HttpCallback done) {
            net::HttpResponse r;
            r.statusCode = 200;
            r.body = sampleCurseForgeJson();
            done(r);
        });
        auto *keyInput = cfPage->findChild<QLineEdit *>(QStringLiteral("cfApiKeyInput"));
        auto *saveBtn = cfPage->findChild<QPushButton *>(QStringLiteral("cfSaveKeyButton"));
        if (!keyInput || !saveBtn)
            return failP34("CurseForge setup panel input or Save & Connect button missing.");
        keyInput->setText(QStringLiteral("test-fake-key-for-ui-only"));
        saveBtn->click();
        pumpMs(200);
        if (cfPage->isSetupPanelVisible())
            return failP34("CurseForge setup panel stayed visible after Save & Connect.");
        if (cfPage->displayedCardCount() != 2)
            return failP34(QStringLiteral("CurseForge displayed %1 cards, expected 2.").arg(cfPage->displayedCardCount()));
        saveShot(&window, screenshotDir, QStringLiteral("05-curseforge-cards-dark.png"));
        settings.remove(QStringLiteral("contentProviders/curseforge/gatewayUrl"));

        // Light mode screenshots
        window.light_ = true;
        window.applyAppearance();
        window.navigate(Page::Content, QStringLiteral("mcpedl"));
        saveShot(&window, screenshotDir, QStringLiteral("06-mcpedl-light.png"));
        window.navigate(Page::Content, QStringLiteral("extensions"));
        saveShot(&window, screenshotDir, QStringLiteral("07-extensions-light.png"));

        // Narrow responsive check
        window.resize(900, 720);
        window.navigate(Page::Content, QStringLiteral("mcpedl"));
        saveShot(&window, screenshotDir, QStringLiteral("08-mcpedl-narrow.png"));

        // Disabling MCPEDL via real Extensions UI button hides its tab and unregisters provider
        window.navigate(Page::Content, QStringLiteral("extensions"));
        pumpMs(80);
        auto *toggleMp = window.contentWorkspace_->findChild<QPushButton *>(QStringLiteral("changeExtension_mcpedl"));
        if (!toggleMp)
            return failP34("changeExtension_mcpedl button missing from Extensions page.");
        toggleMp->click();
        pumpMs(80);
        if (extensions::ExtensionRegistry::isEnabled(extensions::ExtensionId::Mcpedl))
            return failP34("Disabling MCPEDL did not persist.");
        if (ContentProviderRegistry::instance().find(QStringLiteral("mcpedl")))
            return failP34("Disabling MCPEDL did not unregister it from ContentProviderRegistry.");

        CurseForgeProvider::clearApiKey();
        window.close();
    }

    std::fprintf(stdout, "[Phase 34] ALL Content Providers (MCPEDL + CurseForge + Extensions) tests PASSED.\n");
    return 0;
}
