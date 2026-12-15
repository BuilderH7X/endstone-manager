#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerManager.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>

namespace content {
namespace {
constexpr char store[] = ".endstone-manager-content";
constexpr char journalName[] = "journal.json";

QString entry(const QString &base, const QString &path) { return QDir(base).filePath(path); }

bool writeJournal(const QString &directory, const QJsonObject &object)
{
    return saveBytes(entry(directory, journalName), QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QJsonObject loadJournal(const QString &directory)
{
    return QJsonDocument::fromJson(boundedRead(entry(directory, journalName), 2 * 1024 * 1024)).object();
}

std::unique_ptr<QLockFile> offlineLock(const QString &root)
{
    if (!QFileInfo(root).isDir() || !pathWithoutLinks(root, ".endstone-manager.lock")
        || !pathWithoutLinks(root, store) || ServerManager::directoryInUse(root)) return {};
    auto lock = std::make_unique<QLockFile>(entry(root, ".endstone-manager.lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) return {};
    return lock;
}

bool permitted(const QString &path)
{
    const auto top = path.section('/', 0, 0);
    return ordinaryFilePath(path) || path == "server.properties" || path == "allowlist.json" || path == "permissions.json"
        || path == "plugins" || path == "mods" || path == "behavior_packs" || path == "resource_packs" || (path.contains('/') &&
        (top == "worlds" || top == "plugins" || top == "mods" || top == "behavior_packs" || top == "resource_packs" || top == store));
}

bool managed(const QString &root, const QString &path)
{
    return permitted(path) && pathWithoutLinks(root, path);
}

bool present(const QString &path) { return QFileInfo::exists(path); }

bool rename(const QString &root, const QString &from, const QString &to)
{
    if (!managed(root, from) || !managed(root, to)) return false;
    const auto source = entry(root, from);
    const auto target = entry(root, to);
    return present(source) && !present(target) && QDir().mkpath(QFileInfo(target).absolutePath())
        && QDir().rename(source, target);
}

QFileInfoList transactionDirs(const QString &root)
{
    if (!pathWithoutLinks(root, store)) return {};
    return QDir(entry(root, store)).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                                                QDir::Name | QDir::Reversed);
}

QString reverse(const QString &root, const QString &directory, QJsonObject journal)
{
    const auto moves = journal.value("moves").toArray();
    const int initial = journal.value("next").toInt(-1);
    if (initial >= moves.size() || initial < -1)
        return QStringLiteral("Invalid recovery journal: %1").arg(directory);
    journal.insert("state", "recovering");
    if (!writeJournal(directory, journal)) return QStringLiteral("Could not update recovery journal.");
    for (int index = initial; index >= 0; --index) {
        const auto move = moves[index].toObject();
        const auto from = move.value("from").toString();
        const auto to = move.value("to").toString();
        if (!managed(root, from) || !managed(root, to)) return QStringLiteral("Recovery path is no longer safe.");
        const auto oldExists = present(entry(root, from));
        const auto newExists = present(entry(root, to));
        if (!oldExists && newExists) {
            const auto expected = move.value("sha256").toString().toLatin1();
            if ((!expected.isEmpty() && sha256File(entry(root, to)) != expected) || !rename(root, to, from))
                return QStringLiteral("Recovery paused because an affected path changed: %1").arg(to);
        } else if (!(oldExists && !newExists)) {
            return QStringLiteral("Recovery could not determine the original state: %1").arg(to);
        }
        journal.insert("next", index - 1);
        if (!writeJournal(directory, journal)) return QStringLiteral("Could not record recovery progress.");
    }
    journal.insert("state", "rolled_back");
    return writeJournal(directory, journal) ? QString{} : QStringLiteral("Recovery complete, but the journal could not be finalized.");
}

QString recoverLocked(const QString &root)
{
    for (const auto &directory : transactionDirs(root)) {
        if (!pathWithoutLinks(root, QStringLiteral("%1/%2").arg(store, directory.fileName()))) continue;
        const auto journal = loadJournal(directory.absoluteFilePath());
        const auto state = journal.value("state").toString();
        if (state == "applying" || state == "recovering") {
            const auto error = reverse(root, directory.absoluteFilePath(), journal);
            if (!error.isEmpty()) return error;
        } else if (state.isEmpty() && QFileInfo::exists(entry(directory.absoluteFilePath(), journalName))) {
            return QStringLiteral("A transaction journal is unreadable: %1").arg(directory.absoluteFilePath());
        }
    }
    return {};
}
}

bool saveBytes(const QString &file, const QByteArray &bytes)
{
    QSaveFile output(file);
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
}

std::unique_ptr<QLockFile> lockOfflineDirectory(const QString &root)
{
    return offlineLock(root);
}

QByteArray boundedRead(const QString &file, qint64 limit)
{
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly) || input.size() < 0 || input.size() > limit) return {};
    const auto bytes = input.read(limit + 1);
    return bytes.size() <= limit && input.error() == QFile::NoError ? bytes : QByteArray{};
}

Transaction::Transaction(const QString &root, const QString &description)
    : root_(QFileInfo(root).canonicalFilePath()), lock_(offlineLock(root_))
{
    if (!lock_) {
        error_ = QStringLiteral("Stop the server and release its directory lock before changing content.");
        return;
    }
    error_ = recoverLocked(root_);
    if (!error_.isEmpty()) return;
    const auto time = QDateTime::currentDateTimeUtc();
    directory_ = entry(root_, QStringLiteral("%1/%2-%3").arg(store,
        time.toString("yyyyMMddHHmmsszzz"), QUuid::createUuid().toString(QUuid::WithoutBraces)));
    journal_ = {{"description", description}, {"time", time.toMSecsSinceEpoch()}};
    if (!QDir().mkpath(directory_)) error_ = QStringLiteral("Could not prepare transaction staging.");
}

Transaction::~Transaction()
{
    if (!started_ && !directory_.isEmpty() && pathWithoutLinks(root_, relative(directory_)))
        QDir(directory_).removeRecursively();
}

QString Transaction::relative(const QString &path) const { return QDir(root_).relativeFilePath(path); }

bool Transaction::append(const QString &from, const QString &to)
{
    if (!error_.isEmpty() || !managed(root_, from) || !managed(root_, to)
        || from.toCaseFolded() == to.toCaseFolded() || moves_.size() >= 1024) {
        if (error_.isEmpty()) error_ = QStringLiteral("Unsafe transaction path.");
        return false;
    }
    moves_.append(QJsonObject{{"from", from}, {"to", to}});
    return true;
}

bool Transaction::move(const QString &source, const QString &destination) { return append(source, destination); }

bool Transaction::remove(const QString &path)
{
    return append(path, relative(entry(directory_, QStringLiteral("previous-%1").arg(moves_.size()))));
}

bool Transaction::replaceFile(const QString &path, const QByteArray &bytes)
{
    if (!error_.isEmpty() || !managed(root_, path)) return false;
    const auto staged = entry(directory_, QStringLiteral("new-%1").arg(moves_.size()));
    if (!saveBytes(staged, bytes)) {
        error_ = QStringLiteral("Could not write the staged file.");
        return false;
    }
    return replaceFromStage(staged, path);
}

bool Transaction::replaceFromStage(const QString &source, const QString &destination)
{
    if (!error_.isEmpty() || !managed(root_, destination)
        || !relative(source).startsWith(relative(directory_) + '/')) return false;
    if (present(entry(root_, destination)) && !remove(destination)) return false;
    return append(relative(source), destination);
}

QString Transaction::backupWorld(const QString &world)
{
    if (!error_.isEmpty()) return error_;
    if (!world.startsWith("worlds/") || !managed(root_, world)) return QStringLiteral("Unsafe world directory.");
    const auto target = entry(directory_, "world-backup");
    if (present(target)) return QStringLiteral("A world backup already exists in this transaction.");
    QString failure;
    if (!copyTree(entry(root_, world), target, failure)) return failure;
    journal_.insert("worldBackup", relative(target));
    journal_.insert("world", world);
    return {};
}

QString Transaction::commit()
{
    if (!error_.isEmpty()) return error_;
    if (moves_.isEmpty() || started_) return QStringLiteral("No new changes to apply.");
    journal_.insert("state", "applying");
    journal_.insert("moves", moves_);
    journal_.insert("next", -1);
    if (!writeJournal(directory_, journal_)) return QStringLiteral("Could not create a recovery journal.");
    started_ = true;
    for (int index = 0; index < moves_.size(); ++index) {
        auto move = moves_[index].toObject();
        const auto from = move.value("from").toString();
        const auto to = move.value("to").toString();
        const auto source = entry(root_, from);
        // Check the next step before journaling it so a predictable collision can roll back prior steps.
        if (!managed(root_, from) || !managed(root_, to) || !present(source) || present(entry(root_, to))) {
            const auto recovered = reverse(root_, directory_, journal_);
            return recovered.isEmpty() ? QStringLiteral("A transaction source or destination changed: %1").arg(to) : recovered;
        }
        if (QFileInfo(source).isFile()) move.insert("sha256", QString::fromLatin1(sha256File(source)));
        moves_.replace(index, move);
        auto pending = journal_;
        pending.insert("moves", moves_);
        pending.insert("next", index);
        if (!writeJournal(directory_, pending) || !rename(root_, from, to)) {
            const auto recovered = recoverLocked(root_);
            return recovered.isEmpty() ? QStringLiteral("Installation failed. Previous files were restored.") : recovered;
        }
        journal_ = std::move(pending);
    }
    journal_.insert("state", "committed");
    if (!writeJournal(directory_, journal_)) {
        const auto recovered = recoverLocked(root_);
        return recovered.isEmpty() ? QStringLiteral("Could not finalize the installation. Previous files were restored.") : recovered;
    }
    return {};
}

QString Transaction::recover(const QString &root)
{
    auto lock = offlineLock(root);
    return lock ? recoverLocked(root) : QStringLiteral("The server must be offline to recover content changes.");
}

bool Transaction::needsRecovery(const QString &root)
{
    for (const auto &directory : transactionDirs(root)) {
        if (!pathWithoutLinks(root, QStringLiteral("%1/%2").arg(store, directory.fileName()))) continue;
        if (!QFileInfo::exists(entry(directory.absoluteFilePath(), journalName))) continue;
        const auto state = loadJournal(directory.absoluteFilePath()).value("state").toString();
        if (state != "committed" && state != "rolled_back") return true;
    }
    return false;
}

QString Transaction::rollbackLatest(const QString &root)
{
    auto lock = offlineLock(root);
    if (!lock) return QStringLiteral("The server must be offline to roll back content changes.");
    if (const auto error = recoverLocked(root); !error.isEmpty()) return error;
    for (const auto &directory : transactionDirs(root)) {
        if (!pathWithoutLinks(root, QStringLiteral("%1/%2").arg(store, directory.fileName()))) continue;
        const auto journal = loadJournal(directory.absoluteFilePath());
        if (journal.value("state") == "committed") return reverse(root, directory.absoluteFilePath(), journal);
    }
    return QStringLiteral("No committed content change is available to roll back.");
}

QJsonArray Transaction::history(const QString &root)
{
    QJsonArray events;
    for (const auto &directory : transactionDirs(root)) {
        if (!pathWithoutLinks(root, QStringLiteral("%1/%2").arg(store, directory.fileName()))) continue;
        const auto journal = loadJournal(directory.absoluteFilePath());
        if (journal.isEmpty()) continue;
        events.append(QJsonObject{{"description", journal.value("description")}, {"time", journal.value("time")},
            {"state", journal.value("state")}, {"worldBackup", journal.value("worldBackup")}});
        if (events.size() == 100) break;
    }
    return events;
}
}
