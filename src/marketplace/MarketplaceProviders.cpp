#include "marketplace/MarketplaceProviders.hpp"
#include "content/BedrockPacks.hpp"
#include "services/Diagnostics.hpp"
#include "services/LeviCatalogue.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QUrlQuery>
#include <algorithm>

namespace marketplace {
namespace {
constexpr qint64 maxApiBytes = 4LL * 1024 * 1024;

QString trP(const char *text)
{
    return QCoreApplication::translate("MarketplaceProviders", text);
}

ContentKind inferAssetKind(const QString &fileName, const QString &repoText, QString &loaderReq)
{
    const QString lower = fileName.toLower();
    if (lower.endsWith(".whl")) {
        loaderReq = QStringLiteral("endstone");
        return ContentKind::EndstonePlugin;
    }
    if (lower.endsWith(".mcaddon")) {
        loaderReq = QStringLiteral("bedrock");
        return ContentKind::Addon;
    }
    if (lower.endsWith(".mcpack")) {
        loaderReq = QStringLiteral("bedrock");
        return repoText.contains("resource", Qt::CaseInsensitive) ? ContentKind::ResourcePack : ContentKind::BehaviorPack;
    }
    if (lower.endsWith(".mcworld")) {
        loaderReq = QStringLiteral("bedrock");
        return ContentKind::World;
    }
    if (lower.endsWith(".mctemplate")) {
        loaderReq = QStringLiteral("bedrock");
        return ContentKind::WorldTemplate;
    }
    if (lower.endsWith(".dll") || lower.endsWith(".so")) {
        if (repoText.contains("levilamina", Qt::CaseInsensitive)) {
            loaderReq = QStringLiteral("levilamina");
            return ContentKind::LeviLaminaMod;
        }
        loaderReq = QStringLiteral("endstone");
        return ContentKind::EndstonePlugin;
    }
    if (lower.endsWith(".zip") || lower.endsWith(".tar.gz")) {
        if (repoText.contains("endstone-optimizer", Qt::CaseInsensitive) || repoText.contains("optimizer", Qt::CaseInsensitive)) {
            loaderReq = QStringLiteral("endstone");
            return ContentKind::UtilityTool;
        }
        if (repoText.contains("levilamina", Qt::CaseInsensitive)) {
            loaderReq = QStringLiteral("levilamina");
            return ContentKind::LeviLaminaMod;
        }
        if (repoText.contains("endstone", Qt::CaseInsensitive)) {
            loaderReq = QStringLiteral("endstone");
            return ContentKind::EndstonePlugin;
        }
        return ContentKind::Addon;
    }
    return ContentKind::Unknown;
}

bool isSourceOrUnsupportedAsset(const QString &fileName)
{
    const QString lower = fileName.toLower();
    if (lower.endsWith(".sha256") || lower.endsWith(".sig") || lower.endsWith(".asc") || lower.endsWith(".txt"))
        return true;
    if (lower.contains("source") && (lower.endsWith(".zip") || lower.endsWith(".tar.gz")))
        return true;
    return false;
}

QString stripHtmlAndEntities(QString text)
{
    static const QRegularExpression htmlTagRe(QStringLiteral("<[^>]*>"));
    static const QRegularExpression numericDecRe(QStringLiteral("&#(\\d+);"));
    static const QRegularExpression numericHexRe(QStringLiteral("&#[xX]([0-9a-fA-F]+);"));

    text.replace(htmlTagRe, QStringLiteral(" "));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "), Qt::CaseInsensitive);
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""), Qt::CaseInsensitive);
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&apos;"), QStringLiteral("'"), Qt::CaseInsensitive);
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"), Qt::CaseInsensitive);
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"), Qt::CaseInsensitive);

    QString out;
    out.reserve(text.size());
    qsizetype last = 0;
    auto decIt = numericDecRe.globalMatch(text);
    while (decIt.hasNext()) {
        const auto m = decIt.next();
        out.append(QStringView(text).mid(last, m.capturedStart() - last));
        bool ok = false;
        const uint code = m.captured(1).toUInt(&ok);
        if (ok && code > 0 && code <= 0x10FFFF)
            out.append(QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1));
        else
            out.append(m.captured(0));
        last = m.capturedEnd();
    }
    out.append(QStringView(text).mid(last));
    text = std::move(out);

    out.clear();
    last = 0;
    auto hexIt = numericHexRe.globalMatch(text);
    while (hexIt.hasNext()) {
        const auto m = hexIt.next();
        out.append(QStringView(text).mid(last, m.capturedStart() - last));
        bool ok = false;
        const uint code = m.captured(1).toUInt(&ok, 16);
        if (ok && code > 0 && code <= 0x10FFFF)
            out.append(QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1));
        else
            out.append(m.captured(0));
        last = m.capturedEnd();
    }
    out.append(QStringView(text).mid(last));
    out.replace(QStringLiteral("&amp;"), QStringLiteral("&"), Qt::CaseInsensitive);
    return out.simplified();
}

QUrl normalizeMcpedlCdnUrl(const QString &rawUrl)
{
    QUrl url(rawUrl.trimmed());
    if (url.isValid() && url.host().compare(QStringLiteral("edge.mcpedl.com"), Qt::CaseInsensitive) == 0)
        url.setHost(QStringLiteral("edge.forgecdn.net"));
    return url;
}

double parseNormalizedRating(const QJsonValue &val)
{
    double r = -1.0;
    if (val.isDouble()) {
        r = val.toDouble(-1.0);
    } else if (val.isString()) {
        bool ok = false;
        const double parsed = val.toString().trimmed().toDouble(&ok);
        if (ok) r = parsed;
    }
    if (r <= 0.0 || r > 5.0)
        return -1.0;
    return r;
}

QByteArray parseSha256Field(const QString &digest)
{
    QString hex = digest.trimmed().toLower();
    if (hex.startsWith(QStringLiteral("sha256:")))
        hex = hex.mid(7);
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return re.match(hex).hasMatch() ? QByteArray::fromHex(hex.toLatin1()) : QByteArray{};
}

ProviderStatus classifyHttpError(const HttpResponse &resp)
{
    if (resp.networkTimeout || resp.statusCode == 0)
        return ProviderStatus::NetworkUnavailable;
    if (resp.statusCode == 401 || resp.statusCode == 403) {
        if (resp.rateLimitRemaining == QStringLiteral("0"))
            return ProviderStatus::RateLimited;
        return ProviderStatus::InvalidAuth;
    }
    if (resp.statusCode == 429)
        return ProviderStatus::RateLimited;
    if (resp.statusCode >= 400)
        return ProviderStatus::Error;
    return ProviderStatus::Ready;
}

MarketplaceListing convertLeviEntry(const LeviCatalogueEntry &entry, bool asBedrinth)
{
    MarketplaceListing item;
    item.provider = asBedrinth ? ProviderId::Bedrinth : ProviderId::LeviMc;
    item.id = entry.id;
    item.lipPackageId = entry.id;
    item.canonicalSlug = entry.id.section('/', -1);
    item.title = entry.name;
    item.author = entry.owner.isEmpty() ? QStringLiteral("LeviMC Community") : entry.owner;
    item.summary = entry.description;
    item.fullDescription = entry.description;
    item.kind = ContentKind::LeviLaminaMod;
    item.tags = entry.tags;
    item.supportedBedrockVersions = entry.bedrockVersions;
    item.loaderRequirement = QStringLiteral("levilamina");
    item.platforms = {QStringLiteral("win-x64")};
    item.projectUrl = entry.page;
    item.thumbnailUrl = entry.thumbnail;
    item.categories.append(ContentCategory::LeviLaminaMods);
    const auto inferred = inferCategory(entry.tags, item.kind, entry.description);
    if (!item.categories.contains(inferred))
        item.categories.append(inferred);

    for (const auto &depStr : entry.dependencies) {
        const auto parts = depStr.split(' ', Qt::SkipEmptyParts);
        if (!parts.isEmpty()) {
            MarketplaceDependency dep;
            dep.id = parts.first();
            dep.name = parts.first().section('/', -1);
            dep.versionConstraint = parts.size() > 1 ? parts.mid(1).join(' ') : QString{};
            item.dependencies.append(dep);
        }
    }

    // Populate summary release slot; full candidates loaded lazily in details
    MarketplaceRelease rel;
    rel.id = entry.id + QStringLiteral("@latest");
    rel.version = trP("See releases");
    rel.title = trP("Official Lip package (click View Details to inspect candidates)");
    rel.bedrockVersions = entry.bedrockVersions;
    rel.loaderRequirement = QStringLiteral("levilamina");
    rel.platforms = {QStringLiteral("win-x64")};
    rel.dependencies = item.dependencies;
    rel.externalPageUrl = entry.page;
    rel.downloadMode = DownloadMode::LipPlanOnly;
    item.releases.append(rel);
    return item;
}
} // namespace

void MarketplaceProvider::fetchListingDetails(
    const MarketplaceListing &listing,
    const ProviderConfig &,
    const AsyncHttpTransport &,
    QObject *,
    std::function<void(MarketplaceListing, QString error)> done)
{
    if (done) done(listing, {});
}

