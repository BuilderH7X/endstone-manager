#pragma once

#include "server/ServerDefinition.hpp"

#include <QDateTime>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>

namespace content::compat {

enum class ContentKind {
    BehaviorPack,
    ResourcePack,
    WorldPack,
    EndstonePlugin,
    LeviLaminaMod,
    ArchivePackage,
    Unknown
};

enum class CompatibilityStatus {
    Compatible,
    CompatibleWithWarnings,
    PotentiallyIncompatible,
    Incompatible,
    Unknown,
    NotScanned
};

enum class IssueSeverity {
    Info,
    Notice,
    Warning,
    Error,
    Critical
};

enum class VerificationConfidence {
    StaticVerified,
    StaticHeuristic,
    Incomplete,
    RuntimeUnverified
};

enum class SafeRemediationKind {
    None,
    OpenFolder,
    OpenConfig,
    Rescan,
    ExportReport
};

struct ScanLimits {
    int maxArchiveEntries = 10000;
    qint64 maxArchiveEntryBytes = 64LL * 1024 * 1024;
    qint64 maxArchiveTotalBytes = 256LL * 1024 * 1024;
    qint64 maxJsonBytes = 2LL * 1024 * 1024;
    int maxDirectoryDepth = 16;
    int maxScannedItems = 4000;
    int maxArchiveNesting = 2;
};

struct CompatibilityIssue {
    QString id;
    QString code;
    QString itemId;
    QString itemName;
    ContentKind itemKind = ContentKind::Unknown;
    IssueSeverity severity = IssueSeverity::Info;
    QString title;
    QString explanation;
    QString filePath;
    QString fieldPath;
    QString expectedValue;
    QString actualValue;
    QString impact;
    QString recommendedAction;
    SafeRemediationKind remediationKind = SafeRemediationKind::None;
    QString remediationTarget;

    QJsonObject toJson() const;
};

struct CompatibilityItemReport {
    QString id;
    QString name;
    QString version;
    ContentKind kind = ContentKind::Unknown;
    QString path;
    QString world;
    QString uuid;
    CompatibilityStatus status = CompatibilityStatus::NotScanned;
    VerificationConfidence confidence = VerificationConfidence::Incomplete;
    QString summary;
    QStringList dependencies;
    QStringList conflictsWith;
    QStringList activeInWorlds;
    QList<CompatibilityIssue> issues;

    int criticalCount() const;
    int errorCount() const;
    int warningCount() const;
    QJsonObject toJson() const;
};

struct ScanCoverageSummary {
    int scannedFiles = 0;
    int scannedPacks = 0;
    int scannedPlugins = 0;
    int scannedArchives = 0;
    int skippedItems = 0;
    QStringList skippedReasons;
    QString staticChecksSummary;
    QString runtimeDisclaimer;

    QJsonObject toJson() const;
};

struct CompatibilityReport {
    QString serverId;
    QString serverName;
    QString serverDirectory;
    QString loaderKind;
    QString bedrockVersion;
    QString endstoneVersion;
    quint64 scanGeneration = 0;
    QDateTime scannedAtUtc;
    qint64 durationMs = 0;
    bool cancelled = false;
    QList<CompatibilityItemReport> items;
    QList<CompatibilityIssue> issues;
    ScanCoverageSummary coverage;

    int totalItems() const { return items.size(); }
    int totalIssues() const { return issues.size(); }
    int compatibleCount() const;
    int warningItemCount() const;
    int potentiallyIncompatibleCount() const;
    int incompatibleCount() const;
    int unknownCount() const;
    int criticalIssueCount() const;
    int errorIssueCount() const;
    int warningIssueCount() const;

    QJsonObject toJson() const;
    QString toMarkdown() const;
};

QString contentKindLabel(ContentKind kind);
QString contentKindKey(ContentKind kind);
QString statusLabel(CompatibilityStatus status);
QString statusKey(CompatibilityStatus status);
QString severityLabel(IssueSeverity severity);
QString severityKey(IssueSeverity severity);
QString confidenceLabel(VerificationConfidence confidence);

CompatibilityReport scanServerBlocking(const ServerDefinition &server,
                                       const QJsonArray &companionPlugins = {},
                                       const ScanLimits &limits = {},
                                       const std::atomic_bool *cancel = nullptr,
                                       quint64 generation = 0);

CompatibilityItemReport scanArchiveFile(const QString &archivePath,
                                        const ServerDefinition &server,
                                        const ScanLimits &limits = {},
                                        const std::atomic_bool *cancel = nullptr);

void clearCacheForTesting();
std::pair<quint64, quint64> cacheStatsForTesting();

/**
 * @brief Asynchronous, cancellable compatibility scanner with stale-result rejection.
 *
 * Scans run off the GUI thread via QtConcurrent and never execute scanned content.
 * Concurrent requests for the same server are deduplicated unless force=true.
 */
class CompatibilityService final : public QObject {
    Q_OBJECT
public:
    explicit CompatibilityService(QObject *parent = nullptr);
    ~CompatibilityService() override;

    bool isScanning() const { return scanning_; }
    QString scanningServerId() const { return activeServerId_; }
    const CompatibilityReport *lastReport(const QString &serverId) const;
    bool hasReport(const QString &serverId) const;

    void requestScan(const ServerDefinition &server,
                     const QJsonArray &companionPlugins = {},
                     bool force = false,
                     const ScanLimits &limits = {});
    void cancelScan();
    void clearServer(const QString &serverId);

signals:
    void scanStarted(const QString &serverId);
    void scanFinished(const content::compat::CompatibilityReport &report);
    void scanCancelled(const QString &serverId);

private:
    QFutureWatcher<CompatibilityReport> watcher_;
    std::shared_ptr<std::atomic_bool> cancelToken_;
    QHash<QString, CompatibilityReport> reports_;
    QString activeServerId_;
    quint64 activeGeneration_ = 0;
    quint64 nextGeneration_ = 0;
    bool scanning_ = false;
};

} // namespace content::compat

Q_DECLARE_METATYPE(content::compat::CompatibilityReport)
