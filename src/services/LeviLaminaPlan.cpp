#include "services/LeviLaminaPlan.hpp"
#include "services/Downloads.hpp"
#include "services/ServerInstaller.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "platform/ProcessTree.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QLockFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <algorithm>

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

#ifdef Q_OS_WIN
namespace {
QString prepareLip(const QString &cacheRoot, QString &executable)
{
    if (QSysInfo::currentCpuArchitecture() != "x86_64")
        return tr("LeviLamina Quick Setup requires Windows x64.");
    constexpr auto archiveDigest = "4c71cb30705697cd9ecce9385baa1088f31c1a74ab31b8428de02bdc5fcb9adc";
    constexpr auto exeDigest = "4a1b587d26821324deebac85fa55bba866047249eaaf3d8b7ab440991e16e4ec";
    const QDir cache(QDir(cacheRoot).filePath("lip-0.48.0-win-x64"));
    if (cacheRoot.isEmpty() || !QDir().mkpath(cache.path()) || !content::pathWithoutLinks(cacheRoot, "lip-0.48.0-win-x64"))
        return tr("Could not create a safe Lip tool directory.");
    executable = cache.filePath("lip.exe");
    const auto verified = [&] {
        return content::pathWithoutLinks(cache.path(), "lip.exe")
            && content::sha256File(executable, 20 * 1024 * 1024) == exeDigest;
    };
    QLockFile lock(cache.filePath("download.lock"));
    if (!lock.tryLock(1000)) return tr("Another LeviLamina setup is preparing Lip.");
    if (verified()) return {};
    if (QFileInfo::exists(executable) || !content::pathWithoutLinks(cache.path(), "lip.exe"))
        return tr("The cached Lip executable failed integrity verification.");
    const QTemporaryDir stage(cache.filePath("download-XXXXXX"));
    if (!stage.isValid()) return tr("Could not stage the Lip download.");
    const auto archive = downloadHttps(QUrl(
        "https://github.com/LiteLDev/lip/releases/download/v0.48.0/lip-0.48.0-win-x64.zip"), 11 * 1024 * 1024);
    if (!archive.error.isEmpty()) return archive.error;
    if (QCryptographicHash::hash(archive.bytes, QCryptographicHash::Sha256).toHex() != archiveDigest)
        return tr("The Lip download failed SHA-256 verification.");
    const auto zip = stage.filePath("lip.zip");
    const auto extracted = stage.filePath("tool");
    if (!content::saveBytes(zip, archive.bytes) || !QDir().mkdir(extracted))
        return tr("Could not stage the verified Lip archive.");
    const auto error = content::extractZip(zip, extracted, {2, 20 * 1024 * 1024, 20 * 1024 * 1024, 0});
    if (!error.isEmpty()) return error;
    const auto launcher = QDir(extracted).filePath("lip.exe");
    if (content::sha256File(launcher, 20 * 1024 * 1024) != exeDigest || !QFile::rename(launcher, executable))
        return tr("The Lip executable failed integrity verification.");
    return {};
}

NetResult runLip(const QString &executable, const QString &workspace, const QStringList &args, int timeoutMs)
{
    QProcess process;
    ProcessTree tree;
    process.setWorkingDirectory(workspace);
    process.setProcessChannelMode(QProcess::MergedChannels);
    if (!tree.prepare(process)) return {{}, tr("Could not isolate the Lip process.")};
    process.start(executable, args);
    if (!process.waitForStarted(5000)) return {{}, tr("Could not start the verified Lip tool.")};
    tree.started(process.processId());
    process.closeWriteChannel();
    const QDeadlineTimer deadline(timeoutMs);
    QByteArray output;
    while (process.state() != QProcess::NotRunning && !deadline.hasExpired() && output.size() <= outputLimit) {
        process.waitForReadyRead(250);
        output += process.read(outputLimit + 1 - output.size());
    }
    if (process.state() != QProcess::NotRunning) {
        tree.terminate();
        process.kill();
        process.waitForFinished(2000);
        return {{}, tr("Lip did not finish within the time or output limit.")};
    }
    output += process.read(outputLimit + 1 - output.size());
    if (output.size() > outputLimit)
        return {{}, tr("Lip exceeded the setup log size limit.")};
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const auto lines = QString::fromUtf8(output).split('\n', Qt::SkipEmptyParts);
        const auto first = std::max<qsizetype>(0, lines.size() - 8);
        const auto diagnostic = lines.mid(first).join('\n').trimmed().left(1600);
        return {{}, tr("Lip command failed. %1").arg(diagnostic)};
    }
    return {output, {}};
}

