#include "content/ContentProvenance.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "content/ServerFiles.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>

namespace content {
namespace {
QString trC(const char *text)
{
    return QCoreApplication::translate("ContentProvenance", text);
}

QString builtinKey(const QString &uuid, PackKind kind)
{
    const QString k = kind == PackKind::Behavior ? QStringLiteral("behavior") : QStringLiteral("resource");
    return uuid.trimmed().toLower() + '|' + k;
}

bool isMarketplaceProviderKey(const QString &key)
{
    const QString k = key.toLower();
    return k == "levimc" || k == "github" || k == "curseforge" || k == "bedrinth" || k == "mcpedl" || k == "official";
}

bool uuidListedInPackDeps(const Pack &a, const Pack &b)
{
    for (const auto &d : a.dependencies)
        if (!d.uuid.isEmpty() && d.uuid.compare(b.uuid, Qt::CaseInsensitive) == 0)
            return true;
    return false;
}

bool relatedByReceiptOrDependency(const ClassifiedPack &a, const ClassifiedPack &b)
{
    if (a.pack.kind == b.pack.kind)
        return false;
    if (a.pack.world != b.pack.world)
        return false;

    // 1. Explicit manifest UUID dependency between Behavior <-> Resource pack
    if (uuidListedInPackDeps(a.pack, b.pack) || uuidListedInPackDeps(b.pack, a.pack))
        return true;

    // 2. Shared installation receipt provenance (same archive hash, listing ID, or relatedPackIds)
    if (a.hasReceipt && b.hasReceipt) {
        if (!a.receipt.installedSha256.isEmpty() && a.receipt.installedSha256 == b.receipt.installedSha256)
            return true;
        if (!a.receipt.listingId.isEmpty() && a.receipt.listingId == b.receipt.listingId
            && a.receipt.providerKey == b.receipt.providerKey)
            return true;
        if (a.receipt.relatedPackIds.contains(b.pack.uuid, Qt::CaseInsensitive)
            || b.receipt.relatedPackIds.contains(a.pack.uuid, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

qint64 directorySizeBounded(const QString &dirPath)
{
    qint64 total = 0;
    int files = 0;
    QDirIterator it(dirPath, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext() && ++files <= 4000) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}
} // namespace

QString originLabel(ContentOrigin origin)
{
    switch (origin) {
    case ContentOrigin::ManagerInstalled: return trC("Manager installed");
    case ContentOrigin::MarketplaceInstalled: return trC("Marketplace installed");
    case ContentOrigin::ManuallyInstalled: return trC("Manually installed");
    case ContentOrigin::WorldLocalCustom: return trC("World-local custom");
    case ContentOrigin::VerifiedBuiltinBds: return trC("Built-in Minecraft BDS");
    case ContentOrigin::UnverifiedOrigin: return trC("Unverified origin");
    case ContentOrigin::InvalidOrConflicting: return trC("Invalid or conflicting");
    }
    return {};
}

QList<BuiltinPackRef> builtinReferenceInventory()
{
    // Verified against clean Bedrock Dedicated Server 1.20.x - 1.26.x official manifests.
    static const QList<BuiltinPackRef> refs{
        // Behavior packs
        {"fe9f8597-5454-481a-8730-8d070a8e2e58", PackKind::Behavior, QStringLiteral("vanilla / vanilla_1.*"), QStringLiteral("1.14-1.26")},
        {"6baf8b62-8948-4c99-bb1e-a0cb35dc4579", PackKind::Behavior, QStringLiteral("chemistry"), QStringLiteral("1.20-1.26")},
        {"91b9e624-dda6-43f3-a567-8025c53860b5", PackKind::Behavior, QStringLiteral("chemistry_1.20.50"), QStringLiteral("1.20-1.26")},
        {"5017d347-e962-47c0-9ace-d377321afd23", PackKind::Behavior, QStringLiteral("chemistry_1.20.60"), QStringLiteral("1.20-1.26")},
        {"86b72e11-be78-4802-95cf-1dd70a46ee1f", PackKind::Behavior, QStringLiteral("chemistry_1.21.0"), QStringLiteral("1.21-1.26")},
        {"34a4d6dd-3b78-48c8-88cd-ff6dfe36458c", PackKind::Behavior, QStringLiteral("chemistry_1.21.10 / 1.21.20"), QStringLiteral("1.21-1.26")},
        {"006c322a-5634-4591-8803-ef704ee5593a", PackKind::Behavior, QStringLiteral("chemistry_1.21.30"), QStringLiteral("1.21-1.26")},
        {"86b1dfd4-049f-465a-a62a-6bc196550499", PackKind::Behavior, QStringLiteral("chemistry_1.26.40"), QStringLiteral("1.26")},
        {"3222066e-79d0-4573-9e15-93472d32cbd5", PackKind::Behavior, QStringLiteral("editor"), QStringLiteral("1.20-1.26")},
        {"e1ac5eac-c311-4439-ac41-c312230f5fdc", PackKind::Behavior, QStringLiteral("editor-annotations"), QStringLiteral("1.21-1.26")},
        {"05112080-727b-4ed4-98d4-b099fc75f2be", PackKind::Behavior, QStringLiteral("experimental_creator_cameras"), QStringLiteral("1.20-1.26")},
        {"32dd7cc5-e6fb-46f3-ace9-15aa250989a6", PackKind::Behavior, QStringLiteral("experimental_poi"), QStringLiteral("1.20-1.26")},
        {"0ffb286d-6ee3-4243-a640-b46898344a8e", PackKind::Behavior, QStringLiteral("experimental_vanilla_shapes"), QStringLiteral("1.20-1.26")},
        {"0127bd67-dc5b-45c2-8d5b-1d65876d5679", PackKind::Behavior, QStringLiteral("experimental_villager_trade"), QStringLiteral("1.20-1.26")},
        {"83996717-1610-473f-8452-d99203f4e3c4", PackKind::Behavior, QStringLiteral("experimental_nether_spawning"), QStringLiteral("1.21-1.26")},
        {"463a758b-b207-41d2-88ed-50b4bc034e03", PackKind::Behavior, QStringLiteral("experimental_y_2026_drop_4"), QStringLiteral("1.26")},
        {"bd1ef221-b1d5-42c2-aea6-da7fd223ec7f", PackKind::Behavior, QStringLiteral("offhand_parity"), QStringLiteral("1.21-1.26")},
        {"bd153b33-db00-4da4-8a6f-293371711e97", PackKind::Behavior, QStringLiteral("server_editor_library"), QStringLiteral("1.21-1.26")},
        {"37ca4282-69e9-4402-b40b-0b07de579f02", PackKind::Behavior, QStringLiteral("server_library"), QStringLiteral("1.21-1.26")},
        {"f53f490f-9d47-45ca-86de-0946b6d1c366", PackKind::Behavior, QStringLiteral("server_ui_library"), QStringLiteral("1.21-1.26")},
        // Resource packs
        {"0575c61f-a5da-4b7f-9961-ffda2908861e", PackKind::Resource, QStringLiteral("vanilla / vanilla_1.*"), QStringLiteral("1.14-1.26")},
        {"9ae3d2cc-7811-404c-b578-cb27689c8ac5", PackKind::Resource, QStringLiteral("vanilla_base"), QStringLiteral("1.20-1.26")},
        {"c49eddae-4897-45f4-a08c-e5e859740624", PackKind::Resource, QStringLiteral("editor"), QStringLiteral("1.20-1.26")},
        {"0fba4063-dba1-4281-9b89-ff9390653530", PackKind::Resource, QStringLiteral("chemistry"), QStringLiteral("1.20-1.26")},
        {"0674721c-a0aa-41a1-9ba8-1ed33ea3e7ed", PackKind::Resource, QStringLiteral("chemistry_1.20.50"), QStringLiteral("1.20-1.26")},
        {"e977cd13-0a11-4618-96fb-03dfe9c43608", PackKind::Resource, QStringLiteral("chemistry_1.20.60"), QStringLiteral("1.20-1.26")},
        {"85d5603d-2824-4b21-8044-34f441f4fce1", PackKind::Resource, QStringLiteral("chemistry_1.21.0"), QStringLiteral("1.21-1.26")},
        {"d19adffe-a2e1-4b02-8436-ca4583368c89", PackKind::Resource, QStringLiteral("chemistry_1.21.10"), QStringLiteral("1.21-1.26")},
        {"a4df0cb3-17be-4163-88d7-fcf7002b935d", PackKind::Resource, QStringLiteral("chemistry_1.21.20"), QStringLiteral("1.21-1.26")},
        {"b41c2785-c512-4a49-af56-3a87afd47c57", PackKind::Resource, QStringLiteral("chemistry_1.21.30"), QStringLiteral("1.21-1.26")},
        {"d34cfa4b-2ad1-453d-a0db-668b429a3ea0", PackKind::Resource, QStringLiteral("chemistry_1.26.40"), QStringLiteral("1.26")}
    };
    return refs;
}

QByteArray packManifestSha256(const Pack &pack)
{
    if (pack.path.isEmpty()) return {};
    const auto bytes = boundedRead(QDir(pack.path).filePath("manifest.json"), 1024 * 1024);
    if (bytes.isEmpty()) return {};
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

bool hasVerifiedBuiltinInventory(const QString &bedrockVersion, const BaselineInventory *baseline)
{
    if (baseline && !baseline->builtinKeys.isEmpty()) {
        if (!baseline->bedrockVersion.isEmpty() && !bedrockVersion.isEmpty()
            && baseline->bedrockVersion != bedrockVersion)
            return false; // Exact runtime-version baseline matching (reject stale baseline)
        return true;
    }
    const auto parsed = engineVersion(bedrockVersion);
    if (parsed.isNull())
        return false;
    return parsed >= QVersionNumber(1, 20, 0) && parsed <= QVersionNumber(1, 26, 999);
}

bool isVerifiedBuiltinPack(const Pack &pack, const QString &bedrockVersion, const BaselineInventory *baseline)
{
    if (!pack.world.isEmpty() || pack.uuid.isEmpty() || pack.kind == PackKind::Unsupported)
        return false;
    if (!hasVerifiedBuiltinInventory(bedrockVersion, baseline))
        return false;
    const QString key = builtinKey(pack.uuid, pack.kind);
    if (baseline && baseline->builtinKeys.contains(key)) {
        const QByteArray expectedHash = baseline->manifestHashes.value(key);
        if (!expectedHash.isEmpty()) {
            const QByteArray actualHash = packManifestSha256(pack);
            if (actualHash.isEmpty() || actualHash != expectedHash)
                return false; // Modified pack sharing official built-in UUID
        }
        return true;
    }
    if (baseline && !baseline->builtinKeys.isEmpty())
        return false; // Exact runtime baseline captured on disk, and this pack is not in it

    const auto parsed = engineVersion(bedrockVersion);
    if (parsed.isNull() || parsed < QVersionNumber(1, 20, 0) || parsed > QVersionNumber(1, 26, 999))
        return false;

    static const QSet<QString> refKeys = [] {
        QSet<QString> s;
        for (const auto &ref : builtinReferenceInventory())
            s.insert(builtinKey(ref.uuid, ref.kind));
        return s;
    }();
    return refKeys.contains(key);
}

BaselineInventory loadServerBaseline(const QString &serverDirectory)
{
    BaselineInventory result;
    if (serverDirectory.isEmpty()) return result;
    const QString path = QDir(serverDirectory).filePath(".endstone-manager/bds-baseline.json");
    if (!pathWithoutLinks(serverDirectory, ".endstone-manager/bds-baseline.json")) return result;
    const auto doc = QJsonDocument::fromJson(boundedRead(path, 2 * 1024 * 1024));
    if (!doc.isObject()) return result;
    const auto obj = doc.object();
    result.bedrockVersion = obj.value("bedrockVersion").toString();
    result.runtimeSource = obj.value("runtimeSource").toString();
    for (const auto &item : obj.value("builtinKeys").toArray()) {
        const QString k = item.toString().toLower();
        if (!k.isEmpty()) result.builtinKeys.insert(k);
    }
    const auto hashesObj = obj.value("manifestHashes").toObject();
    for (auto it = hashesObj.constBegin(); it != hashesObj.constEnd(); ++it) {
        if (it.value().isString())
            result.manifestHashes.insert(it.key().toLower(), it.value().toString().toLatin1());
    }
    return result;
}

QString saveServerBaseline(const QString &serverDirectory, const BaselineInventory &baseline)
{
    if (serverDirectory.isEmpty()) return trC("Server directory is missing.");
    const QString dirPath = QDir(serverDirectory).filePath(".endstone-manager");
    if (!QDir().mkpath(dirPath))
        return trC("Could not create baseline storage directory.");
    QStringList keys = baseline.builtinKeys.values();
    std::sort(keys.begin(), keys.end());
    QJsonObject hashesObj;
    for (auto it = baseline.manifestHashes.constBegin(); it != baseline.manifestHashes.constEnd(); ++it) {
        if (!it.value().isEmpty())
            hashesObj.insert(it.key(), QString::fromLatin1(it.value()));
    }
    const QByteArray payload = QJsonDocument(QJsonObject{
        {"schemaVersion", 2},
        {"bedrockVersion", baseline.bedrockVersion},
        {"runtimeSource", baseline.runtimeSource},
        {"builtinKeys", QJsonArray::fromStringList(keys)},
        {"manifestHashes", hashesObj}
    }).toJson(QJsonDocument::Compact);
    if (!saveBytes(QDir(dirPath).filePath("bds-baseline.json"), payload))
        return trC("Could not save clean BDS baseline.");
    return {};
}

QList<ProvenanceReceipt> loadProvenanceReceipts(const QString &serverDirectory)
{
    QList<ProvenanceReceipt> receipts;
    if (serverDirectory.isEmpty()) return receipts;
    const QString path = QDir(serverDirectory).filePath(".endstone-manager/marketplace-provenance.json");
    const QByteArray bytes = boundedRead(path, 2 * 1024 * 1024);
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
        return trC("Server directory is missing.");
    const QString dirPath = QDir(serverDirectory).filePath(".endstone-manager");
    if (!QDir().mkpath(dirPath))
        return trC("Could not create provenance storage directory.");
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
    if (!saveBytes(path, payload))
        return trC("Failed to save provenance receipt.");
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
    if (!saveBytes(path, payload))
        return trC("Failed to reconcile provenance storage.");
    return {};
}

QList<ClassifiedPack> classifyPacks(
    const ServerDefinition &server,
    const QList<Pack> &packs,
    const QList<ProvenanceReceipt> &receipts,
    const QHash<QString, WorldPacks> &worlds,
    const BaselineInventory *baseline)
{
    BaselineInventory diskBaseline;
    const BaselineInventory *effectiveBaseline = baseline;
    if (!effectiveBaseline) {
        diskBaseline = loadServerBaseline(server.directory);
        if (!diskBaseline.builtinKeys.isEmpty())
            effectiveBaseline = &diskBaseline;
    }

    QHash<QString, ProvenanceReceipt> byUuid;
    QHash<QString, ProvenanceReceipt> byPath;
    for (const auto &r : receipts) {
        if (!r.manifestUuid.isEmpty())
            byUuid.insert(r.manifestUuid.toLower(), r);
        if (!r.installedPath.isEmpty())
            byPath.insert(QDir::cleanPath(r.installedPath).toCaseFolded(), r);
    }

    const bool knownBaseline = hasVerifiedBuiltinInventory(server.minecraft, effectiveBaseline);
    QList<ClassifiedPack> result;
    result.reserve(packs.size());

    for (const auto &p : packs) {
        ClassifiedPack cp;
        cp.pack = p;
        if (cp.pack.bytes <= 4096 && !cp.pack.path.isEmpty())
            cp.pack.bytes = qMax(cp.pack.bytes, directorySizeBounded(cp.pack.path));

        for (auto it = worlds.cbegin(); it != worlds.cend(); ++it) {
            if (!p.world.isEmpty() && p.world != it.key()) continue;
            const auto &arr = (p.kind == PackKind::Behavior) ? it.value().behavior : it.value().resources;
            if (hasPack(arr, p)) cp.activeWorlds.append(it.key());
        }
        std::sort(cp.activeWorlds.begin(), cp.activeWorlds.end());

        const QString uuidKey = p.uuid.toLower();
        const QString pathKey = QDir::cleanPath(p.path).toCaseFolded();
        if (!uuidKey.isEmpty() && byUuid.contains(uuidKey)) {
            cp.receipt = byUuid.value(uuidKey);
            cp.hasReceipt = true;
        } else if (!pathKey.isEmpty() && byPath.contains(pathKey)) {
            cp.receipt = byPath.value(pathKey);
            cp.hasReceipt = true;
        }

        const bool hasBuiltinIdentity = isVerifiedBuiltinPack(p, server.minecraft, effectiveBaseline)
            && !cp.hasReceipt;
        const bool isLegacyManagerFolder = QFileInfo(p.path).fileName().startsWith("em_", Qt::CaseInsensitive);

        if (hasBuiltinIdentity) {
            cp.origin = ContentOrigin::VerifiedBuiltinBds;
            cp.protectedBuiltin = true;
            cp.originDetail = trC("Matched clean Minecraft BDS %1 reference manifest UUID.").arg(server.minecraft);
        } else if (!packUsable(p)) {
            cp.origin = ContentOrigin::InvalidOrConflicting;
            cp.originDetail = packStatus(p);
        } else if (!p.world.isEmpty()) {
            cp.origin = ContentOrigin::WorldLocalCustom;
            cp.originDetail = trC("World-local custom pack inside worlds/%1.").arg(p.world);
        } else if (cp.hasReceipt) {
            if (cp.receipt.installMethod == "manual" || cp.receipt.providerKey == "manual") {
                cp.origin = ContentOrigin::ManuallyInstalled;
                cp.originDetail = trC("Confirmed manually installed custom pack.");
            } else if (cp.receipt.installMethod == "marketplace" || isMarketplaceProviderKey(cp.receipt.providerKey)) {
                cp.origin = ContentOrigin::MarketplaceInstalled;
                cp.originDetail = trC("Installed via Marketplace (%1).").arg(cp.receipt.providerKey);
            } else {
                cp.origin = ContentOrigin::ManagerInstalled;
                cp.originDetail = trC("Imported by Endstone Manager.");
            }
        } else if (isLegacyManagerFolder) {
            cp.origin = ContentOrigin::ManagerInstalled;
            cp.originDetail = trC("Pre-receipt Endstone Manager import (legacy path identity).");
        } else if (knownBaseline) {
            cp.origin = ContentOrigin::ManuallyInstalled;
            cp.originDetail = trC("Absent from clean BDS %1 reference inventory; classified as manually added custom content.").arg(server.minecraft);
        } else {
            cp.origin = ContentOrigin::UnverifiedOrigin;
            cp.originDetail = server.minecraft.isEmpty()
                ? trC("Bedrock version is unknown and no baseline was captured; confirm origin manually.")
                : trC("No verified built-in baseline for Bedrock %1; review before treating as built-in or custom.").arg(server.minecraft);
        }
        result.append(std::move(cp));
    }
    return result;
}

QList<AddonGroup> groupRelatedPacks(const QList<ClassifiedPack> &classified)
{
    const int n = classified.size();
    QList<bool> visited(n, false);
    QList<AddonGroup> groups;

    for (int i = 0; i < n; ++i) {
        if (visited[i]) continue;
        visited[i] = true;
        QList<ClassifiedPack> members{classified[i]};

        // Connect transitive pairs by verified receipt or explicit manifest dependency (never name similarity)
        for (int queueIdx = 0; queueIdx < members.size(); ++queueIdx) {
            for (int j = 0; j < n; ++j) {
                if (visited[j]) continue;
                if (relatedByReceiptOrDependency(members[queueIdx], classified[j])) {
                    visited[j] = true;
                    members.append(classified[j]);
                }
            }
        }

        // Order Resource / Behavior deterministically (Behavior first)
        std::stable_sort(members.begin(), members.end(), [](const ClassifiedPack &a, const ClassifiedPack &b) {
            if (a.pack.kind != b.pack.kind)
                return a.pack.kind == PackKind::Behavior;
            return a.pack.name.localeAwareCompare(b.pack.name) < 0;
        });

        AddonGroup g;
        g.components = members;
        const auto &primary = members.first();
        g.id = !primary.pack.uuid.isEmpty() ? primary.pack.uuid + '/' + primary.pack.version : primary.pack.path;
        g.title = (primary.hasReceipt && !primary.receipt.title.isEmpty() && members.size() > 1)
            ? primary.receipt.title : primary.pack.name;
        g.description = primary.pack.description;
        g.version = primary.pack.version;
        g.origin = primary.origin;
        g.originDetail = primary.originDetail;
        g.protectedBuiltin = true;
        for (const auto &m : members) {
            if (!m.protectedBuiltin) g.protectedBuiltin = false;
            if (m.origin == ContentOrigin::InvalidOrConflicting) g.origin = ContentOrigin::InvalidOrConflicting;
            if (m.pack.kind == PackKind::Behavior) g.hasBehavior = true;
            if (m.pack.kind == PackKind::Resource) g.hasResource = true;
            if (!m.pack.scripts.isEmpty()) g.hasScripts = true;
            g.totalBytes += m.pack.bytes;
            if (g.installedAt == 0 || (m.pack.installed > 0 && m.pack.installed < g.installedAt))
                g.installedAt = m.pack.installed;
            for (const auto &w : m.activeWorlds)
                if (!g.activeWorlds.contains(w)) g.activeWorlds.append(w);
        }
        std::sort(g.activeWorlds.begin(), g.activeWorlds.end());
        g.summaryStatus = packStatus(primary.pack);
        for (const auto &m : members) {
            if (!packUsable(m.pack)) {
                g.summaryStatus = packStatus(m.pack);
                break;
            }
        }
        groups.append(std::move(g));
    }
    return groups;
}

InventoryCounts computeInventoryCounts(const QList<AddonGroup> &groups, const QString &selectedWorld)
{
    InventoryCounts counts;
    for (const auto &g : groups) {
        if (g.origin == ContentOrigin::VerifiedBuiltinBds) {
            ++counts.builtin;
            continue;
        }
        if (g.origin == ContentOrigin::UnverifiedOrigin)
            ++counts.unverified;
        else if (g.origin != ContentOrigin::InvalidOrConflicting)
            ++counts.custom;

        if (g.origin == ContentOrigin::InvalidOrConflicting || g.summaryStatus != "Checks Passed")
            ++counts.issues;

        const bool isActive = selectedWorld.isEmpty() ? !g.activeWorlds.isEmpty() : g.activeWorlds.contains(selectedWorld);
        if (isActive) ++counts.active;
        else ++counts.inactive;
    }
    return counts;
}

QString confirmPackOrigin(const ServerDefinition &server, const Pack &pack, ContentOrigin confirmedOrigin)
{
    if (server.directory.isEmpty() || pack.uuid.isEmpty())
        return trC("Invalid server or pack identity.");
    ProvenanceReceipt r;
    r.providerKey = (confirmedOrigin == ContentOrigin::ManagerInstalled) ? QStringLiteral("manager") : QStringLiteral("manual");
    r.installMethod = r.providerKey;
    r.listingId = pack.uuid;
    r.title = pack.name;
    r.version = pack.version;
    r.manifestUuid = pack.uuid;
    r.installedPath = pack.path;
    r.targetServerId = server.id;
    r.installedAt = QDateTime::currentDateTimeUtc();
    return recordProvenanceReceipt(server.directory, r);
}

QString reconcileProvenanceReceipts(const ServerDefinition &server, const QList<Pack> &packs, const QList<PluginInfo> &plugins)
{
    if (server.directory.isEmpty()) return {};
    const auto existing = loadProvenanceReceipts(server.directory);
    if (existing.isEmpty()) return {};

    QSet<QString> presentUuids;
    QSet<QString> presentPaths;
    QSet<QString> presentPkgIds;
    for (const auto &p : packs) {
        if (!p.uuid.isEmpty()) presentUuids.insert(p.uuid.toCaseFolded());
        if (!p.path.isEmpty()) presentPaths.insert(QDir::cleanPath(p.path).toCaseFolded());
    }
    for (const auto &pl : plugins) {
        if (!pl.packageId.isEmpty()) presentPkgIds.insert(pl.packageId.toCaseFolded());
        if (!pl.name.isEmpty()) presentPkgIds.insert(pluginIdentity(pl.name).toCaseFolded());
        if (!pl.path.isEmpty()) presentPaths.insert(QDir::cleanPath(pl.path).toCaseFolded());
    }

    QStringList staleKeys;
    for (const auto &r : existing) {
        const bool matchUuid = !r.manifestUuid.isEmpty() && presentUuids.contains(r.manifestUuid.toCaseFolded());
        const bool matchPath = !r.installedPath.isEmpty() && presentPaths.contains(QDir::cleanPath(r.installedPath).toCaseFolded());
        const bool matchPkg = !r.packageId.isEmpty() && presentPkgIds.contains(r.packageId.toCaseFolded());
        const bool matchList = !r.listingId.isEmpty() && (presentUuids.contains(r.listingId.toCaseFolded()) || presentPkgIds.contains(r.listingId.toCaseFolded()));
        if (!matchUuid && !matchPath && !matchPkg && !matchList) {
            if (!r.manifestUuid.isEmpty()) staleKeys.append(r.manifestUuid);
            else if (!r.installedPath.isEmpty()) staleKeys.append(r.installedPath);
            else if (!r.packageId.isEmpty()) staleKeys.append(r.packageId);
            else if (!r.listingId.isEmpty()) staleKeys.append(r.listingId);
        }
    }
    return removeProvenanceReceipts(server.directory, staleKeys);
}

bool isSafePluginConfigPath(const ServerDefinition &server, const QString &relative)
{
    if (server.directory.isEmpty() || !safeRelativePath(relative) || !pathWithoutLinks(server.directory, relative))
        return false;
    const QString norm = QDir::cleanPath(relative);
    const QString top = norm.section('/', 0, 0).toLower();
    if (top != "plugins" && top != "config" && top != "mods")
        return false;
    const QString ext = QFileInfo(norm).suffix().toLower();
    if (ext != "toml" && ext != "yaml" && ext != "yml" && ext != "json"
        && ext != "properties" && ext != "ini" && ext != "cfg" && ext != "txt")
        return false;
    for (const auto &part : norm.split('/'))
        if (part.startsWith('.')) return false;
    return true;
}

QString editPluginConfigFile(const ServerDefinition &server, const QString &relative,
                             const QByteArray &original, const QByteArray &updated)
{
    if (!isSafePluginConfigPath(server, relative))
        return trC("Unsafe or unsupported plugin configuration file path.");
    if (const auto err = validateConfig(relative, updated); !err.isEmpty())
        return err;
    Transaction tx(server.directory, QStringLiteral("Updated plugin config %1").arg(relative));
    if (!tx.error().isEmpty()) return tx.error();
    const QString abs = QDir(server.directory).filePath(relative);
    QFile f(abs);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 2 * 1024 * 1024 || f.readAll() != original)
        return trC("Configuration file changed on disk or exceeds size limit.");
    f.close();
    if (!tx.replaceFile(relative, updated))
        return trC("Could not stage configuration changes.");
    return tx.commit();
}

QStringList detectPluginConfigFiles(const ServerDefinition &server, const PluginInfo &plugin)
{
    if (server.directory.isEmpty()) return {};
    const QDir base(server.directory);
    QStringList candidates;
    QStringList folderNames;
    if (!plugin.name.isEmpty()) {
        folderNames << plugin.name << pluginIdentity(plugin.name);
        if (plugin.name.startsWith("endstone_", Qt::CaseInsensitive))
            folderNames << plugin.name.mid(9);
        if (plugin.name.startsWith("endstone-", Qt::CaseInsensitive))
            folderNames << plugin.name.mid(9);
    }
    const QString stem = QFileInfo(plugin.path).completeBaseName();
    if (!stem.isEmpty()) folderNames << stem;
    folderNames.removeDuplicates();

    const auto scanFolder = [&](const QString &relDir) {
        if (!safeRelativePath(relDir) || !pathWithoutLinks(server.directory, relDir)) return;
        const QFileInfo dirInfo(base.filePath(relDir));
        if (!dirInfo.isDir()) return;
        QDirIterator it(dirInfo.absoluteFilePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        int scanned = 0;
        while (it.hasNext() && ++scanned <= 128) {
            const QString abs = it.next();
            const QString rel = base.relativeFilePath(abs);
            if (isSafePluginConfigPath(server, rel) && !candidates.contains(rel))
                candidates.append(rel);
        }
    };

    if (!plugin.path.isEmpty() && QFileInfo(plugin.path).isDir())
        scanFolder(base.relativeFilePath(plugin.path));
    for (const auto &name : folderNames) {
        for (const auto &prefix : {QStringLiteral("plugins/"), QStringLiteral("config/"), QStringLiteral("mods/")})
            scanFolder(prefix + name);
        for (const auto &ext : {".toml", ".yml", ".yaml", ".json", ".ini"}) {
            const QString rel = QStringLiteral("plugins/%1%2").arg(name, QString::fromLatin1(ext));
            if (isSafePluginConfigPath(server, rel) && QFileInfo(base.filePath(rel)).isFile() && !candidates.contains(rel))
                candidates.append(rel);
        }
    }
    std::sort(candidates.begin(), candidates.end());
    return candidates;
}

} // namespace content
