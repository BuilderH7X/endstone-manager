#include "services/SelfUpdater.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerManager.hpp"
#include "server/ServerProcess.hpp"
#include "services/Diagnostics.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTimer>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <softpub.h>
#include <wintrust.h>
#pragma comment(lib, "wintrust.lib")
#endif

namespace updates {
namespace {

constexpr qint64 maxSelfUpdatePackageBytes = 512LL * 1024 * 1024;
constexpr qint64 maxResultJsonBytes = 65536;

QString trS(const char *msg)
{
    return QCoreApplication::translate("UpdateCenter", msg);
}

bool isOfficialDownloadUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0)
        return false;
    const QString h = url.host().trimmed().toLower();
    return h == QStringLiteral("github.com")
        || h == QStringLiteral("objects.githubusercontent.com")
        || h == QStringLiteral("release-assets.githubusercontent.com");
}

QByteArray toLowerHexSha256(const QByteArray &in)
{
    if (in.size() == 32)
        return in.toHex().toLower();
    if (in.size() == 64) {
        const QByteArray lower = in.trimmed().toLower();
        for (char c : lower) {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
                return {};
        }
        return lower;
    }
    return {};
}

QByteArray expectedHashForAsset(
    const ReleaseAssetInfo &asset,
    const QHash<QString, QByteArray> &sha256Sums)
{
    if (!asset.sha256.isEmpty())
        return toLowerHexSha256(asset.sha256);
    if (!asset.name.isEmpty() && sha256Sums.contains(asset.name))
        return toLowerHexSha256(sha256Sums.value(asset.name));
    return {};
}

bool checkPeSignatureValid(const QString &filePath, bool &signaturePresent)
{
    signaturePresent = false;
#ifdef Q_OS_WIN
    const std::wstring wpath = QDir::toNativeSeparators(filePath).toStdWString();
    WINTRUST_FILE_INFO fileInfo{};
    fileInfo.cbStruct = sizeof(WINTRUST_FILE_INFO);
    fileInfo.pcwszFilePath = wpath.c_str();

    WINTRUST_DATA winTrust{};
    winTrust.cbStruct = sizeof(WINTRUST_DATA);
    winTrust.dwUIChoice = WTD_UI_NONE;
    winTrust.fdwRevocationChecks = WTD_REVOKE_NONE;
    winTrust.dwUnionChoice = WTD_CHOICE_FILE;
    winTrust.pFile = &fileInfo;
    winTrust.dwStateAction = WTD_STATEACTION_VERIFY;
    winTrust.dwProvFlags = WTD_SAFER_FLAG;

    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG status = WinVerifyTrust(nullptr, &policy, &winTrust);
    winTrust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policy, &winTrust);

    if (status == ERROR_SUCCESS) {
        signaturePresent = true;
        return true;
    }
    signaturePresent = (status != TRUST_E_NOSIGNATURE);
    return false;
#else
    Q_UNUSED(filePath);
    return false;
#endif
}

bool safeRelativeArchivePath(const QString &entryName)
{
    if (entryName.isEmpty() || entryName.startsWith('/') || entryName.startsWith('\\') || entryName.contains(':'))
        return false;
    const QStringList parts = entryName.split(QRegularExpression(QStringLiteral(R"([/\\])")), Qt::SkipEmptyParts);
    return !parts.contains(QStringLiteral(".")) && !parts.contains(QStringLiteral(".."));
}

} // namespace

InstallMode detectInstallMode(const QString &appDir)
{
    const QString dir = appDir.isEmpty() ? QCoreApplication::applicationDirPath() : appDir;
#ifdef Q_OS_WIN
    if (QFileInfo::exists(QDir(dir).filePath(QStringLiteral("unins000.exe")))
        || QFileInfo::exists(QDir(dir).filePath(QStringLiteral("unins000.dat")))) {
        return InstallMode::WindowsInstaller;
    }
    const QString clean = QDir::cleanPath(dir).toLower();
    if (clean.contains(QStringLiteral("/program files")) && !QFileInfo(dir).isWritable())
        return InstallMode::WindowsInstaller;
    return InstallMode::WindowsPortable;
#else
    const QString clean = QDir::cleanPath(dir);
    if (clean.startsWith(QStringLiteral("/usr/")) || clean.startsWith(QStringLiteral("/opt/"))
        || !QFileInfo(dir).isWritable()) {
        return InstallMode::LinuxSystemManaged;
    }
    return InstallMode::LinuxPortable;
#endif
}

