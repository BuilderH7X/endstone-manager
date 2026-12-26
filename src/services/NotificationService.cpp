#include "services/NotificationService.hpp"

#include "content/CompatibilityEngine.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerManager.hpp"
#include "server/ServerProcess.hpp"
#include "services/Diagnostics.hpp"
#include "services/Maintenance.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace alerts {

namespace {
constexpr int kHistoryVersion = 1;
constexpr int kPersistDebounceMs = 2000;

QDateTime utcNow() { return QDateTime::currentDateTimeUtc(); }
} // namespace

QString categoryKey(AlertCategory c)
{
    switch (c) {
    case AlertCategory::ServerLifecycle: return QStringLiteral("lifecycle");
    case AlertCategory::Monitoring:      return QStringLiteral("monitoring");
    case AlertCategory::Performance:     return QStringLiteral("performance");
    case AlertCategory::Resources:       return QStringLiteral("resources");
    case AlertCategory::Players:         return QStringLiteral("players");
    case AlertCategory::Backups:         return QStringLiteral("backups");
    case AlertCategory::Content:         return QStringLiteral("content");
    case AlertCategory::Count:           break;
    }
    return QStringLiteral("lifecycle");
}

QString categoryLabel(AlertCategory c)
{
    switch (c) {
    case AlertCategory::ServerLifecycle: return QStringLiteral("Server");
    case AlertCategory::Monitoring:      return QStringLiteral("Monitoring");
    case AlertCategory::Performance:     return QStringLiteral("Performance");
    case AlertCategory::Resources:       return QStringLiteral("Resources");
    case AlertCategory::Players:         return QStringLiteral("Players");
    case AlertCategory::Backups:         return QStringLiteral("Backups");
    case AlertCategory::Content:         return QStringLiteral("Content");
    case AlertCategory::Count:           break;
    }
    return QStringLiteral("Server");
}

QString severityKey(AlertSeverity s)
{
    switch (s) {
    case AlertSeverity::Info:     return QStringLiteral("info");
    case AlertSeverity::Success:  return QStringLiteral("success");
    case AlertSeverity::Warning:  return QStringLiteral("warning");
    case AlertSeverity::Critical: return QStringLiteral("critical");
    }
    return QStringLiteral("info");
}

QString severityLabel(AlertSeverity s)
{
    switch (s) {
    case AlertSeverity::Info:     return QStringLiteral("Info");
    case AlertSeverity::Success:  return QStringLiteral("Success");
    case AlertSeverity::Warning:  return QStringLiteral("Warning");
    case AlertSeverity::Critical: return QStringLiteral("Critical");
    }
    return QStringLiteral("Info");
}

QString targetKey(AlertTarget t)
{
    switch (t) {
    case AlertTarget::None:          return QStringLiteral("none");
    case AlertTarget::Dashboard:     return QStringLiteral("dashboard");
    case AlertTarget::Console:       return QStringLiteral("console");
    case AlertTarget::Performance:   return QStringLiteral("performance");
    case AlertTarget::Players:       return QStringLiteral("players");
    case AlertTarget::Backups:       return QStringLiteral("backups");
    case AlertTarget::Configuration: return QStringLiteral("configuration");
    case AlertTarget::Content:       return QStringLiteral("content");
    case AlertTarget::Diagnostics:   return QStringLiteral("diagnostics");
    case AlertTarget::Settings:      return QStringLiteral("settings");
    }
    return QStringLiteral("none");
}

AlertCategory categoryFromKey(const QString &key)
{
    const QString k = key.trimmed().toLower();
    for (int i = 0; i < static_cast<int>(AlertCategory::Count); ++i) {
        const auto cat = static_cast<AlertCategory>(i);
        if (categoryKey(cat) == k)
            return cat;
    }
    return AlertCategory::ServerLifecycle;
}

AlertSeverity severityFromKey(const QString &key)
{
    const QString k = key.trimmed().toLower();
    if (k == QLatin1String("success")) return AlertSeverity::Success;
    if (k == QLatin1String("warning")) return AlertSeverity::Warning;
    if (k == QLatin1String("critical")) return AlertSeverity::Critical;
    return AlertSeverity::Info;
}

AlertTarget targetFromKey(const QString &key)
{
    const QString k = key.trimmed().toLower();
    if (k == QLatin1String("dashboard")) return AlertTarget::Dashboard;
    if (k == QLatin1String("console")) return AlertTarget::Console;
    if (k == QLatin1String("performance")) return AlertTarget::Performance;
    if (k == QLatin1String("players")) return AlertTarget::Players;
    if (k == QLatin1String("backups")) return AlertTarget::Backups;
    if (k == QLatin1String("configuration")) return AlertTarget::Configuration;
    if (k == QLatin1String("content")) return AlertTarget::Content;
    if (k == QLatin1String("diagnostics")) return AlertTarget::Diagnostics;
    if (k == QLatin1String("settings")) return AlertTarget::Settings;
    return AlertTarget::None;
}

QJsonObject AlertRecord::toJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("dedupKey"), dedupKey);
    obj.insert(QStringLiteral("category"), categoryKey(category));
    obj.insert(QStringLiteral("severity"), severityKey(severity));
    obj.insert(QStringLiteral("source"), source);
    obj.insert(QStringLiteral("title"), title);
    obj.insert(QStringLiteral("description"), description);
    obj.insert(QStringLiteral("firstSeenUtc"), firstSeenUtc.toUTC().toString(Qt::ISODateWithMs));
    obj.insert(QStringLiteral("lastSeenUtc"), lastSeenUtc.toUTC().toString(Qt::ISODateWithMs));
    if (resolvedAtUtc.isValid())
        obj.insert(QStringLiteral("resolvedAtUtc"), resolvedAtUtc.toUTC().toString(Qt::ISODateWithMs));
    obj.insert(QStringLiteral("state"), state == AlertState::Active ? QStringLiteral("active") : QStringLiteral("resolved"));
    obj.insert(QStringLiteral("occurrenceCount"), occurrenceCount);
    obj.insert(QStringLiteral("acknowledged"), acknowledged);
    obj.insert(QStringLiteral("read"), read);
    obj.insert(QStringLiteral("serverId"), serverId);
    obj.insert(QStringLiteral("serverName"), serverName);
    obj.insert(QStringLiteral("relatedEventId"), relatedEventId);
    obj.insert(QStringLiteral("target"), targetKey(target));
    obj.insert(QStringLiteral("targetSection"), targetSection);
    obj.insert(QStringLiteral("recoveryMessage"), recoveryMessage);
    obj.insert(QStringLiteral("desktopDelivered"), desktopDelivered);
    if (!lastDeliveryBackend.isEmpty())
        obj.insert(QStringLiteral("lastDeliveryBackend"), lastDeliveryBackend);
    if (!lastDeliveryError.isEmpty())
        obj.insert(QStringLiteral("lastDeliveryError"), lastDeliveryError);
    return obj;
}

std::optional<AlertRecord> AlertRecord::fromJson(const QJsonObject &obj)
{
    const QString id = obj.value(QStringLiteral("id")).toString();
    const QString title = obj.value(QStringLiteral("title")).toString();
    if (id.isEmpty() || title.isEmpty())
        return std::nullopt;
    AlertRecord rec;
    rec.id = id;
    rec.dedupKey = obj.value(QStringLiteral("dedupKey")).toString();
    rec.category = categoryFromKey(obj.value(QStringLiteral("category")).toString());
    rec.severity = severityFromKey(obj.value(QStringLiteral("severity")).toString());
    rec.source = obj.value(QStringLiteral("source")).toString();
    rec.title = title;
    rec.description = obj.value(QStringLiteral("description")).toString();
    rec.firstSeenUtc = QDateTime::fromString(obj.value(QStringLiteral("firstSeenUtc")).toString(), Qt::ISODateWithMs);
    rec.lastSeenUtc = QDateTime::fromString(obj.value(QStringLiteral("lastSeenUtc")).toString(), Qt::ISODateWithMs);
    if (!rec.firstSeenUtc.isValid()) rec.firstSeenUtc = utcNow();
    if (!rec.lastSeenUtc.isValid()) rec.lastSeenUtc = rec.firstSeenUtc;
    const QString resolvedStr = obj.value(QStringLiteral("resolvedAtUtc")).toString();
    if (!resolvedStr.isEmpty())
        rec.resolvedAtUtc = QDateTime::fromString(resolvedStr, Qt::ISODateWithMs);
    rec.state = obj.value(QStringLiteral("state")).toString() == QLatin1String("resolved")
        ? AlertState::Resolved : AlertState::Active;
    rec.occurrenceCount = std::max(1, obj.value(QStringLiteral("occurrenceCount")).toInt(1));
    rec.acknowledged = obj.value(QStringLiteral("acknowledged")).toBool(false);
    rec.read = obj.value(QStringLiteral("read")).toBool(false);
    rec.serverId = obj.value(QStringLiteral("serverId")).toString();
    rec.serverName = obj.value(QStringLiteral("serverName")).toString();
    rec.relatedEventId = obj.value(QStringLiteral("relatedEventId")).toString();
    rec.target = targetFromKey(obj.value(QStringLiteral("target")).toString());
    rec.targetSection = obj.value(QStringLiteral("targetSection")).toString();
    rec.recoveryMessage = obj.value(QStringLiteral("recoveryMessage")).toString();
    rec.desktopDelivered = obj.value(QStringLiteral("desktopDelivered")).toBool(false);
    rec.lastDeliveryBackend = obj.value(QStringLiteral("lastDeliveryBackend")).toString();
    rec.lastDeliveryError = obj.value(QStringLiteral("lastDeliveryError")).toString();
    return rec;
}

