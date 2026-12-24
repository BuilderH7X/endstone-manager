#include "services/ServerHealthSnapshot.hpp"

#include "content/Backups.hpp"
#include "content/CompatibilityEngine.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerProcess.hpp"
#include "services/HttpTransport.hpp"
#include "services/NotificationService.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/Theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QMutex>
#include <QMutexLocker>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QScrollArea>
#include <QTimeZone>
#include <QVBoxLayout>
#include <algorithm>

namespace health {
namespace {

struct CachedBackupSummary {
    qint64 manifestsMtimeMs = -1;
    qint64 entryCount = -1;
    qint64 computedAtMs = 0;
    BackupReadinessSummary summary;
};

struct BackupCacheState {
    QMutex mutex;
    QHash<QString, CachedBackupSummary> entries;
};

BackupCacheState &backupCache()
{
    static BackupCacheState state;
    return state;
}

QString sanitize(const QString &value)
{
    return net::redactCredentials(value);
}

NoticeTone toneForLevel(HealthLevel level)
{
    switch (level) {
    case HealthLevel::Healthy:   return NoticeTone::Accent;
    case HealthLevel::Attention: return NoticeTone::Info;
    case HealthLevel::Degraded:  return NoticeTone::Warning;
    case HealthLevel::Critical:  return NoticeTone::Error;
    case HealthLevel::Offline:   return NoticeTone::Muted;
    }
    return NoticeTone::Muted;
}

NoticeTone toneForBackup(BackupReadinessState state)
{
    switch (state) {
    case BackupReadinessState::Fresh:              return NoticeTone::Accent;
    case BackupReadinessState::Aging:              return NoticeTone::Warning;
    case BackupReadinessState::Stale:              return NoticeTone::Error;
    case BackupReadinessState::VerificationFailed: return NoticeTone::Error;
    case BackupReadinessState::Missing:            return NoticeTone::Warning;
    case BackupReadinessState::Unavailable:        return NoticeTone::Muted;
    }
    return NoticeTone::Muted;
}

QString formatAge(std::optional<double> hours)
{
    if (!hours) return QStringLiteral("unknown age");
    const double h = qMax(0.0, *hours);
    if (h < 1.0) return QStringLiteral("%1m ago").arg(qMax(1, qRound(h * 60.0)));
    if (h < 48.0) return QStringLiteral("%1h ago").arg(QString::number(h, 'f', h < 10.0 ? 1 : 0));
    return QStringLiteral("%1d ago").arg(QString::number(h / 24.0, 'f', 1));
}

QString formatBytesCompact(std::optional<quint64> bytes)
{
    if (!bytes) return QStringLiteral("N/A");
    const double v = static_cast<double>(*bytes);
    if (v >= 1024.0 * 1024.0 * 1024.0) return QStringLiteral("%1 GiB").arg(QString::number(v / (1024.0 * 1024.0 * 1024.0), 'f', 2));
    if (v >= 1024.0 * 1024.0) return QStringLiteral("%1 MiB").arg(QString::number(v / (1024.0 * 1024.0), 'f', 1));
    if (v >= 1024.0) return QStringLiteral("%1 KiB").arg(QString::number(v / 1024.0, 'f', 0));
    return QStringLiteral("%1 B").arg(*bytes);
}

void classifyBackupAge(BackupReadinessSummary &out, const QDateTime &nowUtc)
{
    if (!out.latestCreatedUtc.isValid()) {
        out.latestAgeHours.reset();
        out.state = out.backupCount > 0 ? BackupReadinessState::Aging : BackupReadinessState::Missing;
        return;
    }
    const double ageHours = static_cast<double>(out.latestCreatedUtc.msecsTo(nowUtc)) / 3600000.0;
    out.latestAgeHours = qMax(0.0, ageHours);
    if (out.latestVerification.compare(QStringLiteral("Verification failed"), Qt::CaseInsensitive) == 0)
        out.state = BackupReadinessState::VerificationFailed;
    else if (ageHours < 24.0)
        out.state = BackupReadinessState::Fresh;
    else if (ageHours < 24.0 * 7.0)
        out.state = BackupReadinessState::Aging;
    else
        out.state = BackupReadinessState::Stale;
}

} // namespace

QString healthLevelLabel(HealthLevel level)
{
    switch (level) {
    case HealthLevel::Healthy:   return QStringLiteral("Healthy");
    case HealthLevel::Attention: return QStringLiteral("Attention");
    case HealthLevel::Degraded:  return QStringLiteral("Degraded");
    case HealthLevel::Critical:  return QStringLiteral("Critical");
    case HealthLevel::Offline:   return QStringLiteral("Offline");
    }
    return QStringLiteral("Unknown");
}

QString backupReadinessLabel(BackupReadinessState state)
{
    switch (state) {
    case BackupReadinessState::Fresh:              return QStringLiteral("Fresh");
    case BackupReadinessState::Aging:              return QStringLiteral("Aging");
    case BackupReadinessState::Stale:              return QStringLiteral("Stale");
    case BackupReadinessState::Missing:            return QStringLiteral("No backups");
    case BackupReadinessState::VerificationFailed: return QStringLiteral("Verify failed");
    case BackupReadinessState::Unavailable:        return QStringLiteral("Unavailable");
    }
    return QStringLiteral("Unavailable");
}

QString BackupReadinessSummary::label() const
{
    return backupReadinessLabel(state);
}

QString BackupReadinessSummary::detail() const
{
    switch (state) {
    case BackupReadinessState::Fresh:
        return QStringLiteral("%1 backup%2 · Latest %3%4")
            .arg(backupCount)
            .arg(backupCount == 1 ? QString{} : QStringLiteral("s"))
            .arg(formatAge(latestAgeHours))
            .arg(verifiedCount > 0 ? QStringLiteral(" · Verified") : QString{});
    case BackupReadinessState::Aging:
        return QStringLiteral("%1 backup%2 · Latest %3")
            .arg(backupCount)
            .arg(backupCount == 1 ? QString{} : QStringLiteral("s"))
            .arg(formatAge(latestAgeHours));
    case BackupReadinessState::Stale:
        return QStringLiteral("Last backup %1 (over 7 days old)")
            .arg(formatAge(latestAgeHours));
    case BackupReadinessState::VerificationFailed:
        return QStringLiteral("Latest backup failed integrity verification");
    case BackupReadinessState::Missing:
        return QStringLiteral("No backups recorded for this server");
    case BackupReadinessState::Unavailable:
        return error.isEmpty() ? QStringLiteral("Backup repository not configured") : sanitize(error);
    }
    return {};
}

QJsonObject BackupReadinessSummary::toJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("state"), label());
    obj.insert(QStringLiteral("backupCount"), backupCount);
    obj.insert(QStringLiteral("verifiedCount"), verifiedCount);
    obj.insert(QStringLiteral("failedCount"), failedCount);
    if (latestCreatedUtc.isValid())
        obj.insert(QStringLiteral("latestCreatedUtc"), latestCreatedUtc.toString(Qt::ISODate));
    if (latestAgeHours)
        obj.insert(QStringLiteral("latestAgeHours"), *latestAgeHours);
    if (!latestVerification.isEmpty())
        obj.insert(QStringLiteral("latestVerification"), sanitize(latestVerification));
    if (!error.isEmpty())
        obj.insert(QStringLiteral("error"), sanitize(error));
    return obj;
}

