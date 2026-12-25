#include "content/providers/CurseForgeProvider.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSettings>
#include <QUrlQuery>

namespace content::provider {
namespace {

constexpr const char *kCurseForgeApiBase = "https://api.curseforge.com/v1";

QString categorySlugForClassId(int classId)
{
    if (classId == CurseForgeProvider::kClassTexturePacks) return QStringLiteral("texture-packs");
    if (classId == CurseForgeProvider::kClassWorlds) return QStringLiteral("maps");
    if (classId == CurseForgeProvider::kClassScripts) return QStringLiteral("scripts");
    return QStringLiteral("addons");
}

QString categoryLabelForSlug(const QString &slug)
{
    if (slug == QLatin1String("texture-packs")) return QStringLiteral("Texture Pack");
    if (slug == QLatin1String("maps")) return QStringLiteral("World");
    if (slug == QLatin1String("scripts")) return QStringLiteral("Script");
    return QStringLiteral("Add-On");
}

QString contentKindForSlug(const QString &slug)
{
    if (slug == QLatin1String("texture-packs")) return QStringLiteral("resource_pack");
    if (slug == QLatin1String("maps")) return QStringLiteral("world");
    return QStringLiteral("addon");
}

QString releaseTypeLabel(int rt)
{
    switch (rt) {
    case 2: return QStringLiteral("Beta");
    case 3: return QStringLiteral("Alpha");
    default: return QStringLiteral("Release");
    }
}

bool isExcludedFileName(const QString &fileName)
{
    return fileName.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive);
}

bool isPreferredBedrockExt(const QString &fileName)
{
    const QString low = fileName.toLower();
    return low.endsWith(QLatin1String(".mcaddon"))
        || low.endsWith(QLatin1String(".mcpack"))
        || low.endsWith(QLatin1String(".mcworld"))
        || low.endsWith(QLatin1String(".mctemplate"));
}

PortalFile parseFileObject(const QJsonObject &obj, const QUrl &fallbackPageUrl)
{
    PortalFile f;
    f.id = QString::number(obj.value(QStringLiteral("id")).toInteger());
    const QString rawFile = obj.value(QStringLiteral("fileName")).toString().trimmed();
    f.fileName = safeFileName(rawFile, QStringLiteral("curseforge-pack.mcaddon"));
    f.name = stripHtmlAndDecode(obj.value(QStringLiteral("displayName")).toString());
    if (f.name.isEmpty())
        f.name = f.fileName;
    f.sizeBytes = obj.value(QStringLiteral("fileLength")).toVariant().toLongLong();
    f.sizeFormatted = formatFileSize(f.sizeBytes);
    f.updatedDate = formatIsoDate(obj.value(QStringLiteral("fileDate")).toString());
    f.releaseType = releaseTypeLabel(obj.value(QStringLiteral("releaseType")).toInt(1));
    f.fileType = inferPackFileType(f.fileName, f.name);
    for (const auto &gv : obj.value(QStringLiteral("gameVersions")).toArray()) {
        const QString v = gv.toString().trimmed();
        if (!v.isEmpty() && !f.gameVersions.contains(v))
            f.gameVersions.append(v);
    }
    const QString dlRaw = obj.value(QStringLiteral("downloadUrl")).toString().trimmed();
    const QUrl dlUrl(dlRaw);
    if (!dlRaw.isEmpty() && isSafeHttpsUrl(dlUrl)) {
        f.downloadUrl = dlUrl;
        f.externalOnly = false;
    } else {
        f.externalOnly = true;
        f.externalPageUrl = fallbackPageUrl;
    }
    for (const auto &hVal : obj.value(QStringLiteral("hashes")).toArray()) {
        if (!hVal.isObject())
            continue;
        const QJsonObject hObj = hVal.toObject();
        // CurseForge algo 1 = SHA-1; only accept SHA-256 (64 hex chars) when present
        const QByteArray hex = hObj.value(QStringLiteral("value")).toString().trimmed().toLatin1().toLower();
        if (hex.size() == 64)
            f.expectedSha256Hex = hex;
    }
    return f;
}

} // namespace