NotificationPreferences NotificationPreferences::validated() const
{
    NotificationPreferences p = *this;
    p.maxHistory = std::clamp(p.maxHistory, 20, 2000);
    p.retentionDays = std::clamp(p.retentionDays, 1, 90);
    p.defaultCooldownSeconds = std::clamp(p.defaultCooldownSeconds, 5, 3600);
    p.defaultRepeatIntervalSeconds = std::clamp(p.defaultRepeatIntervalSeconds, 30, 86400);

    p.tpsWarning = std::clamp(p.tpsWarning, 5.0, 20.0);
    p.tpsCritical = std::clamp(p.tpsCritical, 1.0, p.tpsWarning);
    p.tpsRecovery = std::clamp(p.tpsRecovery, std::min(20.0, p.tpsWarning + 0.2), 20.0);

    p.msptWarning = std::clamp(p.msptWarning, 20.0, 1000.0);
    p.msptCritical = std::clamp(p.msptCritical, p.msptWarning, 5000.0);
    p.msptRecovery = std::clamp(p.msptRecovery, 5.0, std::max(5.0, p.msptWarning - 1.0));

    p.cpuWarningPercent = std::clamp(p.cpuWarningPercent, 20.0, 100.0);
    p.cpuRecoveryPercent = std::clamp(p.cpuRecoveryPercent, 10.0, std::max(10.0, p.cpuWarningPercent - 5.0));

    p.processMemoryMiB = std::clamp(p.processMemoryMiB, 256, 262144);
    p.processMemoryRecoveryMiB = std::clamp(p.processMemoryRecoveryMiB, 128, std::max(128, p.processMemoryMiB - 64));

    p.hostFreeMemoryMiB = std::clamp(p.hostFreeMemoryMiB, 64, 65536);
    p.diskFreeGiB = std::clamp(p.diskFreeGiB, 0.5, 1024.0);
    p.diskRecoveryGiB = std::clamp(p.diskRecoveryGiB, p.diskFreeGiB + 0.5, 2048.0);

    p.playerCountThreshold = std::clamp(p.playerCountThreshold, 1, 10000);
    p.sustainedSeconds = std::clamp(p.sustainedSeconds, 1, 600);
    p.lagIncidentBurstCount = std::clamp(p.lagIncidentBurstCount, 1, 100);
    return p;
}

NotificationPreferences NotificationPreferences::defaults()
{
    return NotificationPreferences{}.validated();
}

NotificationPreferences NotificationPreferences::load()
{
    NotificationPreferences p = defaults();
    QSettings s;
    s.beginGroup(QStringLiteral("notifications"));
    p.enabled = s.value(QStringLiteral("enabled"), p.enabled).toBool();
    p.inAppEnabled = s.value(QStringLiteral("inAppEnabled"), p.inAppEnabled).toBool();
    p.desktopEnabled = s.value(QStringLiteral("desktopEnabled"), p.desktopEnabled).toBool();
    p.soundEnabled = s.value(QStringLiteral("soundEnabled"), p.soundEnabled).toBool();
    p.quietMode = s.value(QStringLiteral("quietMode"), p.quietMode).toBool();
    p.maxHistory = s.value(QStringLiteral("maxHistory"), p.maxHistory).toInt();
    p.retentionDays = s.value(QStringLiteral("retentionDays"), p.retentionDays).toInt();
    p.defaultCooldownSeconds = s.value(QStringLiteral("defaultCooldownSeconds"), p.defaultCooldownSeconds).toInt();
    p.defaultRepeatIntervalSeconds = s.value(QStringLiteral("defaultRepeatIntervalSeconds"), p.defaultRepeatIntervalSeconds).toInt();

    for (size_t i = 0; i < static_cast<size_t>(AlertCategory::Count); ++i) {
        const QString k = categoryKey(static_cast<AlertCategory>(i));
        p.categoryEnabled[i] = s.value(QStringLiteral("category/%1/enabled").arg(k), p.categoryEnabled[i]).toBool();
        p.categoryRecovery[i] = s.value(QStringLiteral("category/%1/recovery").arg(k), p.categoryRecovery[i]).toBool();
    }
    for (size_t i = 0; i < 4; ++i) {
        const QString k = severityKey(static_cast<AlertSeverity>(i));
        p.severityInApp[i] = s.value(QStringLiteral("severity/%1/inApp").arg(k), p.severityInApp[i]).toBool();
        p.severityDesktop[i] = s.value(QStringLiteral("severity/%1/desktop").arg(k), p.severityDesktop[i]).toBool();
    }

    p.tpsWarning = s.value(QStringLiteral("thresholds/tpsWarning"), p.tpsWarning).toDouble();
    p.tpsCritical = s.value(QStringLiteral("thresholds/tpsCritical"), p.tpsCritical).toDouble();
    p.tpsRecovery = s.value(QStringLiteral("thresholds/tpsRecovery"), p.tpsRecovery).toDouble();
    p.msptWarning = s.value(QStringLiteral("thresholds/msptWarning"), p.msptWarning).toDouble();
    p.msptCritical = s.value(QStringLiteral("thresholds/msptCritical"), p.msptCritical).toDouble();
    p.msptRecovery = s.value(QStringLiteral("thresholds/msptRecovery"), p.msptRecovery).toDouble();
    p.cpuWarningPercent = s.value(QStringLiteral("thresholds/cpuWarningPercent"), p.cpuWarningPercent).toDouble();
    p.cpuRecoveryPercent = s.value(QStringLiteral("thresholds/cpuRecoveryPercent"), p.cpuRecoveryPercent).toDouble();
    p.processMemoryMiB = s.value(QStringLiteral("thresholds/processMemoryMiB"), p.processMemoryMiB).toInt();
    p.processMemoryRecoveryMiB = s.value(QStringLiteral("thresholds/processMemoryRecoveryMiB"), p.processMemoryRecoveryMiB).toInt();
    p.hostFreeMemoryMiB = s.value(QStringLiteral("thresholds/hostFreeMemoryMiB"), p.hostFreeMemoryMiB).toInt();
    p.diskFreeGiB = s.value(QStringLiteral("thresholds/diskFreeGiB"), p.diskFreeGiB).toDouble();
    p.diskRecoveryGiB = s.value(QStringLiteral("thresholds/diskRecoveryGiB"), p.diskRecoveryGiB).toDouble();
    p.playerCountThreshold = s.value(QStringLiteral("thresholds/playerCountThreshold"), p.playerCountThreshold).toInt();
    p.sustainedSeconds = s.value(QStringLiteral("thresholds/sustainedSeconds"), p.sustainedSeconds).toInt();
    p.lagIncidentBurstCount = s.value(QStringLiteral("thresholds/lagIncidentBurstCount"), p.lagIncidentBurstCount).toInt();
    s.endGroup();
    return p.validated();
}

