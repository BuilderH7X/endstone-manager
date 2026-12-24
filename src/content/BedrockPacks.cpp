#include "content/BedrockPacks.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QDir>
#include <QDateTime>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <array>
#include <algorithm>
#include <list>

namespace content {
namespace {
constexpr qint64 documentLimit = 2 * 1024 * 1024;
constexpr std::size_t manifestCacheLimit = 512;

struct ManifestCacheEntry {
    QString key;
    qint64 fileSize = -1;
    qint64 mtimeNsOrMs = -1;
    qint64 ctimeMs = -1;
    Pack pack;
};

struct ManifestCacheState {
    QMutex mutex;
    std::list<ManifestCacheEntry> lru;
    QHash<QString, std::list<ManifestCacheEntry>::iterator> index;
    quint64 hits = 0;
    quint64 misses = 0;
};

ManifestCacheState &manifestCache()
{
    static ManifestCacheState state;
    return state;
}

Pack cacheLookupOrInsert(const QString &key, qint64 fileSize, qint64 mtimeMs, qint64 ctimeMs, bool *hit)
{
    auto &c = manifestCache();
    QMutexLocker lock(&c.mutex);
    auto it = c.index.find(key);
    if (it != c.index.end()) {
        const auto &e = *(it.value());
        if (e.fileSize == fileSize && e.mtimeNsOrMs == mtimeMs && e.ctimeMs == ctimeMs) {
            c.lru.splice(c.lru.begin(), c.lru, it.value());
            ++c.hits;
            *hit = true;
            return c.lru.front().pack;
        }
        c.lru.erase(it.value());
        c.index.erase(it);
    }
    ++c.misses;
    *hit = false;
    return {};
}

void cacheStore(const QString &key, qint64 fileSize, qint64 mtimeMs, qint64 ctimeMs, const Pack &pack)
{
    if (!pack.scripts.isEmpty())
        return; // Script entries reference external .js files whose existence can change independently.
    auto &c = manifestCache();
    QMutexLocker lock(&c.mutex);
    auto it = c.index.find(key);
    if (it != c.index.end()) {
        c.lru.erase(it.value());
        c.index.erase(it);
    }
    if (c.lru.size() >= manifestCacheLimit) {
        c.index.remove(c.lru.back().key);
        c.lru.pop_back();
    }
    c.lru.push_front(ManifestCacheEntry{key, fileSize, mtimeMs, ctimeMs, pack});
    c.index.insert(key, c.lru.begin());
}
struct Location { const char *folder; const char *references; PackKind kind; };
constexpr std::array locations{Location{"behavior_packs", "world_behavior_packs.json", PackKind::Behavior},
                               Location{"resource_packs", "world_resource_packs.json", PackKind::Resource}};

QString join(const QString &root, const QString &name) { return QDir(root).filePath(name); }
QString uuid(const QJsonValue &value)
{
    auto text = value.toString();
    static const QRegularExpression format("^[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$");
    return format.match(text).hasMatch() && !QUuid(text).isNull() ? text.toLower() : QString{};
}

QString version(const QJsonValue &value, bool semantic = false)
{
    if (value.isString()) {
        const auto text = value.toString().trimmed();
        if (semantic) {
            static const QRegularExpression pattern("^(0|[1-9][0-9]{0,7})(\\.(0|[1-9][0-9]{0,7})){1,2}(-[a-zA-Z0-9.-]{1,64})?$");
            return pattern.match(text).hasMatch() ? text : QString{};
        }
        static const QRegularExpression dotPattern("^(\\d{1,4})\\.(\\d{1,4})(?:\\.(\\d{1,4}))?(?:\\.(\\d{1,4}))?(?:-[0-9A-Za-z._-]+)?$");
        const auto m = dotPattern.match(text);
        if (!m.hasMatch()) return {};
        return QVersionNumber({m.captured(1).toInt(), m.captured(2).toInt(),
                               m.captured(3).isEmpty() ? 0 : m.captured(3).toInt()}).toString();
    }
    const auto array = value.toArray();
    if (array.size() < 2 || array.size() > 3) return {};
    QList<int> parts;
    for (const auto &entry : array) {
        const auto piece = entry.toInt(-1);
        if (piece < 0 || piece > 99999999) return {};
        parts.append(piece);
    }
    while (parts.size() < 3) parts.append(0);
    return QVersionNumber(parts).toString();
}

void add(Pack &pack, Finding finding, const char *code, QString field, QString message)
{
    pack.issues.append({finding, QString::fromLatin1(code), std::move(field), std::move(message)});
}

QString localized(const QString &directory, const QString &label)
{
    if (label.isEmpty() || !pathWithoutLinks(directory, "texts/en_US.lang")) return label;
    const auto translations = boundedRead(join(directory, "texts/en_US.lang"), 256 * 1024);
    const auto prefix = label.toUtf8() + '=';
    for (const auto &line : translations.split('\n'))
        if (line.startsWith(prefix)) return QString::fromUtf8(line.sliced(prefix.size()).trimmed()).left(1000);
    return label;
}

void checkScript(Pack &pack, const PackDependency &dependency, const QVersionNumber &target)
{
    const auto &module = dependency.module;
    const auto &request = dependency.version;
    if (request.endsWith("-internal")) {
        add(pack, Finding::Unsupported, "script_internal", module, QStringLiteral("Internal Script API modules are unavailable to ordinary packs."));
        return;
    }
    if (request.contains('-')) {
        add(pack, Finding::Experimental, "script_experimental", module,
            QStringLiteral("%1 requires Beta APIs / Experimental Gameplay enabled in world settings.").arg(request));
        return;
    }
    const bool knownScriptModule = (module == "@minecraft/server" || module == "@minecraft/server-ui"
        || module == "@minecraft/server-common" || module == "@minecraft/server-gametest"
        || module == "@minecraft/server-net" || module == "@minecraft/server-admin");
    if (!knownScriptModule) {
        add(pack, Finding::Unknown, "script_catalog", module,
            QStringLiteral("Script module %1 is not in the built-in catalog (%2); inspect before activating.").arg(module, request));
        return;
    }

    const auto requested = QVersionNumber::fromString(request);
    if (module == "@minecraft/server" && target >= QVersionNumber(1, 26, 60) && target <= QVersionNumber(1, 26, 70)) {
        if (requested.majorVersion() == 2 && requested > QVersionNumber(2, 11, 0))
            add(pack, Finding::Incompatible, "script_newer", module,
                QStringLiteral("Requested %1 exceeds the verified 2.11.0 stable API for Bedrock 26.60–26.70.").arg(request));
        else if (requested.majorVersion() == 1)
            add(pack, Finding::Warning, "script_legacy_major", module,
                QStringLiteral("Requested legacy Script API %1; verify compatibility on newer Bedrock servers.").arg(request));
        else if (requested.majorVersion() != 2)
            add(pack, Finding::Unknown, "script_major", module,
                QStringLiteral("Unrecognized Script API major version %1; verify at runtime.").arg(request));
    } else if (module == "@minecraft/server-ui" && requested.majorVersion() > 2) {
        add(pack, Finding::Warning, "script_ui_newer", module,
            QStringLiteral("Requested UI Script API %1 may require a newer server release.").arg(request));
    }
}

QString references(const QString &world, const Location &location)
{
    return QStringLiteral("worlds/%1/%2").arg(world, location.references);
}

bool singleWorld(const QString &world) { return safeRelativePath(world) && !world.contains('/'); }
QJsonArray &entries(WorldPacks &world, PackKind kind) { return kind == PackKind::Behavior ? world.behavior : world.resources; }
const QJsonArray &entries(const WorldPacks &world, PackKind kind) { return kind == PackKind::Behavior ? world.behavior : world.resources; }

bool saveReferences(Transaction &transaction, const QString &world, const WorldPacks &changes)
{
    for (const auto &location : locations) {
        const auto &list = entries(changes, location.kind);
        const auto &original = location.kind == PackKind::Behavior ? changes.originalBehavior : changes.originalResources;
        if (list == QJsonDocument::fromJson(original).array()) continue;
        if (!transaction.replaceFile(references(world, location), QJsonDocument(list).toJson()))
            return false;
    }
    return true;
}

void scanPacks(QList<Pack> &result, const QString &root, const QString &scan, const QString &engine, const QString &world)
{
    if (!pathWithoutLinks(root, scan)) return;
    QDir folder(join(root, scan));
    for (const auto &pack : folder.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (result.size() >= 4000) break;
        const auto relative = scan + '/' + pack.fileName();
        if (!pathWithoutLinks(root, relative) || !QFileInfo::exists(join(pack.absoluteFilePath(), "manifest.json"))) continue;
        auto value = parseManifest(pack.absoluteFilePath(), engine);
        value.world = world;
        const auto expected = scan.endsWith("behavior_packs") ? PackKind::Behavior : PackKind::Resource;
        if (value.kind != PackKind::Unsupported && value.kind != expected)
            add(value, Finding::Incompatible, "folder_type", scan, QStringLiteral("The manifest module type differs from the installation directory."));
        result.append(std::move(value));
    }
}

QString manifestKey(const QJsonObject &entry)
{
    const auto id = uuid(entry.value("pack_id"));
    const auto v = version(entry.value("version"), true);
    return id.isEmpty() || v.isEmpty() ? QString{} : id + '/' + v;
}
}

QVersionNumber engineVersion(const QString &reported)
{
    QString clean = reported.trimmed();
    if (clean.isEmpty() || clean.contains(QStringLiteral("java"), Qt::CaseInsensitive))
        return {};
    static const QRegularExpression prefixRe(QStringLiteral(R"(^(?:bedrock\s*(?:edition)?|mcpe|v|>=|<=|~|\^|=|\s)+)"), QRegularExpression::CaseInsensitiveOption);
    clean.remove(prefixRe);
    clean.replace(QStringLiteral(".x"), QStringLiteral(".0"), Qt::CaseInsensitive);
    clean.replace(QStringLiteral(".*"), QStringLiteral(".0"));
    clean = clean.trimmed();
    static const QRegularExpression pattern("^(\\d{1,4})\\.(\\d{1,4})(?:\\.(\\d{1,4}))?(?:\\.(\\d{1,4}))?$");
    const auto parsed = pattern.match(clean);
    if (!parsed.hasMatch()) return {};
    const auto a = parsed.captured(1).toInt(), b = parsed.captured(2).toInt();
    const auto c = parsed.captured(3).isEmpty() ? 0 : parsed.captured(3).toInt();
    if (a == 1) return QVersionNumber(a, b, c);
    if (a >= 26 && parsed.captured(4).isEmpty()) return QVersionNumber(1, a, b);
    return {};
}

QString packStatus(const Pack &pack)
{
    for (const auto &[finding, title] : {std::pair{Finding::Unsupported, "Unsupported"},
         {Finding::Incompatible, "Incompatible"}, {Finding::Missing, "Missing Dependency"},
         {Finding::Conflict, "Potential Conflict"}, {Finding::Experimental, "Requires Experimental"},
         {Finding::Warning, "Compatible with Warnings"}, {Finding::Unknown, "Unknown"}}) {
        if (std::ranges::any_of(pack.issues, [finding](const PackIssue &issue) { return issue.finding == finding; }))
            return QString::fromLatin1(title);
    }
    return QStringLiteral("Checks Passed");
}

bool packUsable(const Pack &pack)
{
    return pack.kind != PackKind::Unsupported && !std::ranges::any_of(pack.issues, [](const PackIssue &issue) {
        return issue.finding == Finding::Unsupported || issue.finding == Finding::Incompatible || issue.finding == Finding::Missing;
    });
}

Pack parseManifest(const QString &directory, const QString &engine)
{
    Pack pack;
    pack.path = directory;
    pack.name = QFileInfo(directory).fileName();
    if (!pathWithoutLinks(directory, "manifest.json")) {
        add(pack, Finding::Incompatible, "manifest_link", "manifest.json", "The manifest path is a link.");
        return pack;
    }
    const QFileInfo file(join(directory, "manifest.json"));
    const qint64 fileSize = file.size();
    const qint64 mtimeMs = file.lastModified().toMSecsSinceEpoch();
    const qint64 ctimeMs = file.metadataChangeTime().toMSecsSinceEpoch();
    const QString cacheKey = QDir::cleanPath(file.absoluteFilePath()) + QLatin1Char('|') + engine;
    if (file.isFile()) {
        bool hit = false;
        Pack cached = cacheLookupOrInsert(cacheKey, fileSize, mtimeMs, ctimeMs, &hit);
        if (hit) {
            cached.path = directory;
            return cached;
        }
    }
    pack.installed = file.birthTime().toMSecsSinceEpoch();
    pack.bytes = fileSize;
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(boundedRead(file.filePath(), documentLimit), &error);
    if (!doc.isObject()) {
        add(pack, Finding::Incompatible, "manifest_json", "manifest.json", error.errorString());
        return pack;
    }
    pack.manifest = doc.object();
    const auto header = pack.manifest.value("header").toObject();
    const auto format = pack.manifest.value("format_version").toInt(-1);
    if (format < 1 || format > 3) {
        add(pack, Finding::Unsupported, "manifest_format", "format_version",
            QStringLiteral("Unsupported manifest format_version %1 (expected 1, 2, or 3).").arg(format));
        return pack;
    }
    if (format == 1) {
        add(pack, Finding::Warning, "manifest_legacy_format", "format_version",
            QStringLiteral("Uses legacy Bedrock format_version 1; verify behavior on modern Bedrock servers."));
    } else if (format == 3) {
        add(pack, Finding::Warning, "manifest_v3_format", "format_version",
            QStringLiteral("Uses newer manifest format_version 3; verify schema compatibility on this server."));
    }
    pack.name = localized(directory, header.value("name").toString().left(300));
    if (pack.name.isEmpty()) pack.name = QFileInfo(directory).fileName();
    pack.description = localized(directory, header.value("description").toString().left(1000));
    pack.uuid = uuid(header.value("uuid"));
    pack.rawVersion = header.value("version");
    pack.version = version(pack.rawVersion);
    pack.minimumEngine = version(header.value("min_engine_version"));
    if (pack.uuid.isEmpty() || pack.version.isEmpty())
        add(pack, Finding::Incompatible, "header_fields", "header", "Valid UUID and version are required in header.");

    const auto modules = pack.manifest.value("modules").toArray();
    QSet<QString> ids;
    if (!pack.uuid.isEmpty()) ids.insert(pack.uuid);
    QSet<PackKind> kinds;
    for (const auto &entry : modules) {
        const auto module = entry.toObject();
        const auto id = uuid(module.value("uuid"));
        const auto type = module.value("type").toString();
        if (id.isEmpty() || ids.contains(id) || version(module.value("version")).isEmpty())
            add(pack, Finding::Incompatible, "module_identity", "modules", "Module UUIDs must be unique and carry a valid version.");
        ids.insert(id);
        if (type == "resources" || type == "client_data") kinds.insert(PackKind::Resource);
        else if (type == "data" || type == "script") kinds.insert(PackKind::Behavior);
        else kinds.insert(PackKind::Unsupported);
        if (type == "script") {
            const auto path = module.value("entry").toString();
            if (module.value("language").toString() != "javascript" || !pathWithoutLinks(directory, path)
                || !path.endsWith(".js", Qt::CaseInsensitive) || !QFileInfo(join(directory, path)).isFile())
                add(pack, Finding::Incompatible, "script_entry", "modules/entry", QStringLiteral("Missing or unsafe JavaScript entry: %1").arg(path));
            else pack.scripts.append(path);
        }
    }
    if (kinds.size() != 1 || kinds.contains(PackKind::Unsupported))
        add(pack, Finding::Unsupported, "pack_type", "modules", "Expected one supported Behavior Pack or Resource Pack type.");
    else pack.kind = *kinds.begin();

    const auto target = engineVersion(engine);
    if (pack.minimumEngine.isEmpty()) {
        if (pack.kind == PackKind::Resource || format == 1)
            add(pack, Finding::Warning, "engine_unspecified", "min_engine_version",
                QStringLiteral("No min_engine_version declared; resource and legacy packs generally load on newer BDS releases."));
        else
            add(pack, Finding::Unknown, "engine_unspecified", "min_engine_version",
                QStringLiteral("No min_engine_version declared; test in a disposable world copy."));
    } else if (target.isNull()) {
        add(pack, Finding::Unknown, "engine_unknown", "min_engine_version", "Select a server with a verified Bedrock version.");
    } else if (QVersionNumber::fromString(pack.minimumEngine) > target) {
        add(pack, Finding::Incompatible, "engine_too_old", "min_engine_version",
            QStringLiteral("Pack requires Bedrock %1 or newer. Server reports %2.").arg(pack.minimumEngine, engine));
    }
    for (const auto &entry : pack.manifest.value("dependencies").toArray()) {
        const auto object = entry.toObject();
        PackDependency dep{uuid(object.value("uuid")), object.value("module_name").toString(),
            version(object.value("version"), object.contains("module_name"))};
        if (dep.version.isEmpty() || dep.uuid.isEmpty() == dep.module.isEmpty()) {
            add(pack, Finding::Incompatible, "dependency_identity", "dependencies", "Expected a valid UUID or Script API module and version.");
            continue;
        }
        if (!dep.module.isEmpty()) checkScript(pack, dep, target);
        pack.dependencies.append(std::move(dep));
    }
    if (file.isFile())
        cacheStore(cacheKey, fileSize, mtimeMs, ctimeMs, pack);
    return pack;
}

QStringList listWorlds(const QString &root)
{
    if (!pathWithoutLinks(root, "worlds")) return {};
    QStringList worlds;
    for (const auto &folder : QDir(join(root, "worlds")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (singleWorld(folder.fileName()) && pathWithoutLinks(root, "worlds/" + folder.fileName())
            && QFileInfo(join(folder.absoluteFilePath(), "level.dat")).isFile())
            worlds.append(folder.fileName());
    }
    return worlds;
}

WorldPacks worldPacks(const QString &root, const QString &world)
{
    WorldPacks result;
    if (!singleWorld(world) || !pathWithoutLinks(root, "worlds/" + world + "/level.dat")
        || !QFileInfo(join(root, "worlds/" + world + "/level.dat")).isFile()) {
        result.error = QStringLiteral("The selected world is unavailable or unsafe.");
        return result;
    }
    for (const auto &location : locations) {
        const auto relative = references(world, location);
        if (!pathWithoutLinks(root, relative)) { result.error = QStringLiteral("A world reference file is a link."); return result; }
        const auto path = join(root, relative);
        const bool exists = QFileInfo::exists(path);
        auto &original = location.kind == PackKind::Behavior ? result.originalBehavior : result.originalResources;
        (location.kind == PackKind::Behavior ? result.behaviorExists : result.resourcesExist) = exists;
        if (!exists) continue;
        original = boundedRead(path, documentLimit);
        const auto doc = QJsonDocument::fromJson(original);
        if (!doc.isArray() || doc.array().size() > 4000) {
            result.error = QStringLiteral("Cannot safely edit %1 because its pack references are invalid.").arg(location.references);
            return result;
        }
        entries(result, location.kind) = doc.array();
    }
    return result;
}

QList<Pack> installedPacks(const ServerDefinition &server)
{
    QList<Pack> result;
    for (const auto &location : locations) scanPacks(result, server.directory, location.folder, server.minecraft, {});
    for (const auto &world : listWorlds(server.directory))
        for (const auto &location : locations)
            scanPacks(result, server.directory, QStringLiteral("worlds/%1/%2").arg(world, location.folder), server.minecraft, world);
    analyzePacks(result);
    return result;
}

PackImport inspectPacks(const QString &source, const ServerDefinition &server, const std::atomic_bool *cancel)
{
    PackImport result;
    result.source = source;
    result.staging = std::make_shared<QTemporaryDir>();
    if (!result.staging->isValid()) { result.error = QStringLiteral("Could not create staging."); return result; }
    const auto root = result.staging->path();
    if (QFileInfo(source).isDir()) {
        if (!copyTree(source, join(root, "content"), result.error, cancel, true)) return result;
    } else {
        const auto suffix = QFileInfo(source).suffix().toLower();
        if (suffix != "mcaddon" && suffix != "mcpack" && suffix != "zip") {
            result.error = QStringLiteral("Select an MCPACK, MCADDON, ZIP, or unpacked Bedrock pack directory.");
            return result;
        }
        result.digest = sha256File(source);
        if (result.digest.isEmpty()) { result.error = QStringLiteral("Could not hash the source archive."); return result; }
        result.error = extractPacks(source, root, {}, cancel);
        if (!result.error.isEmpty()) return result;
        if (sha256File(source) != result.digest) {
            result.error = QStringLiteral("The source archive changed during inspection.");
            return result;
        }
    }
    QDirIterator manifests(root, {"manifest.json"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (manifests.hasNext()) {
        if ((cancel && cancel->load()) || result.packs.size() >= 128) {
            result.error = QStringLiteral("The operation was cancelled or the bundle contains more than 128 packs.");
            return result;
        }
        const QFileInfo file(manifests.next());
        if (!pathWithoutLinks(root, QDir(root).relativeFilePath(file.filePath()))) continue;
        result.packs.append(parseManifest(file.absolutePath(), server.minecraft));
    }
    if (result.packs.isEmpty()) result.error = QStringLiteral("No Bedrock manifest.json was found in the archive or directory.");
    analyzePacks(result.packs, installedPacks(server));
    return result;
}

void analyzePacks(QList<Pack> &packs, const QList<Pack> &alreadyInstalled)
{
    QMultiHash<QString, QString> versions;
    for (auto &pack : packs)
        pack.issues.removeIf([](const PackIssue &item) {
            return item.code == "duplicate_version" || item.code == "parallel_versions"
                || item.code == "missing_dependency" || item.code == "dependency_version";
        });
    for (const auto &pack : alreadyInstalled)
        if (!pack.uuid.isEmpty() && packUsable(pack)) versions.insert(pack.uuid, pack.version);
    QHash<QString, int> imported;
    for (const auto &pack : packs) if (!pack.uuid.isEmpty()) {
        if (packUsable(pack)) versions.insert(pack.uuid, pack.version);
        ++imported[pack.key()];
    }
    for (auto &pack : packs) {
        const auto matching = versions.values(pack.uuid);
        if (imported.value(pack.key()) > 1)
            add(pack, Finding::Conflict, "duplicate_version", "header/uuid", "Another pack has the same UUID and version.");
        else if (QSet<QString>(matching.cbegin(), matching.cend()).size() > 1)
            add(pack, Finding::Warning, "parallel_versions", "header/version", "Multiple versions share this UUID. Select the intended world version.");
        for (const auto &dep : pack.dependencies) {
            if (dep.uuid.isEmpty()) continue;
            const auto found = versions.values(dep.uuid);
            if (!found.contains(dep.version))
                add(pack, Finding::Missing, found.isEmpty() ? "missing_dependency" : "dependency_version", "dependencies",
                    QStringLiteral("Requires %1 version %2. Available versions: %3").arg(dep.uuid, dep.version, found.join(", ")));
        }
    }
}

bool hasPack(const QJsonArray &references, const Pack &pack)
{
    return std::ranges::any_of(references, [&pack](const QJsonValue &value) { return manifestKey(value.toObject()) == pack.key(); });
}

void clearManifestCache()
{
    auto &c = manifestCache();
    QMutexLocker lock(&c.mutex);
    c.lru.clear();
    c.index.clear();
    c.hits = 0;
    c.misses = 0;
}

std::pair<quint64, quint64> manifestCacheStats()
{
    auto &c = manifestCache();
    QMutexLocker lock(&c.mutex);
    return {c.hits, c.misses};
}

QString activatePack(WorldPacks &world, const Pack &pack, const QList<Pack> &available, bool dependencies)
{
    WorldPacks next = world;
    QSet<QString> visited;
    QHash<QString, QString> selectedVersions;
    const auto addPack = [&](auto &&self, const Pack &value) -> QString {
        if (!packUsable(value)) return QStringLiteral("Static checks block activation of %1.").arg(value.name);
        if (visited.contains(value.key())) return {};
        if (selectedVersions.contains(value.uuid) && selectedVersions.value(value.uuid) != value.version)
            return QStringLiteral("Dependencies require incompatible versions of %1.").arg(value.uuid);
        selectedVersions.insert(value.uuid, value.version);
        visited.insert(value.key());
        auto &list = entries(next, value.kind);
        if (!hasPack(list, value)) {
            for (int index = 0; index < list.size(); ++index) {
                if (uuid(list[index].toObject().value("pack_id")) != value.uuid) continue;
                auto replacement = list[index].toObject();
                replacement.insert("version", value.rawVersion);
                list.replace(index, replacement);
                break;
            }
            if (!hasPack(list, value))
                list.append(QJsonObject{{"pack_id", value.uuid}, {"version", value.rawVersion}});
        }
        for (const auto &dep : value.dependencies) {
            if (dep.uuid.isEmpty()) continue;
            const auto required = std::ranges::find_if(available, [&dep](const Pack &candidate) {
                return candidate.uuid == dep.uuid && candidate.version == dep.version && packUsable(candidate);
            });
            if (required == available.cend()) return QStringLiteral("Activation is missing dependency %1 %2.").arg(dep.uuid, dep.version);
            if (dependencies) {
                if (const auto error = self(self, *required); !error.isEmpty()) return error;
            } else if (!hasPack(entries(next, required->kind), *required)) {
                return QStringLiteral("Activate dependency %1 for this world first.").arg(required->name);
            }
        }
        return {};
    };
    const auto error = addPack(addPack, pack);
    if (error.isEmpty()) world = std::move(next);
    return error;
}

QString writeWorldPacks(const ServerDefinition &server, const QString &world, const WorldPacks &changes)
{
    Transaction transaction(server.directory, QStringLiteral("Changed pack activation for %1").arg(world));
    if (!transaction.error().isEmpty()) return transaction.error();
    const auto current = worldPacks(server.directory, world);
    if (!current.error.isEmpty()) return current.error;
    if (current.originalBehavior != changes.originalBehavior || current.originalResources != changes.originalResources
        || current.behaviorExists != changes.behaviorExists || current.resourcesExist != changes.resourcesExist)
        return QStringLiteral("Pack references changed on disk. Reload before applying changes.");
    if (current.behavior == changes.behavior && current.resources == changes.resources)
        return QStringLiteral("No world pack changes are pending.");
    const auto packs = installedPacks(server);
    for (const auto &pack : packs) {
        if (!pack.world.isEmpty() && pack.world != world) continue;
        if (!hasPack(entries(changes, pack.kind), pack)) continue;
        for (const auto &dep : pack.dependencies) {
            if (dep.uuid.isEmpty()) continue;
            if (!std::ranges::any_of(packs, [&](const Pack &other) {
                return (other.world.isEmpty() || other.world == world) && other.uuid == dep.uuid && other.version == dep.version
                    && hasPack(entries(changes, other.kind), other);
            })) return QStringLiteral("World change would leave %1 without dependency %2 %3.").arg(pack.name, dep.uuid, dep.version);
        }
    }
    if (const auto error = transaction.backupWorld("worlds/" + world); !error.isEmpty()) return error;
    if (!saveReferences(transaction, world, changes)) return QStringLiteral("Could not stage the world pack references.");
    return transaction.commit();
}

QString installPacks(const ServerDefinition &server, const PackImport &bundle, const QString &activateWorld)
{
    if (!bundle.error.isEmpty() || !bundle.staging || bundle.packs.isEmpty()) return QStringLiteral("No inspected add-on bundle.");
    Transaction transaction(server.directory, QStringLiteral("Installed %1 Bedrock pack(s)").arg(bundle.packs.size()));
    if (!transaction.error().isEmpty()) return transaction.error();
    auto installed = installedPacks(server);
    auto proposed = bundle.packs;
    analyzePacks(proposed, installed);
    auto world = activateWorld.isEmpty() ? WorldPacks{} : worldPacks(server.directory, activateWorld);
    if (!world.error.isEmpty()) return world.error;
    QSet<QString> identities;
    for (const auto &pack : proposed) {
        if (!packUsable(pack) || identities.contains(pack.key())
            || std::ranges::any_of(installed, [&](const Pack &other) { return other.world.isEmpty() && other.key() == pack.key(); }))
            return QStringLiteral("Installation is blocked for %1. Resolve invalid checks or an existing UUID/version first.").arg(pack.name);
        identities.insert(pack.key());
    }
    auto all = installed;
    all.removeIf([&](const Pack &value) { return !value.world.isEmpty() && value.world != activateWorld; });
    all.append(proposed);
    if (!activateWorld.isEmpty()) {
        for (const auto &pack : proposed)
            if (const auto error = activatePack(world, pack, all, true); !error.isEmpty()) return error;
        if (const auto error = transaction.backupWorld("worlds/" + activateWorld); !error.isEmpty()) return error;
    }
    int index = 0;
    for (const auto &pack : proposed) {
        const auto path = QStringLiteral("%1/em_%2_%3").arg(pack.kind == PackKind::Behavior ? "behavior_packs" : "resource_packs",
                                                           pack.uuid, pack.version);
        if (QFileInfo::exists(join(server.directory, path))) return QStringLiteral("The destination exists: %1").arg(path);
        auto stage = join(transaction.directory(), QStringLiteral("pack-%1").arg(++index));
        QString error;
        if (!copyTree(pack.path, stage, error, nullptr, true)) return error;
        if (!transaction.replaceFromStage(stage, path)) return QStringLiteral("Could not stage the pack directory.");
    }
    if (!activateWorld.isEmpty() && !saveReferences(transaction, activateWorld, world))
        return QStringLiteral("Could not stage world activation.");
    const auto commitErr = transaction.commit();
    if (commitErr.isEmpty()) {
        QStringList uuids;
        for (const auto &pack : proposed)
            if (!pack.uuid.isEmpty()) uuids.append(pack.uuid);
        for (const auto &pack : proposed) {
            ProvenanceReceipt r;
            r.providerKey = QStringLiteral("import");
            r.installMethod = bundle.source.startsWith("https://", Qt::CaseInsensitive) ? QStringLiteral("marketplace") : QStringLiteral("import");
            r.listingId = pack.uuid;
            r.title = pack.name;
            r.version = pack.version;
            r.manifestUuid = pack.uuid;
            r.installedPath = QDir(server.directory).filePath(QStringLiteral("%1/em_%2_%3")
                .arg(pack.kind == PackKind::Behavior ? "behavior_packs" : "resource_packs", pack.uuid, pack.version));
            r.downloadUrl = bundle.source;
            r.installedSha256 = bundle.digest;
            r.targetServerId = server.id;
            r.relatedPackIds = uuids;
            r.installedAt = QDateTime::currentDateTimeUtc();
            recordProvenanceReceipt(server.directory, r);
        }
    }
    return commitErr;
}

QString removePack(const ServerDefinition &server, const Pack &pack)
{
    if (pack.uuid.isEmpty() || pack.kind == PackKind::Unsupported) return QStringLiteral("Select a recognized pack.");
    const auto baseline = loadServerBaseline(server.directory);
    if (isVerifiedBuiltinPack(pack, server.minecraft, baseline.builtinKeys.isEmpty() ? nullptr : &baseline))
        return QStringLiteral("Built-in Minecraft BDS packs are protected and cannot be uninstalled.");
    Transaction transaction(server.directory, QStringLiteral("Removed pack %1").arg(pack.name));
    if (!transaction.error().isEmpty()) return transaction.error();
    QStringList affected;
    for (const auto &worldName : listWorlds(server.directory)) {
        const auto world = worldPacks(server.directory, worldName);
        if (!world.error.isEmpty() || hasPack(entries(world, pack.kind), pack)) affected.append(worldName);
    }
    if (!affected.isEmpty()) return QStringLiteral("Deactivate the pack or repair references in these worlds first: %1").arg(affected.join(", "));
    for (const auto &other : installedPacks(server)) {
        if (other.path == pack.path) continue;
        if (std::ranges::any_of(other.dependencies, [&](const PackDependency &dep) {
            return dep.uuid == pack.uuid && dep.version == pack.version;
        })) return QStringLiteral("Another installed pack requires this version: %1").arg(other.name);
    }
    const auto relative = transaction.relative(pack.path);
    const auto fresh = parseManifest(pack.path, server.minecraft);
    if (fresh.key() != pack.key() || !transaction.remove(relative))
        return QStringLiteral("The pack changed on disk or its path is unsafe.");
    const auto commitErr = transaction.commit();
    if (commitErr.isEmpty())
        removeProvenanceReceipts(server.directory, {pack.uuid, pack.path});
    return commitErr;
}

QStringList contentConflicts(const QList<Pack> &packs, const std::atomic_bool *cancel)
{
    QHash<QString, QString> owners;
    QStringList conflicts;
    int files = 0;
    for (const auto &pack : packs) {
        QDirIterator iterator(pack.path, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            if ((cancel && cancel->load()) || ++files > 50000 || conflicts.size() >= 500) {
                conflicts.append("Scan stopped at its safety limit or was cancelled.");
                return conflicts;
            }
            const QFileInfo file(iterator.next());
            const auto relative = QDir(pack.path).relativeFilePath(file.filePath());
            if (!pathWithoutLinks(pack.path, relative)) continue;
            const auto root = relative.section('/', 0, 0).toLower();
            static const QSet<QString> formats{"entities", "entity", "blocks", "items", "recipes", "loot_tables",
                "animations", "animation_controllers", "textures", "functions", "spawn_rules", "render_controllers"};
            if (!formats.contains(root)) continue;
            QStringList keys{QStringLiteral("path %1").arg(relative.toCaseFolded())};
            if (file.suffix().compare("json", Qt::CaseInsensitive) == 0) {
                const auto object = QJsonDocument::fromJson(boundedRead(file.filePath(), documentLimit)).object();
                for (auto it = object.begin(); it != object.end(); ++it) {
                    const auto nested = it.value().toObject();
                    const auto identifier = nested.value("description").toObject().value("identifier").toString();
                    if (!identifier.isEmpty()) keys.append(root + " identifier " + identifier);
                    if (it.key() == "animations" || it.key() == "animation_controllers")
                        for (const auto &name : nested.keys()) keys.append(root + " identifier " + name);
                }
            }
            const auto location = QStringLiteral("%1 · %2").arg(pack.name, relative);
            for (const auto &key : keys) {
                if (const auto owner = owners.constFind(key); owner != owners.cend() && owner.value() != location)
                    conflicts.append(QStringLiteral("%1: %2 ↔ %3").arg(key, owner.value(), location));
                else owners.insert(key, location);
            }
        }
    }
    return conflicts;
}
}
