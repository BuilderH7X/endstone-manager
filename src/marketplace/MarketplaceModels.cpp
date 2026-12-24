#include "marketplace/MarketplaceModels.hpp"
#include "content/ContentTransaction.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace marketplace {
namespace {
QString trM(const char *text)
{
    return QCoreApplication::translate("Marketplace", text);
}

QJsonObject dependencyToJson(const MarketplaceDependency &dep)
{
    return {
        {"id", dep.id},
        {"name", dep.name},
        {"versionConstraint", dep.versionConstraint},
        {"optional", dep.optional},
        {"supported", dep.supported}
    };
}

MarketplaceDependency dependencyFromJson(const QJsonObject &obj)
{
    MarketplaceDependency dep;
    dep.id = obj.value("id").toString();
    dep.name = obj.value("name").toString();
    dep.versionConstraint = obj.value("versionConstraint").toString();
    dep.optional = obj.value("optional").toBool();
    dep.supported = obj.value("supported").toBool(true);
    return dep;
}

QJsonObject releaseToJson(const MarketplaceRelease &rel)
{
    QJsonArray deps;
    for (const auto &d : rel.dependencies)
        deps.append(dependencyToJson(d));
    return {
        {"id", rel.id},
        {"version", rel.version},
        {"title", rel.title},
        {"changelog", rel.changelog},
        {"fileName", rel.fileName},
        {"variant", rel.variant},
        {"bedrockVersions", QJsonArray::fromStringList(rel.bedrockVersions)},
        {"apiVersion", rel.apiVersion},
        {"loaderRequirement", rel.loaderRequirement},
        {"platforms", QJsonArray::fromStringList(rel.platforms)},
        {"dependencies", deps},
        {"downloadUrl", rel.downloadUrl.toString()},
        {"externalPageUrl", rel.externalPageUrl.toString()},
        {"publisherSha256", QString::fromLatin1(rel.publisherSha256.toHex())},
        {"fileSizeBytes", rel.fileSizeBytes},
        {"publishedAt", rel.publishedAt.isValid() ? rel.publishedAt.toUTC().toString(Qt::ISODate) : QString{}},
        {"prerelease", rel.prerelease},
        {"sourceArchive", rel.sourceArchive},
        {"requiresExperimental", rel.requiresExperimental},
        {"minBedrockVersion", rel.minBedrockVersion},
        {"maxBedrockVersion", rel.maxBedrockVersion},
        {"downloadMode", static_cast<int>(rel.downloadMode)}
    };
}

MarketplaceRelease releaseFromJson(const QJsonObject &obj)
{
    MarketplaceRelease rel;
    rel.id = obj.value("id").toString();
    rel.version = obj.value("version").toString();
    rel.title = obj.value("title").toString();
    rel.changelog = obj.value("changelog").toString();
    rel.fileName = obj.value("fileName").toString();
    rel.variant = obj.value("variant").toString();
    for (const auto &v : obj.value("bedrockVersions").toArray())
        rel.bedrockVersions.append(v.toString());
    rel.apiVersion = obj.value("apiVersion").toString();
    rel.loaderRequirement = obj.value("loaderRequirement").toString();
    for (const auto &v : obj.value("platforms").toArray())
        rel.platforms.append(v.toString());
    for (const auto &v : obj.value("dependencies").toArray())
        rel.dependencies.append(dependencyFromJson(v.toObject()));
    rel.downloadUrl = QUrl(obj.value("downloadUrl").toString());
    rel.externalPageUrl = QUrl(obj.value("externalPageUrl").toString());
    rel.publisherSha256 = QByteArray::fromHex(obj.value("publisherSha256").toString().toLatin1());
    rel.fileSizeBytes = static_cast<qint64>(obj.value("fileSizeBytes").toDouble(-1));
    rel.publishedAt = QDateTime::fromString(obj.value("publishedAt").toString(), Qt::ISODate);
    rel.prerelease = obj.value("prerelease").toBool();
    rel.sourceArchive = obj.value("sourceArchive").toBool();
    rel.requiresExperimental = obj.value("requiresExperimental").toBool();
    rel.minBedrockVersion = obj.value("minBedrockVersion").toString();
    rel.maxBedrockVersion = obj.value("maxBedrockVersion").toString();
    const int mode = obj.value("downloadMode").toInt(static_cast<int>(DownloadMode::ExternalBrowserOnly));
    rel.downloadMode = (mode >= 0 && mode <= static_cast<int>(DownloadMode::Unavailable))
        ? static_cast<DownloadMode>(mode) : DownloadMode::ExternalBrowserOnly;
    return rel;
}
} // namespace

