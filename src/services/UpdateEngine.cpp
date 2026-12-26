#include "services/UpdateEngine.hpp"
#include "content/ContentTransaction.hpp"
#include "content/Plugins.hpp"
#include "services/HttpTransport.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/OptimizerIntegration.hpp"
#include "services/ReleaseNotesSanitizer.hpp"
#include "services/ServerInstaller.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

namespace updates {
namespace {

constexpr qint64 maxUpdateMetadataBytes = 4LL * 1024 * 1024;
constexpr qint64 maxHistoryFileBytes = 2LL * 1024 * 1024;

QString trE(const char *msg)
{
    return QCoreApplication::translate("UpdateCenter", msg);
}

struct ParsedVer {
    QList<int> nums;
    bool isPrerelease = false;
    int preRank = 100; // dev=0, alpha=1, beta=2, preview=3, rc=4, stable=100, post=110
    int preNum = 0;
};

ParsedVer parseVerStruct(const QString &raw)
{
    ParsedVer out;
    QString s = raw.trimmed();
    if (s.startsWith('v', Qt::CaseInsensitive))
        s = s.mid(1);
    const int plusIdx = s.indexOf('+');
    if (plusIdx >= 0)
        s = s.left(plusIdx);

    static const QRegularExpression re(QStringLiteral(
        R"(^([0-9]+(?:\.[0-9]+)*)(?:[-.]?(dev|a|alpha|b|beta|preview|rc|post)\.?([0-9]+)?)?$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(s);
    if (!m.hasMatch())
        return out;

    for (const QString &part : m.captured(1).split('.'))
        out.nums.append(part.toInt());

    const QString preTag = m.captured(2).toLower();
    if (!preTag.isEmpty()) {
        out.preNum = m.captured(3).toInt();
        if (preTag == "dev") { out.isPrerelease = true; out.preRank = 0; }
        else if (preTag == "a" || preTag == "alpha") { out.isPrerelease = true; out.preRank = 1; }
        else if (preTag == "b" || preTag == "beta") { out.isPrerelease = true; out.preRank = 2; }
        else if (preTag == "preview") { out.isPrerelease = true; out.preRank = 3; }
        else if (preTag == "rc") { out.isPrerelease = true; out.preRank = 4; }
        else if (preTag == "post") { out.isPrerelease = false; out.preRank = 110; }
    }
    return out;
}

bool isBedrockLikeList(const QList<int> &a, const QList<int> &b)
{
    auto twoPart = [](const QList<int> &v) { return v.size() == 2 && v[0] >= 18; };
    auto fourOrThree126 = [](const QList<int> &v) { return v.size() >= 3 && v[0] == 1 && v[1] >= 18; };
    return (twoPart(a) && fourOrThree126(b)) || (fourOrThree126(a) && twoPart(b));
}

QList<int> canonicalBedrockTuple(QList<int> v)
{
    if (v.size() == 2 && v[0] >= 18)
        v.prepend(1);
    while (v.size() < 4)
        v.append(0);
    return v;
}

ReleaseKind classifyReleaseKind(const QString &ver, bool prerelease)
{
    if (prerelease)
        return ReleaseKind::Prerelease;
    const auto p = parseVerStruct(ver);
    if (p.nums.size() >= 3) {
        if (p.nums[1] == 0 && p.nums[2] == 0)
            return ReleaseKind::Major;
        if (p.nums[2] == 0)
            return ReleaseKind::Minor;
    }
    return ReleaseKind::Patch;
}

QByteArray parseDigestField(const QString &digest)
{
    QString s = digest.trimmed().toLower();
    if (s.startsWith(QStringLiteral("sha256:")))
        s = s.mid(7);
    static const QRegularExpression hex64(QStringLiteral("^[0-9a-f]{64}$"));
    return hex64.match(s).hasMatch() ? QByteArray::fromHex(s.toLatin1()) : QByteArray{};
}

QString extractBdsVersionFromUrl(const QUrl &url)
{
    static const QRegularExpression re(QStringLiteral(R"(bedrock-server-([0-9]+\.[0-9]+\.[0-9]+(?:\.[0-9]+)?)\.zip)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(url.path());
    return m.hasMatch() ? m.captured(1) : QString{};
}

QString extractBedrockSupportFromNotes(const QString &body)
{
    static const QRegularExpression re(
        QStringLiteral(R"((?:Added\s+support\s+for\s+|Bedrock\s+Dedicated\s+Server\s+|BDS\s+(?:version\s+)?)v?(?:1\.)?(\d+\.\d+(?:\.\d+)?))"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(body);
    if (!m.hasMatch())
        return {};
    const QString cap = m.captured(1);
    return cap.startsWith(QStringLiteral("1.")) ? cap : QStringLiteral("1.") + cap;
}

QString defaultHistoryPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/update-history.json");
}

QString defaultCacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/updates");
}

bool isTrustedUpdateUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0)
        return false;
    if (!url.userInfo().isEmpty())
        return false;
    const QString h = url.host().trimmed().toLower();
    static const QStringList hosts = {
        QStringLiteral("api.github.com"),
        QStringLiteral("github.com"),
        QStringLiteral("objects.githubusercontent.com"),
        QStringLiteral("release-assets.githubusercontent.com"),
        QStringLiteral("pypi.org"),
        QStringLiteral("files.pythonhosted.org"),
        QStringLiteral("net-secondary.web.minecraft-services.net"),
        QStringLiteral("www.minecraft.net"),
    };
    return hosts.contains(h);
}

QString currentRuntimeTargetSuffix()
{
#ifdef Q_OS_WIN
    return QStringLiteral("windows");
#else
    return QStringLiteral("linux");
#endif
}

} // namespace

int compareVersions(const QString &a, const QString &b)
{
    auto pa = parseVerStruct(a);
    auto pb = parseVerStruct(b);
    if (pa.nums.isEmpty() && pb.nums.isEmpty())
        return QString::compare(a.trimmed(), b.trimmed(), Qt::CaseInsensitive);
    if (pa.nums.isEmpty())
        return -1;
    if (pb.nums.isEmpty())
        return 1;

    if (isBedrockLikeList(pa.nums, pb.nums)) {
        pa.nums = canonicalBedrockTuple(pa.nums);
        pb.nums = canonicalBedrockTuple(pb.nums);
    }

    const qsizetype maxLen = qMax(pa.nums.size(), pb.nums.size());
    for (qsizetype i = 0; i < maxLen; ++i) {
        const int av = i < pa.nums.size() ? pa.nums[i] : 0;
        const int bv = i < pb.nums.size() ? pb.nums[i] : 0;
        if (av != bv)
            return av < bv ? -1 : 1;
    }

    if (pa.preRank != pb.preRank)
        return pa.preRank < pb.preRank ? -1 : 1;
    if (pa.preNum != pb.preNum)
        return pa.preNum < pb.preNum ? -1 : 1;
    return 0;
}

QString normalizeVersionString(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.startsWith('v', Qt::CaseInsensitive))
        s = s.mid(1);
    return s;
}

QString normalizeBedrockDisplay(const QString &raw)
{
    const auto p = parseVerStruct(raw);
    if (p.nums.isEmpty())
        return raw.trimmed();
    if (p.nums.size() == 2 && p.nums[0] >= 18)
        return QStringLiteral("1.%1.%2").arg(p.nums[0]).arg(p.nums[1]);
    QStringList parts;
    for (int n : p.nums)
        parts.append(QString::number(n));
    return parts.join('.');
}

bool bedrockVersionsMatch(const QString &a, const QString &b)
{
    auto pa = parseVerStruct(a);
    auto pb = parseVerStruct(b);
    if (pa.nums.isEmpty() || pb.nums.isEmpty())
        return false;
    pa.nums = canonicalBedrockTuple(pa.nums);
    pb.nums = canonicalBedrockTuple(pb.nums);
    return pa.nums[0] == pb.nums[0] && pa.nums[1] == pb.nums[1] && pa.nums[2] == pb.nums[2];
}

QHash<QString, QByteArray> parseSha256Sums(const QByteArray &bytes)
{
    QHash<QString, QByteArray> out;
    static const QRegularExpression lineRe(QStringLiteral(R"(^([0-9a-fA-F]{64})\s+[*]?(.+)$)"));
    for (const QByteArray &rawLine : bytes.split('\n')) {
        const QString line = QString::fromUtf8(rawLine).trimmed();
        const auto m = lineRe.match(line);
        if (!m.hasMatch())
            continue;
        QString fileName = m.captured(2).trimmed();
        if (fileName.startsWith(QStringLiteral("./")))
            fileName = fileName.mid(2);
        out.insert(fileName, QByteArray::fromHex(m.captured(1).toLower().toLatin1()));
    }
    return out;
}

QList<ManagerReleaseInfo> parseManagerReleasesJson(const QByteArray &json, QString &error)
{
    error.clear();
    QJsonParseError perr{};
    const auto doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isArray()) {
        error = trE("Invalid GitHub release list for Endstone Manager.");
        return {};
    }

