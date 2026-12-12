#include "content/ServerFiles.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

namespace content {
namespace {
constexpr ArchiveLimits archiveLimits{250000, 2LL * 1024 * 1024 * 1024, 8LL * 1024 * 1024 * 1024, 0};
constexpr auto entries = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

bool inside(const QString &root, const QString &path)
{
    const auto relative = QDir(root).relativeFilePath(QDir::cleanPath(path));
    return relative == "." || (!QDir::isAbsolutePath(relative) && relative != ".." && !relative.startsWith("../"));
}

bool approvedTree(const ServerDefinition &server, const QString &path, const std::atomic_bool *cancel)
{
    int count = 0;
    const auto check = [&](auto &&self, const QString &name, int depth) -> bool {
        if (depth > 32 || ++count > 250000 || (cancel && cancel->load()) || !fileAccess(server, name)) return false;
        const auto info = QFileInfo(QDir(server.directory).filePath(name));
        if (info.isFile()) return true;
        if (!info.isDir()) return false;
        for (const auto &child : QDir(info.absoluteFilePath()).entryList(entries))
            if (!self(self, name + '/' + child, depth + 1)) return false;
        return true;
    };
    return check(check, path, 0);
}

bool copy(const QString &source, const QString &target, QString &error, const std::atomic_bool *cancel)
{
    if (cancel && cancel->load()) { error = QStringLiteral("Operation cancelled."); return false; }
    const QFileInfo info(source);
    if (info.isDir()) return copyTree(source, target, error, cancel);
    if (!pathWithoutLinks(info.absolutePath(), info.fileName()) || !info.isFile()) {
        error = QStringLiteral("Select a regular file or directory without links.");
        return false;
    }
    QFile in(source), out(target);
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        error = !in.isOpen() ? in.errorString() : out.errorString();
        return false;
    }
    qint64 bytes = 0;
    while (!in.atEnd() && !(cancel && cancel->load())) {
        const auto data = in.read(256 * 1024);
        if (data.isEmpty() || out.write(data) != data.size()) break;
        bytes += data.size();
    }
    if (bytes == info.size() && !in.error() && out.flush() && !(cancel && cancel->load())) return true;
    error = QStringLiteral("File copy failed or was cancelled.");
    return false;
}
}

bool fileAccess(const ServerDefinition &server, const QString &relative)
{
    if (!ordinaryFilePath(relative) || !pathWithoutLinks(server.directory, relative)) return false;
    const auto root = QFileInfo(server.directory).canonicalFilePath();
    if (root.isEmpty()) return false;
    const auto target = QDir(root).filePath(relative);
    for (const auto &item : {server.executable, server.runtime}) {
        if (item.isEmpty()) continue;
        const auto executable = QFileInfo(item).absoluteFilePath();
        if (inside(target, executable)) return false;
    }
    return true;
}

QFileInfoList serverFiles(const ServerDefinition &server, const QString &directory)
{
    if (!directory.isEmpty() && !fileAccess(server, directory)) return {};
    const auto base = QDir(server.directory);
    auto result = QDir(directory.isEmpty() ? server.directory : base.filePath(directory)).entryInfoList(entries, QDir::DirsFirst | QDir::Name);
    result.removeIf([&](const QFileInfo &entry) {
        return !fileAccess(server, base.relativeFilePath(entry.absoluteFilePath())) || (!entry.isDir() && !entry.isFile());
    });
    return result;
}

bool textFile(const QString &path)
{
    static const QSet<QString> types{"txt", "json", "yaml", "yml", "toml", "ini", "log", "properties",
        "js", "mcfunction", "md", "csv", "cfg", "conf", "xml"};
    return types.contains(QFileInfo(path).suffix().toLower());
}

QString editServerFile(const ServerDefinition &server, const QString &path, const QByteArray &original,
                       const QByteArray &updated, bool saveAs)
{
    if (!fileAccess(server, path) || !textFile(path)) return QStringLiteral("This file requires a dedicated management page.");
    if (const auto error = validateConfig(path, updated); !error.isEmpty()) return error;
    Transaction transaction(server.directory, QStringLiteral("Saved file %1").arg(path));
    if (!transaction.error().isEmpty()) return transaction.error();
    const auto target = QDir(server.directory).filePath(path);
    QFile file(target);
    if (saveAs ? QFileInfo::exists(target)
               : (!file.open(QIODevice::ReadOnly) || file.size() > 2 * 1024 * 1024 || file.readAll() != original))
        return QStringLiteral("The destination exists or the file changed on disk.");
    file.close();
    if (!transaction.replaceFile(path, updated)) return QStringLiteral("Could not stage the edited file.");
    return transaction.commit();
}