QJsonObject RemediationHint::toJson() const
{
    return QJsonObject{
        {QStringLiteral("severity"), sanitize(severity)},
        {QStringLiteral("area"), sanitize(area)},
        {QStringLiteral("message"), sanitize(message)},
        {QStringLiteral("action"), sanitize(action)}
    };
}

QString ServerHealthSnapshot::levelLabel() const
{
    return healthLevelLabel(level);
}

QJsonObject ServerHealthSnapshot::toJson() const
{
    QJsonObject telemetry;
    telemetry.insert(QStringLiteral("fresh"), telemetryFresh);
    if (cpuPercent) telemetry.insert(QStringLiteral("cpuPercent"), *cpuPercent);
    if (memoryBytes) telemetry.insert(QStringLiteral("memoryBytes"), static_cast<qint64>(*memoryBytes));
    if (tps) telemetry.insert(QStringLiteral("tps"), *tps);
    if (mspt) telemetry.insert(QStringLiteral("mspt"), *mspt);
    if (onlinePlayers) telemetry.insert(QStringLiteral("onlinePlayers"), *onlinePlayers);
    if (maxPlayers) telemetry.insert(QStringLiteral("maxPlayers"), *maxPlayers);
    telemetry.insert(QStringLiteral("lagIncidentCount"), lagIncidentCount);

    QJsonObject alertObj{
        {QStringLiteral("critical"), activeCriticalAlerts},
        {QStringLiteral("warning"), activeWarningAlerts},
        {QStringLiteral("info"), activeInfoAlerts}
    };

    QJsonObject compatObj{
        {QStringLiteral("scanned"), hasCompatibilityReport},
        {QStringLiteral("errorItems"), compatErrorItems},
        {QStringLiteral("warningItems"), compatWarningItems}
    };

    QJsonArray hintArr;
    for (const auto &h : hints)
        hintArr.append(h.toJson());

    return QJsonObject{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("generatedAtUtc"), generatedAtUtc.toString(Qt::ISODate)},
        {QStringLiteral("serverId"), sanitize(serverId)},
        {QStringLiteral("serverName"), sanitize(serverName)},
        {QStringLiteral("loader"), sanitize(loaderSummary)},
        {QStringLiteral("serverState"), sanitize(serverState)},
        {QStringLiteral("running"), running},
        {QStringLiteral("uptimeSeconds"), uptimeSeconds},
        {QStringLiteral("healthLevel"), levelLabel()},
        {QStringLiteral("healthScore"), score},
        {QStringLiteral("telemetry"), telemetry},
        {QStringLiteral("alerts"), alertObj},
        {QStringLiteral("compatibility"), compatObj},
        {QStringLiteral("backups"), backups.toJson()},
        {QStringLiteral("remediationHints"), hintArr}
    };
}

