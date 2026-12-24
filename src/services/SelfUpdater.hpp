#pragma once

#include "services/UpdateEngine.hpp"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <memory>

class ServerManager;
class QNetworkAccessManager;
class QNetworkReply;
class QTemporaryDir;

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
    QString installerPath;
    QString workspaceDir;
};

InstallMode detectInstallMode(const QString &appDir = {});
QString installModeLabel(InstallMode mode);
const ReleaseAssetInfo *managerUpdateAsset(const ManagerReleaseInfo &release, InstallMode mode);
bool updateDiskSpaceAvailable(qint64 available, qint64 packageBytes);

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
    enum class DownloadPhase { Preparing, Downloading, Verifying };

    explicit SelfUpdateController(QObject *parent = nullptr, QNetworkAccessManager *network = nullptr);

    void downloadAndStage(
        const ManagerReleaseInfo &release,
        const ReleaseAssetInfo &asset,
        InstallMode mode);
    void cancelDownload();
    void clearStagedPackage();
    bool busy() const { return downloading_; }
    bool wasCancelled() const { return cancelled_; }
    bool isPreparedFor(const QString &version, InstallMode mode) const;
    QString preparedPath() const { return prepared_.path; }
    QString preparedDetail() const { return prepared_.detail; }
#ifdef ENDSTONE_SMOKE_TEST
    void useTestNetwork(QNetworkAccessManager &network) { network_ = &network; }
#endif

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
    void downloadPhaseChanged(DownloadPhase phase);
    void downloadProgress(qint64 received, qint64 total);
    void stageCompleted(bool ok, const QString &filePath, const QString &message);

private:
    struct PreparedPackage {
        QString path, payload, version, detail, error;
        InstallMode mode = InstallMode::LinuxSystemManaged;
    };

    PreparedPackage prepared_;
    std::shared_ptr<QTemporaryDir> workspace_;
    QNetworkAccessManager *network_ = nullptr;
    QNetworkReply *activeReply_ = nullptr;
    bool downloading_ = false;
    bool cancelled_ = false;
};

} // namespace updates
