#include "server/ServerManager.hpp"
#include "monitoring/MonitoringService.hpp"
#include "services/ServerInstaller.hpp"
#include "services/CompanionInstaller.hpp"
#include "ui/pages/ConsolePage.hpp"
#include "ui/pages/Dashboard.hpp"

#include <QDeadlineTimer>
#include <QCryptographicHash>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QJsonDocument>
#include <QLabel>
#include <QListView>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QToolButton>
#include <QSettings>
#include <cstdio>

namespace {
using State = ServerProcess::State;

bool until(const std::function<bool()> &condition, int milliseconds = 6000)
{
    const QDeadlineTimer deadline(milliseconds);
    while (!condition() && !deadline.hasExpired()) {
        QEventLoop loop;
        QTimer::singleShot(20, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return condition();
}

int failure(const char *message)
{
    std::fprintf(stderr, "%s\n", message);
    return 1;
}

ServerDefinition makeServer(const QString &folder, const QString &exe, int port, QStringList arguments = {})
{
    QDir().mkpath(folder);
    ServerDefinition config;
    config.directory = folder;
    config.name = QFileInfo(folder).fileName();
    config.executable = exe;
    config.arguments = std::move(arguments);
    config.port = port;
    config.ipv6Port = port + 1;
    config.startupSeconds = 5;
    config.shutdownSeconds = 1;
    return config;
}

bool containsLog(const ServerProcess &server, const QString &text)
{
    for (const auto &entry : server.logs())
        if (entry->message.contains(text))
            return true;
    return false;
}
}

int runPhase2Integration(const QString &fixture)
{
    QTemporaryDir dir;
    if (!dir.isValid())
        return failure("Cannot create test directory.");
    const auto storage = dir.filePath("registry");
    QString selected;
    {
        ServerManager manager(storage);
        auto config = makeServer(dir.filePath("World with spaces"), fixture, 43810, {"prompt"});
        config.autoRestart = true;
        config.restartSeconds = 1;
        config.restartLimit = 1;
        const ServerProperties props{{"server-port","43810"}, {"server-portv6","43811"}, {"target-unknown","keep"}};
        if (!writeServerProperties(config.directory, props).isEmpty()
            || !writeServerProperties(config.directory, {{"server-name", "Integration"}}).isEmpty()
            || readServerProperties(config.directory).value("target-unknown") != "keep")
            return failure("Atomic server.properties edit failed.");
        if (!manager.store(config).isEmpty())
            return failure("Server registration failed.");
        auto *first = manager.active();
        if (manager.store(config).isEmpty())
            return failure("Duplicate directory was accepted.");
        auto secondConfig = makeServer(dir.filePath("Second world"), fixture, 43820, {"ignore-stop"});
        if (!manager.store(secondConfig).isEmpty())
            return failure("Second server registration failed.");
        auto *second = manager.active();
        selected = second->definition().id;
        QObject::connect(first, &ServerProcess::decisionRequired, first, [first] { first->answerPrompt(true); });
        first->start();
        second->start();
        if (first->state() != State::Starting || second->state() != State::Starting)
            return failure("Process start was treated as server readiness.");
        if (!until([&] { return first->state() == State::Online && second->state() == State::Online; })) {
            std::fprintf(stderr, "First: %s. Second: %s\n", qPrintable(first->detail()), qPrintable(second->detail()));
            return failure("Independent readiness or startup prompt handling failed.");
        }
        if (first->pid() == second->pid() || first->definition().minecraft != "26.60")
            return failure("Process IDs or discovered versions are wrong.");
        first->submitCommand("say one");
        if (!until([&] { return containsLog(*first, "received: say one") && containsLog(*first, "fixture stderr"); }))
            return failure("Commands or output capture failed.");
        first->restart();
        if (first->state() != State::Restarting || !until([&] { return first->state() == State::Online; }))
            return failure("Graceful restart failed.");
        first->submitCommand("crash");
        if (!until([&] { return first->retryPending() && first->exitCode() == 42; })
            || !until([&] { return first->state() == State::Online; }) || first->definition().crashHistory.isEmpty())
            return failure("Crash recovery failed.");
        first->submitCommand("crash");
        if (!until([&] { return first->state() == State::Crashed; }) || first->retryPending())
            return failure("Crash recovery did not respect the attempt limit.");
        first->start();
        if (!until([&] { return first->state() == State::Online; }))
            return failure("Manual recovery failed.");
        first->stop();
        second->stop();
        if (!until([&] { return first->state() == State::Offline && second->state() == State::Error; }))
            return failure("Graceful stop or timeout detection failed.");
        second->forceStop();
        if (!until([&] { return !manager.busy(); }))
            return failure("Force stop did not exit.");
        QUdpSocket blocker;
        if (!blocker.bind(QHostAddress::AnyIPv4, 43810, QUdpSocket::DontShareAddress))
            return failure("Could not reserve the test port.");
        first->start();
        if (first->state() != State::Error || first->detail().contains("UDP") == false)
            return failure("Port conflict was missed.");
        auto missing = first->definition();
        QFile missingFile(dir.filePath("missing.exe"));
        if (!missingFile.open(QIODevice::WriteOnly))
            return failure("Could not create missing-executable fixture.");
        missingFile.close();
        missing.executable = missingFile.fileName();
        if (!manager.store(missing).isEmpty() || !missingFile.remove())
            return failure("Could not set up missing-executable test.");
        blocker.close();
        first->start();
        if (first->state() != State::Error || !first->detail().contains("executable", Qt::CaseInsensitive))
            return failure("Missing executable was not reported.");
    }
    ServerManager reopened(storage);
    if (!reopened.active() || reopened.active()->definition().id != selected || reopened.servers().size() != 2
        || reopened.active()->state() != State::Offline)
        return failure("Registry did not restore configuration and offline state.");
    return 0;
}

int runEndstoneIntegration(const QString &python, bool bundle, bool allowBedrock, const QString &bridgeDll)
{
    QTemporaryDir temp(QDir::temp().filePath("endstone-integration-XXXXXX"));
    if (!temp.isValid())
        return failure("Integration data directory unavailable.");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    ServerInstaller installer(nullptr, temp.path());
    bool releasesDone = false;
    QString error;
    QObject::connect(&installer, &ServerInstaller::releasesReady, &installer, [&](const QString &message) {
        releasesDone = true;
        error = message;
    });
    QObject::connect(&installer, &ServerInstaller::output, &installer, [](const QString &text) {
        std::fprintf(stderr, "%s\n", qPrintable(text));
    });
    installer.fetchReleases();
    if (!until([&] { return releasesDone; }, 45000) || !error.isEmpty() || installer.releases().isEmpty()) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return failure("Could not verify official release metadata.");
    }
    bool completed = false;
    ServerDefinition config;
    QObject::connect(&installer, &ServerInstaller::complete, &installer,
        [&](const QString &message, const QString &exe, const QStringList &args, const QString &version, const QString &) {
            completed = true;
            error = message;
            config = makeServer(temp.filePath("Real Endstone server"), exe, 43930, args);
            config.endstone = version;
        });
    installer.install(ServerInstaller::Method::Pip, installer.releases().first(), python);
    installer.cancel();
    if (!until([&] { return completed; }) || !error.contains("cancel", Qt::CaseInsensitive))
        return failure("An interrupted installer did not report cancellation.");
    completed = false;
    installer.install(bundle ? ServerInstaller::Method::Bundle : ServerInstaller::Method::Pip,
                      installer.releases().first(), python);
    if (!until([&] { return completed; }, 308000) || !error.isEmpty()) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return failure("Official Endstone installation failed.");
    }
    if (!allowBedrock)
        return 0;
    config.startupSeconds = 210;
    config.shutdownSeconds = 25;
    auto properties = ServerProperties{{"server-port", QString::number(config.port)},
        {"server-portv6", QString::number(config.ipv6Port)}, {"level-name", "App test world"},
        {"online-mode", bridgeDll.isEmpty() ? "false" : "true"}, {"allow-list", "false"},
        {"server-ip", "127.0.0.1"}, {"enable-lan-visibility", "false"}};
    if (!writeServerProperties(config.directory, properties).isEmpty())
        return failure("Cannot write the isolated test properties.");
    ServerManager manager(temp.filePath("registry"));
    MonitoringService monitor(manager);
    if (!manager.store(config).isEmpty())
        return failure("Cannot register the verified installation.");
    auto *server = manager.active();
    ConsolePage console(manager);
    console.resize(1260, 760);
    console.show();
    auto *input = console.findChild<QLineEdit *>("consoleCommand");
    auto *send = console.findChild<QToolButton *>("sendButton");
    auto *view = console.findChild<QListView *>("consoleOutput");
    if (!input || !send || !view)
        return failure("Real Endstone console controls are missing.");
    QObject::connect(server, &ServerProcess::decisionRequired, server, [server] { server->answerPrompt(true); });
    quint64 printed = 0;
    QObject::connect(server, &ServerProcess::logsChanged, server, [server, &printed] {
        for (const auto &entry : server->logs()) {
            if (entry->sequence <= printed)
                continue;
            printed = entry->sequence;
            std::fprintf(stderr, "[%s] %s\n", qPrintable(levelName(entry->level)), qPrintable(entry->message));
        }
    });
    const auto idleProfile = [&](const char *label) {
        QElapsedTimer elapsed;
        elapsed.start();
        const auto job = server->resourceQuery();
        const auto start = job.read();
        const auto managerStart = readManagerResources();
        const auto *data = monitor.data(server->definition().id);
        const auto previousSamples = data ? data->gameplaySamples : 0;
        until([] { return false; }, 6000);
        const auto end = job.read();
        const auto managerEnd = readManagerResources();
        const auto duration = elapsed.elapsed();
        const auto processors = readHostResources().processors;
        const auto snapshot = server->companion().snapshot();
        const auto profile = snapshot.value("callbackUs").toObject();
        data = monitor.data(server->definition().id);
        std::fprintf(stderr, "Idle %s: server CPU %.3f%%, working set %s; manager CPU %.3f%%, working set %s\n",
            label, processCpu(start.cpuTicks, end.cpuTicks, duration, processors).value_or(-1),
            qPrintable(formatBytes(end.workingSet)),
            processCpu(managerStart.cpuTicks, managerEnd.cpuTicks, duration, processors).value_or(-1),
            qPrintable(formatBytes(managerEnd.workingSet)));
        if (!snapshot.isEmpty()) {
            std::fprintf(stderr, "Bridge telemetry: %lld bytes, %.2f snapshots/s, callback mean %.2f µs, p95 %.2f µs\n",
                static_cast<long long>(QJsonDocument(snapshot).toJson(QJsonDocument::Compact).size()),
                (data ? data->gameplaySamples - previousSamples : 0) * 1000.0 / duration,
                profile.value("average").toDouble(), profile.value("p95").toDouble());
        }
        const auto sequence = server->sequence();
        return server->submitCommand("status") && until([&] {
            for (const auto &entry : server->logs())
                if (entry->sequence > sequence && entry->message.contains("Average TPS:")) return true;
            return false;
        });
    };
    if (!bridgeDll.isEmpty()) {
        server->start();
        if (!until([&] { return server->state() == State::Online || !server->running(); }, 218000)
            || server->state() != State::Online || !idleProfile("without DLL"))
            return failure("Unpaired online-authenticated Endstone baseline failed.");
        server->stop();
        if (!until([&] { return server->state() == State::Offline; }, 28000))
            return failure("Could not stop the unpaired server before installation.");
        QFile artifact(bridgeDll);
        if (!artifact.open(QIODevice::ReadOnly)) return failure("Could not open the built companion artifact.");
        const auto digest = QCryptographicHash::hash(artifact.readAll(), QCryptographicHash::Sha256).toHex();
        if (installCompanion(*server, bridgeDll, QByteArray(64, '0')).isEmpty()
            || !installCompanion(*server, bridgeDll, digest).isEmpty() || !companionInstalled(server->definition()))
            return failure("Companion installation or artifact hash rejection failed.");
    }
    server->start();
    if (!until([&] { return server->state() == State::Online || !server->running(); }, 218000)
        || server->state() != State::Online) {
        server->forceStop();
        until([&] { return !server->running(); });
        return failure("Real Endstone did not report readiness.");
    }
    input->setText("list");
    send->click();
    if (!until([&] {
        for (int row = 0; row < view->model()->rowCount(); ++row)
            if (view->model()->index(row, 0).data().toString().contains("players online"))
                return true;
        return false;
    }))
        return failure("Real Endstone did not respond to the list command.");
    if (!until([&] {
        const auto *data = monitor.data(server->definition().id);
        const auto *sample = data ? data->latest() : nullptr;
        return sample && sample->session == server->session() && sample->process.processCount >= 2U
            && sample->process.workingSet && sample->process.privateCommit && sample->cpu && data->history.size() >= 2;
    }))
        return failure("Real Endstone launcher and Bedrock resource accounting failed.");
    const auto sample = *monitor.data(server->definition().id)->latest();
    std::fprintf(stderr, "Real Endstone: %u job members, %s working set, %s private commit, %s CPU share\n",
        *sample.process.processCount, qPrintable(formatBytes(sample.process.workingSet)),
        qPrintable(formatBytes(sample.process.privateCommit)), qPrintable(formatPercent(sample.cpu)));
    if (!bridgeDll.isEmpty()) {
        auto &companion = server->companion();
        if (!until([&] {
            const auto *data = monitor.data(server->definition().id);
            const auto &wire = companion.snapshot();
            return companion.supports("telemetry") && wire.value("tps").isDouble()
                && wire.value("mspt").isDouble() && wire.value("tickUsage").isDouble()
                && wire.value("online").toInt(-1) == 0 && data && data->gameplaySamples >= 2;
        }, 12000)) {
            std::fprintf(stderr, "Companion state: %s\n", qPrintable(companion.status()));
            return failure("Real companion handshake or gameplay telemetry did not arrive.");
        }
        const auto wire = companion.snapshot();
        std::fprintf(stderr, "Real companion: %.2f TPS, %.3f MSPT, %.2f%% tick usage, %d players\n",
            wire.value("tps").toDouble(), wire.value("mspt").toDouble(), wire.value("tickUsage").toDouble(),
            wire.value("online").toInt());
        {
            Dashboard dashboard(monitor);
            dashboard.setServer(server);
            dashboard.resize(1260, 760);
            dashboard.show();
            auto *graphMode = dashboard.findChild<QComboBox *>("dashboardMetric");
            auto *readings = dashboard.findChild<QLabel *>("dashboardGameplayReadings");
            if (!graphMode || !readings || graphMode->findText("TPS") < 0 || graphMode->findText("MSPT") < 0
                || !until([&] { return readings->text().contains("TPS ") && !readings->text().startsWith("TPS N/A"); }))
                return failure("Dashboard did not render real gameplay measurements.");
            graphMode->setCurrentText("MSPT");
            if (graphMode->currentText() != "MSPT") return failure("MSPT graph selection failed.");
        }
        if (!idleProfile("with DLL")) return failure("Paired idle profile could not verify the Endstone status command.");
        bool accepted = false;
        const auto response = QObject::connect(&companion, &CompanionConnection::actionResult, &companion,
            [&](quint64, const QString &action, const QString &, bool ok) { if (action == "broadcast") accepted = ok; });
        QElapsedTimer latency;
        latency.start();
        const auto sent = companion.request("broadcast", {}, "Endstone Manager companion integration test");
        const bool answered = sent && until([&] { return accepted; });
        QObject::disconnect(response);
        if (!answered) return failure("Real companion did not confirm the structured broadcast.");
        std::fprintf(stderr, "Bridge administrative round trip: %lld ms\n", static_cast<long long>(latency.elapsed()));
        const auto sessionBeforeDisconnect = server->session();
        const auto expectedLog = server->sequence();
        companion.stop();
        if (!server->submitCommand("list") || !until([&] {
            for (const auto &entry : server->logs())
                if (entry->sequence > expectedLog && entry->message.contains("players online")) return true;
            return false;
        }) || server->session() != sessionBeforeDisconnect || server->state() != State::Online)
            return failure("Disconnecting the companion interrupted the server console or lifecycle.");
    }
    const auto session = server->session();
    server->restart();
    if (!until([&] { return server->state() == State::Online || server->state() == State::Error; }, 60000)
        || server->state() != State::Online)
        return failure("Real Endstone restart failed.");
    if (!until([&] {
        const auto *data = monitor.data(server->definition().id);
        return data && data->session == server->session() && data->session > session;
    }))
        return failure("Real Endstone restart did not open a separate monitoring session.");
    if (!bridgeDll.isEmpty() && !until([&] {
        const auto *data = monitor.data(server->definition().id);
        return server->companion().supports("telemetry") && data && data->gameplaySession == server->session()
            && data->gameplaySamples > 0;
    }, 12000))
        return failure("Companion did not authenticate and sample the restarted session.");
    server->stop();
    if (!until([&] { return server->state() == State::Offline; }, 28000))
        return failure("Real Endstone graceful stop failed.");
    server->start();
    if (!until([&] { return server->state() == State::Online; }, 60000))
        return failure("Real Endstone did not start before force stop.");
    server->forceStop();
    if (!until([&] { return server->state() == State::Offline
        && !ServerManager::directoryInUse(config.directory); }, 12000))
        return failure("Force stop left a live Bedrock process.");
    if (!bridgeDll.isEmpty() && (!removeCompanion(*server).isEmpty() || companionInstalled(server->definition())))
        return failure("Companion removal failed after shutdown.");
    return 0;
}