QString ServerHealthSnapshot::toMarkdown() const
{
    QStringList lines;
    lines << QStringLiteral("# Endstone Manager — Server Health Report");
    lines << QString{};
    lines << QStringLiteral("- **Server:** %1").arg(serverId.isEmpty()
        ? QStringLiteral("No server selected")
        : QStringLiteral("%1 (`%2`)").arg(sanitize(serverName), sanitize(serverId)));
    lines << QStringLiteral("- **Generated:** %1").arg(generatedAtUtc.toString(Qt::ISODate));
    if (!loaderSummary.isEmpty())
        lines << QStringLiteral("- **Loader:** %1").arg(sanitize(loaderSummary));
    lines << QStringLiteral("- **State:** %1%2").arg(sanitize(serverState),
        uptimeSeconds > 0 ? QStringLiteral(" (uptime %1s)").arg(uptimeSeconds) : QString{});
    lines << QStringLiteral("- **Overall Health:** **%1** (%2/100)").arg(levelLabel()).arg(score);
    lines << QString{};
    lines << QStringLiteral("## Live Telemetry");
    lines << QStringLiteral("- Fresh: %1").arg(telemetryFresh ? QStringLiteral("Yes") : QStringLiteral("No"));
    lines << QStringLiteral("- CPU: %1").arg(cpuPercent ? QStringLiteral("%1%").arg(QString::number(*cpuPercent, 'f', 1)) : QStringLiteral("N/A"));
    lines << QStringLiteral("- Memory: %1").arg(formatBytesCompact(memoryBytes));
    lines << QStringLiteral("- TPS: %1").arg(tps ? QString::number(*tps, 'f', 2) : QStringLiteral("N/A"));
    lines << QStringLiteral("- MSPT: %1").arg(mspt ? QStringLiteral("%1 ms").arg(QString::number(*mspt, 'f', 2)) : QStringLiteral("N/A"));
    lines << QStringLiteral("- Players: %1").arg(onlinePlayers
        ? (maxPlayers ? QStringLiteral("%1 / %2").arg(*onlinePlayers).arg(*maxPlayers) : QString::number(*onlinePlayers))
        : QStringLiteral("N/A"));
    lines << QStringLiteral("- Lag Incidents (session): %1").arg(lagIncidentCount);
    lines << QString{};
    lines << QStringLiteral("## Alerts & Compatibility");
    lines << QStringLiteral("- Active Alerts: %1 critical, %2 warning, %3 info")
        .arg(activeCriticalAlerts).arg(activeWarningAlerts).arg(activeInfoAlerts);
    lines << QStringLiteral("- Compatibility Scan: %1").arg(hasCompatibilityReport
        ? QStringLiteral("%1 incompatible/error item(s), %2 warning item(s)").arg(compatErrorItems).arg(compatWarningItems)
        : QStringLiteral("Not yet scanned"));
    lines << QString{};
    lines << QStringLiteral("## Backup Readiness");
    lines << QStringLiteral("- Status: **%1**").arg(backups.label());
    lines << QStringLiteral("- Summary: %1").arg(sanitize(backups.detail()));
    if (!backups.latestVerification.isEmpty())
        lines << QStringLiteral("- Latest Verification: %1").arg(sanitize(backups.latestVerification));
    if (!hints.isEmpty()) {
        lines << QString{};
        lines << QStringLiteral("## Recommended Actions");
        for (const auto &h : hints) {
            lines << QStringLiteral("- **[%1 / %2]** %3 — %4")
                .arg(sanitize(h.severity).toUpper(), sanitize(h.area), sanitize(h.message), sanitize(h.action));
        }
    }
    return lines.join(QLatin1Char('\n'));
}

