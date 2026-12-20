#pragma once

#include "services/UpdateEngine.hpp"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>

class ServerManager;
class QNetworkAccessManager;
class QNetworkReply;

namespace updates {

enum class InstallMode {
    WindowsInstaller,
    WindowsPortable,
    LinuxPortable,
    LinuxSystemManaged
};

struct IntegrityCheckResult {
    bool ok = false;
    bool signatureChecked = false;
    bool authenticodeValid = false;
    QByteArray actualSha256;
    QString error;
    QString detail;
};

struct SelfUpdateResult {
    bool present = false;
    bool succeeded = false;
    bool rolledBack = false;
    QString previousVersion;
    QString newVersion;
    QString error;
};

struct PortableManifestSpec {
    qint64 parentPid = 0;
    QString targetDir;
    QString stageDir;
    QString rollbackDir;
    QString resultPath;
    QString launchExe;
    QString previousVersion;
    QString newVersion;
    bool relaunch = true;
    QString simulateFailRelPath;
};

InstallMode detectInstallMode(const QString &appDir = {});
QString installModeLabel(InstallMode mode);

/// Verifies URL origin, asset naming, byte size, publisher SHA-256 checksum,
/// and archive/PE structure (plus Authenticode status when applicable on Windows).
IntegrityCheckResult verifyManagerPackage(
    const ManagerReleaseInfo &release,
    const ReleaseAssetInfo &asset,
    const QHash<QString, QByteArray> &sha256Sums,
    const QString &localFilePath,
    InstallMode mode,
    bool allowLocalTestFixture = false);

/// Returns true and cleanly writes the manifest for EndstoneManagerUpdater.
bool writePortableUpdaterManifest(const QString &manifestPath, const PortableManifestSpec &spec);

/// Runs EndstoneManagerUpdater synchronously (--no-relaunch test mode) or detached.
QString stagePortableArchive(
    const QString &archivePath,
    const QString &stageDir,
    QString &error);

/// Launches EndstoneManagerUpdater cleanly on a portable directory (or synchronously when syncNoRelaunch=true).
bool invokePortableUpdater(
    const QString &updaterExecutablePath,
    const PortableManifestSpec &spec,
    bool syncNoRelaunch = false,
    QString *error = nullptr);

/// Running/busy managed server names preventing safe Manager restart.
QStringList activeServerNames(const ServerManager &manager);

/// Requests graceful stop for all running managed servers before an approved Manager update.
bool stopAllServersGracefully(ServerManager &manager, int timeoutMs = 15000);

/// Reads and clears any post-update result written by EndstoneManagerUpdater.
SelfUpdateResult consumeLastSelfUpdateResult(const QString &resultPath = {});
QString defaultSelfUpdateResultPath();

class SelfUpdateController final : public QObject {
    Q_OBJECT
public:
    explicit SelfUpdateController(QObject *parent = nullptr);

    void downloadAndStage(
        const ManagerReleaseInfo &release,
        const ReleaseAssetInfo &asset,
        const QHash<QString, QByteArray> &sha256Sums,
        InstallMode mode);
    void cancelDownload();
    bool busy() const { return downloading_; }

    /// Applies an already downloaded & verified package (checks running servers first).
    bool applyVerifiedPackage(
        const ManagerReleaseInfo &release,
        const ReleaseAssetInfo &asset,
        const QString &packagePath,
        InstallMode mode,
        ServerManager *servers,
        QString *error = nullptr,
        bool quitAppOnHandoff = true);

signals:
    void downloadProgress(qint64 received, qint64 total);
    void stageCompleted(bool ok, const QString &filePath, const QString &message);

private:
    QNetworkAccessManager *network_ = nullptr;
    QNetworkReply *activeReply_ = nullptr;
    bool downloading_ = false;
    bool cancelled_ = false;
};

} // namespace updates
