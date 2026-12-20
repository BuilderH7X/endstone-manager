#include "server/ServerManager.hpp"
#include "monitoring/MonitoringService.hpp"
#include "TelemetryCadence.hpp"
#include "services/ServerInstaller.hpp"
#include "services/LeviLaminaPlan.hpp"
#include "content/ImportReview.hpp"
#include "services/OptimizerIntegration.hpp"
#include "services/Downloads.hpp"
#include "services/ConnectionPreflight.hpp"
#include "services/Gamerules.hpp"
#include "content/PackageArchive.hpp"
#include <algorithm>
#include "services/CompanionInstaller.hpp"
#include "content/BedrockPacks.hpp"
#include "content/Worlds.hpp"
#include "content/Backups.hpp"
#include "content/PackageArchive.hpp"
#include "services/Maintenance.hpp"
#include "content/ContentTransaction.hpp"
#include "content/Configuration.hpp"
#include "content/Plugins.hpp"
#include "ui/pages/ConsolePage.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/pages/WorldPreparation.hpp"
#include "ui/pages/DownloadQueue.hpp"
#include <QDialog>
#include <QFileDialog>
#include <QPushButton>
#include <QApplication>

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
#include <QNetworkInterface>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QToolButton>
#include <QUuid>
#include <QSettings>
#include <cstdio>
#include <miniz.h>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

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

int verifyConnectedPlayer(ServerProcess &server, const QString &name)
{
    auto &companion = server.companion();
    const auto action = [&](const QString &command, const QString &target, const QString &text = {}) {
        std::optional<bool> result;
        quint64 requestId = 0;
        const auto connection = QObject::connect(&companion, &CompanionConnection::actionResult, &companion,
            [&](quint64 id, const QString &, const QString &, bool ok, const QString &) {
                if (id == requestId) result = ok;
            });
        requestId = companion.request(command, target, text);
        const bool accepted = requestId && until([&] { return result.has_value(); }) && result.value_or(false);
        QObject::disconnect(connection);
        return accepted;
    };
    if (!action("allowAdd", name))
        return failure("The companion could not add the test gamertag to the disposable allowlist.");

    QString identity;
    int joins = 0, quits = 0;
    bool wrongIdentity = false;
    const auto events = QObject::connect(&companion, &CompanionConnection::playerEvent, &companion,
        [&](const QJsonObject &event) {
            if (event.value("name").toString().compare(name, Qt::CaseInsensitive) != 0) return;
            const auto id = event.value("id").toString();
            if (identity.isEmpty()) identity = id;
            wrongIdentity |= identity != id;
            const auto type = event.value("event").toString();
            if (type == "join") ++joins;
            if (type == "quit") ++quits;
        });
    const auto waitForPresence = [&](int count, int eventCount, const int &observed) {
        return until([&] {
            return server.state() != State::Online || wrongIdentity
                || (companion.onlinePlayers() == count && observed >= eventCount);
        }, 300000) && server.state() == State::Online && !wrongIdentity
            && companion.onlinePlayers() == count && observed >= eventCount;
    };
    bool passed = true;
    for (int pass = 1; pass <= 2; ++pass) {
        std::fprintf(stderr, "Player fixture ready for connection %d at %s:%d.\n", pass,
                     qPrintable(server.definition().address), server.definition().port);
        if (!waitForPresence(1, pass, joins) || identity.isEmpty()
            || !action("message", identity, "Endstone Manager accepted your test connection. You can disconnect.")) {
            passed = false;
            break;
        }
        std::fprintf(stderr, "Player join, live count and direct-message response confirmed. Disconnect to continue.\n");
        if (!waitForPresence(0, pass, quits)) {
            passed = false;
            break;
        }
    }
    QObject::disconnect(events);
    const bool removed = action("allowRemove", name);
    server.stop();
    if (!until([&] { return server.state() == State::Offline; }, 28000))
        return failure("The disposable player fixture did not stop cleanly.");
    if (!passed || !removed)
        return failure("The connected-player lifecycle or allowlist cleanup check failed.");
    std::fprintf(stderr, "Two authenticated joins and quits, stable identity, live player counts and allowlist cleanup passed.\n");
    return 0;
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
        const auto report = connectionPreflight(first->definition(), false);
        if (!report.contains("UDP IPv4 43810") || !report.contains("local endpoints in use"))
            return failure("Read-only connection preflight missed a bound UDP endpoint.");
        first->start();
        if (first->state() != State::Error || first->detail().contains("UDP") == false)
            return failure("Port conflict was missed.");
        blocker.close();
        if (!blocker.bind(QHostAddress("127.0.0.2"), 43810, QUdpSocket::DontShareAddress)
            || !writeServerProperties(config.directory, {{"server-ip", "127.0.0.1"}}).isEmpty())
            return failure("Could not configure distinct IPv4 binding fixtures.");
        first->start();
        if (!until([&] { return first->state() == State::Online; }))
            return failure("An exclusive port on another IPv4 address blocked startup.");
        first->stop();
        if (!until([&] { return first->state() == State::Offline; }))
            return failure("Server failed to stop after the IPv4 binding test.");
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
#ifdef Q_OS_WIN
    ServerManager leviManager(dir.filePath("levi-registry"));
    const auto leviFolder = dir.filePath("Levi test");
    const auto executable = QDir(leviFolder).filePath("bedrock_server_mod.exe");
    auto levi = makeServer(leviFolder, executable, 43830);
    levi.leviLamina = "26.60.14";
    levi.arguments = {"levilamina"};
    const auto manifest = QDir(leviFolder).filePath("mods/LeviLamina/manifest.json");
    if (!QDir().mkpath(QFileInfo(manifest).absolutePath()) || !QFile::copy(fixture, executable)
        || !content::saveBytes(QDir(leviFolder).filePath("mods/LeviLamina/LeviLamina.dll"), "layout fixture")
        || !content::saveBytes(manifest, R"({"name":"LeviLamina","entry":"LeviLamina.dll","version":"26.60.14","type":"preload-native"})")
        || !leviManager.store(levi).isEmpty())
        return failure("Could not register the prepared Windows process fixture.");
    auto *imported = leviManager.active();
    imported->start();
    if (!until([&] { return imported->state() == State::Online; })
        || !ServerManager::directoryInUse(leviFolder) || !imported->definition().endstone.isEmpty()
        || !imported->submitCommand("say fixture")
        || !until([&] { return containsLog(*imported, "received: say fixture"); }))
        return failure("The imported Windows process lost loader metadata, console or duplicate-process protection.");
    MonitoringService leviMonitor(leviManager);
    Maintenance leviMaintenance(leviManager, leviMonitor);
    const auto leviDatabase = leviMaintenance.runManual({{"server", imported->definition().id}, {"name", "Live LeviLamina fixture"},
        {"action", "backup"}, {"kind", int(content::BackupKind::Database)}});
    if (imported->beginDatabaseSnapshot() || !leviDatabase.contains("Stop the LeviLamina server") || leviMaintenance.busy())
        return failure("An unverified LeviLamina runtime allowed a live database save hold.");
    imported->stop();
    if (!until([&] { return imported->state() == State::Offline; }) || !QFile::remove(manifest))
        return failure("Could not stop the imported Windows process fixture.");
    imported->start();
    if (imported->state() != State::Error || imported->running() || !imported->detail().contains("LeviLamina"))
        return failure("A changed LeviLamina installation was launched.");
#endif
    return 0;
}