CurseForgeProvider::CurseForgeProvider(net::AsyncHttpTransport transport)
    : transport_(transport ? std::move(transport) : defaultHttpTransport())
    , generation_(std::make_shared<std::atomic_uint64_t>(0))
{}

ProviderMetadata CurseForgeProvider::metadata() const
{
    ProviderMetadata m;
    m.id = QStringLiteral("curseforge");
    m.displayName = QStringLiteral("CurseForge Bedrock");
    m.description = QStringLiteral("Browse and install Minecraft Bedrock add-ons, textures, worlds, and scripts via CurseForge API v1 (built-in gateway enabled by default; optional personal API key override).");
    m.version = QStringLiteral("1.7.1");
    m.licenseNotice = QStringLiteral("Apache-2.0 (original client; built-in Bedrock gateway or optional BYO key)");
    m.capabilities = ProviderCapability::Search
                   | ProviderCapability::Categories
                   | ProviderCapability::Versions
                   | ProviderCapability::DirectDownload;
    if (!isReady())
        m.capabilities = m.capabilities | ProviderCapability::RequiresAuth;
    return m;
}

QString CurseForgeProvider::configuredApiKey()
{
    const QString saved = QSettings().value(QLatin1String(kSettingsApiKey)).toString().trimmed();
    if (!saved.isEmpty())
        return saved;
    return qEnvironmentVariable(kEnvApiKey).trimmed();
}

bool CurseForgeProvider::hasApiKey()
{
    return !configuredApiKey().isEmpty();
}

QString CurseForgeProvider::configuredGatewayUrl()
{
    QString raw = qEnvironmentVariable(kEnvGatewayUrl).trimmed();
    if (raw.isEmpty())
        raw = QSettings().value(QLatin1String(kSettingsGatewayUrl)).toString().trimmed();
    if (raw.compare(QLatin1String("off"), Qt::CaseInsensitive) == 0
        || raw.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0
        || raw.compare(QLatin1String("disabled"), Qt::CaseInsensitive) == 0) {
        return {};
    }
    if (raw.isEmpty())
        return QString::fromLatin1(kDefaultGatewayBase);
    while (raw.endsWith(QLatin1Char('/')))
        raw.chop(1);
    const QUrl u(raw);
    if (!isSafeHttpsUrl(u))
        return {};
    return raw;
}

bool CurseForgeProvider::usingBuiltInGateway()
{
    return !hasApiKey() && !configuredGatewayUrl().isEmpty();
}

bool CurseForgeProvider::isReady()
{
    return hasApiKey() || !configuredGatewayUrl().isEmpty();
}

void CurseForgeProvider::saveApiKey(const QString &apiKey)
{
    const QString trimmed = apiKey.trimmed();
    QSettings s;
    if (trimmed.isEmpty())
        s.remove(QLatin1String(kSettingsApiKey));
    else
        s.setValue(QLatin1String(kSettingsApiKey), trimmed);
}

void CurseForgeProvider::clearApiKey()
{
    QSettings().remove(QLatin1String(kSettingsApiKey));
    ProviderMetadataCache::clear(QStringLiteral("curseforge"));
}

int CurseForgeProvider::classIdForCategory(const QString &categorySlug)
{
    const QString cat = categorySlug.trimmed().toLower();
    if (cat == QLatin1String("addons") || cat == QLatin1String("addon")) return kClassAddons;
    if (cat == QLatin1String("texture-packs") || cat == QLatin1String("texture")) return kClassTexturePacks;
    if (cat == QLatin1String("maps") || cat == QLatin1String("world")) return kClassWorlds;
    if (cat == QLatin1String("scripts") || cat == QLatin1String("script")) return kClassScripts;
    return 0;
}

int CurseForgeProvider::sortFieldForKey(const QString &sortKey)
{
    const QString s = sortKey.trimmed().toLower();
    if (s == QLatin1String("popular") || s == QLatin1String("2")) return 2;   // Popularity
    if (s == QLatin1String("downloads") || s == QLatin1String("6")) return 6; // TotalDownloads (v1 API = 6)
    return 3; // LastUpdated / Newest Uploads
}