QString installModeLabel(InstallMode mode)
{
    switch (mode) {
    case InstallMode::WindowsInstaller: return trS("Windows Installer");
    case InstallMode::WindowsPortable: return trS("Windows Portable");
    case InstallMode::LinuxPortable: return trS("Linux Portable");
    case InstallMode::LinuxSystemManaged: return trS("Linux System-Managed Package");
    }
    return {};
}

QString defaultSelfUpdateResultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/last-update-result.json");
}

IntegrityCheckResult verifyManagerPackage(
    const ManagerReleaseInfo &release,
    const ReleaseAssetInfo &asset,
    const QHash<QString, QByteArray> &sha256Sums,
    const QString &localFilePath,
    InstallMode mode,
    bool allowLocalTestFixture)
{
    IntegrityCheckResult res;
    if (asset.name.isEmpty()) {
        res.error = trS("Missing package asset name.");
        return res;
    }
    if (!allowLocalTestFixture && !isOfficialDownloadUrl(asset.downloadUrl)) {
        res.error = trS("Rejected update package outside official GitHub Releases origin.");
        return res;
    }

    const QString archExpect = QStringLiteral("64");
    Q_UNUSED(archExpect);
#ifdef Q_OS_WIN
    if (!asset.name.contains(QStringLiteral("Windows-x64"), Qt::CaseInsensitive)) {
        res.error = trS("Asset %1 does not match Windows x64 platform.").arg(asset.name);
        return res;
    }
#else
    if (!asset.name.contains(QStringLiteral("Linux-x86_64"), Qt::CaseInsensitive)) {
        res.error = trS("Asset %1 does not match Linux x86_64 platform.").arg(asset.name);
        return res;
    }
#endif
    if (!release.version.isEmpty() && !asset.name.contains(release.version, Qt::CaseInsensitive)) {
        res.error = trS("Asset %1 does not match release version %2.").arg(asset.name, release.version);
        return res;
    }

    const QByteArray expectedShaHex = expectedHashForAsset(asset, sha256Sums);
    if (expectedShaHex.size() != 64) {
        res.error = trS("Publisher SHA-256 checksum unavailable; refusing unverified package.");
        return res;
    }

    const QFileInfo fi(localFilePath);
    if (!fi.exists() || !fi.isFile() || fi.size() <= 0 || fi.size() > maxSelfUpdatePackageBytes) {
        res.error = trS("Downloaded update file is missing or invalid in size.");
        return res;
    }
    if (asset.sizeBytes > 0 && fi.size() != asset.sizeBytes) {
        res.error = trS("Downloaded size (%1 bytes) does not match expected %2 bytes.")
            .arg(fi.size()).arg(asset.sizeBytes);
        return res;
    }

    const QByteArray actualShaHex = toLowerHexSha256(content::sha256File(localFilePath, maxSelfUpdatePackageBytes));
    res.actualSha256 = QByteArray::fromHex(actualShaHex);
    if (actualShaHex.isEmpty() || actualShaHex != expectedShaHex) {
        res.error = trS("SHA-256 verification failed for %1.").arg(asset.name);
        return res;
    }

    if (asset.name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
        QString zerr;
        const content::ArchiveLimits limits{16000, 256LL * 1024 * 1024, maxSelfUpdatePackageBytes, 2};
        const QStringList entries = content::zipContents(localFilePath, zerr, limits);
        if (!zerr.isEmpty() || entries.isEmpty()) {
            res.error = zerr.isEmpty() ? trS("Portable archive contains no entries.") : zerr;
            return res;
        }
        bool hasMainBinary = false;
        for (const QString &entry : entries) {
            if (!safeRelativeArchivePath(entry)) {
                res.error = trS("Rejected unsafe path inside archive: %1").arg(entry);
                return res;
            }
            if (entry.compare(QStringLiteral("EndstoneManager.exe"), Qt::CaseInsensitive) == 0
                || entry.endsWith(QStringLiteral("/EndstoneManager.exe"), Qt::CaseInsensitive)) {
                hasMainBinary = true;
            }
        }
        if (!hasMainBinary) {
            res.error = trS("Archive does not contain EndstoneManager.exe.");
            return res;
        }
        res.detail = trS("SHA-256 and ZIP structure verified (%1 entries).").arg(entries.size());
    } else if (asset.name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
        QFile f(localFilePath);
        if (!f.open(QIODevice::ReadOnly) || f.read(2) != QByteArrayLiteral("MZ")) {
            res.error = trS("Installer executable header is invalid.");
            return res;
        }
        res.signatureChecked = true;
        bool sigPresent = false;
        res.authenticodeValid = checkPeSignatureValid(localFilePath, sigPresent);
        if (res.authenticodeValid) {
            res.detail = trS("SHA-256 + Windows Authenticode signature verified.");
        } else if (sigPresent) {
            res.error = trS("Windows Authenticode signature on installer is invalid or untrusted.");
            return res;
        } else {
            // Unsigned community builds still verified via official GitHub release URL + SHA256SUMS.
            res.detail = trS("SHA-256 verified against official release metadata (unsigned executable).");
        }
    } else if (asset.name.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive)) {
        QFile f(localFilePath);
        if (!f.open(QIODevice::ReadOnly) || f.read(2) != QByteArrayLiteral("\x1f\x8b")) {
            res.error = trS("Linux tarball header is not valid gzip.");
            return res;
        }
        QProcess tarList;
        tarList.start(QStringLiteral("tar"), {QStringLiteral("-tzf"), localFilePath});
        if (!tarList.waitForFinished(15000) || tarList.exitCode() != 0) {
            res.error = trS("Could not inspect Linux tarball contents.");
            return res;
        }
        const QStringList entries = QString::fromUtf8(tarList.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
        bool hasMainBinary = false;
        for (const QString &entry : entries) {
            QString trimmed = entry.trimmed();
            if (trimmed.startsWith(QStringLiteral("./")))
                trimmed = trimmed.mid(2);
            if (!trimmed.isEmpty() && !safeRelativeArchivePath(trimmed)) {
                res.error = trS("Rejected unsafe path inside Linux tarball: %1").arg(entry);
                return res;
            }
            if (trimmed == QStringLiteral("EndstoneManager")
                || trimmed.endsWith(QStringLiteral("/EndstoneManager"))) {
                hasMainBinary = true;
            }
        }
        if (!hasMainBinary) {
            res.error = trS("Linux tarball does not contain EndstoneManager binary.");
            return res;
        }
        res.detail = trS("SHA-256 and tarball structure verified (%1 entries).").arg(entries.size());
    } else {
        Q_UNUSED(mode);
        res.error = trS("Unsupported update package format: %1").arg(asset.name);
        return res;
    }

    res.ok = true;
    return res;
}