QString providerKey(ProviderId id)
{
    switch (id) {
    case ProviderId::LeviMc: return QStringLiteral("levimc");
    case ProviderId::GitHubReleases: return QStringLiteral("github");
    case ProviderId::CurseForge: return QStringLiteral("curseforge");
    case ProviderId::Bedrinth: return QStringLiteral("bedrinth");
    case ProviderId::Mcpedl: return QStringLiteral("mcpedl");
    case ProviderId::OfficialMarketplace: return QStringLiteral("marketplace");
    }
    return QStringLiteral("levimc");
}

QString providerDisplayName(ProviderId id)
{
    switch (id) {
    case ProviderId::LeviMc: return QStringLiteral("LeviMC Catalogue");
    case ProviderId::GitHubReleases: return QStringLiteral("GitHub Releases");
    case ProviderId::CurseForge: return QStringLiteral("CurseForge (Bedrock)");
    case ProviderId::Bedrinth: return QStringLiteral("Bedrinth / Lip Registry");
    case ProviderId::Mcpedl: return QStringLiteral("MCPEDL");
    case ProviderId::OfficialMarketplace: return QStringLiteral("Minecraft Marketplace");
    }
    return QStringLiteral("Provider");
}

ProviderId providerFromKey(const QString &key)
{
    const QString k = key.trimmed().toLower();
    if (k == "github") return ProviderId::GitHubReleases;
    if (k == "curseforge") return ProviderId::CurseForge;
    if (k == "bedrinth") return ProviderId::Bedrinth;
    if (k == "mcpedl") return ProviderId::Mcpedl;
    if (k == "marketplace") return ProviderId::OfficialMarketplace;
    return ProviderId::LeviMc;
}

QString contentKindLabel(ContentKind kind)
{
    switch (kind) {
    case ContentKind::EndstonePlugin: return trM("Endstone plugin");
    case ContentKind::LeviLaminaMod: return trM("LeviLamina mod");
    case ContentKind::BehaviorPack: return trM("Behavior pack");
    case ContentKind::ResourcePack: return trM("Resource pack");
    case ContentKind::Addon: return trM("Add-on");
    case ContentKind::World: return trM("World");
    case ContentKind::WorldTemplate: return trM("World template");
    case ContentKind::UtilityTool: return trM("Utility / Tool");
    case ContentKind::Unsupported: return trM("Unsupported");
    case ContentKind::Unknown:
    default: return trM("All types");
    }
}

QString categoryLabel(ContentCategory category)
{
    switch (category) {
    case ContentCategory::All: return trM("All categories");
    case ContentCategory::EndstonePlugins: return trM("Endstone plugins");
    case ContentCategory::LeviLaminaMods: return trM("LeviLamina mods");
    case ContentCategory::BehaviorPacks: return trM("Behavior packs");
    case ContentCategory::ResourcePacks: return trM("Resource packs");
    case ContentCategory::Addons: return trM("Add-ons");
    case ContentCategory::Worlds: return trM("Worlds");
    case ContentCategory::WorldTemplates: return trM("World templates");
    case ContentCategory::Performance: return trM("Performance");
    case ContentCategory::Administration: return trM("Administration");
    case ContentCategory::ProtectionAntiCheat: return trM("Protection & anti-cheat");
    case ContentCategory::Gameplay: return trM("Gameplay");
    case ContentCategory::Utilities: return trM("Utilities");
    case ContentCategory::QualityOfLife: return trM("Quality of life");
    case ContentCategory::DevelopmentTools: return trM("Development tools");
    }
    return trM("All categories");
}

