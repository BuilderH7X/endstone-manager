#include "content/ImportReview.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "content/Worlds.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>

namespace content {
namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr ArchiveLimits worldLimits{250000, 4LL * 1024 * MiB, 16LL * 1024 * MiB, 0};
constexpr ArchiveLimits pluginLimits{128, 256 * MiB, 512 * MiB, 0};

QString tr(const char *message)
{
    return QCoreApplication::translate("ImportReview", message);
}

void reviewPlugin(ImportReview &review, const QString &file, const ServerDefinition &server)
{
    review.kind = ImportReview::Kind::Plugin;
    review.plugin = inspectPlugin(file, server);
    const auto &plugin = review.plugin;
    if (!plugin.error.isEmpty()) {
        review.error = plugin.error;
        return;
    }
    if (plugin.protectedPlugin) {
        review.error = tr("Install the Manager companion through the companion settings.");
        return;
    }
    review.details << tr("Endstone package · %1").arg(plugin.type)
                   << tr("%1 %2").arg(plugin.name, plugin.version) << plugin.compatibility
                   << tr("Destination: plugins/%1").arg(QFileInfo(file).fileName())
                   << tr("SHA-256: %1").arg(QString::fromLatin1(plugin.hash));
    for (const auto &warning : plugin.warnings) review.details << warning;
    const auto existing = QDir(server.directory).filePath("plugins/" + QFileInfo(file).fileName());
    if (QFileInfo::exists(existing))
        review.error = tr("An existing plugin has this filename. Use Update on the Plugins page.");
}

void reviewWorld(ImportReview &review, const QString &prefix, const QString &suffix)
{
    review.kind = ImportReview::Kind::World;
    review.staging = std::make_shared<QTemporaryDir>();
    if (!review.staging->isValid()) {
        review.error = tr("Could not stage the world for review.");
        return;
    }
    if (const auto error = extractZip(review.source, review.staging->path(), worldLimits); !error.isEmpty()) {
        review.error = error;
        return;
    }
    review.worldDirectory = prefix.isEmpty() ? review.staging->path() : review.staging->filePath(prefix);
    if (!isBedrockWorldDirectory(review.worldDirectory)) {
        review.error = tr("The archive does not contain a valid Bedrock level header and database.");
        return;
    }
    const QDir world(review.worldDirectory);
    const auto manifest = QJsonDocument::fromJson(boundedRead(review.staging->filePath("manifest.json"), 64 * 1024)).object();
    const auto header = manifest.value("header").toObject();
    const auto displayName = QString::fromUtf8(boundedRead(world.filePath("levelname.txt"), 256)).trimmed();
    review.worldName = displayName.isEmpty() ? QFileInfo(review.source).completeBaseName() : displayName;
    if (const auto name = header.value("name").toString(); !name.isEmpty()) review.worldName = name.left(80);
    review.details << (suffix == "mctemplate" ? tr("Bedrock world template") : tr("Bedrock world"))
                   << review.worldName
                   << tr("The world will be imported as a separate copy under worlds/.");
    const auto uuid = header.value("uuid").toString();
    if (!uuid.isEmpty()) review.details << tr("Template UUID: %1").arg(uuid.left(48));
    for (const auto &key : {QStringLiteral("world_behavior_packs.json"), QStringLiteral("world_resource_packs.json")}) {
        const auto file = world.filePath(key);
        if (!QFileInfo::exists(file)) continue;
        QJsonParseError parse;
        const auto references = QJsonDocument::fromJson(boundedRead(file, 256 * 1024), &parse);
        if (parse.error != QJsonParseError::NoError || !references.isArray()) {
            review.error = tr("A world pack reference file is invalid: %1").arg(key);
            return;
        }
        for (const auto &value : references.array()) {
            if (review.details.size() >= 72) break;
            auto id = value.toObject().value("pack_id").toString().left(48);
            if (!id.isEmpty()) review.details << tr("World pack reference: %1").arg(id);
        }
    }
}
}