    QList<ManagerReleaseInfo> out;
    for (const auto &val : doc.array()) {
        const auto obj = val.toObject();
        const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        if (tag.isEmpty() || obj.value(QStringLiteral("draft")).toBool(false))
            continue;

        ManagerReleaseInfo rel;
        rel.tagName = tag;
        rel.version = normalizeVersionString(tag);
        const QString rawTitle = obj.value(QStringLiteral("name")).toString().trimmed();
        rel.title = rawTitle.isEmpty() ? (QStringLiteral("Endstone Manager ") + tag) : rawTitle;
        rel.publishedAt = QDateTime::fromString(obj.value(QStringLiteral("published_at")).toString(), Qt::ISODate).toUTC();
        rel.prerelease = obj.value(QStringLiteral("prerelease")).toBool(false) || parseVerStruct(rel.version).isPrerelease;
        rel.kind = classifyReleaseKind(rel.version, rel.prerelease);
        rel.releaseUrl = QUrl(obj.value(QStringLiteral("html_url")).toString());
        rel.rawNotes = obj.value(QStringLiteral("body")).toString();
        rel.sanitizedNotes = sanitizeReleaseMarkdown(rel.rawNotes);
        rel.highlights = summarizeReleaseHighlights(rel.sanitizedNotes, 4);

        for (const auto &av : obj.value(QStringLiteral("assets")).toArray()) {
            const auto ao = av.toObject();
            const QString name = ao.value(QStringLiteral("name")).toString();
            const QUrl url(ao.value(QStringLiteral("browser_download_url")).toString());
            const qint64 bytes = ao.value(QStringLiteral("size")).toInteger();
            const QByteArray sha = parseDigestField(ao.value(QStringLiteral("digest")).toString());
            ReleaseAssetInfo asset{name, url, bytes, sha};
            if (name == QStringLiteral("SHA256SUMS"))
                rel.sha256SumsUrl = url;
            else if (name == QStringLiteral("EndstoneManager-%1-Windows-x64-Setup.exe").arg(rel.version))
                rel.windowsSetup = asset;
            else if (name == QStringLiteral("EndstoneManager-%1-Windows-x64-Portable.zip").arg(rel.version))
                rel.windowsPortable = asset;
            else if (name == QStringLiteral("EndstoneManager-%1-Linux-x86_64.tar.gz").arg(rel.version))
                rel.linuxTarball = asset;
            else if (name.contains(QStringLiteral("Bridge"), Qt::CaseInsensitive) && name.contains(QStringLiteral("Windows"), Qt::CaseInsensitive))
                rel.windowsBridge = asset;
            else if (name.contains(QStringLiteral("Bridge"), Qt::CaseInsensitive) && name.contains(QStringLiteral("Linux"), Qt::CaseInsensitive))
                rel.linuxBridge = asset;
        }
        out.append(std::move(rel));
    }

    std::stable_sort(out.begin(), out.end(), [](const ManagerReleaseInfo &a, const ManagerReleaseInfo &b) {
        const int cmp = compareVersions(a.version, b.version);
        if (cmp != 0)
            return cmp > 0;
        return a.publishedAt > b.publishedAt;
    });
    return out;
}

QList<UpstreamRuntimeRelease> parseEndstoneReleasesJson(const QByteArray &json, QString &error)
{
    error.clear();
    QJsonParseError perr{};
    const auto doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isArray()) {
        error = trE("Invalid Endstone GitHub releases metadata.");
        return {};
    }

    const QString platform = currentRuntimeTargetSuffix();
    QList<UpstreamRuntimeRelease> out;
    for (const auto &val : doc.array()) {
        const auto obj = val.toObject();
        const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        if (tag.isEmpty() || obj.value(QStringLiteral("draft")).toBool(false))
            continue;

        UpstreamRuntimeRelease rel;
        rel.tagName = tag;
        rel.version = normalizeVersionString(tag);
        rel.prerelease = obj.value(QStringLiteral("prerelease")).toBool(false) || parseVerStruct(rel.version).isPrerelease;
        rel.publishedAt = QDateTime::fromString(obj.value(QStringLiteral("published_at")).toString(), Qt::ISODate).toUTC();
        rel.releaseUrl = QUrl(obj.value(QStringLiteral("html_url")).toString());
        rel.releaseNotes = obj.value(QStringLiteral("body")).toString();
        rel.supportedBedrockVersion = extractBedrockSupportFromNotes(rel.releaseNotes);
        rel.source = QStringLiteral("github");

        for (const auto &av : obj.value(QStringLiteral("assets")).toArray()) {
            const auto ao = av.toObject();
            const QString name = ao.value(QStringLiteral("name")).toString();
            if (!name.contains(platform, Qt::CaseInsensitive) || !name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
                continue;
            rel.asset.name = name;
            rel.asset.downloadUrl = QUrl(ao.value(QStringLiteral("browser_download_url")).toString());
            rel.asset.sizeBytes = ao.value(QStringLiteral("size")).toInteger();
            rel.asset.sha256 = parseDigestField(ao.value(QStringLiteral("digest")).toString());
            break;
        }
        out.append(std::move(rel));
    }

    std::stable_sort(out.begin(), out.end(), [](const UpstreamRuntimeRelease &a, const UpstreamRuntimeRelease &b) {
        return compareVersions(a.version, b.version) > 0;
    });
    return out;
}

QList<UpstreamRuntimeRelease> parseEndstonePypiJson(const QByteArray &json, QString &error)
{
    error.clear();
    QJsonParseError perr{};
    const auto doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        error = trE("Invalid Endstone PyPI JSON response.");
        return {};
    }

    const auto root = doc.object();
    const QString latestVer = root.value(QStringLiteral("info")).toObject().value(QStringLiteral("version")).toString().trimmed();
    const auto releasesObj = root.value(QStringLiteral("releases")).toObject();
    if (latestVer.isEmpty() && releasesObj.isEmpty())
        return {};

#ifdef Q_OS_WIN
    const QString wheelTag = QStringLiteral("win_amd64.whl");
#else
    const QString wheelTag = QStringLiteral("x86_64.whl");
#endif

    QList<UpstreamRuntimeRelease> out;
    const auto parseFileArray = [&wheelTag](const QString &ver, const QJsonArray &files, QList<UpstreamRuntimeRelease> &dest) {
        UpstreamRuntimeRelease rel;
        rel.version = normalizeVersionString(ver);
        rel.tagName = ver;
        rel.prerelease = parseVerStruct(rel.version).isPrerelease;
        rel.source = QStringLiteral("pypi");
        rel.releaseUrl = QUrl(QStringLiteral("https://pypi.org/project/endstone/%1/").arg(ver));
        for (const auto &fv : files) {
            const auto fo = fv.toObject();
            if (fo.value(QStringLiteral("yanked")).toBool(false))
                continue;
            const QString fname = fo.value(QStringLiteral("filename")).toString();
            if (!fname.endsWith(wheelTag, Qt::CaseInsensitive))
                continue;
            if (rel.publishedAt.isNull())
                rel.publishedAt = QDateTime::fromString(fo.value(QStringLiteral("upload_time_iso_8601")).toString(), Qt::ISODate).toUTC();
            if (rel.asset.name.isEmpty() || fname.contains(QStringLiteral("cp313"))) {
                rel.asset.name = fname;
                rel.asset.downloadUrl = QUrl(fo.value(QStringLiteral("url")).toString());
                rel.asset.sizeBytes = fo.value(QStringLiteral("size")).toInteger();
                const QString hex = fo.value(QStringLiteral("digests")).toObject().value(QStringLiteral("sha256")).toString();
                rel.asset.sha256 = parseDigestField(hex);
            }
        }
        if (!rel.version.isEmpty())
            dest.append(std::move(rel));
    };

    if (!releasesObj.isEmpty()) {
        for (auto it = releasesObj.constBegin(); it != releasesObj.constEnd(); ++it)
            parseFileArray(it.key(), it.value().toArray(), out);
    } else if (!latestVer.isEmpty()) {
        parseFileArray(latestVer, root.value(QStringLiteral("urls")).toArray(), out);
    }

    std::stable_sort(out.begin(), out.end(), [](const UpstreamRuntimeRelease &a, const UpstreamRuntimeRelease &b) {
        return compareVersions(a.version, b.version) > 0;
    });
    if (out.size() > 25)
        out.resize(25);
    return out;
}

UpstreamBdsLinks parseBdsLinksJson(const QByteArray &json, QString &error)
{
    error.clear();
    UpstreamBdsLinks out;
    QJsonParseError perr{};
    const auto doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        error = trE("Invalid Microsoft BDS download links JSON.");
        return out;
    }

    const auto links = doc.object().value(QStringLiteral("result")).toObject().value(QStringLiteral("links")).toArray();
    if (links.isEmpty()) {
        error = trE("Microsoft BDS links payload contained no server download entries.");
        return out;
    }

    for (const auto &v : links) {
        const auto o = v.toObject();
        const QString dtype = o.value(QStringLiteral("downloadType")).toString();
        const QUrl url(o.value(QStringLiteral("downloadUrl")).toString());
        if (dtype == QStringLiteral("serverBedrockWindows")) {
            out.stableWindowsUrl = url;
            if (out.stableVersion.isEmpty())
                out.stableVersion = extractBdsVersionFromUrl(url);
        } else if (dtype == QStringLiteral("serverBedrockLinux")) {
            out.stableLinuxUrl = url;
            if (out.stableVersion.isEmpty())
                out.stableVersion = extractBdsVersionFromUrl(url);
        } else if (dtype == QStringLiteral("serverBedrockPreviewWindows")) {
            out.previewWindowsUrl = url;
            if (out.previewVersion.isEmpty())
                out.previewVersion = extractBdsVersionFromUrl(url);
        } else if (dtype == QStringLiteral("serverBedrockPreviewLinux")) {
            out.previewLinuxUrl = url;
            if (out.previewVersion.isEmpty())
                out.previewVersion = extractBdsVersionFromUrl(url);
        }
    }
    out.checkedAt = QDateTime::currentDateTimeUtc();
    return out;
}

