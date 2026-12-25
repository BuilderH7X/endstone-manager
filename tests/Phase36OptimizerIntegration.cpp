#include "ipc/OptimizerConnection.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerManager.hpp"
#include "services/OptimizerIntegration.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/OptimizationPage.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <cstdio>

namespace {
bool check(bool ok, const char *msg)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        return false;
    }
    return true;
}

void pumpUntil(int maxMs, const std::function<bool()> &pred)
{
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < maxMs) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

void writeFramed(QLocalSocket *sock, const QJsonObject &obj)
{
    const QByteArray framed = optimizer_ipc::encodeFrame(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    sock->write(framed);
    sock->flush();
}
} // namespace

int runPhase36OptimizerIntegration(const QStringList &)
{
    bool ok = true;

    // 1. RFC 4231 Test Case 2 HMAC-SHA256 interoperability with Optimizer C++20 implementation.
    ok &= check(optimizer_ipc::hmacSha256Hex("Jefe", "what do ya want for nothing?")
                == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
                "Manager HMAC-SHA256 matches RFC 4231 Test Case 2");

    // 2. Real QLocalServer mock speaking eo-manager-ipc/v1
    const QString endpoint = QStringLiteral("eo_mgr_p36_%1").arg(optimizer_ipc::randomHex(8));
    const QString secretHex = optimizer_ipc::randomHex(32);
    const QString sessionId = optimizer_ipc::randomHex(16);
    const QString serverId = QStringLiteral("aabbccddeeff0011");

#ifdef Q_OS_WIN
    const QString listenTarget = endpoint;
#else
    const QString listenTarget = QStringLiteral("/tmp/eo-ipc-%1.sock").arg(endpoint);
    QLocalServer::removeServer(listenTarget);
#endif
    QLocalServer server;
    ok &= check(server.listen(listenTarget), "QLocalServer listening for Optimizer IPC test");

    bool rejectAuth = false;
    bool wrongProto = false;
    int handshakeCount = 0;

    QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
        auto *sock = server.nextPendingConnection();
        auto buf = std::make_shared<QByteArray>();
        auto clientNonce = std::make_shared<QByteArray>();
        auto serverNonce = std::make_shared<QByteArray>(optimizer_ipc::randomHex(32).toLatin1());
        QObject::connect(sock, &QLocalSocket::readyRead, sock, [&, sock, buf, clientNonce, serverNonce] {
            buf->append(sock->readAll());
            while (buf->size() >= 4) {
                const auto *b = reinterpret_cast<const unsigned char *>(buf->constData());
                const quint32 len = (quint32(b[0]) << 24) | (quint32(b[1]) << 16) | (quint32(b[2]) << 8) | quint32(b[3]);
                if (static_cast<quint32>(buf->size()) < 4 + len) return;
                const QByteArray body = buf->mid(4, static_cast<qsizetype>(len));
                buf->remove(0, 4 + static_cast<qsizetype>(len));
                const auto msg = QJsonDocument::fromJson(body).object();
                const QString type = msg.value("type").toString();
                if (type == "hello") {
                    if (wrongProto) {
                        writeFramed(sock, {{"type", "error"}, {"code", "incompatible_protocol"}});
                        sock->disconnectFromServer();
                        return;
                    }
                    *clientNonce = msg.value("client_nonce").toString().toLatin1();
                    const QByteArray keyRaw = rejectAuth ? QByteArray::fromHex(QByteArray(64, '0')) : QByteArray::fromHex(secretHex.toLatin1());
                    const QString srvProof = optimizer_ipc::hmacSha256Hex(
                        keyRaw, optimizer_ipc::authTranscript("server", serverId.toLatin1(), sessionId.toLatin1(), *clientNonce, *serverNonce));
                    writeFramed(sock, {
                        {"type", "challenge"}, {"v", 1}, {"optimizer_version", "1.2.0"},
                        {"server_nonce", QString::fromLatin1(*serverNonce)}, {"proof", srvProof},
                    });
                } else if (type == "auth") {
                    ++handshakeCount;
                    writeFramed(sock, {{"type", "ready"}, {"v", 1}, {"optimizer_version", "1.2.0"},
                                       {"info", QJsonObject{{"gate_a_status", "unsupported"}, {"gate_b_status", "open"}}}});
                } else if (type == "request") {
                    const auto id = msg.value("id").toInteger();
                    const QString action = msg.value("action").toString();
                    if (action == "snapshot.get") {
                        writeFramed(sock, {{"type", "response"}, {"id", id}, {"ok", true}, {"code", "ok"},
                            {"payload", QJsonObject{
                                {"optimizer_version", "1.2.0"}, {"gate_a_status", "unsupported"},
                                {"gate_b_status", "open"}, {"durable_generation_verified", QJsonValue::Null},
                                {"world_preparation", QJsonObject{{"state", "idle"}, {"pause_reason", "none"}, {"targets", 0}}},
                                {"workers", QJsonObject{{"enabled", true}, {"worker_count", 3}}},
                                {"capabilities", QJsonObject{{"capabilities", QJsonArray{
                                    QJsonObject{{"id", "engine_acceleration_hooks"}, {"state", "unavailable"},
                                                {"detected", false}, {"supported", false}, {"validated", false}, {"enabled", false}}}}}},
                            }}});
                    } else if (action == "worldprep.about") {
                        writeFramed(sock, {{"type", "response"}, {"id", id}, {"ok", true}, {"code", "ok"},
                            {"payload", QJsonObject{{"upstream_author", "ozz (ozorical)"}}}});
                    } else if (action == "worldprep.areas") {
                        writeFramed(sock, {{"type", "response"}, {"id", id}, {"ok", true}, {"code", "ok"},
                            {"payload", QJsonObject{{"active_slots", QJsonArray{
                                QJsonObject{{"slot_name", "eo_prep0"}, {"cell_index", 3},
                                            {"loaded_chunks", 12}, {"expected_chunks", 16},
                                            {"stage", "settling"}, {"attempt", 1}}}}}}});
                    } else {
                        writeFramed(sock, {{"type", "response"}, {"id", id}, {"ok", true}, {"code", "ok"},
                            {"payload", QJsonObject{{"echo", action}}}});
                    }
                } else if (type == "ping") {
                    writeFramed(sock, {{"type", "pong"}});
                }
            }
        });
    });

    // 2a. Wrong HMAC secret rejected
    {
        rejectAuth = true;
        OptimizerConnection conn;
        conn.connectDirect(endpoint, secretHex, sessionId, serverId);
        pumpUntil(4000, [&] { return conn.state() == OptimizerConnection::State::AuthenticationFailed; });
        ok &= check(conn.state() == OptimizerConnection::State::AuthenticationFailed,
                    "Wrong HMAC secret transitions to AuthenticationFailed");
        conn.stop();
        rejectAuth = false;
    }

    // 2b. Incompatible protocol rejected
    {
        wrongProto = true;
        OptimizerConnection conn;
        conn.connectDirect(endpoint, secretHex, sessionId, serverId);
        pumpUntil(4000, [&] { return conn.state() == OptimizerConnection::State::Incompatible; });
        ok &= check(conn.state() == OptimizerConnection::State::Incompatible,
                    "Incompatible protocol transitions to Incompatible");
        conn.stop();
        wrongProto = false;
    }

    // 2c. Valid mutual auth, snapshot sync, and request/response correlation
    {
        OptimizerConnection conn;
        conn.connectDirect(endpoint, secretHex, sessionId, serverId);
        pumpUntil(4000, [&] { return conn.isConnected() && !conn.snapshot().isEmpty(); });
        ok &= check(conn.isConnected(), "Valid mutual HMAC handshake reaches Connected");
        ok &= check(conn.optimizerVersion() == "1.2.0" && conn.protocolVersion() == 1,
                    "Negotiated Optimizer v1.2.0 and IPC v1");
        ok &= check(conn.snapshot().value("gate_b_status").toString() == "open"
                    && conn.snapshot().value("durable_generation_verified").isNull(),
                    "Snapshot preserves Gate B open and null durability");
        bool gotAbout = false;
        QString author;
        conn.request("worldprep.about", {}, [&](bool reqOk, const QString &, const QJsonObject &payload) {
            gotAbout = reqOk;
            author = payload.value("upstream_author").toString();
        });
        pumpUntil(3000, [&] { return gotAbout; });
        ok &= check(gotAbout && author == "ozz (ozorical)", "Request/response correlation returns Chunkize attribution");

        // Regression test: retry() while already Connected cleanly re-authenticates (never stuck in Waiting/Offline)
        const int beforeRetryHandshakes = handshakeCount;
        conn.retry();
        pumpUntil(4000, [&] { return conn.isConnected() && handshakeCount > beforeRetryHandshakes; });
        ok &= check(conn.isConnected() && handshakeCount > beforeRetryHandshakes,
                    "retry() while Connected re-authenticates cleanly");
        conn.stop();
    }

    // 3. OptimizationPage 10-section UI, Gate A/B badges, offline button gating, seed auto-fill & areas table
    {
        QTemporaryDir temp;
        ok &= check(temp.isValid(), "Temp dir created for OptimizationPage test");
        const QString srvDir = temp.filePath("srv");
        QDir().mkpath(srvDir);
        QFile props(srvDir + "/server.properties");
        ok &= check(props.open(QIODevice::WriteOnly | QIODevice::Text), "Write test server.properties");
        props.write("level-name=test-world\nlevel-seed=4310926\n");
        props.close();

        ServerManager manager(temp.filePath("registry"));
        ServerDefinition def;
        def.name = QStringLiteral("Phase36 Test");
        def.directory = srvDir;
        def.workingDirectory = srvDir;
        def.executable = QApplication::applicationFilePath();
        QString savedId;
        const QString storeErr = manager.store(def, &savedId);
        ok &= check(storeErr.isEmpty(), "Store test server in manager");
        if (!savedId.isEmpty()) manager.select(savedId);

        MonitoringService monitor(manager);
        OptimizationPage page(manager, monitor);
        page.resize(1100, 720);
        ok &= check(page.findChild<QLabel *>("optimizerGateABadge") != nullptr, "Gate A badge present");
        ok &= check(page.findChild<QLabel *>("optimizerGateBBadge") != nullptr, "Gate B badge present");
        ok &= check(page.findChild<QLabel *>("chunkizeAttribution") != nullptr, "Chunkize attribution label present");
        ok &= check(page.findChild<QLabel *>("worldPrepGateBNotice") != nullptr, "World Prep Gate B honesty notice present");
        ok &= check(page.findChild<QPlainTextEdit *>("optimizationAdvisorReport") != nullptr, "Legacy report widget preserved");
        auto *seedEdit = page.findChild<QLineEdit *>("worldPrepSeedEdit");
        ok &= check(seedEdit != nullptr && seedEdit->text() == "4310926", "World Prep seed auto-fills from server.properties");
        auto *reconnectBtn = page.findChild<QPushButton *>("optimizerReconnectIpcBtn");
        ok &= check(reconnectBtn != nullptr && reconnectBtn->isEnabled(), "Reconnect IPC button enabled when server selected");
        auto *addonTable = page.findChild<QTableWidget *>("optimizerAddonTable");
        ok &= check(addonTable != nullptr && addonTable->columnCount() == 6, "Add-on table includes Mean/Median/p95 columns");
        for (const auto &sec : {"overview", "addons", "workload", "autotune", "diagnostics",
                                "workers", "worldprep", "reports", "capabilities", "config"}) {
            page.openSection(QString::fromLatin1(sec));
            ok &= check(page.currentSection() == QString::fromLatin1(sec), "Section tab navigation works");
        }

        // Connect real mock IPC to active server and verify wpAreasTable populates
        auto *proc = manager.active();
        ok &= check(proc != nullptr, "Active server process present");
        if (proc) {
            proc->optimizer().connectDirect(endpoint, secretHex, sessionId, serverId);
            pumpUntil(4000, [&] { return proc->optimizer().isConnected(); });
            page.openSection(QStringLiteral("worldprep"));
            auto *areasTable = page.findChild<QTableWidget *>("worldPrepAreasTable");
            pumpUntil(3000, [&] { return areasTable && areasTable->rowCount() == 1; });
            ok &= check(areasTable && areasTable->rowCount() == 1
                        && areasTable->item(0, 0) && areasTable->item(0, 0)->text() == "eo_prep0",
                        "World Prep areas table populates from worldprep.areas IPC response");
            proc->optimizer().stop();
            pumpUntil(1000, [&] { return !proc->optimizer().isConnected(); });
            ok &= check(areasTable && areasTable->rowCount() == 0, "World Prep areas table clears when IPC goes offline");
        }
    }
    server.close();

    std::printf("phase36-optimizer-integration: %s\n", ok ? "PASSED" : "FAILED");
    return ok ? 0 : 1;
}