bool writePortableUpdaterManifest(const QString &manifestPath, const PortableManifestSpec &spec)
{
    QStringList lines;
    lines << QStringLiteral("parentPid=%1").arg(spec.parentPid);
    lines << QStringLiteral("targetDir=%1").arg(spec.targetDir);
    lines << QStringLiteral("stageDir=%1").arg(spec.stageDir);
    lines << QStringLiteral("rollbackDir=%1").arg(spec.rollbackDir);
    lines << QStringLiteral("resultPath=%1").arg(spec.resultPath);
    lines << QStringLiteral("launchExe=%1").arg(spec.launchExe);
    lines << QStringLiteral("previousVersion=%1").arg(spec.previousVersion);
    lines << QStringLiteral("newVersion=%1").arg(spec.newVersion);
    lines << QStringLiteral("relaunch=%1").arg(spec.relaunch ? 1 : 0);
    if (!spec.simulateFailRelPath.isEmpty())
        lines << QStringLiteral("simulateFailRelPath=%1").arg(spec.simulateFailRelPath);

    QDir().mkpath(QFileInfo(manifestPath).absolutePath());
    return content::saveBytes(manifestPath, (lines.join('\n') + '\n').toUtf8());
}

QString stagePortableArchive(const QString &archivePath, const QString &stageDir, QString &error)
{
    error.clear();
    QDir(stageDir).removeRecursively();
    if (!QDir().mkpath(stageDir)) {
        error = trS("Could not create portable update staging directory.");
        return {};
    }

    if (archivePath.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
        const content::ArchiveLimits limits{16000, 256LL * 1024 * 1024, maxSelfUpdatePackageBytes, 2};
        error = content::extractZip(archivePath, stageDir, limits);
    } else if (archivePath.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive)) {
        QProcess tar;
        tar.start(QStringLiteral("tar"), {QStringLiteral("-xzf"), archivePath, QStringLiteral("-C"), stageDir});
        if (!tar.waitForFinished(60000) || tar.exitCode() != 0)
            error = trS("Failed to extract Linux archive: %1").arg(QString::fromUtf8(tar.readAllStandardError()));
    } else {
        error = trS("Unsupported portable archive format.");
    }
    if (!error.isEmpty())
        return {};

    // Flatten if archive contained a single wrapper directory
    const QFileInfoList rootEntries = QDir(stageDir).entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
    if (rootEntries.size() == 1 && rootEntries.first().isDir()) {
        const QString nested = rootEntries.first().absoluteFilePath();
#ifdef Q_OS_WIN
        const QString bin = QStringLiteral("EndstoneManager.exe");
#else
        const QString bin = QStringLiteral("EndstoneManager");
#endif
        if (QFileInfo::exists(QDir(nested).filePath(bin)))
            return nested;
    }
    return stageDir;
}