QString changeServerFiles(const ServerDefinition &server, FileAction action, const QStringList &paths,
                          const QString &destination, const std::atomic_bool *cancel)
{
    if (action == FileAction::Import) {
        if (paths.isEmpty()) return QStringLiteral("Select at least one file or folder to import.");
        for (const auto &path : paths) {
            const QFileInfo source(path);
            const auto canonicalSource = source.canonicalFilePath();
            if (!source.isAbsolute() || canonicalSource.isEmpty() || source.isSymLink() || source.isJunction()
                || QDir::cleanPath(source.absoluteFilePath()).compare(QDir::cleanPath(canonicalSource),
#ifdef Q_OS_WIN
                       Qt::CaseInsensitive
#else
                       Qt::CaseSensitive
#endif
                   ) != 0
                || inside(server.directory, canonicalSource) || inside(canonicalSource, server.directory))
                return QStringLiteral("Select an external file or folder outside the server with no overlapping paths or links.");
        }
    }
    if (action != FileAction::Import && action != FileAction::CreateFile && action != FileAction::CreateFolder) {
        if (paths.isEmpty()) return QStringLiteral("Select at least one file or folder.");
        for (const auto &path : paths)
            if (!approvedTree(server, path, cancel)) return QStringLiteral("A source is protected, changed, cancelled, or contains a link.");
    }
    const QFileInfo exportFolder(destination);
    if (action == FileAction::Export && (!exportFolder.isDir() || exportFolder.isSymLink() || exportFolder.isJunction()
        || inside(server.directory, exportFolder.canonicalFilePath())))
        return QStringLiteral("Choose an existing export folder outside this server.");
    Transaction transaction(server.directory, QStringLiteral("File operation"));
    if (!transaction.error().isEmpty()) return transaction.error();
    const auto root = QDir(server.directory);
    const QDir stage(transaction.directory());
    const bool exact = action == FileAction::CreateFile || action == FileAction::CreateFolder || action == FileAction::Compress || action == FileAction::Extract;
    const auto add = [&](const QString &source, const QString &target) {
        return fileAccess(server, target) && !QFileInfo::exists(root.filePath(target)) && transaction.move(transaction.relative(source), target);
    };
    if (exact) {
        const auto staged = stage.filePath("output");
        QString error;
        if (action == FileAction::CreateFile && !saveBytes(staged, {})) error = QStringLiteral("Could not create file.");
        if ((action == FileAction::CreateFolder || action == FileAction::Extract) && !QDir().mkdir(staged))
            error = QStringLiteral("Could not create the staging folder.");
        if (action == FileAction::Extract && error.isEmpty()) {
            if (paths.size() != 1) return QStringLiteral("Select one ZIP archive.");
            error = extractZip(root.filePath(paths.front()), staged, archiveLimits, cancel);
            auto stagedServer = server;
            stagedServer.directory = stage.absolutePath();
            if (error.isEmpty() && !approvedTree(stagedServer, "output", cancel))
                error = QStringLiteral("The ZIP contains protected paths or unsupported file types.");
        }
        if (action == FileAction::Compress) error = writeZip(staged, root.absolutePath(), paths, cancel);
        if (!error.isEmpty()) return error;
        if (!add(staged, destination)) return QStringLiteral("Destination exists or is protected.");
    } else if (action == FileAction::Export) {
        QTemporaryDir externalStage(QDir(destination).filePath(".endstone-export-XXXXXX"));
        if (!externalStage.isValid()) return QStringLiteral("Could not prepare the export folder.");
        QStringList moved;
        for (const auto &path : paths) {
            const auto name = QFileInfo(path).fileName();
            QString error;
            if (QFileInfo::exists(QDir(destination).filePath(name))
                || !copy(root.filePath(path), externalStage.filePath(name), error, cancel))
                return error.isEmpty() ? QStringLiteral("An export destination already exists.") : error;
            moved.append(name);
        }
        int done = 0;
        for (const auto &name : moved) {
            if (!QDir().rename(externalStage.filePath(name), QDir(destination).filePath(name))) {
                for (int i = 0; i < done; ++i)
                    QDir().rename(QDir(destination).filePath(moved[i]), externalStage.filePath(moved[i]));
                return QStringLiteral("Could not finish the export. Check the selected destination.");
            }
            ++done;
        }
        return {};
    } else {
        int index = 0;
        for (const auto &path : paths) {
            if (cancel && cancel->load()) return QStringLiteral("Operation cancelled.");
            const auto name = QFileInfo(path).fileName();
            const auto target = action == FileAction::Rename || action == FileAction::Duplicate ? destination
                : destination.isEmpty() ? name : destination + '/' + name;
            if (action == FileAction::Remove) {
                if (!transaction.remove(path)) return transaction.error();
            } else if (action == FileAction::Move || action == FileAction::Rename) {
                if (target == path || target.startsWith(path + '/') || !fileAccess(server, target)
                    || QFileInfo::exists(root.filePath(target)) || !transaction.move(path, target))
                    return QStringLiteral("The move destination exists, is protected, or is inside the source.");
            } else {
                const auto staged = stage.filePath(QString::number(++index));
                const auto source = action == FileAction::Import ? path : root.filePath(path);
                if (target.startsWith(path + '/'))
                    return QStringLiteral("Choose a destination outside the copied folder.");
                QString error;
                if (!copy(source, staged, error, cancel)) return error;
                auto stagedServer = server;
                stagedServer.directory = stage.absolutePath();
                if (!approvedTree(stagedServer, QFileInfo(staged).fileName(), cancel) || !add(staged, target))
                    return QStringLiteral("The copied data or destination is protected or already exists.");
            }
        }
    }
    return cancel && cancel->load() ? QStringLiteral("Operation cancelled.") : transaction.commit();
}
}
