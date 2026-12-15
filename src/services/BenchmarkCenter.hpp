#pragma once

#include "monitoring/MonitoringService.hpp"
#include "server/ServerDefinition.hpp"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <deque>
#include <optional>

namespace benchmark {

struct BenchmarkProfile {
    QString label;
    QString workloadNotes;
    int warmupSeconds = 5;
    int measureSeconds = 30;
    int trials = 1;
    bool disposableServerConfirmed = false;
};

struct BenchmarkTrialSummary {
    int trialIndex = 1;
    int sampleCount = 0;
    qint64 durationMs = 0;
    std::optional<double> avgTps;
    std::optional<double> p5Tps;
    std::optional<double> avgMspt;
    std::optional<double> p95Mspt;
    std::optional<double> avgCpu;
    std::optional<double> peakCpu;
    std::optional<quint64> avgWorkingSetBytes;
    std::optional<quint64> peakWorkingSetBytes;
};

struct BenchmarkRunReport {
    int schemaVersion = 1;
    QString role = QStringLiteral("baseline");
    QDateTime capturedAt;
    QString serverId;
    QString serverName;
    QString loader = QStringLiteral("Endstone");
    QString runtimeVersion;
    QString bedrockVersion;
    QString worldName;
    int viewDistance = 0;
    int tickDistance = 0;
    int maxThreads = 0;
    unsigned logicalProcessors = 0;
    QString workloadNotes;
    bool disposableServerConfirmed = false;
    QList<BenchmarkTrialSummary> trials;
    BenchmarkTrialSummary aggregate;

    QJsonObject toJson() const;
    static std::optional<BenchmarkRunReport> fromJson(const QJsonObject &obj, QString *error = nullptr);
};

struct BenchmarkComparison {
    bool valid = false;
    QString summaryMarkdown;
    QStringList attributionWarnings;
    double msptDeltaMs = 0.0;
    double msptDeltaPercent = 0.0;
    double tpsDelta = 0.0;
    double cpuDelta = 0.0;
    double ramDeltaMiB = 0.0;
};

BenchmarkRunReport buildReportFromTelemetry(const ServerDefinition &server,
                                            const ServerProperties &properties,
                                            const std::deque<ResourceSample> &osHistory,
                                            const std::deque<ResourceSample> &gameplayHistory,
                                            quint64 sessionId,
                                            const BenchmarkProfile &profile,
                                            const QString &role,
                                            qint64 nowMs,
                                            unsigned logicalProcessors);

BenchmarkComparison compareBenchmarkReports(const BenchmarkRunReport &baseline,
                                            const BenchmarkRunReport &candidate);

bool saveBenchmarkReport(const QString &filePath, const BenchmarkRunReport &report, QString *error = nullptr);
std::optional<BenchmarkRunReport> loadBenchmarkReport(const QString &filePath, QString *error = nullptr);

} // namespace benchmark