QList<UpstreamRuntimeRelease> parseLeviLaminaReleasesJson(const QByteArray &json, QString &error)
{
    error.clear();
    QJsonParseError perr{};
    const auto doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isArray()) {
        error = trE("Invalid LeviLamina GitHub releases JSON.");
        return {};
    }

    QList<UpstreamRuntimeRelease> out;
    for (const auto &val : doc.array()) {
        const auto obj = val.toObject();
        const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        if (tag.isEmpty() || obj.value(QStringLiteral("draft")).toBool(false))
            continue;

        UpstreamRuntimeRelease rel;
        rel.tagName = tag;
        rel.version = normalizeVersionString(tag);
        rel.prerelease = obj.value(QStringLiteral("prerelease")).toBool(false) || parseVerStruct(rel.version).isPrerelease;
        rel.publishedAt = QDateTime::fromString(obj.value(QStringLiteral("published_at")).toString(), Qt::ISODate).toUTC();
        rel.releaseUrl = QUrl(obj.value(QStringLiteral("html_url")).toString());
        rel.releaseNotes = obj.value(QStringLiteral("body")).toString();
        rel.source = QStringLiteral("github");

        // Infer BDS major.minor from LeviLamina release notes or 26.60.x -> 1.26.60.x
        const QString fromBody = extractBedrockSupportFromNotes(rel.releaseNotes);
        if (!fromBody.isEmpty()) {
            rel.supportedBedrockVersion = fromBody;
        } else {
            const auto parts = rel.version.split('.');
            if (parts.size() >= 2 && parts[0].toInt() >= 20)
                rel.supportedBedrockVersion = QStringLiteral("1.%1.%2").arg(parts[0], parts[1]);
        }

        for (const auto &av : obj.value(QStringLiteral("assets")).toArray()) {
            const auto ao = av.toObject();
            const QString name = ao.value(QStringLiteral("name")).toString();
            if (!name.contains(QStringLiteral("server-release-windows-x64.zip"), Qt::CaseInsensitive))
                continue;
            rel.asset.name = name;
            rel.asset.downloadUrl = QUrl(ao.value(QStringLiteral("browser_download_url")).toString());
            rel.asset.sizeBytes = ao.value(QStringLiteral("size")).toInteger();
            rel.asset.sha256 = parseDigestField(ao.value(QStringLiteral("digest")).toString());
            break;
        }
        out.append(std::move(rel));
    }

    std::stable_sort(out.begin(), out.end(), [](const UpstreamRuntimeRelease &a, const UpstreamRuntimeRelease &b) {
        return compareVersions(a.version, b.version) > 0;
    });
    return out;
}

QList<UpstreamRuntimeRelease> parseOptimizerReleasesJson(const QByteArray &json, QString &error)
{
    error.clear();
    QJsonParseError perr{};
    const auto doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isArray()) {
        error = trE("Invalid Endstone Optimizer GitHub releases JSON.");
        return {};
    }

    const QString platform = currentRuntimeTargetSuffix();
    QList<UpstreamRuntimeRelease> out;
    for (const auto &val : doc.array()) {
        const auto obj = val.toObject();
        const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        if (tag.isEmpty() || obj.value(QStringLiteral("draft")).toBool(false))
            continue;

        UpstreamRuntimeRelease rel;
        rel.tagName = tag;
        rel.version = normalizeVersionString(tag);
        rel.prerelease = obj.value(QStringLiteral("prerelease")).toBool(false) || parseVerStruct(rel.version).isPrerelease;
        rel.publishedAt = QDateTime::fromString(obj.value(QStringLiteral("published_at")).toString(), Qt::ISODate).toUTC();
        rel.releaseUrl = QUrl(obj.value(QStringLiteral("html_url")).toString());
        rel.releaseNotes = obj.value(QStringLiteral("body")).toString();
        rel.supportedBedrockVersion = QStringLiteral("1.26.70");
        rel.source = QStringLiteral("github");

        for (const auto &av : obj.value(QStringLiteral("assets")).toArray()) {
            const auto ao = av.toObject();
            const QString name = ao.value(QStringLiteral("name")).toString();
            if (!name.contains(platform, Qt::CaseInsensitive) || !name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
                continue;
            rel.asset.name = name;
            rel.asset.downloadUrl = QUrl(ao.value(QStringLiteral("browser_download_url")).toString());
            rel.asset.sizeBytes = ao.value(QStringLiteral("size")).toInteger();
            rel.asset.sha256 = parseDigestField(ao.value(QStringLiteral("digest")).toString());
            break;
        }
        out.append(std::move(rel));
    }

    std::stable_sort(out.begin(), out.end(), [](const UpstreamRuntimeRelease &a, const UpstreamRuntimeRelease &b) {
        return compareVersions(a.version, b.version) > 0;
    });
    return out;
}

const ManagerReleaseInfo *selectTargetManagerRelease(
    const QList<ManagerReleaseInfo> &releases,
    const QString &installedVersion,
    UpdateChannel channel,
    bool allowDowngrade)
{
    const ManagerReleaseInfo *best = nullptr;
    for (const auto &r : releases) {
        if (r.draft)
            continue;
        if (channel == UpdateChannel::Stable && r.prerelease)
            continue;
        if (!best || compareVersions(r.version, best->version) > 0)
            best = &r;
    }
    if (!best)
        return nullptr;
    if (!allowDowngrade && !installedVersion.isEmpty() && compareVersions(best->version, installedVersion) <= 0)
        return nullptr;
    return best;
}

QList<ManagerReleaseInfo> releasesBetween(
    const QString &installedVersion,
    const QString &targetVersion,
    const QList<ManagerReleaseInfo> &releases,
    bool includePrereleases)
{
    QList<ManagerReleaseInfo> out;
    for (const auto &r : releases) {
        if (!includePrereleases && r.prerelease)
            continue;
        const bool afterInstalled = installedVersion.isEmpty() || compareVersions(r.version, installedVersion) > 0;
        const bool atOrBeforeTarget = targetVersion.isEmpty() || compareVersions(r.version, targetVersion) <= 0;
        if (afterInstalled && atOrBeforeTarget)
            out.append(r);
    }
    return out;
}

