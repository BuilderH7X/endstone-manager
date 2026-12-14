#include "content/PackageArchive.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringDecoder>
#include <QtEndian>
#include <miniz.h>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace content {
namespace {
constexpr qint64 MiB = 1024 * 1024;

bool link(const QFileInfo &file)
{
    if (file.isSymLink() || file.isJunction()) return true;
#ifdef Q_OS_WIN
    const auto path = QDir::toNativeSeparators(file.absoluteFilePath());
    const auto attributes = GetFileAttributesW(reinterpret_cast<const wchar_t *>(path.utf16()));
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return false;
#endif
}

bool forbiddenPackFile(const QString &name)
{
    const auto suffix = QFileInfo(name).suffix().toLower();
    static const QSet<QString> blocked{"exe", "com", "dll", "msi", "msp", "bat", "cmd", "ps1", "vbs", "vbe",
        "lnk", "url", "scr", "reg", "pif", "sys", "cpl", "jar", "py", "pyd", "whl", "hta", "wsf"};
    return blocked.contains(suffix);
}

struct Archive {
    QFile file;
    mz_zip_archive zip{};
    bool open(const QString &name, qint64 maximum = 1024 * MiB)
    {
        file.setFileName(name);
        if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > maximum) return false;
        zip.m_pIO_opaque = &file;
        zip.m_pRead = [](void *context, mz_uint64 offset, void *buffer, size_t count) -> size_t {
            auto &input = *static_cast<QFile *>(context);
            if (offset > mz_uint64(input.size()) || count > size_t(input.size() - qint64(offset))
                || !input.seek(qint64(offset))) return 0;
            const auto read = input.read(static_cast<char *>(buffer), qint64(count));
            return read > 0 ? size_t(read) : 0;
        };
        return mz_zip_reader_init(&zip, mz_uint64(file.size()), 0);
    }
    ~Archive() { if (zip.m_pState) mz_zip_reader_end(&zip); }
};

struct Entry { QString name; bool directory = false; qint64 size = 0; mz_uint index = 0; };
struct Budget { qint64 bytes = 0; int entries = 0; };

QString inspect(Archive &archive, QList<Entry> &entries, const ArchiveLimits &limits, Budget &budget)
{
    QHash<QString, QPair<QString, bool>> paths;
    QSet<QString> explicitPaths;
    const auto total = mz_zip_reader_get_num_files(&archive.zip);
    if (total > mz_uint(qMax(0, limits.entries - budget.entries))) return QStringLiteral("Archive entry limit exceeded.");
    for (mz_uint i = 0; i < total; ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&archive.zip, i, &stat)) return QStringLiteral("Invalid ZIP directory entry.");
        const auto length = mz_zip_reader_get_filename(&archive.zip, i, nullptr, 0);
        if (length < 2 || length > 513) return QStringLiteral("Unsafe ZIP filename length.");
        QByteArray bytes(length, '\0');
        if (mz_zip_reader_get_filename(&archive.zip, i, bytes.data(), length) != length)
            return QStringLiteral("Invalid ZIP filename.");
        bytes.chop(1);
        QStringDecoder utf8(QStringDecoder::Utf8);
        QString name = utf8(bytes);
        if (stat.m_is_directory && name.endsWith('/')) name.chop(1);
        if (utf8.hasError() || !safeRelativePath(name)) return QStringLiteral("Unsafe archive path: %1").arg(name.toHtmlEscaped());
        const auto system = stat.m_version_made_by >> 8;
        const auto type = (stat.m_external_attr >> 16) & 0170000;
        if ((system == 3 && type && type != 0100000 && type != 0040000) || (stat.m_external_attr & 0x400)
            || stat.m_is_encrypted || (!stat.m_is_directory && !stat.m_is_supported))
            return QStringLiteral("Archive contains a link, special file, encryption, or unsupported compression.");
        if (stat.m_uncomp_size > mz_uint64(limits.fileBytes)
            || stat.m_uncomp_size > mz_uint64(limits.totalBytes - budget.bytes))
            return QStringLiteral("Archive expansion exceeds its size limit.");
        const auto key = name.toCaseFolded();
        if (explicitPaths.contains(key)) return QStringLiteral("Duplicate or case-colliding archive path: %1").arg(name);
        explicitPaths.insert(key);
        auto ancestor = name;
        bool directory = stat.m_is_directory;
        while (!ancestor.isEmpty()) {
            const auto folded = ancestor.toCaseFolded();
            const auto existing = paths.constFind(folded);
            if (existing != paths.cend() && (existing->first != ancestor || existing->second != directory))
                return QStringLiteral("Archive path conflicts with a file or differently cased path: %1").arg(name);
            paths.insert(folded, {ancestor, directory});
            const int slash = ancestor.lastIndexOf('/');
            ancestor = slash < 0 ? QString{} : ancestor.left(slash);
            directory = true;
        }
        budget.bytes += qint64(stat.m_uncomp_size);
        ++budget.entries;
        entries.append({name, bool(stat.m_is_directory), qint64(stat.m_uncomp_size), i});
    }
    return {};
}