void NotificationPreferences::save() const
{
    const NotificationPreferences p = validated();
    QSettings s;
    s.beginGroup(QStringLiteral("notifications"));
    s.setValue(QStringLiteral("enabled"), p.enabled);
    s.setValue(QStringLiteral("inAppEnabled"), p.inAppEnabled);
    s.setValue(QStringLiteral("desktopEnabled"), p.desktopEnabled);
    s.setValue(QStringLiteral("soundEnabled"), p.soundEnabled);
    s.setValue(QStringLiteral("quietMode"), p.quietMode);
    s.setValue(QStringLiteral("maxHistory"), p.maxHistory);
    s.setValue(QStringLiteral("retentionDays"), p.retentionDays);
    s.setValue(QStringLiteral("defaultCooldownSeconds"), p.defaultCooldownSeconds);
    s.setValue(QStringLiteral("defaultRepeatIntervalSeconds"), p.defaultRepeatIntervalSeconds);

    for (size_t i = 0; i < static_cast<size_t>(AlertCategory::Count); ++i) {
        const QString k = categoryKey(static_cast<AlertCategory>(i));
        s.setValue(QStringLiteral("category/%1/enabled").arg(k), p.categoryEnabled[i]);
        s.setValue(QStringLiteral("category/%1/recovery").arg(k), p.categoryRecovery[i]);
    }
    for (size_t i = 0; i < 4; ++i) {
        const QString k = severityKey(static_cast<AlertSeverity>(i));
        s.setValue(QStringLiteral("severity/%1/inApp").arg(k), p.severityInApp[i]);
        s.setValue(QStringLiteral("severity/%1/desktop").arg(k), p.severityDesktop[i]);
    }

    s.setValue(QStringLiteral("thresholds/tpsWarning"), p.tpsWarning);
    s.setValue(QStringLiteral("thresholds/tpsCritical"), p.tpsCritical);
    s.setValue(QStringLiteral("thresholds/tpsRecovery"), p.tpsRecovery);
    s.setValue(QStringLiteral("thresholds/msptWarning"), p.msptWarning);
    s.setValue(QStringLiteral("thresholds/msptCritical"), p.msptCritical);
    s.setValue(QStringLiteral("thresholds/msptRecovery"), p.msptRecovery);
    s.setValue(QStringLiteral("thresholds/cpuWarningPercent"), p.cpuWarningPercent);
    s.setValue(QStringLiteral("thresholds/cpuRecoveryPercent"), p.cpuRecoveryPercent);
    s.setValue(QStringLiteral("thresholds/processMemoryMiB"), p.processMemoryMiB);
    s.setValue(QStringLiteral("thresholds/processMemoryRecoveryMiB"), p.processMemoryRecoveryMiB);
    s.setValue(QStringLiteral("thresholds/hostFreeMemoryMiB"), p.hostFreeMemoryMiB);
    s.setValue(QStringLiteral("thresholds/diskFreeGiB"), p.diskFreeGiB);
    s.setValue(QStringLiteral("thresholds/diskRecoveryGiB"), p.diskRecoveryGiB);
    s.setValue(QStringLiteral("thresholds/playerCountThreshold"), p.playerCountThreshold);
    s.setValue(QStringLiteral("thresholds/sustainedSeconds"), p.sustainedSeconds);
    s.setValue(QStringLiteral("thresholds/lagIncidentBurstCount"), p.lagIncidentBurstCount);
    s.endGroup();
    s.sync();
}

NotificationService::NotificationService(ServerManager &servers,
                                         MonitoringService &monitoring,
                                         Maintenance &maintenance,
                                         const QString &historyFilePath,
                                         IDesktopNotifier *desktopNotifier,
                                         QObject *parent)
    : QObject(parent),
      servers_(servers),
      monitoring_(monitoring),
      maintenance_(maintenance),
      historyPath_(historyFilePath.isEmpty() ? defaultHistoryPath() : historyFilePath),
      prefs_(NotificationPreferences::load())
{
    if (desktopNotifier) {
        notifier_ = desktopNotifier;
    } else {
        notifier_ = new NativeDesktopNotifier(this);
        ownsNotifier_ = true;
    }
    connect(notifier_, &IDesktopNotifier::activated, this,
            [this](const QString &alertId, AlertTarget target, const QString &section) {
                if (!alertId.isEmpty())
                    markRead(alertId, true);
                if (target != AlertTarget::None)
                    emit navigationRequested(target, section);
            });

    persistTimer_.setSingleShot(true);
    persistTimer_.setInterval(kPersistDebounceMs);
    connect(&persistTimer_, &QTimer::timeout, this, &NotificationService::flushHistory);

    loadHistory();
    rebuildRules();
    wireSources();
    updateUnreadSignal();
}

NotificationService::~NotificationService()
{
    shuttingDown_ = true;
    persistTimer_.stop();
    if (dirty_)
        flushHistory();
    if (ownsNotifier_ && notifier_) {
        delete notifier_;
        notifier_ = nullptr;
    }
}

QString NotificationService::defaultHistoryPath()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(base).filePath(QStringLiteral("notifications-history.json"));
}

void NotificationService::rebuildRules()
{
    const int cd = prefs_.defaultCooldownSeconds;
    const int rep = prefs_.defaultRepeatIntervalSeconds;
    const int sus = prefs_.sustainedSeconds;
    const bool perfOn = prefs_.categoryEnabled[static_cast<size_t>(AlertCategory::Performance)];
    const bool perfRec = prefs_.categoryRecovery[static_cast<size_t>(AlertCategory::Performance)];
    const bool resOn = prefs_.categoryEnabled[static_cast<size_t>(AlertCategory::Resources)];
    const bool resRec = prefs_.categoryRecovery[static_cast<size_t>(AlertCategory::Resources)];
    const bool monOn = prefs_.categoryEnabled[static_cast<size_t>(AlertCategory::Monitoring)];
    const bool monRec = prefs_.categoryRecovery[static_cast<size_t>(AlertCategory::Monitoring)];
    const bool plOn = prefs_.categoryEnabled[static_cast<size_t>(AlertCategory::Players)];
    const bool plRec = prefs_.categoryRecovery[static_cast<size_t>(AlertCategory::Players)];

    rules_ = {
        {QStringLiteral("tps_warning"), QStringLiteral("Low TPS"), AlertCategory::Performance, perfOn,
         ConditionType::TpsLow, prefs_.tpsWarning, prefs_.tpsRecovery, sus, AlertSeverity::Warning, cd, rep, perfRec, {},
         QStringLiteral("TPS"), QStringLiteral("Triggers when server TPS stays below threshold for the sustained window.")},
        {QStringLiteral("tps_critical"), QStringLiteral("Critical TPS"), AlertCategory::Performance, perfOn,
         ConditionType::TpsCritical, prefs_.tpsCritical, prefs_.tpsRecovery, std::max(5, sus / 2), AlertSeverity::Critical, cd, rep, perfRec, {},
         QStringLiteral("TPS"), QStringLiteral("Immediate alert when TPS collapses below the critical threshold.")},
        {QStringLiteral("mspt_warning"), QStringLiteral("High MSPT"), AlertCategory::Performance, perfOn,
         ConditionType::MsptHigh, prefs_.msptWarning, prefs_.msptRecovery, sus, AlertSeverity::Warning, cd, rep, perfRec, {},
         QStringLiteral("ms"), QStringLiteral("Triggers when milliseconds per tick stays above threshold.")},
        {QStringLiteral("mspt_critical"), QStringLiteral("Critical MSPT"), AlertCategory::Performance, perfOn,
         ConditionType::MsptCritical, prefs_.msptCritical, prefs_.msptRecovery, std::max(5, sus / 2), AlertSeverity::Critical, cd, rep, perfRec, {},
         QStringLiteral("ms"), QStringLiteral("Critical tick time overload.")},
        {QStringLiteral("cpu_high"), QStringLiteral("High Server CPU"), AlertCategory::Resources, resOn,
         ConditionType::CpuHigh, prefs_.cpuWarningPercent, prefs_.cpuRecoveryPercent, sus, AlertSeverity::Warning, cd, rep, resRec, {},
         QStringLiteral("%"), QStringLiteral("Triggers when server process CPU stays elevated.")},
        {QStringLiteral("mem_high"), QStringLiteral("High Server RAM"), AlertCategory::Resources, resOn,
         ConditionType::ProcessMemoryHigh, static_cast<double>(prefs_.processMemoryMiB), static_cast<double>(prefs_.processMemoryRecoveryMiB), sus, AlertSeverity::Warning, cd, rep, resRec, {},
         QStringLiteral("MiB"), QStringLiteral("Triggers when server process memory exceeds the configured limit.")},
        {QStringLiteral("host_ram_low"), QStringLiteral("Low System Free RAM"), AlertCategory::Resources, resOn,
         ConditionType::HostFreeMemoryLow, static_cast<double>(prefs_.hostFreeMemoryMiB), static_cast<double>(prefs_.hostFreeMemoryMiB + 256), sus, AlertSeverity::Warning, cd, rep, resRec, {},
         QStringLiteral("MiB"), QStringLiteral("Triggers when host available memory drops below safe headroom.")},
        {QStringLiteral("disk_low"), QStringLiteral("Low Disk Space"), AlertCategory::Resources, resOn,
         ConditionType::DiskFreeLow, prefs_.diskFreeGiB, prefs_.diskRecoveryGiB, 5, AlertSeverity::Warning, std::max(cd, 300), rep, resRec, {},
         QStringLiteral("GiB"), QStringLiteral("Triggers when free space on the server volume runs low.")},
        {QStringLiteral("companion_lost"), QStringLiteral("Companion Disconnected"), AlertCategory::Monitoring, monOn,
         ConditionType::CompanionLost, 1.0, 0.0, 10, AlertSeverity::Warning, cd, rep, monRec, {},
         QString{}, QStringLiteral("Alerts when the monitoring companion loses connection while the server is running.")},
        {QStringLiteral("query_lost"), QStringLiteral("Bedrock Query Unavailable"), AlertCategory::Monitoring, monOn,
         ConditionType::BedrockQueryLost, 1.0, 0.0, 15, AlertSeverity::Warning, cd, rep, monRec, {},
         QString{}, QStringLiteral("Alerts when Bedrock UDP/NetherNet query stops responding while online.")},
        {QStringLiteral("player_threshold"), QStringLiteral("Player Count Threshold"), AlertCategory::Players, plOn,
         ConditionType::PlayerCountHigh, static_cast<double>(prefs_.playerCountThreshold), static_cast<double>(std::max(0, prefs_.playerCountThreshold - 2)), 5, AlertSeverity::Info, cd, rep, plRec, {},
         QStringLiteral("players"), QStringLiteral("Optional notice when online players reach the configured threshold.")},
    };
}

