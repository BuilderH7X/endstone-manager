#include "monitoring/ResourceSample.hpp"

std::optional<double> processCpu(std::optional<quint64> previous, std::optional<quint64> current,
                                 qint64 elapsedMs, unsigned processors)
{
    if (!previous || !current || *current < *previous || elapsedMs <= 0 || !processors)
        return {};
    const double value = double(*current - *previous) / (double(elapsedMs) * 100 * processors);
    // Scheduler accounting can straddle the sampling boundary. Reject impossible intervals.
    return value <= 100 ? std::optional(value) : std::nullopt;
}

void SessionStatistics::add(const ResourceSample &sample, double seconds)
{
    const auto &p = sample.process;
    if (sample.cpu && p.workingSet && p.privateCommit) ++valid;
    else ++unavailable;
    const auto peak = [](auto &maximum, const auto &reading) {
        if (reading && (!maximum || *reading > *maximum)) maximum = reading;
    };
    peak(peakCpu, sample.cpu);
    peak(peakWorkingSet, p.workingSet);
    peak(peakPrivateCommit, p.privateCommit);
    peak(peakProcesses, p.processCount);
    if (p.readBytes) readBytes = p.readBytes;
    if (p.writtenBytes) writtenBytes = p.writtenBytes;
    if (sample.cpu && seconds > 0) {
        cpuWeight += seconds;
        cpuSum += *sample.cpu * seconds;
    }
    if (p.workingSet && seconds > 0) {
        memoryWeight += seconds;
        memorySum += double(*p.workingSet) * seconds;
    }
}

QString formatBytes(std::optional<quint64> bytes)
{
    if (!bytes) return QStringLiteral("N/A");
    constexpr double kib = 1024, mib = kib * 1024, gib = mib * 1024;
    if (*bytes >= gib) return QStringLiteral("%1 GiB").arg(*bytes / gib, 0, 'f', 2);
    if (*bytes >= mib) return QStringLiteral("%1 MiB").arg(*bytes / mib, 0, 'f', 1);
    if (*bytes >= kib) return QStringLiteral("%1 KiB").arg(*bytes / kib, 0, 'f', 1);
    return QStringLiteral("%1 B").arg(*bytes);
}

QString formatPercent(std::optional<double> value)
{
    return value ? QStringLiteral("%1%").arg(*value, 0, 'f', 1) : QStringLiteral("N/A");
}

QString formatRate(std::optional<double> bytes)
{
    return bytes ? formatBytes(static_cast<quint64>(*bytes)) + QStringLiteral("/s") : QStringLiteral("N/A");
}
