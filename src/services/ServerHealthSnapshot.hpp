#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

class QWidget;
class MonitoringService;
class ServerProcess;
struct Theme;

namespace alerts {
class NotificationService;
}

namespace content::compat {
struct CompatibilityReport;
}

namespace health {

enum class HealthLevel {
    Offline,
    Healthy,
    Attention,
    Degraded,
    Critical
};

enum class BackupReadinessState {
    Unavailable,
    Missing,
    Fresh,
    Aging,
    Stale,
    VerificationFailed
};

struct BackupReadinessSummary {
    BackupReadinessState state = BackupReadinessState::Unavailable;
    int backupCount = 0;
    int verifiedCount = 0;
    int failedCount = 0;
    QDateTime latestCreatedUtc;
    std::optional<double> latestAgeHours;
    QString latestVerification;
    QString error;

    QString label() const;
    QString detail() const;
    QJsonObject toJson() const;
};

struct RemediationHint {
    QString severity; // "critical", "warning", "info"
    QString area;     // "runtime", "performance", "alerts", "compatibility", "backups"
    QString message;
    QString action;

    QJsonObject toJson() const;
};

struct ServerHealthSnapshot {
    QDateTime generatedAtUtc;
    QString serverId;
    QString serverName;
    QString loaderSummary;
    QString serverState;
    bool running = false;
    qint64 uptimeSeconds = 0;

    HealthLevel level = HealthLevel::Offline;
    int score = 0; // 0..100

    std::optional<double> cpuPercent;
    std::optional<quint64> memoryBytes;
    std::optional<double> tps;
    std::optional<double> mspt;
    std::optional<int> onlinePlayers;
    std::optional<int> maxPlayers;
    int lagIncidentCount = 0;
    bool telemetryFresh = false;

    int activeCriticalAlerts = 0;
    int activeWarningAlerts = 0;
    int activeInfoAlerts = 0;

    bool hasCompatibilityReport = false;
    int compatErrorItems = 0;
    int compatWarningItems = 0;

    BackupReadinessSummary backups;
    QList<RemediationHint> hints;

    QString levelLabel() const;
    QJsonObject toJson() const;
    QString toMarkdown() const;
};

QString healthLevelLabel(HealthLevel level);
QString backupReadinessLabel(BackupReadinessState state);

/**
 * @brief Computes backup readiness from a BackupRepository directory with mtime caching.
 * Safe for repeated Dashboard refreshes; does not run checksum verification.
 */
BackupReadinessSummary summarizeBackupReadiness(const QString &repositoryDirectory,
                                                const QString &serverId,
                                                const QDateTime &nowUtc = QDateTime::currentDateTimeUtc(),
                                                bool bypassCache = false);

void clearBackupReadinessCache();

ServerHealthSnapshot buildServerHealthSnapshot(ServerProcess *server,
                                               const MonitoringService &monitor,
                                               const alerts::NotificationService *notifications = nullptr,
                                               const content::compat::CompatibilityReport *compatReport = nullptr,
                                               const QString &backupRepositoryDir = {},
                                               const QDateTime &nowUtc = QDateTime::currentDateTimeUtc());

void showServerHealthReportDialog(QWidget *parent,
                                  const ServerHealthSnapshot &snapshot,
                                  const Theme &theme,
                                  bool animated,
                                  std::function<void()> openBackups = {});

} // namespace health
