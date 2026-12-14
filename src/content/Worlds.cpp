#include "content/Worlds.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "platform/WindowsResources.hpp"

#include <QDir>
#include <QFile>
#include <QStorageInfo>
#include <QtEndian>
#include <algorithm>

namespace content {
namespace {
constexpr auto snapshotRoot = ".endstone-manager-content/snapshots/";
constexpr auto ordinaryEntries = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;
constexpr ArchiveLimits worldLimits{250000, 4LL * 1024 * 1024 * 1024, 16LL * 1024 * 1024 * 1024, 0};

bool validName(const QString &name) { return safeRelativePath(name) && !name.contains('/') && !name.startsWith('.'); }
QString relativeWorld(const QString &name) { return QStringLiteral("worlds/") + name; }

bool isWorld(const QString &directory)
{
    if (!pathWithoutLinks(directory, "level.dat") || !pathWithoutLinks(directory, "db/CURRENT")) return false;
    QFile file(QDir(directory).filePath("level.dat"));
    if (!file.open(QIODevice::ReadOnly) || file.size() < 9) return false;
    const auto header = file.read(8);
    if (header.size() != 8) return false;
    const auto length = qFromLittleEndian<quint32>(header.constData() + 4);
    return qFromLittleEndian<quint32>(header.constData()) > 0 && length > 0 && length == quint64(file.size() - 8)
        && QFileInfo(QDir(directory).filePath("db/CURRENT")).isFile();
}

bool existsFolded(const QString &parent, const QString &name)
{
    const auto names = QDir(parent).entryList(ordinaryEntries);
    return names.contains(name, Qt::CaseInsensitive);
}

QString worldCopy(const QString &from, const QString &to, const std::atomic_bool *cancel)
{
    const std::atomic_bool live{false};
    std::atomic_uint visited{0};
    const auto storage = scanServerStorage(from, {}, cancel ? *cancel : live, visited);
    const QStorageInfo target(QFileInfo(to).absolutePath());
    if (cancel && cancel->load()) return QStringLiteral("World copy cancelled.");
    if (storage.total && target.isReady() && target.bytesAvailable() >= 0
        && *storage.total > quint64(target.bytesAvailable())) return QStringLiteral("Insufficient space for the offline world copy.");
    QString error;
    return copyTree(from, to, error, cancel) ? QString{} : error;
}
}

bool isBedrockWorldDirectory(const QString &directory)
{
    return isWorld(directory);
}

QStringList worldSnapshots(const ServerDefinition &server, const QString &name)
{
    QStringList result;
    if (!validName(name)) return result;
    const auto parent = QString(snapshotRoot) + name;
    if (!pathWithoutLinks(server.directory, parent)) return result;
    const QDir dir(QDir(server.directory).filePath(parent));
    for (const auto &snapshot : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::Reversed))
        if (validName(snapshot) && pathWithoutLinks(server.directory, parent + '/' + snapshot)
            && isWorld(dir.filePath(snapshot))) result.append(snapshot);
    return result;
}

QStringList worldPackWarnings(const ServerDefinition &server, const QString &name, bool localOnly)
{
    if (!validName(name)) return {QStringLiteral("Unsafe world name.")};
    const auto references = worldPacks(server.directory, name);
    if (!references.error.isEmpty()) return {references.error};
    if (references.behavior.isEmpty() && references.resources.isEmpty()) return {};
    const auto available = installedPacks(server);
    QStringList warnings;
    const auto review = [&](const QJsonArray &items, PackKind kind) {
        for (const auto &item : items) {
            const auto key = item.toObject().value("pack_id").toString();
            const auto match = std::find_if(available.cbegin(), available.cend(), [&](const auto &pack) {
                return pack.kind == kind && (pack.world == name || (!localOnly && pack.world.isEmpty()))
                    && hasPack(QJsonArray{item}, pack);
            });
            if (match == available.cend()) warnings.append(QStringLiteral("Missing referenced pack %1.").arg(key));
            else if (!localOnly && !packUsable(*match)) warnings.append(QStringLiteral("%1 · %2").arg(match->name, packStatus(*match)));
        }
    };
    review(references.behavior, PackKind::Behavior);
    review(references.resources, PackKind::Resource);
    return warnings;
}