QList<MarketplaceListing> parseGitHubReleasesJson(
    const QString &repoSlug,
    const QByteArray &repoJson,
    const QByteArray &releasesJson,
    QString &error)
{
    QJsonParseError err{};
    const auto relDoc = QJsonDocument::fromJson(releasesJson, &err);
    if (err.error != QJsonParseError::NoError || !relDoc.isArray()) {
        error = trP("GitHub returned invalid releases JSON.");
        return {};
    }

    QString author = repoSlug.section('/', 0, 0);
    QString repoName = repoSlug.section('/', 1, 1);
    QString repoDesc;
    QString license;
    QUrl avatar;
    QUrl projectUrl(QStringLiteral("https://github.com/") + repoSlug);

    if (!repoJson.isEmpty()) {
        const auto rObj = QJsonDocument::fromJson(repoJson).object();
        if (!rObj.isEmpty()) {
            if (!rObj.value("description").toString().isEmpty())
                repoDesc = rObj.value("description").toString().left(1000);
            const auto ownerObj = rObj.value("owner").toObject();
            if (!ownerObj.value("login").toString().isEmpty())
                author = ownerObj.value("login").toString().left(80);
            const QUrl av(ownerObj.value("avatar_url").toString());
            if (isSafeProviderUrl(av)) avatar = av;
            const auto licObj = rObj.value("license").toObject();
            license = licObj.value("spdx_id").toString();
            if (license == QStringLiteral("NOASSERTION")) license.clear();
            const QUrl html(rObj.value("html_url").toString());
            if (isSafeProviderUrl(html)) projectUrl = html;
        }
    }

    const QString combinedText = repoName + ' ' + repoDesc;
    MarketplaceListing listing;
    listing.provider = ProviderId::GitHubReleases;
    listing.id = QStringLiteral("github.com/") + repoSlug.toLower();
    listing.canonicalSlug = repoName.toLower();
    listing.title = repoName;
    listing.author = author;
    listing.summary = repoDesc.isEmpty() ? trP("GitHub repository releases for %1").arg(repoSlug) : repoDesc;
    listing.fullDescription = listing.summary;
    listing.license = license;
    listing.projectUrl = projectUrl;
    listing.thumbnailUrl = avatar;
    listing.loaderRequirement = repoSlug.contains("levilamina", Qt::CaseInsensitive) ? QStringLiteral("levilamina")
        : (combinedText.contains("endstone", Qt::CaseInsensitive) ? QStringLiteral("endstone") : QStringLiteral("bedrock"));
    listing.kind = listing.loaderRequirement == QStringLiteral("levilamina") ? ContentKind::LeviLaminaMod
        : (combinedText.contains("optimizer", Qt::CaseInsensitive) ? ContentKind::UtilityTool : ContentKind::EndstonePlugin);
    listing.categories.append(inferCategory({}, listing.kind, combinedText));

    const auto relArr = relDoc.array();
    for (const auto &v : relArr) {
        if (!v.isObject() || listing.releases.size() >= 15) continue;
        const auto relObj = v.toObject();
        if (relObj.value("draft").toBool()) continue;
        const QString tag = relObj.value("tag_name").toString().left(64);
        const QString body = relObj.value("body").toString().left(4000);
        const bool pre = relObj.value("prerelease").toBool();
        const QDateTime pubAt = QDateTime::fromString(relObj.value("published_at").toString(), Qt::ISODate);
        const QUrl relHtml(relObj.value("html_url").toString());
        if (pubAt.isValid() && (!listing.updatedAt.isValid() || pubAt > listing.updatedAt))
            listing.updatedAt = pubAt;

        const auto assets = relObj.value("assets").toArray();
        int addedAssets = 0;
        for (const auto &aVal : assets) {
            if (!aVal.isObject()) continue;
            const auto asset = aVal.toObject();
            const QString fileName = asset.value("name").toString().left(160);
            if (fileName.isEmpty() || isSourceOrUnsupportedAsset(fileName))
                continue;
            const QUrl dlUrl(asset.value("browser_download_url").toString());
            if (!isSafeProviderUrl(dlUrl))
                continue;

            QString assetLoader = listing.loaderRequirement;
            const ContentKind assetKind = inferAssetKind(fileName, combinedText, assetLoader);
            if (assetKind == ContentKind::Unknown)
                continue;

            MarketplaceRelease mr;
            mr.id = QString::number(asset.value("id").toInteger());
            mr.version = tag;
            mr.title = relObj.value("name").toString().left(120);
            mr.changelog = body;
            mr.fileName = fileName;
            mr.loaderRequirement = assetLoader;
            mr.publishedAt = pubAt;
            mr.prerelease = pre;
            mr.fileSizeBytes = static_cast<qint64>(asset.value("size").toDouble(-1));
            mr.publisherSha256 = parseSha256Field(asset.value("digest").toString());
            mr.downloadUrl = dlUrl;
            mr.externalPageUrl = relHtml.isValid() ? relHtml : projectUrl;
            mr.downloadMode = DownloadMode::DirectDownload;

            const QString lower = fileName.toLower();
            if (lower.contains("windows") || lower.contains("win-x64") || lower.endsWith(".dll"))
                mr.platforms = {QStringLiteral("win-x64")};
            else if (lower.contains("linux") || lower.endsWith(".so"))
                mr.platforms = {QStringLiteral("linux-x64")};
            else if (lower.endsWith(".whl") || lower.endsWith(".mcpack") || lower.endsWith(".mcaddon")
                     || lower.endsWith(".mcworld") || lower.endsWith(".mctemplate"))
                mr.platforms = {QStringLiteral("any")};

            if (addedAssets == 0)
                listing.kind = assetKind;
            listing.releases.append(mr);
            ++addedAssets;
        }

        // Preserve release notes visibility even if a release only links to manual download or source
        if (addedAssets == 0 && !tag.isEmpty()) {
            MarketplaceRelease fallback;
            fallback.id = tag;
            fallback.version = tag;
            fallback.title = relObj.value("name").toString().left(120);
            fallback.changelog = body;
            fallback.publishedAt = pubAt;
            fallback.prerelease = pre;
            fallback.sourceArchive = !relObj.value("zipball_url").toString().isEmpty();
            fallback.externalPageUrl = relHtml.isValid() ? relHtml : projectUrl;
            fallback.downloadMode = DownloadMode::ExternalBrowserOnly;
            listing.releases.append(fallback);
        }
    }

    if (listing.releases.isEmpty())
        return {};
    return {listing};
}

QList<MarketplaceListing> parseCurseForgeSearchJson(const QByteArray &json, QString &error)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().value("data").isArray()) {
        error = trP("CurseForge returned an unexpected payload.");
        return {};
    }

    QList<MarketplaceListing> results;
    for (const auto &entry : doc.object().value("data").toArray()) {
        if (!entry.isObject() || results.size() >= 100) continue;
        const auto obj = entry.toObject();
        const int gameId = obj.value("gameId").toInt();
        // Enforce Minecraft Bedrock (78022); mark anything else incompatible/excluded
        MarketplaceListing l;
        l.provider = ProviderId::CurseForge;
        l.id = QString::number(obj.value("id").toInteger());
        l.canonicalSlug = obj.value("slug").toString().left(120);
        l.title = obj.value("name").toString().left(140);
        if (l.id.isEmpty() || l.title.isEmpty()) continue;

        l.javaEditionOnly = (gameId != 0 && gameId != 78022);
        l.summary = obj.value("summary").toString().left(800);
        l.fullDescription = l.summary;
        l.downloadCount = static_cast<qint64>(obj.value("downloadCount").toDouble(-1));
        l.updatedAt = QDateTime::fromString(obj.value("dateModified").toString(), Qt::ISODate);

        QStringList authors;
        for (const auto &a : obj.value("authors").toArray())
            authors.append(a.toObject().value("name").toString());
        l.author = authors.join(", ");

        const auto links = obj.value("links").toObject();
        const QUrl web(links.value("websiteUrl").toString());
        if (isSafeProviderUrl(web)) l.projectUrl = web;

        const QUrl thumb(obj.value("logo").toObject().value("thumbnailUrl").toString());
        if (isSafeProviderUrl(thumb)) l.thumbnailUrl = thumb;
        for (const auto &shot : obj.value("screenshots").toArray()) {
            const QUrl su(shot.toObject().value("url").toString());
            if (isSafeProviderUrl(su)) l.screenshotUrls.append(su);
        }

        // Class IDs on CurseForge Bedrock (gameId=78022: 4984=Addons, 6913=Maps, 6929=Textures, 6940=Scripts, 6925=Skins + legacy ids)
        const int classId = obj.value("classId").toInt();
        if (classId == 6925) continue; // Skins are out of server scope
        if (classId == 4984 || classId == 4559 || classId == 6945) l.kind = ContentKind::Addon;
        else if (classId == 6929 || classId == 4557 || classId == 6942) l.kind = ContentKind::ResourcePack;
        else if (classId == 6913 || classId == 4558 || classId == 6944) l.kind = ContentKind::World;
        else if (classId == 6940) l.kind = ContentKind::Addon;
        else l.kind = ContentKind::Addon;
        l.loaderRequirement = QStringLiteral("bedrock");
        l.platforms = {QStringLiteral("any")};

        QStringList catNames;
        for (const auto &c : obj.value("categories").toArray())
            catNames.append(c.toObject().value("name").toString());
        l.tags = catNames;
        l.categories.append(inferCategory(catNames, l.kind, l.summary));

        for (const auto &f : obj.value("latestFiles").toArray()) {
            if (!f.isObject()) continue;
            const auto fObj = f.toObject();
            const QString fileName = fObj.value("fileName").toString().left(160);
            if (fileName.endsWith(QStringLiteral(".jar"), Qt::CaseInsensitive))
                continue; // Exclude Java Edition .jar mods from Bedrock listings
            MarketplaceRelease mr;
            mr.id = QString::number(fObj.value("id").toInteger());
            mr.fileName = fileName;
            mr.version = mr.fileName;
            mr.title = fObj.value("displayName").toString().left(120);
            mr.fileSizeBytes = static_cast<qint64>(fObj.value("fileLength").toDouble(-1));
            mr.publishedAt = QDateTime::fromString(fObj.value("fileDate").toString(), Qt::ISODate);
            for (const auto &gv : fObj.value("gameVersions").toArray()) {
                const QString g = gv.toString();
                if (!g.isEmpty() && !g.contains("Client", Qt::CaseInsensitive) && !g.contains("Server", Qt::CaseInsensitive))
                    mr.bedrockVersions.append(g);
            }
            for (const auto &dep : fObj.value("dependencies").toArray()) {
                const auto dObj = dep.toObject();
                const int relType = dObj.value("relationType").toInt();
                if (relType == 2 || relType == 3) { // Optional or RequiredDependency
                    MarketplaceDependency md;
                    md.id = QString::number(dObj.value("modId").toInteger());
                    md.name = QStringLiteral("CurseForge #") + md.id;
                    md.optional = (relType == 2);
                    mr.dependencies.append(md);
                }
            }
            const QUrl dlUrl(fObj.value("downloadUrl").toString());
            if (isSafeProviderUrl(dlUrl)) {
                mr.downloadUrl = dlUrl;
                mr.downloadMode = DownloadMode::DirectDownload;
            } else {
                // Respect author distribution restrictions cleanly
                mr.externalPageUrl = l.projectUrl;
                mr.downloadMode = DownloadMode::ExternalBrowserOnly;
            }
            l.releases.append(mr);
        }
        l.requiresManualVisit = std::none_of(l.releases.cbegin(), l.releases.cend(), [](const MarketplaceRelease &r) {
            return r.downloadMode == DownloadMode::DirectDownload;
        });
        if (!l.releases.isEmpty())
            l.supportedBedrockVersions = l.releases.first().bedrockVersions;
        results.append(l);
    }
    return results;
}

int parseCurseForgePaginationTotal(const QByteArray &json)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return -1;
    const int total = doc.object().value("pagination").toObject().value("totalCount").toInt(-1);
    return total >= 0 ? total : -1;
}

QList<MarketplaceRelease> parseCurseForgeFilesJson(const QByteArray &json, const QUrl &projectUrl, QString &error)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().value("data").isArray()) {
        error = trP("CurseForge returned an unexpected files payload.");
        return {};
    }
    QList<MarketplaceRelease> releases;
    for (const auto &f : doc.object().value("data").toArray()) {
        if (!f.isObject() || releases.size() >= 32) continue;
        const auto fObj = f.toObject();
        const QString fileName = fObj.value("fileName").toString().left(160);
        if (fileName.endsWith(QStringLiteral(".jar"), Qt::CaseInsensitive))
            continue; // Exclude Java Edition .jar files
        MarketplaceRelease mr;
        mr.id = QString::number(fObj.value("id").toInteger());
        mr.fileName = fileName;
        mr.version = mr.fileName.isEmpty() ? mr.id : mr.fileName;
        mr.title = fObj.value("displayName").toString().left(120);
        mr.fileSizeBytes = static_cast<qint64>(fObj.value("fileLength").toDouble(-1));
        mr.publishedAt = QDateTime::fromString(fObj.value("fileDate").toString(), Qt::ISODate);
        for (const auto &gv : fObj.value("gameVersions").toArray()) {
            const QString g = gv.toString().trimmed();
            if (!g.isEmpty() && !g.contains("Client", Qt::CaseInsensitive) && !g.contains("Server", Qt::CaseInsensitive))
                mr.bedrockVersions.append(g);
        }
        for (const auto &dep : fObj.value("dependencies").toArray()) {
            const auto dObj = dep.toObject();
            const int relType = dObj.value("relationType").toInt();
            if (relType == 2 || relType == 3) {
                MarketplaceDependency md;
                md.id = QString::number(dObj.value("modId").toInteger());
                md.name = QStringLiteral("CurseForge #") + md.id;
                md.optional = (relType == 2);
                mr.dependencies.append(md);
            }
        }
        const QUrl dlUrl(fObj.value("downloadUrl").toString());
        if (isSafeProviderUrl(dlUrl)) {
            mr.downloadUrl = dlUrl;
            mr.downloadMode = DownloadMode::DirectDownload;
        } else {
            mr.externalPageUrl = projectUrl;
            mr.downloadMode = DownloadMode::ExternalBrowserOnly;
        }
        releases.append(mr);
    }
    return releases;
}