void CurseForgeProvider::testConnection(const QString &candidateApiKey, QObject *owner,
                                        std::function<void(bool, const QString &)> callback)
{
    if (!callback)
        return;
    const QString key = candidateApiKey.trimmed();
    const QString gatewayBase = configuredGatewayUrl();
    if (key.isEmpty() && gatewayBase.isEmpty()) {
        callback(false, QObject::tr("Enter a CurseForge API key first."));
        return;
    }
    const bool useDirectKey = !key.isEmpty();
    const QString base = useDirectKey ? QString::fromLatin1(kCurseForgeApiBase) : gatewayBase;
    QUrl url(base + QStringLiteral("/categories"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("gameId"), QString::number(kBedrockGameId));
    url.setQuery(uq);

    net::HttpRequest req;
    req.url = url;
    req.timeoutMs = 15000;
    if (useDirectKey)
        req.headers.append({"x-api-key", key.toUtf8()});
    QPointer<QObject> ownerPtr(owner ? owner : &fallbackOwner_);
    transport_(req, ownerPtr.data(), [ownerPtr, useDirectKey, callback](const net::HttpResponse &resp) {
        if (ownerPtr.isNull())
            return;
        const ProviderError err = classifyHttpError(resp, QStringLiteral("CurseForge"));
        if (err.isError()) {
            callback(false, err.message);
            return;
        }
        callback(true, useDirectKey
            ? QObject::tr("Connected directly to CurseForge Bedrock API v1.")
            : QObject::tr("Connected to the built-in CurseForge Bedrock gateway."));
    });
}

PortalResult CurseForgeProvider::parseSearchResponse(const QByteArray &jsonBytes,
                                                     const PortalQuery &query,
                                                     bool *ok)
{
    if (ok)
        *ok = false;
    PortalResult res;
    res.page = qMax(1, query.page);
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        res.error.code = ProviderErrorCode::InvalidResponse;
        res.error.message = QObject::tr("CurseForge returned invalid JSON data.");
        return res;
    }
    const QJsonObject root = doc.object();
    const QJsonValue dataVal = root.value(QStringLiteral("data"));
    if (!dataVal.isArray()) {
        res.error.code = ProviderErrorCode::InvalidResponse;
        res.error.message = QObject::tr("CurseForge response was missing the results array.");
        return res;
    }

    const QJsonArray dataArr = dataVal.toArray();
    for (const auto &entry : dataArr) {
        if (!entry.isObject())
            continue;
        const QJsonObject obj = entry.toObject();
        const int classId = obj.value(QStringLiteral("classId")).toInt(kClassAddons);
        if (classId == kClassSkinsExcluded)
            continue;

        PortalItem item;
        item.providerId = QStringLiteral("curseforge");
        item.itemId = QString::number(obj.value(QStringLiteral("id")).toInteger());
        item.slug = obj.value(QStringLiteral("slug")).toString(item.itemId).trimmed();
        item.title = stripHtmlAndDecode(obj.value(QStringLiteral("name")).toString());
        if (item.title.isEmpty())
            continue;
        item.summary = stripHtmlAndDecode(obj.value(QStringLiteral("summary")).toString());

        const QJsonArray authors = obj.value(QStringLiteral("authors")).toArray();
        if (!authors.isEmpty() && authors.first().isObject())
            item.author = stripHtmlAndDecode(authors.first().toObject().value(QStringLiteral("name")).toString());
        if (item.author.isEmpty())
            item.author = QStringLiteral("CurseForge Creator");

        item.downloadCount = obj.value(QStringLiteral("downloadCount")).toVariant().toLongLong();
        item.downloadsFormatted = formatCompactCount(item.downloadCount);
        item.updatedDate = formatIsoDate(obj.value(QStringLiteral("dateModified")).toString(
            obj.value(QStringLiteral("dateReleased")).toString()));

        item.categorySlug = categorySlugForClassId(classId);
        item.categoryLabel = categoryLabelForSlug(item.categorySlug);
        item.contentKind = contentKindForSlug(item.categorySlug);

        const QJsonObject links = obj.value(QStringLiteral("links")).toObject();
        const QUrl webUrl(links.value(QStringLiteral("websiteUrl")).toString().trimmed());
        if (isSafeHttpsUrl(webUrl))
            item.pageUrl = webUrl;

        const QJsonObject logo = obj.value(QStringLiteral("logo")).toObject();
        const QUrl thumbUrl(logo.value(QStringLiteral("thumbnailUrl")).toString(
            logo.value(QStringLiteral("url")).toString()).trimmed());
        if (isSafeHttpsUrl(thumbUrl))
            item.thumbnailUrl = thumbUrl;

        for (const auto &catVal : obj.value(QStringLiteral("categories")).toArray()) {
            if (!catVal.isObject())
                continue;
            const QString tag = stripHtmlAndDecode(catVal.toObject().value(QStringLiteral("name")).toString());
            if (!tag.isEmpty() && !item.tags.contains(tag) && item.tags.size() < 4)
                item.tags.append(tag);
        }

        const QJsonArray latestFiles = obj.value(QStringLiteral("latestFiles")).toArray();
        PortalFile bestFile;
        bool hasBest = false;
        bool anyNonJar = false;
        for (const auto &fv : latestFiles) {
            if (!fv.isObject())
                continue;
            const QJsonObject fObj = fv.toObject();
            const QString rawName = fObj.value(QStringLiteral("fileName")).toString();
            if (isExcludedFileName(rawName))
                continue;
            anyNonJar = true;
            PortalFile pf = parseFileObject(fObj, item.pageUrl);
            item.files.append(pf);
            for (const auto &gv : pf.gameVersions) {
                if (!item.supportedBedrockVersions.contains(gv) && item.supportedBedrockVersions.size() < 6)
                    item.supportedBedrockVersions.append(gv);
            }
            if (!hasBest || (bestFile.externalOnly && !pf.externalOnly)
                || (!isPreferredBedrockExt(bestFile.fileName) && isPreferredBedrockExt(pf.fileName))) {
                bestFile = pf;
                hasBest = true;
            }
        }
        if (!latestFiles.isEmpty() && !anyNonJar)
            continue; // Skip Java-only `.jar` entries

        if (hasBest) {
            item.primaryFile = bestFile;
            item.sizeFormatted = bestFile.sizeFormatted;
            item.externalOnly = bestFile.externalOnly;
            if (!bestFile.gameVersions.isEmpty())
                item.version = bestFile.gameVersions.first();
            else
                item.version = QStringLiteral("Latest");
        } else {
            item.externalOnly = true;
            item.version = QStringLiteral("Latest");
        }
        res.items.append(std::move(item));
    }

    const QJsonObject pag = root.value(QStringLiteral("pagination")).toObject();
    const int total = pag.value(QStringLiteral("totalCount")).toInt(res.items.size());
    const int index = pag.value(QStringLiteral("index")).toInt((res.page - 1) * qMax(1, query.pageSize));
    const int resultCount = pag.value(QStringLiteral("resultCount")).toInt(dataArr.size());
    res.totalCount = qMax(total, res.items.size());
    res.hasMore = !dataArr.isEmpty() && (index + resultCount < res.totalCount);
    if (ok)
        *ok = true;
    return res;
}

