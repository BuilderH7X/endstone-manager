#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <optional>

namespace platform {

struct LogicalCoreTopology {
    int coreIndex = 0;
    int numaNode = 0;
    int groupIndex = 0;
};

struct HostTopology {
    unsigned physicalCores = 0;
    unsigned logicalProcessors = 0;
    unsigned numaNodes = 1;
    unsigned processorGroups = 1;
    QList<LogicalCoreTopology> cores;
};

enum class ProcessPriority {
    BelowNormal = 0,
    Normal = 1,
    AboveNormal = 2,
    High = 3
};

struct CoreTickSnapshot {
    QList<quint64> idleTicks;
    QList<quint64> totalTicks;
    qint64 monotonicMs = 0;
};

struct CoreUtilizationSample {
    QDateTime timestamp;
    qint64 monotonicMs = 0;
    QList<double> perCorePercent;
    std::optional<double> hostTotalPercent;
    std::optional<double> serverProcessCpuPercent;
    std::optional<int> serverThreadCount;
    std::optional<ProcessPriority> currentPriority;
    QList<int> currentAffinityCores;
    bool partial = false;
};

HostTopology queryHostTopology();
CoreTickSnapshot readCoreTicksSnapshot(qint64 monotonicMs);

CoreUtilizationSample computeCoreUtilization(const CoreTickSnapshot &previous,
                                             const CoreTickSnapshot &current,
                                             std::optional<double> serverProcessCpuPercent,
                                             qint64 serverPid,
                                             const HostTopology &topology);

QString processPriorityLabel(ProcessPriority priority);
bool validateAffinitySelection(const QList<int> &logicalCores, const HostTopology &topology, QString *error = nullptr);
QString applyServerAffinityAndPriority(qint64 pid, const QList<int> &logicalCores, ProcessPriority priority);
QString buildHardwareThreadRecommendation(const HostTopology &topology);

} // namespace platform
