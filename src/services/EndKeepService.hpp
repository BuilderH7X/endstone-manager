#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QTemporaryDir;
class ServerProcess;

namespace endkeep {

inline constexpr const char *kRecommendedVersion = "0.7.0";
inline constexpr const char *kRecommendedTag = "v0.7.0";
inline constexpr const char *kAttributionLine = "Created and maintained by ReallocAll";
inline constexpr const char *kLicenseNotice = "MIT License — Copyright (c) ReallocAll";
inline constexpr const char *kRepositoryUrl = "https://github.com/ReallocAll/endkeep";
inline constexpr const char *kReleaseUrl = "https://github.com/ReallocAll/endkeep/releases/tag/v0.7.0";
inline constexpr const char *kDownloadBaseUrl = "https://github.com/ReallocAll/endkeep/releases/download/v0.7.0/";
inline constexpr const char *kSha256SumsUrl = "https://github.com/ReallocAll/endkeep/releases/download/v0.7.0/SHA256SUMS";

inline constexpr const char *kWindowsWheelName = "endstone_endkeep-0.7.0-py3-none-win_amd64.whl";
inline constexpr const char *kWindowsWheelSha256 = "603e150e41cdbbe829b9c4b98e1ab94dbbf7cd778c183f1e64146dfe2b39b82a";

inline constexpr const char *kLinuxWheelName = "endstone_endkeep-0.7.0-py3-none-manylinux_2_28_x86_64.manylinux_2_34_x86_64.whl";
inline constexpr const char *kLinuxWheelSha256 = "5b498f244bfacc5346c11b842322daad9d0c9e7d7682f7336abb381775b9d3f4";

enum class CompatibilityStatus {
    NoServer,
    Compatible,
    ServerRunning,
    InstalledRestartRequired,
    ActiveVerified,
    Incompatible
};

struct EnvironmentProbe {
    bool hasServer = false;
    bool serverRunning = false;
    bool isLeviLamina = false;
    QString osName;             // "windows", "linux", etc.
    QString cpuArch;            // "x86_64", "arm64", etc.
    QString glibcVersion;       // e.g. "2.39" (Linux only)
    QString endstoneVersion;    // e.g. "0.11.18"
    QString pythonExecutable;   // server's dedicated interpreter path (never assumed system Python)
    QString pythonVersion;      // e.g. "3.12.8"
    QString installedVersion;   // empty if not installed
    bool activeInCompanion = false;
};

struct EndKeepCompatibility {
    CompatibilityStatus status = CompatibilityStatus::NoServer;
    bool canInstall = false;
    QString statusLabel;
    QString reason;
    QString assetName;
    QString expectedSha256;
    QString downloadUrl;
    QString pythonExecutable;
};

using CommandRunner = std::function<int(const QString &program, const QStringList &args, QString *output)>;

QString resolveServerPython(const ServerProcess *server);
EnvironmentProbe probeServerEnvironment(ServerProcess *server);
EndKeepCompatibility evaluateCompatibility(const EnvironmentProbe &probe);

bool isOfficialEndKeepUrl(const QUrl &url);
QHash<QString, QString> parseSha256Sums(const QByteArray &data);
bool verifyWheelIntegrity(const QString &wheelPath,
                          const QString &expectedAssetName,
                          const QHash<QString, QString> &sha256Sums,
                          const QString &pinnedSha256,
                          QString *error = nullptr);
bool validateRepositorySeparation(const QString &managerBackupDir,
                                  const QString &endKeepRepoDir,
                                  QString *error = nullptr);
bool installStagedWheel(const QString &pythonExecutable,
                        const QString &wheelPath,
                        bool wasPreviouslyInstalled,
                        const CommandRunner &runner = {},
                        QString *error = nullptr);
QString manualInstallInstructions(const EndKeepCompatibility &compat);

/**
 * @brief Explicit, opt-in async installer for official EndKeep v0.7.0 release wheels.
 *
 * Downloads SHA256SUMS and the platform-matched wheel from official GitHub releases
 * over HTTPS into a temporary staging directory, verifies integrity against both
 * authoritative SHA256SUMS and pinned SHA-256, installs through the server's own
 * Python interpreter, and rolls back on failure for newly installed instances.
 */
class EndKeepInstaller final : public QObject {
    Q_OBJECT
public:
    explicit EndKeepInstaller(QObject *parent = nullptr);
    ~EndKeepInstaller() override;

    bool busy() const { return busy_; }
    void start(const EndKeepCompatibility &compat);
    void cancel();

signals:
    void progressChanged(const QString &message);
    void finished(bool ok, const QString &message);

private:
    void downloadWheel();
    void runInstall();
    void finish(bool ok, const QString &message);

    QNetworkAccessManager *network_ = nullptr;
    QNetworkReply *reply_ = nullptr;
    std::unique_ptr<QTemporaryDir> staging_;
    EndKeepCompatibility compat_;
    QHash<QString, QString> sums_;
    QString wheelPath_;
    bool busy_ = false;
    bool cancelled_ = false;
};

} // namespace endkeep