QList<BedrockWorld> discoverWorlds(const ServerDefinition &server, const std::atomic_bool *cancel)
{
    QList<BedrockWorld> result;
    if (!pathWithoutLinks(server.directory, "worlds")) return result;
    const QDir dir(QDir(server.directory).filePath("worlds"));
    const auto config = readConfig(server.directory, "server.properties", true);
    const auto settings = properties(config.original);
    const auto active = settings.value("level-name", "Bedrock level");
    const std::atomic_bool live{false};
    for (const auto &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
        if (cancel && cancel->load()) break;
        if (!validName(name) || !pathWithoutLinks(server.directory, relativeWorld(name)) || !isWorld(dir.filePath(name))) continue;
        BedrockWorld world;
        world.directory = name;
        world.name = pathWithoutLinks(server.directory, relativeWorld(name) + "/levelname.txt")
            ? QString::fromUtf8(boundedRead(QDir(dir.filePath(name)).filePath("levelname.txt"), 4096)).trimmed() : QString{};
        if (world.name.isEmpty()) world.name = name;
        world.active = name == active;
        world.modified = QFileInfo(QDir(dir.filePath(name)).filePath("level.dat")).lastModified();
        std::atomic_uint visited{0};
        world.size = scanServerStorage(dir.filePath(name), {}, cancel ? *cancel : live, visited).total.value_or(0);
        const auto packs = worldPacks(server.directory, name);
        world.behaviors = packs.behavior.size();
        world.resources = packs.resources.size();
        world.warning = packs.error;
        world.snapshots = worldSnapshots(server, name).size();
        if (world.active) {
            world.gameMode = settings.value("gamemode");
            world.difficulty = settings.value("difficulty");
        }
        result.append(world);
    }
    return result;
}