void NotificationService::setPreferences(const NotificationPreferences &prefs, bool persist)
{
    prefs_ = prefs.validated();
    if (persist)
        prefs_.save();
    rebuildRules();
    pruneHistory();
    emit changed();
}

void NotificationService::reloadPreferences()
{
    prefs_ = NotificationPreferences::load();
    rebuildRules();
    pruneHistory();
    emit changed();
}

void NotificationService::resetPreferences(bool persist)
{
    setPreferences(NotificationPreferences::defaults(), persist);
}

void NotificationService::setRuleEnabled(const QString &ruleId, bool enabled)
{
    for (auto &rule : rules_) {
        if (rule.id == ruleId) {
            rule.enabled = enabled;
            emit changed();
            break;
        }
    }
}

void NotificationService::wireSources()
{
    connect(&servers_, &ServerManager::changed, this, [this] {
        for (auto *server : servers_.servers())
            attachServer(server);
    });
    for (auto *server : servers_.servers())
        attachServer(server);

    connect(&monitoring_, &MonitoringService::sampled, this, &NotificationService::onMonitoringSampled);
    connect(&monitoring_, &MonitoringService::gameplaySampled, this, &NotificationService::onGameplaySampled);
    connect(&monitoring_, &MonitoringService::storageChanged, this, &NotificationService::onStorageChanged);
    connect(&maintenance_, &Maintenance::operationFeedback, this, &NotificationService::onMaintenanceFeedback);
}

void NotificationService::attachServer(ServerProcess *server)
{
    if (!server)
        return;
    const QString id = server->definition().id;
    if (attachedServers_.contains(id))
        return;
    attachedServers_.insert(id);

    auto &track = serverTrack_[id];
    track.lastProcessState = static_cast<int>(server->state());
    track.lastCompanionState = static_cast<int>(server->companion().state());

    connect(server, &QObject::destroyed, this, [this, id] {
        attachedServers_.remove(id);
        serverTrack_.remove(id);
    });
    connect(server, &ServerProcess::stateChanged, this, [this, server] {
        onServerStateChanged(server);
    });
    connect(server, &ServerProcess::shutdownTimedOut, this, [this, server] {
        const QString sid = server->definition().id;
        const QString sname = server->definition().name;
        ingestEvent({
            QStringLiteral("lifecycle:shutdown-timeout:%1").arg(sid),
            AlertCategory::ServerLifecycle, AlertSeverity::Critical,
            QStringLiteral("ServerProcess"),
            tr("Shutdown timed out — %1").arg(sname),
            tr("The server did not stop gracefully within the timeout window. Inspect the console before force stopping."),
            sid, sname, {}, AlertTarget::Console, {},
            tr("Server %1 stopped cleanly.").arg(sname),
            true, true, -1
        });
    });
    connect(&server->companion(), &CompanionConnection::stateChanged, this, [this, server] {
        onCompanionStateChanged(server);
    });
    connect(&server->companion(), &CompanionConnection::playerEvent, this, [this, server](const QJsonObject &ev) {
        onPlayerEvent(server, ev);
    });
    connect(&server->bedrockQuery(), &BedrockQuery::changed, this, [this, server] {
        onBedrockQueryChanged(server);
    });
}

void NotificationService::onServerStateChanged(ServerProcess *server)
{
    if (!server || shuttingDown_)
        return;
    const QString sid = server->definition().id;
    const QString sname = server->definition().name;
    auto &track = serverTrack_[sid];
    const auto state = server->state();
    if (track.lastProcessState == static_cast<int>(state))
        return;
    const auto prev = static_cast<ServerProcess::State>(track.lastProcessState);
    track.lastProcessState = static_cast<int>(state);

    using S = ServerProcess::State;
    if (state == S::Crashed) {
        track.hadFailure = true;
        ingestEvent({
            QStringLiteral("lifecycle:crash:%1").arg(sid),
            AlertCategory::ServerLifecycle, AlertSeverity::Critical,
            QStringLiteral("ServerProcess"),
            tr("Server crashed — %1").arg(sname),
            server->detail().isEmpty()
                ? tr("Process exited unexpectedly (exit code %1). Review logs and diagnostics.").arg(server->exitCode())
                : server->detail(),
            sid, sname, {}, AlertTarget::Console, {},
            tr("Server %1 recovered and is online.").arg(sname),
            true, true, 0
        });
    } else if (state == S::Error) {
        track.hadFailure = true;
        ingestEvent({
            QStringLiteral("lifecycle:error:%1").arg(sid),
            AlertCategory::ServerLifecycle, AlertSeverity::Critical,
            QStringLiteral("ServerProcess"),
            tr("Server failed — %1").arg(sname),
            server->detail().isEmpty() ? tr("Server encountered a startup or runtime error.") : server->detail(),
            sid, sname, {}, AlertTarget::Diagnostics, {},
            tr("Server %1 recovered.").arg(sname),
            true, true, 0
        });
    } else if (state == S::Online) {
        resolveByDedupKey(QStringLiteral("lifecycle:shutdown-timeout:%1").arg(sid), {}, {}, false);
        if (track.hadFailure) {
            track.hadFailure = false;
            resolveByDedupKey(QStringLiteral("lifecycle:crash:%1").arg(sid),
                              tr("Server recovered — %1").arg(sname),
                              tr("Server is back online after the previous unexpected failure."), true);
            resolveByDedupKey(QStringLiteral("lifecycle:error:%1").arg(sid),
                              tr("Server recovered — %1").arg(sname),
                              tr("Server is back online."), true);
        } else {
            ingestEvent({
                QStringLiteral("lifecycle:online:%1").arg(sid),
                AlertCategory::ServerLifecycle, AlertSeverity::Info,
                QStringLiteral("ServerProcess"),
                tr("Server started — %1").arg(sname),
                tr("Server is online and accepting connections."),
                sid, sname, {}, AlertTarget::Dashboard, {}, {}, false, false, 30
            });
        }
    } else if (state == S::Offline && (prev == S::Online || prev == S::Stopping)) {
        resolveByDedupKey(QStringLiteral("lifecycle:shutdown-timeout:%1").arg(sid), {}, {}, false);
        resolveByDedupKey(QStringLiteral("monitoring:companion:%1").arg(sid), {}, {}, false);
        resolveByDedupKey(QStringLiteral("monitoring:query:%1").arg(sid), {}, {}, false);
        ingestEvent({
            QStringLiteral("lifecycle:offline:%1").arg(sid),
            AlertCategory::ServerLifecycle, AlertSeverity::Info,
            QStringLiteral("ServerProcess"),
            tr("Server stopped — %1").arg(sname),
            tr("Server stopped normally."),
            sid, sname, {}, AlertTarget::Dashboard, {}, {}, false, false, 30
        });
    }
}

void NotificationService::onCompanionStateChanged(ServerProcess *server)
{
    if (!server || shuttingDown_)
        return;
    const QString sid = server->definition().id;
    const QString sname = server->definition().name;
    auto &track = serverTrack_[sid];
    const auto st = server->companion().state();
    if (track.lastCompanionState == static_cast<int>(st))
        return;
    track.lastCompanionState = static_cast<int>(st);
    const QString key = QStringLiteral("monitoring:companion:%1").arg(sid);

    if (st == CompanionConnection::State::Connected) {
        if (!track.companionWasConnected) {
            track.companionWasConnected = true;
            resolveByDedupKey(key, tr("Companion reconnected — %1").arg(sname),
                              tr("Live gameplay telemetry is flowing again."), true);
        } else {
            resolveByDedupKey(key, tr("Companion reconnected — %1").arg(sname),
                              tr("Live gameplay telemetry is flowing again."), true);
        }
    } else if (st == CompanionConnection::State::Reconnecting && track.companionWasConnected
               && server->state() == ServerProcess::State::Online) {
        AlertRule rule;
        rule.category = AlertCategory::Monitoring;
        rule.enabled = prefs_.categoryEnabled[static_cast<size_t>(AlertCategory::Monitoring)];
        rule.sustainedSeconds = 0;
        rule.cooldownSeconds = prefs_.defaultCooldownSeconds;
        rule.repeatIntervalSeconds = prefs_.defaultRepeatIntervalSeconds;
        rule.notifyOnRecovery = prefs_.categoryRecovery[static_cast<size_t>(AlertCategory::Monitoring)];
        evaluateCondition(key, rule, true, false,
            {key, AlertCategory::Monitoring, AlertSeverity::Warning,
             QStringLiteral("CompanionConnection"),
             tr("Companion disconnected — %1").arg(sname),
             tr("Monitoring link was interrupted while the server remained running. This is NOT a server crash."),
             sid, sname, {}, AlertTarget::Performance, QStringLiteral("overview"),
             tr("Companion reconnected."), true, false, -1},
            {}, {});
    }
}