bool invokePortableUpdater(
    const QString &updaterExecutablePath,
    const PortableManifestSpec &spec,
    bool syncNoRelaunch,
    QString *error)
{
    if (!QFileInfo::exists(updaterExecutablePath)) {
        if (error) *error = trS("Portable updater helper binary (%1) was not found.").arg(updaterExecutablePath);
        return false;
    }

    // Copy helper outside targetDir so self-updates can overwrite EndstoneManagerUpdater safely.
    const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
        + QStringLiteral("/endstone-manager-updater-%1").arg(QDateTime::currentMSecsSinceEpoch());
    if (!QDir().mkpath(tempRoot)) {
        if (error) *error = trS("Could not prepare updater temporary workspace.");
        return false;
    }
    const QString helperCopy = QDir(tempRoot).filePath(QFileInfo(updaterExecutablePath).fileName());
    QFile::remove(helperCopy);
    if (!QFile::copy(updaterExecutablePath, helperCopy)) {
        if (error) *error = trS("Could not stage portable updater helper binary.");
        return false;
    }
    QFile::setPermissions(helperCopy, QFile::permissions(updaterExecutablePath));

    const QString manifestPath = QDir(tempRoot).filePath(QStringLiteral("update-manifest.txt"));
    if (!writePortableUpdaterManifest(manifestPath, spec)) {
        if (error) *error = trS("Could not write portable updater manifest.");
        return false;
    }

    QStringList args{QStringLiteral("--apply"), manifestPath};
    if (syncNoRelaunch) {
        args << QStringLiteral("--no-relaunch");
        QProcess proc;
        proc.start(helperCopy, args);
        if (!proc.waitForFinished(45000) || proc.exitCode() != 0) {
            if (error) {
                const QString errOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
                *error = errOut.isEmpty() ? trS("Portable updater exited with code %1.").arg(proc.exitCode()) : errOut;
            }
            return false;
        }
        return true;
    }

    if (!QProcess::startDetached(helperCopy, args, tempRoot)) {
        if (error) *error = trS("Could not start portable updater helper.");
        return false;
    }
    return true;
}

QStringList activeServerNames(const ServerManager &manager)
{
    QStringList running;
    for (ServerProcess *srv : manager.servers()) {
        if (!srv)
            continue;
        if (srv->running() || srv->state() == ServerProcess::State::Starting
            || srv->state() == ServerProcess::State::Online
            || srv->state() == ServerProcess::State::Stopping
            || srv->state() == ServerProcess::State::Restarting) {
            running.append(srv->definition().name);
        }
    }
    return running;
}

bool stopAllServersGracefully(ServerManager &manager, int timeoutMs)
{
    const auto servers = manager.servers();
    for (ServerProcess *srv : servers) {
        if (srv && srv->canStop())
            srv->stop();
        else if (srv && srv->running())
            srv->stop();
    }
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (activeServerNames(manager).isEmpty())
            return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 40);
    }
    return activeServerNames(manager).isEmpty();
}