void clearBackupReadinessCache()
{
    auto &c = backupCache();
    QMutexLocker lock(&c.mutex);
    c.entries.clear();
}

BackupReadinessSummary summarizeBackupReadiness(const QString &repositoryDirectory,
                                                const QString &serverId,
                                                const QDateTime &nowUtc,
                                                bool bypassCache)
{
    BackupReadinessSummary out;
    if (repositoryDirectory.trimmed().isEmpty() || serverId.trimmed().isEmpty()) {
        out.state = BackupReadinessState::Unavailable;
        return out;
    }

    const QDir repoDir(repositoryDirectory);
    if (!repoDir.exists()) {
        out.state = BackupReadinessState::Missing;
        return out;
    }

    const QDir manifestsDir(repoDir.filePath(QStringLiteral("manifests")));
    const QFileInfo manifestsInfo(manifestsDir.absolutePath());
    const qint64 mtimeMs = manifestsInfo.exists() ? manifestsInfo.lastModified().toMSecsSinceEpoch() : -1;
    const qint64 count = manifestsInfo.exists() ? static_cast<qint64>(manifestsDir.entryList({QStringLiteral("*.json")}, QDir::Files).size()) : 0;
    const QString key = QDir::cleanPath(repositoryDirectory) + QLatin1Char('|') + serverId;
    const qint64 nowMs = nowUtc.toMSecsSinceEpoch();

    if (!bypassCache) {
        auto &c = backupCache();
        QMutexLocker lock(&c.mutex);
        const auto it = c.entries.constFind(key);
        if (it != c.entries.cend() && it->manifestsMtimeMs == mtimeMs && it->entryCount == count
            && qAbs(nowMs - it->computedAtMs) < 30000) {
            BackupReadinessSummary cached = it->summary;
            classifyBackupAge(cached, nowUtc);
            return cached;
        }
    }

    QString err;
    const content::BackupRepository repo(repositoryDirectory);
    const QJsonArray list = repo.backups(serverId, &err);
    if (!err.isEmpty()) {
        out.state = BackupReadinessState::Unavailable;
        out.error = sanitize(err);
        return out;
    }

    out.backupCount = static_cast<int>(list.size());
    qint64 newestCreatedMs = -1;
    for (const auto &v : list) {
        const auto obj = v.toObject();
        const QString ver = obj.value(QStringLiteral("verification")).toString();
        if (ver.compare(QStringLiteral("Integrity verified"), Qt::CaseInsensitive) == 0
            || ver.compare(QStringLiteral("Files reconstructed"), Qt::CaseInsensitive) == 0) {
            ++out.verifiedCount;
        } else if (ver.compare(QStringLiteral("Verification failed"), Qt::CaseInsensitive) == 0) {
            ++out.failedCount;
        }
        const qint64 createdMs = obj.value(QStringLiteral("created")).toInteger(0);
        if (createdMs > newestCreatedMs) {
            newestCreatedMs = createdMs;
            out.latestVerification = ver;
        }
    }
    if (newestCreatedMs > 0)
        out.latestCreatedUtc = QDateTime::fromMSecsSinceEpoch(newestCreatedMs, QTimeZone::UTC);

    classifyBackupAge(out, nowUtc);

    {
        auto &c = backupCache();
        QMutexLocker lock(&c.mutex);
        c.entries.insert(key, CachedBackupSummary{mtimeMs, count, nowMs, out});
    }
    return out;
}