#ifdef Q_OS_WIN
int runLeviLaminaRuntimeFixture(const QString &tempRoot)
{
    if (tempRoot.isEmpty() || !QFileInfo(tempRoot).isDir())
        return failure("An existing fixture parent is required.");
    QTemporaryDir temporary(QDir(tempRoot).filePath("manager-levi-runtime-XXXXXX"));
    if (!temporary.isValid()) return failure("Could not create the disposable LeviLamina workspace.");
    const auto directory = temporary.filePath("server");
    const ServerProperties properties{{"server-name", "Manager LeviLamina fixture"}, {"level-name", "Fixture world"},
        {"server-port", "43940"}, {"server-portv6", "43941"}, {"max-players", "10"}, {"server-ip", "127.0.0.1"},
        {"online-mode", "true"}, {"allow-list", "true"}, {"enable-lan-visibility", "false"}};
    const auto error = installLeviLaminaSetup(temporary.filePath("cache"), directory, properties, true);
    if (!error.isEmpty()) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return failure("Official Lip setup did not install the reviewed LeviLamina workspace.");
    }
    ServerDefinition definition;
    definition.name = "LeviLamina fixture";
    definition.directory = directory;
    definition.executable = QDir(directory).filePath("bedrock_server_mod.exe");
    definition.leviLamina = "26.60.14";
    definition.minecraft = "1.26.60.6";
    definition.port = 43940;
    definition.ipv6Port = 43941;
    definition.startupSeconds = 150;
    definition.shutdownSeconds = 30;
    if (ServerInstaller::leviLaminaVersion(directory) != definition.leviLamina)
        return failure("The installation did not retain the verified loader manifest.");
    ServerManager manager(temporary.filePath("registry"));
    if (!manager.store(definition).isEmpty()) return failure("Could not register the verified fixture.");
    auto *server = manager.active();
    const auto failRuntime = [&](const char *message) {
        for (const auto &entry : server->logs())
            std::fprintf(stderr, "%s %s\n", qPrintable(entry->source), qPrintable(entry->raw));
        if (server->running()) {
            server->forceStop();
            until([&] { return !server->running(); }, 15000);
        }
        return failure(message);
    };
    for (int pass = 0; pass < 2; ++pass) {
        server->start();
        if (!until([&] { return server->state() == State::Online || !server->running(); }, 155000)
            || server->state() != State::Online)
            return failRuntime("Native LeviLamina did not report world readiness.");
        const auto before = server->sequence();
        if (!server->submitCommand("list") || !until([&] {
            const auto &logs = server->logs();
            return std::any_of(logs.crbegin(), logs.crend(), [before](const LogPtr &entry) {
                return entry->sequence > before && entry->source == "OUT"
                    && entry->message.contains("players online", Qt::CaseInsensitive);
            });
        }, 6500)) return failRuntime("The managed LeviLamina console did not answer list.");
        server->stop();
        if (!until([&] { return server->state() == State::Offline && !ServerManager::directoryInUse(directory); }, 35000)
            || !content::isBedrockWorldDirectory(QDir(directory).filePath("worlds/Fixture world")))
            return failRuntime("Native LeviLamina did not save and stop cleanly.");
        std::fprintf(stderr, "Native LeviLamina %s pass %d: world ready, console answered, world saved, process stopped.\n",
            qPrintable(definition.leviLamina), pass + 1);
    }
    return 0;
}

int runHeldSaveFixture(const QString &executable, const QString &directory)
{
    const QDir root(directory);
    ServerManager manager(root.filePath("registry"));
    auto definition = makeServer(root.filePath("world"), executable, 43972, {"live-database"});
    if (!manager.store(definition).isEmpty()) return failure("Could not register the held-save fixture.");
    auto *server = manager.active();
    server->start();
    if (!until([&] { return server->state() == State::Online; }) || !server->beginDatabaseSnapshot()
        || !until([&] { return containsLog(*server, "Saving..."); })
        || !content::saveBytes(root.filePath("held"), QByteArray::number(server->pid())))
        return failure("The process did not reach a held save.");
    return QApplication::exec();
}

int runBackupManagerCrashTest(const QString &fixture)
{
    const QTemporaryDir temporary;
    if (!temporary.isValid()) return failure("Could not create the crash test directory.");
    QProcess owner;
    owner.start(QApplication::applicationFilePath(), {"--held-save-fixture", fixture, temporary.path()});
    if (!owner.waitForStarted() || !until([&] { return QFileInfo::exists(temporary.filePath("held")); }, 10000))
        return failure("The manager fixture did not enter a held save.");
    const DWORD pid = content::boundedRead(temporary.filePath("held"), 32).toUInt();
    if (!pid) return failure("Fixture server PID was unavailable.");
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process) return failure("Fixture server was unavailable before terminating its manager.");
    owner.kill();
    const bool stopped = owner.waitForFinished(5000) && WaitForSingleObject(process, 5000) == WAIT_OBJECT_0;
    CloseHandle(process);
    return stopped ? 0 : failure("The server process survived its manager while saving was held.");
}
#endif

