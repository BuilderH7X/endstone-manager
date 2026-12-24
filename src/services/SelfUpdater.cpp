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
#include <QFutureWatcher>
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
#include <QUuid>
#include <QtConcurrentRun>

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
    if (!url.isValid() || url.scheme() != QStringLiteral("https") || !url.userInfo().isEmpty()
        || (url.port() != -1 && url.port() != 443))
        return false;
    const QString h = url.host().trimmed().toLower();
    return h == QStringLiteral("github.com")
        || h == QStringLiteral("objects.githubusercontent.com")
        || h == QStringLiteral("release-assets.githubusercontent.com");
}

bool officialAssetUrl(const ManagerReleaseInfo &release, const QString &name, const QUrl &url)
{
    return url == QUrl(QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases/download/%1/%2")
        .arg(release.tagName, name));
}

QNetworkReply *requestOfficial(QNetworkAccessManager &network, const QUrl &url)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("EndstoneManager/") + QStringLiteral(ENDSTONE_VERSION));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    req.setTransferTimeout(15000);
    auto *reply = network.get(req);
    reply->setReadBufferSize(256 * 1024);
    QObject::connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl &next) {
        if (isOfficialDownloadUrl(next))
            emit reply->redirectAllowed();
        else
            reply->abort();
    });
    QTimer::singleShot(180000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    return reply;
}

