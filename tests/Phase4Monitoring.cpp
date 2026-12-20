#include "monitoring/MonitoringService.hpp"
#include "TelemetryCadence.hpp"
#include "server/ServerManager.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/PerformanceGraph.hpp"
#include "ui/components/Sidebar.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/pages/ServerPerformance.hpp"

#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QUdpSocket>
#include <QWindow>
#include <algorithm>
#include <cstdio>

namespace {
bool until(const std::function<bool()> &condition, int timeout = 6000)
{
    const QDeadlineTimer deadline(timeout);
    while (!condition() && !deadline.hasExpired()) {
        QEventLoop loop;
        QTimer::singleShot(20, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return condition();
}

int fail(const char *message)
{
    std::fprintf(stderr, "Phase 4: %s\n", message);
    return 1;
}

class PaintProbe final : public QObject {
public:
    int events = 0;
    QList<double> intervals;
    QElapsedTimer clock;
    qint64 previous = 0;

    bool eventFilter(QObject *target, QEvent *event) override
    {
        if (event->type() == QEvent::Paint) {
            const auto stamp = clock.nsecsElapsed();
            if (events)
                intervals.append((stamp - previous) / 1e6);
            previous = stamp;
            ++events;
        }
        return QObject::eventFilter(target, event);
    }

    void report(const char *name)
    {
        if (intervals.isEmpty()) return;
        std::ranges::sort(intervals);
        double total = 0;
        int delayed = 0;
        for (const double ms : intervals) {
            total += ms;
            if (ms > 25.0) ++delayed;
        }
        std::fprintf(stderr,
            "%s: %d paints; %.1f paints/s over first-to-last interval; median %.2f ms, p95 %.2f ms,"
            " max %.2f ms; %d gaps >25 ms (includes idle gaps)\n",
            name, events, intervals.size() * 1000 / total, intervals[intervals.size() / 2],
            intervals[(intervals.size() - 1) * 95 / 100], intervals.back(), delayed);
    }
};
}

int runPhase4Monitoring(const QString &fixture, bool soak, bool cadenceOnly)
{
    using Change = AlertLatch::Change;
    if (processCpu({}, 100, 1000, 4) || processCpu(5, 4, 1000, 4) || processCpu(1, 5, 0, 4)
        || processCpu(0, 10000000, 1000, 4) != 25 || processCpu(0, 10000000, 2000, 4) != 12.5)
        return fail("CPU rate, warm-up, rollback, or variable intervals");
    AlertLatch latch;
    if (latch.update(0, true, false, 500, 10000) != Change::None
        || latch.update(500, true, false, 500, 10000) != Change::Raised
        || latch.update(750, false, false, 500, 10000) != Change::None
        || latch.update(1000, false, true, 500, 10000) != Change::Recovered
        || latch.update(1250, true, false, 500, 10000) != Change::None
        || latch.update(1750, true, false, 500, 10000) != Change::QuietlyRaised)
        return fail("alert duration, hysteresis, recovery, or cooldown");
    SessionStatistics stats;
    ResourceSample controlled;
    controlled.cpu = 25;
    controlled.process.workingSet = 200;
    controlled.process.privateCommit = 300;
    stats.add(controlled, 1);
    controlled.cpu = 50;
    controlled.process.workingSet = 400;
    stats.add(controlled, 3);
    stats.add({}, 3);
    if (stats.cpuSum / stats.cpuWeight != 43.75 || stats.memorySum / stats.memoryWeight != 350
        || stats.valid != 2 || stats.unavailable != 1 || stats.peakWorkingSet != 400)
        return fail("weighted session statistics");

    QTemporaryDir folder;
    if (!folder.isValid()) return fail("temporary test directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
    auto prefs = MonitoringPreferences::load();
    if (prefs.interval != 250) return fail("fresh resource cadence did not default to 250 ms");
    prefs.interval = 500;
    prefs.range = 300;
    prefs.diagnostics = true;
    prefs.limits.enabled = false;
    prefs.enabled = false;
    prefs.save();
    if (MonitoringPreferences::load().interval != 500 || MonitoringPreferences::load().range != 300
        || MonitoringPreferences::load().enabled)
        return fail("settings round trip");
    ServerManager manager(folder.filePath("state"));
    MonitoringService monitor(manager);
    QList<ServerProcess *> servers;
    const int serverCount = cadenceOnly ? 1 : 5;
    int port = 28000;
    for (int i = 0; i < serverCount; ++i) {
        ServerDefinition config;
        config.name = QString("Resource fixture %1").arg(i + 1);
        config.directory = folder.filePath(QString("fixture-%1").arg(i));
        QDir().mkpath(config.directory);
        config.executable = fixture;
        for (; port < 30000; port += 2) {
            QUdpSocket ipv4, ipv6;
            QTcpServer netherNet;
            if (ipv4.bind(QHostAddress::AnyIPv4, quint16(port), QUdpSocket::DontShareAddress)
                && ipv6.bind(QHostAddress::AnyIPv6, quint16(port + 1), QUdpSocket::DontShareAddress)
                && netherNet.listen(QHostAddress::AnyIPv4, quint16(port)))
                break;
        }
        if (port == 30000) return fail("no free fixture port pair");
        config.port = port;
        config.ipv6Port = port + 1;
        port += 2;
        config.autoRestart = true;
        config.restartSeconds = 1;
        config.restartLimit = 1;
        if (!manager.store(config).isEmpty()) return fail("cannot register fixture");
        servers.append(manager.active());
    }
    auto *first = servers.front();
    const auto id = first->definition().id;
    ResourceLimits override;
    override.memoryMiB = 512;
    override.freeGiB = override.hostFreeMiB = 0;
    override.seconds = 1;
    MonitoringPreferences::saveOverride(id, override);
    if (MonitoringPreferences::overrideFor(id).value_or(ResourceLimits{}).memoryMiB != 512)
        return fail("per-server alerts did not persist");
    first->start();
    using State = ServerProcess::State;
    if (!until([&] { return first->state() == State::Online; })) return fail("first fixture did not start");
    const auto data = [&] { return monitor.data(id); };
    const auto samplesAfter = [&](qint64 time) {
        const auto *state = data();
        return state ? std::ranges::count_if(state->history, [time](const auto &sample) {
            return sample.monotonicMs > time && sample.process.workingSet.has_value();
        }) : 0;
    };
    if (cadenceOnly) {
        prefs.enabled = true;
        for (const int interval : telemetry::intervalsMs) {
            prefs.interval = interval;
            prefs.save();
            monitor.reload();
            const auto start = monitor.now();
            const auto before = readManagerResources();
            until([] { return false; }, qMax(3100, 2 * interval + 400));
            const auto elapsed = monitor.now() - start;
            const auto after = readManagerResources();
            const auto readings = samplesAfter(start);
            if (readings == 0)
                return fail("monitoring benchmark did not capture resource readings");
            const auto cpu = processCpu(before.cpuTicks, after.cpuTicks, elapsed, 1);
            std::fprintf(stderr, "Resource cadence %d ms: %lld actual samples in %lld ms, "
                "Manager CPU %s of one logical core, working set %s\n",
                interval, static_cast<long long>(readings), static_cast<long long>(elapsed),
                qPrintable(formatPercent(cpu)), qPrintable(formatBytes(after.workingSet)));
        }
        first->stop();
        return until([&] { return first->state() == State::Offline; }) ? 0 : fail("cadence fixture did not stop");
    }
    const auto cost = [&](bool enabled) {
        prefs.enabled = enabled;
        prefs.save();
        monitor.reload();
        QElapsedTimer timer;
        timer.start();
        const auto before = readManagerResources();
        until([] { return false; }, 3100);
        const auto after = readManagerResources();
        return std::pair(processCpu(before.cpuTicks, after.cpuTicks, timer.elapsed(), readHostResources().processors),
                         after.workingSet);
    };
    const auto [disabledCpu, disabledMemory] = cost(false);
    const auto [enabledCpu, enabledMemory] = cost(true);
    std::fprintf(stderr, "One idle server (3.1 s each): manager CPU %s → %s, working set %s → %s\n",
        qPrintable(formatPercent(disabledCpu)), qPrintable(formatPercent(enabledCpu)),
        qPrintable(formatBytes(disabledMemory)), qPrintable(formatBytes(enabledMemory)));
    if (data() && data()->latest()) {
        const auto &p = data()->latest()->process;
        std::fprintf(stderr, "Fixture launcher: %u job members, %s working set, %s private commit, %s CPU\n",
            p.processCount.value_or(0), qPrintable(formatBytes(p.workingSet)), qPrintable(formatBytes(p.privateCommit)),
            qPrintable(formatPercent(data()->latest()->cpu)));
    }
    if (!data() || !data()->latest() || data()->latest()->process.processCount.value_or(0) < 1
        || !data()->latest()->process.workingSet || !monitor.host().available)
        return fail("launcher, memory, or host resources were unavailable");
    {
        ServerPerformance performance(manager, monitor);
        performance.show();
        auto *pause = performance.findChild<QPushButton *>("pausePerformanceCharts");
        if (!pause) return fail("performance display pause control missing");
        pause->click();
        const auto pausedAt = monitor.now();
        if (!pause->isChecked() || !until([&] { return samplesAfter(pausedAt) >= 2; }, 2500))
            return fail("pausing charts interrupted actual resource sampling");
        pause->click();
        if (pause->isChecked()) return fail("performance display did not resume");
    }
    prefs.interval = 50;
    prefs.save();
    const auto fastStart = monitor.now();
    monitor.reload();
    if (monitor.preferences().interval != 50 || !until([&] { return samplesAfter(fastStart) >= 6; }, 1500))
        return fail("50 ms resource sampling did not deliver real process readings");
    monitor.setWindowMinimized(true);
    const auto minimizedAt = monitor.now();
    until([] { return false; }, 350);
    if (samplesAfter(minimizedAt) > 2)
        return fail("resource sampler did not slow down while minimized");
    prefs.interval = 500;
    prefs.save();
    monitor.reload();
    monitor.setWindowMinimized(false);
    const auto launcherMemory = *data()->latest()->process.workingSet;
    const auto launcherCount = *data()->latest()->process.processCount;
    override.memoryMiB = int(launcherMemory / (1024 * 1024)) + 16;
    MonitoringPreferences::saveOverride(id, override);
    monitor.reload();
    auto originalJob = first->resourceQuery();
    const auto launcherCommit = data()->latest()->process.privateCommit;
#ifdef Q_OS_WIN
    if (!launcherCommit) return fail("launcher private commit was unavailable");
#else
    if (launcherCommit) return fail("unsupported launcher private commit was reported");
#endif
    int warnings = 0;
    QObject::connect(&monitor, &MonitoringService::advisory, &monitor, [&](const QString &) { ++warnings; });
    if (!first->submitCommand("spawn-child") || !until([&] {
        const auto &p = data()->latest()->process;
        return p.processCount >= launcherCount + 1 && p.workingSet > launcherMemory + 16 * 1024 * 1024
#ifdef Q_OS_WIN
            && p.privateCommit > *launcherCommit + 16 * 1024 * 1024
#else
            && !p.privateCommit
#endif
            && data()->latest()->cpu > 0.0 && warnings > 0;
    }, 10000))
        return fail("child CPU, memory, or sustained alert");
    if (!first->submitCommand("kill-child") || !until([&] {
        return data()->latest()->process.processCount == launcherCount && !data()->pressure();
    }))
        return fail("child exit or alert recovery");

    const auto world = folder.filePath("fixture-0/worlds/world.dat");
    QDir().mkpath(QFileInfo(world).absolutePath());
    QFile worldFile(world);
    if (!worldFile.open(QIODevice::WriteOnly) || worldFile.write(QByteArray(8192, 'w')) != 8192)
        return fail("disk test file");
    worldFile.close();
    const auto external = folder.filePath("external");
    QDir().mkpath(external);
    QFile externalFile(external + "/exclude.dat");
    if (!externalFile.open(QIODevice::WriteOnly) || !externalFile.resize(65536))
        return fail("external test file");
    externalFile.close();
#ifdef Q_OS_WIN
    const auto junction = QFileInfo(world).absolutePath() + "/external";
    QProcess mklink;
    mklink.setProgram(qEnvironmentVariable("ComSpec", "cmd.exe"));
    mklink.setNativeArguments(QString("/d /c mklink /J \"%1\" \"%2\"")
        .arg(QDir::toNativeSeparators(junction), QDir::toNativeSeparators(external)));
    mklink.setProcessChannelMode(QProcess::MergedChannels);
    mklink.start();
    if (!mklink.waitForFinished(5000) || mklink.exitCode() != 0)
        std::fprintf(stderr, "Junction case skipped: %s %s\n", qPrintable(mklink.errorString()),
            mklink.readAll().constData());
#endif
    monitor.refreshDisk(id);
    if (!until([&] { return data()->disk.worlds == 8192 && data()->disk.total >= 8192 && data()->disk.available; }))
        return fail("asynchronous storage totals or junction exclusion");

    prefs.animationDiagnostics = true;
    prefs.save();
    monitor.reload();
    QWidget window;
    window.setWindowFlag(Qt::WindowStaysOnTopHint);
    auto *layout = new QHBoxLayout(&window);
    auto *sidebar = new Sidebar;
    auto *dashboard = new Dashboard(monitor);
    layout->addWidget(sidebar);
    layout->addWidget(dashboard, 1);
    dashboard->setServer(first);
    window.resize(1240, 760);
    window.show();
    window.raise();
    window.activateWindow();
    auto *range = dashboard->findChild<QComboBox *>("dashboardRange");
    auto *metric = dashboard->findChild<QComboBox *>("dashboardMetric");
    PerformanceGraph *graph = nullptr;
    for (auto *child : dashboard->findChildren<QWidget *>())
        if (auto *candidate = dynamic_cast<PerformanceGraph *>(child)) graph = candidate;
    if (!graph || !range || !metric || range->currentData().toInt() != 300)
        return fail("dashboard graph controls or default range");
    QWidget transitionWindow;
    transitionWindow.setWindowFlag(Qt::WindowStaysOnTopHint);
    transitionWindow.resize(620, 380);
    PageTransition page(&transitionWindow);
    for (const int count : {1, 3, 5}) {
        for (int i = 1; i < count; ++i)
            if (servers[i]->canStart()) servers[i]->start();
        if (!until([&] {
            for (int i = 0; i < count; ++i) {
                const auto *state = monitor.data(servers[i]->definition().id);
                if (!state || !state->latest() || state->latest()->serverId != servers[i]->definition().id
                    || !state->latest()->cpu || state->latest()->process.processCount.value_or(0) < 1) return false;
            }
            return monitor.diagnostics().servers == count;
        }, 12000)) {
            std::fprintf(stderr, "Expected %d simultaneous fixtures, sampler observed %d\n",
                         count, int(monitor.diagnostics().servers));
            for (int i = 0; i < count; ++i) {
                const auto *server = servers[i];
                const auto *state = monitor.data(server->definition().id);
                const auto *sample = state ? state->latest() : nullptr;
                std::fprintf(stderr, "Fixture %d state=%d detail=%s sampledProcessCount=%u sampledCpu=%s\n",
                    i + 1, int(server->state()), qPrintable(server->detail()),
                    sample ? sample->process.processCount.value_or(0) : 0,
                    sample ? qPrintable(formatPercent(sample->cpu)) : "N/A");
            }
            return fail("independent simultaneous server samples");
        }
        PaintProbe graphProbe, sidebarProbe, pageProbe;
        graphProbe.clock.start();
        sidebarProbe.clock.start();
        pageProbe.clock.start();
        graph->installEventFilter(&graphProbe);
        sidebar->installEventFilter(&sidebarProbe);
        page.installEventFilter(&pageProbe);
        const auto snapshot = dashboard->grab().scaled(transitionWindow.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (count == 5) first->submitCommand("surge 65000");
        QList<double> workerTimes;
        const auto sampleConnection = QObject::connect(&monitor, &MonitoringService::sampled, &window,
            [&] { workerTimes.append(monitor.diagnostics().workerMs); });
        QElapsedTimer benchmark;
        benchmark.start();
        for (int i = 0; i < 10; ++i) {
            dashboard->setServer(servers[i % count]);
            dashboard->setAppearance(Theme::make(i == 4 || i == 5), true);
            range->setCurrentIndex(i % range->count());
            metric->setCurrentIndex(i % 5);
            sidebar->select(i % 2 ? Page::Dashboard : Page::Console);
            sidebar->setExpanded(i % 2);
            window.resize(i % 2 ? 1240 : 1280, 760);
            until([&] { return benchmark.elapsed() >= (i + 1) * 230; }, 500);
        }
        QObject::disconnect(sampleConnection);
        const auto elapsed = benchmark.elapsed();
        graph->removeEventFilter(&graphProbe);
        sidebar->removeEventFilter(&sidebarProbe);
        window.hide();
        transitionWindow.show();
        pageProbe.clock.restart();
        benchmark.restart();
        for (int i = 0; i < 10; ++i) {
            page.play(snapshot, 1);
            until([&] { return benchmark.elapsed() >= (i + 1) * 230; }, 500);
        }
        page.removeEventFilter(&pageProbe);
        transitionWindow.hide();
        window.show();
        window.raise();
        window.activateWindow();
        std::ranges::sort(workerTimes);
        std::fprintf(stderr, "%d servers, %lld ms: worker median %.3f ms, max %.3f ms; longest GUI timer interval %lld ms\n",
            count, static_cast<long long>(elapsed), workerTimes.isEmpty() ? 0 : workerTimes[workerTimes.size() / 2],
            workerTimes.isEmpty() ? 0 : workerTimes.back(),
            static_cast<long long>(monitor.diagnostics().longestGuiIntervalMs));
        graphProbe.report("Graph");
        sidebarProbe.report("Sidebar");
        pageProbe.report("Page transition");
        if (graphProbe.events < 10 || pageProbe.events < 10 || workerTimes.isEmpty()) {
            std::fprintf(stderr, "Exposure %d, graph visible %d; paints graph %d, sidebar %d, page %d; %lld batches\n",
                window.windowHandle() && window.windowHandle()->isExposed(), graph->isVisible(), graphProbe.events,
                sidebarProbe.events, pageProbe.events, static_cast<long long>(workerTimes.size()));
            return fail("no measurable dashboard paints, page transitions, or worker samples");
        }
    }
    dashboard->setServer(first);
    metric->setCurrentIndex(2);
    if (graph->memoryScale() <= 1024 || first->captureDrops() || first->diskStatus().dropped)
        return fail("memory scale or console reliability during the dashboard workload");
    const auto session = first->session();
    if (!first->submitCommand("crash") || !until([&] {
        return first->state() == State::Online && first->session() > session && data()->session == first->session();
    }, 12000))
        return fail("automatic restart did not start a new resource session");
    if (first->automaticRestarts() != 1 || originalJob.read().processCount != 0
        || data()->history.front().session != session || data()->latest()->session == session
        || data()->stats.peakProcesses != data()->latest()->process.processCount)
        return fail("previous job ticket or resource session leaked across a restart");
    window.hide();
    if (soak) {
        prefs.retentionMinutes = 1;
        prefs.save();
        monitor.reload();
        const auto previous = data()->history.front().monotonicMs;
        until([] { return false; }, 61000);
        const auto memoryBefore = readManagerResources().workingSet;
        const auto historyBefore = monitor.diagnostics().historyBytes;
        until([] { return false; }, 15000);
        const auto memoryAfter = readManagerResources().workingSet;
        const auto historyAfter = monitor.diagnostics().historyBytes;
        std::fprintf(stderr, "Five servers, 76 s, rolling one-minute retention: history %lld → %lld bytes, "
            "working set %s → %s in the final 15 s\n",
            static_cast<long long>(historyBefore), static_cast<long long>(historyAfter),
            qPrintable(formatBytes(memoryBefore)), qPrintable(formatBytes(memoryAfter)));
        if (data()->history.front().monotonicMs <= previous || data()->history.size() > 125
            || data()->history.size() < 100 || monitor.diagnostics().servers != 5)
            return fail("bounded history at steady state");
    }
    const auto hidden = graph->paintCount();
    monitor.refreshDisk(id);
    prefs.enabled = false;
    prefs.save();
    monitor.reload();
    if (!until([&] { return !monitor.scanning(id); }) || graph->paintCount() != hidden)
        return fail("scan cancellation or hidden dashboard paint");
    for (auto *server : servers) server->stop();
    if (!until([&] { return std::ranges::none_of(servers, [](auto *server) { return server->running(); }); }))
        return fail("fixture shutdown");
    return 0;
}