void NotificationService::onBedrockQueryChanged(ServerProcess *server)
{
    if (!server || shuttingDown_)
        return;
    const QString sid = server->definition().id;
    const QString sname = server->definition().name;
    auto &track = serverTrack_[sid];
    const bool hasReading = server->bedrockQuery().latest().has_value();
    const QString key = QStringLiteral("monitoring:query:%1").arg(sid);

    if (hasReading) {
        if (track.queryHadReading && !track.queryWasAvailable) {
            resolveByDedupKey(key, tr("Bedrock query recovered — %1").arg(sname),
                              tr("Server status query is responding again."), true);
        }
        track.queryHadReading = true;
        track.queryWasAvailable = true;
    } else if (track.queryHadReading && track.queryWasAvailable && server->state() == ServerProcess::State::Online) {
        track.queryWasAvailable = false;
        ingestEvent({
            key, AlertCategory::Monitoring, AlertSeverity::Warning,
            QStringLiteral("BedrockQuery"),
            tr("Bedrock query unavailable — %1").arg(sname),
            tr("Status query stopped responding while the server process is still running."),
            sid, sname, {}, AlertTarget::Performance, QStringLiteral("overview"),
            tr("Bedrock query recovered."), true, false, -1
        });
    }
}

void NotificationService::onPlayerEvent(ServerProcess *server, const QJsonObject &event)
{
    if (!server || shuttingDown_)
        return;
    if (!prefs_.categoryEnabled[static_cast<size_t>(AlertCategory::Players)])
        return;
    const QString kind = event.value(QStringLiteral("event")).toString();
    if (kind != QLatin1String("join") && kind != QLatin1String("quit"))
        return;
    const QString name = event.value(QStringLiteral("name")).toString().trimmed();
    if (name.isEmpty())
        return;
    const QString sid = server->definition().id;
    const QString sname = server->definition().name;
    const QString eventKey = QStringLiteral("player:%1:%2:%3").arg(sid, kind, name.toLower());
    const qint64 nowMs = currentMs(-1);
    auto &track = serverTrack_[sid];
    if (track.lastPlayerKey == eventKey && nowMs - track.lastPlayerJoinMs < 3000)
        return;
    track.lastPlayerKey = eventKey;
    track.lastPlayerJoinMs = nowMs;

    ingestEvent({
        eventKey, AlertCategory::Players, AlertSeverity::Info,
        QStringLiteral("CompanionConnection"),
        kind == QLatin1String("join") ? tr("%1 joined %2").arg(name, sname) : tr("%1 left %2").arg(name, sname),
        kind == QLatin1String("join") ? tr("Player connected to the server.") : tr("Player disconnected from the server."),
        sid, sname, {}, AlertTarget::Players, {}, {}, false, false, 10
    }, nowMs);
}

void NotificationService::onMonitoringSampled()
{
    if (shuttingDown_ || !prefs_.enabled)
        return;
    const qint64 nowMs = currentMs(-1);
    const auto &host = monitoring_.host();
    if (host.available && host.physical && *host.physical > 0) {
        const double freeMiB = static_cast<double>(*host.available) / (1024.0 * 1024.0);
        for (const auto &rule : rules_) {
            if (rule.conditionType != ConditionType::HostFreeMemoryLow)
                continue;
            const bool crossed = freeMiB <= rule.triggerThreshold;
            const bool recovered = freeMiB >= rule.recoveryThreshold;
            const QString key = QStringLiteral("resource:host-ram");
            evaluateCondition(key, rule, crossed, recovered,
                {key, AlertCategory::Resources, rule.severity,
                 QStringLiteral("MonitoringService"),
                 tr("Low system free memory"),
                 tr("Available host RAM dropped to %1 MiB (threshold %2 MiB).").arg(freeMiB, 0, 'f', 0).arg(rule.triggerThreshold, 0, 'f', 0),
                 {}, tr("Host"), {}, AlertTarget::Performance, QStringLiteral("overview"),
                 tr("Host memory recovered."), true, false, -1},
                tr("Host memory recovered"),
                tr("Available system memory returned to %1 MiB.").arg(freeMiB, 0, 'f', 0),
                nowMs);
        }
    }

    for (auto *server : servers_.servers()) {
        if (!server || server->state() != ServerProcess::State::Online)
            continue;
        const QString sid = server->definition().id;
        const QString sname = server->definition().name;
        const auto *sdata = monitoring_.data(sid);
        if (!sdata || !sdata->latest())
            continue;
        const auto &sample = *sdata->latest();

        for (const auto &rule : rules_) {
            if (rule.conditionType == ConditionType::CpuHigh && sample.cpu.has_value()) {
                const double cpu = *sample.cpu;
                const QString key = QStringLiteral("resource:cpu:%1").arg(sid);
                evaluateCondition(key, rule, cpu >= rule.triggerThreshold, cpu <= rule.recoveryThreshold,
                    {key, AlertCategory::Resources, rule.severity, QStringLiteral("MonitoringService"),
                     tr("High CPU — %1").arg(sname),
                     tr("Server process CPU reached %1% (threshold %2%).").arg(cpu, 0, 'f', 1).arg(rule.triggerThreshold, 0, 'f', 0),
                     sid, sname, {}, AlertTarget::Performance, QStringLiteral("overview"),
                     tr("CPU returned to normal."), true, false, -1},
                    tr("CPU recovered — %1").arg(sname),
                    tr("Server CPU dropped back to %1%.").arg(cpu, 0, 'f', 1), nowMs);
            } else if (rule.conditionType == ConditionType::ProcessMemoryHigh && sample.process.workingSet.has_value()) {
                const double memMiB = static_cast<double>(*sample.process.workingSet) / (1024.0 * 1024.0);
                const QString key = QStringLiteral("resource:mem:%1").arg(sid);
                evaluateCondition(key, rule, memMiB >= rule.triggerThreshold, memMiB <= rule.recoveryThreshold,
                    {key, AlertCategory::Resources, rule.severity, QStringLiteral("MonitoringService"),
                     tr("High memory — %1").arg(sname),
                     tr("Server process RAM reached %1 MiB (threshold %2 MiB).").arg(memMiB, 0, 'f', 0).arg(rule.triggerThreshold, 0, 'f', 0),
                     sid, sname, {}, AlertTarget::Performance, QStringLiteral("overview"),
                     tr("Memory returned to normal."), true, false, -1},
                    tr("Memory recovered — %1").arg(sname),
                    tr("Server RAM dropped back to %1 MiB.").arg(memMiB, 0, 'f', 0), nowMs);
            }
        }
    }
}

void NotificationService::onGameplaySampled(const QString &serverId)
{
    if (shuttingDown_ || !prefs_.enabled)
        return;
    auto *server = servers_.find(serverId);
    if (!server || server->state() != ServerProcess::State::Online)
        return;
    const auto *sdata = monitoring_.data(serverId);
    if (!sdata || sdata->gameplayHistory.empty() || !sdata->gameplayHistory.back().gameplay)
        return;
    const auto &gp = *sdata->gameplayHistory.back().gameplay;
    const QString sname = server->definition().name;
    const qint64 nowMs = currentMs(-1);

    for (const auto &rule : rules_) {
        if ((rule.conditionType == ConditionType::TpsLow || rule.conditionType == ConditionType::TpsCritical)
            && gp.tps.has_value()) {
            const double tps = *gp.tps;
            const QString key = QStringLiteral("perf:%1:%2").arg(rule.id, serverId);
            evaluateCondition(key, rule, tps <= rule.triggerThreshold, tps >= rule.recoveryThreshold,
                {key, AlertCategory::Performance, rule.severity, QStringLiteral("MonitoringService"),
                 rule.conditionType == ConditionType::TpsCritical ? tr("Critical TPS — %1").arg(sname) : tr("Low TPS — %1").arg(sname),
                 tr("TPS measured %1 (threshold %2).").arg(tps, 0, 'f', 1).arg(rule.triggerThreshold, 0, 'f', 1),
                 serverId, sname, {}, AlertTarget::Performance, QStringLiteral("overview"),
                 tr("TPS recovered."), true, rule.severity == AlertSeverity::Critical, -1},
                tr("TPS recovered — %1").arg(sname),
                tr("TPS returned to %1.").arg(tps, 0, 'f', 1), nowMs);
        } else if ((rule.conditionType == ConditionType::MsptHigh || rule.conditionType == ConditionType::MsptCritical)
                   && gp.mspt.has_value()) {
            const double mspt = *gp.mspt;
            const QString key = QStringLiteral("perf:%1:%2").arg(rule.id, serverId);
            evaluateCondition(key, rule, mspt >= rule.triggerThreshold, mspt <= rule.recoveryThreshold,
                {key, AlertCategory::Performance, rule.severity, QStringLiteral("MonitoringService"),
                 rule.conditionType == ConditionType::MsptCritical ? tr("Critical MSPT — %1").arg(sname) : tr("High MSPT — %1").arg(sname),
                 tr("MSPT measured %1 ms (threshold %2 ms).").arg(mspt, 0, 'f', 1).arg(rule.triggerThreshold, 0, 'f', 1),
                 serverId, sname, {}, AlertTarget::Performance, QStringLiteral("overview"),
                 tr("MSPT recovered."), true, rule.severity == AlertSeverity::Critical, -1},
                tr("MSPT recovered — %1").arg(sname),
                tr("MSPT dropped back to %1 ms.").arg(mspt, 0, 'f', 1), nowMs);
        } else if (rule.conditionType == ConditionType::PlayerCountHigh && gp.players.has_value()) {
            const double count = *gp.players;
            const QString key = QStringLiteral("players:threshold:%1").arg(serverId);
            evaluateCondition(key, rule, count >= rule.triggerThreshold, count <= rule.recoveryThreshold,
                {key, AlertCategory::Players, rule.severity, QStringLiteral("MonitoringService"),
                 tr("High player count — %1").arg(sname),
                 tr("%1 players online (threshold %2).").arg(count, 0, 'f', 0).arg(rule.triggerThreshold, 0, 'f', 0),
                 serverId, sname, {}, AlertTarget::Players, {},
                 tr("Player count returned below threshold."), true, false, -1},
                tr("Player count normalized — %1").arg(sname),
                tr("%1 players online.").arg(count, 0, 'f', 0), nowMs);
        }
    }
}

