#include "services/LeviLaminaPlan.hpp"
#include "services/Downloads.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "platform/ProcessTree.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QLockFile>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QUrl>

namespace {
constexpr qsizetype outputLimit = 128 * 1024;

QString tr(const char *text)
{
    return QCoreApplication::translate("LeviLaminaPlan", text);
}
}

LeviLaminaPlan reviewLeviLaminaPlan(QByteArrayView output)
{
    const auto unexpected = tr("Lip returned a different package plan from the reviewed Windows setup.");
    if (output.size() > outputLimit) return {{}, unexpected};
    const QMap<QString, QString> expected{
        {"bds", "1.26.60"}, {"LeviLamina", "26.60.14"}, {"bedrock-runtime-data", "26.60.6-server.21"},
        {"CrashLogger", "1.4.0"}, {"levilamina-loc", "1.7.0"}, {"PeEditor", "3.9.3"}, {"PreLoader", "1.16.8"}
    };
    static const QRegularExpression installation(
        QStringLiteral(R"(^Dry run: would install ([A-Za-z0-9-]+) ([A-Za-z0-9.-]+) \([0-9]+ files?\)$)"));
    QMap<QString, QString> packages;
    bool completed = false;
    for (const auto &line : QString::fromUtf8(output).split('\n', Qt::SkipEmptyParts)) {
        const auto entry = line.trimmed();
        if (entry == "Dry run: nothing was changed.") {
            completed = true;
            continue;
        }
        if (!entry.startsWith("Dry run: would ")) continue;
        if (entry.startsWith("Dry run: would ask you to accept the Minecraft EULA")
            || entry == "Dry run: would create the directory mods/") continue;
        const auto match = installation.match(entry);
        const auto package = match.captured(1);
        if (!match.hasMatch() || packages.contains(package) || expected.value(package) != match.captured(2))
            return {{}, unexpected};
        packages.insert(package, match.captured(2));
    }
    if (!completed || packages != expected) return {{}, unexpected};
    QStringList display;
    for (auto it = packages.cbegin(); it != packages.cend(); ++it)
        display.append(it.key() + " " + it.value());
    return {display, {}};
}

LeviLaminaPlan previewLeviLaminaSetup(const QString &cacheRoot)
{
#ifndef Q_OS_WIN
    Q_UNUSED(cacheRoot);
    return {{}, tr("LeviLamina setup planning is available on Windows x64.")};
#else
    if (QSysInfo::currentCpuArchitecture() != "x86_64")
        return {{}, tr("LeviLamina setup planning is available on Windows x64.")};
    constexpr auto archiveDigest = "4c71cb30705697cd9ecce9385baa1088f31c1a74ab31b8428de02bdc5fcb9adc";
    constexpr auto exeDigest = "4a1b587d26821324deebac85fa55bba866047249eaaf3d8b7ab440991e16e4ec";
    const QDir cache(QDir(cacheRoot).filePath("lip-0.48.0-win-x64"));
    if (!QDir().mkpath(cache.path()) || !content::pathWithoutLinks(cacheRoot, "lip-0.48.0-win-x64"))
        return {{}, tr("Could not create a safe Lip tool directory.")};
    const auto executable = cache.filePath("lip.exe");
    const auto verified = [&] {
        return content::pathWithoutLinks(cache.path(), "lip.exe")
            && content::sha256File(executable, 20 * 1024 * 1024) == exeDigest;
    };
    {
        QLockFile lock(cache.filePath("download.lock"));
        if (!lock.tryLock(1000)) return {{}, tr("Another LeviLamina preview is preparing Lip.")};
        if (!verified()) {
            if (QFileInfo::exists(executable) || !content::pathWithoutLinks(cache.path(), "lip.exe"))
                return {{}, tr("The cached Lip executable failed integrity verification.")};
            const QTemporaryDir stage(cache.filePath("download-XXXXXX"));
            if (!stage.isValid()) return {{}, tr("Could not stage the Lip download.")};
            const auto archive = downloadHttps(QUrl(
                "https://github.com/LiteLDev/lip/releases/download/v0.48.0/lip-0.48.0-win-x64.zip"), 11 * 1024 * 1024);
            if (!archive.error.isEmpty()) return {{}, archive.error};
            if (QCryptographicHash::hash(archive.bytes, QCryptographicHash::Sha256).toHex() != archiveDigest)
                return {{}, tr("The Lip download failed SHA-256 verification.")};
            const auto zip = stage.filePath("lip.zip");
            const auto extracted = stage.filePath("tool");
            if (!content::saveBytes(zip, archive.bytes) || !QDir().mkdir(extracted))
                return {{}, tr("Could not stage the verified Lip archive.")};
            const auto error = content::extractZip(zip, extracted, {2, 20 * 1024 * 1024, 20 * 1024 * 1024, 0});
            if (!error.isEmpty()) return {{}, error};
            if (!QFile::rename(QDir(extracted).filePath("lip.exe"), executable) || !verified())
                return {{}, tr("The Lip executable failed integrity verification.")};
        }
    }

    const QTemporaryDir workspace(cache.filePath("preview-XXXXXX"));
    if (!workspace.isValid()) return {{}, tr("Could not create an empty preview workspace.")};
    QProcess process;
    ProcessTree tree;
    process.setWorkingDirectory(workspace.path());
    process.setProcessChannelMode(QProcess::MergedChannels);
    if (!tree.prepare(process)) return {{}, tr("Could not isolate the Lip process.")};
    process.start(executable, {"setup", "--game", "1.26.60", "--build", "windows",
                               "--loader", "levilamina@26.60.14", "--dry-run"});
    if (!process.waitForStarted(5000)) return {{}, tr("Could not start the verified Lip tool.")};
    tree.started(process.processId());
    process.closeWriteChannel();
    const QDeadlineTimer deadline(180000);
    QByteArray output;
    while (process.state() != QProcess::NotRunning && !deadline.hasExpired() && output.size() <= outputLimit) {
        process.waitForReadyRead(250);
        output += process.read(outputLimit + 1 - output.size());
    }
    if (process.state() != QProcess::NotRunning) {
        tree.terminate();
        process.kill();
        process.waitForFinished(2000);
        return {{}, tr("Lip did not finish the preview within the time or output limit.")};
    }
    output += process.read(outputLimit + 1 - output.size());
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return {{}, tr("Lip could not resolve the Windows setup. Check your connection to GitHub and Minecraft downloads.")};
    if (!QDir(workspace.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
        return {{}, tr("Lip created unexpected files in the preview workspace.")};
    return reviewLeviLaminaPlan(output);
#endif
}
