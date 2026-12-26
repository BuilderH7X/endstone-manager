#pragma once

#include "services/HttpTransport.hpp"
#include "server/ServerDefinition.hpp"
#include "services/LipManager.hpp"
#include "services/UpdateRegistry.hpp"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;

namespace updates {

enum class UpdateChannel {
    Stable,
    Preview
};

enum class ReleaseKind {
    Major,
    Minor,
    Patch,
    Prerelease
};

struct ReleaseAssetInfo {
    QString name;
    QUrl downloadUrl;
    qint64 sizeBytes = 0;
    QByteArray sha256;
};

struct ManagerReleaseInfo {
    QString version;
    QString tagName;
    QString title;
    QDateTime publishedAt;
    ReleaseKind kind = ReleaseKind::Minor;
    bool prerelease = false;
    bool draft = false;
    QUrl releaseUrl;
    QUrl sha256SumsUrl;
    QString rawNotes;
    QString sanitizedNotes;
    QStringList highlights;
    ReleaseAssetInfo windowsSetup;
    ReleaseAssetInfo windowsPortable;
    ReleaseAssetInfo linuxTarball;
    ReleaseAssetInfo windowsBridge;
    ReleaseAssetInfo linuxBridge;
};

struct UpstreamRuntimeRelease {
    QString version;
    QString tagName;
    QString supportedBedrockVersion;
    QDateTime publishedAt;
    bool prerelease = false;
    QUrl releaseUrl;
    ReleaseAssetInfo asset;
    QString source; // "github", "pypi", "microsoft"
    QString releaseNotes;
};

struct UpstreamBdsLinks {
    QString stableVersion;
    QUrl stableWindowsUrl;
    QUrl stableLinuxUrl;
    QString previewVersion;
    QUrl previewWindowsUrl;
    QUrl previewLinuxUrl;
    QDateTime checkedAt;
    QString error;
};

struct SourceFetchState {
    bool checked = false;
    bool ok = false;
    bool fromCache = false;
    QDateTime checkedAt;
    QString error;
};

struct UpstreamSnapshot {
    QList<ManagerReleaseInfo> managerReleases;
    QList<UpstreamRuntimeRelease> endstoneReleases;
    QList<UpstreamRuntimeRelease> leviLaminaReleases;
    QList<UpstreamRuntimeRelease> optimizerReleases;
    UpstreamBdsLinks bdsLinks;
    QHash<QString, QByteArray> managerSha256Sums;
    SourceFetchState managerState;
    SourceFetchState endstoneState;
    SourceFetchState bdsState;
    SourceFetchState leviLaminaState;
    SourceFetchState optimizerState;
    QHash<QString, UpstreamRuntimeRelease> pluginReleases;
    QDateTime lastCompletedCheck;
};

struct RuntimeCompatibilityReport {
    bool isLeviLamina = false;
    QString installedLoaderVersion;
    QString installedBedrockVersion;
    QString latestUpstreamLoader;
    QString latestUpstreamBedrock;
    QString latestCompatibleLoader;
    QString latestCompatibleBedrock;
    QString latestVerifiedLoader;
    QString latestVerifiedBedrock;
    UpdateStatus loaderStatus = UpdateStatus::VersionUnknown;
    UpdateStatus bedrockStatus = UpdateStatus::VersionUnknown;
    UpdateStatus companionStatus = UpdateStatus::VersionUnknown;
    UpdateStatus optimizerStatus = UpdateStatus::VersionUnknown;
    bool pairedUpdateRequired = false;
    bool upstreamBedrockBlocked = false;
    bool worldFormatUpgradeWarning = false;
    QString summary;
    QStringList findings;
    QStringList affectedPlugins;
};

struct UpdatePreferences {
    bool autoCheck = true;
    int intervalHours = 24;
    UpdateChannel channel = UpdateChannel::Stable;
    bool notifications = true;
    bool autoDownload = false;
    bool autoInstall = false; // Explicitly disabled by default
    bool showWhatsNew = true;
    QString lastSeenVersion;
    QString dismissedVersion;
    int cacheLimitMiB = 512;
    QDateTime lastCheckUtc;