int runEndstoneIntegration(const QString &python, bool bundle, bool allowBedrock, const QString &bridgeDll, bool portable, bool optimizer)
{
    const auto player = qEnvironmentVariable("ENDSTONE_TEST_PLAYER");
    const auto playerAddress = qEnvironmentVariable("ENDSTONE_TEST_PLAYER_ADDRESS", "127.0.0.1");
    if (!player.isEmpty()) {
        static const QRegularExpression gamertag(QStringLiteral("\\A[A-Za-z0-9 _-]{1,32}\\z"));
        const QHostAddress address(playerAddress);
        const bool privateAddress = address.isLoopback()
            || address.isInSubnet(QHostAddress("10.0.0.0"), 8)
            || address.isInSubnet(QHostAddress("172.16.0.0"), 12)
            || address.isInSubnet(QHostAddress("192.168.0.0"), 16);
        if (bridgeDll.isEmpty() || !allowBedrock || !gamertag.match(player).hasMatch() || player != player.trimmed()
            || address.protocol() != QAbstractSocket::IPv4Protocol || !privateAddress
            || !QNetworkInterface::allAddresses().contains(address))
            return failure("Player acceptance needs a valid gamertag, local private IPv4 address and built companion.");
    }
    QTemporaryDir temp(QDir::temp().filePath("endstone-integration-XXXXXX"));
    if (!temp.isValid())
        return failure("Integration data directory unavailable.");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    const bool legacyRuntime = optimizer || qEnvironmentVariableIsSet("ENDSTONE_SOURCE_ADAPTER_FIXTURE");
    const int companionInterval = legacyRuntime ? 100 : telemetry::defaultIntervalMs;
    if (!bridgeDll.isEmpty()) QSettings().setValue("companion/interval", companionInterval);
    ServerInstaller installer(nullptr, temp.path());
    QString error;
    QObject::connect(&installer, &ServerInstaller::output, &installer, [](const QString &text) {
        std::fprintf(stderr, "%s\n", qPrintable(text));
    });
    bool completed = false;
    ServerDefinition config;
    QObject::connect(&installer, &ServerInstaller::complete, &installer,
        [&](const QString &message, const QString &exe, const QStringList &args, const QString &version, const QString &minecraft) {
            completed = true;
            error = message;
#ifdef Q_OS_WIN
            config = makeServer(temp.filePath("Real Endstone server"), exe, 43930, args);
#else
            config = makeServer(temp.filePath("real-endstone-server"), exe, 43930, args);
#endif
            config.endstone = version;
            config.minecraft = minecraft;
        });
    auto release = legacyRuntime ? ServerInstaller::Release{"0.11.17", "26.70", {}, {}, 0}
        : ServerInstaller::recommendedRelease();
    if (bundle) {
        bool releasesDone = false;
        const auto response = QObject::connect(&installer, &ServerInstaller::releasesReady, &installer,
            [&](const QString &message) {
                releasesDone = true;
                error = message;
            });
        installer.fetchReleases();
        const bool fetched = until([&] { return releasesDone; }, 45000);
        QObject::disconnect(response);
        if (!fetched || !error.isEmpty() || installer.releases().isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(error));
            return failure("Could not verify official bundle metadata.");
        }
        const auto releases = installer.releases();
        const auto selected = std::ranges::find(releases, release.version, &ServerInstaller::Release::version);
        if (selected == releases.end()) return failure("The pinned official Endstone release was unavailable.");
        release = *selected;
    }
    const auto runtime = portable ? QString{} : python;
    installer.install(ServerInstaller::Method::Pip, release, runtime);
    installer.cancel();
    if (!until([&] { return completed; }) || !error.contains("cancel", Qt::CaseInsensitive))
        return failure("An interrupted installer did not report cancellation.");
    completed = false;
    installer.install(bundle ? ServerInstaller::Method::Bundle : ServerInstaller::Method::Pip, release, runtime);
    if (!until([&] { return completed; }, 308000) || !error.isEmpty()) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return failure("Official Endstone installation failed.");
    }
    if (!allowBedrock)
        return 0;
    config.startupSeconds = 210;
    config.shutdownSeconds = 25;
    auto properties = ServerProperties{{"server-port", QString::number(config.port)},
        {"server-portv6", QString::number(config.ipv6Port)}, {"level-name", "App test world"}, {"level-seed", "4310926"},
        {"online-mode", "true"}, {"allow-list", "true"}, {"allow-cheats", "true"},
        {"server-ip", player.isEmpty() ? QStringLiteral("127.0.0.1") : playerAddress},
        {"enable-lan-visibility", "false"}, {"transport", "nethernet"}};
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
    const auto verifyDiscovery = [&] {
        if (!until([&] { return server->bedrockQuery().latest().has_value(); }, 9000)) return false;
        const auto &query = *server->bedrockQuery().latest();
        if (!query.netherNet || query.online != 0 || query.capacity < 1 || query.protocol < 1 || query.version.isEmpty())
            return false;
        std::fprintf(stderr, "Local NetherNet discovery verified %d / %d players in %lld ms.\n",
            query.online, query.capacity, static_cast<long long>(query.roundTripMs));
        return true;
    };
    const auto idleProfile = [&](const char *label, int durationMs = 6000) {
        QElapsedTimer elapsed;
        elapsed.start();
        const auto job = server->resourceQuery();
        const auto start = job.read();
        const auto managerStart = readManagerResources();
        const auto *data = monitor.data(server->definition().id);
        const auto previousSamples = data ? data->gameplaySamples : 0;
        until([] { return false; }, durationMs);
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
    QElapsedTimer readiness;
    if (!bridgeDll.isEmpty()) {
        readiness.start();
        server->start();
        if (!until([&] { return server->state() == State::Online || !server->running(); }, 218000)
            || server->state() != State::Online)
            return failure("Unpaired online-authenticated Endstone baseline failed.");
        std::fprintf(stderr, "First launch readiness without companion: %lld ms.\n",
                     static_cast<long long>(readiness.elapsed()));
        if (!verifyDiscovery() || !idleProfile("without DLL"))
            return failure("Unpaired Windows NetherNet discovery or Endstone status command failed.");
        server->stop();
        if (!until([&] { return server->state() == State::Offline; }, 28000))
            return failure("Could not stop the unpaired server before installation.");
        QFile artifact(bridgeDll);
        if (!artifact.open(QIODevice::ReadOnly)) return failure("Could not open the built companion artifact.");
        const auto digest = QCryptographicHash::hash(artifact.readAll(), QCryptographicHash::Sha256).toHex();
        if (inspectCompanion(server->definition()) != CompanionInstallation::Missing
            || installCompanion(*server, bridgeDll, QByteArray(64, '0')).isEmpty()
            || !installCompanion(*server, bridgeDll, digest).isEmpty()
            || inspectCompanion(server->definition()) != CompanionInstallation::Verified)
            return failure("Companion installation or artifact hash rejection failed.");
        const auto fixtures = QFileInfo(bridgeDll).absoluteDir();
        const auto native = fixtures.filePath("endstone_phase6_fixture.dll");
        if (QFileInfo::exists(native)) {
            const auto plugin = content::inspectPlugin(native, server->definition());
            if (!plugin.error.isEmpty() || !content::installPlugin(server->definition(), plugin, {}, "built test fixture").isEmpty())
                return failure("Native Endstone package installation failed.");
        }
        const auto wheel = temp.filePath("endstone_phase6_python-1.0.0-py3-none-any.whl");
        const QByteArray prefix = "endstone_phase6_python-1.0.0.dist-info/";
        const QList<QPair<QByteArray, QByteArray>> members{
            {"endstone_phase6_python/__init__.py", "from endstone.plugin import Plugin\nclass Fixture(Plugin):\n    api_version = \"0.11\"\n    def on_enable(self):\n        self.logger.info(\"ENDSTONE_MANAGER_PHASE6_PYTHON_READY\")\n"},
            {prefix + "METADATA", "Metadata-Version: 2.1\nName: endstone-phase6-python\nVersion: 1.0.0\nRequires-Python: >=3.11\n\n"},
            {prefix + "WHEEL", "Wheel-Version: 1.0\nGenerator: Endstone Manager test\nRoot-Is-Purelib: true\nTag: py3-none-any\n"},
            {prefix + "entry_points.txt", "[endstone]\nphase6-python = endstone_phase6_python:Fixture\n"},
            {prefix + "RECORD", QByteArray{}}
        };
        mz_zip_archive archive{};
        if (!mz_zip_writer_init_heap(&archive, 0, 0)) return failure("Could not create the Python wheel fixture.");
        bool wheelReady = true;
        for (const auto &[name, bytes] : members)
            wheelReady = mz_zip_writer_add_mem(&archive, name.constData(), bytes.constData(), size_t(bytes.size()), 0) && wheelReady;
        void *buffer = nullptr;
        size_t length = 0;
        wheelReady = wheelReady && mz_zip_writer_finalize_heap_archive(&archive, &buffer, &length)
            && content::saveBytes(wheel, QByteArray::fromRawData(static_cast<char *>(buffer), qsizetype(length)));
        if (buffer) mz_free(buffer);
        mz_zip_writer_end(&archive);
        const auto pythonPlugin = content::inspectPlugin(wheel, server->definition());
        if (!wheelReady || !pythonPlugin.error.isEmpty()
            || !content::installPlugin(server->definition(), pythonPlugin, {}, "original integration fixture").isEmpty())
            return failure("Python Endstone wheel installation failed.");
    }
#ifdef Q_OS_WIN
    const QString optimizerBinary = "endstone_optimizer.dll";
    const QString previousAsset = "endstone-optimizer-v0.9.0-windows-x64.zip";
    const QByteArray previousDigest = "e0a111ad5efcaa1008490b794048e9f703beb3dd633874c5713e940f594a0544";
#else
    const QString optimizerBinary = "endstone_optimizer.so";
    const QString previousAsset = "endstone-optimizer-v0.9.0-linux-x86-64-ci.zip";
    const QByteArray previousDigest = "9b9ba2ae233738d295dc46c06d1888cc530c83845eb4e174e6fc78b56478d62c";
#endif
    const auto optimizerData = QDir(config.directory).filePath("plugins/optimizer/manager-preserve-fixture.txt");
    constexpr auto dataMarker = "Manager Optimizer lifecycle fixture";
    if (optimizer) {
        showDownloadQueue(&console);
        auto *downloads = console.findChild<QDialog *>("contentDownloadQueue");
        auto *address = downloads ? downloads->findChild<QLineEdit *>("queuedDownloadUrl") : nullptr;
        auto *checksum = downloads ? downloads->findChild<QLineEdit *>("queuedDownloadChecksum") : nullptr;
        auto *enqueue = downloads ? downloads->findChild<QPushButton *>("enqueueContentDownload") : nullptr;
        if (!address || !checksum || !enqueue) return failure("The native download queue controls did not open.");
        const auto manifest = temp.filePath("optimizer-public-checksums.txt");
        const QByteArray pinned = "4913ca9c7142a4787a8843c14090c730c04a361733d4eee28216640437d724ac";
        const QUrl publicAsset("https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/SHA256SUMS");
        address->setText(publicAsset.toString());
        checksum->setText(QString::fromLatin1(pinned));
        QTimer::singleShot(0, downloads, [downloads, manifest] {
            if (auto *picker = downloads->findChild<QFileDialog *>()) {
                picker->selectFile(manifest);
                static_cast<QDialog *>(picker)->accept();
            }
        });
        enqueue->click();
        const bool fetched = until([&] { return QFileInfo::exists(manifest); }, 22000);
        downloads->close();
        if (!fetched || content::sha256File(manifest) != pinned)
            return failure("The native download queue did not commit the verified official checksum file.");
        std::fprintf(stderr, "The native download queue followed the official release redirect and verified SHA-256.\n");
        QString stagedResult;
        bool completedStage = false;
        const auto stagedFile = temp.filePath("optimizer-staged-checksums.txt");
        const auto queued = queuePluginDownload(&console, publicAsset, pinned, stagedFile, &console,
            [&](const QString &error) { stagedResult = error; completedStage = true; });
        if (!queued.isEmpty() || !until([&] { return completedStage; }, 22000) || !stagedResult.isEmpty()
            || content::sha256File(stagedFile) != pinned)
            return failure("The download queue did not return a verified staged package to the review workflow.");

        if (qEnvironmentVariableIsSet("ENDSTONE_TEST_DOWNLOAD_RESUME")) {
            const QUrl package("https://github.com/BuilderH7X/endstone-manager/releases/download/v1.0.1/EndstoneManager-1.0.1-Windows-x64-Portable.zip");
            const QByteArray digest = "18adfa6ceef4a3e3794de3db9aca2d3d6973813b6141e8a1d7fbacd8e1525e62";
            auto *pause = downloads->findChild<QPushButton *>("pauseContentDownload");
            if (!pause) return failure("The download queue pause button is missing.");
            bool pauseClicked = false;
            bool resumeClicked = false;
            completedStage = false;
            stagedResult.clear();
            const auto resumedFile = temp.filePath("resumed-release-package.zip");
            QTimer controls;
            QObject::connect(&controls, &QTimer::timeout, downloads, [&] {
                if (!pause->isEnabled()) return;
                if (!pauseClicked && pause->text() == "Pause") {
                    pauseClicked = true;
                    pause->click();
                } else if (pauseClicked && !resumeClicked && pause->text() == "Resume") {
                    resumeClicked = true;
                    pause->click();
                }
            });
            const auto rangeQueued = queuePluginDownload(&console, package, digest, resumedFile, &console,
                [&](const QString &error) { stagedResult = error; completedStage = true; });
            controls.start(1);
            if (!rangeQueued.isEmpty() || !until([&] { return completedStage; }, 40000)
                || !stagedResult.isEmpty() || !pauseClicked || !resumeClicked || content::sha256File(resumedFile) != digest) {
                std::fprintf(stderr, "Range fixture: pause=%d resume=%d %s\n", pauseClicked, resumeClicked, qPrintable(stagedResult));
                return failure("The official release download did not resume and verify the complete SHA-256.");
            }
            std::fprintf(stderr, "Paused and resumed an official release download, then verified the complete SHA-256.\n");
        }
        downloads->close();
        const auto pack = temp.filePath("advisor-toolkit-pack");
        if (!QDir().mkpath(pack) || !content::saveBytes(QDir(pack).filePath("manifest.json"),
            R"({"header":{"uuid":"dbe9ff71-45a0-4b44-b234-d824f4d658a3","version":[1,0,0]},"modules":[{"type":"script","entry":"main.js"}]})")
            || !content::saveBytes(QDir(pack).filePath("main.js"),
            "import { world } from '@minecraft/server';\nworld.getDimension('overworld');\nworld.getDimension('overworld');\nworld.getDimension('overworld');\n"))
            return failure("Could not stage the isolated pack inspection fixture.");
        const auto profileReport = temp.filePath("advisor-toolkit-profile.json");
        if (!content::saveBytes(profileReport, R"({"schema_version":2,"attribution":[
            {"pack_uuid":"dbe9ff71-45a0-4b44-b234-d824f4d658a3","confidence":"probable","samples":5,"delta_us":20,"hotspots":[]},
            {"pack_uuid":"69674b4b-c253-4631-9e36-a96cda772449","confidence":"probable","samples":8,"delta_us":25,"hotspots":[]}]})"))
            return failure("Could not prepare the isolated profile report.");
        const auto inspected = inspectOptimizerPack(pack, profileReport);
        const auto matchedProfile = inspected.data.value("profile_evidence").toArray();
        if (!inspected.error.isEmpty() || inspected.data.value("pack_id") != "dbe9ff71-45a0-4b44-b234-d824f4d658a3"
            || inspected.data.value("source_findings").toArray().isEmpty() || matchedProfile.size() != 1
            || matchedProfile.at(0).toObject().value("samples").toInt() != 5) {
            std::fprintf(stderr, "%s\n", qPrintable(inspected.error));
            return failure("The pinned Optimizer Toolkit did not report the fixture's static finding.");
        }
        std::fprintf(stderr, "Pinned Optimizer Toolkit inspected the isolated loose pack.\n");
        const auto previousSource = "https://github.com/BuilderH7X/endstone-optimizer/releases/download/v0.9.0/" + previousAsset;
        const auto previous = downloadHttps(QUrl(previousSource), 16 * 1024 * 1024);
        const auto zip = temp.filePath("optimizer-previous.zip");
        const auto extracted = temp.filePath("optimizer-previous");
        if (!previous.error.isEmpty() || QCryptographicHash::hash(previous.bytes, QCryptographicHash::Sha256).toHex() != previousDigest
            || !content::saveBytes(zip, previous.bytes) || !QDir().mkdir(extracted)
            || !content::extractZip(zip, extracted, {16, 16 * 1024 * 1024, 32 * 1024 * 1024, 0}).isEmpty())
            return failure("Could not stage the verified Optimizer 0.9.0 release.");
        auto old = content::inspectPlugin(QDir(extracted).filePath(optimizerBinary), server->definition());
        old.version = "0.9.0";
        if (!content::installPlugin(server->definition(), old, {}, previousSource).isEmpty()
            || !QDir().mkpath(QFileInfo(optimizerData).absolutePath()) || !content::saveBytes(optimizerData, dataMarker))
            return failure("Could not prepare the existing Optimizer 0.9.0 installation.");
        const auto rejected = installOptimizerArchive(server->definition(), "fixture", {}, "integration test");
        if (!rejected.contains("SHA-256")) return failure("The missing Optimizer checksum was not rejected.");
        const auto installError = downloadOptimizer(server->definition(), true);
        if (!installError.isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(installError));
            return failure("Optional Optimizer release package upgrade failed.");
        }
        if (content::sha256File(QDir(config.directory).filePath("plugins/" + optimizerBinary)) == old.hash
            || content::boundedRead(optimizerData, 256) != dataMarker)
            return failure("Optimizer upgrade did not replace the binary and preserve existing data.");
        std::fprintf(stderr, "Verified Optimizer 0.9.0 to 1.0.0 upgrade with original data.\n");
    }
    const auto sourceBridge = qEnvironmentVariable("ENDSTONE_SOURCE_ADAPTER_FIXTURE");
    if (!sourceBridge.isEmpty()) {
        const auto configPath = QDir(config.directory).filePath("plugins/manager_source_fixture/fixture-label.txt");
        const auto package = content::inspectPlugin(sourceBridge, server->definition());
        if (!content::installPlugin(server->definition(), package, {}, "original source adapter fixture").isEmpty()
            || !QDir().mkpath(QFileInfo(configPath).absolutePath()) || !content::saveBytes(configPath, "test configuration"))
            return failure("Could not install the original source adapter fixture.");
    }
    readiness.start();
    server->start();
    if (!until([&] { return server->state() == State::Online || !server->running(); }, 218000)
        || server->state() != State::Online) {
        server->forceStop();
        until([&] { return !server->running(); });
        return failure("Real Endstone did not report readiness.");
    }
    std::fprintf(stderr, "Main fixture readiness: %lld ms.\n", static_cast<long long>(readiness.elapsed()));
    const QDir runtimeDir(config.directory);
