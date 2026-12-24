#include "content/providers/McpedlProvider.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>

namespace content::provider {
namespace {

constexpr const char *kMcpedlApiBase = "https://api.mcpedl.com/api/submissions";
constexpr const char *kMcpedlWebBase = "https://mcpedl.com/";

QString normalizeSort(const QString &sort)
{
    const QString s = sort.trimmed().toLower();
    if (s == QLatin1String("popular") || s == QLatin1String("popular-week") || s == QLatin1String("popular-month"))
        return s;
    return QStringLiteral("latest");
}

QString categorySlugFromTypeAndTags(int typeId, const QStringList &catNames, const QList<PortalFile> &files, bool *skip)
{
    if (skip)
        *skip = false;
    if (typeId == 5) {
        if (skip) *skip = true; // Skin packs are not server add-ons
        return {};
    }
    const QString joined = catNames.join(QLatin1Char(' ')).toLower();
    if (joined.contains(QLatin1String("skin"))) {
        if (skip) *skip = true;
        return {};
    }
    if (typeId == 3 || joined.contains(QLatin1String("texture")) || joined.contains(QLatin1String("shader")))
        return QStringLiteral("texture-packs");
    if (typeId == 2 || typeId == 4 || joined.contains(QLatin1String("map")) || joined.contains(QLatin1String("world"))
        || joined.contains(QLatin1String("seed")))
        return QStringLiteral("maps");
    if (joined.contains(QLatin1String("script")))
        return QStringLiteral("scripts");
    for (const auto &f : files) {
        if (f.fileName.endsWith(QLatin1String(".mcworld"), Qt::CaseInsensitive))
            return QStringLiteral("maps");
    }
    return QStringLiteral("addons");
}

QString categoryLabelFromSlug(const QString &slug)
{
    if (slug == QLatin1String("texture-packs")) return QStringLiteral("Texture Pack");
    if (slug == QLatin1String("maps")) return QStringLiteral("Map / World");
    if (slug == QLatin1String("scripts")) return QStringLiteral("Script");
    return QStringLiteral("Add-On");
}

QString contentKindFromSlug(const QString &slug)
{
    if (slug == QLatin1String("texture-packs")) return QStringLiteral("resource_pack");
    if (slug == QLatin1String("maps")) return QStringLiteral("world");
    return QStringLiteral("addon");
}

QList<PortalFile> parseDownloadsArray(const QJsonArray &downloads, const QString &fallbackId)
{
    QList<PortalFile> files;
    int idx = 0;
    for (const auto &val : downloads) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        const QString rawUrl = obj.value(QStringLiteral("downloadUrl")).toString(
            obj.value(QStringLiteral("url")).toString()).trimmed();
        const QUrl url = rewriteLegacyMcpedlHost(QUrl(rawUrl));
        if (!url.isValid() || url.isEmpty())
            continue;
        PortalFile f;
        f.id = QStringLiteral("%1-%2").arg(fallbackId).arg(idx++);
        f.name = stripHtmlAndDecode(obj.value(QStringLiteral("name")).toString(
            obj.value(QStringLiteral("title")).toString()));
        const QString rawFileName = obj.value(QStringLiteral("filename")).toString(
            obj.value(QStringLiteral("file_name")).toString(url.fileName())).trimmed();
        f.fileName = safeFileName(rawFileName, QStringLiteral("mcpedl-pack.mcaddon"));
        if (f.name.isEmpty())
            f.name = f.fileName;
        f.sizeBytes = obj.value(QStringLiteral("fileLength")).toVariant().toLongLong();
        f.sizeFormatted = formatFileSize(f.sizeBytes);
        f.updatedDate = formatIsoDate(obj.value(QStringLiteral("fileDate")).toString());
        f.fileType = inferPackFileType(f.fileName, f.name);
        f.releaseType = QStringLiteral("Release");
        f.downloadUrl = url;
        files.append(f);
    }
    return files;
}

PortalItem parseItemObject(const QJsonObject &obj, bool *skip)
{
    PortalItem item;
    if (skip)
        *skip = false;
    item.providerId = QStringLiteral("mcpedl");
    const QJsonValue idVal = obj.value(QStringLiteral("id"));
    item.itemId = idVal.isString() ? idVal.toString().trimmed() : QString::number(idVal.toInteger());
    item.slug = obj.value(QStringLiteral("slug")).toString().trimmed();
    if (item.itemId.isEmpty() || item.itemId == QLatin1String("0"))
        item.itemId = item.slug;
    if (item.slug.isEmpty())
        item.slug = item.itemId;
    item.title = stripHtmlAndDecode(obj.value(QStringLiteral("title")).toString());
    if (item.title.isEmpty()) {
        if (skip) *skip = true;
        return item;
    }

    QString summary = obj.value(QStringLiteral("short_description")).toString();
    if (summary.trimmed().isEmpty())
        summary = obj.value(QStringLiteral("summary")).toString();
    item.summary = stripHtmlAndDecode(summary);

    item.author = stripHtmlAndDecode(obj.value(QStringLiteral("display_name")).toString());
    if (item.author.isEmpty())
        item.author = stripHtmlAndDecode(obj.value(QStringLiteral("username")).toString());
    if (item.author.isEmpty())
        item.author = QStringLiteral("MCPEDL Creator");

    const QJsonValue ratingVal = obj.value(QStringLiteral("average_rating"));
    if (ratingVal.isDouble())
        item.rating = ratingVal.toDouble();
    else if (ratingVal.isString())
        item.rating = ratingVal.toString().toDouble();

    item.downloadCount = obj.value(QStringLiteral("downloads28d")).toVariant().toLongLong();
    if (item.downloadCount <= 0)
        item.downloadCount = obj.value(QStringLiteral("downloads_count")).toVariant().toLongLong();
    item.downloadsFormatted = item.downloadCount > 0 ? formatCompactCount(item.downloadCount) : QStringLiteral("New");

    const QString updatedRaw = obj.value(QStringLiteral("update_date")).toString(
        obj.value(QStringLiteral("publish_date")).toString());
    item.updatedDate = formatIsoDate(updatedRaw);

    const QJsonObject thumbs = obj.value(QStringLiteral("thumbnails")).toObject();
    const QString thumbCandidate = thumbs.value(QStringLiteral("medium")).toString(
        thumbs.value(QStringLiteral("large")).toString(
            thumbs.value(QStringLiteral("small")).toString()));
    if (!thumbCandidate.trimmed().isEmpty())
        item.thumbnailUrl = rewriteLegacyMcpedlHost(QUrl(thumbCandidate.trimmed()));

    for (const auto &imgVal : obj.value(QStringLiteral("submission_images")).toArray()) {
        const QString imgUrl = imgVal.isObject()
            ? imgVal.toObject().value(QStringLiteral("url")).toString()
            : imgVal.toString();
        const QUrl safeImg = rewriteLegacyMcpedlHost(QUrl(imgUrl.trimmed()));
        if (safeImg.isValid() && !safeImg.isEmpty())
            item.galleryUrls.append(safeImg);
    }

    QStringList catNames;
    for (const auto &catVal : obj.value(QStringLiteral("categories")).toArray()) {
        if (!catVal.isObject())
            continue;
        const QString n = stripHtmlAndDecode(catVal.toObject().value(QStringLiteral("name")).toString());
        if (!n.isEmpty())
            catNames.append(n);
    }
    for (const auto &tagVal : obj.value(QStringLiteral("cf_tags")).toArray()) {
        if (!tagVal.isObject())
            continue;
        const QString n = stripHtmlAndDecode(tagVal.toObject().value(QStringLiteral("name")).toString());
        if (!n.isEmpty() && !item.tags.contains(n) && item.tags.size() < 6)
            item.tags.append(n);
    }
    static const QRegularExpression verRe(QStringLiteral(R"(^(?:1|26)\.\d+(?:\.\d+)?$)"));
    for (const auto &tagVal : obj.value(QStringLiteral("tags")).toArray()) {
        const QString n = tagVal.isObject()
            ? stripHtmlAndDecode(tagVal.toObject().value(QStringLiteral("name")).toString())
            : stripHtmlAndDecode(tagVal.toString());
        if (n.isEmpty())
            continue;
        if (verRe.match(n).hasMatch() && !item.supportedBedrockVersions.contains(n))
            item.supportedBedrockVersions.append(n);
        else if (!item.tags.contains(n) && item.tags.size() < 6)
            item.tags.append(n);
    }
    if (!item.supportedBedrockVersions.isEmpty())
        item.version = item.supportedBedrockVersions.first();

    item.files = parseDownloadsArray(obj.value(QStringLiteral("downloads")).toArray(), item.itemId);
    if (!item.files.isEmpty()) {
        item.primaryFile = item.files.first();
        item.sizeFormatted = item.primaryFile.sizeFormatted;
    }

    const int typeId = obj.value(QStringLiteral("type_id")).toInt(1);
    item.categorySlug = categorySlugFromTypeAndTags(typeId, catNames, item.files, skip);
    if (skip && *skip)
        return item;
    item.categoryLabel = categoryLabelFromSlug(item.categorySlug);
    item.contentKind = contentKindFromSlug(item.categorySlug);
    item.pageUrl = QUrl(QString::fromLatin1(kMcpedlWebBase) + item.slug + QLatin1Char('/'));
    if (item.files.isEmpty())
        item.externalOnly = true;
    return item;
}

} // namespace