    static UpdatePreferences load();
    void save() const;
};

struct UpdateHistoryEntry {
    QString id;
    QString component;
    QString serverId;
    QString serverName;
    QString previousVersion;
    QString newVersion;
    QDateTime timestampUtc;
    QString result;      // "Succeeded", "Failed", "RolledBack", "Staged"
    QString backupId;
    QString rollbackStatus;
    QString detail;
};

class UpdateHistoryStore final {
public:
    explicit UpdateHistoryStore(QString filePath = {});
    QString filePath() const { return filePath_; }
    QList<UpdateHistoryEntry> entries() const;
    void append(UpdateHistoryEntry entry);
    void clear();

private:
    QString filePath_;
};

// Version utilities (Bedrock, SemVer, LeviLamina, PEP 440)
int compareVersions(const QString &a, const QString &b);
QString normalizeVersionString(const QString &raw);
QString normalizeBedrockDisplay(const QString &raw);
bool bedrockVersionsMatch(const QString &a, const QString &b);

// Pure upstream parsers
QList<ManagerReleaseInfo> parseManagerReleasesJson(const QByteArray &json, QString &error);
QList<UpstreamRuntimeRelease> parseEndstoneReleasesJson(const QByteArray &json, QString &error);
QList<UpstreamRuntimeRelease> parseEndstonePypiJson(const QByteArray &json, QString &error);
UpstreamBdsLinks parseBdsLinksJson(const QByteArray &json, QString &error);
QList<UpstreamRuntimeRelease> parseLeviLaminaReleasesJson(const QByteArray &json, QString &error);
QList<UpstreamRuntimeRelease> parseOptimizerReleasesJson(const QByteArray &json, QString &error);
QHash<QString, QByteArray> parseSha256Sums(const QByteArray &bytes);

// Release selection & compatibility helpers
const ManagerReleaseInfo *selectTargetManagerRelease(
    const QList<ManagerReleaseInfo> &releases,
    const QString &installedVersion,
    UpdateChannel channel,
    bool allowDowngrade = false);

QList<ManagerReleaseInfo> releasesBetween(
    const QString &installedVersion,
    const QString &targetVersion,
    const QList<ManagerReleaseInfo> &releases,
    bool includePrereleases = false);

RuntimeCompatibilityReport resolveRuntimeCompatibility(
    const ServerDefinition &server,
    const UpstreamSnapshot &snapshot,
    UpdateChannel channel = UpdateChannel::Stable);

QList<UpdateEntry> buildServerUpdateEntries(
    const ServerDefinition &server,
    const UpstreamSnapshot &snapshot,
    UpdateChannel channel = UpdateChannel::Stable,
    const QList<LipInstalledPackage> &lipPackages = {});

class UpdateEngine final : public QObject {
    Q_OBJECT
public:
    explicit UpdateEngine(QString cacheDirectory = {}, QObject *parent = nullptr);

    void setHttpTransport(net::AsyncHttpTransport transport);
    const UpstreamSnapshot &snapshot() const { return snapshot_; }
    bool busy() const { return pendingRequests_ > 0; }
    int totalSources() const { return 8; }
    int completedSources() const { return completedSources_; }

    bool loadCache();
    void clearCache();
    void checkAll(bool forceRefresh = true, UpdateChannel channel = UpdateChannel::Stable);
    void cancel();

    QList<UpdateEntry> entriesForServer(const ServerDefinition &server, UpdateChannel channel,
                                        const QList<LipInstalledPackage> &lipPackages = {}) const;
    RuntimeCompatibilityReport compatibilityForServer(const ServerDefinition &server, UpdateChannel channel) const;

signals:
    void checkStarted();
    void checkProgress(int completed, int total, const QString &sourceName);
    void checkFinished(bool anySuccess);

private:
    void defaultHttpGet(const net::HttpRequest &req, QObject *owner, net::HttpCallback done);
    void saveCache() const;
    void fetchManagerChecksumsIfNeeded(quint64 gen, const ManagerReleaseInfo *latest,
                                       const net::AsyncHttpTransport &transport);
    void completeSource(quint64 gen, const QString &sourceName);

    QString cacheDir_;
    QNetworkAccessManager *network_ = nullptr;
    net::AsyncHttpTransport customTransport_;
    UpstreamSnapshot snapshot_;
    quint64 generation_ = 0;
    int pendingRequests_ = 0;
    int completedSources_ = 0;
};

} // namespace updates