#ifdef Q_OS_WIN
    const auto bds = runtimeDir.filePath("bedrock_server.exe");
    const QByteArray expected = legacyRuntime ? "d3a63550e2a8c414941cfed0db71460ecf02b5abb62ce63d65eb9a44b6f684dd"
        : "b291c6ad67f821e3fedef46a0b6f11a18c9168de7b4f321c7db8d69ad3680cd0";
#else
    const auto bds = runtimeDir.filePath("bedrock_server");
    const QByteArray expected = legacyRuntime ? "99974bcda94f033a3b715e159a2b6b55da684a9fbe2eb9dfec1d4506f5ed46d7"
        : "e8acca93e468e523677c2958c9c93c1aab8e26e85c38a7cced9aa1c85514c765";
#endif
    if (!containsLog(*server, legacyRuntime ? "Version: 1.26.70.3" : "Version: 1.26.71.1")
        || content::sha256File(bds) != expected)
        return failure("Quick Setup runtime identity differed from the verified BDS build.");
    if (!gamerulesSupported(server->definition()))
        return failure("Game Rules did not recognize the verified runtime.");
    const auto readRule = [&](const QString &rule) -> std::optional<QString> {
        const auto sequence = server->sequence();
        if (!server->submitCommand("gamerule " + rule)) return {};
        std::optional<QString> value;
        const bool answered = until([&] {
            for (auto line = server->logs().rbegin(); line != server->logs().rend() && (*line)->sequence > sequence; ++line) {
                if ((*line)->source != "OUT") continue;
                value = parseGameruleReading((*line)->raw, rule);
                if (value) return true;
            }
            return false;
        }, 2500);
        if (!answered) {
            for (const auto &line : server->logs())
                if (line->sequence > sequence)
                    std::fprintf(stderr, "Game rule output [%s] %s\n", qPrintable(line->source), qPrintable(line->raw));
        }
        return value;
    };
    const auto daylight = readRule("dodaylightcycle");
    const auto spawnRadius = readRule("spawnradius");
    if (!daylight || (*daylight != "true" && *daylight != "false") || !spawnRadius)
        return failure("Game Rules could not read boolean and numeric values from BDS.");
    bool numericRadius = false;
    const auto radius = spawnRadius->toInt(&numericRadius);
    if (!numericRadius || radius < 0 || radius > 128)
        return failure("Game Rules reported an invalid spawn radius.");
    const QString opposite = *daylight == "true" ? "false" : "true";
    const auto otherRadius = QString::number(radius == 128 ? radius - 1 : radius + 1);
    const auto verifyChange = [&](const QString &rule, const QString &value) {
        return server->submitCommand("gamerule " + rule + ' ' + value) && readRule(rule) == value;
    };
    if (!verifyChange("dodaylightcycle", opposite) || !verifyChange("spawnradius", otherRadius)
        || !verifyChange("dodaylightcycle", *daylight) || !verifyChange("spawnradius", *spawnRadius))
        return failure("Game Rules did not verify both changes and their restoration.");
    std::fprintf(stderr, "Game Rules read, changed, and restored daylight=%s and spawnradius=%d.\n",
        qPrintable(*daylight), radius);
    if (bridgeDll.isEmpty() && !verifyDiscovery())
        return failure("Companion-free Bedrock discovery did not return live NetherNet metadata.");
    if (!sourceBridge.isEmpty()
        && (!until([&] { return containsLog(*server, "Source adapter fixture enabled"); })
            || !containsLog(*server, "Source adapter fixture loaded")
            || !server->submitCommand("esfixturestatus")
            || !until([&] { return containsLog(*server, "Source adapter fixture: test configuration"); })))
        return failure("Source adapter lifecycle, configuration or command dispatch failed.");
    if (optimizer) {
        until([] { return false; }, 2100);
        if (!containsLog(*server, "[CORE-001] Endstone Optimizer enabled")
            || !containsLog(*server, "Endstone Optimizer v1.0.0")
            || !server->submitCommand("eo advisor export")
            || !until([&] { return containsLog(*server, "Report ready: advisor-"); }, 20000)
            || !optimizerSummary(*server).contains("Saved advisor export"))
            return failure("The optional Optimizer did not load, export, or appear in Manager.");
        std::fprintf(stderr, "Verified the optional Optimizer release, installation, and advisor export.\n");
        bool worldStatusRead = false;
        QTimer::singleShot(0, &console, [&] {
            auto *dialog = console.findChild<QDialog *>("worldPreparationRuntime");
            if (!dialog) return;
            auto *status = dialog->findChild<QLabel *>("worldPreparationStatus");
            auto *read = dialog->findChild<QPushButton *>("worldPreparation_status");
            if (status && read) {
                read->click();
                worldStatusRead = until([&] { return status->text().contains("loaded targets observed"); }, 4500);
                if (!worldStatusRead) std::fprintf(stderr, "World preparation UI: %s\n", qPrintable(status->text()));
            }
            dialog->reject();
        });
        showWorldPreparation(&console, *server);
        if (!worldStatusRead) return failure("World preparation did not report the real Optimizer status.");
        const auto preparationPlan = runtimeDir.filePath("plugins/optimizer/pregeneration.json");
        if (!content::saveBytes(preparationPlan, R"({"world":"App test world","seed":4310926,"dimension":"overworld",
                "chunk_x":80,"chunk_z":80,"width":2,"depth":2,"disk_budget_mib":64,"cpu_percent_one_core":500,"mspt_limit":45})"))
            return failure("Could not write the disposable world preparation plan.");
        const auto preparation = [&](const QString &command, const QString &state) {
            const auto after = server->sequence();
            return server->submitCommand("eo pregenerate " + command) && until([&] {
                const auto &logs = server->logs();
                return std::any_of(logs.rbegin(), logs.rend(), [&](const LogPtr &entry) {
                    return entry->sequence > after && entry->source == "OUT"
                        && entry->message.contains("\"state\":\"" + state + '"');
                });
            }, 4500);
        };
        if (!preparation("start confirm", "waiting_for_headroom") || !preparation("pause", "paused")
            || !preparation("resume", "waiting_for_headroom") || !preparation("cancel", "canceled")
            || QFileInfo::exists(runtimeDir.filePath("plugins/optimizer/pregeneration-active")))
            return failure("The real Optimizer did not confirm preparation control states and cleanup.");
        std::fprintf(stderr, "Verified experimental Overworld preparation start, pause, resume, and cancel in the disposable world.\n");
        auto baselineReport = latestOptimizerAdvisor(server->definition()).data;
        auto advisor = baselineReport.value("advisor").toObject();
        auto evidence = advisor.value("evidence").toObject();
        advisor.insert("state", "observed");
        evidence.insert("sampled_mspt_mean", 4.0);
        advisor.insert("evidence", evidence);
        baselineReport.insert("advisor", advisor);
        auto currentReport = baselineReport;
        evidence.insert("sampled_mspt_mean", 8.0);
        advisor.insert("evidence", evidence);
        currentReport.insert("advisor", advisor);
        const auto baselineFile = temp.filePath("comparison-baseline.json");
        const auto currentFile = temp.filePath("comparison-current.json");
        if (!content::saveBytes(baselineFile, QJsonDocument(baselineReport).toJson())
            || !content::saveBytes(currentFile, QJsonDocument(currentReport).toJson()))
            return failure("Could not stage the advisor comparison fixtures.");
        const auto comparison = compareOptimizerReports(baselineFile, currentFile);
        const auto comparedMspt = comparison.data.value("metrics").toObject().value("sampled_mspt_mean").toObject();
        if (!comparison.error.isEmpty() || !comparison.data.value("metadata_match").toBool()
            || comparedMspt.value("delta").toDouble() != 4.0 || !comparedMspt.value("review").toBool()) {
            std::fprintf(stderr, "%s\n", qPrintable(comparison.error));
            return failure("The Toolkit did not identify the expected delta in the synthetic comparison.");
        }
        std::fprintf(stderr, "Pinned Optimizer Toolkit checked a 4 ms synthetic comparison delta.\n");
#ifdef Q_OS_WIN
        const auto collection = temp.filePath("pack-optimizer-source");
        const QDir pack(QDir(collection).filePath("behavior"));
        const auto original = QByteArrayLiteral(R"({
            "format_version": 2,
            "header": {"name":"Manager archive fixture","description":"Disposable script fixture","uuid":"dbe9ff71-45a0-4b44-b234-d824f4d658a3","version":[1,0,0],"min_engine_version":[1,21,0]},
            "modules":[{"type":"script","language":"javascript","uuid":"54e94323-a269-4e06-bd64-4aad7ef19c08","version":[1,0,0],"entry":"scripts/main.js"}],
            "dependencies":[{"module_name":"@minecraft/server","version":"2.11.0"}]
        })");
        if (!QDir().mkpath(pack.filePath("scripts"))
            || !content::saveBytes(pack.filePath("manifest.json"), original)
            || !content::saveBytes(pack.filePath("scripts/main.js"), "import { world } from '@minecraft/server';\nworld.getDimension('overworld');\n"))
            return failure("Could not stage the isolated pack archive fixture.");
        const auto workspace = temp.filePath("pack-optimizer-output");
        const auto archive = bakeOptimizerPacks(bds, collection, workspace);
        if (!archive.error.isEmpty() || !QFileInfo::exists(QDir(workspace).filePath("output/behavior/__brarchive/scripts.brarchive"))
            || content::boundedRead(pack.filePath("manifest.json"), 4096) != original) {
            std::fprintf(stderr, "%s\n", qPrintable(archive.error));
            return failure("The verified Windows Toolkit did not preserve source and produce a validated pack archive.");
        }
        std::fprintf(stderr, "Verified official pack archive processing and preserved the original fixture.\n");