McpedlProvider::McpedlProvider(net::AsyncHttpTransport transport)
    : transport_(transport ? std::move(transport) : defaultHttpTransport())
    , generation_(std::make_shared<std::atomic_uint64_t>(0))
{}

ProviderMetadata McpedlProvider::metadata() const
{
    ProviderMetadata m;
    m.id = QStringLiteral("mcpedl");
    m.displayName = QStringLiteral("MCPEDL");
    m.description = QStringLiteral("Community-created Minecraft Bedrock add-ons, textures, maps, and scripts from api.mcpedl.com.");
    m.version = QStringLiteral("1.5.0");
    m.licenseNotice = QStringLiteral("Apache-2.0 (original client; live MCPEDL public API)");
    m.capabilities = ProviderCapability::Search
                   | ProviderCapability::Categories
                   | ProviderCapability::Versions
                   | ProviderCapability::DirectDownload;
    return m;
}

bool McpedlProvider::matchesCategory(const PortalItem &item, const QString &categorySlug)
{
    const QString cat = categorySlug.trimmed().toLower();
    if (cat.isEmpty() || cat == QLatin1String("all"))
        return true;
    return item.categorySlug == cat;
}

PortalResult McpedlProvider::parseSearchResponse(const QByteArray &jsonBytes,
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
        res.error.message = QObject::tr("MCPEDL returned invalid JSON data.");
        return res;
    }
    const QJsonObject root = doc.object();
    const QJsonValue dataVal = root.value(QStringLiteral("data"));
    if (!dataVal.isArray()) {
        res.error.code = ProviderErrorCode::InvalidResponse;
        res.error.message = QObject::tr("MCPEDL response was missing the submission list.");
        return res;
    }
    const QJsonArray dataArr = dataVal.toArray();
    QSet<QString> seen;
    for (const auto &entry : dataArr) {
        if (!entry.isObject())
            continue;
        bool skip = false;
        PortalItem item = parseItemObject(entry.toObject(), &skip);
        if (skip)
            continue;
        const QString key = item.slug.toLower();
        if (seen.contains(key))
            continue;
        seen.insert(key);
        if (matchesCategory(item, query.category))
            res.items.append(std::move(item));
    }
    const QJsonObject meta = root.value(QStringLiteral("meta")).toObject();
    const int total = meta.value(QStringLiteral("total")).toInt(0);
    const int currentPage = meta.value(QStringLiteral("current_page")).toInt(res.page);
    const int perPage = qMax(1, meta.value(QStringLiteral("per_page")).toInt(qMax(1, query.pageSize)));
    res.totalCount = total > 0 ? total : res.items.size();
    res.hasMore = !dataArr.isEmpty() && (total > 0 ? (currentPage * perPage < total) : (dataArr.size() >= perPage));
    if (ok)
        *ok = true;
    return res;
}