void NotificationService::onStorageChanged()
{
    if (shuttingDown_ || !prefs_.enabled)
        return;
    const qint64 nowMs = currentMs(-1);
    for (auto *server : servers_.servers()) {
        if (!server)
            continue;
        const QString sid = server->definition().id;
        const QString sname = server->definition().name;
        const auto *sdata = monitoring_.data(sid);
        if (!sdata || !sdata->disk.available.has_value())
            continue;
        const double freeGiB = static_cast<double>(*sdata->disk.available) / (1024.0 * 1024.0 * 1024.0);
        for (const auto &rule : rules_) {
            if (rule.conditionType != ConditionType::DiskFreeLow)
                continue;
            const QString key = QStringLiteral("resource:disk:%1").arg(sid);
            evaluateCondition(key, rule, freeGiB <= rule.triggerThreshold, freeGiB >= rule.recoveryThreshold,
                {key, AlertCategory::Resources, rule.severity, QStringLiteral("MonitoringService"),
                 tr("Low disk space — %1").arg(sname),
                 tr("Only %1 GiB free on the server volume (threshold %2 GiB).").arg(freeGiB, 0, 'f', 1).arg(rule.triggerThreshold, 0, 'f', 1),
                 sid, sname, {}, AlertTarget::Backups, {},
                 tr("Disk space recovered."), true, false, -1},
                tr("Disk space recovered — %1").arg(sname),
                tr("Volume free space returned to %1 GiB.").arg(freeGiB, 0, 'f', 1), nowMs);
        }
    }
}

void NotificationService::onMaintenanceFeedback(const QString &serverId, const QString &action, bool started, bool succeeded)
{
    if (shuttingDown_)
        return;
    auto *server = servers_.find(serverId);
    const QString sname = server ? server->definition().name : serverId;
    const QString label = action.trimmed().isEmpty() ? tr("Backup") : action;
    const QString key = QStringLiteral("backup:%1:%2").arg(serverId, action.toLower());
    if (started) {
        ingestEvent({
            key + QStringLiteral(":start"),
            AlertCategory::Backups, AlertSeverity::Info, QStringLiteral("Maintenance"),
            tr("%1 started — %2").arg(label, sname),
            tr("Scheduled or manual maintenance task is running."),
            serverId, sname, {}, AlertTarget::Backups, {}, {}, false, false, 15
        });
    } else if (succeeded) {
        resolveByDedupKey(key + QStringLiteral(":fail"), {}, {}, false);
        ingestEvent({
            key + QStringLiteral(":ok"),
            AlertCategory::Backups, AlertSeverity::Success, QStringLiteral("Maintenance"),
            tr("%1 completed — %2").arg(label, sname),
            tr("Operation finished successfully."),
            serverId, sname, {}, AlertTarget::Backups, {}, {}, false, false, 10
        });
    } else {
        ingestEvent({
            key + QStringLiteral(":fail"),
            AlertCategory::Backups, AlertSeverity::Critical, QStringLiteral("Maintenance"),
            tr("%1 failed — %2").arg(label, sname),
            tr("Operation failed. Review backups and diagnostics to protect world data."),
            serverId, sname, {}, AlertTarget::Backups, {},
            tr("%1 succeeded after a previous failure.").arg(label),
            true, true, 0
        });
    }
}

bool NotificationService::shouldDeliverInApp(AlertCategory cat, AlertSeverity sev) const
{
    if (!prefs_.enabled || !prefs_.inAppEnabled)
        return false;
    if (!prefs_.categoryEnabled[static_cast<size_t>(cat)])
        return false;
    return prefs_.severityInApp[static_cast<size_t>(sev)];
}

bool NotificationService::shouldDeliverDesktop(AlertCategory cat, AlertSeverity sev) const
{
    if (!prefs_.enabled || !prefs_.desktopEnabled || prefs_.quietMode)
        return false;
    if (!prefs_.categoryEnabled[static_cast<size_t>(cat)])
        return false;
    return prefs_.severityDesktop[static_cast<size_t>(sev)];
}

void NotificationService::dispatchDelivery(AlertRecord &record, bool allowDesktop, bool isRecovery, qint64 nowMs)
{
    Q_UNUSED(nowMs);
    if (!isRecovery && shouldDeliverInApp(record.category, record.severity)) {
        emit toastRequested(record);
    } else if (isRecovery && prefs_.enabled && prefs_.inAppEnabled
               && prefs_.categoryRecovery[static_cast<size_t>(record.category)]) {
        emit toastRequested(record);
    }

    if (allowDesktop && notifier_ && !prefs_.quietMode) {
        DesktopNotificationPayload payload;
        payload.alertId = record.id;
        payload.title = record.title;
        payload.body = record.serverName.isEmpty()
            ? record.description
            : QStringLiteral("[%1] %2").arg(record.serverName, record.description);
        payload.severity = record.severity;
        payload.target = record.target;
        payload.targetSection = record.targetSection;
        payload.timeoutMs = record.severity == AlertSeverity::Critical ? 10000 : 5000;
        const DeliveryResult res = notifier_->deliver(payload);
        record.desktopDelivered = res.delivered;
        record.lastDeliveryBackend = res.backend;
        record.lastDeliveryError = res.reason;
    }

    if (prefs_.enabled && prefs_.soundEnabled && !prefs_.quietMode) {
        if (isRecovery) {
            emit soundCueRequested(AlertSoundCue::Recovery);
            emit soundRequested("notifications/recovery");
        } else if (record.severity == AlertSeverity::Critical) {
            emit soundCueRequested(AlertSoundCue::Critical);
            emit soundRequested("notifications/critical");
        } else if (record.severity == AlertSeverity::Warning) {
            emit soundCueRequested(AlertSoundCue::Warning);
            emit soundRequested("notifications/warning");
        } else if (record.severity == AlertSeverity::Success) {
            emit soundCueRequested(AlertSoundCue::Success);
            emit soundRequested("notifications/success");
        } else {
            emit soundCueRequested(AlertSoundCue::Info);
            emit soundRequested("notifications/notice");
        }
    }
}