QString compatibilityLabel(CompatibilityStatus status)
{
    switch (status) {
    case CompatibilityStatus::Compatible: return trM("Compatible");
    case CompatibilityStatus::CompatibleWithWarnings: return trM("Compatible with warnings");
    case CompatibilityStatus::DependencyRequired: return trM("Requires dependency");
    case CompatibilityStatus::RequiresExperimental: return trM("Requires experimental feature");
    case CompatibilityStatus::NotTestedOnVersion: return trM("Not tested on this version");
    case CompatibilityStatus::ManualReviewRequired: return trM("Requires package inspection");
    case CompatibilityStatus::Incompatible: return trM("Incompatible");
    case CompatibilityStatus::UnknownCompatibility:
    default: return trM("Compatibility unknown");
    }
}

QString providerStatusLabel(ProviderStatus status)
{
    switch (status) {
    case ProviderStatus::Ready: return trM("Online");
    case ProviderStatus::Disabled: return trM("Disabled");
    case ProviderStatus::Offline: return trM("Offline (cached)");
    case ProviderStatus::NetworkUnavailable: return trM("Network unavailable");
    case ProviderStatus::AuthRequired: return trM("API key required");
    case ProviderStatus::InvalidAuth: return trM("Invalid API key or token");
    case ProviderStatus::RateLimited: return trM("Rate limit reached");
    case ProviderStatus::UnsupportedApi: return trM("External site only");
    case ProviderStatus::InvalidResponse: return trM("Invalid provider response");
    case ProviderStatus::Error:
    default: return trM("Provider unavailable");
    }
}

ContentCategory inferCategory(const QStringList &tags, ContentKind kind, const QString &text)
{
    const QString joined = (tags.join(' ') + ' ' + text).toLower();
    if (joined.contains("anti-cheat") || joined.contains("anticheat") || joined.contains("protect")
        || joined.contains("security") || joined.contains("grief"))
        return ContentCategory::ProtectionAntiCheat;
    if (joined.contains("optimiz") || joined.contains("performance") || joined.contains("tps")
        || joined.contains("lag") || joined.contains("async"))
        return ContentCategory::Performance;
    if (joined.contains("admin") || joined.contains("moderation") || joined.contains("permission")
        || joined.contains("whitelist") || joined.contains("ban"))
        return ContentCategory::Administration;
    if (joined.contains("dev") || joined.contains("debug") || joined.contains("sdk")
        || joined.contains("library") || joined.contains("api"))
        return ContentCategory::DevelopmentTools;
    if (joined.contains("qol") || joined.contains("quality of life") || joined.contains("ui")
        || joined.contains("hud"))
        return ContentCategory::QualityOfLife;
    if (joined.contains("utility") || joined.contains("tool") || joined.contains("backup"))
        return ContentCategory::Utilities;
    if (joined.contains("gameplay") || joined.contains("combat") || joined.contains("survival")
        || joined.contains("rpg") || joined.contains("economy"))
        return ContentCategory::Gameplay;

    switch (kind) {
    case ContentKind::EndstonePlugin: return ContentCategory::EndstonePlugins;
    case ContentKind::LeviLaminaMod: return ContentCategory::LeviLaminaMods;
    case ContentKind::BehaviorPack: return ContentCategory::BehaviorPacks;
    case ContentKind::ResourcePack: return ContentCategory::ResourcePacks;
    case ContentKind::Addon: return ContentCategory::Addons;
    case ContentKind::World: return ContentCategory::Worlds;
    case ContentKind::WorldTemplate: return ContentCategory::WorldTemplates;
    default: return ContentCategory::Utilities;
    }
}