QString extract(const QString &source, const QString &destination, const QString &nestedRoot, int depth,
                const ArchiveLimits &limits, Budget &budget, const std::atomic_bool *cancel)
{
    Archive archive;
    if (!archive.open(source, nestedRoot.isEmpty() ? qMax(1024 * MiB, limits.totalBytes) : 1024 * MiB))
        return QStringLiteral("Could not open a supported ZIP archive.");
    QList<Entry> entries;
    if (const auto error = inspect(archive, entries, limits, budget); !error.isEmpty()) return error;
    for (const auto &entry : entries) {
        if (cancel && cancel->load()) return QStringLiteral("Archive extraction cancelled.");
        if (!nestedRoot.isEmpty() && forbiddenPackFile(entry.name))
            return QStringLiteral("Executable content is not permitted in a Bedrock pack: %1").arg(entry.name);
        const auto path = QDir(destination).filePath(entry.name);
        if (!pathWithoutLinks(destination, entry.name)) return QStringLiteral("Unsafe extraction destination.");
        if (entry.directory) {
            if (!QDir().mkpath(path)) return QStringLiteral("Could not create an archive directory.");
            continue;
        }
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) return QStringLiteral("Could not create an archive directory.");
        QFile output(path);
        if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return output.errorString();
        struct Output { QFile &file; qint64 limit; const std::atomic_bool *cancel; };
        Output context{output, entry.size, cancel};
        const bool written = mz_zip_reader_extract_to_callback(&archive.zip, entry.index,
            [](void *opaque, mz_uint64 offset, const void *buffer, size_t count) -> size_t {
                auto &target = *static_cast<Output *>(opaque);
                if ((target.cancel && target.cancel->load()) || offset != mz_uint64(target.file.pos())
                    || offset > mz_uint64(target.limit) || count > size_t(target.limit - qint64(offset))) return 0;
                const auto result = target.file.write(static_cast<const char *>(buffer), qint64(count));
                return result > 0 ? size_t(result) : 0;
            }, &context, 0);
        if (!written || output.size() != entry.size || !output.flush())
            return QStringLiteral("Archive entry failed size, CRC, or write verification: %1").arg(entry.name);
        output.close();
        const auto suffix = QFileInfo(path).suffix().toLower();
        if (!nestedRoot.isEmpty() && (suffix == "mcaddon" || suffix == "mcpack")) {
            if (depth >= limits.nesting) return QStringLiteral("Nested Bedrock archive limit exceeded.");
            const auto target = QDir(nestedRoot).filePath(QString::number(budget.entries));
            if (!QDir().mkdir(target)) return QStringLiteral("Could not prepare nested extraction.");
            if (const auto error = extract(path, target, nestedRoot, depth + 1, limits, budget, cancel); !error.isEmpty())
                return error;
            if (!QFile::remove(path)) return QStringLiteral("Could not clean up the nested staging package.");
        }
    }
    return {};
}
}

bool safeRelativePath(const QString &path)
{
    if (path.isEmpty() || path.size() > 512 || path.contains('\x5c')) return false;
    static const QRegularExpression reserved("^(CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³]|CONIN\\$|CONOUT\\$)(?:\\.|$)",
                                              QRegularExpression::CaseInsensitiveOption);
    for (const auto &part : path.split('/')) {
        if (part.isEmpty() || part.size() > 220 || part.endsWith('.') || part.endsWith(' ')
            || reserved.match(part).hasMatch()) return false;
        for (const auto ch : part)
            if (ch.unicode() < 32 || QStringView(u"<>:\"|?*").contains(ch)) return false;
    }
    return true;
}

bool ordinaryFilePath(const QString &path)
{
    if (!safeRelativePath(path)) return false;
    const auto parts = path.toLower().split('/');
    const auto top = parts.front();
    if (top == "worlds" || top == "server.properties" || top == "plugins" || top == "behavior_packs" || top == "resource_packs")
        return false;
    static const QRegularExpression sensitive("(^|[_.-])(auth|secrets?|tokens?|credentials?|private|passwords?|permissions|allowlist|whitelist)([_.-]|$)");
    for (const auto &part : parts) {
        if (part.startsWith('.') || forbiddenPackFile(part) || sensitive.match(part).hasMatch()) return false;
        const auto suffix = QFileInfo(part).suffix();
        if (suffix == "so" || suffix == "pem" || suffix == "key" || suffix == "db" || suffix == "ldb") return false;
    }
    return true;
}