QList<PortalFile> CurseForgeProvider::parseFilesResponse(const QByteArray &jsonBytes,
                                                         const QUrl &fallbackPageUrl,
                                                         bool *ok)
{
    if (ok)
        *ok = false;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return {};
    const QJsonValue dataVal = doc.object().value(QStringLiteral("data"));
    if (!dataVal.isArray())
        return {};
    QList<PortalFile> out;
    for (const auto &fv : dataVal.toArray()) {
        if (!fv.isObject())
            continue;
        const QJsonObject fObj = fv.toObject();
        if (isExcludedFileName(fObj.value(QStringLiteral("fileName")).toString()))
            continue;
        out.append(parseFileObject(fObj, fallbackPageUrl));
    }
    if (ok)
        *ok = true;
    return out;
}

void CurseForgeProvider::search(const ContentQuery &query,
                                std::function<void(const SearchOutcome &)> callback)
{
    if (!callback)
        return;
    PortalQuery pq;
    pq.text = query.text;
    pq.category = query.category.isEmpty() ? QStringLiteral("all") : query.category;
    pq.sort = QStringLiteral("newest");
    pq.page = qMax(1, query.page + 1);
    pq.pageSize = qBound(1, query.pageSize, 50);
    searchPortal(pq, &fallbackOwner_, [callback](const PortalResult &res) {
        SearchOutcome out;
        out.error = res.error;
        out.hasMore = res.hasMore;
        out.totalCount = res.totalCount;
        for (const auto &it : res.items)
            out.items.append(it.toContentDescriptor());
        callback(out);
    });
}