RuntimeCompatibilityReport resolveRuntimeCompatibility(
    const ServerDefinition &server,
    const UpstreamSnapshot &snapshot,
    UpdateChannel channel)
{
    RuntimeCompatibilityReport rep;
    const bool allowPre = (channel == UpdateChannel::Preview);
    const auto recommended = ServerInstaller::recommendedRelease();

    rep.isLeviLamina = !server.leviLamina.isEmpty();
    rep.installedLoaderVersion = rep.isLeviLamina ? server.leviLamina : server.endstone;
    rep.installedBedrockVersion = server.minecraft;

    const auto pickLatest = [allowPre](const QList<UpstreamRuntimeRelease> &list) -> const UpstreamRuntimeRelease * {
        for (const auto &r : list) {
            if (!allowPre && r.prerelease)
                continue;
            return &r;
        }
        return nullptr;
    };

    const QString upstreamBdsRaw = allowPre && !snapshot.bdsLinks.previewVersion.isEmpty()
        ? snapshot.bdsLinks.previewVersion
        : snapshot.bdsLinks.stableVersion;
    rep.latestUpstreamBedrock = upstreamBdsRaw;

    if (rep.isLeviLamina) {
        rep.latestVerifiedLoader = QStringLiteral("26.60.14");
        rep.latestVerifiedBedrock = QStringLiteral("1.26.60.6");
        const auto *latestLl = pickLatest(snapshot.leviLaminaReleases);
        rep.latestUpstreamLoader = latestLl ? latestLl->version : QString{};
        rep.latestCompatibleLoader = latestLl ? latestLl->version : rep.latestVerifiedLoader;
        rep.latestCompatibleBedrock = (latestLl && !latestLl->supportedBedrockVersion.isEmpty())
            ? latestLl->supportedBedrockVersion : rep.latestVerifiedBedrock;

        if (!snapshot.leviLaminaState.checked) {
            rep.loaderStatus = server.leviLamina.isEmpty() ? UpdateStatus::NotInstalled : UpdateStatus::VersionUnknown;
        } else if (!snapshot.leviLaminaState.ok) {
            rep.loaderStatus = UpdateStatus::Offline;
        } else if (server.leviLamina.isEmpty()) {
            rep.loaderStatus = UpdateStatus::NotInstalled;
        } else if (!rep.latestUpstreamLoader.isEmpty() && compareVersions(server.leviLamina, rep.latestUpstreamLoader) < 0) {
            rep.loaderStatus = UpdateStatus::UpdateAvailable;
        } else {
            rep.loaderStatus = UpdateStatus::UpToDate;
        }

        if (!snapshot.bdsState.checked) {
            rep.bedrockStatus = server.minecraft.isEmpty() ? UpdateStatus::VersionUnknown : UpdateStatus::VersionUnknown;
        } else if (!snapshot.bdsState.ok) {
            rep.bedrockStatus = UpdateStatus::Offline;
        } else if (!rep.latestUpstreamBedrock.isEmpty()) {
            const bool bdsCompatibleWithLl = bedrockVersionsMatch(rep.latestUpstreamBedrock, rep.latestCompatibleBedrock);
            if (!bdsCompatibleWithLl) {
                rep.upstreamBedrockBlocked = true;
                rep.bedrockStatus = (!server.minecraft.isEmpty() && compareVersions(server.minecraft, rep.latestCompatibleBedrock) < 0)
                    ? UpdateStatus::UpdateAvailable
                    : UpdateStatus::IncompatibleUpdate;
                rep.findings.append(trE("Upstream BDS %1 does not match the latest LeviLamina target (%2); upgrading BDS alone would break native LeviLamina hooks.")
                    .arg(rep.latestUpstreamBedrock, rep.latestCompatibleBedrock));
            } else if (!server.minecraft.isEmpty() && compareVersions(server.minecraft, rep.latestUpstreamBedrock) < 0) {
                rep.bedrockStatus = UpdateStatus::UpdateAvailable;
            } else {
                rep.bedrockStatus = UpdateStatus::UpToDate;
            }
        }
#ifndef Q_OS_WIN
        rep.findings.append(trE("LeviLamina native runtime is Windows x64 only; Linux servers cannot run LeviLamina natively."));
#endif
        rep.summary = rep.findings.isEmpty()
            ? trE("LeviLamina runtime pairing reviewed.")
            : rep.findings.first();
        return rep;
    }

    // Endstone path
    rep.latestVerifiedLoader = recommended.version;
    rep.latestVerifiedBedrock = normalizeBedrockDisplay(recommended.minecraft);
    const auto *latestEs = pickLatest(snapshot.endstoneReleases);
    rep.latestUpstreamLoader = latestEs ? latestEs->version : QString{};

    rep.latestCompatibleLoader = rep.latestVerifiedLoader;
    rep.latestCompatibleBedrock = rep.latestVerifiedBedrock;
    for (const auto &release : snapshot.endstoneReleases) {
        if ((!allowPre && release.prerelease) || release.supportedBedrockVersion.isEmpty())
            continue;
        rep.latestCompatibleLoader = release.version;
        rep.latestCompatibleBedrock = release.supportedBedrockVersion;
        break;
    }

    if (!snapshot.endstoneState.checked) {
        rep.loaderStatus = server.endstone.isEmpty() ? UpdateStatus::NotInstalled : UpdateStatus::VersionUnknown;
    } else if (!snapshot.endstoneState.ok) {
        rep.loaderStatus = UpdateStatus::Offline;
    } else if (server.endstone.isEmpty()) {
        rep.loaderStatus = UpdateStatus::NotInstalled;
    } else if (!rep.latestCompatibleLoader.isEmpty() && compareVersions(server.endstone, rep.latestCompatibleLoader) < 0) {
        rep.loaderStatus = UpdateStatus::UpdateAvailable;
    } else {
        rep.loaderStatus = UpdateStatus::UpToDate;
    }

    if (!snapshot.bdsState.checked) {
        rep.bedrockStatus = UpdateStatus::VersionUnknown;
    } else if (!snapshot.bdsState.ok) {
        rep.bedrockStatus = UpdateStatus::Offline;
    } else if (!rep.latestUpstreamBedrock.isEmpty()) {
        const bool upstreamMatchesCompatibleEs = bedrockVersionsMatch(rep.latestUpstreamBedrock, rep.latestCompatibleBedrock);
        if (upstreamMatchesCompatibleEs) {
            rep.latestCompatibleBedrock = rep.latestUpstreamBedrock;
            if (!server.minecraft.isEmpty() && compareVersions(server.minecraft, rep.latestUpstreamBedrock) < 0)
                rep.bedrockStatus = UpdateStatus::UpdateAvailable;
            else
                rep.bedrockStatus = UpdateStatus::UpToDate;
        } else {
            // Microsoft published a newer BDS (e.g., 1.26.71.1) before Endstone supports it!
            rep.upstreamBedrockBlocked = true;
            const bool canStepUpToPairedCompat = !server.minecraft.isEmpty()
                && compareVersions(server.minecraft, rep.latestCompatibleBedrock) < 0;
            rep.bedrockStatus = canStepUpToPairedCompat ? UpdateStatus::UpdateAvailable : UpdateStatus::IncompatibleUpdate;
            rep.findings.append(trE("Microsoft published BDS %1, while newest Endstone (%2) supports BDS %3. Direct BDS upgrade to %1 is blocked to prevent breaking Endstone.")
                .arg(rep.latestUpstreamBedrock, rep.latestCompatibleLoader, rep.latestCompatibleBedrock));
        }
    }

    // Detect paired upgrade need: upgrading Endstone or BDS together
    const bool loaderBehindCompat = !server.endstone.isEmpty() && !rep.latestCompatibleLoader.isEmpty()
        && compareVersions(server.endstone, rep.latestCompatibleLoader) < 0;
    const bool bdsBehindCompat = !server.minecraft.isEmpty() && !rep.latestCompatibleBedrock.isEmpty()
        && compareVersions(server.minecraft, rep.latestCompatibleBedrock) < 0
        && !bedrockVersionsMatch(server.minecraft, rep.latestCompatibleBedrock);
    if (loaderBehindCompat || bdsBehindCompat) {
        rep.pairedUpdateRequired = (loaderBehindCompat && bdsBehindCompat)
            || (!server.minecraft.isEmpty() && !bedrockVersionsMatch(server.minecraft, rep.latestCompatibleBedrock));
    }

    // Companion check
    const auto comp = inspectCompanion(server);
    if (comp == CompanionInstallation::Missing)
        rep.companionStatus = UpdateStatus::NotInstalled;
    else if (comp == CompanionInstallation::Verified)
        rep.companionStatus = UpdateStatus::UpToDate;
    else
        rep.companionStatus = UpdateStatus::UpdateAvailable;

    // Optimizer check
    const bool optPresent = optimizerBinaryPresent(server);
    const bool optCompat = optimizerRuntimeSupported(server);
    if (!optCompat)
        rep.optimizerStatus = optPresent ? UpdateStatus::IncompatibleUpdate : UpdateStatus::NotInstalled;
    else if (!optPresent)
        rep.optimizerStatus = UpdateStatus::NotInstalled;
    else if (!snapshot.optimizerState.checked)
        rep.optimizerStatus = UpdateStatus::VersionUnknown;
    else if (!snapshot.optimizerState.ok)
        rep.optimizerStatus = UpdateStatus::Offline;
    else {
        const auto *latestOpt = pickLatest(snapshot.optimizerReleases);
        if (latestOpt && compareVersions(QStringLiteral("1.2.1"), latestOpt->version) < 0)
            rep.optimizerStatus = UpdateStatus::UpdateAvailable;
        else
            rep.optimizerStatus = UpdateStatus::UpToDate;
    }

    // Plugin impact scan (check native binary plugins that pin Endstone C++ ABI)
    if (!server.directory.isEmpty()) {
        const auto plugins = content::installedPlugins(server, {});
        for (const auto &p : plugins) {
            if (p.type.contains(QStringLiteral("C++"), Qt::CaseInsensitive)
                || p.path.endsWith(QStringLiteral(".dll"), Qt::CaseInsensitive)
                || p.path.endsWith(QStringLiteral(".so"), Qt::CaseInsensitive)) {
                rep.affectedPlugins.append(p.name);
            }
        }
        if (!rep.affectedPlugins.isEmpty() && loaderBehindCompat) {
            rep.findings.append(trE("Native binary plugins (%1) should be verified alongside an Endstone runtime upgrade.")
                .arg(rep.affectedPlugins.join(QStringLiteral(", "))));
        }
    }

    if (bdsBehindCompat) {
        rep.worldFormatUpgradeWarning = true;
        rep.findings.append(trE("Upgrading BDS may upgrade world database format; reverting later requires restoring the pre-update world backup."));
    }

    rep.summary = rep.findings.isEmpty()
        ? trE("Endstone, BDS, Companion, and Optimizer compatibility verified.")
        : rep.findings.join(QStringLiteral(" "));
    return rep;
}

