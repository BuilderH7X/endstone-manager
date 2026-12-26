#pragma once

#include "services/DesktopNotifier.hpp"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVector>

#include <array>
#include <optional>

class Maintenance;
class MonitoringService;
class ServerManager;
class ServerProcess;

namespace content::compat {
struct CompatibilityReport;
}

namespace alerts {

enum class AlertCategory {
    ServerLifecycle,
    Monitoring,
    Performance,
    Resources,
    Players,
    Backups,
    Content,
    Count
};

enum class AlertState {
    Active,
    Resolved
};

enum class AlertSoundCue {
    Info,
    Success,
    Recovery,
    Warning,
    Critical
};

enum class ConditionType {
    None,
    TpsLow,
    TpsCritical,
    MsptHigh,
    MsptCritical,
    CpuHigh,
    ProcessMemoryHigh,
    HostFreeMemoryLow,
    DiskFreeLow,
    LagIncidentBurst,
    PlayerCountHigh,
    CompanionLost,
    BedrockQueryLost,
    MonitoringStale
};

QString categoryKey(AlertCategory c);
QString categoryLabel(AlertCategory c);
QString severityKey(AlertSeverity s);
QString severityLabel(AlertSeverity s);
QString targetKey(AlertTarget t);
AlertCategory categoryFromKey(const QString &key);
AlertSeverity severityFromKey(const QString &key);
AlertTarget targetFromKey(const QString &key);

struct AlertRecord {
    QString id;
    QString dedupKey;
    AlertCategory category = AlertCategory::ServerLifecycle;
    AlertSeverity severity = AlertSeverity::Info;
    QString source;
    QString title;
    QString description;
    QDateTime firstSeenUtc;
    QDateTime lastSeenUtc;
    QDateTime resolvedAtUtc;
    AlertState state = AlertState::Active;
    int occurrenceCount = 1;
    bool acknowledged = false;
    bool read = false;
    QString serverId;
    QString serverName;
    QString relatedEventId;
    AlertTarget target = AlertTarget::None;
    QString targetSection;
    QString recoveryMessage;
    QString lastDeliveryBackend;
    QString lastDeliveryError;
    bool desktopDelivered = false;

    QJsonObject toJson() const;
    static std::optional<AlertRecord> fromJson(const QJsonObject &obj);
};

struct AlertRule {
    QString id;
    QString name;
    AlertCategory category = AlertCategory::Performance;
    bool enabled = true;
    ConditionType conditionType = ConditionType::None;
    double triggerThreshold = 0.0;
    double recoveryThreshold = 0.0;
    int sustainedSeconds = 15;
    AlertSeverity severity = AlertSeverity::Warning;
    int cooldownSeconds = 120;
    int repeatIntervalSeconds = 600;
    bool notifyOnRecovery = true;
    QString serverScope; // empty = global
    QString unit;
    QString description;
};

struct NotificationPreferences {
    bool enabled = true;
    bool inAppEnabled = true;
    bool desktopEnabled = true;
    bool soundEnabled = true;
    bool quietMode = false;
    int maxHistory = 200;
    int retentionDays = 14;
    int defaultCooldownSeconds = 120;
    int defaultRepeatIntervalSeconds = 600;

    std::array<bool, static_cast<size_t>(AlertCategory::Count)> categoryEnabled{
        true,  // ServerLifecycle
        true,  // Monitoring
        true,  // Performance
        true,  // Resources
        false, // Players (opt-in to avoid join/leave noise)
        true,  // Backups
        true   // Content
    };
    std::array<bool, static_cast<size_t>(AlertCategory::Count)> categoryRecovery{
        true, true, true, true, false, true, true
    };
    // Index by AlertSeverity (Info, Success, Warning, Critical)
    std::array<bool, 4> severityInApp{true, true, true, true};
    std::array<bool, 4> severityDesktop{false, false, true, true};

    // Validated threshold defaults
    double tpsWarning = 18.0;
    double tpsCritical = 15.0;
    double tpsRecovery = 19.0;
    double msptWarning = 40.0;
    double msptCritical = 50.0;
    double msptRecovery = 32.0;
    double cpuWarningPercent = 85.0;
    double cpuRecoveryPercent = 70.0;
    int processMemoryMiB = 4096;
    int processMemoryRecoveryMiB = 3584;
    int hostFreeMemoryMiB = 512;
    double diskFreeGiB = 5.0;
    double diskRecoveryGiB = 7.0;
    int playerCountThreshold = 20;
    int sustainedSeconds = 15;
    int lagIncidentBurstCount = 3;

    NotificationPreferences validated() const;
    static NotificationPreferences defaults();
    static NotificationPreferences load();
    void save() const;
};

struct AlertFilter {
    enum class Scope { All, Unread, Active, Critical, Warnings, Info, Resolved };
    Scope scope = Scope::All;
    std::optional<AlertCategory> category;
    QString serverId;
    QString search;
};

struct AlertEventInput {
    QString dedupKey;
    AlertCategory category = AlertCategory::ServerLifecycle;
    AlertSeverity severity = AlertSeverity::Info;
    QString source;
    QString title;
    QString description;
    QString serverId;
    QString serverName;
    QString relatedEventId;
    AlertTarget target = AlertTarget::None;
    QString targetSection;
    QString recoveryMessage;
    bool persistentCondition = false;
    bool forceDesktop = false;
    int cooldownOverrideSeconds = -1;
};

/**
 * @brief Centralized host alert & notification engine.
 *
 * Ingests real signals from ServerManager/ServerProcess, MonitoringService,
 * CompanionConnection, BedrockQuery, and Maintenance, evaluates configurable
 * sustained rules with hysteresis/cooldowns, maintains bounded persistent
 * history, and coordinates in-app + non-blocking native OS delivery.
 */
class NotificationService final : public QObject {
    Q_OBJECT
public:
    NotificationService(ServerManager &servers,
                        MonitoringService &monitoring,
                        Maintenance &maintenance,
                        const QString &historyFilePath = {},
                        IDesktopNotifier *desktopNotifier = nullptr,
                        QObject *parent = nullptr);
    ~NotificationService() override;