ServerHealthSnapshot buildServerHealthSnapshot(ServerProcess *server,
                                               const MonitoringService &monitor,
                                               const alerts::NotificationService *notifications,
                                               const content::compat::CompatibilityReport *compatReport,
                                               const QString &backupRepositoryDir,
                                               const QDateTime &nowUtc)
{
    ServerHealthSnapshot snap;
    snap.generatedAtUtc = nowUtc;
    if (!server) {
        snap.serverState = QStringLiteral("No server selected");
        snap.level = HealthLevel::Offline;
        snap.score = 0;
        snap.backups.state = BackupReadinessState::Unavailable;
        return snap;
    }

    const auto &def = server->definition();
    snap.serverId = def.id;
    snap.serverName = def.name;
    snap.loaderSummary = !def.leviLamina.isEmpty() ? QStringLiteral("LeviLamina %1").arg(def.leviLamina)
        : !def.endstone.isEmpty() ? QStringLiteral("Endstone %1").arg(def.endstone)
        : QStringLiteral("Bedrock Dedicated %1").arg(def.minecraft);
    snap.serverState = server->status();
    snap.running = server->running();
    snap.uptimeSeconds = snap.running ? qMax<qint64>(0, server->uptime()) : 0;

    int score = 100;
    const auto *data = monitor.data(def.id);
    if (data && data->session == server->session()) {
        if (const auto *latest = data->latest()) {
            snap.cpuPercent = monitor.preferences().coreCpu ? latest->coreCpu : latest->cpu;
            snap.memoryBytes = monitor.preferences().privateMemory ? latest->process.privateCommit : latest->process.workingSet;
        }
        snap.lagIncidentCount = static_cast<int>(data->incidents.size());
    }
    if (data && data->gameplaySession == server->session() && !data->gameplayHistory.empty()) {
        const auto &gp = data->gameplayHistory.back();
        snap.telemetryFresh = server->companion().supports(QStringLiteral("telemetry"))
            && !server->companion().telemetryStale()
            && (monitor.now() - gp.monotonicMs < 16000);
        if (gp.gameplay) {
            snap.tps = gp.gameplay->tps;
            snap.mspt = gp.gameplay->mspt;
        }
    }
    if (server->companion().supports(QStringLiteral("telemetry")) && !server->companion().telemetryStale()) {
        snap.onlinePlayers = server->companion().onlinePlayers();
        const int cap = server->companion().snapshot().value(QStringLiteral("capacity")).toInt(-1);
        if (cap >= 0 && cap <= 100000) snap.maxPlayers = cap;
    } else if (server->bedrockQuery().latest()) {
        snap.onlinePlayers = static_cast<int>(server->bedrockQuery().latest()->online);
        snap.maxPlayers = static_cast<int>(server->bedrockQuery().latest()->capacity);
    }

    if (server->state() == ServerProcess::State::Crashed || server->state() == ServerProcess::State::Error) {
        score -= 60;
        snap.hints.push_back({QStringLiteral("critical"), QStringLiteral("runtime"),
            QStringLiteral("Server exited with status '%1'.").arg(sanitize(server->status())),
            QStringLiteral("Open Console to inspect crash logs before restarting.")});
    }

    if (snap.telemetryFresh) {
        if (snap.tps && *snap.tps < 15.0) {
            score -= 30;
            snap.hints.push_back({QStringLiteral("critical"), QStringLiteral("performance"),
                QStringLiteral("TPS dropped to %1.").arg(QString::number(*snap.tps, 'f', 2)),
                QStringLiteral("Inspect lag incidents and plugin/entity load in Performance.")});
        } else if (snap.tps && *snap.tps < 18.0) {
            score -= 15;
            snap.hints.push_back({QStringLiteral("warning"), QStringLiteral("performance"),
                QStringLiteral("TPS is below target at %1.").arg(QString::number(*snap.tps, 'f', 2)),
                QStringLiteral("Review tick usage and recent plugin changes.")});
        }
        if (snap.mspt && *snap.mspt > 50.0) {
            score -= 20;
            snap.hints.push_back({QStringLiteral("critical"), QStringLiteral("performance"),
                QStringLiteral("MSPT exceeded the 50 ms budget (%1 ms).").arg(QString::number(*snap.mspt, 'f', 2)),
                QStringLiteral("Check Performance history for spike correlation.")});
        }
    } else if (snap.running && def.leviLamina.isEmpty()) {
        snap.hints.push_back({QStringLiteral("info"), QStringLiteral("runtime"),
            QStringLiteral("Live TPS/MSPT telemetry is unavailable or stale."),
            QStringLiteral("Check Companion settings to restore live gameplay telemetry.")});
    }

    if (notifications) {
        for (const auto &rec : notifications->history()) {
            if (rec.state != alerts::AlertState::Active)
                continue;
            if (!rec.serverId.isEmpty() && rec.serverId != def.id)
                continue;
            switch (rec.severity) {
            case alerts::AlertSeverity::Critical: ++snap.activeCriticalAlerts; break;
            case alerts::AlertSeverity::Warning:  ++snap.activeWarningAlerts; break;
            default:                              ++snap.activeInfoAlerts; break;
            }
        }
        if (snap.activeCriticalAlerts > 0) {
            score -= qMin(30, snap.activeCriticalAlerts * 15);
            snap.hints.push_back({QStringLiteral("critical"), QStringLiteral("alerts"),
                QStringLiteral("%1 active critical alert(s).").arg(snap.activeCriticalAlerts),
                QStringLiteral("Open the Notification Center to review and resolve alerts.")});
        } else if (snap.activeWarningAlerts > 0) {
            score -= qMin(15, snap.activeWarningAlerts * 5);
        }
    }

    if (compatReport && compatReport->serverId == def.id) {
        snap.hasCompatibilityReport = true;
        snap.compatErrorItems = compatReport->incompatibleCount() + compatReport->potentiallyIncompatibleCount();
        snap.compatWarningItems = compatReport->warningItemCount();
        if (snap.compatErrorItems > 0) {
            score -= qMin(25, snap.compatErrorItems * 10);
            snap.hints.push_back({QStringLiteral("warning"), QStringLiteral("compatibility"),
                QStringLiteral("%1 content item(s) have compatibility errors.").arg(snap.compatErrorItems),
                QStringLiteral("Review them in Content → Compatibility.")});
        } else if (snap.compatWarningItems > 0) {
            score -= qMin(10, snap.compatWarningItems * 2);
        }
    }

    snap.backups = summarizeBackupReadiness(backupRepositoryDir, def.id, nowUtc);
    switch (snap.backups.state) {
    case BackupReadinessState::VerificationFailed:
        score -= 20;
        snap.hints.push_back({QStringLiteral("critical"), QStringLiteral("backups"),
            QStringLiteral("Latest backup failed integrity verification."),
            QStringLiteral("Create a fresh backup and verify it in Worlds & Backups.")});
        break;
    case BackupReadinessState::Stale:
        score -= 10;
        snap.hints.push_back({QStringLiteral("warning"), QStringLiteral("backups"),
            QStringLiteral("Latest backup is more than 7 days old."),
            QStringLiteral("Run a backup in Worlds & Backups to protect world data.")});
        break;
    case BackupReadinessState::Missing:
        score -= 10;
        snap.hints.push_back({QStringLiteral("warning"), QStringLiteral("backups"),
            QStringLiteral("No backups exist for this server yet."),
            QStringLiteral("Create your first backup in Worlds & Backups.")});
        break;
    default:
        break;
    }

    snap.score = std::clamp(score, 0, 100);
    if (!snap.running && server->state() != ServerProcess::State::Crashed && server->state() != ServerProcess::State::Error) {
        snap.level = snap.backups.state == BackupReadinessState::VerificationFailed ? HealthLevel::Degraded : HealthLevel::Offline;
    } else if (snap.score >= 85 && snap.activeCriticalAlerts == 0) {
        snap.level = HealthLevel::Healthy;
    } else if (snap.score >= 70 && snap.activeCriticalAlerts == 0) {
        snap.level = HealthLevel::Attention;
    } else if (snap.score >= 45) {
        snap.level = HealthLevel::Degraded;
    } else {
        snap.level = HealthLevel::Critical;
    }
    return snap;
}