NetResult runLipSetup(const QString &executable, const QString &workspace, bool install)
{
    return runLip(executable, workspace, {"setup", "--game", "1.26.60", "--build", "windows",
        "--loader", "levilamina@26.60.14", install ? "--accept-eula" : "--dry-run"}, install ? 300000 : 180000);
}

constexpr auto files = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

LeviLaminaPlan preview(const QString &executable, const QString &workspace)
{
    const auto result = runLipSetup(executable, workspace, false);
    if (!result.error.isEmpty()) return {{}, result.error};
    if (!QDir(workspace).entryList(files).isEmpty())
        return {{}, tr("Lip created unexpected files in the preview workspace.")};
    return reviewLeviLaminaPlan(result.bytes);
}

QString verifyInstalledFiles(const QString &staged)
{
    const QMap<QString, QByteArray> binaries{
        {"PeEditor.exe", "505b80a252066374c414cfff01f5dbd875aedc7a8399428488ab835e19ee3796"},
        {"PreLoader.dll", "5cab8d82f3c26012b4baa5a70822035b7c4474f13aa3d42135aaac609232874f"},
        {"bedrock_runtime_data", "0608f98a843c7227967455a8d4db73cd2efaed526c7e63a603de073c18c3d191"},
        {"mods/LeviLamina/LeviLamina.dll", "d43e65b2d8a5b116cbc73a538ac10f4969fd3a208a32a02dbcba5aa9cab50c1e"},
        {"mods/LeviLamina/CrashLogger.exe", "bfb14b2e5d599dfd5261929743c3ab7829714dd75202f08e02b6412fa61c7d67"}
    };
    const QDir root(staged);
    for (auto it = binaries.cbegin(); it != binaries.cend(); ++it) {
        if (!content::pathWithoutLinks(staged, it.key()) || content::sha256File(root.filePath(it.key())) != it.value())
            return tr("Installed file failed SHA-256 verification: %1").arg(it.key());
    }
    constexpr auto originalBds = "d7b26d6c5e8f3e910f66e8cbf7e1dfde06e570032349bf7abdd070deb6e9d884";
    bool genuineBds = false;
    for (const auto &entry : {QStringLiteral("bedrock_server.exe"), QStringLiteral("bedrock_server.exe.bak")})
        if (content::pathWithoutLinks(staged, entry) && content::sha256File(root.filePath(entry)) == originalBds)
            genuineBds = true;
    if (!genuineBds || ServerInstaller::leviLaminaVersion(staged) != "26.60.14"
        || !content::windowsX64Image(root.filePath("bedrock_server_mod.exe"), false))
        return tr("The staged Bedrock build or prepared LeviLamina installation differs from the reviewed version.");
    return {};
}
}
#endif

LeviLaminaPlan previewLeviLaminaSetup(const QString &cacheRoot)
{
#ifndef Q_OS_WIN
    Q_UNUSED(cacheRoot);
    return {{}, tr("LeviLamina setup planning is available on Windows x64.")};
#else
    QString executable;
    if (const auto error = prepareLip(cacheRoot, executable); !error.isEmpty()) return {{}, error};
    const QTemporaryDir workspace(QFileInfo(executable).absoluteDir().filePath("preview-XXXXXX"));
    if (!workspace.isValid()) return {{}, tr("Could not create an empty preview workspace.")};
    return preview(executable, workspace.path());
#endif
}

