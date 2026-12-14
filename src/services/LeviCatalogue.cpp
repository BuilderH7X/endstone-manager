#include "services/LeviCatalogue.hpp"
#include "services/Downloads.hpp"
#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QImageReader>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace {
constexpr qsizetype jsonLimit = 2 * 1024 * 1024;
constexpr int cacheDays = 7;
constexpr auto provider = "https://levimc.org";

QString tr(const char *message)
{
    return QCoreApplication::translate("LeviCatalogue", message);
}

bool trustedThumbnail(const QUrl &url)
{
    return url.isValid() && url.scheme() == "https" && url.host() == "raw.githubusercontent.com"
        && url.userInfo().isEmpty() && !url.hasQuery() && !url.hasFragment()
        && (url.path().endsWith(".png", Qt::CaseInsensitive) || url.path().endsWith(".jpg", Qt::CaseInsensitive)
            || url.path().endsWith(".jpeg", Qt::CaseInsensitive));
}

QImage readThumbnail(const QByteArray &bytes)
{
    QBuffer source;
    source.setData(bytes);
    if (!source.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&source);
    const auto format = reader.format();
    if (format != "png" && format != "jpeg") return {};
    const auto size = reader.size();
    if (!size.isValid() || size.width() > 2048 || size.height() > 2048) return {};
    const auto image = reader.read();
    return image.width() > 128 || image.height() > 128
        ? image.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation) : image;
}

bool validId(const QString &id)
{
    static const QRegularExpression identity(QStringLiteral(R"(^github\.com/[A-Za-z0-9_-]{1,100}/[A-Za-z0-9_.-]{1,100}$)"));
    return identity.match(id).hasMatch() && !id.endsWith('.') && !id.endsWith("/-");
}

QStringList strings(const QJsonArray &values, int limit = 24)
{
    QStringList result;
    for (const auto &value : values) {
        if (result.size() >= limit) break;
        const auto text = value.toString().left(120);
        if (!text.isEmpty()) result.append(text);
    }
    return result;
}

QStringList dependencies(const QJsonObject &values)
{
    QStringList result;
    for (auto it = values.begin(); it != values.end() && result.size() < 24; ++it) {
        if (it.value().isString() && validId(it.key()))
            result.append(it.key() + ' ' + it.value().toString().left(120));
    }
    return result;
}
}

LeviCatalogueResult parseLeviCatalogue(QByteArrayView json)
{
    LeviCatalogueResult result;
    if (json.size() > jsonLimit) { result.error = tr("The catalogue exceeds its size limit."); return result; }
    const auto list = QJsonDocument::fromJson(json.toByteArray()).object().value("mods");
    if (!list.isArray()) { result.error = tr("The provider returned an invalid catalogue."); return result; }
    const auto mods = list.toArray();
    QSet<QString> seen;
    for (const auto &value : mods) {
        if (result.entries.size() >= 1000) break;
        const auto item = value.toObject();
        const auto id = item.value("id").toString();
        if (!validId(id) || seen.contains(id.toCaseFolded())
            || !strings(item.value("side").toArray()).contains("server")
            || !strings(item.value("platform").toArray()).contains("win-x64")) continue;
        const auto name = item.value("name").toString().left(120);
        if (name.isEmpty()) continue;
        seen.insert(id.toCaseFolded());
        const QUrl thumbnail(item.value("logo").toString().left(1000));
        result.entries.append({id, name, item.value("owner").toString().left(100), item.value("description").toString().left(1200),
            strings(item.value("tags").toArray()), strings(item.value("games").toObject().value("server").toArray()),
            dependencies(item.value("deps").toObject()), QUrl(QString(provider) + "/mods/" + id + '/'),
            trustedThumbnail(thumbnail) ? thumbnail : QUrl{}});
    }
    return result;
}

LeviCatalogueResult loadLeviCatalogue(const QString &cacheFile)
{
    const auto response = downloadHttps(QUrl(QString(provider) + "/api/v4/mods/"), jsonLimit);
    auto result = response.error.isEmpty() ? parseLeviCatalogue(response.bytes) : LeviCatalogueResult{};
    if (response.error.isEmpty() && result.error.isEmpty()) {
        result.fetched = QDateTime::currentDateTimeUtc();
        const QFileInfo file(cacheFile);
        if (file.isAbsolute() && !file.isSymLink() && QDir().mkpath(file.absolutePath()))
            content::saveBytes(cacheFile, result.fetched.toString(Qt::ISODate).toUtf8() + '\n' + response.bytes);
        return result;
    }
    const QFileInfo file(cacheFile);
    if (file.isAbsolute() && !file.isSymLink()) {
        const auto cache = content::boundedRead(cacheFile, jsonLimit + 64);
        const auto split = cache.indexOf('\n');
        const auto fetched = split > 0 && split < 64 ? QDateTime::fromString(QString::fromUtf8(cache.first(split)), Qt::ISODate) : QDateTime{};
        const auto now = QDateTime::currentDateTimeUtc();
        if (fetched.isValid() && fetched <= now && fetched.addDays(cacheDays) >= now) {
            auto saved = parseLeviCatalogue(QByteArrayView(cache).sliced(split + 1));
            if (saved.error.isEmpty()) {
                saved.fetched = fetched;
                saved.offline = true;
                return saved;
            }
        }
    }
    if (!response.error.isEmpty()) result.error = response.error;
    return result;
}

