#include "monitoring/LagIncidents.hpp"
#include "monitoring/MonitoringService.hpp"
#include "platform/MulticoreMonitor.hpp"
#include "server/ServerManager.hpp"
#include "services/BenchmarkCenter.hpp"
#include "ui/components/PerformanceGraph.hpp"
#include "ui/pages/PerformanceWorkspace.hpp"

#include <QApplication>
#include <QFile>
#include <QPushButton>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <deque>

namespace {
int failPerf(const QString &reason)
{
    std::fprintf(stderr, "Phase14Performance FAILED: %s\n", qPrintable(reason));
    return 1;
}
} // namespace

int runPhase14Performance()
{
    // 1. Hardware topology and non-fabricated baseline utilization
    const auto topo = platform::queryHostTopology();
    if (topo.physicalCores == 0 || topo.logicalProcessors < topo.physicalCores
        || topo.numaNodes == 0 || topo.processorGroups == 0
        || topo.cores.size() != int(topo.logicalProcessors)) {
        return failPerf("queryHostTopology returned invalid processor topology counts");
    }

    const auto snap0 = platform::readCoreTicksSnapshot(100);
    const auto emptyBaseline = platform::computeCoreUtilization({}, snap0, std::nullopt, 0, topo);
    if (!emptyBaseline.perCorePercent.isEmpty() || emptyBaseline.hostTotalPercent.has_value())
        return failPerf("First baseline snapshot fabricated per-core or host CPU utilization");

    QThread::msleep(60);
    const auto snap1 = platform::readCoreTicksSnapshot(160);
    const auto deltaSample = platform::computeCoreUtilization(snap0, snap1, 12.5, QCoreApplication::applicationPid(), topo);
    if (snap1.idleTicks.size() > 0 && deltaSample.perCorePercent.size() != snap1.idleTicks.size())
        return failPerf("Delta core count mismatch against OS snapshot");
    for (double pct : deltaSample.perCorePercent) {
        if (pct < 0.0 || pct > 100.0)
            return failPerf(QStringLiteral("Per-core utilization out of [0,100] bounds: %1").arg(pct));
    }
    if (!deltaSample.serverThreadCount || *deltaSample.serverThreadCount <= 0)
        return failPerf("Current PID thread count was not measured");

    // 2. Affinity validation without artificial 3-core limit
    QList<int> allCores;
    for (unsigned i = 0; i < topo.logicalProcessors; ++i)
        allCores << int(i);
    QString affErr;
    if (!platform::validateAffinitySelection(allCores, topo, &affErr))
        return failPerf("Affinity validation rejected full host logical core list: " + affErr);
    if (platform::validateAffinitySelection({-1}, topo, &affErr)
        || platform::validateAffinitySelection({int(topo.logicalProcessors)}, topo, &affErr)) {
        return failPerf("Affinity validation accepted out-of-range core index");
    }
    if (platform::applyServerAffinityAndPriority(0, allCores, platform::ProcessPriority::Normal).isEmpty())
        return failPerf("applyServerAffinityAndPriority must fail when pid <= 0");

    // 3. Bounded lag incidents (200-entry ring) & honest engine stages
    std::deque<monitoring::LagIncident> ring;
    for (int i = 0; i < 250; ++i) {
        monitoring::LagIncident inc;
        inc.timestamp = QDateTime::currentDateTimeUtc();
        inc.monotonicMs = i * 1000LL;
        inc.category = QStringLiteral("Tick lag");
        inc.summary = QStringLiteral("Spike %1").arg(i);
        monitoring::appendBoundedIncident(ring, std::move(inc));
    }
    if (ring.size() != monitoring::maxLagIncidentsPerServer || ring.front().monotonicMs != 50000)
        return failPerf("LagIncident ring buffer failed 200-entry FIFO bound check");

    const auto offlineStages = monitoring::inspectEngineStageAvailability(false, false, false, std::nullopt, std::nullopt, 5.0);
    bool sawMainOffline = false, sawEntityUnavailable = false;
    for (const auto &st : offlineStages) {
        if (st.stage.contains("Main server tick") && !st.available) sawMainOffline = true;
        if (st.stage.contains("Entity") && !st.available) sawEntityUnavailable = true;
    }
    if (!sawMainOffline || !sawEntityUnavailable)
        return failPerf("Engine stage availability misreported unavailable tick or entity instrumentation");

    // 4. PerformanceGraph real markers, zoom & CSV export
    QTemporaryDir tmp;
    if (!tmp.isValid()) return failPerf("Could not create temp dir");

    std::deque<ResourceSample> samples;
    const QDateTime t0 = QDateTime::currentDateTimeUtc();
    for (int i = 0; i < 10; ++i) {
        ResourceSample s;
        s.serverId = QStringLiteral("srv1");
        s.session = 1;
        s.monotonicMs = (i + 1) * 1000LL;
        s.time = t0.addMSecs(s.monotonicMs);
        s.cpu = 15.0 + i;
        s.process.workingSet = 128ULL * 1048576ULL + quint64(i) * 1048576ULL;
        auto gp = std::make_shared<GameplayCounters>();
        gp->tps = 20.0 - (i == 5 ? 3.5 : 0.1);
        gp->mspt = 12.0 + (i == 5 ? 38.0 : double(i));
        s.gameplay = gp;
        samples.push_back(std::move(s));
    }
    PerformanceGraph graph;
    graph.resize(640, 240);
    graph.setSamples(samples, 10000, 60, 1000, PerformanceGraph::Metric::Mspt, false, false);
    graph.setLagMarkers({6000});
    const QString csvPath = tmp.filePath("telemetry.csv");
    QString csvErr;
    if (!graph.exportCsv(csvPath, &csvErr))
        return failPerf("PerformanceGraph::exportCsv failed: " + csvErr);
    QFile csvFile(csvPath);
    if (!csvFile.open(QIODevice::ReadOnly)) return failPerf("Could not open exported CSV");
    const auto lines = QString::fromUtf8(csvFile.readAll()).trimmed().split('\n');
    if (lines.size() != 11)
        return failPerf(QStringLiteral("CSV expected 1 header + 10 real sample rows, got %1").arg(lines.size()));

    // 5. BenchmarkCenter JSON persistence, deltas & attribution guard
    ServerDefinition def;
    def.id = QStringLiteral("srv1");
    def.name = QStringLiteral("BenchmarkFixture");
    def.endstone = QStringLiteral("0.11.0");
    def.minecraft = QStringLiteral("1.26.70.3");
    ServerProperties props{{"level-name", "world"}, {"view-distance", "12"}, {"tick-distance", "4"}, {"max-threads", "8"}};

    benchmark::BenchmarkProfile prof;
    prof.workloadNotes = QStringLiteral("Deterministic fixture");
    prof.measureSeconds = 60;
    prof.disposableServerConfirmed = true;
    const auto baseRep = benchmark::buildReportFromTelemetry(def, props, samples, samples, 1, prof, "baseline", 10000, topo.logicalProcessors);
    if (baseRep.aggregate.sampleCount != 10 || !baseRep.aggregate.avgMspt || !baseRep.aggregate.p95Mspt)
        return failPerf("BenchmarkCenter failed to aggregate telemetry stats");

    const QString jsonPath = tmp.filePath("bench.json");
    QString ioErr;
    if (!benchmark::saveBenchmarkReport(jsonPath, baseRep, &ioErr))
        return failPerf("saveBenchmarkReport failed: " + ioErr);
    const auto loaded = benchmark::loadBenchmarkReport(jsonPath, &ioErr);
    if (!loaded || loaded->aggregate.sampleCount != 10 || loaded->runtimeVersion != "0.11.0")
        return failPerf("loadBenchmarkReport roundtrip mismatch: " + ioErr);

    const auto sameCmp = benchmark::compareBenchmarkReports(baseRep, *loaded);
    if (!sameCmp.valid || !sameCmp.attributionWarnings.isEmpty())
        return failPerf("Identical baseline/candidate produced unexpected attribution warnings");

    auto modRep = *loaded;
    modRep.role = QStringLiteral("candidate");
    modRep.viewDistance = 8;
    modRep.disposableServerConfirmed = false;
    const auto diffCmp = benchmark::compareBenchmarkReports(baseRep, modRep);
    if (diffCmp.attributionWarnings.size() < 2)
        return failPerf("compareBenchmarkReports failed to warn when viewDistance and disposable flag changed");

    // 6. PerformanceWorkspace hidden-page multicore timer verification
    ServerManager mgr(tmp.path());
    MonitoringService mon(mgr);
    PerformanceWorkspace ws(mgr, mon);
    if (ws.currentSection() != "overview" || ws.multicoreTimerActiveForTesting())
        return failPerf("PerformanceWorkspace initial state or hidden multicore timer incorrect");

    ws.resize(1100, 760);
    ws.show();
    QApplication::processEvents();
    if (!ws.multicoreTimerActiveForTesting())
        return failPerf("Multicore timer failed to start when overview section became visible");
    ws.openSection("optimization");
    QApplication::processEvents();
    if (ws.multicoreTimerActiveForTesting())
        return failPerf("Multicore timer kept running while on optimization section");
    ws.openSection("overview");
    QApplication::processEvents();
    if (!ws.multicoreTimerActiveForTesting())
        return failPerf("Multicore timer failed to restart when overview section became visible");
    ws.openSection("tuning");
    QApplication::processEvents();
    if (ws.multicoreTimerActiveForTesting())
        return failPerf("Multicore timer kept running after leaving multicore section");
    ws.hide();
    QApplication::processEvents();

    std::fprintf(stderr, "Phase14Performance PASSED (topology=%uP/%uL, incident cap=%zu, graph csv=%lld rows, benchmark roundtrip & hidden multicore timer checks passed).\n",
                 topo.physicalCores, topo.logicalProcessors, ring.size(), static_cast<long long>(lines.size() - 1));
    return 0;
}