int parseMcpedlSubmissionsTotal(const QByteArray &json)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return -1;
    const int total = doc.object().value("meta").toObject().value("total").toInt(-1);
    return total >= 0 ? total : -1;
}

QList<MarketplaceListing> parseMcpedlSubmissionsJson(const QByteArray &json, QString &error)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().value("data").isArray()) {
        error = trP("MCPEDL submissions API returned an unexpected payload.");
        return {};
    }

    QList<MarketplaceListing> results;
    for (const auto &entry : doc.object().value("data").toArray()) {
        if (!entry.isObject() || results.size() >= 100) continue;
        const auto obj = entry.toObject();
        const int typeId = obj.value("type_id").toInt();
        if (typeId == 5) continue; // Skip pure skin packs

        const QString slug = obj.value("slug").toString().trimmed();
        const QString rawId = obj.value("id").isString()
            ? obj.value("id").toString()
            : QString::number(obj.value("id").toInteger(obj.value("submission_id").toInteger()));
        if (slug.isEmpty() && (rawId.isEmpty() || rawId == QStringLiteral("0")))
            continue;

        MarketplaceListing l;
        l.provider = ProviderId::Mcpedl;
        l.id = !slug.isEmpty() ? slug : rawId;
        l.canonicalSlug = slug;
        l.title = stripHtmlAndEntities(obj.value("title").toString()).left(140);
        if (l.title.isEmpty()) continue;

        l.summary = stripHtmlAndEntities(obj.value("short_description").toString());
        if (l.summary.isEmpty())
            l.summary = stripHtmlAndEntities(obj.value("summary").toString());
        l.summary = l.summary.left(800);
        l.fullDescription = stripHtmlAndEntities(obj.value("summary").toString());
        if (l.fullDescription.isEmpty())
            l.fullDescription = l.summary;

        QString author = stripHtmlAndEntities(obj.value("display_name").toString());
        if (author.isEmpty()) author = obj.value("username").toString().trimmed();
        if (author.isEmpty()) author = QStringLiteral("MCPEDL Creator");
        l.author = author;
        l.rating = parseNormalizedRating(obj.value("average_rating"));

        l.downloadCount = static_cast<qint64>(obj.value("downloadCount").toDouble(-1));
        if (l.downloadCount < 0)
            l.downloadCount = static_cast<qint64>(obj.value("downloads28d").toDouble(-1));
        if (l.downloadCount < 0) {
            const qint64 popAll = obj.value("popular").toObject().value("popular_all").toString().toLongLong();
            if (popAll > 0) l.downloadCount = popAll;
        }

        const QString dateStr = !obj.value("update_date").toString().isEmpty()
            ? obj.value("update_date").toString()
            : obj.value("imported_at").toString();
        l.updatedAt = QDateTime::fromString(dateStr, Qt::ISODate);
        if (!l.updatedAt.isValid())
            l.updatedAt = QDateTime::fromString(dateStr, QStringLiteral("yyyy-MM-dd HH:mm:ss"));

        const QUrl projectUrl(!obj.value("url").toString().isEmpty()
            ? obj.value("url").toString()
            : QStringLiteral("https://mcpedl.com/%1/").arg(slug.isEmpty() ? l.id : slug));
        if (isSafeProviderUrl(projectUrl))
            l.projectUrl = projectUrl;

        const auto thumbs = obj.value("thumbnails").toObject();
        for (const QString &cand : {thumbs.value("medium").toString(), thumbs.value("large").toString(),
                                    thumbs.value("small").toString(), obj.value("image").toString()}) {
            const QUrl u(cand);
            if (isSafeProviderUrl(u)) {
                l.thumbnailUrl = u;
                break;
            }
        }
        for (const auto &img : obj.value("submission_images").toArray()) {
            if (l.screenshotUrls.size() >= 6) break;
            const QUrl su(img.toString());
            if (isSafeProviderUrl(su))
                l.screenshotUrls.append(su);
        }

        QStringList tagNames;
        QStringList catNames;
        for (const auto &c : obj.value("categories").toArray()) {
            const QString cn = stripHtmlAndEntities(c.toObject().value("name").toString());
            if (!cn.isEmpty()) catNames.append(cn);
        }
        for (const auto &t : obj.value("cf_tags").toArray()) {
            const QString tn = stripHtmlAndEntities(t.toObject().value("name").toString());
            if (!tn.isEmpty()) tagNames.append(tn);
        }
        for (const auto &t : obj.value("tags").toArray()) {
            const QString tn = stripHtmlAndEntities(t.toObject().value("name").toString());
            if (tn.isEmpty()) continue;
            tagNames.append(tn);
            if (!content::engineVersion(tn).isNull())
                l.supportedBedrockVersions.append(tn);
        }
        l.tags = tagNames;

        const QString hay = (catNames.join(' ') + ' ' + tagNames.join(' ') + ' ' + l.title).toLower();
        if (typeId == 3) l.kind = ContentKind::ResourcePack;
        else if (typeId == 2 || typeId == 4) l.kind = ContentKind::World;
        else if (hay.contains("world") || hay.contains("map")) l.kind = ContentKind::World;
        else if (hay.contains("texture") || hay.contains("resource") || hay.contains("shader")) l.kind = ContentKind::ResourcePack;
        else l.kind = ContentKind::Addon;

        l.categories.append(inferCategory(catNames + tagNames, l.kind, l.summary));
        l.loaderRequirement = QStringLiteral("bedrock");
        l.platforms = {QStringLiteral("any")};

        for (const auto &d : obj.value("downloads").toArray()) {
            if (!d.isObject()) continue;
            const auto dObj = d.toObject();
            MarketplaceRelease rel;
            const QString rawFn = dObj.value("filename").toString().trimmed();
            const QString rawName = stripHtmlAndEntities(dObj.value("name").toString());
            rel.fileName = (!rawFn.isEmpty() ? rawFn : rawName).left(160);
            rel.title = !rawName.isEmpty() ? rawName.left(120) : rel.fileName;
            rel.version = !rel.fileName.isEmpty() ? rel.fileName : QStringLiteral("latest");
            rel.id = l.id + '@' + QString::number(l.releases.size() + 1);
            rel.fileSizeBytes = static_cast<qint64>(dObj.value("fileLength").toDouble(-1));
            rel.publishedAt = QDateTime::fromString(dObj.value("fileDate").toString(), Qt::ISODate);
            rel.bedrockVersions = l.supportedBedrockVersions;

            const QUrl dlUrl = normalizeMcpedlCdnUrl(dObj.value("downloadUrl").toString());
            const QString lowerFn = rel.fileName.toLower();
            const bool supportedArchive = lowerFn.endsWith(".mcaddon") || lowerFn.endsWith(".mcpack")
                || lowerFn.endsWith(".mcworld") || lowerFn.endsWith(".mctemplate") || lowerFn.endsWith(".zip");
            if (isSafeProviderUrl(dlUrl) && supportedArchive) {
                rel.downloadUrl = dlUrl;
                rel.downloadMode = DownloadMode::DirectDownload;
            } else {
                rel.externalPageUrl = l.projectUrl.isValid() ? l.projectUrl : dlUrl;
                rel.downloadMode = DownloadMode::ExternalBrowserOnly;
            }
            l.releases.append(rel);
        }

        if (l.releases.isEmpty() && l.projectUrl.isValid()) {
            MarketplaceRelease ext;
            ext.id = l.id + QStringLiteral("@portal");
            ext.title = trP("Open on MCPEDL");
            ext.version = trP("External page");
            ext.externalPageUrl = l.projectUrl;
            ext.downloadMode = DownloadMode::ExternalBrowserOnly;
            l.releases.append(ext);
        }
        l.requiresManualVisit = std::none_of(l.releases.cbegin(), l.releases.cend(), [](const MarketplaceRelease &r) {
            return r.downloadMode == DownloadMode::DirectDownload;
        });
        results.append(l);
    }
    return results;
}

QList<MarketplaceListing> parsePlayFabCatalogJson(const QByteArray &json, QString &error)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().value("data").isObject()) {
        error = trP("PlayFab Marketplace catalog returned an unexpected payload.");
        return {};
    }
    const auto items = doc.object().value("data").toObject().value("Items").toArray();
    const auto pickLocalized = [](const QJsonObject &map) -> QString {
        for (const char *key : {"NEUTRAL", "en-US", "en-GB"}) {
            const QString val = map.value(QLatin1String(key)).toString().trimmed();
            if (!val.isEmpty()) return val;
        }
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            const QString val = it.value().toString().trimmed();
            if (!val.isEmpty()) return val;
        }
        return {};
    };

    QList<MarketplaceListing> results;
    for (const auto &entry : items) {
        if (!entry.isObject() || results.size() >= 100) continue;
        const auto obj = entry.toObject();
        const QString id = obj.value("Id").toString().trimmed();
        const QString title = pickLocalized(obj.value("Title").toObject()).left(140);
        if (id.isEmpty() || title.isEmpty()) continue;

        const auto disp = obj.value("DisplayProperties").toObject();
        ContentKind kind = ContentKind::Addon;
        QString manifestUuid;
        bool skinOnly = false;
        for (const auto &pi : disp.value("packIdentity").toArray()) {
            const auto piObj = pi.toObject();
            if (manifestUuid.isEmpty())
                manifestUuid = piObj.value("uuid").toString().trimmed();
            const QString pt = piObj.value("type").toString().toLower();
            if (pt.contains("skin") || pt.contains("persona")) {
                skinOnly = true;
            } else if (pt.contains("world") || pt.contains("template")) {
                kind = ContentKind::WorldTemplate;
                skinOnly = false;
                break;
            } else if (pt.contains("resource") || pt.contains("texture")) {
                kind = ContentKind::ResourcePack;
                skinOnly = false;
                break;
            } else if (pt.contains("addon") || pt.contains("behavior") || pt.contains("data")) {
                kind = ContentKind::Addon;
                skinOnly = false;
                break;
            }
        }
        if (skinOnly) continue;

        MarketplaceListing l;
        l.provider = ProviderId::OfficialMarketplace;
        l.id = id;
        l.canonicalSlug = id;
        l.manifestUuid = manifestUuid;
        l.title = title;
        l.summary = pickLocalized(obj.value("Description").toObject()).left(800);
        l.fullDescription = l.summary;
        l.author = disp.value("creatorName").toString().trimmed();
        if (l.author.isEmpty()) l.author = QStringLiteral("Minecraft Marketplace Partner");
        l.kind = kind;
        l.loaderRequirement = QStringLiteral("bedrock");
        l.platforms = {QStringLiteral("any")};
        l.requiresManualVisit = true;
        l.updatedAt = QDateTime::fromString(obj.value("LastModifiedDate").toString(), Qt::ISODate);
        l.projectUrl = QUrl(QStringLiteral("https://www.minecraft.net/en-us/marketplace/pdp?id=%1").arg(id));
        l.rating = parseNormalizedRating(obj.value("Rating").toObject().value("Average"));

        for (const auto &t : obj.value("Tags").toArray())
            l.tags.append(t.toString());
        l.categories.append(inferCategory(l.tags, l.kind, l.summary));

        for (const auto &img : obj.value("Images").toArray()) {
            const auto iObj = img.toObject();
            const QString tag = iObj.value("Tag").toString().toLower();
            const QUrl u(iObj.value("Url").toString());
            if (!isSafeProviderUrl(u)) continue;
            if ((tag == QStringLiteral("thumbnail") || tag == QStringLiteral("packicon")) && l.thumbnailUrl.isEmpty())
                l.thumbnailUrl = u;
            else if (l.screenshotUrls.size() < 6)
                l.screenshotUrls.append(u);
        }
        if (l.thumbnailUrl.isEmpty() && !l.screenshotUrls.isEmpty())
            l.thumbnailUrl = l.screenshotUrls.takeFirst();

        MarketplaceRelease rel;
        rel.id = id + QStringLiteral("@marketplace");
        rel.version = QStringLiteral("Marketplace Catalog");
        rel.title = trP("View on Official Minecraft Marketplace (import plain exported packs via Add-on Manager)");
        rel.externalPageUrl = l.projectUrl;
        rel.downloadMode = DownloadMode::ExternalBrowserOnly;
        l.releases.append(rel);

        results.append(l);
    }
    return results;
}