QJsonObject listingToJson(const MarketplaceListing &l)
{
    QJsonArray cats, deps, rels, shots;
    for (const auto c : l.categories) cats.append(static_cast<int>(c));
    for (const auto &d : l.dependencies) deps.append(dependencyToJson(d));
    for (const auto &r : l.releases) rels.append(releaseToJson(r));
    for (const auto &u : l.screenshotUrls) shots.append(u.toString());

    return {
        {"provider", providerKey(l.provider)},
        {"id", l.id},
        {"canonicalSlug", l.canonicalSlug},
        {"title", l.title},
        {"author", l.author},
        {"summary", l.summary},
        {"fullDescription", l.fullDescription},
        {"license", l.license},
        {"kind", static_cast<int>(l.kind)},
        {"categories", cats},
        {"tags", QJsonArray::fromStringList(l.tags)},
        {"supportedBedrockVersions", QJsonArray::fromStringList(l.supportedBedrockVersions)},
        {"loaderRequirement", l.loaderRequirement},
        {"platforms", QJsonArray::fromStringList(l.platforms)},
        {"dependencies", deps},
        {"releases", rels},
        {"projectUrl", l.projectUrl.toString()},
        {"thumbnailUrl", l.thumbnailUrl.toString()},
        {"screenshotUrls", shots},
        {"updatedAt", l.updatedAt.isValid() ? l.updatedAt.toUTC().toString(Qt::ISODate) : QString{}},
        {"downloadCount", l.downloadCount},
        {"isFeatured", l.isFeatured},
        {"isEditorial", l.isEditorial},
        {"requiresManualVisit", l.requiresManualVisit},
        {"requiresExperimental", l.requiresExperimental},
        {"javaEditionOnly", l.javaEditionOnly},
        {"clientOnly", l.clientOnly},
        {"minBedrockVersion", l.minBedrockVersion},
        {"maxBedrockVersion", l.maxBedrockVersion},
        {"manifestUuid", l.manifestUuid},
        {"lipPackageId", l.lipPackageId},
        {"rating", l.rating}
    };
}

MarketplaceListing listingFromJson(const QJsonObject &obj)
{
    MarketplaceListing l;
    l.provider = providerFromKey(obj.value("provider").toString());
    l.id = obj.value("id").toString();
    l.canonicalSlug = obj.value("canonicalSlug").toString();
    l.title = obj.value("title").toString();
    l.author = obj.value("author").toString();
    l.summary = obj.value("summary").toString();
    l.fullDescription = obj.value("fullDescription").toString();
    l.license = obj.value("license").toString();
    const int k = obj.value("kind").toInt(0);
    l.kind = (k >= 0 && k <= static_cast<int>(ContentKind::Unsupported)) ? static_cast<ContentKind>(k) : ContentKind::Unknown;
    for (const auto &v : obj.value("categories").toArray()) {
        const int c = v.toInt(0);
        if (c >= 0 && c <= static_cast<int>(ContentCategory::DevelopmentTools))
            l.categories.append(static_cast<ContentCategory>(c));
    }
    for (const auto &v : obj.value("tags").toArray()) l.tags.append(v.toString());
    for (const auto &v : obj.value("supportedBedrockVersions").toArray()) l.supportedBedrockVersions.append(v.toString());
    l.loaderRequirement = obj.value("loaderRequirement").toString();
    for (const auto &v : obj.value("platforms").toArray()) l.platforms.append(v.toString());
    for (const auto &v : obj.value("dependencies").toArray()) l.dependencies.append(dependencyFromJson(v.toObject()));
    for (const auto &v : obj.value("releases").toArray()) l.releases.append(releaseFromJson(v.toObject()));
    l.projectUrl = QUrl(obj.value("projectUrl").toString());
    l.thumbnailUrl = QUrl(obj.value("thumbnailUrl").toString());
    for (const auto &v : obj.value("screenshotUrls").toArray()) {
        const QUrl u(v.toString());
        if (u.isValid()) l.screenshotUrls.append(u);
    }
    l.updatedAt = QDateTime::fromString(obj.value("updatedAt").toString(), Qt::ISODate);
    l.downloadCount = static_cast<qint64>(obj.value("downloadCount").toDouble(-1));
    l.isFeatured = obj.value("isFeatured").toBool();
    l.isEditorial = obj.value("isEditorial").toBool();
    l.requiresManualVisit = obj.value("requiresManualVisit").toBool();
    l.requiresExperimental = obj.value("requiresExperimental").toBool();
    l.javaEditionOnly = obj.value("javaEditionOnly").toBool();
    l.clientOnly = obj.value("clientOnly").toBool();
    l.minBedrockVersion = obj.value("minBedrockVersion").toString();
    l.maxBedrockVersion = obj.value("maxBedrockVersion").toString();
    l.manifestUuid = obj.value("manifestUuid").toString();
    l.lipPackageId = obj.value("lipPackageId").toString();
    l.rating = obj.value("rating").toDouble(-1.0);
    return l;
}