bool completeDownload(const QNetworkReply *reply)
{
    return reply->error() == QNetworkReply::NoError && isOfficialDownloadUrl(reply->url())
        && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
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

const ReleaseAssetInfo *managerUpdateAsset(const ManagerReleaseInfo &release, InstallMode mode)
{
    if (release.version.isEmpty() || release.draft
        || !officialAssetUrl(release, QStringLiteral("SHA256SUMS"), release.sha256SumsUrl))
        return nullptr;

    const ReleaseAssetInfo *asset = nullptr;
    QString suffix;
    switch (mode) {
    case InstallMode::WindowsInstaller:
        asset = &release.windowsSetup;
        suffix = QStringLiteral("-Windows-x64-Setup.exe");
        break;
    case InstallMode::WindowsPortable:
        asset = &release.windowsPortable;
        suffix = QStringLiteral("-Windows-x64-Portable.zip");
        break;
    case InstallMode::LinuxPortable:
        asset = &release.linuxTarball;
        suffix = QStringLiteral("-Linux-x86_64.tar.gz");
        break;
    case InstallMode::LinuxSystemManaged:
        return nullptr;
    }
    const auto expected = QStringLiteral("EndstoneManager-") + release.version + suffix;
    return asset && asset->name == expected && asset->sizeBytes > 0
        && asset->sizeBytes <= maxSelfUpdatePackageBytes && officialAssetUrl(release, expected, asset->downloadUrl)
        ? asset : nullptr;
}

bool updateDiskSpaceAvailable(qint64 available, qint64 packageBytes)
{
    return packageBytes > 0 && packageBytes <= maxSelfUpdatePackageBytes
        && available >= qMax<qint64>(256LL * 1024 * 1024, packageBytes * 3);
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
    if (!spec.installerPath.isEmpty())
        lines << QStringLiteral("installerPath=%1").arg(spec.installerPath);
    if (!spec.workspaceDir.isEmpty())
        lines << QStringLiteral("workspaceDir=%1").arg(spec.workspaceDir);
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
        if (srv->running() || srv->retryPending() || srv->state() == ServerProcess::State::Starting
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
        if (srv && (srv->canStop() || srv->running() || srv->retryPending()))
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
    if (resultPath.isEmpty() && res.succeeded && res.newVersion != QCoreApplication::applicationVersion()) {
        res.succeeded = false;
        res.error = trS("The restarted application's version did not match the update.");
    }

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

SelfUpdateController::SelfUpdateController(QObject *parent, QNetworkAccessManager *network)
    : QObject(parent), network_(network ? network : new QNetworkAccessManager(this))
{}

void SelfUpdateController::cancelDownload()
{
    if (activeReply_) {
        cancelled_ = true;
        activeReply_->abort();
    }
}

void SelfUpdateController::downloadAndStage(
    const ManagerReleaseInfo &release, const ReleaseAssetInfo &asset, InstallMode mode)
{
    if (downloading_)
        return;

    clearStagedPackage();
    cancelled_ = false;
    const auto fail = [this](const QString &error) {
        downloading_ = false;
        clearStagedPackage();
        emit stageCompleted(false, {}, error);
    };
    const auto *expected = managerUpdateAsset(release, mode);
    if (!expected || asset.name != expected->name || asset.downloadUrl != expected->downloadUrl
        || asset.sizeBytes != expected->sizeBytes || asset.sha256 != expected->sha256
        || compareVersions(release.version, QCoreApplication::applicationVersion()) <= 0) {
        fail(trS("No compatible official application update package is available."));
        return;
    }

    const QString cacheBase = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/updates");
    if (!QDir().mkpath(cacheBase) || !updateDiskSpaceAvailable(QStorageInfo(cacheBase).bytesAvailable(), asset.sizeBytes)) {
        fail(trS("Insufficient disk space to download and stage the update."));
        return;
    }
    workspace_ = std::make_shared<QTemporaryDir>(QDir(cacheBase).filePath(QStringLiteral("package-XXXXXX")));
    if (!workspace_->isValid()) {
        fail(trS("Could not create a private update staging directory."));
        return;
    }

    downloading_ = true;
    emit downloadPhaseChanged(DownloadPhase::Preparing);
    auto *reply = requestOfficial(*network_, release.sha256SumsUrl);
    activeReply_ = reply;
    auto bytes = std::make_shared<QByteArray>();
    const auto readManifest = [reply, bytes] {
        *bytes += reply->readAll();
        if (bytes->size() > 65536)
            reply->abort();
    };
    connect(reply, &QNetworkReply::readyRead, this, readManifest);
    connect(reply, &QNetworkReply::finished, this, [this, reply, bytes, readManifest, release, asset, mode, fail] {
        activeReply_ = nullptr;
        reply->deleteLater();
        if (cancelled_) {
            fail(trS("Update download cancelled."));
            return;
        }
        readManifest();
        if (!completeDownload(reply) || bytes->size() > 65536) {
            fail(trS("Could not download the official SHA256SUMS."));
            return;
        }
        const auto sums = parseSha256Sums(*bytes);
        const auto manifestHash = toLowerHexSha256(sums.value(asset.name));
        if (manifestHash.isEmpty() || (!asset.sha256.isEmpty() && toLowerHexSha256(asset.sha256) != manifestHash)) {
            fail(trS("The release manifest is missing the package checksum or disagrees with GitHub's asset digest."));
            return;
        }
        const auto workspace = workspace_;
        const auto package = workspace->filePath(asset.name);
        auto *file = new QFile(package, this);
        if (!file->open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            file->deleteLater();
            fail(trS("Could not open the update package for writing."));
            return;
        }
        auto *payloadReply = requestOfficial(*network_, asset.downloadUrl);
        activeReply_ = payloadReply;
        emit downloadPhaseChanged(DownloadPhase::Downloading);
        auto writeFailed = std::make_shared<bool>(false);
        const auto writePayload = [this, payloadReply, file, asset, writeFailed] {
            if (*writeFailed || cancelled_)
                return;
            const QByteArray chunk = payloadReply->readAll();
            if (chunk.isEmpty())
                return;
            if (file->size() + chunk.size() > asset.sizeBytes || file->write(chunk) != chunk.size()) {
                *writeFailed = true;
                payloadReply->abort();
                return;
            }
            emit downloadProgress(file->size(), asset.sizeBytes);
        };
        connect(payloadReply, &QNetworkReply::readyRead, this, writePayload);
        connect(payloadReply, &QNetworkReply::finished, this,
            [this, payloadReply, file, fail, asset, release, mode, workspace, package, sums, writePayload, writeFailed] {
                activeReply_ = nullptr;
                payloadReply->deleteLater();
                writePayload();
                const bool flushed = file->flush();
                file->close();
                file->deleteLater();
                if (cancelled_) {
                    fail(trS("Update download cancelled."));
                    return;
                }
                if (*writeFailed || !flushed || !completeDownload(payloadReply)) {
                    fail(trS("Update download failed: %1").arg(*writeFailed || !flushed
                        ? trS("Package exceeds its declared size or could not be written.") : payloadReply->errorString()));
                    return;
                }

                emit downloadPhaseChanged(DownloadPhase::Verifying);
                auto *watcher = new QFutureWatcher<PreparedPackage>(this);
                connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, fail] {
                    const auto prepared = watcher->result();
                    watcher->deleteLater();
                    downloading_ = false;
                    if (!prepared.error.isEmpty()) {
                        fail(prepared.error);
                        return;
                    }
                    prepared_ = prepared;
                    emit stageCompleted(true, prepared.path, prepared.detail);
                });
                watcher->setFuture(QtConcurrent::run([workspace, package, release, asset, sums, mode] {
                    PreparedPackage prepared;
                    const auto check = verifyManagerPackage(release, asset, sums, package, mode);
                    prepared.error = check.error;
                    if (!check.ok)
                        return prepared;
                    prepared.path = package;
                    prepared.version = release.version;
                    prepared.mode = mode;
                    prepared.detail = check.detail;
                    if (mode != InstallMode::WindowsInstaller) {
                        prepared.payload = stagePortableArchive(package, workspace->filePath(QStringLiteral("payload")), prepared.error);
                    }
                    return prepared;
                }));
            });
    });
}

void SelfUpdateController::clearStagedPackage()
{
    if (!downloading_) {
        prepared_ = {};
        workspace_.reset();
    }
}

bool SelfUpdateController::isPreparedFor(const QString &version, InstallMode mode) const
{
    return !downloading_ && !version.isEmpty() && prepared_.version == version
        && prepared_.mode == mode && workspace_ && !prepared_.path.isEmpty()
        && QFileInfo::exists(prepared_.path);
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

    if (packagePath != prepared_.path || prepared_.version != release.version || prepared_.mode != mode
        || !workspace_ || !QFileInfo::exists(packagePath)) {
        if (error) *error = trS("The verified package is unavailable. Download the update again.");
        return false;
    }

    if (QFileInfo(packagePath).fileName() != asset.name) {
        if (error) *error = trS("The verified package no longer matches the selected release.");
        return false;
    }
    const QString payloadDir = prepared_.payload;

    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString helperName = QStringLiteral("EndstoneManagerUpdater.exe");
    const QString appExeName = QStringLiteral("EndstoneManager.exe");
#else
    const QString helperName = QStringLiteral("EndstoneManagerUpdater");
    const QString appExeName = QStringLiteral("launch.sh");
#endif
    QString helperPath = QDir(appDir).filePath(helperName);
    if (!QFileInfo::exists(helperPath) && !payloadDir.isEmpty())
        helperPath = QDir(payloadDir).filePath(helperName);

    PortableManifestSpec spec;
    spec.parentPid = QCoreApplication::applicationPid();
    spec.targetDir = appDir;
    spec.stageDir = payloadDir;
    spec.rollbackDir = QDir(appDir).filePath(QStringLiteral(".manager-update-backup-") + QUuid::createUuid().toString(QUuid::Id128));
    spec.workspaceDir = workspace_->path();
    if (mode == InstallMode::WindowsInstaller)
        spec.installerPath = packagePath;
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

    UpdateHistoryStore history;
    UpdateHistoryEntry he;
    he.component = QStringLiteral("Endstone Manager");
    he.previousVersion = spec.previousVersion;
    he.newVersion = release.version;
    he.result = QStringLiteral("Staged");
    he.detail = trS("Verified update handed off to EndstoneManagerUpdater.");
    history.append(he);

    workspace_->setAutoRemove(false);
    if (quitAppOnHandoff)
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    return true;
}

} // namespace updates