QList<MarketplaceListing> parseBedrinthRegistryJson(const QByteArray &json, QString &error)
{
    const auto levi = parseLeviCatalogue(json);
    if (!levi.error.isEmpty()) {
        error = levi.error;
        return {};
    }
    QList<MarketplaceListing> results;
    results.reserve(levi.entries.size());
    for (const auto &e : levi.entries)
        results.append(convertLeviEntry(e, true));
    return results;
}

QList<MarketplaceRelease> parseLeviModReleasesJson(const QString &modId, const QByteArray &json, QString &error)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        error = trP("Invalid LeviMC package index.");
        return {};
    }
    const auto root = doc.object();
    if (root.value("id").toString().compare(modId, Qt::CaseInsensitive) != 0 || !root.value("versions").isArray()) {
        error = trP("LeviMC package index identity mismatch.");
        return {};
    }
    QList<MarketplaceRelease> releases;
    for (const auto &v : root.value("versions").toArray()) {
        if (releases.size() >= 25) break;
        const auto relObj = v.toObject();
        const QString ver = relObj.value("version").toString().left(64);
        if (ver.isEmpty()) continue;
        const bool pre = relObj.value("prerelease").toBool();
        QStringList bedrocks;
        for (const auto &g : relObj.value("games").toObject().value("server").toArray())
            bedrocks.append(g.toString());

        const auto variants = relObj.value("variants").toObject();
        for (auto it = variants.constBegin(); it != variants.constEnd(); ++it) {
            for (const auto &bVal : it.value().toArray()) {
                const auto bObj = bVal.toObject();
                if (bObj.value("side").toString() != QStringLiteral("server")
                    || bObj.value("platform").toString() != QStringLiteral("win-x64"))
                    continue;
                MarketplaceRelease mr;
                mr.id = modId + "@" + ver + (it.key().isEmpty() ? QString{} : "#" + it.key());
                mr.version = ver;
                mr.variant = it.key().left(64);
                mr.prerelease = pre;
                mr.bedrockVersions = bedrocks;
                mr.loaderRequirement = QStringLiteral("levilamina");
                mr.platforms = {QStringLiteral("win-x64")};
                mr.externalPageUrl = QUrl(QStringLiteral("https://levimc.org/mods/") + modId + '/');
                mr.downloadMode = DownloadMode::LipPlanOnly;
                const auto depsObj = bObj.value("deps").toObject();
                for (auto dit = depsObj.constBegin(); dit != depsObj.constEnd(); ++dit) {
                    MarketplaceDependency md;
                    md.id = dit.key();
                    md.name = dit.key().section('/', -1);
                    md.versionConstraint = dit.value().toString().left(64);
                    mr.dependencies.append(md);
                }
                releases.append(mr);
                break;
            }
        }
    }
    return releases;
}

namespace {
class LeviMcProviderImpl final : public MarketplaceProvider {
public:
    explicit LeviMcProviderImpl(bool asBedrinth) : asBedrinth_(asBedrinth) {}

    ProviderId id() const override { return asBedrinth_ ? ProviderId::Bedrinth : ProviderId::LeviMc; }

    ProviderCapabilities capabilities() const override
    {
        return {
            id(),
            providerKey(id()),
            providerDisplayName(id()),
            true, true, true, true,
            false, // uses LipPlanOnly + Open Provider fallback (Phase 7 executes Lip mutations)
            true,
            false,
            false
        };
    }

    void fetchListings(
        const MarketplaceQuery &,
        const ProviderConfig &config,
        MetadataCache &cache,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(ProviderFetchOutcome)> done) override
    {
        const auto cached = cache.load(id());
        if (config.offlineMode) {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());
            outcome.state.status = cached.hit ? ProviderStatus::Offline : ProviderStatus::NetworkUnavailable;
            outcome.state.fromCache = cached.hit;
            outcome.state.staleCache = cached.expired;
            outcome.state.lastRefresh = cached.fetchedAt;
            outcome.state.message = cached.hit ? trP("Showing cached catalogue in offline mode.")
                                               : trP("No offline cache available.");
            outcome.listings = cached.listings;
            outcome.state.totalCount = outcome.listings.size();
            done(std::move(outcome));
            return;
        }

        HttpRequest req;
        req.url = QUrl(QStringLiteral("https://levimc.org/api/v4/mods/"));
        if (cached.hit && !cached.etag.isEmpty())
            req.headers.append({"If-None-Match", cached.etag.toUtf8()});

        transport(req, owner, [this, &cache, cached, done = std::move(done)](const HttpResponse &resp) mutable {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());

            if (resp.statusCode == 304 && cached.hit) {
                cache.save(id(), cached.listings, resp.etag.isEmpty() ? cached.etag : resp.etag, resp.lastModified);
                outcome.listings = cached.listings;
                outcome.state.status = ProviderStatus::Ready;
                outcome.state.fromCache = true;
                outcome.state.lastRefresh = QDateTime::currentDateTimeUtc();
                outcome.state.totalCount = outcome.listings.size();
                done(std::move(outcome));
                return;
            }

            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString parseErr;
                QList<MarketplaceListing> parsed;
                if (asBedrinth_) {
                    parsed = parseBedrinthRegistryJson(resp.body, parseErr);
                } else {
                    const auto levi = parseLeviCatalogue(resp.body);
                    parseErr = levi.error;
                    for (const auto &entry : levi.entries)
                        parsed.append(convertLeviEntry(entry, false));
                }

                if (parseErr.isEmpty()) {
                    cache.save(id(), parsed, resp.etag, resp.lastModified);
                    outcome.listings = std::move(parsed);
                    outcome.state.status = ProviderStatus::Ready;
                    outcome.state.lastRefresh = QDateTime::currentDateTimeUtc();
                    outcome.state.totalCount = outcome.listings.size();
                    done(std::move(outcome));
                    return;
                }
                outcome.state.status = ProviderStatus::InvalidResponse;
                outcome.state.message = parseErr;
            } else {
                outcome.state.status = classifyHttpError(resp);
                outcome.state.message = resp.error.isEmpty() ? providerStatusLabel(outcome.state.status) : redactCredentials(resp.error);
            }

            // Preserve valid cached data on transient network/provider failure
            if (cached.hit) {
                outcome.listings = cached.listings;
                outcome.state.fromCache = true;
                outcome.state.staleCache = cached.expired;
                outcome.state.lastRefresh = cached.fetchedAt;
                outcome.state.totalCount = outcome.listings.size();
            }
            done(std::move(outcome));
        });
    }

    void fetchListingDetails(
        const MarketplaceListing &listing,
        const ProviderConfig &,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(MarketplaceListing, QString error)> done) override
    {
        HttpRequest req;
        req.url = QUrl(QStringLiteral("https://levimc.org/api/v4/mods/%1/index.json").arg(listing.id));
        transport(req, owner, [listing, done = std::move(done)](const HttpResponse &resp) mutable {
            if (resp.statusCode < 200 || resp.statusCode >= 300 || resp.body.isEmpty()) {
                done(listing, resp.error.isEmpty() ? trP("Could not fetch package releases.") : resp.error);
                return;
            }
            QString parseErr;
            auto releases = parseLeviModReleasesJson(listing.id, resp.body, parseErr);
            if (!parseErr.isEmpty()) {
                done(listing, parseErr);
                return;
            }
            MarketplaceListing updated = listing;
            if (!releases.isEmpty())
                updated.releases = std::move(releases);
            done(updated, {});
        });
    }

private:
    bool asBedrinth_;
};

class GitHubReleasesProviderImpl final : public MarketplaceProvider {
public:
    ProviderId id() const override { return ProviderId::GitHubReleases; }

    ProviderCapabilities capabilities() const override
    {
        return {
            ProviderId::GitHubReleases,
            providerKey(ProviderId::GitHubReleases),
            providerDisplayName(ProviderId::GitHubReleases),
            true, true, true, true,
            true, // Direct HTTPS asset download via DownloadQueue
            false,
            false,
            false
        };
    }

    void fetchListings(
        const MarketplaceQuery &,
        const ProviderConfig &config,
        MetadataCache &cache,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(ProviderFetchOutcome)> done) override
    {
        const auto cached = cache.load(ProviderId::GitHubReleases);
        if (config.offlineMode || config.githubRepositories.isEmpty()) {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());
            outcome.state.status = config.offlineMode && cached.hit ? ProviderStatus::Offline
                : config.offlineMode ? ProviderStatus::NetworkUnavailable : ProviderStatus::Ready;
            outcome.state.fromCache = cached.hit;
            outcome.state.staleCache = cached.expired;
            outcome.state.lastRefresh = cached.fetchedAt;
            outcome.listings = cached.listings;
            outcome.state.totalCount = outcome.listings.size();
            done(std::move(outcome));
            return;
        }

        struct Batch {
            int remaining = 0;
            QList<MarketplaceListing> combined;
            ProviderStatus worstError = ProviderStatus::Ready;
            QString firstError;
        };
        auto batch = std::make_shared<Batch>();
        batch->remaining = config.githubRepositories.size();

