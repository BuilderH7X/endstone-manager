#include "content/WorldDatabase.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerDefinition.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QStorageInfo>

namespace content {
namespace {
constexpr qint64 fileLimit = 64LL * 1024 * 1024 * 1024;
constexpr qint64 snapshotLimit = 1024LL * 1024 * 1024 * 1024;

QString tr(const char *text) { return QCoreApplication::translate("WorldDatabase", text); }
}

QString activeWorldDatabase(const QString &server)
{
    const auto world = readServerProperties(server).value("level-name", "Bedrock level");
    if (!safeRelativePath(world) || world.contains('/')) return {};
    const auto relative = "worlds/" + world + "/db";
    return pathWithoutLinks(server, relative) && QFileInfo(QDir(server).filePath(relative)).isDir() ? relative : QString{};
}

bool validWorldDatabase(const QString &directory, const QString &relative)
{
    if (!pathWithoutLinks(directory, relative + "/CURRENT")) return false;
    const auto current = boundedRead(QDir(directory).filePath(relative + "/CURRENT"), 128).trimmed();
    static const QRegularExpression manifest(QStringLiteral(R"(^MANIFEST-[0-9]+$)"));
    const auto name = QString::fromLatin1(current);
    const auto path = relative + '/' + name;
    return manifest.match(name).hasMatch() && pathWithoutLinks(directory, path)
        && QFileInfo(QDir(directory).filePath(path)).size() > 0;
}

SnapshotFiles parseDatabaseSnapshot(const QString &database, QStringView listing)
{
    const auto prefix = database.chopped(2);
    const auto shortPrefix = prefix.mid(7);
    static const QRegularExpression fileName(QStringLiteral(R"(^(CURRENT|MANIFEST-[0-9]+|[0-9]+\.(?:ldb|sst|log))$)"));
    SnapshotFiles result;
    qint64 total = 0;
    auto line = listing.toString();
    line.replace('\\', '/');
    QStringView remaining(line);
    while (!remaining.isEmpty()) {
        if (remaining.startsWith(prefix)) remaining = remaining.sliced(prefix.size());
        else if (remaining.startsWith(shortPrefix)) remaining = remaining.sliced(shortPrefix.size());
        else return {};
        const auto delimiter = remaining.indexOf(u':');
        if (delimiter < 1) return {};
        auto path = remaining.first(delimiter);
        const auto next = remaining.indexOf(u", ", delimiter + 1);
        const auto end = next < 0 ? remaining.size() : next;
        const auto lengthField = remaining.sliced(delimiter + 1, end - delimiter - 1);
        remaining = next < 0 ? QStringView{} : remaining.sliced(next + 2);
        bool valid = false;
        const auto length = lengthField.toLongLong(&valid);
        if (!valid || length < 0 || length > fileLimit) return {};
        if (path == u"level.dat" || path == u"level.dat_old" || path == u"levelname.txt") continue;
        if (!path.startsWith(u"db/")) return {};
        path = path.sliced(3);
        if (!fileName.matchView(path).hasMatch()
            || length > snapshotLimit - total || result.size() >= 250000 || result.contains(path.toString())) return {};
        total += length;
        result.insert(path.toString(), length);
    }
    if (result.value("CURRENT") <= 0) return {};
    return result;
}

QString stageDatabaseSnapshot(const QString &server, const QString &staging, const QString &database,
                              const SnapshotFiles &files, const std::atomic_bool &cancel)
{
    const QDir source(server), target(staging);
    const auto free = QStorageInfo(staging).bytesAvailable();
    qint64 total = 0;
    for (const auto length : files) total += length;
    if (files.isEmpty() || (free >= 0 && total > free) || !target.mkpath(database))
        return tr("Insufficient space or no valid files for the live database snapshot.");
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        if (cancel.load()) return tr("The live database snapshot was cancelled.");
        const auto relative = database + '/' + it.key();
        if (!pathWithoutLinks(server, relative) || !QFileInfo(source.filePath(relative)).isFile())
            return tr("A listed database file is missing or unsafe.");
        QFile input(source.filePath(relative)), output(target.filePath(relative));
        if (!input.open(QIODevice::ReadOnly) || input.size() < it.value()
            || !output.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return tr("A database file is shorter than Bedrock reported or could not be opened.");
        for (auto remaining = it.value(); remaining > 0;) {
            if (cancel.load()) return tr("The live database snapshot was cancelled.");
            const auto chunk = input.read(qMin(remaining, 1024LL * 1024));
            if (chunk.isEmpty() || output.write(chunk) != chunk.size())
                return tr("Could not read or stage all bytes reported by Bedrock.");
            remaining -= chunk.size();
        }
        if (!output.flush()) return tr("Could not flush a staged world database file.");
    }
    return validWorldDatabase(staging, database) ? QString{} : tr("Bedrock returned an incomplete LevelDB snapshot.");
}

LiveBackupEligibility liveBackupEligibility(const ServerDefinition &server)
{
    LiveBackupEligibility out;
    if (!server.leviLamina.isEmpty()) {
        out.loaderName = QStringLiteral("LeviLamina ") + server.leviLamina;
        out.supported = false;
        out.reason = tr("Live online database backup remains disabled on LeviLamina because hot LevelDB save-hold flush coordination and guaranteed release have not yet been verified upstream.");
        out.safeAlternative = tr("Stop the LeviLamina server and run a verified offline backup.");
        return out;
    }
    if (!server.endstone.isEmpty()) {
        out.loaderName = QStringLiteral("Endstone ") + server.endstone;
        out.supported = true;
        out.reason = tr("Supported using Bedrock save hold / save query / save resume LevelDB snapshot coordination.");
        out.safeAlternative = tr("Offline backup is also available when the server is stopped.");
        return out;
    }
    out.loaderName = QStringLiteral("Vanilla / Custom");
    out.supported = false;
    out.reason = tr("Live database snapshot synchronization requires a verified Endstone runtime configuration.");
    out.safeAlternative = tr("Use verified offline backup while the server is stopped.");
    return out;
}
}