QList<UpdateEntry> buildServerUpdateEntries(
    const ServerDefinition &server,
    const UpstreamSnapshot &snapshot,
    UpdateChannel channel,
    const QList<LipInstalledPackage> &lipPackages)
{
    QList<UpdateEntry> entries = inspectServerUpdates(server, lipPackages);
    const auto compReport = resolveRuntimeCompatibility(server, snapshot, channel);
    const QString installedMgr = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral(ENDSTONE_VERSION) : QCoreApplication::applicationVersion();
    const bool allowPre = (channel == UpdateChannel::Preview);

    const auto findFirstMgr = [&](bool includePre) -> const ManagerReleaseInfo * {
        for (const auto &r : snapshot.managerReleases) {
            if (!includePre && r.prerelease)
                continue;
            return &r;
        }
        return nullptr;
    };
    const ManagerReleaseInfo *latestMgrUpstream = findFirstMgr(allowPre);
    const ManagerReleaseInfo *targetMgr = selectTargetManagerRelease(snapshot.managerReleases, installedMgr, channel);

    const auto pickLatestRuntime = [&](const QList<UpstreamRuntimeRelease> &list) -> const UpstreamRuntimeRelease * {
        for (const auto &r : list) {
            if (!allowPre && r.prerelease)
                continue;
            return &r;
        }
        return nullptr;
    };

    for (auto &e : entries) {
        e.serverId = server.id;
        e.serverName = server.name;
        switch (e.category) {
        case UpdateCategory::EndstoneManager: {
            e.lastChecked = snapshot.managerState.checkedAt;
            e.latestVerifiedVersion = installedMgr;
            if (!snapshot.managerState.checked) {
                e.status = UpdateStatus::VersionUnknown;
                e.availableVersion = trE("Unchecked");
                e.statusReason = trE("Click Check for All Updates to query GitHub Releases.");
            } else if (!snapshot.managerState.ok && snapshot.managerReleases.isEmpty()) {
                e.status = UpdateStatus::Offline;
                e.availableVersion = trE("Unavailable");
                e.statusReason = snapshot.managerState.error;
            } else if (targetMgr) {
                e.latestUpstreamVersion = latestMgrUpstream ? latestMgrUpstream->version : targetMgr->version;
                e.latestCompatibleVersion = targetMgr->version;
                e.availableVersion = targetMgr->version;
                e.updateAvailable = true;
                e.status = UpdateStatus::UpdateAvailable;
                e.prerelease = targetMgr->prerelease;
                e.releaseDate = targetMgr->publishedAt.isValid() ? targetMgr->publishedAt.toString(QStringLiteral("yyyy-MM-dd")) : QString{};
                e.releaseUrl = targetMgr->releaseUrl;
                e.releaseNotesMarkdown = targetMgr->sanitizedNotes;
                if (!targetMgr->highlights.isEmpty())
                    e.changelogSummary = targetMgr->highlights.join(QStringLiteral(" · "));
                e.checksumUrl = targetMgr->sha256SumsUrl;
#ifdef Q_OS_WIN
                const auto &primaryAsset = targetMgr->windowsSetup.downloadUrl.isValid()
                    ? targetMgr->windowsSetup : targetMgr->windowsPortable;
#else
                const auto &primaryAsset = targetMgr->linuxTarball;
#endif
                e.assetName = primaryAsset.name;
                e.assetUrl = primaryAsset.downloadUrl;
                e.downloadBytes = primaryAsset.sizeBytes;
                e.expectedSha256 = primaryAsset.sha256;
                if (e.expectedSha256.isEmpty() && snapshot.managerSha256Sums.contains(e.assetName))
                    e.expectedSha256 = snapshot.managerSha256Sums.value(e.assetName);
                e.checksumAvailable = !e.expectedSha256.isEmpty() || targetMgr->sha256SumsUrl.isValid();
                e.statusReason = trE("New official Endstone Manager %1 available.").arg(targetMgr->tagName);
            } else if (latestMgrUpstream) {
                e.latestUpstreamVersion = latestMgrUpstream->version;
                e.latestCompatibleVersion = latestMgrUpstream->version;
                e.availableVersion = latestMgrUpstream->version;
                e.updateAvailable = false;
                e.status = UpdateStatus::UpToDate;
                e.releaseDate = latestMgrUpstream->publishedAt.isValid() ? latestMgrUpstream->publishedAt.toString(QStringLiteral("yyyy-MM-dd")) : QString{};
                e.releaseUrl = latestMgrUpstream->releaseUrl;
                e.releaseNotesMarkdown = latestMgrUpstream->sanitizedNotes;
                if (!latestMgrUpstream->highlights.isEmpty())
                    e.changelogSummary = latestMgrUpstream->highlights.join(QStringLiteral(" · "));
                e.statusReason = trE("Installed Manager matches the latest %1 release.").arg(allowPre ? trE("preview") : trE("stable"));
            }
            break;
        }
        case UpdateCategory::BedrockServer: {
            e.lastChecked = snapshot.bdsState.checkedAt;
            e.latestUpstreamVersion = compReport.latestUpstreamBedrock;
            e.latestCompatibleVersion = compReport.latestCompatibleBedrock;
            e.latestVerifiedVersion = compReport.latestVerifiedBedrock;
            e.status = compReport.bedrockStatus;
            e.availableVersion = !compReport.latestCompatibleBedrock.isEmpty()
                ? compReport.latestCompatibleBedrock
                : (compReport.latestUpstreamBedrock.isEmpty() ? e.latestVerifiedVersion : compReport.latestUpstreamBedrock);
            e.updateAvailable = (e.status == UpdateStatus::UpdateAvailable);
            if (!snapshot.bdsState.checked) {
                e.statusReason = trE("Check upstream to compare installed BDS with official Microsoft downloads.");
            } else if (!snapshot.bdsState.ok) {
                e.statusReason = snapshot.bdsState.error;
            } else if (compReport.upstreamBedrockBlocked) {
                e.statusReason = compReport.findings.isEmpty()
                    ? trE("Newest upstream BDS (%1) awaits loader support.").arg(compReport.latestUpstreamBedrock)
                    : compReport.findings.first();
            } else if (e.updateAvailable) {
                e.statusReason = trE("Compatible Bedrock update %1 available.").arg(compReport.latestCompatibleBedrock);
            } else {
                e.statusReason = trE("BDS matches latest compatible version.");
            }
            e.releaseUrl = QUrl(QStringLiteral("https://www.minecraft.net/en-us/download/server/bedrock"));
#ifdef Q_OS_WIN
            e.assetUrl = allowPre && snapshot.bdsLinks.previewWindowsUrl.isValid()
                ? snapshot.bdsLinks.previewWindowsUrl : snapshot.bdsLinks.stableWindowsUrl;
#else
            e.assetUrl = allowPre && snapshot.bdsLinks.previewLinuxUrl.isValid()
                ? snapshot.bdsLinks.previewLinuxUrl : snapshot.bdsLinks.stableLinuxUrl;
#endif
            break;
        }
        case UpdateCategory::EndstoneRuntime: {
            e.lastChecked = snapshot.endstoneState.checkedAt;
            const auto *latest = pickLatestRuntime(snapshot.endstoneReleases);
            e.latestUpstreamVersion = compReport.latestUpstreamLoader;
            e.latestCompatibleVersion = compReport.latestCompatibleLoader;
            e.latestVerifiedVersion = compReport.latestVerifiedLoader;
            e.status = compReport.loaderStatus;
            e.availableVersion = !compReport.latestCompatibleLoader.isEmpty()
                ? compReport.latestCompatibleLoader : e.latestVerifiedVersion;
            e.updateAvailable = (e.status == UpdateStatus::UpdateAvailable);
            if (latest) {
                e.releaseDate = latest->publishedAt.isValid() ? latest->publishedAt.toString(QStringLiteral("yyyy-MM-dd")) : QString{};
                e.releaseUrl = latest->releaseUrl;
                e.assetName = latest->asset.name;
                e.assetUrl = latest->asset.downloadUrl;
                e.downloadBytes = latest->asset.sizeBytes;
                e.expectedSha256 = latest->asset.sha256;
                e.releaseNotesMarkdown = sanitizeReleaseMarkdown(latest->releaseNotes);
            }
            e.statusReason = !snapshot.endstoneState.checked
                ? trE("Check Endstone upstream to compare with installed version.")
                : (!snapshot.endstoneState.ok ? snapshot.endstoneState.error : compReport.summary);
            break;
        }
        case UpdateCategory::LeviLaminaRuntime: {
            e.lastChecked = snapshot.leviLaminaState.checkedAt;
            const auto *latest = pickLatestRuntime(snapshot.leviLaminaReleases);
            e.latestUpstreamVersion = compReport.latestUpstreamLoader;
            e.latestCompatibleVersion = compReport.latestCompatibleLoader;
            e.latestVerifiedVersion = compReport.latestVerifiedLoader;
            e.status = compReport.loaderStatus;
            e.availableVersion = !compReport.latestCompatibleLoader.isEmpty()
                ? compReport.latestCompatibleLoader : e.latestVerifiedVersion;
            e.updateAvailable = (e.status == UpdateStatus::UpdateAvailable);
            if (latest) {
                e.releaseDate = latest->publishedAt.isValid() ? latest->publishedAt.toString(QStringLiteral("yyyy-MM-dd")) : QString{};
                e.releaseUrl = latest->releaseUrl;
                e.assetName = latest->asset.name;
                e.assetUrl = latest->asset.downloadUrl;
                e.downloadBytes = latest->asset.sizeBytes;
                e.expectedSha256 = latest->asset.sha256;
                e.releaseNotesMarkdown = sanitizeReleaseMarkdown(latest->releaseNotes);
            }
            e.statusReason = !snapshot.leviLaminaState.checked
                ? trE("Check LeviLamina releases for upstream updates.")
                : (!snapshot.leviLaminaState.ok ? snapshot.leviLaminaState.error : compReport.summary);
            break;
        }
        case UpdateCategory::CompanionPackage: {
            e.status = compReport.companionStatus;
            if (latestMgrUpstream) {
#ifdef Q_OS_WIN
                const auto &ba = latestMgrUpstream->windowsBridge;
#else
                const auto &ba = latestMgrUpstream->linuxBridge;
#endif
                e.assetName = ba.name;
                e.assetUrl = ba.downloadUrl;
                e.downloadBytes = ba.sizeBytes;
                e.expectedSha256 = ba.sha256;
                if (e.expectedSha256.isEmpty() && snapshot.managerSha256Sums.contains(e.assetName))
                    e.expectedSha256 = snapshot.managerSha256Sums.value(e.assetName);
                e.releaseUrl = latestMgrUpstream->releaseUrl;
            }
            e.statusReason = trE("Bundled native companion built for Endstone SDK %1.").arg(QString::fromLatin1(companionSdk));
            break;
        }
        case UpdateCategory::EndstoneOptimizer: {
            e.lastChecked = snapshot.optimizerState.checkedAt;
            const auto *latest = pickLatestRuntime(snapshot.optimizerReleases);
            e.latestVerifiedVersion = QStringLiteral("1.2.1");
            e.latestUpstreamVersion = latest ? latest->version : QString{};
            e.latestCompatibleVersion = optimizerRuntimeSupported(server) ? QStringLiteral("1.2.1") : QString{};
            e.status = compReport.optimizerStatus;
            e.availableVersion = latest ? latest->version : QStringLiteral("1.2.1");
            if (latest) {
                e.releaseDate = latest->publishedAt.isValid() ? latest->publishedAt.toString(QStringLiteral("yyyy-MM-dd")) : QString{};
                e.releaseUrl = latest->releaseUrl;
                e.assetName = latest->asset.name;
                e.assetUrl = latest->asset.downloadUrl;
                e.downloadBytes = latest->asset.sizeBytes;
                e.expectedSha256 = latest->asset.sha256;
                e.releaseNotesMarkdown = sanitizeReleaseMarkdown(latest->releaseNotes);
            }
            e.updateAvailable = optimizerRuntimeSupported(server) && (!optimizerBinaryPresent(server)
                || (latest && compareVersions(QStringLiteral("1.2.1"), latest->version) < 0));
            e.statusReason = optimizerRuntimeSupported(server)
                ? trE("Compatible with Endstone 0.11.17 / 0.11.18.")
                : trE("Requires Endstone 0.11.17 or 0.11.18.");
            break;
        }
        case UpdateCategory::Plugin: {
            const QString key = e.itemName.toLower();
            QString matchKey;
            if (key.contains(QStringLiteral("endkeep"))) matchKey = QStringLiteral("endkeep");
            else if (key.contains(QStringLiteral("endweave"))) matchKey = QStringLiteral("endweave");
            if (!matchKey.isEmpty() && snapshot.pluginReleases.contains(matchKey)) {
                const auto &rel = snapshot.pluginReleases.value(matchKey);
                e.availableVersion = rel.version;
                e.releaseUrl = rel.releaseUrl;
                e.releaseDate = rel.publishedAt.isValid() ? rel.publishedAt.toString(QStringLiteral("yyyy-MM-dd")) : QString{};
                e.releaseNotesMarkdown = sanitizeReleaseMarkdown(rel.releaseNotes);
                e.lastChecked = snapshot.optimizerState.checkedAt;
                if (!e.installedVersion.isEmpty() && e.installedVersion != trE("Unknown")) {
                    const int cmp = compareVersions(e.installedVersion, rel.version);
                    e.updateAvailable = (cmp < 0);
                    e.status = cmp < 0 ? UpdateStatus::UpdateAvailable : UpdateStatus::UpToDate;
                    e.statusReason = cmp < 0
                        ? trE("Newer GitHub release v%1 is available.").arg(rel.version)
                        : trE("Up to date with latest GitHub release.");
                } else {
                    e.status = UpdateStatus::VersionUnknown;
                }
            }
            break;
        }
        default:
            break;
        }
    }

    return entries;
}