ImportReview inspectImport(const QString &path, const ServerDefinition &server)
{
    ImportReview review;
    const QFileInfo file(path);
    review.source = file.absoluteFilePath();
    if (!file.isAbsolute() || (!file.isFile() && !file.isDir())) {
        review.error = tr("Choose a local package file or unpacked pack folder.");
        return review;
    }
    if (file.isFile()) {
        if (!pathWithoutLinks(file.absolutePath(), file.fileName())) {
            review.error = tr("Choose a local package file.");
            return review;
        }
    } else {
        QDir parent(file.absoluteFilePath());
        if (file.isSymLink() || !parent.cdUp() || !pathWithoutLinks(parent.absolutePath(), file.fileName())) {
            review.error = tr("Choose a safe unpacked pack directory without symlinks.");
            return review;
        }
        int checked = 0;
        QDirIterator it(review.source, QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext() && ++checked <= 4096) {
            it.next();
            const QFileInfo member = it.fileInfo();
            if (member.fileName().compare("contents.json", Qt::CaseInsensitive) == 0) {
                review.error = tr("Directories containing protected-content indexes require an authorized provider workflow.");
                return review;
            }
        }
        if (isBedrockWorldDirectory(review.source)) {
            review.kind = ImportReview::Kind::World;
            review.worldDirectory = review.source;
            const auto displayName = QString::fromUtf8(boundedRead(QDir(review.source).filePath("levelname.txt"), 256)).trimmed();
            review.worldName = displayName.isEmpty() ? file.fileName() : displayName;
            review.details << tr("Unpacked Bedrock world folder")
                           << review.worldName
                           << tr("The world will be imported as a copy under worlds/.");
            return review;
        }
        review.kind = ImportReview::Kind::Packs;
        review.packs = inspectPacks(review.source, server);
        review.error = review.packs.error;
        for (const auto &pack : review.packs.packs) {
            const auto destination = pack.kind == PackKind::Behavior ? tr("Behavior packs")
                                   : pack.kind == PackKind::Resource ? tr("Resource packs") : tr("Unsupported");
            review.details << tr("%1 %2 · %3").arg(pack.name, pack.version, destination)
                           << tr("UUID: %1 · %2").arg(pack.uuid, packStatus(pack));
            for (const auto &dep : pack.dependencies)
                review.details << tr("Dependency: %1 %2").arg(dep.uuid.isEmpty() ? dep.module : dep.uuid, dep.version);
        }
        return review;
    }
    const auto suffix = file.suffix().toLower();
    if (suffix == "whl" || suffix == "dll" || suffix == "so") {
        reviewPlugin(review, review.source, server);
        return review;
    }
    const auto entries = zipContents(review.source, review.error, worldLimits);
    if (!review.error.isEmpty()) return review;
    const QSet<QString> paths(entries.cbegin(), entries.cend());
    for (const auto &entry : paths) {
        const QFileInfo member(entry);
        if (member.fileName().compare("contents.json", Qt::CaseInsensitive) == 0) {
            review.error = tr("Archives containing protected-content indexes require an authorized provider workflow.");
            return review;
        }
    }
    QStringList worlds;
    for (const auto &entry : entries) {
        if (entry != "level.dat" && (!entry.endsWith("/level.dat") || entry.count('/') != 1)) continue;
        const auto prefix = entry == "level.dat" ? QString{} : entry.section('/', 0, 0);
        if (paths.contains(prefix.isEmpty() ? QStringLiteral("db/CURRENT") : prefix + "/db/CURRENT"))
            worlds.append(prefix);
    }
    if (worlds.size() == 1) {
        const QSet<QString> executableTypes{"exe", "dll", "so", "com", "bat", "cmd", "msi", "ps1"};
        for (const auto &entry : paths) {
            if (executableTypes.contains(QFileInfo(entry).suffix().toLower())) {
                review.error = tr("The world archive contains a native executable or shell script.");
                return review;
            }
        }
        reviewWorld(review, worlds.first(), suffix);
        return review;
    }
    if (worlds.size() > 1) {
        review.error = tr("The archive contains multiple worlds. Choose a single-world package.");
        return review;
    }
    if (suffix == "mcworld" || suffix == "mctemplate") {
        review.error = tr("The archive has no recognizable Bedrock world data.");
        return review;
    }
    if (paths.contains("lip.toml") || paths.contains("tooth.json")) {
        review.error = tr("This is a Lip package. Review its dependencies and install it through Lip.");
        return review;
    }
    QString native;
    bool mixed = false;
    for (const auto &entry : entries) {
        const auto extension = QFileInfo(entry).suffix().toLower();
        if (extension == "dll" || extension == "so") {
            if (!native.isEmpty()) mixed = true;
            native = entry;
        }
    }
    if (!native.isEmpty()) {
        if (mixed || suffix != "zip") {
            review.error = tr("The archive contains multiple or unexpected native libraries. Select the exact plugin.");
            return review;
        }
        review.staging = std::make_shared<QTemporaryDir>();
        if (!review.staging->isValid()) {
            review.error = tr("Could not stage the native archive.");
            return review;
        }
        review.error = extractZip(review.source, review.staging->path(), pluginLimits);
        if (!review.error.isEmpty()) return review;
        reviewPlugin(review, review.staging->filePath(native), server);
        return review;
    }
    review.kind = ImportReview::Kind::Packs;
    review.packs = inspectPacks(review.source, server);
    review.error = review.packs.error;
    for (const auto &pack : review.packs.packs) {
        const auto destination = pack.kind == PackKind::Behavior ? tr("Behavior packs")
                               : pack.kind == PackKind::Resource ? tr("Resource packs") : tr("Unsupported");
        review.details << tr("%1 %2 · %3").arg(pack.name, pack.version, destination)
                       << tr("UUID: %1 · %2").arg(pack.uuid, packStatus(pack));
        for (const auto &dep : pack.dependencies)
            review.details << tr("Dependency: %1 %2").arg(dep.uuid.isEmpty() ? dep.module : dep.uuid, dep.version);
    }
    return review;
}

QString applyImport(const ImportReview &review, const ServerDefinition &server, const QString &worldName)
{
    if (!review.error.isEmpty()) return review.error;
    switch (review.kind) {
    case ImportReview::Kind::World: return changeWorld(server, WorldAction::Import, worldName, review.worldDirectory);
    case ImportReview::Kind::Plugin: return installPlugin(server, review.plugin, {}, review.source);
    case ImportReview::Kind::Packs: return installPacks(server, review.packs, worldName);
    case ImportReview::Kind::Unknown: return tr("Choose a supported package first.");
    }
    return tr("Choose a supported package first.");
}
}