QList<ProvenanceReceipt> loadProvenanceReceipts(const QString &serverDirectory)
{
    QList<ProvenanceReceipt> receipts;
    if (serverDirectory.isEmpty()) return receipts;
    const QString path = QDir(serverDirectory).filePath(".endstone-manager/marketplace-provenance.json");
    const QByteArray bytes = content::boundedRead(path, 2 * 1024 * 1024);
    if (bytes.isEmpty()) return receipts;
    const auto doc = QJsonDocument::fromJson(bytes);
    if (!doc.isObject()) return receipts;
    for (const auto &item : doc.object().value("receipts").toArray()) {
        const auto obj = item.toObject();
        ProvenanceReceipt r;
        r.providerKey = obj.value("provider").toString();
        r.listingId = obj.value("listingId").toString();
        r.title = obj.value("title").toString();
        r.version = obj.value("version").toString();
        r.manifestUuid = obj.value("manifestUuid").toString();
        r.packageId = obj.value("packageId").toString();
        r.lipPackageId = obj.value("lipPackageId").toString();
        r.installMethod = obj.value("installMethod").toString();
        r.targetServerId = obj.value("targetServerId").toString();
        for (const auto &rel : obj.value("relatedPackIds").toArray()) {
            const QString id = rel.toString();
            if (!id.isEmpty()) r.relatedPackIds.append(id);
        }
        r.installedPath = obj.value("installedPath").toString();
        r.downloadUrl = obj.value("downloadUrl").toString();
        r.publisherSha256 = QByteArray::fromHex(obj.value("publisherSha256").toString().toLatin1());
        r.installedSha256 = QByteArray::fromHex(obj.value("installedSha256").toString().toLatin1());
        r.publisherHashVerified = obj.value("publisherHashVerified").toBool();
        r.installedAt = QDateTime::fromString(obj.value("installedAt").toString(), Qt::ISODate);
        if (!r.listingId.isEmpty() || !r.manifestUuid.isEmpty() || !r.packageId.isEmpty())
            receipts.append(r);
    }
    return receipts;
}

