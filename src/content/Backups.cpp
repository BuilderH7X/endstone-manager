#include "content/Backups.hpp"
#include "content/WorldDatabase.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <miniz.h>

namespace content {
namespace {
constexpr auto children = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
constexpr qint64 manifestLimit = 96LL * 1024 * 1024;
constexpr qint64 chunkSize = 1024 * 1024;
constexpr qint64 fileLimit = 64LL * 1024 * 1024 * 1024;
constexpr qint64 backupLimit = 1024LL * 1024 * 1024 * 1024;
constexpr int entryLimit = 250000;
const QStringList groups{"worlds", "plugins", "behavior_packs", "resource_packs"};
const QStringList settings{"server.properties", "allowlist.json", "permissions.json", "endstone.toml", "endstone.yml", "endstone.yaml"};

QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString msg(const char *message) { return QString::fromUtf8(message); }
bool stopped(const std::atomic_bool *cancel) { return cancel && cancel->load(); }
bool contains(const QString &parent, const QString &path) { return path == parent || path.startsWith(parent + '/'); }

bool hex(const QString &str, qsizetype size)
{
    return str.size() == size && std::all_of(str.cbegin(), str.cend(), [](QChar c) {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
    });
}

bool validId(const QString &id)
{
    const auto n = QUuid::fromString(id);
    return !n.isNull() && n.toString(QUuid::WithoutBraces) == id;
}

bool safeData(const QString &path)
{
    if (!safeRelativePath(path)) return false;
    const auto lower = path.toLower();
    const auto top = lower.section('/', 0, 0);
    if (QStringList{"runtime","runtimes","venv","backups","cache","caches","tmp","temp"}.contains(top)) return false;
    for (const auto &part : lower.split('/')) {
        if (part.startsWith('.') || part == "__pycache__" || part == "endstone_manager_bridge.dll"
            || part == "bedrock_server" || part == "bedrock_server.exe" || part == "bedrock_server.exe.bak"
            || part == "bedrock_server_mod.exe"
            || part.endsWith(".tmp") || part.endsWith(".pid") || part.endsWith(".lock")
            || part == "lock" || part == "session.json" || part == "ipc" || part == "companion-auth.json") return false;
    }
    return groups.contains(top) || settings.contains(top) || ordinaryFilePath(path);
}

QString archivePath(const QDir &root, const QString &id) { return root.filePath("manifests/" + id + ".json"); }
QString objectPath(const QDir &root, const QString &hash) { return root.filePath("objects/" + hash); }

std::unique_ptr<QLockFile> lockRepository(const QDir &root, QString &error, bool create)
{
    const QFileInfo info(root.absolutePath());
    if ((!info.exists() && (!create || !info.absoluteDir().exists() || !info.absoluteDir().mkdir(info.fileName())))
        || !info.absoluteDir().exists() || !QFileInfo(root.absolutePath()).isDir()
        || !pathWithoutLinks(info.absolutePath(), info.fileName()) || !pathWithoutLinks(root.absolutePath(), "repository.lock")
        || !pathWithoutLinks(root.absolutePath(), "objects") || !pathWithoutLinks(root.absolutePath(), "manifests")) {
        error = msg("Backup repository unavailable or uses an unsafe path.");
        return {};
    }
    auto lock = std::make_unique<QLockFile>(root.filePath("repository.lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) { error = msg("Another operation owns this backup repository."); return {}; }
    if (create && (!QDir().mkpath(root.filePath("objects")) || !QDir().mkpath(root.filePath("manifests")))) {
        error = msg("Could not initialize the backup repository.");
        return {};
    }
    return lock;
}

QJsonObject readManifest(const QDir &root, const QString &id, QString &error)
{
    const auto path = "manifests/" + id + ".json";
    if (!validId(id) || !pathWithoutLinks(root.absolutePath(), path)) {
        error = msg("Invalid backup identifier."); return {};
    }
    const auto value = QJsonDocument::fromJson(boundedRead(root.filePath(path), manifestLimit)).object();
    const auto files = value.value("entries").toArray();
    if (value.value("schema").toInt() != 1 || value.value("id").toString() != id || value.value("serverId").toString().isEmpty()
        || !value.value("entries").isArray() || files.isEmpty() || files.size() > entryLimit) {
        error = msg("Backup manifest is missing, corrupt, or unsupported."); return {};
    }
    QSet<QString> directories, paths;
    qint64 bytes = 0;
    for (const auto &item : files) {
        const auto file = item.toObject();
        const auto pathName = file.value("path").toString();
        const auto parent = pathName.section('/', 0, -2);
        const auto key = pathName.toCaseFolded();
        const auto length = file.value("size").toInteger(-1);
        const bool directory = file.value("directory").toBool();
        if (!safeData(pathName) || paths.contains(key) || (pathName.contains('/') && !directories.contains(parent))
            || (!directory && (length < 0 || length > fileLimit || length > backupLimit - bytes
                || !hex(file.value("hash").toString(), 64)))) {
            error = msg("Backup manifest contains an unsafe or invalid entry."); return {};
        }
        paths.insert(key);
        if (directory) directories.insert(pathName);
        else bytes += length;
    }
    if (bytes != value.value("bytes").toInteger(-1)) {
        error = msg("Backup manifest size differs from its file records."); return {};
    }
    return value;
}

QString decode(const QDir &repo, const QJsonObject &item, const QString &output, bool full,
               const std::atomic_bool *cancel)
{
    const auto hash = item.value("hash").toString();
    const auto expected = item.value("size").toInteger();
    if (!pathWithoutLinks(repo.absolutePath(), "objects/" + hash)) return msg("Backup object path is unsafe.");
    QFile input(objectPath(repo, hash));
    if (!input.open(QIODevice::ReadOnly)) return msg("Missing backup content object: ") + hash;
    if (input.read(4) != "EMB1") return msg("Invalid backup object header.");
    if (!full) return {};
    QSaveFile target(output);
    if (!output.isEmpty() && !target.open(QIODevice::WriteOnly)) return target.errorString();
    QCryptographicHash checksum(QCryptographicHash::Sha256);
    qint64 total = 0;
    while (!input.atEnd()) {
        if (stopped(cancel)) return msg("Operation cancelled.");
        const auto header = input.read(9);
        if (header.size() != 9) return msg("Truncated backup chunk.");
        const auto size = qFromLittleEndian<quint32>(header.constData());
        const auto stored = qFromLittleEndian<quint32>(header.constData() + 4);
        const bool compressed = header[8] == char(1);
        if ((header[8] != char(0) && !compressed) || !size || size > chunkSize || !stored || stored > chunkSize
            || size > expected - total || (!compressed && size != stored))
            return msg("Invalid backup chunk length.");
        auto bytes = input.read(stored);
        if (bytes.size() != stored) return msg("Truncated backup object.");
        if (compressed) {
            if (stored <= 4 || qFromBigEndian<quint32>(bytes.constData()) != size) return msg("Unsafe compressed chunk.");
            QByteArray decoded(qsizetype(size),Qt::Uninitialized);
            mz_ulong decodedSize = size;
            if (mz_uncompress(reinterpret_cast<unsigned char *>(decoded.data()), &decodedSize,
                reinterpret_cast<const unsigned char *>(bytes.constData() + 4), stored - 4) != MZ_OK || decodedSize != size)
                return msg("Compressed backup chunk exceeded its recorded size or failed verification.");
            bytes = std::move(decoded);
        }
        if (bytes.size() != size) return msg("Backup chunk could not be decoded.");
        checksum.addData(bytes);
        if (!output.isEmpty() && target.write(bytes) != bytes.size()) return target.errorString();
        total += size;
    }
    if (input.error() != QFile::NoError || total != expected || checksum.result().toHex() != hash.toLatin1())
        return msg("Backup object failed SHA-256 or size verification.");
    if (!output.isEmpty() && !target.commit()) return target.errorString();
    return {};
}

QString encode(const QDir &repo, const QFileInfo &info, int level, QJsonObject &item,
               qint64 &newBytes, const std::atomic_bool *cancel)
{
    QFile input(info.absoluteFilePath());
    QCryptographicHash checksum(QCryptographicHash::Sha256);
    QTemporaryDir temp(repo.filePath(".object-XXXXXX"));
    QFile output(temp.filePath("data"));
    if (!temp.isValid() || !input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)
        || output.write("EMB1", 4) != 4) return msg("Could not open the backup source or staging file.");
    qint64 total = 0;
    while (!input.atEnd()) {
        if (stopped(cancel)) return msg("Operation cancelled.");
        const auto bytes = input.read(chunkSize);
        if (bytes.isEmpty() || total + bytes.size() > info.size()) return msg("Source changed or became unreadable.");
        checksum.addData(bytes);
        const auto candidate = level > 0 ? qCompress(bytes, level) : QByteArray{};
        const bool compressed = !candidate.isEmpty() && candidate.size() < bytes.size();
        const auto &data = compressed ? candidate : bytes;
        QByteArray header(9, '\0');
        qToLittleEndian<quint32>(quint32(bytes.size()), header.data());
        qToLittleEndian<quint32>(quint32(data.size()), header.data() + 4);
        header[8] = compressed ? char(1) : char(0);
        if (output.write(header) != header.size() || output.write(data) != data.size()) return output.errorString();
        total += bytes.size();
    }
    const QFileInfo after(info.absoluteFilePath());
    if (input.error() != QFile::NoError || total != info.size() || after.size() != info.size()
        || after.lastModified() != info.lastModified() || !output.flush()) return msg("Source changed or staging failed.");
    output.close();
    const auto hash = QString::fromLatin1(checksum.result().toHex());
    item.insert("hash", hash);
    item.insert("size", total);
    const auto target = objectPath(repo, hash);
    if (QFileInfo::exists(target) || QFileInfo(target).isSymLink()) return decode(repo, item, {}, true, cancel);
    const auto stored = QFileInfo(output.fileName()).size();
    if (!QFile::rename(output.fileName(), target)) return msg("Could not publish a backup content object.");
    newBytes += stored;
    return {};
}

QJsonArray index(const QDir &repo, const QString &server, QString *error)
{
    QJsonArray result;
    if (!pathWithoutLinks(repo.absolutePath(), "manifests")) {
        if (error) *error = msg("Unsafe backup manifest folder.");
        return result;
    }
    const QDir dir(repo.filePath("manifests"));
    QList<QJsonObject> records;
    for (const auto &record : dir.entryList({"*.json"}, QDir::Files | QDir::System | QDir::Hidden)) {
        QString problem;
        auto manifest = readManifest(repo, QFileInfo(record).completeBaseName(), problem);
        if (!problem.isEmpty()) { if (error) *error = problem; continue; }
        if (!server.isEmpty() && manifest.value("serverId").toString() != server) continue;
        manifest.remove("entries");
        records.append(std::move(manifest));
    }
    std::sort(records.begin(), records.end(), [](const auto &a, const auto &b) {
        if (a.value("created").toInteger() != b.value("created").toInteger())
            return a.value("created").toInteger() > b.value("created").toInteger();
        return a.value("id").toString() > b.value("id").toString();
    });
    for (const auto &record : records) result.append(record);
    return result;
}

QString materialize(const QDir &repo, const QJsonObject &manifest, const QString &target, const QStringList &paths,
                    const std::atomic_bool *cancel)
{
    for (const auto &value : manifest.value("entries").toArray()) {
        if (stopped(cancel)) return msg("Operation cancelled.");
        const auto entry = value.toObject();
        const auto path = entry.value("path").toString();
        const bool folder = entry.value("directory").toBool();
        if (!paths.isEmpty() && std::none_of(paths.cbegin(), paths.cend(), [&](const auto &p) { return contains(p, path); })) continue;
        if (!target.isEmpty()) {
            if (!pathWithoutLinks(target, path)) return msg("Unsafe restore or export destination.");
            const auto destination = QDir(target).filePath(path);
            if (folder) {
                if (!QDir().mkpath(destination)) return msg("Could not create a recovery directory.");
                continue;
            }
            if (!QDir().mkpath(QFileInfo(destination).absolutePath())) return msg("Could not create a recovery directory.");
            if (const auto error = decode(repo, entry, destination, true, cancel); !error.isEmpty()) return error;
        } else if (!folder) {
            if (const auto error = decode(repo, entry, {}, true, cancel); !error.isEmpty()) return error;
        }
    }
    return {};
}
}

BackupRepository::BackupRepository(QString directory) : directory_(std::move(directory)) {}

QString BackupRepository::defaultDirectory(const QString &managerData, const QString &serverId)
{
    const auto key = QCryptographicHash::hash(serverId.toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
    return QDir(managerData).filePath("backups-" + QString::fromLatin1(key));
}

QJsonArray BackupRepository::backups(const QString &serverId, QString *error) const
{
    if (error) error->clear();
    return index(QDir(directory_), serverId, error);
}

QJsonObject BackupRepository::manifest(const QString &id, QString &error) const
{
    error.clear();
    return readManifest(QDir(directory_), id, error);
}

BackupResult BackupRepository::create(const ServerDefinition &server, const BackupRequest &request,
                                      const std::atomic_bool *cancel, const Progress &progress) const
{
    const QDir repo(directory_), source(server.directory);
    const auto root = QFileInfo(server.directory).canonicalFilePath();
    const auto parent = QFileInfo(repo.absolutePath()).absoluteDir().canonicalPath();
    const auto resolved = repo.exists() ? QFileInfo(repo.absolutePath()).canonicalFilePath()
        : QDir(parent).filePath(QFileInfo(repo.absolutePath()).fileName());
    if (root.isEmpty() || parent.isEmpty() || resolved.isEmpty()
        || contains(serverPathKey(root), serverPathKey(resolved)) || contains(serverPathKey(resolved), serverPathKey(root)))
        return {{}, msg("Choose an available repository outside the source server directory.")};
    QString error;
    auto repositoryLock = lockRepository(repo, error, true);
    if (!repositoryLock) return {{}, error};
    auto serverLock = lockOfflineDirectory(root);
    if (!serverLock) return {{}, msg("The server must be stopped and its directory unlocked.")};
    if (content::Transaction::needsRecovery(root)) return {{}, msg("Recover the interrupted server transaction before taking a backup.")};
    if (progress) progress(msg("Scanning and storing offline files"));
    const auto start = QDateTime::currentDateTimeUtc();
    QJsonArray entries;
    QSet<QString> seen;
    QStringList excluded, roots, worlds;
    qint64 bytes = 0, stored = 0;
    const auto available = QStorageInfo(repo.absolutePath()).bytesAvailable();
    const auto collect = [&](auto &&self, const QString &name, int depth, bool configsOnly) -> bool {
        if (stopped(cancel) || depth > 32 || entries.size() >= entryLimit) { error = msg("Backup cancelled or inventory limit exceeded."); return false; }
        const auto key = name.toCaseFolded();
        if (!safeData(name) || !pathWithoutLinks(root, name)) {
            if (excluded.size() < 1000) excluded.append(name);
            return true;
        }
        if (seen.contains(key)) { error = msg("Case-colliding backup paths: ") + name; return false; }
        const QFileInfo info(source.filePath(name));
        if (!info.exists()) { error = msg("Backup source disappeared: ") + name; return false; }
        if (!info.isDir() && ((!server.executable.isEmpty() && serverPathKey(info.absoluteFilePath()) == serverPathKey(server.executable))
            || (!server.runtime.isEmpty() && serverPathKey(info.absoluteFilePath()) == serverPathKey(server.runtime)))) {
            if (excluded.size() < 1000) excluded.append(name);
            return true;
        }
        if (configsOnly && name.startsWith("worlds/") && name.count('/') >= 2
            && !name.endsWith("/world_behavior_packs.json") && !name.endsWith("/world_resource_packs.json")) return true;
        if (configsOnly && info.isFile() && !settings.contains(name) && !QStringList{"json","yml","yaml","ini","toml","properties","cfg"}
            .contains(info.suffix().toLower())) return true;
        QJsonObject entry{{"path", name}, {"modified", info.lastModified().toMSecsSinceEpoch()}, {"directory", info.isDir()}};
        seen.insert(key);
        if (info.isDir()) {
            entries.append(entry);
            for (const auto &child : QDir(info.absoluteFilePath()).entryList(children, QDir::Name))
                if (!self(self, name + '/' + child, depth + 1, configsOnly)) return false;
        } else if (info.isFile() && info.size() >= 0 && info.size() <= fileLimit && info.size() <= backupLimit - bytes) {
            if (available >= 0 && available - stored < qMin<qint64>(info.size() + chunkSize, fileLimit)) {
                error = msg("Insufficient repository space to stage the next file."); return false;
            }
            error = encode(repo, info, qBound(0, request.compression, 9), entry, stored, cancel);
            if (!error.isEmpty()) return false;
            bytes += info.size();
            entries.append(entry);
        } else { error = msg("Unsupported source or backup size limit exceeded: ") + name; return false; }
        return true;
    };
    QStringList chosen = request.selections;
    if (request.kind == BackupKind::Server || request.kind == BackupKind::Configuration) {
        chosen = settings;
        chosen += request.kind == BackupKind::Server ? groups : QStringList{"plugins", "worlds"};
        if (request.logs && request.kind == BackupKind::Server) chosen.append("logs");
        chosen.removeIf([&](const QString &name) { return !QFileInfo::exists(source.filePath(name)); });
    } else if (request.kind == BackupKind::Database) {
        const auto database = request.selections.isEmpty() ? activeWorldDatabase(root) : request.selections.value(0);
        if (!safeData(database) || database.count('/') != 2 || !database.startsWith("worlds/")
            || !database.endsWith("/db") || !validWorldDatabase(root, database))
            return {{}, msg("The active world’s LevelDB database is missing or incomplete.")};
        chosen = {database};
        worlds = {database.section('/', 1, 1)};
    } else if (request.kind == BackupKind::World) {
        for (auto &name : chosen) {
            if (name.contains('/') || !safeRelativePath(name)) return {{}, msg("Select valid world names.")};
            worlds.append(name);
            name.prepend("worlds/");
        }
    }
    chosen.removeDuplicates();
    std::sort(chosen.begin(), chosen.end());
    for (const auto &path : chosen) {
        if (!safeData(path)) return {{}, msg("Backup selection is protected: ") + path};
        if (std::any_of(roots.cbegin(), roots.cend(), [&](const auto &p) { return contains(p, path); })) continue;
        roots.append(path);
        auto ancestor = path;
        QStringList ancestors;
        while (ancestor.contains('/')) { ancestor = ancestor.section('/', 0, -2); ancestors.prepend(ancestor); }
        for (const auto &p : ancestors) {
            if (seen.contains(p.toCaseFolded())) continue;
            if (!pathWithoutLinks(root, p)) return {{}, msg("Unsafe backup selection.")};
            seen.insert(p.toCaseFolded());
            entries.append(QJsonObject{{"path", p}, {"directory", true}});
        }
        if (!collect(collect, path, 0, request.kind == BackupKind::Configuration)) return {{}, error};
    }
    if (entries.isEmpty() || stopped(cancel)) return {{}, msg("No usable backup data was selected, or the operation was cancelled.")};
    const auto id = uid();
    const auto now = QDateTime::currentDateTimeUtc();
    const auto manifest = QJsonObject{{"schema", 1}, {"id", id}, {"serverId", server.id}, {"serverName", server.name},
        {"kind", int(request.kind)}, {"created", start.toMSecsSinceEpoch()}, {"completed", now.toMSecsSinceEpoch()},
        {"durationMs", start.msecsTo(now)}, {"timezone", QString::fromUtf8(QTimeZone::systemTimeZoneId())},
        {"endstone", server.endstone}, {"levilamina", server.leviLamina},
        {"bedrock", server.minecraft}, {"application", ENDSTONE_VERSION},
        {"worlds", QJsonArray::fromStringList(worlds)}, {"roots", QJsonArray::fromStringList(roots)},
        {"excluded", QJsonArray::fromStringList(excluded)}, {"bytes", bytes}, {"stored", stored},
        {"compression", request.compression}, {"consistency", request.liveSnapshot ? "bedrock-live" : "offline"}, {"entries", entries},
        {"description", request.description.left(400)}, {"trigger", request.trigger}, {"verification", "Not verified"}};
    if (progress) progress(msg("Publishing backup manifest"));
    const auto document = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
    if (document.size() > manifestLimit || !saveBytes(archivePath(repo, id), document))
        return {{}, msg("Could not publish the completed backup.")};
    return {id, {}};
}

QString BackupRepository::verify(const QString &id, BackupCheck mode, const std::atomic_bool *cancel) const
{
    const QDir repo(directory_);
    QString error;
    auto lock = lockRepository(repo, error, false);
    if (!lock) return error;
    auto record = readManifest(repo, id, error);
    if (!error.isEmpty()) return error;
    if (mode == BackupCheck::RecoverFiles) {
        QTemporaryDir staging(repo.filePath(".verify-XXXXXX"));
        if (!staging.isValid()) return msg("Could not prepare isolated verification.");
        error = materialize(repo, record, staging.path(), {}, cancel);
    } else {
        QSet<QString> checked;
        for (const auto &value : record.value("entries").toArray()) {
            if (stopped(cancel)) return msg("Operation cancelled.");
            const auto item = value.toObject();
            if (item.value("directory").toBool()) continue;
            const auto key = item.value("hash").toString() + '/' + QString::number(item.value("size").toInteger());
            if (checked.contains(key)) continue;
            checked.insert(key);
            error = decode(repo, item, {}, mode == BackupCheck::Full, cancel);
            if (!error.isEmpty()) break;
        }
    }
    if (stopped(cancel)) return msg("Operation cancelled.");
    if (mode != BackupCheck::Quick || !error.isEmpty())
        record.insert("verification", !error.isEmpty() ? "Verification failed"
            : mode == BackupCheck::RecoverFiles ? "Files reconstructed" : "Integrity verified");
    record.insert("verified", QDateTime::currentMSecsSinceEpoch());
    if (!saveBytes(archivePath(repo, id), QJsonDocument(record).toJson(QJsonDocument::Compact)) && error.isEmpty())
        return msg("Could not record verification status.");
    return error;
}

QString BackupRepository::restore(const QString &id, const ServerDefinition &server, const QStringList &paths,
                                 const std::atomic_bool *cancel, const Progress &progress) const
{
    const QDir repo(directory_), target(server.directory);
    QString error;
    auto lock = lockRepository(repo, error, false);
    if (!lock) return error;
    const auto record = readManifest(repo, id, error);
    if (!error.isEmpty()) return error;
    const auto repoKey = serverPathKey(repo.absolutePath()), serverKey = serverPathKey(target.absolutePath());
    if (repoKey.isEmpty() || serverKey.isEmpty() || contains(repoKey, serverKey) || contains(serverKey, repoKey))
        return msg("The restore destination overlaps the repository.");
    Transaction transaction(server.directory, msg("Restored backup ") + id);
    if (!transaction.error().isEmpty()) return transaction.error();
    if (progress) progress(msg("Verifying and staging backup files"));
    const auto staged = QDir(transaction.directory()).filePath("restore");
    if (!QDir().mkdir(staged)) return msg("Could not prepare recovery staging.");
    QSet<QString> existing;
    QStringList replacements;
    const bool configuration = record.value("kind").toInt(-1) == int(BackupKind::Configuration);
    const bool database = record.value("kind").toInt(-1) == int(BackupKind::Database);
    QString databaseRoot;
    if (database) {
        const auto roots = record.value("roots").toArray();
        databaseRoot = roots.isEmpty() ? QString{} : roots.first().toString();
        if (roots.size() != 1 || !safeData(databaseRoot) || databaseRoot.count('/') != 2
            || !databaseRoot.startsWith("worlds/") || !databaseRoot.endsWith("/db")
            || (!paths.isEmpty() && paths != QStringList{databaseRoot}))
            return msg("Restore the complete world database as a single unit.");
        const auto metadata = databaseRoot.section('/', 0, -2) + "/level.dat";
        if (!pathWithoutLinks(server.directory, metadata) || !QFileInfo(target.filePath(metadata)).isFile())
            return msg("The original world requires its level.dat before its database can be restored.");
    }
    const QStringList mergeable{"plugins","resource_packs","behavior_packs"};
    qint64 selectedSize = 0;
    for (const auto &entry : record.value("entries").toArray()) {
        const auto fields = entry.toObject();
        const auto path = fields.value("path").toString();
        existing.insert(path);
        const bool folder = fields.value("directory").toBool();
        if (!paths.isEmpty() && std::none_of(paths.cbegin(), paths.cend(), [&](const auto &p) { return contains(p, path); })) continue;
        if (!folder) selectedSize += fields.value("size").toInteger();
        if ((!database && (!folder || (!configuration && path.startsWith("worlds/") && path.count('/') == 1)
            || (folder && paths.isEmpty() && mergeable.contains(path)))) || (database && folder && path == databaseRoot)) {
            if (std::none_of(replacements.cbegin(), replacements.cend(), [&](const auto &p) { return contains(p, path); }))
                replacements.append(path);
        }
    }
    for (const auto &path : paths) if (!existing.contains(path)) return msg("Selected file is absent from the backup.");
    if (replacements.isEmpty()) return msg("There are no restorable files in this selection.");
    if (replacements.size() > 512) return msg("Restore this large inventory in smaller scopes of up to 512 files or world folders.");
    const auto available = QStorageInfo(target.absolutePath()).bytesAvailable();
    if (available >= 0 && selectedSize > available) return msg("Insufficient space to verify and stage the restore.");
    for (const auto &path : replacements) {
        if (mergeable.contains(path) && QFileInfo(target.filePath(path)).exists()) {
            if (!pathWithoutLinks(target.absolutePath(),path) || !copyTree(target.filePath(path),QDir(staged).filePath(path),error,cancel))
                return error.isEmpty() ? msg("Could not stage the existing content directory.") : error;
        }
    }
    if (const auto issue = materialize(repo, record, staged, paths, cancel); !issue.isEmpty()) return issue;
    if (database && !validWorldDatabase(staged, databaseRoot))
        return msg("The staged database is incomplete.");
    for (const auto &path : replacements) {
        const auto output = target.filePath(path);
        const auto reserved = [&](const QString &program) {
            if (program.isEmpty()) return false;
            return contains(serverPathKey(output), serverPathKey(program));
        };
        if (reserved(server.executable) || reserved(server.runtime) || !pathWithoutLinks(target.absolutePath(), path)
            || !transaction.replaceFromStage(QDir(staged).filePath(path), path))
            return msg("A restored path is protected or could not be added to the recovery journal: ") + path;
    }
    if (stopped(cancel)) return msg("Operation cancelled.");
    if (progress) progress(msg("Applying the recoverable restore"));
    return transaction.commit();
}

QString BackupRepository::exportData(const QString &id, const QString &destination, const QStringList &paths,
                                    const std::atomic_bool *cancel) const
{
    const QDir repo(directory_);
    QString error;
    auto lock = lockRepository(repo, error, false);
    if (!lock) return error;
    const auto record = readManifest(repo, id, error);
    if (!error.isEmpty()) return error;
    if (record.value("kind") == int(BackupKind::Database) && !paths.isEmpty()
        && QJsonArray::fromStringList(paths) != record.value("roots").toArray())
        return msg("Export the complete world database as a single unit.");
    const QFileInfo output(destination);
    if (output.exists() || output.isSymLink() || !output.absoluteDir().exists()
        || contains(serverPathKey(repo.absolutePath()), serverPathKey(output.absoluteFilePath())))
        return msg("Select an unused destination outside the backup repository.");
    QTemporaryDir staging(output.absoluteDir().filePath(".endstone-export-XXXXXX"));
    if (!staging.isValid() || !QDir(staging.path()).mkdir("data")) return msg("Could not prepare export staging.");
    const auto data = staging.filePath("data");
    if (const auto issue = materialize(repo, record, data, paths, cancel); !issue.isEmpty()) return issue;
    const auto contents = QDir(data).entryList(children);
    if (contents.isEmpty() || stopped(cancel)) return msg("No matching data was exported.");
    if (output.suffix().compare("zip", Qt::CaseInsensitive) == 0) {
        const auto archive = staging.filePath("export.zip");
        if (const auto issue = writeZip(archive, data, contents, cancel); !issue.isEmpty()) return issue;
        return QFile::rename(archive, output.absoluteFilePath()) ? QString{} : msg("Could not publish the archive.");
    }
    return QDir().rename(data, output.absoluteFilePath()) ? QString{} : msg("Could not publish the reconstructed data.");
}

QString BackupRepository::update(const QString &id, const QString &description, bool pinned) const
{
    const QDir repo(directory_);
    QString error;
    auto lock = lockRepository(repo, error, false);
    if (!lock) return error;
    auto record = readManifest(repo, id, error);
    if (!error.isEmpty()) return error;
    record.insert("description", description.left(400));
    record.insert("pinned", pinned);
    return saveBytes(archivePath(repo, id), QJsonDocument(record).toJson(QJsonDocument::Compact))
        ? QString{} : msg("Could not update backup metadata.");
}

BackupResult BackupRepository::importData(const ServerDefinition &server, const QString &source,
                                         const std::atomic_bool *cancel) const
{
    const QFileInfo destination(directory_);
    if (!destination.absoluteDir().exists()) return {{},msg("Backup repository unavailable.")};
    QTemporaryDir stage(destination.absoluteDir().filePath(".endstone-backup-import-XXXXXX"));
    if (!stage.isValid()) return {{},msg("Could not prepare portable backup staging.")};
    if (const auto error = extractZip(source,stage.path(),{entryLimit,fileLimit,backupLimit,0},cancel); !error.isEmpty())
        return {{},error};
    BackupRequest options;
    options.kind = BackupKind::Custom;
    options.selections = QDir(stage.path()).entryList(children);
    if (options.selections == QStringList{"worlds"}) {
        const QDir worlds(stage.filePath("worlds"));
        const auto names = worlds.entryList(children);
        if (names.size() == 1 && QDir(worlds.filePath(names.first())).entryList(children) == QStringList{"db"}) {
            options.kind = BackupKind::Database;
            options.selections = {"worlds/" + names.first() + "/db"};
        }
    }
    options.description = QFileInfo(source).fileName();
    options.trigger = "Portable data import";
    auto copy = server;
    copy.directory = stage.path();
    copy.executable.clear();
    copy.runtime.clear();
    return create(copy,options,cancel);
}

namespace {
QString prune(const QDir &repo, const QStringList &ids)
{
    QSet<QString> referenced;
    const QDir manifests(repo.filePath("manifests"));
    for (const auto &filename : manifests.entryList({"*.json"}, QDir::Files | QDir::System | QDir::Hidden)) {
        const auto id = QFileInfo(filename).completeBaseName();
        QString issue;
        const auto other = readManifest(repo, id, issue);
        if (!issue.isEmpty()) return issue;
        if (ids.contains(id)) continue;
        for (const auto &file : other.value("entries").toArray()) {
            const auto hash = file.toObject().value("hash").toString();
            if (!hash.isEmpty()) referenced.insert(hash);
        }
    }
    for (const auto &id : ids)
        if (!QFile::remove(archivePath(repo, id))) return msg("Could not remove a backup manifest.");
    const QDir objects(repo.filePath("objects"));
    for (const auto &filename : objects.entryList(QDir::Files | QDir::NoSymLinks | QDir::Hidden)) {
        if (hex(filename, 64) && !referenced.contains(filename) && !QFile::remove(objects.filePath(filename)))
            return msg("Could not reclaim an unreferenced object.");
    }
    return {};
}
}

QString BackupRepository::remove(const QString &id) const
{
    const QDir repo(directory_);
    QString error;
    auto lock = lockRepository(repo, error, false);
    if (!lock) return error;
    const auto record = readManifest(repo, id, error);
    if (!error.isEmpty()) return error;
    if (record.value("pinned").toBool()) return msg("Unpin the backup before deleting it.");
    for (const auto &other : index(repo, record.value("serverId").toString(), &error)) {
        if (other.toObject().value("id").toString() == id) continue;
        const auto candidate = readManifest(repo, other.toObject().value("id").toString(), error);
        if (error.isEmpty() && materialize(repo, candidate, {}, {}, nullptr).isEmpty()) return prune(repo, {id});
    }
    return msg("Keep at least one usable backup for this server.");
}

QStringList BackupRepository::retention(const QString &serverId, const BackupRetention &policy, bool apply, QString &error) const
{
    const QDir repo(directory_);
    error.clear();
    auto lock = lockRepository(repo, error, false);
    if (!lock) return {};
    const auto history = index(repo, serverId, &error);
    if (!error.isEmpty()) return {};
    const auto now = QDateTime::currentDateTimeUtc().date();
    QStringList candidates, keep;
    QSet<QString> daily, weekly, monthly;
    qint64 retainedBytes = 0;
    QSet<QString> retainedObjects;
    for (qsizetype i = 0; i < history.size(); ++i) {
        const auto record = history[i].toObject();
        const auto id = record.value("id").toString();
        const auto date = QDateTime::fromMSecsSinceEpoch(record.value("created").toInteger(), QTimeZone::UTC).date();
        int year = 0;
        const auto week = date.weekNumber(&year);
        const auto dayKey = date.toString(Qt::ISODate);
        const auto weekKey = QString::number(year) + '/' + QString::number(week);
        const auto monthKey = date.toString("yyyy-MM");
        const bool dailySlot = daily.size() < policy.daily && !daily.contains(dayKey);
        const bool weeklySlot = weekly.size() < policy.weekly && !weekly.contains(weekKey);
        const bool monthlySlot = monthly.size() < policy.monthly && !monthly.contains(monthKey);
        if (dailySlot) daily.insert(dayKey);
        if (weeklySlot) weekly.insert(weekKey);
        if (monthlySlot) monthly.insert(monthKey);
        const auto full = readManifest(repo, id, error);
        if (!error.isEmpty()) return {};
        QSet<QString> added;
        qint64 extra = 0;
        for (const auto &entry : full.value("entries").toArray()) {
            const auto hash = entry.toObject().value("hash").toString();
            if (hash.isEmpty() || retainedObjects.contains(hash) || added.contains(hash)) continue;
            added.insert(hash);
            extra += QFileInfo(objectPath(repo, hash)).size();
        }
        const bool required = i < qMax(1, policy.latest) || record.value("pinned").toBool();
        if (required || ((dailySlot || weeklySlot || monthlySlot || (policy.days > 0 && date.daysTo(now) < policy.days))
            && (!policy.maxBytes || retainedBytes + extra <= policy.maxBytes))) {
            keep.append(id);
            retainedObjects.unite(added);
            retainedBytes += extra;
        } else candidates.append(id);
    }
    if (apply && !candidates.isEmpty()) {
        const bool usable = std::any_of(keep.cbegin(), keep.cend(), [&](const auto &id) {
            QString issue;
            const auto snapshot = readManifest(repo, id, issue);
            return issue.isEmpty() && materialize(repo, snapshot, {}, {}, nullptr).isEmpty();
        });
        error = usable ? prune(repo, candidates) : msg("Retention paused because no retained backup passed verification.");
    }
    return candidates;
}
}