void CurseForgeProvider::resolveDownload(const ContentDescriptor &item,
                                         const QString &version,
                                         std::function<void(const DownloadOutcome &)> callback)
{
    if (!callback)
        return;
    PortalItem pi;
    pi.itemId = item.itemId;
    pi.title = item.title;
    pi.pageUrl = item.pageUrl;
    fetchFiles(pi, &fallbackOwner_, [item, version, callback](const QList<PortalFile> &files, const ProviderError &err) {
        DownloadOutcome out;
        out.error = err;
        if (err.isError()) {
            callback(out);
            return;
        }
        for (const auto &f : files) {
            if (!f.externalOnly && isSafeHttpsUrl(f.downloadUrl)) {
                out.descriptor.providerId = QStringLiteral("curseforge");
                out.descriptor.itemId = item.itemId;
                out.descriptor.version = version.isEmpty() ? item.latestVersion : version;
                out.descriptor.fileName = f.fileName;
                out.descriptor.downloadUrl = f.downloadUrl;
                out.descriptor.expectedBytes = f.sizeBytes;
                out.descriptor.expectedSha256Hex = f.expectedSha256Hex;
                callback(out);
                return;
            }
        }
        out.error.code = ProviderErrorCode::Unsupported;
        out.error.message = QObject::tr("The author restricted direct downloads for %1. Open it on CurseForge in your browser.").arg(item.title);
        callback(out);
    });
}

void CurseForgeProvider::cancel()
{
    generation_->fetch_add(1);
}

void CurseForgeProvider::clearCache()
{
    ProviderMetadataCache::clear(QStringLiteral("curseforge"));
}

void CurseForgeProvider::setTransportForTesting(net::AsyncHttpTransport transport)
{
    transport_ = transport ? std::move(transport) : defaultHttpTransport();
}