bool windowsX64Image(const QString &path, bool library)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto dos = file.read(64);
    if (dos.size() != 64 || !dos.startsWith("MZ")) return false;
    const auto offset = qFromLittleEndian<quint32>(dos.constData() + 60);
    if (offset < 64 || offset > 1024 * 1024 || !file.seek(offset)) return false;
    const auto pe = file.read(26);
    return pe.size() == 26 && pe.startsWith(QByteArray("PE\0\0", 4))
        && qFromLittleEndian<quint16>(pe.constData() + 4) == 0x8664
        && bool(qFromLittleEndian<quint16>(pe.constData() + 22) & 0x2000) == library
        && qFromLittleEndian<quint16>(pe.constData() + 24) == 0x20b;
}

bool pathWithoutLinks(const QString &root, const QString &relative)
{
    if (!safeRelativePath(relative)) return false;
    auto path = root;
    for (const auto &part : relative.split('/')) {
        path = QDir(path).filePath(part);
        if (link(QFileInfo(path))) return false;
    }
    return true;
}

bool copyTree(const QString &source, const QString &destination, QString &error,
              const std::atomic_bool *cancel, bool pack)
{
    qint64 bytes = 0;
    int files = 0;
    const auto copy = [&](auto &&self, const QString &src, const QString &dst, int depth) -> bool {
        if ((cancel && cancel->load()) || depth > 32 || link(QFileInfo(src)) || !QDir().mkdir(dst)) return false;
        const auto all = QDir(src).entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        QSet<QString> seen;
        for (const auto &item : all) {
            if ((cancel && cancel->load()) || ++files > (pack ? 12000 : 250000) || link(item)
                || !safeRelativePath(item.fileName()) || seen.contains(item.fileName().toCaseFolded())) return false;
            seen.insert(item.fileName().toCaseFolded());
            const auto target = QDir(dst).filePath(item.fileName());
            if (item.isDir()) {
                if (!self(self, item.absoluteFilePath(), target, depth + 1)) return false;
            } else {
                if (!item.isFile() || (pack && (forbiddenPackFile(item.fileName()) || item.size() > 256 * MiB))
                    || item.size() > (pack ? 1024 * MiB : 256 * 1024 * MiB) - bytes
                    || !QFile::copy(item.absoluteFilePath(), target)) return false;
                bytes += item.size();
            }
        }
        return true;
    };
    if (QFileInfo(source).isDir() && copy(copy, source, destination, 0)) return true;
    error = QStringLiteral("Directory copy failed because of cancellation, unsafe paths, size limits, or a filesystem error.");
    return false;
}

QString extractPacks(const QString &archive, const QString &staging, const ArchiveLimits &limits, const std::atomic_bool *cancel)
{
    if (limits.entries <= 0 || limits.fileBytes <= 0 || limits.totalBytes <= 0 || limits.nesting < 0)
        return QStringLiteral("Invalid archive limits.");
    const auto archiveRoot = QDir(staging).filePath("content");
    const auto nestedRoot = QDir(staging).filePath("bundles");
    if (link(QFileInfo(staging)) || !QDir().mkdir(archiveRoot) || !QDir().mkdir(nestedRoot))
        return QStringLiteral("Could not create empty archive staging directories.");
    Budget budget;
    return extract(archive, archiveRoot, nestedRoot, 0, limits, budget, cancel);
}