#endif
    } else {
        if (!optimizerSummary(*server).contains("Optimizer file absent"))
            return failure("Quick Setup unexpectedly installed Optimizer.");
        const auto reportDirectory = runtimeDir.filePath("plugins/optimizer/reports/advisor-100");
        const QJsonObject legacy{{"schema_version", 1}, {"kind", "advisor"}, {"plugin", "0.9.0"},
            {"endstone", "0.11.17"}, {"advisor", QJsonObject{{"state", "observed"}}}};
        if (!QDir().mkpath(reportDirectory)
            || !content::saveBytes(QDir(reportDirectory).filePath("report.json"), QJsonDocument(legacy).toJson())
            || !optimizerSummary(*server).contains("Saved advisor export"))
            return failure("The legacy Optimizer advisor report was not recognized.");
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
#ifdef Q_OS_WIN
            && sample->process.privateCommit
#endif
            && sample->process.workingSet && sample->cpu && data->history.size() >= 2;
    }))
        return failure("Real Endstone launcher and Bedrock resource accounting failed.");
    const auto sample = *monitor.data(server->definition().id)->latest();
    std::fprintf(stderr, "Real Endstone: %u job members, %s working set, %s private commit, %s CPU share\n",
        *sample.process.processCount, qPrintable(formatBytes(sample.process.workingSet)),
        qPrintable(formatBytes(sample.process.privateCommit)), qPrintable(formatPercent(sample.cpu)));
    if (!bridgeDll.isEmpty()) {
        auto &companion = server->companion();
        if (!until([&] { return containsLog(*server, "ENDSTONE_MANAGER_PHASE6_PYTHON_READY"); }, 15000))
            return failure("Endstone did not enable the original Python wheel.");
        if (QFileInfo(QFileInfo(bridgeDll).absoluteDir().filePath("endstone_phase6_fixture.dll")).isFile()
            && !containsLog(*server, "ENDSTONE_MANAGER_PHASE6_NATIVE_READY"))
            return failure("Endstone did not enable the original native DLL.");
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
        if (!player.isEmpty()) return verifyConnectedPlayer(*server, player);
        const auto wire = companion.snapshot();
        if (companion.supports("fast_telemetry")) {
            QList<qint64> timestamps;
            const auto connection = QObject::connect(&companion, &CompanionConnection::snapshotChanged, &companion, [&] {
                timestamps.append(companion.snapshot().value("time").toInteger());
            });
            until([] { return false; }, 1500);
            QObject::disconnect(connection);
            if (wire.value("sampleIntervalMs").toInt() != companionInterval || timestamps.size() < (legacyRuntime ? 7 : 3)
                || !std::ranges::is_sorted(timestamps) || timestamps.front() == timestamps.back())
                return failure("The requested engine telemetry cadence did not produce fresh timestamps.");
            std::fprintf(stderr, "%d ms companion setting: %lld actual snapshots over %lld ms.\n", companionInterval,
                static_cast<long long>(timestamps.size()), static_cast<long long>(timestamps.back() - timestamps.front()));
        }
        std::fprintf(stderr, "Real companion: %.2f TPS, %.3f MSPT, %.2f%% tick usage, %d players\n",
            wire.value("tps").toDouble(), wire.value("mspt").toDouble(), wire.value("tickUsage").toDouble(),
            wire.value("online").toInt());
        {
            Dashboard dashboard(monitor);
            dashboard.setServer(server);
            dashboard.resize(1260, 760);
            if (qEnvironmentVariableIsSet("ENDSTONE_TEST_SCREENSHOTS")) {
                const auto theme = Theme::make(false);
                theme.apply(&dashboard);
                dashboard.setAutoFillBackground(true);
                dashboard.setAppearance(theme, false);
            }
            dashboard.show();
            auto *graphMode = dashboard.findChild<QComboBox *>("dashboardMetric");
            auto *readings = dashboard.findChild<QLabel *>("dashboardGameplayReadings");
            if (!graphMode || !readings || graphMode->findText("TPS") < 0 || graphMode->findText("MSPT") < 0
                || !until([&] { return readings->text().contains("TPS ") && !readings->text().startsWith("TPS N/A"); }))
                return failure("Dashboard did not render real gameplay measurements.");
            graphMode->setCurrentText("MSPT");
            if (graphMode->currentText() != "MSPT") return failure("MSPT graph selection failed.");
            if (qEnvironmentVariableIsSet("ENDSTONE_TEST_SCREENSHOTS")) {
                dashboard.resize(1600, 900);
                QApplication::processEvents();
                for (auto *output : dashboard.findChildren<QPlainTextEdit *>()) output->clear();
                const auto capture = QDir(qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS")).filePath("release-dashboard-real.png");
                if (!dashboard.grab().save(capture)) return failure("Could not capture the live Endstone dashboard.");
            }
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
    const auto runtimeSoak = qEnvironmentVariableIntValue("ENDSTONE_TEST_RUNTIME_SOAK_MINUTES");
    if (runtimeSoak > 0) {
        if (runtimeSoak != 15 && runtimeSoak != 30 && runtimeSoak != 60 && runtimeSoak != 120 && runtimeSoak != 240)
            return failure("Invalid runtime soak duration.");
        // The companion disconnect test above requires a fresh handshake before sampling the soak.
        if (!bridgeDll.isEmpty()) {
            const auto previous = server->session();
            server->restart();
            if (!until([&] { return server->state() == State::Online && server->session() > previous
                && server->companion().supports("telemetry"); }, 75000))
                return failure("The soak could not start with a freshly authenticated companion.");
        }
        const auto activeSession = server->session();
        qint64 lastSample = -1;
        QElapsedTimer elapsed;
        elapsed.start();
        for (int slice = 0; slice < runtimeSoak * 4; ++slice) {
            const auto before = server->sequence();
            if (!server->submitCommand("list") || !until([&] {
                const auto &logs = server->logs();
                return std::any_of(logs.crbegin(), logs.crend(), [&](const LogPtr &entry) {
                    return entry->sequence > before && entry->session == activeSession && entry->source == "OUT"
                        && entry->message.contains("players online");
                });
            }, 5000)) return failure("The real server did not answer a soak console check.");
            const auto remaining = (slice + 1) * 15000LL - elapsed.elapsed();
            if (remaining > 0 && until([&] {
                return server->state() != State::Online || server->session() != activeSession;
            }, int(remaining))) return failure("The real server left the active session during the soak.");
            const auto *data = monitor.data(server->definition().id);
            const auto *point = data ? data->latest() : nullptr;
            if (!point || point->session != activeSession || point->monotonicMs <= lastSample
                || !point->process.workingSet || server->captureDrops() || server->diskStatus().dropped)
                return failure("The real server stopped producing telemetry or lost console output during the soak.");
            lastSample = point->monotonicMs;
            if ((slice + 1) % 4 == 0) {
                const auto wire = server->companion().snapshot();
                if (!bridgeDll.isEmpty() && (!server->companion().supports("telemetry")
                    || !wire.value("tps").isDouble() || !wire.value("mspt").isDouble()))
                    return failure("The Windows companion stopped reporting during the soak.");
                const auto gameplay = wire.value("tps").isDouble()
                    ? QString("%1 TPS, %2 MSPT").arg(wire.value("tps").toDouble(), 0, 'f', 2)
                        .arg(wire.value("mspt").toDouble(), 0, 'f', 3)
                    : QStringLiteral("gameplay readings unavailable");
                std::fprintf(stderr, "Real Endstone soak, %d min: server %s, private commit %s, CPU %s, Manager %s, %s.\n",
                    (slice + 1) / 4, qPrintable(formatBytes(point->process.workingSet)),
                    qPrintable(formatBytes(point->process.privateCommit)), qPrintable(formatPercent(point->cpu)),
                    qPrintable(formatBytes(readManagerResources().workingSet)), qPrintable(gameplay));
            }
        }
        std::fprintf(stderr, "Real Endstone completed the %d-minute soak with console and telemetry checks.\n", runtimeSoak);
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
    if (!sourceBridge.isEmpty()) {
        if (!containsLog(*server, "Source adapter fixture disabled"))
            return failure("Source adapter did not receive its graceful shutdown callback.");
        std::fprintf(stderr, "Verified original source adapter lifecycle, configuration and console command.\n");
    }
    if (!bridgeDll.isEmpty()) {
        const auto directory = temp.filePath("Original test addon");
        const auto behavior = QDir(directory).filePath("Behavior");
        const auto resource = QDir(directory).filePath("Resources");
        const auto behaviorId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto resourceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonArray version{1, 0, 0};
        const auto manifest = [&](const QString &name, const QString &id, const QString &type, bool scripts) {
            QJsonArray modules{QJsonObject{{"type", type}, {"version", version},
                {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)}}};
            QJsonArray dependencies;
            if (scripts) {
                modules.append(QJsonObject{{"type", "script"}, {"language", "javascript"}, {"entry", "scripts/main.js"},
                    {"version", version}, {"uuid", QUuid::createUuid().toString(QUuid::WithoutBraces)}});
                dependencies.append(QJsonObject{{"module_name", "@minecraft/server"}, {"version", "2.11.0"}});
                dependencies.append(QJsonObject{{"uuid", resourceId}, {"version", version}});
            }
            return QJsonDocument(QJsonObject{{"format_version", 2}, {"header", QJsonObject{{"name", name},
                {"description", "Endstone Manager runtime fixture"}, {"uuid", id}, {"version", version},
                {"min_engine_version", QJsonArray{1, 26, 60}}}}, {"modules", modules}, {"dependencies", dependencies}}).toJson();
        };
        QDir().mkpath(QDir(behavior).filePath("scripts"));
        QDir().mkpath(resource);
        if (!content::saveBytes(QDir(behavior).filePath("manifest.json"), manifest("Manager Test Behavior", behaviorId, "data", true))
            || !content::saveBytes(QDir(resource).filePath("manifest.json"), manifest("Manager Test Resources", resourceId, "resources", false))
            || !content::saveBytes(QDir(behavior).filePath("scripts/main.js"),
                "import { system } from '@minecraft/server';\nsystem.run(() => console.warn('ENDSTONE_MANAGER_PHASE6_SCRIPT_READY'));\n"))
            return failure("Could not write the controlled Bedrock packs.");
        const auto settings = content::readConfig(config.directory, "server.properties");
        const auto updated = content::patchProperties(settings.original, {{"content-log-console-output-enabled", "true"}});
        if (!content::commitConfig(server->definition(), "server.properties", settings, updated).isEmpty())
            return failure("Could not apply the offline runtime test configuration.");
        const auto staged = content::inspectPacks(directory, server->definition());
        const auto error = content::installPacks(server->definition(), staged, "App test world");
        if (!error.isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(error));
            return failure("Could not activate original Behavior and Resource Packs on the isolated test world.");
        }
        const auto references = content::worldPacks(config.directory, "App test world");
        if (!references.error.isEmpty() || references.behavior.size() != 1 || references.resources.size() != 1)
            return failure("World-pack references did not match the real test fixture.");
    }
    server->start();
    if (!until([&] { return server->state() == State::Online; }, 60000))
        return failure("Real Endstone did not start before force stop.");
    if (!bridgeDll.isEmpty()) {
        if (!until([&] { return containsLog(*server, "ENDSTONE_MANAGER_PHASE6_SCRIPT_READY"); }, 15000))
            return failure("Bedrock did not run the controlled Script API pack.");
        if (!idleProfile("with controlled add-on")) return failure("Post-activation telemetry comparison failed.");
    }
    server->forceStop();
    if (!until([&] { return server->state() == State::Offline
        && !ServerManager::directoryInUse(config.directory); }, 12000))
        return failure("Force stop left a live Bedrock process.");
    if (!bridgeDll.isEmpty()) {
        if (!content::Transaction::rollbackLatest(config.directory).isEmpty()
            || !content::worldPacks(config.directory, "App test world").behavior.isEmpty())
            return failure("Could not roll back the real add-on activation and installation.");
        if (!removeCompanion(*server).isEmpty() || companionInstalled(server->definition()))
            return failure("Companion removal failed after shutdown.");
        using World = content::WorldAction;
        const auto definition = server->definition();
        const QString original = "App test world";
        const QString imported = "App imported world";
        const auto archive = temp.filePath("phase7-controlled.mcworld");
        const auto apply = [&](World action, const QString &name, const QString &target = {}) {
            const auto error = content::changeWorld(definition, action, name, target);
            if (!error.isEmpty()) std::fprintf(stderr, "Phase 7 real world operation: %s\n", qPrintable(error));
            return error.isEmpty();
        };
        QElapsedTimer transfer;
        transfer.start();
        if (content::discoverWorlds(definition).isEmpty() || !apply(World::Snapshot, original)
            || !apply(World::Export, original, archive))
            return failure("Real Bedrock world discovery, snapshot or export failed.");
        const auto originalDigest = content::sha256File(archive);
        const auto review = content::inspectImport(archive, definition);
        if (originalDigest.isEmpty() || review.kind != content::ImportReview::Kind::World || !review.error.isEmpty()
            || !content::applyImport(review, definition, imported).isEmpty()
            || content::sha256File(archive) != originalDigest
            || readServerProperties(definition.directory).value("level-name") != original
            || !apply(World::Activate, imported))
            return failure("The Import Center failed the verified world copy or changed its source.");
        std::fprintf(stderr, "Real Bedrock world snapshot and archive round trip: %lld ms\n",
            static_cast<long long>(transfer.elapsed()));
        server->start();
        if (!until([&] { return server->state() == State::Online; }, 60000)
            || !containsLog(*server, "Level Name: App imported world"))
            return failure("Bedrock did not start the imported world.");
        server->stop();
        if (!until([&] { return server->state() == State::Offline; }, 28000))
            return failure("Bedrock did not stop after the world switch.");
        const content::BackupRepository repository(temp.filePath("phase8-repository"));
        if (!content::saveBytes(QDir(definition.directory).filePath("plugins/phase8-test.json"),"{\"verified\":true}\n"))
            return failure("Could not prepare real backup configuration.");
        const auto backupStart = repository.create(definition,{});
        if (!backupStart.error.isEmpty()) {
            std::fprintf(stderr,"Phase 8 offline backup: %s\n",qPrintable(backupStart.error));
            return failure("Could not create the real offline backup.");
        }
        content::BackupRequest worldScope;
        worldScope.kind = content::BackupKind::World;
        worldScope.selections = {imported};
        const auto worldBackup = repository.create(definition,worldScope);
        const auto incremental = repository.create(definition,{});
        if (!worldBackup.error.isEmpty() || !incremental.error.isEmpty()
            || !repository.verify(incremental.id,content::BackupCheck::Full).isEmpty()
            || !content::saveBytes(QDir(definition.directory).filePath("plugins/phase8-test.json"),"{}\n")
            || !repository.restore(incremental.id,definition,{"plugins/phase8-test.json","worlds/" + imported}).isEmpty()
            || content::boundedRead(QDir(definition.directory).filePath("plugins/phase8-test.json"),4096) != "{\"verified\":true}\n")
            return failure("Offline incremental restoration did not preserve the real world and plugin configuration.");
        if (!installCompanion(*server,bridgeDll,content::sha256File(bridgeDll)).isEmpty())
            return failure("Could not reattach the verified companion for the recovery test.");
        server->start();
        if (!until([&]{ return server->state() == State::Online && server->companion().supports("telemetry"); },60000)
            || !containsLog(*server,"Level Name: App imported world"))
            return failure("Restored Bedrock world or authenticated companion failed to start.");
        Maintenance maintenance(manager,monitor);
        const auto serverId = server->definition().id;
        const auto task = [&](const QString &action,QJsonObject params) {
            params.insert("action",action);
            params.insert("server",serverId);
            params.insert("name","Phase 8 " + action);
            const qint64 previous = maintenance.history().size();
            const auto issue = maintenance.runManual(params);
            if (!issue.isEmpty()) {
                std::fprintf(stderr,"Phase 8 scheduled action: %s\n",qPrintable(issue));
                return QString{};
            }
            if (!until([&]{ return !maintenance.busy(); },85000) || maintenance.history().size() <= previous) return QString{};
            const auto entry = maintenance.history().first().toObject();
            if (entry.value("status") == "Failed")
                std::fprintf(stderr, "Maintenance test failure: %s\n", qPrintable(entry.value("detail").toString()));
            return entry.value("status").toString();
        };
        if (task("command",{{"commands",QJsonArray{"list"}}}) != "Outcome unknown"
            || task("backup",{{"allowStop",true},{"restart",true},{"verify",true}}) != "Completed"
            || task("restart",{}) != "Completed")
            return failure("Scheduled command transport, verified backup, or restart failed on the real server.");
        const auto liveSession = server->session();
        if (task("backup",{{"kind",int(content::BackupKind::Database)},{"verify",true}}) != "Completed"
            || server->session() != liveSession || server->state() != State::Online)
            return failure("The live LevelDB backup did not finish in the same Bedrock session.");
        const auto live = maintenance.history().first().toObject();
        const auto liveId = live.value("backup").toString();
        QString manifestError;
        const content::BackupRepository liveRepo(maintenance.repository(serverId));
        const auto liveManifest = liveRepo.manifest(liveId, manifestError);
        if (!manifestError.isEmpty() || liveManifest.value("consistency") != "bedrock-live"
            || live.value("telemetrySamples").toInt() <= 0)
            return failure("The live backup failed to record its snapshot mode or in-flight TPS and MSPT.");
        std::fprintf(stderr, "Live database backup: save hold confirmed and released in %lld ms. %d samples, minimum %.2f TPS, peak %.3f MSPT.\n",
                     static_cast<long long>(live.value("saveHoldMs").toInteger()), live.value("telemetrySamples").toInt(),
                     live.value("minimumTps").toDouble(), live.value("peakMspt").toDouble());
        server->stop();
        if (!until([&] { return server->state() == State::Offline; }, 28000)
            || task("restore", {{"backup", liveId}}) != "Completed")
            return failure("Could not restore the captured live database offline.");
        const auto bootLine = server->sequence();
        server->start();
        if (!until([&] { return server->state() == State::Online && server->session() != liveSession
            && server->companion().supports("telemetry"); }, 60000)
            || std::none_of(server->logs().begin(), server->logs().end(), [bootLine](const auto &line) {
                return line->sequence > bootLine && line->message.contains("Level Name: App imported world");
            }))
            return failure("Bedrock failed to load the database recovered from the live backup.");
        std::fprintf(stderr, "Bedrock reopened the live backup database after an offline restore.\n");
        if (!until([&]{
            const auto snapshot = server->companion().snapshot();
            return snapshot.value("tps").isDouble() && snapshot.value("mspt").isDouble();
        },10000))
            return failure("The companion did not report gameplay telemetry after scheduled restart.");
        const auto snapshot = server->companion().snapshot();
        const auto launcherPid = server->pid();
        const auto established = server->sequence();
        if (!server->submitCommand("restart") || server->state() != State::Restarting
            || !until([&] {
                return server->state() == State::Online && std::ranges::any_of(server->logs(), [&](const auto &entry) {
                    return entry->sequence > established && entry->message.contains("Server is restarting...");
                });
            }, 60000) || server->pid() != launcherPid
            || !until([&] { return server->companion().snapshot().value("tps").isDouble(); }, 15000))
            return failure("Endstone-owned restart or companion reconnect failed.");
        std::fprintf(stderr, "Endstone restarted through the original launcher and restored telemetry.\n");
        std::fprintf(stderr,"Phase 8 real recovery: %.2f TPS, %.3f MSPT after offline restore and scheduled restart.\n",
            snapshot.value("tps").toDouble(),snapshot.value("mspt").toDouble());
        server->stop();
        if (!until([&]{ return server->state() == State::Offline; },28000))
            return failure("The restored server did not stop.");
    }
    if (!bridgeDll.isEmpty() && qEnvironmentVariableIsSet("ENDSTONE_TEST_TELEMETRY_CADENCES")) {
        for (const int interval : telemetry::intervalsMs) {
            QSettings().setValue("companion/interval", interval);
            server->start();
            if (!until([&] {
                return server->state() == State::Online && server->companion().supports("fast_telemetry")
                    && server->companion().snapshot().value("sampleIntervalMs").toInt() == interval;
            }, 35000))
                return failure("Companion did not start with the requested benchmark cadence.");
            auto &companion = server->companion();
            int snapshots = 0;
            qint64 last = companion.snapshot().value("time").toInteger();
            const auto capture = QObject::connect(&companion, &CompanionConnection::snapshotChanged, &companion, [&] {
                const auto observed = companion.snapshot().value("time").toInteger();
                if (observed > last) {
                    last = observed;
                    ++snapshots;
                }
            });
            const auto label = QStringLiteral("at %1 ms companion cadence").arg(interval);
            const bool profileOk = idleProfile(qPrintable(label), qMax(6000, 3 * interval + 400));
            QObject::disconnect(capture);
            std::fprintf(stderr, "Companion cadence %d ms: %d snapshots with distinct ascending timestamps.\n",
                interval, snapshots);
            if (!profileOk || snapshots < 2)
                return failure("Companion cadence benchmark did not obtain repeated live readings.");
            server->stop();
            if (!until([&] { return server->state() == State::Offline; }, 28000))
                return failure("Server did not stop after a companion cadence trial.");
        }
    }
    if (optimizer) {
        const auto installed = content::inspectPlugin(runtimeDir.filePath("plugins/" + optimizerBinary), server->definition(), false);
        if (!content::changePlugin(server->definition(), installed, true).isEmpty()
            || QFileInfo::exists(installed.path) || content::boundedRead(optimizerData, 256) != dataMarker)
            return failure("Optimizer removal failed to preserve data or delete the selected binary.");
        std::fprintf(stderr, "Verified Optimizer removal retained its data.\n");
    }
    const auto toml = runtimeDir.filePath("endstone.toml");
    if (!content::saveBytes(toml, "[broken\nvalue =\n"))
        return failure("Could not stage a malformed TOML fixture.");
    server->start();
    if (!until([&] { return server->state() == State::Error && !server->running(); }, 60000)
        || !server->detail().contains("could not parse endstone.toml"))
        return failure("The invalid TOML startup failed to surface an actionable diagnostic.");
    std::fprintf(stderr, "Manager detected invalid Endstone TOML during isolated startup.\n");
    return 0;
}