        const QString githubToken = config.githubToken;
        for (const QString &slug : config.githubRepositories) {
            HttpRequest repoReq;
            repoReq.url = QUrl(QStringLiteral("https://api.github.com/repos/%1").arg(slug));
            repoReq.headers.append({QByteArrayLiteral("Accept"), QByteArrayLiteral("application/vnd.github+json")});
            if (!githubToken.isEmpty())
                repoReq.headers.append({QByteArrayLiteral("Authorization"), QByteArray("Bearer " + githubToken.toUtf8())});

            transport(repoReq, owner, [this, slug, githubToken, &cache, transport, owner, cached, batch, done](const HttpResponse &repoResp) {
                HttpRequest relReq;
                relReq.url = QUrl(QStringLiteral("https://api.github.com/repos/%1/releases?per_page=10").arg(slug));
                relReq.headers.append({QByteArrayLiteral("Accept"), QByteArrayLiteral("application/vnd.github+json")});
                if (!githubToken.isEmpty())
                    relReq.headers.append({QByteArrayLiteral("Authorization"), QByteArray("Bearer " + githubToken.toUtf8())});

                const QByteArray repoBytes = (repoResp.statusCode >= 200 && repoResp.statusCode < 300) ? repoResp.body : QByteArray{};
                transport(relReq, owner, [this, slug, repoBytes, &cache, cached, batch, done](const HttpResponse &relResp) {
                    if (relResp.statusCode >= 200 && relResp.statusCode < 300 && !relResp.body.isEmpty()) {
                        QString err;
                        auto parsed = parseGitHubReleasesJson(slug, repoBytes, relResp.body, err);
                        if (err.isEmpty())
                            batch->combined.append(parsed);
                        else if (batch->firstError.isEmpty()) {
                            batch->worstError = ProviderStatus::InvalidResponse;
                            batch->firstError = err;
                        }
                    } else {
                        const auto status = classifyHttpError(relResp);
                        if (batch->worstError == ProviderStatus::Ready)
                            batch->worstError = status;
                        if (batch->firstError.isEmpty())
                            batch->firstError = redactCredentials(relResp.error);
                    }

                    if (--batch->remaining == 0) {
                        ProviderFetchOutcome outcome;
                        outcome.state.id = id();
                        outcome.state.key = providerKey(id());
                        outcome.state.displayName = providerDisplayName(id());
                        if (!batch->combined.isEmpty()) {
                            cache.save(id(), batch->combined);
                            outcome.listings = std::move(batch->combined);
                            outcome.state.status = ProviderStatus::Ready;
                            outcome.state.lastRefresh = QDateTime::currentDateTimeUtc();
                            outcome.state.totalCount = outcome.listings.size();
                        } else {
                            outcome.state.status = batch->worstError;
                            outcome.state.message = batch->firstError;
                            if (cached.hit) {
                                outcome.listings = cached.listings;
                                outcome.state.fromCache = true;
                                outcome.state.staleCache = cached.expired;
                                outcome.state.lastRefresh = cached.fetchedAt;
                                outcome.state.totalCount = outcome.listings.size();
                            }
                        }
                        done(std::move(outcome));
                    }
                });
            });
        }
    }
};

class CurseForgeProviderImpl final : public MarketplaceProvider {
public:
    ProviderId id() const override { return ProviderId::CurseForge; }

    ProviderCapabilities capabilities() const override
    {
        return {
            ProviderId::CurseForge,
            providerKey(ProviderId::CurseForge),
            providerDisplayName(ProviderId::CurseForge),
            true, true, true, true,
            true,
            false,
            true,
            false
        };
    }

    void fetchListings(
        const MarketplaceQuery &query,
        const ProviderConfig &config,
        MetadataCache &cache,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(ProviderFetchOutcome)> done) override
    {
        const auto cached = cache.load(ProviderId::CurseForge);
        if (config.offlineMode) {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());
            outcome.state.status = cached.hit ? ProviderStatus::Offline : ProviderStatus::NetworkUnavailable;
            outcome.state.fromCache = cached.hit;
            outcome.state.staleCache = cached.expired;
            outcome.state.lastRefresh = cached.fetchedAt;
            outcome.listings = cached.listings;
            outcome.state.totalCount = outcome.listings.size();
            done(std::move(outcome));
            return;
        }

        QString apiKey = config.curseForgeApiKey.trimmed();
        if (apiKey.isEmpty())
            apiKey = qEnvironmentVariable("ENDSTONE_CURSEFORGE_API_KEY").trimmed();

        if (apiKey.isEmpty()) {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());
            outcome.state.status = ProviderStatus::AuthRequired;
            outcome.state.message = trP("Set a personal CurseForge API key in Marketplace Settings to query Bedrock projects.");
            if (cached.hit) {
                outcome.listings = cached.listings;
                outcome.state.fromCache = true;
                outcome.state.totalCount = outcome.listings.size();
            }
            done(std::move(outcome));
            return;
        }

        QUrl url(QStringLiteral("https://api.curseforge.com/v1/mods/search"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("gameId"), QStringLiteral("78022")); // Minecraft Bedrock
        if (query.kindFilter == ContentKind::Addon || query.kindFilter == ContentKind::BehaviorPack)
            q.addQueryItem(QStringLiteral("classId"), QStringLiteral("4984")); // Verified live Bedrock Addons classId
        else if (query.kindFilter == ContentKind::ResourcePack)
            q.addQueryItem(QStringLiteral("classId"), QStringLiteral("6929")); // Verified live Texture Packs classId
        else if (query.kindFilter == ContentKind::World || query.kindFilter == ContentKind::WorldTemplate)
            q.addQueryItem(QStringLiteral("classId"), QStringLiteral("6913")); // Verified live Maps/Worlds classId
        else if (query.kindFilter == ContentKind::UtilityTool)
            q.addQueryItem(QStringLiteral("classId"), QStringLiteral("6940")); // Verified live Scripts classId
        else if (query.category == ContentCategory::Addons || query.category == ContentCategory::BehaviorPacks)
            q.addQueryItem(QStringLiteral("classId"), QStringLiteral("4984"));
        else if (query.category == ContentCategory::ResourcePacks)
            q.addQueryItem(QStringLiteral("classId"), QStringLiteral("6929"));
        else if (query.category == ContentCategory::Worlds || query.category == ContentCategory::WorldTemplates)
            q.addQueryItem(QStringLiteral("classId"), QStringLiteral("6913"));
        const int pageSize = qBound(10, query.pageSize, 50);
        const int pageIdx = qMax(0, query.page);
        q.addQueryItem(QStringLiteral("pageSize"), QString::number(pageSize));
        q.addQueryItem(QStringLiteral("index"), QString::number(pageIdx * pageSize));
        if (!query.searchText.trimmed().isEmpty())
            q.addQueryItem(QStringLiteral("searchFilter"), query.searchText.trimmed());
        if (query.sort == SortOrder::Updated)
            q.addQueryItem(QStringLiteral("sortField"), QStringLiteral("3"));
        else if (query.sort == SortOrder::Downloads)
            q.addQueryItem(QStringLiteral("sortField"), QStringLiteral("6"));
        else
            q.addQueryItem(QStringLiteral("sortField"), QStringLiteral("2"));
        q.addQueryItem(QStringLiteral("sortOrder"), QStringLiteral("desc"));
        url.setQuery(q);

        HttpRequest req;
        req.url = url;
        req.headers.append({QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json")});
        req.headers.append({QByteArrayLiteral("x-api-key"), apiKey.toUtf8()});

        transport(req, owner, [this, &cache, cached, query, pageIdx, pageSize, done = std::move(done)](const HttpResponse &resp) mutable {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());

            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString parseErr;
                auto parsed = parseCurseForgeSearchJson(resp.body, parseErr);
                if (parseErr.isEmpty()) {
                    const int upstreamTotal = parseCurseForgePaginationTotal(resp.body);
                    if (query.searchText.trimmed().isEmpty() && pageIdx == 0 && !query.appendPage)
                        cache.save(id(), parsed);
                    outcome.listings = std::move(parsed);
                    outcome.state.status = ProviderStatus::Ready;
                    outcome.state.lastRefresh = QDateTime::currentDateTimeUtc();
                    outcome.state.totalCount = outcome.listings.size();
                    outcome.state.upstreamTotalCount = upstreamTotal;
                    outcome.state.currentPage = pageIdx;
                    outcome.state.hasMorePages = upstreamTotal >= 0
                        ? ((pageIdx + 1) * pageSize < upstreamTotal && !outcome.listings.isEmpty())
                        : (outcome.listings.size() >= pageSize);
                    done(std::move(outcome));
                    return;
                }
                outcome.state.status = ProviderStatus::InvalidResponse;
                outcome.state.message = parseErr;
            } else {
                outcome.state.status = classifyHttpError(resp);
                outcome.state.message = outcome.state.status == ProviderStatus::InvalidAuth
                    ? trP("CurseForge rejected the configured API key.")
                    : redactCredentials(resp.error);
            }

            if (cached.hit && !query.appendPage) {
                outcome.listings = cached.listings;
                outcome.state.fromCache = true;
                outcome.state.staleCache = cached.expired;
                outcome.state.lastRefresh = cached.fetchedAt;
                outcome.state.totalCount = outcome.listings.size();
            }
            done(std::move(outcome));
        });
    }

    void fetchListingDetails(
        const MarketplaceListing &listing,
        const ProviderConfig &config,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(MarketplaceListing, QString error)> done) override
    {
        QString apiKey = config.curseForgeApiKey.trimmed();
        if (apiKey.isEmpty())
            apiKey = qEnvironmentVariable("ENDSTONE_CURSEFORGE_API_KEY").trimmed();
        if (apiKey.isEmpty()) {
            done(listing, {});
            return;
        }
        HttpRequest req;
        req.url = QUrl(QStringLiteral("https://api.curseforge.com/v1/mods/%1/files?pageSize=20").arg(listing.id));
        req.headers = {
            {QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json")},
            {QByteArrayLiteral("x-api-key"), apiKey.toUtf8()}
        };
        transport(req, owner, [listing, done = std::move(done)](const HttpResponse &resp) mutable {
            if (resp.statusCode < 200 || resp.statusCode >= 300 || resp.body.isEmpty()) {
                done(listing, resp.error.isEmpty() ? trP("Could not fetch CurseForge files.") : redactCredentials(resp.error));
                return;
            }
            QString parseErr;
            auto files = parseCurseForgeFilesJson(resp.body, listing.projectUrl, parseErr);
            if (!parseErr.isEmpty()) {
                done(listing, parseErr);
                return;
            }
            MarketplaceListing updated = listing;
            if (!files.isEmpty()) {
                updated.releases = std::move(files);
                updated.requiresManualVisit = std::none_of(updated.releases.cbegin(), updated.releases.cend(),
                    [](const MarketplaceRelease &r) { return r.downloadMode == DownloadMode::DirectDownload; });
            }
            done(updated, {});
        });
    }
};

class McpedlProviderImpl final : public MarketplaceProvider {
public:
    ProviderId id() const override { return ProviderId::Mcpedl; }

    ProviderCapabilities capabilities() const override
    {
        return {
            ProviderId::Mcpedl,
            providerKey(ProviderId::Mcpedl),
            providerDisplayName(ProviderId::Mcpedl),
            true, true, true, true,
            true, // Direct CDN downloads when exposed by submissions API
            false,
            false,
            false
        };
    }

    void fetchListings(
        const MarketplaceQuery &query,
        const ProviderConfig &config,
        MetadataCache &cache,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(ProviderFetchOutcome)> done) override
    {
        const auto cached = cache.load(id());
        if (config.offlineMode) {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());
            outcome.state.status = cached.hit ? ProviderStatus::Offline : ProviderStatus::NetworkUnavailable;
            outcome.state.fromCache = cached.hit;
            outcome.state.staleCache = cached.expired;
            outcome.state.lastRefresh = cached.fetchedAt;
            outcome.listings = cached.listings;
            outcome.state.totalCount = outcome.listings.size();
            done(std::move(outcome));
            return;
        }