void showServerHealthReportDialog(QWidget *parent,
                                  const ServerHealthSnapshot &snapshot,
                                  const Theme &theme,
                                  bool animated,
                                  std::function<void()> openBackups)
{
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName(QStringLiteral("serverHealthReportDialog"));
    dialog->setWindowTitle(QCoreApplication::translate("ServerHealthReport", "Server Health Report"));
    dialog->resize(680, 560);
    dialogs::DialogTransition::attach(dialog, dialogs::Profile::Diagnostics);

    auto *outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(20, 18, 20, 16);
    outer->setSpacing(12);

    auto *header = new QHBoxLayout;
    auto *titleCol = new QVBoxLayout;
    titleCol->setSpacing(2);
    titleCol->addWidget(label(snapshot.serverName.isEmpty() ? QCoreApplication::translate("ServerHealthReport", "Server Health Report")
                                                          : snapshot.serverName, "heading", dialog));
    titleCol->addWidget(label(snapshot.loaderSummary.isEmpty()
        ? snapshot.serverState
        : QStringLiteral("%1 · %2").arg(snapshot.loaderSummary, snapshot.serverState), "caption", dialog));
    header->addLayout(titleCol, 1);

    auto *scoreBadge = new StatusBadge(
        QStringLiteral("%1 · %2/100").arg(snapshot.levelLabel()).arg(snapshot.score),
        toneForLevel(snapshot.level), dialog);
    scoreBadge->setObjectName(QStringLiteral("healthReportScoreBadge"));
    scoreBadge->setAppearance(theme);
    header->addWidget(scoreBadge, 0, Qt::AlignVCenter);
    outer->addLayout(header);

    auto *cardsGrid = new QGridLayout;
    cardsGrid->setSpacing(8);
    const auto addStat = [&](int row, int col, const QString &k, const QString &v, NoticeTone tone) {
        auto *card = panel("card", dialog);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(12, 9, 12, 9);
        cl->setSpacing(3);
        cl->addWidget(label(k, "caption", card));
        auto *badge = new StatusBadge(v, tone, card);
        badge->setAppearance(theme);
        cl->addWidget(badge, 0, Qt::AlignLeft);
        cardsGrid->addWidget(card, row, col);
    };
    addStat(0, 0, QCoreApplication::translate("ServerHealthReport", "Backups"),
            snapshot.backups.label(), toneForBackup(snapshot.backups.state));
    addStat(0, 1, QCoreApplication::translate("ServerHealthReport", "Active alerts"),
            QStringLiteral("%1 crit · %2 warn").arg(snapshot.activeCriticalAlerts).arg(snapshot.activeWarningAlerts),
            snapshot.activeCriticalAlerts > 0 ? NoticeTone::Error
                : (snapshot.activeWarningAlerts > 0 ? NoticeTone::Warning : NoticeTone::Accent));
    addStat(0, 2, QCoreApplication::translate("ServerHealthReport", "Compatibility"),
            snapshot.hasCompatibilityReport
                ? QStringLiteral("%1 err · %2 warn").arg(snapshot.compatErrorItems).arg(snapshot.compatWarningItems)
                : QCoreApplication::translate("ServerHealthReport", "Not scanned"),
            !snapshot.hasCompatibilityReport ? NoticeTone::Muted
                : (snapshot.compatErrorItems > 0 ? NoticeTone::Error
                : (snapshot.compatWarningItems > 0 ? NoticeTone::Warning : NoticeTone::Accent)));
    outer->addLayout(cardsGrid);

    auto *preview = new QPlainTextEdit(dialog);
    preview->setObjectName(QStringLiteral("healthReportPreview"));
    preview->setReadOnly(true);
    preview->setPlainText(snapshot.toMarkdown());
    preview->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 8px; }")
        .arg(theme.inset.name(), theme.text.name(), theme.border.name()));
    outer->addWidget(preview, 1);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    if (openBackups) {
        auto *backupsBtn = new ActionButton(QCoreApplication::translate("ServerHealthReport", "Open Backups"), QStringLiteral("backups"));
        backupsBtn->setParent(dialog);
        backupsBtn->setAppearance(theme, animated);
        QObject::connect(backupsBtn, &QPushButton::clicked, dialog, [dialog, openBackups] {
            dialog->accept();
            openBackups();
        });
        buttons->addWidget(backupsBtn);
    }
    buttons->addStretch();

    auto *copyMd = new ActionButton(QCoreApplication::translate("ServerHealthReport", "Copy Markdown"), QStringLiteral("files"));
    copyMd->setParent(dialog);
    copyMd->setAppearance(theme, animated);
    QObject::connect(copyMd, &QPushButton::clicked, dialog, [preview] {
        QApplication::clipboard()->setText(preview->toPlainText());
    });
    buttons->addWidget(copyMd);

    auto *exportJson = new ActionButton(QCoreApplication::translate("ServerHealthReport", "Export JSON…"), QStringLiteral("send"), true);
    exportJson->setParent(dialog);
    exportJson->setAppearance(theme, animated);
    QObject::connect(exportJson, &QPushButton::clicked, dialog, [dialog, snapshot] {
        const QString suggested = QStringLiteral("health-report-%1.json")
            .arg(snapshot.generatedAtUtc.toString(QStringLiteral("yyyyMMdd-HHmmss")));
        const QString path = QFileDialog::getSaveFileName(
            dialog, QCoreApplication::translate("ServerHealthReport", "Export Health Report"),
            suggested, QCoreApplication::translate("ServerHealthReport", "JSON files (*.json);;Markdown files (*.md)"));
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QMessageBox::warning(dialog, QCoreApplication::translate("ServerHealthReport", "Export Failed"),
                                 file.errorString());
            return;
        }
        const QByteArray bytes = path.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive)
            ? snapshot.toMarkdown().toUtf8()
            : QJsonDocument(snapshot.toJson()).toJson(QJsonDocument::Indented);
        file.write(bytes);
        if (!file.commit()) {
            QMessageBox::warning(dialog, QCoreApplication::translate("ServerHealthReport", "Export Failed"),
                                 file.errorString());
        }
    });
    buttons->addWidget(exportJson);

    auto *closeBtn = new ActionButton(QCoreApplication::translate("ServerHealthReport", "Close"));
    closeBtn->setParent(dialog);
    closeBtn->setAppearance(theme, animated);
    QObject::connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::accept);
    buttons->addWidget(closeBtn);
    outer->addLayout(buttons);

    dialog->show();
}

} // namespace health