QList<PortalFile> McpedlProvider::parseFilesResponse(const QByteArray &jsonBytes, bool *ok)
{
    if (ok)
        *ok = false;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return {};
    const QJsonObject root = doc.object();
    const QJsonObject dataObj = root.value(QStringLiteral("data")).isObject()
        ? root.value(QStringLiteral("data")).toObject()
        : root;
    const QString id = dataObj.value(QStringLiteral("slug")).toString(QStringLiteral("file"));
    const QJsonArray downloads = dataObj.value(QStringLiteral("downloads")).toArray();
    if (ok)
        *ok = true;
    return parseDownloadsArray(downloads, id);
}

void McpedlProvider::search(const ContentQuery &query,
                            std::function<void(const SearchOutcome &)> callback)
{
    if (!callback)
        return;
    PortalQuery pq;
    pq.text = query.text;
    pq.category = query.category.isEmpty() ? QStringLiteral("all") : query.category;
    pq.page = qMax(1, query.page + 1); // IContentProvider uses 0-based page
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

void McpedlProvider::resolveDownload(const ContentDescriptor &item,
                                     const QString &version,
                                     std::function<void(const DownloadOutcome &)> callback)
{
    if (!callback)
        return;
    PortalItem pi;
    pi.itemId = item.itemId;
    pi.slug = item.itemId;
    pi.title = item.title;
    fetchFiles(pi, &fallbackOwner_, [item, version, callback](const QList<PortalFile> &files, const ProviderError &err) {
        DownloadOutcome out;
        out.error = err;
        if (err.isError()) {
            callback(out);
            return;
        }
        if (files.isEmpty()) {
            out.error.code = ProviderErrorCode::Unsupported;
            out.error.message = QObject::tr("No direct download files were listed for %1.").arg(item.title);
            callback(out);
            return;
        }
        const PortalFile &chosen = files.first();
        if (!isSafeHttpsUrl(chosen.downloadUrl)) {
            out.error.code = ProviderErrorCode::InvalidResponse;
            out.error.message = QObject::tr("Download URL was rejected because it is not a safe HTTPS link.");
            callback(out);
            return;
        }
        out.descriptor.providerId = QStringLiteral("mcpedl");
        out.descriptor.itemId = item.itemId;
        out.descriptor.version = version.isEmpty() ? item.latestVersion : version;
        out.descriptor.fileName = chosen.fileName;
        out.descriptor.downloadUrl = chosen.downloadUrl;
        out.descriptor.expectedBytes = chosen.sizeBytes;
        out.descriptor.expectedSha256Hex = chosen.expectedSha256Hex;
        callback(out);
    });
}

void McpedlProvider::cancel()
{
    generation_->fetch_add(1);
}

void McpedlProvider::clearCache()
{
    cachedFilesBySlug_.clear();
    ProviderMetadataCache::clear(QStringLiteral("mcpedl"));
}

void McpedlProvider::setTransportForTesting(net::AsyncHttpTransport transport)
{
    transport_ = transport ? std::move(transport) : defaultHttpTransport();
}

void McpedlProvider::searchPortal(const PortalQuery &query, QObject *owner,
                                  std::function<void(const PortalResult &)> callback)
{
    if (!callback)
        return;
    const quint64 gen = generation_->fetch_add(1) + 1;
    const QString cat = query.category.trimmed().toLower();
    // Client-side filtering may yield fewer items when a category filter is active; scan up to 2 extra pages safely.
    const int extraPages = (cat != QLatin1String("all") && !cat.isEmpty() && query.text.trimmed().isEmpty()) ? 2 : 0;
    fetchPageInternal(query, qMax(1, query.page), extraPages, {}, generation_, gen, owner ? owner : &fallbackOwner_, std::move(callback), true);
}

void McpedlProvider::fetchPageInternal(const PortalQuery &query,
                                       int upstreamPage,
                                       int extraPagesLeft,
                                       QList<PortalItem> accumulated,
                                       std::shared_ptr<std::atomic_uint64_t> genSnapshot,
                                       quint64 expectedGen,
                                       QObject *owner,
                                       std::function<void(const PortalResult &)> callback,
                                       bool allowRetry)
{
    const QString sort = normalizeSort(query.sort);
    const int perPage = qBound(1, query.pageSize, 50);
    const QString searchText = query.text.trimmed();

    QUrl url(QString::fromLatin1(kMcpedlApiBase));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("sort"), sort);
    uq.addQueryItem(QStringLiteral("page"), QString::number(upstreamPage));
    uq.addQueryItem(QStringLiteral("per_page"), QString::number(perPage));
    if (!searchText.isEmpty())
        uq.addQueryItem(QStringLiteral("s"), searchText);
    url.setQuery(uq);

    const QString cacheKey = url.toString(QUrl::FullyEncoded);
    if (!query.forceRefresh) {
        const QByteArray cached = ProviderMetadataCache::get(QStringLiteral("mcpedl"), cacheKey);
        if (!cached.isEmpty()) {
            bool ok = false;
            PortalResult parsed = parseSearchResponse(cached, query, &ok);
            if (ok) {
                parsed.fromCache = true;
                for (const auto &it : parsed.items) {
                    if (!it.files.isEmpty())
                        cachedFilesBySlug_.insert(it.slug.toLower(), it.files);
                }
                QSet<QString> seen;
                for (const auto &ex : accumulated)
                    seen.insert(ex.slug.toLower());
                for (const auto &it : parsed.items) {
                    if (!seen.contains(it.slug.toLower())) {
                        seen.insert(it.slug.toLower());
                        accumulated.append(it);
                    }
                }
                if (extraPagesLeft > 0 && parsed.hasMore && accumulated.size() < 8) {
                    fetchPageInternal(query, upstreamPage + 1, extraPagesLeft - 1, std::move(accumulated),
                                      genSnapshot, expectedGen, owner, std::move(callback), allowRetry);
                    return;
                }
                parsed.items = std::move(accumulated);
                parsed.page = upstreamPage;
                callback(parsed);
                return;
            }
        }
    }

    net::HttpRequest req;
    req.url = url;
    req.timeoutMs = kDefaultHttpTimeoutMs;
    QPointer<QObject> ownerPtr(owner);

    transport_(req, owner, [this, query, upstreamPage, extraPagesLeft, accumulated, genSnapshot, expectedGen,
                            ownerPtr, callback, allowRetry, cacheKey](const net::HttpResponse &resp) mutable {
        if (ownerPtr.isNull() || genSnapshot->load() != expectedGen)
            return;
        if (resp.statusCode == 0 && !resp.networkTimeout && allowRetry) {
            fetchPageInternal(query, upstreamPage, extraPagesLeft, std::move(accumulated),
                              genSnapshot, expectedGen, ownerPtr.data(), std::move(callback), false);
            return;
        }
        const ProviderError httpErr = classifyHttpError(resp, QStringLiteral("MCPEDL"));
        if (httpErr.isError()) {
            PortalResult out;
            out.items = std::move(accumulated);
            out.error = httpErr;
            out.page = upstreamPage;
            callback(out);
            return;
        }
        bool ok = false;
        PortalResult parsed = parseSearchResponse(resp.body, query, &ok);
        if (!ok) {
            parsed.items = std::move(accumulated);
            callback(parsed);
            return;
        }
        ProviderMetadataCache::put(QStringLiteral("mcpedl"), cacheKey, resp.body);
        QSet<QString> seen;
        for (const auto &ex : accumulated)
            seen.insert(ex.slug.toLower());
        for (const auto &it : parsed.items) {
            if (!it.files.isEmpty())
                cachedFilesBySlug_.insert(it.slug.toLower(), it.files);
            if (!seen.contains(it.slug.toLower())) {
                seen.insert(it.slug.toLower());
                accumulated.append(it);
            }
        }
        if (extraPagesLeft > 0 && parsed.hasMore && accumulated.size() < 8) {
            fetchPageInternal(query, upstreamPage + 1, extraPagesLeft - 1, std::move(accumulated),
                              genSnapshot, expectedGen, ownerPtr.data(), std::move(callback), true);
            return;
        }
        parsed.items = std::move(accumulated);
        parsed.page = upstreamPage;
        callback(parsed);
    });
}