        const int pageIdx = qMax(0, query.page);
        const int perPage = qBound(12, query.pageSize, 48);
        QUrl url(QStringLiteral("https://api.mcpedl.com/api/submissions"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("page"), QString::number(pageIdx + 1));
        q.addQueryItem(QStringLiteral("per_page"), QString::number(perPage));
        if (!query.searchText.trimmed().isEmpty())
            q.addQueryItem(QStringLiteral("s"), query.searchText.trimmed());
        if (query.sort == SortOrder::Updated)
            q.addQueryItem(QStringLiteral("sort"), QStringLiteral("latest"));
        else if (query.sort == SortOrder::PopularWeek)
            q.addQueryItem(QStringLiteral("sort"), QStringLiteral("popular-week"));
        else if (query.sort == SortOrder::PopularMonth)
            q.addQueryItem(QStringLiteral("sort"), QStringLiteral("popular-month"));
        else
            q.addQueryItem(QStringLiteral("sort"), QStringLiteral("popular"));
        url.setQuery(q);

        HttpRequest req;
        req.url = url;
        req.timeoutMs = 15000;
        req.headers = {
            {QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json, text/plain, */*")},
            {QByteArrayLiteral("Origin"), QByteArrayLiteral("https://mcpedl.com")},
            {QByteArrayLiteral("Referer"), QByteArrayLiteral("https://mcpedl.com/")}
        };

        auto finishMcpedl = [this, &cache, cached, query, pageIdx, perPage, done](const HttpResponse &resp) mutable {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());

            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString parseErr;
                auto parsed = parseMcpedlSubmissionsJson(resp.body, parseErr);
                if (parseErr.isEmpty()) {
                    const int upstreamTotal = parseMcpedlSubmissionsTotal(resp.body);
                    if (query.searchText.trimmed().isEmpty() && pageIdx == 0 && !query.appendPage
                        && (query.sort == SortOrder::Relevance || query.sort == SortOrder::Downloads))
                        cache.save(id(), parsed, resp.etag, resp.lastModified);
                    outcome.listings = std::move(parsed);
                    outcome.state.status = ProviderStatus::Ready;
                    outcome.state.lastRefresh = QDateTime::currentDateTimeUtc();
                    outcome.state.totalCount = outcome.listings.size();
                    outcome.state.upstreamTotalCount = upstreamTotal;
                    outcome.state.currentPage = pageIdx;
                    outcome.state.hasMorePages = upstreamTotal >= 0
                        ? ((pageIdx + 1) * perPage < upstreamTotal && !outcome.listings.isEmpty())
                        : (outcome.listings.size() >= qMax(8, perPage / 2));
                    done(std::move(outcome));
                    return;
                }
                outcome.state.status = ProviderStatus::InvalidResponse;
                outcome.state.message = parseErr;
            } else {
                outcome.state.status = classifyHttpError(resp);
                outcome.state.message = resp.error.isEmpty() ? providerStatusLabel(outcome.state.status) : redactCredentials(resp.error);
            }

            if (cached.hit && !query.appendPage) {
                outcome.listings = cached.listings;
                outcome.state.fromCache = true;
                outcome.state.staleCache = cached.expired;
                outcome.state.lastRefresh = cached.fetchedAt;
                outcome.state.totalCount = outcome.listings.size();
            }
            done(std::move(outcome));
        };

        const QPointer<QObject> guard(owner);
        transport(req, owner, [req, transport, guard, owner, finishMcpedl = std::move(finishMcpedl)](const HttpResponse &resp) mutable {
            if (resp.statusCode == 0 && guard) {
                transport(req, owner, [finishMcpedl = std::move(finishMcpedl)](const HttpResponse &retryResp) mutable {
                    finishMcpedl(retryResp);
                });
                return;
            }
            finishMcpedl(resp);
        });
    }

    void fetchListingDetails(
        const MarketplaceListing &listing,
        const ProviderConfig &,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(MarketplaceListing, QString error)> done) override
    {
        const QString slug = listing.canonicalSlug.isEmpty() ? listing.id : listing.canonicalSlug;
        if (slug.trimmed().isEmpty()) {
            done(listing, {});
            return;
        }
        QUrl url(QStringLiteral("https://api.mcpedl.com/api/submissions"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("s"), slug);
        q.addQueryItem(QStringLiteral("per_page"), QStringLiteral("5"));
        url.setQuery(q);

        HttpRequest req;
        req.url = url;
        req.timeoutMs = 15000;
        req.headers = {
            {QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json, text/plain, */*")},
            {QByteArrayLiteral("Origin"), QByteArrayLiteral("https://mcpedl.com")},
            {QByteArrayLiteral("Referer"), QByteArrayLiteral("https://mcpedl.com/")}
        };

        transport(req, owner, [listing, slug, done = std::move(done)](const HttpResponse &resp) mutable {
            if (resp.statusCode < 200 || resp.statusCode >= 300 || resp.body.isEmpty()) {
                done(listing, resp.error.isEmpty() ? trP("Could not refresh MCPEDL package files.") : redactCredentials(resp.error));
                return;
            }
            QString parseErr;
            const auto items = parseMcpedlSubmissionsJson(resp.body, parseErr);
            if (!parseErr.isEmpty() || items.isEmpty()) {
                done(listing, parseErr);
                return;
            }
            for (const auto &cand : items) {
                if (cand.canonicalSlug.compare(slug, Qt::CaseInsensitive) == 0
                    || cand.id.compare(listing.id, Qt::CaseInsensitive) == 0) {
                    MarketplaceListing updated = listing;
                    if (!cand.releases.isEmpty()) {
                        updated.releases = cand.releases;
                        updated.requiresManualVisit = cand.requiresManualVisit;
                    }
                    if (!cand.fullDescription.isEmpty()) updated.fullDescription = cand.fullDescription;
                    if (!cand.screenshotUrls.isEmpty()) updated.screenshotUrls = cand.screenshotUrls;
                    if (cand.thumbnailUrl.isValid()) updated.thumbnailUrl = cand.thumbnailUrl;
                    if (cand.rating >= 0.0) updated.rating = cand.rating;
                    if (cand.downloadCount >= 0) updated.downloadCount = cand.downloadCount;
                    done(updated, {});
                    return;
                }
            }
            done(listing, {});
        });
    }
};

class PlayFabMarketplaceProviderImpl final : public MarketplaceProvider {
public:
    ProviderId id() const override { return ProviderId::OfficialMarketplace; }

    ProviderCapabilities capabilities() const override
    {
        return {
            ProviderId::OfficialMarketplace,
            providerKey(ProviderId::OfficialMarketplace),
            providerDisplayName(ProviderId::OfficialMarketplace),
            true, true, true, true,
            false, // Official Marketplace paid/DRM bundles require official client export
            true,  // Authorized PlayFab EntityToken required on 20ca2.playfabapi.com
            false,
            true
        };
    }

    static QString resolvedEndpoint(const ProviderConfig &config)
    {
        const QString ep = config.playFabEndpoint.trimmed();
        return ep.isEmpty() ? QStringLiteral("https://20ca2.playfabapi.com")
                            : ep.endsWith('/') ? ep.chopped(1) : ep;
    }

    static QString resolvedToken(const ProviderConfig &config)
    {
        QString tok = config.playFabEntityToken.trimmed();
        if (tok.isEmpty())
            tok = qEnvironmentVariable("ENDSTONE_PLAYFAB_TOKEN").trimmed();
        return tok;
    }

    void fetchListings(
        const MarketplaceQuery &query,
        const ProviderConfig &config,
        MetadataCache &cache,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(ProviderFetchOutcome)> done) override
    {
        const auto cached = cache.load(id());
        if (config.offlineMode) {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());
            outcome.state.status = cached.hit ? ProviderStatus::Offline : ProviderStatus::NetworkUnavailable;
            outcome.state.fromCache = cached.hit;
            outcome.state.staleCache = cached.expired;
            outcome.state.lastRefresh = cached.fetchedAt;
            outcome.listings = cached.listings;
            outcome.state.totalCount = outcome.listings.size();
            done(std::move(outcome));
            return;
        }

        const QString endpoint = resolvedEndpoint(config);
        const QString token = resolvedToken(config);
        const bool isDefaultPlayFab = endpoint.contains(QStringLiteral("playfabapi.com"), Qt::CaseInsensitive);
        if (token.isEmpty() && isDefaultPlayFab) {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());
            outcome.state.status = ProviderStatus::AuthRequired;
            outcome.state.message = trP("Minecraft PlayFab Catalog V2 requires an authorized X-EntityToken (or custom catalog relay endpoint); showing cached catalog entries when available.");
            if (cached.hit) {
                outcome.listings = cached.listings;
                outcome.state.fromCache = true;
                outcome.state.staleCache = cached.expired;
                outcome.state.lastRefresh = cached.fetchedAt;
                outcome.state.totalCount = outcome.listings.size();
            }
            done(std::move(outcome));
            return;
        }

        const int pageSize = qBound(10, query.pageSize, 50);
        const int pageIdx = qMax(0, query.page);
        QJsonObject payload{
            {"Count", pageSize},
            {"Skip", pageIdx * pageSize},
            {"Filter", QStringLiteral("contentType eq 'MarketplaceDurableCatalog_V1.2'")},
            {"OrderBy", query.sort == SortOrder::Updated ? QStringLiteral("lastModifiedDate desc") : QStringLiteral("rating/totalcount desc")},
            {"Language", QStringLiteral("en-US")}
        };
        if (!query.searchText.trimmed().isEmpty())
            payload.insert(QStringLiteral("Search"), query.searchText.trimmed());