    const NotificationPreferences &preferences() const { return prefs_; }
    void setPreferences(const NotificationPreferences &prefs, bool persist = true);
    void reloadPreferences();
    void resetPreferences(bool persist = true);

    const QVector<AlertRule> &rules() const { return rules_; }
    void rebuildRules();
    void setRuleEnabled(const QString &ruleId, bool enabled);

    const QList<AlertRecord> &history() const { return history_; }
    QList<AlertRecord> filteredHistory(const AlertFilter &filter) const;
    int unreadCount() const;
    int activeCount() const;
    int activeCriticalCount() const;
    std::optional<AlertRecord> findById(const QString &id) const;

    // Event ingestion & condition lifecycle (public for services & deterministic tests)
    QString ingestEvent(const AlertEventInput &input, qint64 nowMs = -1);
    void evaluateCondition(const QString &dedupKey,
                           const AlertRule &rule,
                           bool crossed,
                           bool recovered,
                           const AlertEventInput &raisedInput,
                           const QString &recoveryTitle,
                           const QString &recoveryDescription,
                           qint64 nowMs = -1);
    bool resolveByDedupKey(const QString &dedupKey,
                           const QString &recoveryTitle = {},
                           const QString &recoveryDescription = {},
                           bool emitRecovery = true,
                           qint64 nowMs = -1);
    void syncCompatibilityReport(const content::compat::CompatibilityReport &report, qint64 nowMs = -1);

    // State mutations
    bool markRead(const QString &id, bool read = true);
    void markAllRead();
    bool acknowledge(const QString &id);
    bool removeResolved(const QString &id);
    std::optional<AlertRecord> dismissById(const QString &id);
    std::optional<AlertRecord> removeMostRecent(const AlertFilter &filter = {});
    bool restoreRecord(const AlertRecord &record);
    int clearResolved();
    void sendTestNotification();
    void flushHistory();

    IDesktopNotifier *desktopNotifier() const { return notifier_; }
    QString historyFilePath() const { return historyPath_; }
    void requestNavigation(AlertTarget target, const QString &section = {});

signals:
    void changed();
    void unreadCountChanged(int count);
    void alertRaised(const alerts::AlertRecord &record);
    void toastRequested(const alerts::AlertRecord &record);
    void soundCueRequested(alerts::AlertSoundCue cue);
    void soundRequested(const char *effect);
    void navigationRequested(alerts::AlertTarget target, const QString &section);

private:
    struct ConditionLatch {
        qint64 crossedSinceMs = -1;
        qint64 lastDeliveredMs = -1;
        bool active = false;
        QString alertId;
    };
    struct ServerTrackState {
        int lastProcessState = -1;
        bool hadFailure = false;
        int lastCompanionState = -1;
        bool companionWasConnected = false;
        bool queryWasAvailable = false;
        bool queryHadReading = false;
        qint64 lastPlayerJoinMs = -1;
        QString lastPlayerKey;
    };

    void wireSources();
    void attachServer(ServerProcess *server);
    void onServerStateChanged(ServerProcess *server);
    void onCompanionStateChanged(ServerProcess *server);
    void onBedrockQueryChanged(ServerProcess *server);
    void onPlayerEvent(ServerProcess *server, const QJsonObject &event);
    void onMonitoringSampled();
    void onGameplaySampled(const QString &serverId);
    void onStorageChanged();
    void onMaintenanceFeedback(const QString &serverId, const QString &action, bool started, bool succeeded);

    bool shouldDeliverInApp(AlertCategory cat, AlertSeverity sev) const;
    bool shouldDeliverDesktop(AlertCategory cat, AlertSeverity sev) const;
    void dispatchDelivery(AlertRecord &record, bool allowDesktop, bool isRecovery, qint64 nowMs);
    void pruneHistory();
    void schedulePersist();
    void loadHistory();
    void updateUnreadSignal();
    QString nextId() const;
    qint64 currentMs(qint64 overrideMs) const;
    static QString defaultHistoryPath();

    ServerManager &servers_;
    MonitoringService &monitoring_;
    Maintenance &maintenance_;
    QString historyPath_;
    IDesktopNotifier *notifier_ = nullptr;
    bool ownsNotifier_ = false;
    NotificationPreferences prefs_;
    QVector<AlertRule> rules_;
    QList<AlertRecord> history_;
    QHash<QString, ConditionLatch> latches_;
    QHash<QString, qint64> lastEventDeliveryMs_;
    QHash<QString, ServerTrackState> serverTrack_;
    QSet<QString> attachedServers_;
    QTimer persistTimer_;
    int lastUnread_ = 0;
    bool dirty_ = false;
    bool shuttingDown_ = false;
};

} // namespace alerts