UpdatePreferences UpdatePreferences::load()
{
    QSettings s;
    UpdatePreferences p;
    p.autoCheck = s.value(QStringLiteral("updates/autoCheck"), s.value(QStringLiteral("updates/automatic"), true)).toBool();
    p.intervalHours = qBound(1, s.value(QStringLiteral("updates/intervalHours"), 24).toInt(), 720);
    const QString ch = s.value(QStringLiteral("updates/channel")).toString().trimmed().toLower();
    if (ch == QStringLiteral("preview"))
        p.channel = UpdateChannel::Preview;
    else if (ch == QStringLiteral("stable"))
        p.channel = UpdateChannel::Stable;
    else
        p.channel = s.value(QStringLiteral("updates/preview"), false).toBool() ? UpdateChannel::Preview : UpdateChannel::Stable;
    p.notifications = s.value(QStringLiteral("updates/notifications"), true).toBool();
    p.autoDownload = s.value(QStringLiteral("updates/autoDownload"), false).toBool();
    p.autoInstall = s.value(QStringLiteral("updates/autoInstall"), false).toBool();
    p.showWhatsNew = s.value(QStringLiteral("updates/showWhatsNew"), true).toBool();
    p.lastSeenVersion = s.value(QStringLiteral("updates/lastSeenVersion")).toString();
    p.dismissedVersion = s.value(QStringLiteral("updates/dismissedVersion")).toString();
    p.cacheLimitMiB = qBound(64, s.value(QStringLiteral("updates/cacheLimitMiB"), 512).toInt(), 4096);
    const QString checkedIso = s.value(QStringLiteral("updates/lastCheckUtc")).toString();
    if (!checkedIso.isEmpty())
        p.lastCheckUtc = QDateTime::fromString(checkedIso, Qt::ISODate).toUTC();
    return p;
}

void UpdatePreferences::save() const
{
    QSettings s;
    s.setValue(QStringLiteral("updates/autoCheck"), autoCheck);
    s.setValue(QStringLiteral("updates/automatic"), autoCheck);
    s.setValue(QStringLiteral("updates/intervalHours"), intervalHours);
    const bool isPreview = (channel == UpdateChannel::Preview);
    s.setValue(QStringLiteral("updates/channel"), isPreview ? QStringLiteral("preview") : QStringLiteral("stable"));
    s.setValue(QStringLiteral("updates/preview"), isPreview);
    s.setValue(QStringLiteral("updates/notifications"), notifications);
    s.setValue(QStringLiteral("updates/autoDownload"), autoDownload);
    s.setValue(QStringLiteral("updates/autoInstall"), autoInstall);
    s.setValue(QStringLiteral("updates/showWhatsNew"), showWhatsNew);
    s.setValue(QStringLiteral("updates/lastSeenVersion"), lastSeenVersion);
    s.setValue(QStringLiteral("updates/dismissedVersion"), dismissedVersion);
    s.setValue(QStringLiteral("updates/cacheLimitMiB"), cacheLimitMiB);
    if (lastCheckUtc.isValid())
        s.setValue(QStringLiteral("updates/lastCheckUtc"), lastCheckUtc.toUTC().toString(Qt::ISODate));
}

UpdateHistoryStore::UpdateHistoryStore(QString filePath)
    : filePath_(filePath.isEmpty() ? defaultHistoryPath() : std::move(filePath))
{}

QList<UpdateHistoryEntry> UpdateHistoryStore::entries() const
{
    QList<UpdateHistoryEntry> out;
    const QByteArray bytes = content::boundedRead(filePath_, maxHistoryFileBytes);
    if (bytes.isEmpty())
        return out;
    const auto arr = QJsonDocument::fromJson(bytes).array();
    for (const auto &v : arr) {
        const auto o = v.toObject();
        UpdateHistoryEntry e;
        e.id = o.value(QStringLiteral("id")).toString();
        e.component = o.value(QStringLiteral("component")).toString();
        e.serverId = o.value(QStringLiteral("serverId")).toString();
        e.serverName = o.value(QStringLiteral("serverName")).toString();
        e.previousVersion = o.value(QStringLiteral("previousVersion")).toString();
        e.newVersion = o.value(QStringLiteral("newVersion")).toString();
        e.timestampUtc = QDateTime::fromString(o.value(QStringLiteral("timestampUtc")).toString(), Qt::ISODate).toUTC();
        e.result = o.value(QStringLiteral("result")).toString();
        e.backupId = o.value(QStringLiteral("backupId")).toString();
        e.rollbackStatus = o.value(QStringLiteral("rollbackStatus")).toString();
        e.detail = o.value(QStringLiteral("detail")).toString();
        out.append(std::move(e));
    }
    return out;
}

void UpdateHistoryStore::append(UpdateHistoryEntry entry)
{
    if (entry.id.isEmpty())
        entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!entry.timestampUtc.isValid())
        entry.timestampUtc = QDateTime::currentDateTimeUtc();
    entry.detail = net::redactCredentials(entry.detail);

    QList<UpdateHistoryEntry> list = entries();
    list.prepend(std::move(entry));
    while (list.size() > 200)
        list.removeLast();

    QJsonArray arr;
    for (const auto &e : list) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), e.id);
        o.insert(QStringLiteral("component"), e.component);
        o.insert(QStringLiteral("serverId"), e.serverId);
        o.insert(QStringLiteral("serverName"), e.serverName);
        o.insert(QStringLiteral("previousVersion"), e.previousVersion);
        o.insert(QStringLiteral("newVersion"), e.newVersion);
        o.insert(QStringLiteral("timestampUtc"), e.timestampUtc.toString(Qt::ISODate));
        o.insert(QStringLiteral("result"), e.result);
        o.insert(QStringLiteral("backupId"), e.backupId);
        o.insert(QStringLiteral("rollbackStatus"), e.rollbackStatus);
        o.insert(QStringLiteral("detail"), e.detail);
        arr.append(o);
    }
    QDir().mkpath(QFileInfo(filePath_).absolutePath());
    content::saveBytes(filePath_, QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void UpdateHistoryStore::clear()
{
    QFile::remove(filePath_);
}

UpdateEngine::UpdateEngine(QString cacheDirectory, QObject *parent)
    : QObject(parent), cacheDir_(cacheDirectory.isEmpty() ? defaultCacheDir() : std::move(cacheDirectory))
{
    network_ = new QNetworkAccessManager(this);
}

void UpdateEngine::setHttpTransport(net::AsyncHttpTransport transport)
{
    customTransport_ = std::move(transport);
}

void UpdateEngine::defaultHttpGet(const net::HttpRequest &req, QObject *owner, net::HttpCallback done)
{
    if (!isTrustedUpdateUrl(req.url)) {
        net::HttpResponse bad;
        bad.error = trE("Blocked non-official update URL.");
        done(bad);
        return;
    }

    QNetworkRequest netReq(req.url);
    netReq.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("EndstoneManager/") + QStringLiteral(ENDSTONE_VERSION));
    netReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    netReq.setTransferTimeout(req.timeoutMs);
    for (const auto &hdr : req.headers)
        netReq.setRawHeader(hdr.first, hdr.second);

    auto *reply = network_->get(netReq);
    const QPointer<QObject> guard(owner);
    connect(reply, &QNetworkReply::finished, this, [reply, guard, done = std::move(done)]() mutable {
        net::HttpResponse resp;
        resp.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        resp.finalUrl = reply->url();
        resp.networkTimeout = reply->error() == QNetworkReply::TimeoutError
            || reply->error() == QNetworkReply::OperationCanceledError;
        if (!resp.finalUrl.isEmpty() && !isTrustedUpdateUrl(resp.finalUrl)) {
            resp.error = trE("Update request redirected outside approved hosts.");
            resp.statusCode = 0;
        } else if (reply->error() != QNetworkReply::NoError) {
            resp.error = net::redactCredentials(reply->errorString());
        } else {
            const QByteArray body = reply->read(maxUpdateMetadataBytes + 1);
            if (body.size() > maxUpdateMetadataBytes) {
                resp.error = trE("Update metadata exceeded safety size limit.");
                resp.statusCode = 0;
            } else {
                resp.body = body;
            }
        }
        reply->deleteLater();
        if (guard)
            done(resp);
    });
}