        HttpRequest req;
        req.method = QByteArrayLiteral("POST");
        req.url = QUrl(endpoint + QStringLiteral("/Catalog/SearchItems"));
        req.headers = {{QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")},
                       {QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json")}};
        if (!token.isEmpty())
            req.headers.append({QByteArrayLiteral("X-EntityToken"), token.toUtf8()});
        req.body = QJsonDocument(payload).toJson(QJsonDocument::Compact);

        transport(req, owner, [this, &cache, cached, query, pageIdx, pageSize, done = std::move(done)](const HttpResponse &resp) mutable {
            ProviderFetchOutcome outcome;
            outcome.state.id = id();
            outcome.state.key = providerKey(id());
            outcome.state.displayName = providerDisplayName(id());

            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString parseErr;
                auto parsed = parsePlayFabCatalogJson(resp.body, parseErr);
                if (parseErr.isEmpty()) {
                    const auto docObj = QJsonDocument::fromJson(resp.body).object().value("data").toObject();
                    const int upstreamTotal = docObj.contains("Count") ? docObj.value("Count").toInt(-1) : -1;
                    if (query.searchText.trimmed().isEmpty() && pageIdx == 0 && !query.appendPage)
                        cache.save(id(), parsed, resp.etag, resp.lastModified);
                    outcome.listings = std::move(parsed);
                    outcome.state.status = ProviderStatus::Ready;
                    outcome.state.lastRefresh = QDateTime::currentDateTimeUtc();
                    outcome.state.totalCount = outcome.listings.size();
                    outcome.state.upstreamTotalCount = upstreamTotal;
                    outcome.state.currentPage = pageIdx;
                    outcome.state.hasMorePages = upstreamTotal >= 0
                        ? ((pageIdx + 1) * pageSize < upstreamTotal && !outcome.listings.isEmpty())
                        : (outcome.listings.size() >= pageSize);
                    done(std::move(outcome));
                    return;
                }
                outcome.state.status = ProviderStatus::InvalidResponse;
                outcome.state.message = parseErr;
            } else {
                outcome.state.status = classifyHttpError(resp);
                outcome.state.message = (outcome.state.status == ProviderStatus::AuthRequired || outcome.state.status == ProviderStatus::InvalidAuth)
                    ? trP("PlayFab rejected or expired X-EntityToken.")
                    : redactCredentials(resp.error);
            }

            if (cached.hit && !query.appendPage) {
                outcome.listings = cached.listings;
                outcome.state.fromCache = true;
                outcome.state.staleCache = cached.expired;
                outcome.state.lastRefresh = cached.fetchedAt;
                outcome.state.totalCount = outcome.listings.size();
            }
            done(std::move(outcome));
        });
    }

    void fetchListingDetails(
        const MarketplaceListing &listing,
        const ProviderConfig &config,
        const AsyncHttpTransport &transport,
        QObject *owner,
        std::function<void(MarketplaceListing, QString error)> done) override
    {
        const QString endpoint = resolvedEndpoint(config);
        const QString token = resolvedToken(config);
        if (token.isEmpty() && endpoint.contains(QStringLiteral("playfabapi.com"), Qt::CaseInsensitive)) {
            done(listing, {});
            return;
        }
        HttpRequest req;
        req.method = QByteArrayLiteral("POST");
        req.url = QUrl(endpoint + QStringLiteral("/Catalog/GetItems"));
        req.headers = {{QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")},
                       {QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json")}};
        if (!token.isEmpty())
            req.headers.append({QByteArrayLiteral("X-EntityToken"), token.toUtf8()});
        req.body = QJsonDocument(QJsonObject{{"Ids", QJsonArray{listing.id}}}).toJson(QJsonDocument::Compact);

        transport(req, owner, [listing, done = std::move(done)](const HttpResponse &resp) mutable {
            if (resp.statusCode < 200 || resp.statusCode >= 300 || resp.body.isEmpty()) {
                done(listing, resp.error.isEmpty() ? trP("Could not fetch PlayFab item details.") : redactCredentials(resp.error));
                return;
            }
            QString err;
            const auto items = parsePlayFabCatalogJson(resp.body, err);
            if (!err.isEmpty() || items.isEmpty()) {
                done(listing, err);
                return;
            }
            done(items.first(), {});
        });
    }
};
} // namespace

MarketplaceService::MarketplaceService(const QString &cacheDirectory, QObject *parent)
    : QObject(parent)
    , metadataCache_(cacheDirectory)
    , thumbnailCache_(QDir(cacheDirectory).filePath("thumbnails"), this)
    , network_(new QNetworkAccessManager(this))
{
    providers_ = {
        std::make_shared<LeviMcProviderImpl>(false),
        std::make_shared<GitHubReleasesProviderImpl>(),
        std::make_shared<CurseForgeProviderImpl>(),
        std::make_shared<LeviMcProviderImpl>(true),
        std::make_shared<McpedlProviderImpl>(),
        std::make_shared<PlayFabMarketplaceProviderImpl>()
    };
    const auto cfg = loadConfig();
    for (const auto &p : providers_) {
        const auto caps = p->capabilities();
        ProviderStateInfo info;
        info.id = caps.id;
        info.key = caps.key;
        info.displayName = caps.displayName;
        info.status = isProviderEnabled(caps.id) ? ProviderStatus::Ready : ProviderStatus::Disabled;
        states_.insert(caps.id, info);
    }
    Q_UNUSED(cfg);
}

MarketplaceService::~MarketplaceService()
{
    cancelAll();
}

void MarketplaceService::setTransportForTesting(AsyncHttpTransport transport)
{
    customTransport_ = std::move(transport);
}

QStringList MarketplaceService::defaultGitHubRepositories() const
{
    return {
        QStringLiteral("BuilderH7X/endstone-optimizer")
    };
}

QString MarketplaceService::normalizeGitHubSlug(const QString &input)
{
    QString s = input.trimmed();
    if (s.startsWith(QStringLiteral("https://github.com/"), Qt::CaseInsensitive))
        s = s.mid(19);
    else if (s.startsWith(QStringLiteral("http://github.com/"), Qt::CaseInsensitive))
        s = s.mid(18);
    s = s.section('?', 0, 0).section('#', 0, 0);
    const auto parts = s.split('/', Qt::SkipEmptyParts);
    if (parts.size() < 2) return {};
    const QString slug = parts.at(0) + '/' + parts.at(1);
    static const QRegularExpression valid(QStringLiteral(R"(^[A-Za-z0-9_.-]{1,100}/[A-Za-z0-9_.-]{1,100}$)"));
    return valid.match(slug).hasMatch() ? slug : QString{};
}

ProviderConfig MarketplaceService::loadConfig() const
{
    QSettings s;
    ProviderConfig cfg;
    cfg.offlineMode = s.value("marketplace/offlineMode", false).toBool();
    cfg.curseForgeApiKey = s.value("marketplace/auth/curseforgeKey").toString();
    cfg.githubToken = s.value("marketplace/auth/githubToken").toString();
    cfg.playFabEndpoint = s.value("marketplace/auth/playfabEndpoint", QStringLiteral("https://20ca2.playfabapi.com")).toString();
    cfg.playFabEntityToken = s.value("marketplace/auth/playfabEntityToken").toString();
    cfg.githubRepositories = s.value("marketplace/githubRepos").toStringList();
    if (cfg.githubRepositories.isEmpty())
        cfg.githubRepositories = defaultGitHubRepositories();
    return cfg;
}

void MarketplaceService::saveConfig(const ProviderConfig &config)
{
    QSettings s;
    s.setValue("marketplace/offlineMode", config.offlineMode);
    s.setValue("marketplace/auth/curseforgeKey", config.curseForgeApiKey.trimmed());
    s.setValue("marketplace/auth/githubToken", config.githubToken.trimmed());
    s.setValue("marketplace/auth/playfabEndpoint", config.playFabEndpoint.trimmed());
    s.setValue("marketplace/auth/playfabEntityToken", config.playFabEntityToken.trimmed());
    s.setValue("marketplace/githubRepos", config.githubRepositories);
}

bool MarketplaceService::isProviderEnabled(ProviderId id) const
{
    // Bedrinth duplicates LeviMC by default and remains opt-in; CurseForge & MCPEDL/Marketplace show guided setup/portals cleanly.
    const bool defEnabled = (id != ProviderId::Bedrinth);
    return QSettings().value(QStringLiteral("marketplace/providers/%1/enabled").arg(providerKey(id)), defEnabled).toBool();
}

void MarketplaceService::setProviderEnabled(ProviderId id, bool enabled)
{
    QSettings().setValue(QStringLiteral("marketplace/providers/%1/enabled").arg(providerKey(id)), enabled);
    if (!enabled) {
        listingsByProvider_.remove(id);
        auto st = states_.value(id);
        st.status = ProviderStatus::Disabled;
        st.message = trP("Provider disabled.");
        st.totalCount = 0;
        states_.insert(id, st);
    }
}

QList<ProviderCapabilities> MarketplaceService::allCapabilities() const
{
    QList<ProviderCapabilities> out;
    for (const auto &p : providers_)
        out.append(p->capabilities());
    return out;
}

void MarketplaceService::addGitHubRepository(const QString &repoInput)
{
    const QString slug = normalizeGitHubSlug(repoInput);
    if (slug.isEmpty()) return;
    auto cfg = loadConfig();
    if (!cfg.githubRepositories.contains(slug, Qt::CaseInsensitive)) {
        cfg.githubRepositories.append(slug);
        saveConfig(cfg);
    }
}

void MarketplaceService::removeGitHubRepository(const QString &repoSlug)
{
    auto cfg = loadConfig();
    cfg.githubRepositories.removeAll(repoSlug);
    if (cfg.githubRepositories.isEmpty())
        cfg.githubRepositories = defaultGitHubRepositories();
    saveConfig(cfg);
}

void MarketplaceService::defaultHttpGet(const HttpRequest &req, QObject *owner, HttpCallback done)
{
    if (!isSafeProviderUrl(req.url)) {
        HttpResponse bad;
        bad.error = trP("Blocked unsafe non-HTTPS or local network provider URL.");
        done(bad);
        return;
    }

    QNetworkRequest netReq(req.url);
    netReq.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("EndstoneManager/1.3"));
    netReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    netReq.setTransferTimeout(req.timeoutMs);
    for (const auto &hdr : req.headers)
        netReq.setRawHeader(hdr.first, hdr.second);

    auto *reply = req.method == QByteArrayLiteral("POST")
        ? network_->post(netReq, req.body)
        : network_->get(netReq);
    const QPointer<QObject> guard(owner);
    connect(reply, &QNetworkReply::finished, this, [reply, guard, done = std::move(done)]() mutable {
        HttpResponse resp;
        resp.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        resp.etag = QString::fromUtf8(reply->rawHeader("ETag"));
        resp.lastModified = QString::fromUtf8(reply->rawHeader("Last-Modified"));
        resp.retryAfter = QString::fromUtf8(reply->rawHeader("Retry-After"));
        resp.rateLimitRemaining = QString::fromUtf8(reply->rawHeader("X-RateLimit-Remaining"));
        resp.finalUrl = reply->url();
        resp.networkTimeout = reply->error() == QNetworkReply::TimeoutError || reply->error() == QNetworkReply::OperationCanceledError;

        if (!resp.finalUrl.isEmpty() && !isSafeProviderUrl(resp.finalUrl)) {
            resp.error = trP("Redirected to an unsafe non-HTTPS destination.");
            resp.statusCode = 0;
        } else if (reply->error() != QNetworkReply::NoError && resp.statusCode != 304) {
            resp.error = redactCredentials(reply->errorString());
        } else {
            const QByteArray body = reply->read(maxApiBytes + 1);
            if (body.size() > maxApiBytes) {
                resp.error = trP("Provider response exceeded size limit.");
                resp.statusCode = 0;
            } else {
                resp.body = body;
            }
        }
        reply->deleteLater();
        if (guard) done(resp);
    });
}

void MarketplaceService::search(
    const MarketplaceQuery &query,
    const ServerDefinition *,
    const QStringList &,
    const QHash<QString, QString> &,
    const QHash<QString, QString> &,
    const QHash<QString, QString> &)
{
    cancelAll();
    const quint64 gen = ++generation_;
    auto cfg = loadConfig();
    if (query.offlineMode)
        cfg.offlineMode = true;

    AsyncHttpTransport transport = customTransport_
        ? customTransport_
        : [this](const HttpRequest &req, QObject *owner, HttpCallback done) { defaultHttpGet(req, owner, std::move(done)); };

    QList<std::shared_ptr<MarketplaceProvider>> activeProviders;
    for (const auto &p : providers_) {
        const auto pid = p->id();
        if (!isProviderEnabled(pid)) {
            listingsByProvider_.remove(pid);
            ProviderStateInfo disabledState;
            disabledState.id = pid;
            disabledState.key = providerKey(pid);
            disabledState.displayName = providerDisplayName(pid);
            disabledState.status = ProviderStatus::Disabled;
            disabledState.message = trP("Disabled in Marketplace settings.");
            states_.insert(pid, disabledState);
            continue;
        }
        if (!query.providerKey.isEmpty() && query.providerKey != providerKey(pid))
            continue;
        activeProviders.append(p);
    }

    pendingProviders_ = activeProviders.size();
    if (pendingProviders_ == 0) {
        emit searchFinished(gen);
        return;
    }

    const bool appendMode = query.appendPage && !query.providerKey.isEmpty();
    for (const auto &p : activeProviders) {
        p->fetchListings(query, cfg, metadataCache_, transport, this,
            [this, gen, pid = p->id(), appendMode](ProviderFetchOutcome outcome) {
                if (gen != generation_)
                    return; // Stale request dropped cleanly
                if (appendMode) {
                    auto merged = listingsByProvider_.value(pid);
                    QSet<QString> seen;
                    seen.reserve(merged.size() + outcome.listings.size());
                    for (const auto &existing : std::as_const(merged))
                        seen.insert(existing.id.toCaseFolded());
                    int addedCount = 0;
                    for (auto &incoming : outcome.listings) {
                        const QString key = incoming.id.toCaseFolded();
                        if (seen.contains(key))
                            continue;
                        seen.insert(key);
                        merged.append(std::move(incoming));
                        ++addedCount;
                    }
                    if (outcome.state.status != ProviderStatus::Ready && !merged.isEmpty()) {
                        // Preserve already loaded pages when loading more fails transiently
                        outcome.state.hasMorePages = false;
                    } else if (addedCount == 0 && outcome.state.status == ProviderStatus::Ready) {
                        outcome.state.hasMorePages = false;
                    }
                    outcome.state.totalCount = merged.size();
                    states_.insert(pid, outcome.state);
                    listingsByProvider_.insert(pid, std::move(merged));
                } else {
                    states_.insert(pid, outcome.state);
                    listingsByProvider_.insert(pid, std::move(outcome.listings));
                }
                if (--pendingProviders_ <= 0) {
                    pendingProviders_ = 0;
                    emit searchFinished(gen);
                }
            });
    }
}

void MarketplaceService::loadDetails(const MarketplaceListing &listing)
{
    const auto cfg = loadConfig();
    AsyncHttpTransport transport = customTransport_
        ? customTransport_
        : [this](const HttpRequest &req, QObject *owner, HttpCallback done) { defaultHttpGet(req, owner, std::move(done)); };

    for (const auto &p : providers_) {
        if (p->id() == listing.provider) {
            const quint64 gen = generation_;
            p->fetchListingDetails(listing, cfg, transport, this,
                [this, gen](const MarketplaceListing &detailed, const QString &error) {
                    if (gen != generation_) return;
                    emit detailsLoaded(detailed, redactCredentials(error));
                });
            return;
        }
    }
    emit detailsLoaded(listing, {});
}

QList<MarketplaceListing> MarketplaceService::filterAndSort(
    const MarketplaceQuery &query,
    const ServerDefinition *server,
    const QStringList &installedPackages,
    const QHash<QString, QString> &pluginVersions,
    const QHash<QString, QString> &packVersions,
    const QHash<QString, QString> &lipVersions,
    const QList<ProvenanceReceipt> &receipts) const
{
    QList<MarketplaceListing> filtered;
    const QString qText = query.searchText.trimmed().toLower();
    const QString bFilter = query.bedrockVersionFilter.trimmed();
    const QString lFilter = query.loaderFilter.trimmed().toLower();
    const QString pFilter = query.platformFilter.trimmed().toLower();

    for (const auto &p : providers_) {
        const auto pid = p->id();
        if (!isProviderEnabled(pid))
            continue;
        if (!query.providerKey.isEmpty() && query.providerKey != providerKey(pid))
            continue;

        const auto list = listingsByProvider_.value(pid);
        for (const auto &item : list) {
            if (!qText.isEmpty()) {
                const bool matchText = item.title.toLower().contains(qText)
                    || item.summary.toLower().contains(qText)
                    || item.author.toLower().contains(qText)
                    || item.id.toLower().contains(qText)
                    || item.tags.join(' ').toLower().contains(qText);
                if (!matchText) continue;
            }
            if (query.kindFilter != ContentKind::Unknown && item.kind != query.kindFilter)
                continue;
            if (query.category != ContentCategory::All && !item.categories.contains(query.category))
                continue;
            if (!bFilter.isEmpty() && !item.supportedBedrockVersions.isEmpty()) {
                const bool hasBv = std::any_of(item.supportedBedrockVersions.cbegin(), item.supportedBedrockVersions.cend(),
                    [&bFilter](const QString &v) { return v.contains(bFilter, Qt::CaseInsensitive); });
                if (!hasBv) continue;
            }
            if (!lFilter.isEmpty() && !item.loaderRequirement.isEmpty()
                && item.loaderRequirement.toLower() != lFilter)
                continue;
            if (!pFilter.isEmpty() && !item.platforms.isEmpty()
                && !item.platforms.contains(QStringLiteral("any"))
                && !item.platforms.contains(pFilter, Qt::CaseInsensitive))
                continue;

            if (query.compatibleOnly) {
                const int bestIdx = selectBestCompatibleRelease(item, server, installedPackages);
                const MarketplaceRelease *bestRel = bestIdx >= 0 ? &item.releases.at(bestIdx) : nullptr;
                const auto compat = evaluateCompatibility(item, bestRel, server, installedPackages);
                if (compat.status == CompatibilityStatus::Incompatible)
                    continue;
            }
            if (query.installedOnly) {
                const auto inst = matchInstalledContent(item, server, receipts, pluginVersions, packVersions, lipVersions);
                if (!inst.installed)
                    continue;
            }
            filtered.append(item);
        }
    }

    std::stable_sort(filtered.begin(), filtered.end(), [&query](const MarketplaceListing &a, const MarketplaceListing &b) {
        switch (query.sort) {
        case SortOrder::Name:
            return QString::localeAwareCompare(a.title.toCaseFolded(), b.title.toCaseFolded()) < 0;
        case SortOrder::Updated:
            if (a.updatedAt != b.updatedAt) return a.updatedAt > b.updatedAt;
            return QString::localeAwareCompare(a.title, b.title) < 0;
        case SortOrder::Downloads:
        case SortOrder::PopularWeek:
        case SortOrder::PopularMonth:
            // Only compare downloads within providers that actually supply valid counts; never compare unknown (-1) above real data
            if (a.provider == b.provider && a.downloadCount != b.downloadCount)
                return a.downloadCount > b.downloadCount;
            if ((a.downloadCount >= 0) != (b.downloadCount >= 0))
                return a.downloadCount >= 0;
            return QString::localeAwareCompare(a.title, b.title) < 0;
        case SortOrder::Relevance:
        default:
            if (a.isFeatured != b.isFeatured) return a.isFeatured;
            return QString::localeAwareCompare(a.title.toCaseFolded(), b.title.toCaseFolded()) < 0;
        }
    });

    return filtered;
}

int MarketplaceService::catalogByProviderSize() const
{
    int total = 0;
    for (const auto &list : listingsByProvider_)
        total += list.size();
    return total;
}

void MarketplaceService::setListingsForTesting(ProviderId id, const QList<MarketplaceListing> &listings,
                                               const ProviderStateInfo &state)
{
    listingsByProvider_.insert(id, listings);
    states_.insert(id, state);
}

void MarketplaceService::clearProviderCache(ProviderId id)
{
    metadataCache_.clearProvider(id);
}

void MarketplaceService::clearAllCaches()
{
    metadataCache_.clearAll();
    thumbnailCache_.clearAll();
}

void MarketplaceService::testCurseForgeKey(
    const QString &apiKey, QObject *owner, std::function<void(bool ok, const QString &message)> done)
{
    const QString trimmed = apiKey.trimmed();
    if (trimmed.isEmpty()) {
        if (done) done(false, trP("Enter your personal CurseForge x-api-key first."));
        return;
    }
    AsyncHttpTransport transport = customTransport_
        ? customTransport_
        : [this](const HttpRequest &req, QObject *o, HttpCallback cb) { defaultHttpGet(req, o, std::move(cb)); };

    HttpRequest req;
    req.url = QUrl(QStringLiteral("https://api.curseforge.com/v1/categories?gameId=78022"));
    req.headers = {
        {QByteArrayLiteral("x-api-key"), trimmed.toUtf8()},
        {QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json")}
    };
    req.timeoutMs = 10000;

    transport(req, owner ? owner : this, [done = std::move(done)](const HttpResponse &resp) mutable {
        if (!done) return;
        if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
            done(true, trP("Connected to CurseForge v1 Bedrock API."));
        } else if (resp.statusCode == 401 || resp.statusCode == 403) {
            done(false, trP("Authentication rejected (HTTP %1). Verify your CurseForge x-api-key.").arg(resp.statusCode));
        } else if (resp.statusCode == 429) {
            done(false, trP("Rate-limited by CurseForge API (HTTP 429). Retry shortly."));
        } else {
            const QString err = resp.error.isEmpty()
                ? trP("HTTP %1").arg(resp.statusCode)
                : redactCredentials(resp.error);
            done(false, trP("CurseForge connection failed: %1").arg(err));
        }
    });
}

void MarketplaceService::testPlayFabToken(
    const QString &endpoint, const QString &entityToken, QObject *owner,
    std::function<void(bool ok, const QString &message)> done)
{
    const QString cleanEp = endpoint.trimmed().isEmpty()
        ? QStringLiteral("https://20ca2.playfabapi.com")
        : endpoint.trimmed().endsWith('/') ? endpoint.trimmed().chopped(1) : endpoint.trimmed();
    const QString trimmed = entityToken.trimmed();
    if (trimmed.isEmpty() && cleanEp.contains(QStringLiteral("playfabapi.com"), Qt::CaseInsensitive)) {
        if (done) done(false, trP("Enter an authorized PlayFab X-EntityToken or configure a public catalog relay URL."));
        return;
    }

    AsyncHttpTransport transport = customTransport_
        ? customTransport_
        : [this](const HttpRequest &req, QObject *o, HttpCallback cb) { defaultHttpGet(req, o, std::move(cb)); };

    HttpRequest req;
    req.method = QByteArrayLiteral("POST");
    req.url = QUrl(cleanEp + QStringLiteral("/Catalog/SearchItems"));
    req.headers = {
        {QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")},
        {QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json")}
    };
    if (!trimmed.isEmpty())
        req.headers.append({QByteArrayLiteral("X-EntityToken"), trimmed.toUtf8()});
    req.body = QByteArrayLiteral(R"({"Count":1,"Filter":"contentType eq 'MarketplaceDurableCatalog_V1.2'"})");
    req.timeoutMs = 10000;

    transport(req, owner ? owner : this, [done = std::move(done)](const HttpResponse &resp) mutable {
        if (!done) return;
        if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
            done(true, trP("Connected to PlayFab Catalog V2."));
        } else if (resp.statusCode == 401 || resp.statusCode == 403) {
            done(false, trP("PlayFab rejected authorization (HTTP %1). Verify X-EntityToken.").arg(resp.statusCode));
        } else {
            const QString err = resp.error.isEmpty()
                ? trP("HTTP %1").arg(resp.statusCode)
                : redactCredentials(resp.error);
            done(false, trP("PlayFab catalog test failed: %1").arg(err));
        }
    });
}

void MarketplaceService::cancelAll()
{
    ++generation_;
    pendingProviders_ = 0;
    thumbnailCache_.cancelAll();
}

} // namespace marketplace
