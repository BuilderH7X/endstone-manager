#include "services/LeviCatalogue.hpp"
#include "services/Downloads.hpp"
#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"

#include <QCoreApplication>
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
        result.entries.append({id, name, item.value("owner").toString().left(100), item.value("description").toString().left(1200),
            strings(item.value("tags").toArray()), strings(item.value("games").toObject().value("server").toArray()),
            dependencies(item.value("deps").toObject()), QUrl(QString(provider) + "/mods/" + id + '/')});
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