bool UpdateEngine::loadCache()
{
    const QString path = QDir(cacheDir_).filePath(QStringLiteral("updates-cache.json"));
    const QByteArray bytes = content::boundedRead(path, maxUpdateMetadataBytes);
    if (bytes.isEmpty())
        return false;
    QJsonParseError perr{};
    const auto doc = QJsonDocument::fromJson(bytes, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject())
        return false;

    const auto root = doc.object();
    QString err;
    if (root.contains(QStringLiteral("managerRaw"))) {
        snapshot_.managerReleases = parseManagerReleasesJson(QByteArray::fromBase64(root.value(QStringLiteral("managerRaw")).toString().toLatin1()), err);
        snapshot_.managerState.checked = !snapshot_.managerReleases.isEmpty();
        snapshot_.managerState.ok = !snapshot_.managerReleases.isEmpty();
        snapshot_.managerState.fromCache = true;
    }
    if (root.contains(QStringLiteral("endstoneRaw"))) {
        snapshot_.endstoneReleases = parseEndstoneReleasesJson(QByteArray::fromBase64(root.value(QStringLiteral("endstoneRaw")).toString().toLatin1()), err);
        snapshot_.endstoneState.checked = !snapshot_.endstoneReleases.isEmpty();
        snapshot_.endstoneState.ok = !snapshot_.endstoneReleases.isEmpty();
        snapshot_.endstoneState.fromCache = true;
    }
    if (root.contains(QStringLiteral("bdsRaw"))) {
        snapshot_.bdsLinks = parseBdsLinksJson(QByteArray::fromBase64(root.value(QStringLiteral("bdsRaw")).toString().toLatin1()), err);
        snapshot_.bdsState.checked = !snapshot_.bdsLinks.stableVersion.isEmpty();
        snapshot_.bdsState.ok = snapshot_.bdsState.checked;
        snapshot_.bdsState.fromCache = true;
    }
    if (root.contains(QStringLiteral("leviLaminaRaw"))) {
        snapshot_.leviLaminaReleases = parseLeviLaminaReleasesJson(QByteArray::fromBase64(root.value(QStringLiteral("leviLaminaRaw")).toString().toLatin1()), err);
        snapshot_.leviLaminaState.checked = !snapshot_.leviLaminaReleases.isEmpty();
        snapshot_.leviLaminaState.ok = snapshot_.leviLaminaState.checked;
        snapshot_.leviLaminaState.fromCache = true;
    }
    if (root.contains(QStringLiteral("optimizerRaw"))) {
        snapshot_.optimizerReleases = parseOptimizerReleasesJson(QByteArray::fromBase64(root.value(QStringLiteral("optimizerRaw")).toString().toLatin1()), err);
        snapshot_.optimizerState.checked = !snapshot_.optimizerReleases.isEmpty();
        snapshot_.optimizerState.ok = snapshot_.optimizerState.checked;
        snapshot_.optimizerState.fromCache = true;
    }
    snapshot_.lastCompletedCheck = QDateTime::fromString(root.value(QStringLiteral("checkedAt")).toString(), Qt::ISODate).toUTC();
    return snapshot_.managerState.ok || snapshot_.endstoneState.ok || snapshot_.bdsState.ok;
}