QString NotificationService::ingestEvent(const AlertEventInput &input, qint64 nowMsOverride)
{
    if (!prefs_.enabled || !prefs_.categoryEnabled[static_cast<size_t>(input.category)])
        return {};
    const qint64 nowMs = currentMs(nowMsOverride);
    const QString key = input.dedupKey.trimmed().isEmpty()
        ? QStringLiteral("%1:%2:%3").arg(categoryKey(input.category), input.serverId, input.title)
        : input.dedupKey.trimmed();
    const QDateTime nowUtc = utcNow();

    // Update existing active alert with matching dedupKey instead of spamming duplicates.
    for (auto &rec : history_) {
        if (rec.state == AlertState::Active && rec.dedupKey == key) {
            rec.lastSeenUtc = nowUtc;
            rec.occurrenceCount += 1;
            if (!input.description.isEmpty())
                rec.description = input.description;
            if (static_cast<int>(input.severity) > static_cast<int>(rec.severity))
                rec.severity = input.severity;
            const int cooldownSec = input.cooldownOverrideSeconds >= 0
                ? input.cooldownOverrideSeconds : prefs_.defaultCooldownSeconds;
            const qint64 lastDel = lastEventDeliveryMs_.value(key, -1);
            const bool allowRepeat = cooldownSec == 0 || lastDel < 0 || (nowMs - lastDel) >= (qint64(cooldownSec) * 1000);
            if (allowRepeat) {
                lastEventDeliveryMs_.insert(key, nowMs);
                dispatchDelivery(rec, input.forceDesktop || shouldDeliverDesktop(rec.category, rec.severity), false, nowMs);
            }
            schedulePersist();
            emit changed();
            return rec.id;
        }
    }

    // Also respect cooldown for non-persistent repeated events (e.g. rapid online/offline flaps).
    const int cooldownSec = input.cooldownOverrideSeconds >= 0
        ? input.cooldownOverrideSeconds : 0;
    if (cooldownSec > 0) {
        const qint64 lastDel = lastEventDeliveryMs_.value(key, -1);
        if (lastDel >= 0 && (nowMs - lastDel) < (qint64(cooldownSec) * 1000))
            return {};
    }

    AlertRecord rec;
    rec.id = nextId();
    rec.dedupKey = key;
    rec.category = input.category;
    rec.severity = input.severity;
    rec.source = input.source;
    rec.title = input.title;
    rec.description = input.description;
    rec.firstSeenUtc = nowUtc;
    rec.lastSeenUtc = nowUtc;
    rec.state = input.persistentCondition ? AlertState::Active : AlertState::Resolved;
    if (!input.persistentCondition)
        rec.resolvedAtUtc = nowUtc;
    rec.occurrenceCount = 1;
    rec.acknowledged = false;
    rec.read = false;
    rec.serverId = input.serverId;
    rec.serverName = input.serverName;
    rec.relatedEventId = input.relatedEventId;
    rec.target = input.target;
    rec.targetSection = input.targetSection;
    rec.recoveryMessage = input.recoveryMessage;

    lastEventDeliveryMs_.insert(key, nowMs);
    const bool desktopAllowed = input.forceDesktop || shouldDeliverDesktop(rec.category, rec.severity);
    dispatchDelivery(rec, desktopAllowed, false, nowMs);

    history_.prepend(rec);
    pruneHistory();
    schedulePersist();
    updateUnreadSignal();
    emit alertRaised(rec);
    emit changed();
    return rec.id;
}

void NotificationService::evaluateCondition(const QString &dedupKey,
                                            const AlertRule &rule,
                                            bool crossed,
                                            bool recovered,
                                            const AlertEventInput &raisedInput,
                                            const QString &recoveryTitle,
                                            const QString &recoveryDescription,
                                            qint64 nowMsOverride)
{
    if (!prefs_.enabled || !rule.enabled)
        return;
    const qint64 nowMs = currentMs(nowMsOverride);
    auto &latch = latches_[dedupKey];

    if (crossed) {
        if (latch.crossedSinceMs < 0)
            latch.crossedSinceMs = nowMs;
        const qint64 sustainedMs = qint64(std::max(0, rule.sustainedSeconds)) * 1000;
        if (nowMs - latch.crossedSinceMs < sustainedMs)
            return;

        if (!latch.active) {
            latch.active = true;
            latch.lastDeliveredMs = nowMs;
            AlertEventInput inp = raisedInput;
            inp.dedupKey = dedupKey;
            inp.persistentCondition = true;
            inp.cooldownOverrideSeconds = 0; // First raise always delivers.
            latch.alertId = ingestEvent(inp, nowMs);
        } else {
            // Update active occurrence count; repeat notify only after repeatIntervalSeconds.
            for (auto &rec : history_) {
                if (rec.state == AlertState::Active && rec.dedupKey == dedupKey) {
                    rec.lastSeenUtc = utcNow();
                    rec.occurrenceCount += 1;
                    if (!raisedInput.description.isEmpty())
                        rec.description = raisedInput.description;
                    break;
                }
            }
            const qint64 repeatMs = qint64(std::max(30, rule.repeatIntervalSeconds)) * 1000;
            if (nowMs - latch.lastDeliveredMs >= repeatMs) {
                latch.lastDeliveredMs = nowMs;
                for (auto &rec : history_) {
                    if (rec.state == AlertState::Active && rec.dedupKey == dedupKey) {
                        dispatchDelivery(rec, shouldDeliverDesktop(rec.category, rec.severity), false, nowMs);
                        break;
                    }
                }
            }
            schedulePersist();
            emit changed();
        }
    } else if (recovered) {
        latch.crossedSinceMs = -1;
        if (latch.active) {
            latch.active = false;
            latch.alertId.clear();
            resolveByDedupKey(dedupKey, recoveryTitle, recoveryDescription, rule.notifyOnRecovery, nowMs);
        }
    } else {
        // Inside hysteresis dead-band: keep existing state, reset pre-trigger timer if not active.
        if (!latch.active)
            latch.crossedSinceMs = -1;
    }
}

bool NotificationService::resolveByDedupKey(const QString &dedupKey,
                                            const QString &recoveryTitle,
                                            const QString &recoveryDescription,
                                            bool emitRecovery,
                                            qint64 nowMsOverride)
{
    const qint64 nowMs = currentMs(nowMsOverride);
    bool found = false;
    AlertCategory resolvedCat = AlertCategory::ServerLifecycle;
    QString serverId, serverName, recMsg;
    AlertTarget target = AlertTarget::Dashboard;
    QString targetSection;
    if (latches_.contains(dedupKey)) {
        latches_[dedupKey].active = false;
        latches_[dedupKey].crossedSinceMs = -1;
        latches_[dedupKey].alertId.clear();
    }
    for (auto &rec : history_) {
        if (rec.state == AlertState::Active && rec.dedupKey == dedupKey) {
            rec.state = AlertState::Resolved;
            rec.resolvedAtUtc = utcNow();
            rec.lastSeenUtc = rec.resolvedAtUtc;
            resolvedCat = rec.category;
            serverId = rec.serverId;
            serverName = rec.serverName;
            recMsg = rec.recoveryMessage;
            target = rec.target;
            targetSection = rec.targetSection;
            found = true;
        }
    }
    if (!found)
        return false;
    if (emitRecovery && prefs_.enabled && prefs_.categoryRecovery[static_cast<size_t>(resolvedCat)]) {
        AlertRecord recovery;
        recovery.id = nextId();
        recovery.dedupKey = dedupKey + QStringLiteral(":recovery");
        recovery.category = resolvedCat;
        recovery.severity = AlertSeverity::Success;
        recovery.source = QStringLiteral("NotificationService");
        recovery.title = recoveryTitle.isEmpty() ? tr("Condition recovered") : recoveryTitle;
        recovery.description = recoveryDescription.isEmpty()
            ? (recMsg.isEmpty() ? tr("The condition returned to a healthy range.") : recMsg)
            : recoveryDescription;
        recovery.firstSeenUtc = utcNow();
        recovery.lastSeenUtc = recovery.firstSeenUtc;
        recovery.resolvedAtUtc = recovery.firstSeenUtc;
        recovery.state = AlertState::Resolved;
        recovery.read = false;
        recovery.serverId = serverId;
        recovery.serverName = serverName;
        recovery.target = target;
        recovery.targetSection = targetSection;
        dispatchDelivery(recovery, shouldDeliverDesktop(recovery.category, recovery.severity), true, nowMs);
        history_.prepend(recovery);
        pruneHistory();
    }
    schedulePersist();
    updateUnreadSignal();
    emit changed();
    return true;
}

void NotificationService::syncCompatibilityReport(const content::compat::CompatibilityReport &report, qint64 nowMsOverride)
{
    if (report.cancelled || report.serverId.isEmpty())
        return;
    const QString prefix = QStringLiteral("compat:%1:").arg(report.serverId);
    QSet<QString> currentKeys;
    int raised = 0;
    constexpr int kMaxIndividualAlerts = 12;

    for (const auto &issue : report.issues) {
        if (issue.severity != content::compat::IssueSeverity::Critical
            && issue.severity != content::compat::IssueSeverity::Error
            && issue.severity != content::compat::IssueSeverity::Warning) {
            continue;
        }
        const QString dedupKey = prefix + issue.id;
        currentKeys.insert(dedupKey);
        if (raised >= kMaxIndividualAlerts)
            continue;

        AlertEventInput input;
        input.dedupKey = dedupKey;
        input.category = AlertCategory::Content;
        input.severity = (issue.severity == content::compat::IssueSeverity::Critical
                          || issue.severity == content::compat::IssueSeverity::Error)
            ? AlertSeverity::Critical
            : AlertSeverity::Warning;
        input.source = QStringLiteral("CompatibilityEngine");
        input.title = QStringLiteral("%1: %2").arg(issue.itemName, issue.title);
        input.description = issue.explanation.isEmpty() ? issue.recommendedAction : issue.explanation;
        input.serverId = report.serverId;
        input.serverName = report.serverName;
        input.target = AlertTarget::Content;
        input.targetSection = QStringLiteral("compatibility");
        input.recoveryMessage = QStringLiteral("Compatibility issue resolved on rescan: %1").arg(issue.title);
        input.persistentCondition = true;
        ingestEvent(input, nowMsOverride);
        ++raised;
    }

    QStringList toResolve;
    for (const auto &rec : history_) {
        if (rec.state == AlertState::Active
            && rec.category == AlertCategory::Content
            && rec.dedupKey.startsWith(prefix)
            && !currentKeys.contains(rec.dedupKey)) {
            toResolve.append(rec.dedupKey);
        }
    }
    for (const QString &key : toResolve) {
        resolveByDedupKey(key,
                          tr("Compatibility issue resolved"),
                          tr("A subsequent compatibility scan confirmed this issue is no longer present."),
                          true,
                          nowMsOverride);
    }
}

