#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <memory>
#include <optional>

struct ProcessCounters {
    std::optional<quint64> cpuTicks, workingSet, privateCommit, readBytes, writtenBytes;
    std::optional<unsigned> processCount;
    bool partialMemory = false;
};

struct HostCounters {
    unsigned processors = 0;
    std::optional<quint64> busyTicks, totalTicks, physical, available;
};

struct GameplayCounters {
    std::optional<double> tps, averageTps, mspt, averageMspt, tickUsage, averageTickUsage;
    std::optional<double> players, capacity, ping;
};

struct ResourceSample {
    QString serverId;
    quint64 session = 0;
    qint64 monotonicMs = 0;
    QDateTime time;
    std::optional<double> cpu, coreCpu, readRate, writeRate;
    ProcessCounters process;
    std::shared_ptr<const GameplayCounters> gameplay;
};

struct DiskUsage {
    std::optional<quint64> total, worlds, plugins, logs, available, capacity;
    std::optional<quint64> behaviorPacks, resourcePacks, backups, other;
    QList<QPair<QString, quint64>> largest;
    QDateTime time;
    bool partial = false;
};

struct SessionStatistics {
    double cpuWeight = 0, memoryWeight = 0, cpuSum = 0, memorySum = 0;
    std::optional<double> peakCpu;
    std::optional<quint64> peakWorkingSet, peakPrivateCommit, readBytes, writtenBytes;
    std::optional<unsigned> peakProcesses;
    quint64 valid = 0, unavailable = 0, alerts = 0;
    void add(const ResourceSample &sample, double seconds);
};

std::optional<double> processCpu(std::optional<quint64> previous, std::optional<quint64> current,
                                 qint64 elapsedMs, unsigned processors);
QString formatBytes(std::optional<quint64> bytes);
QString formatPercent(std::optional<double> value);
QString formatRate(std::optional<double> bytes);