void UpdateEngine::saveCache() const
{
    QJsonObject root;
    root.insert(QStringLiteral("checkedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    if (const QString p = QDir(cacheDir_).filePath(QStringLiteral("manager-releases.json")); QFile::exists(p))
        root.insert(QStringLiteral("managerRaw"), QString::fromLatin1(content::boundedRead(p, maxUpdateMetadataBytes).toBase64()));
    if (const QString p = QDir(cacheDir_).filePath(QStringLiteral("endstone-releases.json")); QFile::exists(p))
        root.insert(QStringLiteral("endstoneRaw"), QString::fromLatin1(content::boundedRead(p, maxUpdateMetadataBytes).toBase64()));
    if (const QString p = QDir(cacheDir_).filePath(QStringLiteral("bds-links.json")); QFile::exists(p))
        root.insert(QStringLiteral("bdsRaw"), QString::fromLatin1(content::boundedRead(p, maxUpdateMetadataBytes).toBase64()));
    if (const QString p = QDir(cacheDir_).filePath(QStringLiteral("levilamina-releases.json")); QFile::exists(p))
        root.insert(QStringLiteral("leviLaminaRaw"), QString::fromLatin1(content::boundedRead(p, maxUpdateMetadataBytes).toBase64()));
    if (const QString p = QDir(cacheDir_).filePath(QStringLiteral("optimizer-releases.json")); QFile::exists(p))
        root.insert(QStringLiteral("optimizerRaw"), QString::fromLatin1(content::boundedRead(p, maxUpdateMetadataBytes).toBase64()));
    QDir().mkpath(cacheDir_);
    content::saveBytes(QDir(cacheDir_).filePath(QStringLiteral("updates-cache.json")),
                       QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void UpdateEngine::clearCache()
{
    QDir(cacheDir_).removeRecursively();
}

void UpdateEngine::cancel()
{
    ++generation_;
    pendingRequests_ = 0;
}

void UpdateEngine::completeSource(quint64 gen, const QString &sourceName)
{
    if (gen != generation_)
        return;
    ++completedSources_;
    emit checkProgress(completedSources_, totalSources(), sourceName);
    if (--pendingRequests_ <= 0) {
        pendingRequests_ = 0;
        snapshot_.lastCompletedCheck = QDateTime::currentDateTimeUtc();
        saveCache();
        UpdatePreferences prefs = UpdatePreferences::load();
        prefs.lastCheckUtc = snapshot_.lastCompletedCheck;
        prefs.save();
        const bool anyOk = snapshot_.managerState.ok || snapshot_.endstoneState.ok
            || snapshot_.bdsState.ok || snapshot_.leviLaminaState.ok || snapshot_.optimizerState.ok;
        emit checkFinished(anyOk);
    }
}

void UpdateEngine::fetchManagerChecksumsIfNeeded(
    quint64 gen, const ManagerReleaseInfo *latest, const net::AsyncHttpTransport &transport)
{
    if (!latest || !latest->sha256SumsUrl.isValid())
        return;
    net::HttpRequest sumReq;
    sumReq.url = latest->sha256SumsUrl;
    sumReq.timeoutMs = 10000;
    ++pendingRequests_;
    transport(sumReq, this, [this, gen](const net::HttpResponse &resp) {
        if (gen != generation_)
            return;
        if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty())
            snapshot_.managerSha256Sums = parseSha256Sums(resp.body);
        completeSource(gen, trE("Checksums"));
    });
}

void UpdateEngine::checkAll(bool forceRefresh, UpdateChannel channel)
{
    if (!forceRefresh && loadCache() && snapshot_.lastCompletedCheck.isValid()
        && snapshot_.lastCompletedCheck.secsTo(QDateTime::currentDateTimeUtc()) < 900) {
        emit checkStarted();
        emit checkProgress(totalSources(), totalSources(), trE("Cached release metadata"));
        emit checkFinished(true);
        return;
    }

    const quint64 gen = ++generation_;
    completedSources_ = 0;
    pendingRequests_ = 8;
    QDir().mkpath(cacheDir_);
    emit checkStarted();

    const net::AsyncHttpTransport transport = customTransport_
        ? customTransport_
        : [this](const net::HttpRequest &req, QObject *o, net::HttpCallback cb) {
              defaultHttpGet(req, o, std::move(cb));
          };

    const auto makeReq = [](const QString &url, const QByteArray &accept = QByteArrayLiteral("application/vnd.github+json")) {
        net::HttpRequest r;
        r.url = QUrl(url);
        r.headers = {{QByteArrayLiteral("Accept"), accept}};
        r.timeoutMs = 15000;
        return r;
    };

    // 1. Endstone Manager releases
    transport(makeReq(QStringLiteral("https://api.github.com/repos/BuilderH7X/endstone-manager/releases?per_page=30")), this,
        [this, gen, channel, transport](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            snapshot_.managerSha256Sums.clear();
            snapshot_.managerState.checked = true;
            snapshot_.managerState.checkedAt = QDateTime::currentDateTimeUtc();
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                auto list = parseManagerReleasesJson(resp.body, err);
                if (err.isEmpty()) {
                    content::saveBytes(QDir(cacheDir_).filePath(QStringLiteral("manager-releases.json")), resp.body);
                    snapshot_.managerReleases = std::move(list);
                    snapshot_.managerState.ok = true;
                    snapshot_.managerState.error.clear();
                    const ManagerReleaseInfo *target = selectTargetManagerRelease(snapshot_.managerReleases, {}, channel, true);
                    fetchManagerChecksumsIfNeeded(gen, target, transport);
                } else {
                    snapshot_.managerState.ok = false;
                    snapshot_.managerState.error = err;
                }
            } else {
                snapshot_.managerState.ok = false;
                snapshot_.managerState.error = resp.error.isEmpty() ? trE("HTTP %1").arg(resp.statusCode) : resp.error;
            }
            completeSource(gen, trE("Endstone Manager"));
        });

    // 2. Endstone GitHub releases
    transport(makeReq(QStringLiteral("https://api.github.com/repos/EndstoneMC/endstone/releases?per_page=25")), this,
        [this, gen](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            snapshot_.endstoneState.checked = true;
            snapshot_.endstoneState.checkedAt = QDateTime::currentDateTimeUtc();
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                auto list = parseEndstoneReleasesJson(resp.body, err);
                if (err.isEmpty()) {
                    content::saveBytes(QDir(cacheDir_).filePath(QStringLiteral("endstone-releases.json")), resp.body);
                    // Merge without discarding PyPI entries already parsed
                    for (auto &r : list) {
                        const auto it = std::find_if(snapshot_.endstoneReleases.begin(), snapshot_.endstoneReleases.end(),
                            [&](const UpstreamRuntimeRelease &ex) { return compareVersions(ex.version, r.version) == 0; });
                        if (it != snapshot_.endstoneReleases.end()) {
                            if (r.supportedBedrockVersion.isEmpty())
                                r.supportedBedrockVersion = it->supportedBedrockVersion;
                            *it = std::move(r);
                        } else {
                            snapshot_.endstoneReleases.append(std::move(r));
                        }
                    }
                    std::stable_sort(snapshot_.endstoneReleases.begin(), snapshot_.endstoneReleases.end(),
                        [](const UpstreamRuntimeRelease &a, const UpstreamRuntimeRelease &b) {
                            return compareVersions(a.version, b.version) > 0;
                        });
                    snapshot_.endstoneState.ok = true;
                    snapshot_.endstoneState.error.clear();
                } else {
                    snapshot_.endstoneState.error = err;
                }
            } else {
                snapshot_.endstoneState.error = resp.error.isEmpty() ? trE("HTTP %1").arg(resp.statusCode) : resp.error;
            }
            completeSource(gen, trE("Endstone GitHub"));
        });

    // 3. Endstone PyPI wheels
    transport(makeReq(QStringLiteral("https://pypi.org/pypi/endstone/json"), QByteArrayLiteral("application/json")), this,
        [this, gen](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            snapshot_.endstoneState.checked = true;
            snapshot_.endstoneState.checkedAt = QDateTime::currentDateTimeUtc();
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                auto list = parseEndstonePypiJson(resp.body, err);
                if (err.isEmpty() && !list.isEmpty()) {
                    for (const auto &r : list) {
                        const bool exists = std::any_of(snapshot_.endstoneReleases.cbegin(), snapshot_.endstoneReleases.cend(),
                            [&](const UpstreamRuntimeRelease &ex) { return compareVersions(ex.version, r.version) == 0; });
                        if (!exists)
                            snapshot_.endstoneReleases.append(r);
                    }
                    std::stable_sort(snapshot_.endstoneReleases.begin(), snapshot_.endstoneReleases.end(),
                        [](const UpstreamRuntimeRelease &a, const UpstreamRuntimeRelease &b) {
                            return compareVersions(a.version, b.version) > 0;
                        });
                    snapshot_.endstoneState.ok = true;
                }
            }
            completeSource(gen, trE("Endstone PyPI"));
        });

    // 4. Microsoft Bedrock Dedicated Server download links
    transport(makeReq(QStringLiteral("https://net-secondary.web.minecraft-services.net/api/v1.0/download/links"),
                      QByteArrayLiteral("application/json")), this,
        [this, gen](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            snapshot_.bdsState.checked = true;
            snapshot_.bdsState.checkedAt = QDateTime::currentDateTimeUtc();
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                auto links = parseBdsLinksJson(resp.body, err);
                if (err.isEmpty()) {
                    content::saveBytes(QDir(cacheDir_).filePath(QStringLiteral("bds-links.json")), resp.body);
                    snapshot_.bdsLinks = std::move(links);
                    snapshot_.bdsState.ok = true;
                    snapshot_.bdsState.error.clear();
                } else {
                    snapshot_.bdsState.ok = false;
                    snapshot_.bdsState.error = err;
                }
            } else {
                snapshot_.bdsState.ok = false;
                snapshot_.bdsState.error = resp.error.isEmpty() ? trE("HTTP %1").arg(resp.statusCode) : resp.error;
            }
            completeSource(gen, trE("Bedrock Dedicated Server"));
        });

    // 5. LeviLamina releases
    transport(makeReq(QStringLiteral("https://api.github.com/repos/LiteLDev/LeviLamina/releases?per_page=15")), this,
        [this, gen](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            snapshot_.leviLaminaState.checked = true;
            snapshot_.leviLaminaState.checkedAt = QDateTime::currentDateTimeUtc();
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                auto list = parseLeviLaminaReleasesJson(resp.body, err);
                if (err.isEmpty()) {
                    content::saveBytes(QDir(cacheDir_).filePath(QStringLiteral("levilamina-releases.json")), resp.body);
                    snapshot_.leviLaminaReleases = std::move(list);
                    snapshot_.leviLaminaState.ok = true;
                    snapshot_.leviLaminaState.error.clear();
                } else {
                    snapshot_.leviLaminaState.ok = false;
                    snapshot_.leviLaminaState.error = err;
                }
            } else {
                snapshot_.leviLaminaState.ok = false;
                snapshot_.leviLaminaState.error = resp.error.isEmpty() ? trE("HTTP %1").arg(resp.statusCode) : resp.error;
            }
            completeSource(gen, trE("LeviLamina"));
        });

    // 6. Endstone Optimizer releases
    transport(makeReq(QStringLiteral("https://api.github.com/repos/BuilderH7X/endstone-optimizer/releases?per_page=15")), this,
        [this, gen](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            snapshot_.optimizerState.checked = true;
            snapshot_.optimizerState.checkedAt = QDateTime::currentDateTimeUtc();
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                auto list = parseOptimizerReleasesJson(resp.body, err);
                if (err.isEmpty()) {
                    content::saveBytes(QDir(cacheDir_).filePath(QStringLiteral("optimizer-releases.json")), resp.body);
                    snapshot_.optimizerReleases = std::move(list);
                    snapshot_.optimizerState.ok = true;
                    snapshot_.optimizerState.error.clear();
                } else {
                    snapshot_.optimizerState.ok = false;
                    snapshot_.optimizerState.error = err;
                }
            } else {
                snapshot_.optimizerState.ok = false;
                snapshot_.optimizerState.error = resp.error.isEmpty() ? trE("HTTP %1").arg(resp.statusCode) : resp.error;
            }
            completeSource(gen, trE("Endstone Optimizer"));
        });

    // 7. EndWeave releases (EndstoneMC/endweave)
    transport(makeReq(QStringLiteral("https://api.github.com/repos/EndstoneMC/endweave/releases?per_page=5")), this,
        [this, gen](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                const auto list = parseOptimizerReleasesJson(resp.body, err);
                if (err.isEmpty() && !list.isEmpty())
                    snapshot_.pluginReleases.insert(QStringLiteral("endweave"), list.first());
            }
            completeSource(gen, trE("EndWeave"));
        });

    // 8. EndKeep releases (ReallocAll/endkeep)
    transport(makeReq(QStringLiteral("https://api.github.com/repos/ReallocAll/endkeep/releases?per_page=5")), this,
        [this, gen](const net::HttpResponse &resp) {
            if (gen != generation_) return;
            if (resp.statusCode >= 200 && resp.statusCode < 300 && !resp.body.isEmpty()) {
                QString err;
                const auto list = parseOptimizerReleasesJson(resp.body, err);
                if (err.isEmpty() && !list.isEmpty())
                    snapshot_.pluginReleases.insert(QStringLiteral("endkeep"), list.first());
            }
            completeSource(gen, trE("EndKeep"));
        });
}

QList<UpdateEntry> UpdateEngine::entriesForServer(
    const ServerDefinition &server, UpdateChannel channel, const QList<LipInstalledPackage> &lipPackages) const
{
    return buildServerUpdateEntries(server, snapshot_, channel, lipPackages);
}

RuntimeCompatibilityReport UpdateEngine::compatibilityForServer(
    const ServerDefinition &server, UpdateChannel channel) const
{
    return resolveRuntimeCompatibility(server, snapshot_, channel);
}

} // namespace updates
