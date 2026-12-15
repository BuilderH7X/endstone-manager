#include "services/BenchmarkCenter.hpp"

#include "content/Configuration.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

namespace benchmark {

namespace {
double sortedPercentile(const QList<double> &sorted, double p)
{
    if (sorted.isEmpty()) return 0.0;
    const int idx = qBound(0, int(std::ceil(sorted.size() * p)) - 1, int(sorted.size()) - 1);
    return sorted.at(idx);
}

QJsonValue optDouble(std::optional<double> v)
{
    return v && std::isfinite(*v) ? QJsonValue(*v) : QJsonValue();
}

std::optional<double> readOptDouble(const QJsonValue &v)
{
    return v.isDouble() && std::isfinite(v.toDouble()) ? std::optional<double>(v.toDouble()) : std::nullopt;
}

QJsonValue optUInt64(std::optional<quint64> v)
{
    return v ? QJsonValue(qint64(*v)) : QJsonValue();
}

std::optional<quint64> readOptUInt64(const QJsonValue &v)
{
    return v.isDouble() && v.toDouble() >= 0.0 ? std::optional<quint64>(quint64(v.toInteger())) : std::nullopt;
}

QJsonObject trialToJson(const BenchmarkTrialSummary &t)
{
    return {
        {"trialIndex", t.trialIndex},
        {"sampleCount", t.sampleCount},
        {"durationMs", t.durationMs},
        {"avgTps", optDouble(t.avgTps)},
        {"p5Tps", optDouble(t.p5Tps)},
        {"avgMspt", optDouble(t.avgMspt)},
        {"p95Mspt", optDouble(t.p95Mspt)},
        {"avgCpu", optDouble(t.avgCpu)},
        {"peakCpu", optDouble(t.peakCpu)},
        {"avgWorkingSetBytes", optUInt64(t.avgWorkingSetBytes)},
        {"peakWorkingSetBytes", optUInt64(t.peakWorkingSetBytes)}
    };
}

BenchmarkTrialSummary trialFromJson(const QJsonObject &obj)
{
    BenchmarkTrialSummary t;
    t.trialIndex = obj.value("trialIndex").toInt(1);
    t.sampleCount = obj.value("sampleCount").toInt();
    t.durationMs = obj.value("durationMs").toInteger();
    t.avgTps = readOptDouble(obj.value("avgTps"));
    t.p5Tps = readOptDouble(obj.value("p5Tps"));
    t.avgMspt = readOptDouble(obj.value("avgMspt"));
    t.p95Mspt = readOptDouble(obj.value("p95Mspt"));
    t.avgCpu = readOptDouble(obj.value("avgCpu"));
    t.peakCpu = readOptDouble(obj.value("peakCpu"));
    t.avgWorkingSetBytes = readOptUInt64(obj.value("avgWorkingSetBytes"));
    t.peakWorkingSetBytes = readOptUInt64(obj.value("peakWorkingSetBytes"));
    return t;
}
} // namespace

QJsonObject BenchmarkRunReport::toJson() const
{
    QJsonArray trialsArr;
    for (const auto &t : trials)
        trialsArr.append(trialToJson(t));
    return {
        {"schemaVersion", schemaVersion},
        {"role", role},
        {"capturedAt", capturedAt.toString(Qt::ISODateWithMs)},
        {"serverId", serverId},
        {"serverName", serverName},
        {"loader", loader},
        {"runtimeVersion", runtimeVersion},
        {"bedrockVersion", bedrockVersion},
        {"worldName", worldName},
        {"viewDistance", viewDistance},
        {"tickDistance", tickDistance},
        {"maxThreads", maxThreads},
        {"logicalProcessors", int(logicalProcessors)},
        {"workloadNotes", workloadNotes},
        {"disposableServerConfirmed", disposableServerConfirmed},
        {"trials", trialsArr},
        {"aggregate", trialToJson(aggregate)}
    };
}

std::optional<BenchmarkRunReport> BenchmarkRunReport::fromJson(const QJsonObject &obj, QString *error)
{
    if (obj.value("schemaVersion").toInt() != 1 || !obj.value("aggregate").isObject()) {
        if (error) *error = QCoreApplication::translate("BenchmarkCenter", "Invalid or unsupported benchmark report schema.");
        return std::nullopt;
    }
    BenchmarkRunReport r;
    r.schemaVersion = 1;
    r.role = obj.value("role").toString(QStringLiteral("baseline"));
    r.capturedAt = QDateTime::fromString(obj.value("capturedAt").toString(), Qt::ISODateWithMs);
    r.serverId = obj.value("serverId").toString();
    r.serverName = obj.value("serverName").toString();
    r.loader = obj.value("loader").toString();
    r.runtimeVersion = obj.value("runtimeVersion").toString();
    r.bedrockVersion = obj.value("bedrockVersion").toString();
    r.worldName = obj.value("worldName").toString();
    r.viewDistance = obj.value("viewDistance").toInt();
    r.tickDistance = obj.value("tickDistance").toInt();
    r.maxThreads = obj.value("maxThreads").toInt();
    r.logicalProcessors = unsigned(qMax(0, obj.value("logicalProcessors").toInt()));
    r.workloadNotes = obj.value("workloadNotes").toString();
    r.disposableServerConfirmed = obj.value("disposableServerConfirmed").toBool();
    for (const auto &v : obj.value("trials").toArray()) {
        if (v.isObject()) r.trials.append(trialFromJson(v.toObject()));
    }
    r.aggregate = trialFromJson(obj.value("aggregate").toObject());
    return r;
}

BenchmarkRunReport buildReportFromTelemetry(const ServerDefinition &server,
                                            const ServerProperties &properties,
                                            const std::deque<ResourceSample> &osHistory,
                                            const std::deque<ResourceSample> &gameplayHistory,
                                            quint64 sessionId,
                                            const BenchmarkProfile &profile,
                                            const QString &role,
                                            qint64 nowMs,
                                            unsigned logicalProcessors)
{
    BenchmarkRunReport report;
    report.role = role;
    report.capturedAt = QDateTime::currentDateTimeUtc();
    report.serverId = server.id;
    report.serverName = server.name;
    report.loader = !server.leviLamina.isEmpty() ? QStringLiteral("LeviLamina")
        : (!server.endstone.isEmpty() ? QStringLiteral("Endstone") : QStringLiteral("BDS / Custom"));
    report.runtimeVersion = !server.leviLamina.isEmpty() ? server.leviLamina : server.endstone;
    report.bedrockVersion = server.minecraft;
    report.worldName = properties.value(QStringLiteral("level-name"));
    report.viewDistance = properties.value(QStringLiteral("view-distance")).toInt();
    report.tickDistance = properties.value(QStringLiteral("tick-distance")).toInt();
    report.maxThreads = properties.value(QStringLiteral("max-threads")).toInt();
    report.logicalProcessors = logicalProcessors;
    report.workloadNotes = profile.workloadNotes;
    report.disposableServerConfirmed = profile.disposableServerConfirmed;

    const qint64 windowMs = qMax(1, profile.measureSeconds) * 1000LL;
    const qint64 floorMs = nowMs - windowMs;

    QList<double> tpsVals, msptVals, cpuVals;
    QList<quint64> ramVals;
    qint64 minT = -1, maxT = -1;

    for (const auto &s : gameplayHistory) {
        if (s.session != sessionId || s.monotonicMs < floorMs || !s.gameplay) continue;
        minT = minT < 0 ? s.monotonicMs : qMin(minT, s.monotonicMs);
        maxT = qMax(maxT, s.monotonicMs);
        if (s.gameplay->tps) tpsVals.append(*s.gameplay->tps);
        if (s.gameplay->mspt) msptVals.append(*s.gameplay->mspt);
    }

    for (const auto &s : osHistory) {
        if (s.session != sessionId || s.monotonicMs < floorMs) continue;
        minT = minT < 0 ? s.monotonicMs : qMin(minT, s.monotonicMs);
        maxT = qMax(maxT, s.monotonicMs);
        if (s.cpu) cpuVals.append(*s.cpu);
        if (s.process.workingSet) ramVals.append(*s.process.workingSet);
    }

    BenchmarkTrialSummary agg;
    agg.trialIndex = 1;
    agg.sampleCount = qMax(int(msptVals.size()), int(cpuVals.size()));
    agg.durationMs = (minT >= 0 && maxT >= minT) ? (maxT - minT) : 0;

    if (!tpsVals.isEmpty()) {
        double sum = 0.0;
        for (double v : tpsVals) sum += v;
        agg.avgTps = sum / double(tpsVals.size());
        QList<double> sorted = tpsVals;
        std::ranges::sort(sorted);
        agg.p5Tps = sortedPercentile(sorted, 0.05);
    }
    if (!msptVals.isEmpty()) {
        double sum = 0.0;
        for (double v : msptVals) sum += v;
        agg.avgMspt = sum / double(msptVals.size());
        QList<double> sorted = msptVals;
        std::ranges::sort(sorted);
        agg.p95Mspt = sortedPercentile(sorted, 0.95);
    }
    if (!cpuVals.isEmpty()) {
        double sum = 0.0;
        double peak = cpuVals.first();
        for (double v : cpuVals) {
            sum += v;
            peak = qMax(peak, v);
        }
        agg.avgCpu = sum / double(cpuVals.size());
        agg.peakCpu = peak;
    }
    if (!ramVals.isEmpty()) {
        quint64 sum = 0;
        quint64 peak = 0;
        for (quint64 v : ramVals) {
            sum += v;
            peak = qMax(peak, v);
        }
        agg.avgWorkingSetBytes = sum / quint64(ramVals.size());
        agg.peakWorkingSetBytes = peak;
    }

    report.trials.append(agg);
    report.aggregate = agg;
    return report;
}

BenchmarkComparison compareBenchmarkReports(const BenchmarkRunReport &baseline,
                                            const BenchmarkRunReport &candidate)
{
    BenchmarkComparison comp;
    comp.valid = (baseline.aggregate.sampleCount > 0 && candidate.aggregate.sampleCount > 0);
    if (baseline.loader != candidate.loader) {
        comp.attributionWarnings << QCoreApplication::translate("BenchmarkCenter",
            "Server loader changed (%1 → %2); differences may reflect runtime architecture rather than a single plugin.")
            .arg(baseline.loader, candidate.loader);
    }
    if (baseline.runtimeVersion != candidate.runtimeVersion || baseline.bedrockVersion != candidate.bedrockVersion) {
        comp.attributionWarnings << QCoreApplication::translate("BenchmarkCenter",
            "Runtime or Bedrock version changed (%1/%2 → %3/%4); stock upstream changes may account for measured gains.")
            .arg(baseline.runtimeVersion, baseline.bedrockVersion, candidate.runtimeVersion, candidate.bedrockVersion);
    }
    if (baseline.viewDistance != candidate.viewDistance || baseline.tickDistance != candidate.tickDistance
        || baseline.maxThreads != candidate.maxThreads || baseline.worldName != candidate.worldName) {
        comp.attributionWarnings << QCoreApplication::translate("BenchmarkCenter",
            "World or server.properties configuration differs (world/view/tick-distance/max-threads). Do not credit a plugin alone.");
    }
    if (!baseline.disposableServerConfirmed || !candidate.disposableServerConfirmed) {
        comp.attributionWarnings << QCoreApplication::translate("BenchmarkCenter",
            "One or both runs did not confirm disposable-server isolation.");
    }

    QStringList md;
    md << QStringLiteral("# Benchmark Comparison Report");
    md << QStringLiteral("- Baseline: **%1** (%2 %3, BDS %4, %5 samples)")
              .arg(baseline.serverName, baseline.loader, baseline.runtimeVersion, baseline.bedrockVersion)
              .arg(baseline.aggregate.sampleCount);
    md << QStringLiteral("- Candidate: **%1** (%2 %3, BDS %4, %5 samples)")
              .arg(candidate.serverName, candidate.loader, candidate.runtimeVersion, candidate.bedrockVersion)
              .arg(candidate.aggregate.sampleCount);
    md << QString{};
    md << QStringLiteral("| Metric | Baseline | Candidate | Delta |");
    md << QStringLiteral("| --- | --- | --- | --- |");

    if (baseline.aggregate.avgTps && candidate.aggregate.avgTps) {
        comp.tpsDelta = *candidate.aggregate.avgTps - *baseline.aggregate.avgTps;
        md << QStringLiteral("| Avg TPS | %1 | %2 | %3%4 |")
                  .arg(*baseline.aggregate.avgTps, 0, 'f', 2)
                  .arg(*candidate.aggregate.avgTps, 0, 'f', 2)
                  .arg(comp.tpsDelta >= 0 ? QStringLiteral("+") : QString{})
                  .arg(comp.tpsDelta, 0, 'f', 2);
    }
    if (baseline.aggregate.avgMspt && candidate.aggregate.avgMspt) {
        comp.msptDeltaMs = *candidate.aggregate.avgMspt - *baseline.aggregate.avgMspt;
        comp.msptDeltaPercent = *baseline.aggregate.avgMspt > 0.0
            ? (comp.msptDeltaMs / *baseline.aggregate.avgMspt) * 100.0 : 0.0;
        md << QStringLiteral("| Avg MSPT | %1 ms | %2 ms | %3%4 ms (%5%) |")
                  .arg(*baseline.aggregate.avgMspt, 0, 'f', 2)
                  .arg(*candidate.aggregate.avgMspt, 0, 'f', 2)
                  .arg(comp.msptDeltaMs >= 0 ? QStringLiteral("+") : QString{})
                  .arg(comp.msptDeltaMs, 0, 'f', 2)
                  .arg(comp.msptDeltaPercent, 0, 'f', 1);
    }
    if (baseline.aggregate.avgCpu && candidate.aggregate.avgCpu) {
        comp.cpuDelta = *candidate.aggregate.avgCpu - *baseline.aggregate.avgCpu;
        md << QStringLiteral("| Avg CPU | %1% | %2% | %3%4% |")
                  .arg(*baseline.aggregate.avgCpu, 0, 'f', 1)
                  .arg(*candidate.aggregate.avgCpu, 0, 'f', 1)
                  .arg(comp.cpuDelta >= 0 ? QStringLiteral("+") : QString{})
                  .arg(comp.cpuDelta, 0, 'f', 1);
    }
    if (baseline.aggregate.avgWorkingSetBytes && candidate.aggregate.avgWorkingSetBytes) {
        const double bMib = double(*baseline.aggregate.avgWorkingSetBytes) / 1048576.0;
        const double cMib = double(*candidate.aggregate.avgWorkingSetBytes) / 1048576.0;
        comp.ramDeltaMiB = cMib - bMib;
        md << QStringLiteral("| Avg RAM | %1 MiB | %2 MiB | %3%4 MiB |")
                  .arg(bMib, 0, 'f', 1)
                  .arg(cMib, 0, 'f', 1)
                  .arg(comp.ramDeltaMiB >= 0 ? QStringLiteral("+") : QString{})
                  .arg(comp.ramDeltaMiB, 0, 'f', 1);
    }
    if (!comp.attributionWarnings.isEmpty()) {
        md << QString{} << QStringLiteral("## Attribution & Controls Notice");
        for (const QString &w : comp.attributionWarnings)
            md << QStringLiteral("- ") + w;
    }
    comp.summaryMarkdown = md.join('\n');
    return comp;
}

bool saveBenchmarkReport(const QString &filePath, const BenchmarkRunReport &report, QString *error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray payload = QJsonDocument(report.toJson()).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}

std::optional<BenchmarkRunReport> loadBenchmarkReport(const QString &filePath, QString *error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return std::nullopt;
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = pe.errorString();
        return std::nullopt;
    }
    return BenchmarkRunReport::fromJson(doc.object(), error);
}

} // namespace benchmark