SelfUpdateResult consumeLastSelfUpdateResult(const QString &resultPath)
{
    const QString path = resultPath.isEmpty() ? defaultSelfUpdateResultPath() : resultPath;
    SelfUpdateResult res;
    if (!QFileInfo::exists(path))
        return res;

    const QByteArray raw = content::boundedRead(path, maxResultJsonBytes);
    QFile::remove(path);
    const auto obj = QJsonDocument::fromJson(raw).object();
    if (obj.isEmpty())
        return res;

    res.present = true;
    res.succeeded = obj.value(QStringLiteral("succeeded")).toBool(false);
    res.rolledBack = obj.value(QStringLiteral("rolledBack")).toBool(false);
    res.previousVersion = obj.value(QStringLiteral("previousVersion")).toString();
    res.newVersion = obj.value(QStringLiteral("newVersion")).toString();
    res.error = obj.value(QStringLiteral("error")).toString();

    UpdateHistoryStore history;
    UpdateHistoryEntry h;
    h.component = QStringLiteral("Endstone Manager");
    h.previousVersion = res.previousVersion;
    h.newVersion = res.newVersion;
    h.result = res.succeeded ? QStringLiteral("Succeeded") : (res.rolledBack ? QStringLiteral("RolledBack") : QStringLiteral("Failed"));
    h.rollbackStatus = res.rolledBack ? QStringLiteral("Restored") : QStringLiteral("None");
    h.detail = res.error.isEmpty() ? trS("Portable application update applied.") : res.error;
    history.append(h);
    return res;
}

SelfUpdateController::SelfUpdateController(QObject *parent)
    : QObject(parent), network_(new QNetworkAccessManager(this))
{}

void SelfUpdateController::cancelDownload()
{
    cancelled_ = true;
    if (activeReply_)
        activeReply_->abort();
}

void SelfUpdateController::downloadAndStage(
    const ManagerReleaseInfo &release,
    const ReleaseAssetInfo &asset,
    const QHash<QString, QByteArray> &sha256Sums,
    InstallMode mode)
{
    if (downloading_) {
        emit stageCompleted(false, {}, trS("Another Manager update download is already running."));
        return;
    }
    if (!isOfficialDownloadUrl(asset.downloadUrl)) {
        emit stageCompleted(false, {}, trS("Download blocked: non-official release asset URL."));
        return;
    }

    const QString cacheBase = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/updates/packages");
    QDir().mkpath(cacheBase);

    const QStorageInfo storage(cacheBase);
    const qint64 minFree = qMax<qint64>(256LL * 1024 * 1024, asset.sizeBytes * 3);
    if (storage.isValid() && storage.bytesAvailable() > 0 && storage.bytesAvailable() < minFree) {
        emit stageCompleted(false, {}, trS("Insufficient disk space to download and stage the update."));
        return;
    }

    const QString destPath = QDir(cacheBase).filePath(QFileInfo(asset.name).fileName());
    const QString partPath = destPath + QStringLiteral(".part");
    QFile::remove(partPath);
    auto *outFile = new QFile(partPath, this);
    if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        outFile->deleteLater();
        emit stageCompleted(false, {}, trS("Could not open staging file for writing."));
        return;
    }

    downloading_ = true;
    cancelled_ = false;
    QNetworkRequest req(asset.downloadUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("EndstoneManager/") + QStringLiteral(ENDSTONE_VERSION));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60000);

    activeReply_ = network_->get(req);
    connect(activeReply_, &QNetworkReply::downloadProgress, this, &SelfUpdateController::downloadProgress);
    connect(activeReply_, &QNetworkReply::readyRead, this, [this, outFile] {
        if (!activeReply_)
            return;
        const QByteArray chunk = activeReply_->readAll();
        if (outFile->size() + chunk.size() > maxSelfUpdatePackageBytes) {
            cancelled_ = true;
            activeReply_->abort();
            return;
        }
        outFile->write(chunk);
    });
    connect(activeReply_, &QNetworkReply::finished, this,
        [this, outFile, partPath, destPath, release, asset, sha256Sums, mode] {
            QNetworkReply *reply = activeReply_;
            activeReply_ = nullptr;
            downloading_ = false;

            outFile->flush();
            outFile->close();
            outFile->deleteLater();

            const auto cleanupPart = [&] { QFile::remove(partPath); };

            if (cancelled_) {
                cleanupPart();
                reply->deleteLater();
                emit stageCompleted(false, {}, trS("Update download cancelled."));
                return;
            }
            const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QUrl finalUrl = reply->url();
            const bool netErr = (reply->error() != QNetworkReply::NoError);
            const QString netErrMsg = reply->errorString();
            reply->deleteLater();

            if (netErr || (httpStatus != 0 && (httpStatus < 200 || httpStatus >= 300))
                || (!finalUrl.isEmpty() && !isOfficialDownloadUrl(finalUrl))) {
                cleanupPart();
                emit stageCompleted(false, {}, trS("Update download failed: %1").arg(netErrMsg));
                return;
            }

            QFile::remove(destPath);
            if (!QFile::rename(partPath, destPath)) {
                cleanupPart();
                emit stageCompleted(false, {}, trS("Could not finalize downloaded update package."));
                return;
            }

            const auto check = verifyManagerPackage(release, asset, sha256Sums, destPath, mode, false);
            if (!check.ok) {
                QFile::remove(destPath);
                emit stageCompleted(false, {}, check.error);
                return;
            }
            emit stageCompleted(true, destPath, check.detail);
        });
}

