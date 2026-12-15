#include "monitoring/LagIncidents.hpp"

#include <QCoreApplication>

namespace monitoring {

void appendBoundedIncident(std::deque<LagIncident> &history, LagIncident incident, std::size_t limit)
{
    if (limit == 0) return;
    history.push_back(std::move(incident));
    while (history.size() > limit)
        history.pop_front();
}

QString incidentSeverityLabel(IncidentSeverity severity)
{
    switch (severity) {
    case IncidentSeverity::Info: return QCoreApplication::translate("LagIncidents", "Info");
    case IncidentSeverity::Warning: return QCoreApplication::translate("LagIncidents", "Warning");
    case IncidentSeverity::Critical: return QCoreApplication::translate("LagIncidents", "Critical");
    }
    return QCoreApplication::translate("LagIncidents", "Warning");
}

QList<EngineStageStatus> inspectEngineStageAvailability(bool companionConnected,
                                                      bool optimizerPresent,
                                                      bool optimizerProfileLoaded,
                                                      std::optional<double> latestMspt,
                                                      std::optional<double> latestTickUsage,
                                                      std::optional<double> latestCpu)
{
    QList<EngineStageStatus> stages;
    stages.append({
        QCoreApplication::translate("LagIncidents", "Main server tick loop (MSPT / TPS)"),
        companionConnected && latestMspt.has_value(),
        companionConnected ? QCoreApplication::translate("LagIncidents", "Manager Companion pipe")
                           : QCoreApplication::translate("LagIncidents", "Companion offline"),
        companionConnected && latestMspt.has_value()
            ? QCoreApplication::translate("LagIncidents", "Measured MSPT %1 ms (tick budget %2%)")
                  .arg(*latestMspt, 0, 'f', 2)
                  .arg(latestTickUsage ? QString::number(*latestTickUsage, 'f', 1) : QStringLiteral("—"))
            : QCoreApplication::translate("LagIncidents", "Requires active Endstone Companion telemetry handshake.")
    });

    stages.append({
        QCoreApplication::translate("LagIncidents", "Server process & worker OS CPU"),
        latestCpu.has_value(),
        QCoreApplication::translate("LagIncidents", "OS process job / /proc accounting"),
        latestCpu.has_value()
            ? QCoreApplication::translate("LagIncidents", "Measured process tree CPU %1% (OS accounting; does not split internal BDS threads).")
                  .arg(*latestCpu, 0, 'f', 1)
            : QCoreApplication::translate("LagIncidents", "Start the server to collect process CPU counters.")
    });

    stages.append({
        QCoreApplication::translate("LagIncidents", "Chunk generation & lighting stage"),
        optimizerProfileLoaded,
        optimizerProfileLoaded ? QCoreApplication::translate("LagIncidents", "Saved Optimizer profile")
                               : QCoreApplication::translate("LagIncidents", "Unavailable"),
        optimizerProfileLoaded
            ? QCoreApplication::translate("LagIncidents", "Sampled evidence loaded from exported Optimizer profile report.")
            : QCoreApplication::translate("LagIncidents", "Internal chunk breakdown is unavailable live without an Optimizer profiling capture.")
    });

    stages.append({
        QCoreApplication::translate("LagIncidents", "Entity & block-entity tick stage"),
        false,
        QCoreApplication::translate("LagIncidents", "Unavailable"),
        QCoreApplication::translate("LagIncidents", "No direct vanilla BDS per-entity hook is exposed safely via standard APIs.")
    });

    stages.append({
        QCoreApplication::translate("LagIncidents", "Add-on / scripting runtime stage"),
        optimizerProfileLoaded,
        optimizerProfileLoaded ? QCoreApplication::translate("LagIncidents", "Optimizer Add-on Advisor")
                               : (optimizerPresent ? QCoreApplication::translate("LagIncidents", "On-demand inspection only")
                                                   : QCoreApplication::translate("LagIncidents", "Unavailable")),
        optimizerPresent
            ? QCoreApplication::translate("LagIncidents", "Use Optimization -> Inspect add-on source or load a saved Optimizer profile.")
            : QCoreApplication::translate("LagIncidents", "Requires Endstone Optimizer static source analysis / profiling evidence.")
    });

    stages.append({
        QCoreApplication::translate("LagIncidents", "Network & LevelDB storage I/O"),
        latestCpu.has_value(),
        QCoreApplication::translate("LagIncidents", "OS process byte counters + Companion ping"),
        QCoreApplication::translate("LagIncidents", "Measures total process read/write throughput and player ping without inventing packet sub-queues.")
    });
    return stages;
}

} // namespace monitoring
