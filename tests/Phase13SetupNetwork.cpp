#include "content/ConfigSchema.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "server/ServerManager.hpp"
#include "services/NetworkDoctor.hpp"
#include "ui/pages/NetworkDoctorDialog.hpp"
#include "ui/pages/ServerWizard.hpp"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <cstdio>

namespace {
int failSetup(const QString &msg)
{
    std::fprintf(stderr, "Phase13SetupNetwork FAILED: %s\n", qPrintable(msg));
    return 1;
}

ServerDefinition makeServer(const QString &name, const QString &dir, const QString &exe)
{
    ServerDefinition d;
    d.name = name;
    d.directory = dir;
    d.workingDirectory = dir;
    d.executable = exe;
    d.minecraft = QStringLiteral("1.26.70.3");
    d.endstone = QStringLiteral("0.11.17");
    d.port = 19132;
    d.ipv6Port = 19133;
    return d;
}
} // namespace

int runPhase13SetupNetwork()
{
    QTemporaryDir temp;
    if (!temp.isValid()) return failSetup("Failed to create temp directory.");
    const QDir root(temp.path());
    const QString exe = root.filePath(
#ifdef Q_OS_WIN
        "bedrock_fixture.exe"
#else
        "bedrock_fixture"
#endif
    );
    content::saveBytes(exe, "fixture");

    // 1. Address classification (private + CGNAT 100.64.0.0/10 vs public)
    if (!network::isPrivateIpv4(QStringLiteral("192.168.1.25"))
        || !network::isPrivateIpv4(QStringLiteral("10.0.0.5"))
        || network::isPrivateIpv4(QStringLiteral("198.51.100.42"))
        || !network::isCgnatIpv4(QStringLiteral("100.64.12.8"))
        || !network::isCgnatIpv4(QStringLiteral("100.127.255.1"))
        || network::isCgnatIpv4(QStringLiteral("100.128.0.1"))
        || network::isCgnatIpv4(QStringLiteral("198.51.100.42")))
        return failSetup("Private / CGNAT IPv4 classification failed.");

    // 2. Hosting modes & real-world missing NetherNet server-public-ip check
    const ServerDefinition srvDef = makeServer(QStringLiteral("NetCheck"), root.path(), exe);
    const ServerProperties nethernetNoPublicIp{
        {QStringLiteral("transport"), QStringLiteral("nethernet")},
        {QStringLiteral("server-port"), QStringLiteral("44132")},
        {QStringLiteral("server-portv6"), QStringLiteral("44133")},
        {QStringLiteral("online-mode"), QStringLiteral("true")}
    };
    const auto internetMissingReport = network::diagnoseServerNetwork(
        srvDef, nethernetNoPublicIp, {}, network::HostingMode::Internet, {},
        QStringLiteral("198.51.100.42"), QStringLiteral("100.65.1.10"), false, false);

    bool sawMissingPublicIpFail = false, sawCgnatWarn = false, sawExternalUnverified = false;
    for (const auto &c : internetMissingReport.checks) {
        if (c.id == QLatin1String("nethernet-public-ip") && c.status == network::CheckStatus::Fail)
            sawMissingPublicIpFail = true;
        if (c.id == QLatin1String("cgnat") && c.status == network::CheckStatus::Warning)
            sawCgnatWarn = true;
        if (c.id == QLatin1String("external-udp-truth") && c.status == network::CheckStatus::Unverified)
            sawExternalUnverified = true;
    }
    if (!sawMissingPublicIpFail || !sawCgnatWarn || !internetMissingReport.suspectedCgnat || !sawExternalUnverified)
        return failSetup("Internet NetherNet missing public IP, CGNAT, or external-UDP honesty check failed.");

    // LAN-only keeps server-public-ip optional (Pass!)
    const auto lanReport = network::diagnoseServerNetwork(
        srvDef, nethernetNoPublicIp, {}, network::HostingMode::Lan, {}, {}, {}, false, false);
    for (const auto &c : lanReport.checks) {
        if (c.id == QLatin1String("nethernet-public-ip") && c.status != network::CheckStatus::Pass)
            return failSetup("LAN hosting must keep blank server-public-ip optional.");
    }

    // DuckDNS hostname in server-public-ip must fail validation & Doctor check
    ServerProperties badDuckIp = nethernetNoPublicIp;
    badDuckIp.insert(QStringLiteral("server-public-ip"), QStringLiteral("my-world.duckdns.org"));
    const auto duckHostReport = network::diagnoseServerNetwork(
        srvDef, badDuckIp, {}, network::HostingMode::Internet, {}, {}, {}, false, false);
    bool rejectedDuckHost = false;
    for (const auto &c : duckHostReport.checks) {
        if (c.id == QLatin1String("nethernet-public-ip") && c.status == network::CheckStatus::Fail)
            rejectedDuckHost = true;
    }
    if (!rejectedDuckHost)
        return failSetup("Network Doctor must reject hostname in server-public-ip.");

    // Recommendation builder preserves existing keys cleanly
    const auto rec = network::buildNetherNetRecommendation(nethernetNoPublicIp, QStringLiteral("198.51.100.42"));
    if (rec.value(QStringLiteral("server-public-ip")) != QLatin1String("198.51.100.42")
        || rec.value(QStringLiteral("transport")) != QLatin1String("nethernet")
        || rec.value(QStringLiteral("server-udp-ports")) != QLatin1String("44132"))
        return failSetup("buildNetherNetRecommendation produced unexpected values.");

    // 3. Firewall plans & sanitization (reject injection)
    const auto winPlan = network::buildWindowsFirewallPlan(srvDef, nethernetNoPublicIp);
    if (!winPlan.error.isEmpty() || winPlan.addRuleArgs.isEmpty() || winPlan.removeRuleArgs.isEmpty())
        return failSetup("buildWindowsFirewallPlan failed for clean executable.");
    ServerDefinition badExeDef = srvDef;
    badExeDef.executable = root.filePath("bad & echo owned.exe");
    const auto badPlan = network::buildWindowsFirewallPlan(badExeDef, nethernetNoPublicIp);
    if (badPlan.error.isEmpty())
        return failSetup("Unsafe shell metacharacter in firewall plan was not rejected.");
    const auto linuxPlan = network::buildLinuxFirewallGuidance(srvDef, nethernetNoPublicIp);
    if (linuxPlan.manualCommands.isEmpty())
        return failSetup("buildLinuxFirewallGuidance returned empty commands.");

    // 4. DuckDNS validation, secret redaction & local DDNS persistence
    if (!network::isValidDuckDnsSubdomain(QStringLiteral("my-realm.duckdns.org"))
        || network::normalizeDuckDnsDomain(QStringLiteral("My-Realm.duckdns.org")) != QStringLiteral("my-realm")
        || network::isValidDuckDnsSubdomain(QStringLiteral("bad host;rm -rf")))
        return failSetup("DuckDNS domain validation failed.");

    const QString secret = QStringLiteral("super-secret-ddns-token-xyz");
    const QString redacted = network::redactNetworkSecrets(
        QStringLiteral("GET /update?domains=test&token=super-secret-ddns-token-xyz failed"), secret);
    if (redacted.contains(secret))
        return failSetup("Secret redaction leaked token.");

    network::DdnsConfig ddns;
    ddns.provider = QStringLiteral("duckdns");
    ddns.hostname = QStringLiteral("test-realm.duckdns.org");
    ddns.enabled = true;
    ddns.monitorChanges = true;
    const QString storeDataDir = root.filePath("appdata");
    if (!network::saveDdnsConfig(QStringLiteral("srv-alpha"), ddns, secret, storeDataDir).isEmpty())
        return failSetup("Failed to save DDNS config.");
    QString loadedToken;
    const auto loadedDdns = network::loadDdnsConfig(QStringLiteral("srv-alpha"), storeDataDir, &loadedToken);
    if (!loadedDdns.enabled || loadedDdns.hostname != ddns.hostname || loadedToken != secret)
        return failSetup("Loaded DDNS config or protected token did not match saved state.");

    // Verify insecure HTTP public endpoint rejection
    bool rejectedInsecure = false;
    network::fetchPublicIpAsync(nullptr, [&](const QString &, const QString &err) {
        if (!err.isEmpty()) rejectedInsecure = true;
    }, QStringLiteral("http://example.com/ip"));
    if (!rejectedInsecure)
        return failSetup("Non-HTTPS public IP endpoint was not rejected.");

    // Deterministic localhost HTTP mock fixture for Public IP discovery & DuckDNS update
    QTcpServer mockServer;
    if (!mockServer.listen(QHostAddress::LocalHost, 0))
        return failSetup("Failed to start localhost mock HTTP server.");
    QString lastRequest;
    QObject::connect(&mockServer, &QTcpServer::newConnection, &mockServer, [&] {
        while (auto *sock = mockServer.nextPendingConnection()) {
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, &lastRequest] {
                const QByteArray req = sock->readAll();
                lastRequest = QString::fromUtf8(req);
                const QByteArray body = req.contains("/ip") ? QByteArray("198.51.100.77") : QByteArray("OK");
                const QByteArray resp = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: "
                    + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                sock->write(resp);
                sock->disconnectFromHost();
            });
            QObject::connect(sock, &QTcpSocket::disconnected, sock, &QTcpSocket::deleteLater);
        }
    });

    QString fetchedIp, fetchErr;
    QEventLoop loop1;
    network::fetchPublicIpAsync(&mockServer, [&](const QString &ip, const QString &err) {
        fetchedIp = ip;
        fetchErr = err;
        loop1.quit();
    }, QStringLiteral("http://127.0.0.1:%1/ip").arg(mockServer.serverPort()));
    QTimer::singleShot(3000, &loop1, &QEventLoop::quit);
    loop1.exec();
    if (!fetchErr.isEmpty() || fetchedIp != QStringLiteral("198.51.100.77"))
        return failSetup(QStringLiteral("Mock public IP fetch failed: %1 %2").arg(fetchedIp, fetchErr));

    bool duckOk = false;
    QString duckMsg;
    QEventLoop loop2;
    network::updateDuckDnsAsync(QStringLiteral("test-realm.duckdns.org"), secret, fetchedIp, &mockServer,
        [&](bool ok, const QString &msg) {
            duckOk = ok;
            duckMsg = msg;
            loop2.quit();
        }, QStringLiteral("http://127.0.0.1:%1/update").arg(mockServer.serverPort()));
    QTimer::singleShot(3000, &loop2, &QEventLoop::quit);
    loop2.exec();
    if (!duckOk || duckMsg.contains(secret) || !lastRequest.contains("domains=test-realm"))
        return failSetup("Mock DuckDNS update failed or exposed secret.");

    // 5. NetworkDoctorDialog & ServerWizard UI + presets + RTL checks
    const QString regDir = root.filePath("registry");
    const QString srvDir = root.filePath("srv1");
    root.mkpath("srv1");
    content::saveBytes(QDir(srvDir).filePath("server.properties"),
        "server-name=WizardTest\nserver-port=19132\nserver-portv6=19133\ntransport=nethernet\n");
    ServerManager manager(regDir);
    QString srvId;
    if (!manager.store(makeServer(QStringLiteral("WizardTest"), srvDir, exe), &srvId).isEmpty())
        return failSetup("ServerManager::store failed in Phase13 test.");

    const auto *srvProc = manager.find(srvId);
    NetworkDoctorDialog doctorDialog(manager, srvProc->definition(), {}, Theme::make(false), false);
    doctorDialog.setHostingModeForTesting(network::HostingMode::Internet);
    doctorDialog.runDiagnosticsNow(false, false);
    if (doctorDialog.report().checks.isEmpty())
        return failSetup("NetworkDoctorDialog produced empty checks.");
    doctorDialog.setLayoutDirection(Qt::RightToLeft);
    QApplication::processEvents();

    ServerWizard wiz(manager, ServerWizard::Mode::Create, {}, Theme::make(true), false, nullptr);
    wiz.applyPresetForTesting(QStringLiteral("creative"));
    const auto wizProps = wiz.collectedPropertiesForTesting();
    if (wizProps.value("gamemode") != QStringLiteral("creative")
        || wizProps.value("allow-cheats") != QStringLiteral("true")
        || wizProps.value("online-mode") != QStringLiteral("true"))
        return failSetup("ServerWizard preset application failed.");

    std::fprintf(stderr, "Phase13SetupNetwork PASSED (address classification, NetherNet/CGNAT, firewall sanitization, DuckDNS secret redaction, mock HTTP, NetworkDoctor & ServerWizard checks passed).\n");
    return 0;
}