bool SelfUpdateController::applyVerifiedPackage(
    const ManagerReleaseInfo &release,
    const ReleaseAssetInfo &asset,
    const QString &packagePath,
    InstallMode mode,
    ServerManager *servers,
    QString *error,
    bool quitAppOnHandoff)
{
    if (servers) {
        const QStringList active = activeServerNames(*servers);
        if (!active.isEmpty()) {
            if (error) {
                *error = trS("Running managed servers (%1) must be stopped cleanly before Manager restarts.")
                    .arg(active.join(QStringLiteral(", ")));
            }
            return false;
        }
    }

    if (mode == InstallMode::LinuxSystemManaged) {
        if (error) {
            *error = trS("Linux system-managed installations cannot be overwritten automatically without package-manager authorization. Download the official archive or upgrade via your package manager.");
        }
        return false;
    }

    UpdateHistoryStore history;
    if (mode == InstallMode::WindowsInstaller) {
#ifdef Q_OS_WIN
        const QStringList args{QStringLiteral("/CLOSEAPPLICATIONS"), QStringLiteral("/RESTARTAPPLICATIONS")};
        if (!QProcess::startDetached(packagePath, args, QFileInfo(packagePath).absolutePath())) {
            if (error) *error = trS("Could not launch installer %1.").arg(asset.name);
            return false;
        }
        UpdateHistoryEntry he;
        he.component = QStringLiteral("Endstone Manager");
        he.previousVersion = QCoreApplication::applicationVersion();
        he.newVersion = release.version;
        he.result = QStringLiteral("Staged");
        he.detail = trS("Launched official Windows Setup.exe handoff.");
        history.append(he);
        if (quitAppOnHandoff)
            QTimer::singleShot(150, qApp, &QCoreApplication::quit);
        return true;
#endif
    }

    // Windows Portable or Linux Portable via EndstoneManagerUpdater
    const QString stageRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/updates/stage-%1").arg(release.version);
    QString stageErr;
    const QString payloadDir = stagePortableArchive(packagePath, stageRoot, stageErr);
    if (payloadDir.isEmpty()) {
        if (error) *error = stageErr;
        return false;
    }

    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString helperName = QStringLiteral("EndstoneManagerUpdater.exe");
    const QString appExeName = QStringLiteral("EndstoneManager.exe");
#else
    const QString helperName = QStringLiteral("EndstoneManagerUpdater");
    const QString appExeName = QStringLiteral("EndstoneManager");
#endif
    QString helperPath = QDir(appDir).filePath(helperName);
    if (!QFileInfo::exists(helperPath))
        helperPath = QDir(payloadDir).filePath(helperName);

    PortableManifestSpec spec;
    spec.parentPid = QCoreApplication::applicationPid();
    spec.targetDir = appDir;
    spec.stageDir = payloadDir;
    spec.rollbackDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/update-rollback/%1").arg(QCoreApplication::applicationVersion());
    spec.resultPath = defaultSelfUpdateResultPath();
    spec.launchExe = appExeName;
    spec.previousVersion = QCoreApplication::applicationVersion();
    spec.newVersion = release.version;
    spec.relaunch = true;

    QString invokeErr;
    if (!invokePortableUpdater(helperPath, spec, false, &invokeErr)) {
        if (error) *error = invokeErr;
        return false;
    }

    UpdateHistoryEntry he;
    he.component = QStringLiteral("Endstone Manager");
    he.previousVersion = spec.previousVersion;
    he.newVersion = release.version;
    he.result = QStringLiteral("Staged");
    he.detail = trS("Portable update staged via EndstoneManagerUpdater.");
    history.append(he);

    if (quitAppOnHandoff)
        QTimer::singleShot(150, qApp, &QCoreApplication::quit);
    return true;
}

} // namespace updates