void McpedlProvider::fetchFiles(const PortalItem &item, QObject *owner,
                                std::function<void(const QList<PortalFile> &, const ProviderError &)> callback)
{
    if (!callback)
        return;
    const QString slug = item.slug.trimmed();
    if (!item.files.isEmpty()) {
        cachedFilesBySlug_.insert(slug.toLower(), item.files);
        callback(item.files, {});
        return;
    }
    const auto cachedIt = cachedFilesBySlug_.constFind(slug.toLower());
    if (cachedIt != cachedFilesBySlug_.constEnd() && !cachedIt.value().isEmpty()) {
        callback(cachedIt.value(), {});
        return;
    }
    if (slug.isEmpty()) {
        ProviderError err;
        err.code = ProviderErrorCode::InvalidResponse;
        err.message = QObject::tr("Missing MCPEDL item slug.");
        callback({}, err);
        return;
    }
    const QUrl url(QString::fromLatin1(kMcpedlApiBase) + QLatin1Char('/') + QUrl::toPercentEncoding(slug));
    net::HttpRequest req;
    req.url = url;
    req.timeoutMs = kDefaultHttpTimeoutMs;
    QPointer<QObject> ownerPtr(owner ? owner : &fallbackOwner_);
    transport_(req, ownerPtr.data(), [this, slug, ownerPtr, callback](const net::HttpResponse &resp) {
        if (ownerPtr.isNull())
            return;
        const ProviderError httpErr = classifyHttpError(resp, QStringLiteral("MCPEDL"));
        if (httpErr.isError()) {
            callback({}, httpErr);
            return;
        }
        bool ok = false;
        const auto files = parseFilesResponse(resp.body, &ok);
        if (!ok) {
            ProviderError err;
            err.code = ProviderErrorCode::InvalidResponse;
            err.message = QObject::tr("MCPEDL returned invalid file details.");
            callback({}, err);
            return;
        }
        cachedFilesBySlug_.insert(slug.toLower(), files);
        callback(files, {});
    });
}

} // namespace content::provider