QImage loadLeviThumbnail(const QUrl &url, const QString &cacheDirectory, bool offline)
{
    if (!trustedThumbnail(url)) return {};
    constexpr qint64 sizeLimit = 512 * 1024;
    const QDir cache(cacheDirectory);
    const auto name = QString::fromLatin1(QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha256).toHex()) + ".png";
    const auto path = cache.filePath(name);
    const bool cacheSafe = !cacheDirectory.isEmpty() && cache.isAbsolute() && !QFileInfo(cacheDirectory).isSymLink();
    if (cacheSafe && content::pathWithoutLinks(cacheDirectory, name)) {
        const auto modified = QFileInfo(path).lastModified();
        const auto now = QDateTime::currentDateTimeUtc();
        if (modified.isValid() && modified <= now && modified.addDays(cacheDays) >= now) {
            const auto image = readThumbnail(content::boundedRead(path, sizeLimit));
            if (!image.isNull()) return image;
        }
    }
    if (offline) return {};
    const auto downloaded = downloadHttps(url, sizeLimit);
    if (!downloaded.error.isEmpty()) return {};
    const auto image = readThumbnail(downloaded.bytes);
    if (image.isNull()) return {};
    if (cacheSafe && QDir().mkpath(cacheDirectory) && content::pathWithoutLinks(cacheDirectory, name)) {
        const auto files = cache.entryInfoList({"*.png"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
        bool spaceAvailable = true;
        for (qsizetype n = 15; n < files.size(); ++n) {
            if (!QFile::remove(files.at(n).absoluteFilePath())) spaceAvailable = false;
        }
        QByteArray bytes;
        QBuffer buffer(&bytes);
        if (spaceAvailable && buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG") && bytes.size() <= sizeLimit)
            content::saveBytes(path, bytes);
    }
    return image;
}

bool clearLeviThumbnailCache(const QString &cacheDirectory)
{
    const QFileInfo root(cacheDirectory);
    if (cacheDirectory.isEmpty() || !root.isAbsolute() || root.isSymLink()) return false;
    const QDir dir(cacheDirectory);
    bool complete = true;
    for (const auto &image : dir.entryInfoList({"*.png"}, QDir::Files | QDir::NoSymLinks))
        if (!QFile::remove(image.absoluteFilePath())) complete = false;
    return complete;
}

QStringList leviCatalogueReleases(const QString &id, const QString &bedrock, QString &error)
{
    if (!validId(id)) { error = tr("Invalid LeviMC package identity."); return {}; }
    const auto download = downloadHttps(QUrl(QString(provider) + "/api/v4/mods/" + id + "/index.json"), jsonLimit);
    if (!download.error.isEmpty()) { error = download.error; return {}; }
    const auto root = QJsonDocument::fromJson(download.bytes).object();
    if (root.value("id").toString().compare(id, Qt::CaseInsensitive) || !root.value("versions").isArray()) {
        error = tr("The provider returned mismatched package data.");
        return {};
    }
    const auto target = content::engineVersion(bedrock);
    const auto versions = root.value("versions").toArray();
    QStringList result;
    for (const auto &value : versions) {
        if (result.size() >= 20) break;
        const auto release = value.toObject();
        const auto version = release.value("version").toString().left(64);
        if (version.isEmpty() || release.value("prerelease").toBool()) continue;
        const auto matches = strings(release.value("games").toObject().value("server").toArray());
        if (matches.isEmpty() || (!target.isNull() && std::none_of(matches.cbegin(), matches.cend(),
                [&target](const auto &game) { return content::engineVersion(game) == target; })))
            continue;
        const auto variants = release.value("variants").toObject();
        for (auto item = variants.begin(); item != variants.end() && result.size() < 20; ++item) {
            for (const auto &entry : item.value().toArray()) {
                const auto build = entry.toObject();
                if (build.value("side").toString() != "server" || build.value("platform").toString() != "win-x64") continue;
                const auto variant = item.key().left(64);
                const auto requirements = dependencies(build.value("deps").toObject());
                result << (variant.isEmpty() ? version : version + " #" + variant)
                    + tr(" · Bedrock %1").arg(matches.join(", "))
                    + (requirements.isEmpty() ? QString{} : tr("\n  Dependencies: %1").arg(requirements.join(", ")));
                break;
            }
        }
    }
    return result;
}