NetResult previewLeviLaminaChanges(const QString &cacheRoot, const QString &workspace, const QString &removePackage)
{
#ifndef Q_OS_WIN
    Q_UNUSED(cacheRoot);
    Q_UNUSED(workspace);
    Q_UNUSED(removePackage);
    return {{}, tr("This Lip workspace requires Windows x64.")};
#else
    const auto statePath = QStringLiteral(".lip/state.json");
    if (!QDir::isAbsolutePath(workspace) || !content::pathWithoutLinks(workspace, statePath))
        return {{}, tr("The Lip workspace path is invalid.")};
    const auto state = QJsonDocument::fromJson(content::boundedRead(QDir(workspace).filePath(statePath), 4 * 1024 * 1024)).object();
    if (state.value("format").toInt() != 4 || state.value("side").toString() != "server"
        || state.value("platform").toString() != "win-x64")
        return {{}, tr("The selected server has no supported Lip workspace.")};
    static const QRegularExpression identity(QStringLiteral(R"(^github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+(?:#[A-Za-z0-9_.-]+)?$)"));
    const auto source = removePackage.section('#', 0, 0);
    if (!removePackage.isEmpty() && (!identity.match(removePackage).hasMatch()
        || source.compare("github.com/LiteLDev/bds", Qt::CaseInsensitive) == 0
        || source.compare("github.com/LiteLDev/LeviLamina", Qt::CaseInsensitive) == 0))
        return {{}, tr("Select a Lip-managed mod package. Review game or loader changes through Quick Setup.")};
    QString executable;
    if (const auto error = prepareLip(cacheRoot, executable); !error.isEmpty()) return {{}, error};
    const QStringList args = removePackage.isEmpty() ? QStringList{"update", "--dry-run"}
                                                    : QStringList{"uninstall", removePackage, "--dry-run"};
    return runLip(executable, workspace, args, 180000);
#endif
}

QString installLeviLaminaSetup(const QString &cacheRoot, const QString &destination,
                              const ServerProperties &properties, bool userAcceptedTerms)
{
    if (!userAcceptedTerms) return tr("Accept the Minecraft terms to install the server.");
#ifndef Q_OS_WIN
    Q_UNUSED(cacheRoot);
    Q_UNUSED(destination);
    Q_UNUSED(properties);
    return tr("LeviLamina Quick Setup requires Windows x64.");
#else
    if (const auto error = checkServerProperties(properties); !error.isEmpty()) return error;
    const QFileInfo target(destination);
    const auto parent = target.absoluteDir();
    const auto suitable = [&] {
        const QFileInfo current(destination);
        return content::pathWithoutLinks(parent.path(), target.fileName())
            && (!current.exists() || (current.isDir() && QDir(destination).entryList(files).isEmpty()));
    };
    if (!target.isAbsolute() || !suitable()) return tr("Select a new or empty server directory.");
    if (!QDir().mkpath(parent.path())) return tr("Could not create the parent server directory.");
    QString executable;
    if (const auto error = prepareLip(cacheRoot, executable); !error.isEmpty()) return error;
    QTemporaryDir stage(parent.filePath(".manager-levilamina-XXXXXX"));
    const auto staged = stage.filePath("server");
    if (!stage.isValid() || !QDir().mkdir(staged)) return tr("Could not create the isolated server workspace.");
    if (const auto plan = preview(executable, staged); !plan.error.isEmpty()) return plan.error;
    if (const auto result = runLipSetup(executable, staged, true); !result.error.isEmpty()) return result.error;
    if (const auto error = verifyInstalledFiles(staged); !error.isEmpty()) return error;
    if (const auto error = writeServerProperties(staged, properties); !error.isEmpty()) return error;

    auto lockName = QCryptographicHash::hash(serverPathKey(destination).toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
    QLockFile promotion(parent.filePath(".manager-levilamina-" + QString::fromLatin1(lockName) + ".lock"));
    if (!promotion.tryLock() || !suitable()) return tr("The selected server directory changed during setup.");
    const auto preserved = stage.filePath("empty-directory");
    const bool hadEmptyDirectory = QFileInfo::exists(destination);
    if (hadEmptyDirectory && !QDir().rename(destination, preserved))
        return tr("Could not move the empty folder aside for setup.");
    const bool changedWhileMoving = hadEmptyDirectory && !QDir(preserved).entryList(files).isEmpty();
    if (changedWhileMoving || !QDir().rename(staged, destination)) {
        if (hadEmptyDirectory && !QDir().rename(preserved, destination)) {
            stage.setAutoRemove(false);
            return tr("Setup could not put back the original folder. It is preserved at %1.").arg(preserved);
        }
        return tr("Could not move the verified installation into the selected directory.");
    }
    if (hadEmptyDirectory && !QDir().rmdir(preserved)) {
        stage.setAutoRemove(false);
        return tr("The server is installed, and the original folder is preserved at %1. Import the server to manage it.").arg(preserved);
    }
    return {};
#endif
}