QString extractZip(const QString &archive, const QString &directory, const ArchiveLimits &limits, const std::atomic_bool *cancel)
{
    if (!QFileInfo(directory).isDir() || link(QFileInfo(directory))
        || !QDir(directory).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
        return QStringLiteral("ZIP extraction requires an empty staging directory.");
    Budget budget;
    return extract(archive, directory, {}, 0, limits, budget, cancel);
}

QStringList zipContents(const QString &source, QString &error, const ArchiveLimits &limits)
{
    Archive archive;
    if (!archive.open(source, qMax(1024 * MiB, limits.totalBytes))) {
        error = QStringLiteral("Invalid ZIP archive or archive exceeds the size limit.");
        return {};
    }
    QList<Entry> entries;
    Budget budget;
    error = inspect(archive, entries, limits, budget);
    QStringList result;
    if (error.isEmpty())
        for (const auto &entry : entries) result.append(entry.directory ? entry.name + '/' : entry.name);
    return result;
}

QString writeZip(const QString &output, const QString &root, const QStringList &paths, const std::atomic_bool *cancel)
{
    if (QFileInfo::exists(output) || QFileInfo(output).isSymLink())
        return QStringLiteral("The archive destination already exists.");
    QFile target(output);
    if (!target.open(QIODevice::ReadWrite | QIODevice::NewOnly)) return target.errorString();
    mz_zip_archive zip{};
    zip.m_pIO_opaque = &target;
    zip.m_pWrite = [](void *context, mz_uint64 offset, const void *data, size_t bytes) -> size_t {
        auto &file = *static_cast<QFile *>(context);
        if (!file.seek(qint64(offset))) return 0;
        return size_t(qMax<qint64>(0, file.write(static_cast<const char *>(data), qint64(bytes))));
    };
    const bool initialized = mz_zip_writer_init_v2(&zip, 0, MZ_ZIP_FLAG_WRITE_ZIP64);
    int entries = 0;
    const auto add = [&](auto &&self, const QString &relative, int depth) -> bool {
        if (++entries > 250000 || depth > 32 || (cancel && cancel->load()) || !pathWithoutLinks(root, relative)) return false;
        const QFileInfo info(QDir(root).filePath(relative));
        auto name = relative.toUtf8();
        if (info.isDir()) {
            name += '/';
            if (!mz_zip_writer_add_mem(&zip, name.constData(), nullptr, 0, 0)) return false;
            const auto children = QDir(info.absoluteFilePath()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            for (const auto &child : children)
                if (!self(self, relative + '/' + child, depth + 1)) return false;
            return true;
        }
        QFile file(info.absoluteFilePath());
        if (!info.isFile() || !file.open(QIODevice::ReadOnly)) return false;
        struct Input { QFile &file; const std::atomic_bool *cancel; bool failed = false; };
        Input input{file, cancel};
        const bool added = mz_zip_writer_add_read_buf_callback(&zip, name.constData(),
            [](void *context, mz_uint64 offset, void *buffer, size_t bytes) -> size_t {
                auto &input = *static_cast<Input *>(context);
                if ((input.cancel && input.cancel->load()) || !input.file.seek(qint64(offset))) { input.failed = true; return 0; }
                const auto count = input.file.read(static_cast<char *>(buffer), qint64(bytes));
                if (count < 0) input.failed = true;
                return size_t(qMax<qint64>(0, count));
            }, &input, mz_uint64(info.size()), nullptr, nullptr, 0, MZ_DEFAULT_COMPRESSION, nullptr, 0, nullptr, 0);
        return added && !input.failed && QFileInfo(file.fileName()).size() == info.size();
    };
    bool ok = initialized && !paths.isEmpty();
    for (const auto &path : paths) if (ok) ok = add(add, path, 0);
    ok = ok && mz_zip_writer_finalize_archive(&zip) && target.flush();
    if (initialized) mz_zip_writer_end(&zip);
    target.close();
    if (ok) return {};
    target.remove();
    return QStringLiteral("Archive creation failed because of cancellation, an unsafe path, or an I/O error.");
}

QByteArray wheelMetadata(const QString &name, QString &error)
{
    Archive archive;
    if (!archive.open(name)) { error = QStringLiteral("Invalid Python wheel archive."); return {}; }
    QList<Entry> entries;
    Budget budget;
    error = inspect(archive, entries, {16000, 256 * MiB, 1024 * MiB, 0}, budget);
    if (!error.isEmpty()) return {};
    const Entry *metadata = nullptr;
    for (const auto &entry : entries) {
        if (!entry.directory && entry.name.endsWith(".dist-info/METADATA") && entry.name.count('/') == 1) {
            if (metadata || entry.size <= 0 || entry.size > 2 * MiB) {
                error = QStringLiteral("Wheel metadata is ambiguous or too large.");
                return {};
            }
            metadata = &entry;
        }
    }
    QByteArray bytes;
    if (metadata) {
        bytes.resize(metadata->size);
        if (!mz_zip_reader_extract_to_mem(&archive.zip, metadata->index, bytes.data(), size_t(bytes.size()), 0))
            bytes.clear();
    }
    if (bytes.isEmpty()) error = QStringLiteral("Wheel metadata is missing or damaged.");
    return bytes;
}

QByteArray sha256File(const QString &path, qint64 maxBytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() < 0 || file.size() > maxBytes) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? hash.result().toHex() : QByteArray{};
}
}