void CurseForgeProvider::searchPortal(const PortalQuery &query, QObject *owner,
                                      std::function<void(const PortalResult &)> callback)
{
    if (!callback)
        return;
    const QString apiKey = configuredApiKey();
    const QString gatewayBase = configuredGatewayUrl();
    if (apiKey.isEmpty() && gatewayBase.isEmpty()) {
        PortalResult out;
        out.error.code = ProviderErrorCode::AuthRequired;
        out.error.message = QObject::tr("Add your personal CurseForge API key or re-enable the built-in gateway to browse and install CurseForge Bedrock packs.");
        callback(out);
        return;
    }
    const bool useDirectKey = !apiKey.isEmpty();
    const QString base = useDirectKey ? QString::fromLatin1(kCurseForgeApiBase) : gatewayBase;
    const quint64 gen = generation_->fetch_add(1) + 1;
    const int page = qMax(1, query.page);
    const int pageSize = qBound(1, query.pageSize, 50);
    const int index = (page - 1) * pageSize;

    QUrl url(base + QStringLiteral("/mods/search"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("gameId"), QString::number(kBedrockGameId));
    uq.addQueryItem(QStringLiteral("sortOrder"), QStringLiteral("desc"));
    uq.addQueryItem(QStringLiteral("sortField"), QString::number(sortFieldForKey(query.sort)));
    uq.addQueryItem(QStringLiteral("index"), QString::number(index));
    uq.addQueryItem(QStringLiteral("pageSize"), QString::number(pageSize));
    const int classId = classIdForCategory(query.category);
    if (classId > 0)
        uq.addQueryItem(QStringLiteral("classId"), QString::number(classId));
    const QString search = query.text.trimmed();
    if (!search.isEmpty())
        uq.addQueryItem(QStringLiteral("searchFilter"), search);
    url.setQuery(uq);

    const QString cacheKey = url.toString(QUrl::FullyEncoded);
    if (!query.forceRefresh) {
        const QByteArray cached = ProviderMetadataCache::get(QStringLiteral("curseforge"), cacheKey);
        if (!cached.isEmpty()) {
            bool ok = false;
            PortalResult parsed = parseSearchResponse(cached, query, &ok);
            if (ok) {
                parsed.fromCache = true;
                callback(parsed);
                return;
            }
        }
    }

    net::HttpRequest req;
    req.url = url;
    req.timeoutMs = kDefaultHttpTimeoutMs;
    if (useDirectKey)
        req.headers.append({"x-api-key", apiKey.toUtf8()});
    QPointer<QObject> ownerPtr(owner ? owner : &fallbackOwner_);
    const auto genPtr = generation_;

    transport_(req, ownerPtr.data(), [query, cacheKey, ownerPtr, genPtr, gen, callback](const net::HttpResponse &resp) {
        if (ownerPtr.isNull() || genPtr->load() != gen)
            return;
        const ProviderError err = classifyHttpError(resp, QStringLiteral("CurseForge"));
        if (err.isError()) {
            PortalResult out;
            out.error = err;
            callback(out);
            return;
        }
        bool ok = false;
        PortalResult parsed = parseSearchResponse(resp.body, query, &ok);
        if (ok)
            ProviderMetadataCache::put(QStringLiteral("curseforge"), cacheKey, resp.body);
        callback(parsed);
    });
}

void CurseForgeProvider::fetchFiles(const PortalItem &item, QObject *owner,
                                    std::function<void(const QList<PortalFile> &, const ProviderError &)> callback)
{
    if (!callback)
        return;
    const QString apiKey = configuredApiKey();
    const QString gatewayBase = configuredGatewayUrl();
    if (apiKey.isEmpty() && gatewayBase.isEmpty()) {
        ProviderError err;
        err.code = ProviderErrorCode::AuthRequired;
        err.message = QObject::tr("CurseForge API key or built-in gateway is required to load file lists.");
        callback({}, err);
        return;
    }
    const QString modId = item.itemId.trimmed();
    if (modId.isEmpty()) {
        ProviderError err;
        err.code = ProviderErrorCode::InvalidResponse;
        err.message = QObject::tr("Missing CurseForge project ID.");
        callback({}, err);
        return;
    }
    const bool useDirectKey = !apiKey.isEmpty();
    const QString base = useDirectKey ? QString::fromLatin1(kCurseForgeApiBase) : gatewayBase;
    QUrl url(base + QStringLiteral("/mods/%1/files").arg(modId));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("20"));
    url.setQuery(uq);

    net::HttpRequest req;
    req.url = url;
    req.timeoutMs = kDefaultHttpTimeoutMs;
    if (useDirectKey)
        req.headers.append({"x-api-key", apiKey.toUtf8()});
    QPointer<QObject> ownerPtr(owner ? owner : &fallbackOwner_);
    const QUrl pageUrl = item.pageUrl;

    transport_(req, ownerPtr.data(), [ownerPtr, pageUrl, callback](const net::HttpResponse &resp) {
        if (ownerPtr.isNull())
            return;
        const ProviderError err = classifyHttpError(resp, QStringLiteral("CurseForge"));
        if (err.isError()) {
            callback({}, err);
            return;
        }
        bool ok = false;
        const auto files = parseFilesResponse(resp.body, pageUrl, &ok);
        if (!ok) {
            ProviderError parseErr;
            parseErr.code = ProviderErrorCode::InvalidResponse;
            parseErr.message = QObject::tr("CurseForge returned invalid file metadata.");
            callback({}, parseErr);
            return;
        }
        callback(files, {});
    });
}

} // namespace content::provider
