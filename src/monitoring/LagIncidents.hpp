#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <deque>
#include <optional>

namespace monitoring {

enum class IncidentSeverity {
    Info = 0,
    Warning = 1,
    Critical = 2
};

struct LagIncident {
    QDateTime timestamp;
    qint64 monotonicMs = 0;
    QString serverId;
    quint64 session = 0;
    IncidentSeverity severity = IncidentSeverity::Warning;
    QString category;
    QString summary;
    QString metricsSnapshot;
    QStringList correlatedEvents;
    QString suggestion;
};

struct EngineStageStatus {
    QString stage;
    bool available = false;
    QString source;
    QString detail;
};

inline constexpr std::size_t maxLagIncidentsPerServer = 200;

void appendBoundedIncident(std::deque<LagIncident> &history,
                           LagIncident incident,
                           std::size_t limit = maxLagIncidentsPerServer);

QString incidentSeverityLabel(IncidentSeverity severity);

QList<EngineStageStatus> inspectEngineStageAvailability(bool companionConnected,
                                                      bool optimizerPresent,
                                                      bool optimizerProfileLoaded,
                                                      std::optional<double> latestMspt,
                                                      std::optional<double> latestTickUsage,
                                                      std::optional<double> latestCpu);

} // namespace monitoring