QString changeWorld(const ServerDefinition &server, WorldAction action, const QString &name, const QString &target,
                   const ServerProperties &generation, const std::atomic_bool *cancel)
{
    if (!validName(name)) return QStringLiteral("Enter a safe world directory name.");
    const QDir root(server.directory);
    const auto world = relativeWorld(name);
    if (!pathWithoutLinks(root.absolutePath(), world)) return QStringLiteral("The world path contains a link.");
    Transaction transaction(server.directory, QStringLiteral("World operation on %1").arg(name));
    if (!transaction.error().isEmpty()) return transaction.error();
    const QDir stage(transaction.directory());
    const auto config = readConfig(server.directory, "server.properties", true);
    if (!config.error.isEmpty()) return config.error;
    const auto active = properties(config.original).value("level-name", "Bedrock level");
    const auto worldDirectory = root.filePath(world);
    const auto staged = stage.filePath("world");
    const bool hasWorld = isWorld(worldDirectory);
    if (action != WorldAction::Import && action != WorldAction::ConfigureNew && !hasWorld)
        return QStringLiteral("The selected directory is missing recognizable Bedrock world data.");
    const auto applySettings = [&](const QString &selected, ServerProperties changes, const QString &backup) -> QString {
        if (!backup.isEmpty() && isWorld(root.filePath(backup))) {
            if (const auto error = transaction.backupWorld(backup); !error.isEmpty()) return error;
        }
        changes.insert("level-name", selected);
        const auto updated = patchProperties(config.original, changes);
        if (const auto error = validateConfig("server.properties", updated); !error.isEmpty()) return error;
        const auto current = readConfig(server.directory, "server.properties", true);
        if (current.error.isEmpty() && current.exists == config.exists && current.original == config.original
            && transaction.replaceFile("server.properties", updated)) return {};
        return QStringLiteral("Server configuration changed or could not be staged.");
    };
    QString error;
    switch (action) {
    case WorldAction::ConfigureNew:
        if (existsFolded(root.filePath("worlds"), name))
            return QStringLiteral("A world with that name already exists.");
        error = applySettings(name, generation, validName(active) ? relativeWorld(active) : QString{});
        break;
    case WorldAction::Activate:
        if (const auto packs = worldPacks(server.directory, name); !packs.error.isEmpty()) return packs.error;
        if (name == active) return QStringLiteral("This is already the configured world.");
        error = applySettings(name, {}, validName(active) ? relativeWorld(active) : QString{});
        break;
    case WorldAction::Import: {
        if (existsFolded(root.filePath("worlds"), name)) return QStringLiteral("A world with that name already exists.");
        const auto input = QFileInfo(target);
        if (input.isDir()) {
            error = worldCopy(input.absoluteFilePath(), staged, cancel);
        } else {
            if (!QDir().mkdir(staged)) return QStringLiteral("Could not create world staging.");
            error = extractZip(input.absoluteFilePath(), staged, worldLimits, cancel);
        }
        if (!error.isEmpty()) return error;
        auto imported = staged;
        if (!isWorld(imported)) {
            const auto children = QDir(staged).entryList(ordinaryEntries);
            if (children.size() == 1) imported = QDir(staged).filePath(children.front());
        }
        if (!isWorld(imported)) return QStringLiteral("Expected a Bedrock level.dat and a LevelDB db/CURRENT file.");
        if (!transaction.move(transaction.relative(imported), world)) return transaction.error();
        break;
    }
    case WorldAction::Export: {
        const QFileInfo output(target);
        const auto relative = root.relativeFilePath(output.absoluteFilePath());
        if ((!QDir::isAbsolutePath(relative) && relative != ".." && !relative.startsWith("../"))
            || output.exists() || output.isSymLink())
            return QStringLiteral("Choose an unused export path outside the server.");
        if (output.suffix().compare("zip", Qt::CaseInsensitive) == 0 || output.suffix().compare("mcworld", Qt::CaseInsensitive) == 0) {
            QTemporaryDir external(QDir(output.absolutePath()).filePath(".endstone-world-XXXXXX"));
            if (!external.isValid()) return QStringLiteral("Could not create export staging.");
            const auto archive = external.filePath("world.zip");
            error = writeZip(archive, worldDirectory, QDir(worldDirectory).entryList(ordinaryEntries), cancel);
            if (error.isEmpty() && !QFile::rename(archive, output.absoluteFilePath())) error = QStringLiteral("Could not finalize the world archive.");
        } else {
            QTemporaryDir external(QDir(output.absolutePath()).filePath(".endstone-world-XXXXXX"));
            if (!external.isValid()) return QStringLiteral("Could not create export staging.");
            const auto copy = external.filePath("world");
            error = worldCopy(worldDirectory, copy, cancel);
            if (error.isEmpty() && !QDir().rename(copy, output.absoluteFilePath())) error = QStringLiteral("Could not finalize the exported world.");
        }
        return error;
    }
    case WorldAction::Duplicate:
    case WorldAction::Rename:
        if (!validName(target) || existsFolded(root.filePath("worlds"), target)) return QStringLiteral("Choose an unused world name.");
        if (action == WorldAction::Duplicate) {
            error = worldCopy(worldDirectory, staged, cancel);
            if (error.isEmpty() && !transaction.move(transaction.relative(staged), relativeWorld(target))) return transaction.error();
        } else {
            if (name == active) error = applySettings(target, {}, world);
            if (error.isEmpty() && !transaction.move(world, relativeWorld(target))) return transaction.error();
        }
        break;
    case WorldAction::Snapshot: {
        error = worldCopy(worldDirectory, staged, cancel);
        const auto timestamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz");
        if (error.isEmpty() && !transaction.move(transaction.relative(staged), QString(snapshotRoot) + name + '/' + timestamp))
            return transaction.error();
        break;
    }
    case WorldAction::Restore: {
        const auto snapshots = worldSnapshots(server, name);
        if (!snapshots.contains(target)) return QStringLiteral("Select a complete world snapshot.");
        error = worldCopy(root.filePath(QString(snapshotRoot) + name + '/' + target), staged, cancel);
        if (error.isEmpty() && !transaction.replaceFromStage(staged, world)) return QStringLiteral("Could not stage snapshot restoration.");
        break;
    }
    case WorldAction::Remove:
        if (name == active) return QStringLiteral("Activate a different world before removing this one.");
        if (!transaction.remove(world)) return transaction.error();
        break;
    }
    if (!error.isEmpty()) return error;
    return cancel && cancel->load() ? QStringLiteral("World operation cancelled.") : transaction.commit();
}
}