bool NotificationService::markRead(const QString &id, bool read)
{
    for (auto &rec : history_) {
        if (rec.id == id) {
            if (rec.read == read)
                return true;
            rec.read = read;
            schedulePersist();
            updateUnreadSignal();
            emit changed();
            return true;
        }
    }
    return false;
}

void NotificationService::markAllRead()
{
    bool any = false;
    for (auto &rec : history_) {
        if (!rec.read) {
            rec.read = true;
            any = true;
        }
    }
    if (any) {
        schedulePersist();
        updateUnreadSignal();
        emit changed();
    }
}

bool NotificationService::acknowledge(const QString &id)
{
    for (auto &rec : history_) {
        if (rec.id == id) {
            // Acknowledging marks attention WITHOUT falsely resolving an active problem.
            rec.acknowledged = true;
            rec.read = true;
            schedulePersist();
            updateUnreadSignal();
            emit changed();
            return true;
        }
    }
    return false;
}

bool NotificationService::removeResolved(const QString &id)
{
    for (int i = 0; i < history_.size(); ++i) {
        if (history_[i].id == id) {
            if (history_[i].state == AlertState::Active)
                return false; // Preserve active alerts; UI cannot fake-clear ongoing faults.
            history_.removeAt(i);
            schedulePersist();
            updateUnreadSignal();
            emit changed();
            return true;
        }
    }
    return false;
}

std::optional<AlertRecord> NotificationService::dismissById(const QString &id)
{
    for (int i = 0; i < history_.size(); ++i) {
        if (history_[i].id == id) {
            const AlertRecord removed = history_.takeAt(i);
            schedulePersist();
            updateUnreadSignal();
            emit changed();
            return removed;
        }
    }
    return std::nullopt;
}

std::optional<AlertRecord> NotificationService::removeMostRecent(const AlertFilter &filter)
{
    const auto visible = filteredHistory(filter);
    if (visible.isEmpty())
        return std::nullopt;
    return dismissById(visible.first().id);
}

bool NotificationService::restoreRecord(const AlertRecord &record)
{
    if (record.id.isEmpty())
        return false;
    for (const auto &existing : history_) {
        if (existing.id == record.id)
            return false;
    }
    int insertAt = history_.size();
    for (int i = 0; i < history_.size(); ++i) {
        if (record.lastSeenUtc >= history_[i].lastSeenUtc) {
            insertAt = i;
            break;
        }
    }
    history_.insert(insertAt, record);
    pruneHistory();
    schedulePersist();
    updateUnreadSignal();
    emit changed();
    return true;
}

int NotificationService::clearResolved()
{
    int removed = 0;
    for (int i = history_.size() - 1; i >= 0; --i) {
        if (history_[i].state == AlertState::Resolved) {
            history_.removeAt(i);
            ++removed;
        }
    }
    if (removed > 0) {
        schedulePersist();
        updateUnreadSignal();
        emit changed();
    }
    return removed;
}

void NotificationService::sendTestNotification()
{
    ingestEvent({
        QStringLiteral("test:manual"),
        AlertCategory::ServerLifecycle, AlertSeverity::Info,
        QStringLiteral("NotificationSettings"),
        tr("Test notification"),
        tr("Endstone Manager notifications are active. Desktop backend: %1.")
            .arg(notifier_ ? notifier_->backendName() : QStringLiteral("unavailable")),
        {}, tr("Manager"), {}, AlertTarget::Settings, QStringLiteral("notifications"),
        {}, false, true, 0
    });
}

QList<AlertRecord> NotificationService::filteredHistory(const AlertFilter &filter) const
{
    QList<AlertRecord> out;
    out.reserve(history_.size());
    const QString needle = filter.search.trimmed().toLower();
    for (const auto &rec : history_) {
        if (filter.category && rec.category != *filter.category)
            continue;
        if (!filter.serverId.isEmpty() && rec.serverId != filter.serverId)
            continue;
        switch (filter.scope) {
        case AlertFilter::Scope::All: break;
        case AlertFilter::Scope::Unread:   if (rec.read) continue; break;
        case AlertFilter::Scope::Active:   if (rec.state != AlertState::Active) continue; break;
        case AlertFilter::Scope::Critical: if (rec.severity != AlertSeverity::Critical) continue; break;
        case AlertFilter::Scope::Warnings: if (rec.severity != AlertSeverity::Warning) continue; break;
        case AlertFilter::Scope::Info:     if (rec.severity != AlertSeverity::Info && rec.severity != AlertSeverity::Success) continue; break;
        case AlertFilter::Scope::Resolved: if (rec.state != AlertState::Resolved) continue; break;
        }
        if (!needle.isEmpty()) {
            const bool match = rec.title.toLower().contains(needle)
                || rec.description.toLower().contains(needle)
                || rec.serverName.toLower().contains(needle)
                || categoryLabel(rec.category).toLower().contains(needle);
            if (!match)
                continue;
        }
        out.push_back(rec);
    }
    return out;
}

int NotificationService::unreadCount() const
{
    int count = 0;
    for (const auto &rec : history_) {
        if (!rec.read)
            ++count;
    }
    return count;
}

int NotificationService::activeCount() const
{
    int count = 0;
    for (const auto &rec : history_) {
        if (rec.state == AlertState::Active)
            ++count;
    }
    return count;
}

int NotificationService::activeCriticalCount() const
{
    int count = 0;
    for (const auto &rec : history_) {
        if (rec.state == AlertState::Active && rec.severity == AlertSeverity::Critical)
            ++count;
    }
    return count;
}

std::optional<AlertRecord> NotificationService::findById(const QString &id) const
{
    for (const auto &rec : history_) {
        if (rec.id == id)
            return rec;
    }
    return std::nullopt;
}

void NotificationService::pruneHistory()
{
    const QDateTime cutoff = utcNow().addDays(-prefs_.retentionDays);
    for (int i = history_.size() - 1; i >= 0; --i) {
        if (history_[i].state == AlertState::Resolved && history_[i].lastSeenUtc < cutoff)
            history_.removeAt(i);
    }
    // Always preserve active alerts first when enforcing maxHistory cap.
    while (history_.size() > prefs_.maxHistory) {
        int removeIdx = -1;
        for (int i = history_.size() - 1; i >= 0; --i) {
            if (history_[i].state == AlertState::Resolved) {
                removeIdx = i;
                break;
            }
        }
        if (removeIdx < 0)
            removeIdx = history_.size() - 1;
        history_.removeAt(removeIdx);
    }
}

void NotificationService::schedulePersist()
{
    dirty_ = true;
    if (!persistTimer_.isActive())
        persistTimer_.start();
}

void NotificationService::flushHistory()
{
    if (!dirty_ || historyPath_.isEmpty())
        return;
    const QFileInfo fi(historyPath_);
    QDir().mkpath(fi.absolutePath());
    QJsonArray arr;
    for (const auto &rec : history_)
        arr.append(rec.toJson());
    QJsonObject root;
    root.insert(QStringLiteral("version"), kHistoryVersion);
    root.insert(QStringLiteral("alerts"), arr);

    QSaveFile file(historyPath_);
    if (!file.open(QIODevice::WriteOnly)) {
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Application, "NOTIF-003",
                            "Failed to open notification history for atomic write.");
        return;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (file.commit())
        dirty_ = false;
}

void NotificationService::loadHistory()
{
    history_.clear();
    QFile file(historyPath_);
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
        return;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Application, "NOTIF-004",
                            "Corrupted notification history ignored safely.");
        return;
    }
    const QJsonArray arr = doc.object().value(QStringLiteral("alerts")).toArray();
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        if (auto rec = AlertRecord::fromJson(val.toObject()))
            history_.push_back(*rec);
    }
    pruneHistory();
}

void NotificationService::updateUnreadSignal()
{
    const int n = unreadCount();
    if (n != lastUnread_) {
        lastUnread_ = n;
        emit unreadCountChanged(n);
    }
}

void NotificationService::requestNavigation(AlertTarget target, const QString &section)
{
    emit navigationRequested(target, section);
}

QString NotificationService::nextId() const
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

qint64 NotificationService::currentMs(qint64 overrideMs) const
{
    return overrideMs >= 0 ? overrideMs : QDateTime::currentMSecsSinceEpoch();
}

} // namespace alerts