QString recordProvenanceReceipt(const QString &serverDirectory, const ProvenanceReceipt &receipt)
{
    if (serverDirectory.isEmpty())
        return trM("Server directory is missing.");
    const QString dirPath = QDir(serverDirectory).filePath(".endstone-manager");
    if (!QDir().mkpath(dirPath))
        return trM("Could not create provenance storage directory.");
    auto existing = loadProvenanceReceipts(serverDirectory);
    QList<ProvenanceReceipt> updated;
    updated.append(receipt);
    for (const auto &item : existing) {
        const bool sameListing = item.providerKey == receipt.providerKey && item.listingId == receipt.listingId;
        const bool sameUuid = !receipt.manifestUuid.isEmpty()
            && item.manifestUuid.compare(receipt.manifestUuid, Qt::CaseInsensitive) == 0;
        const bool samePkg = !receipt.packageId.isEmpty()
            && item.packageId.compare(receipt.packageId, Qt::CaseInsensitive) == 0;
        if (sameListing || sameUuid || samePkg)
            continue;
        updated.append(item);
        if (updated.size() >= 500) break;
    }

    QJsonArray arr;
    for (const auto &r : updated) {
        arr.append(QJsonObject{
            {"provider", r.providerKey},
            {"listingId", r.listingId},
            {"title", r.title},
            {"version", r.version},
            {"manifestUuid", r.manifestUuid},
            {"packageId", r.packageId},
            {"lipPackageId", r.lipPackageId},
            {"installMethod", r.installMethod},
            {"targetServerId", r.targetServerId},
            {"relatedPackIds", QJsonArray::fromStringList(r.relatedPackIds)},
            {"installedPath", r.installedPath},
            {"downloadUrl", r.downloadUrl},
            {"publisherSha256", QString::fromLatin1(r.publisherSha256.toHex())},
            {"installedSha256", QString::fromLatin1(r.installedSha256.toHex())},
            {"publisherHashVerified", r.publisherHashVerified},
            {"installedAt", (r.installedAt.isValid() ? r.installedAt : QDateTime::currentDateTimeUtc()).toUTC().toString(Qt::ISODate)}
        });
    }
    const QString path = QDir(dirPath).filePath("marketplace-provenance.json");
    const QByteArray payload = QJsonDocument(QJsonObject{{"schemaVersion", 2}, {"receipts", arr}}).toJson(QJsonDocument::Compact);
    if (!content::saveBytes(path, payload))
        return trM("Failed to save provenance receipt.");
    return {};
}

QString removeProvenanceReceipts(const QString &serverDirectory, const QStringList &keysOrPaths)
{
    if (serverDirectory.isEmpty() || keysOrPaths.isEmpty()) return {};
    const auto existing = loadProvenanceReceipts(serverDirectory);
    if (existing.isEmpty()) return {};
    QStringList folded;
    for (const auto &k : keysOrPaths)
        if (!k.trimmed().isEmpty()) folded.append(QDir::cleanPath(k.trimmed()).toCaseFolded());
    QJsonArray arr;
    bool changed = false;
    for (const auto &r : existing) {
        const QString u = r.manifestUuid.toCaseFolded();
        const QString p = QDir::cleanPath(r.installedPath).toCaseFolded();
        const QString pkg = r.packageId.toCaseFolded();
        const QString lid = r.listingId.toCaseFolded();
        if ((!u.isEmpty() && folded.contains(u))
            || (!p.isEmpty() && folded.contains(p))
            || (!pkg.isEmpty() && folded.contains(pkg))
            || (!lid.isEmpty() && folded.contains(lid))) {
            changed = true;
            continue;
        }
        arr.append(QJsonObject{
            {"provider", r.providerKey},
            {"listingId", r.listingId},
            {"title", r.title},
            {"version", r.version},
            {"manifestUuid", r.manifestUuid},
            {"packageId", r.packageId},
            {"lipPackageId", r.lipPackageId},
            {"installMethod", r.installMethod},
            {"targetServerId", r.targetServerId},
            {"relatedPackIds", QJsonArray::fromStringList(r.relatedPackIds)},
            {"installedPath", r.installedPath},
            {"downloadUrl", r.downloadUrl},
            {"publisherSha256", QString::fromLatin1(r.publisherSha256.toHex())},
            {"installedSha256", QString::fromLatin1(r.installedSha256.toHex())},
            {"publisherHashVerified", r.publisherHashVerified},
            {"installedAt", (r.installedAt.isValid() ? r.installedAt : QDateTime::currentDateTimeUtc()).toUTC().toString(Qt::ISODate)}
        });
    }
    if (!changed) return {};
    const QString path = QDir(serverDirectory).filePath(".endstone-manager/marketplace-provenance.json");
    const QByteArray payload = QJsonDocument(QJsonObject{{"schemaVersion", 2}, {"receipts", arr}}).toJson(QJsonDocument::Compact);
    if (!content::saveBytes(path, payload))
        return trM("Failed to reconcile provenance storage.");
    return {};
}

} // namespace marketplace
