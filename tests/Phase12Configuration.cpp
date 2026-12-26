#include "content/ConfigSchema.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "server/ServerManager.hpp"
#include "services/Gamerules.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ConfigurationWorkspace.hpp"
#include "ui/pages/GamerulesPage.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

namespace {
int failConfig(const QString &msg)
{
    std::fprintf(stderr, "Phase12Configuration FAILED: %s\n", qPrintable(msg));
    return 1;
}

ServerDefinition makeDummyServer(const QString &id, const QString &name, const QString &dir,
                                 const QString &exePath, const QString &mcVer = QStringLiteral("1.26.70.3"),
                                 const QString &endstone = QStringLiteral("0.11.17"),
                                 const QString &levi = {})
{
    ServerDefinition def;
    def.id = id;
    def.name = name;
    def.directory = dir;
    def.workingDirectory = dir;
    def.executable = exePath;
    def.minecraft = mcVer;
    def.endstone = endstone;
    def.leviLamina = levi;
    def.port = 19132;
    def.ipv6Port = 19133;
    return def;
}
} // namespace

int runPhase12Configuration()
{
    QTemporaryDir tempRoot;
    if (!tempRoot.isValid()) return failConfig("Failed to create temp directory.");
    const QDir rootDir(tempRoot.path());

    // 1. Version-aware schema tests (1.19 omits NetherNet keys; 1.26.70 includes them)
    const auto oldSchema = content::serverPropertySchemaForVersion(QStringLiteral("1.19.80"), QStringLiteral("bds"));
    const auto modernSchema = content::serverPropertySchemaForVersion(QStringLiteral("1.26.70"), QStringLiteral("endstone"));
    const auto hasKey = [](const QList<content::PropertySpec> &list, const QString &key) {
        for (const auto &s : list) if (s.key == key) return true;
        return false;
    };
    if (hasKey(oldSchema, QStringLiteral("server-public-ip"))
        || !hasKey(modernSchema, QStringLiteral("server-public-ip"))
        || !hasKey(modernSchema, QStringLiteral("server-udp-ports"))
        || !hasKey(modernSchema, QStringLiteral("transport")))
        return failConfig("Version-aware schema gating for NetherNet keys failed.");

    // Search synonyms without widget creation
    if (content::searchSchema(modernSchema, QStringLiteral("public ip")).isEmpty()
        || content::searchSchema(modernSchema, QStringLiteral("simulation")).isEmpty()
        || content::searchSchema(modernSchema, QStringLiteral("threads")).isEmpty()
        || content::searchSchema(modernSchema, QStringLiteral("max players")).isEmpty())
        return failConfig("Schema synonym search failed.");

    // 2. Comments, blank lines, unknown keys, CRLF + BOM, values with '=', duplicate keys
    const QByteArray sampleProps =
        "\xEF\xBB\xBF# Vendor header\r\n"
        "\r\n"
        "; Secondary comment\r\n"
        "server-name=Test=Server\r\n"
        "max-players=10\r\n"
        "max-players=16\r\n"
        "future-unknown-flag=preserve_me\r\n";

    const auto dups = content::findDuplicateKeys(sampleProps);
    if (dups.size() != 1 || dups.first().key != QStringLiteral("max-players") || dups.first().values.size() != 2)
        return failConfig("Duplicate key detection failed.");

    const QByteArray deduped = content::deduplicateKeys(sampleProps, {{QStringLiteral("max-players"), QStringLiteral("16")}});
    if (!content::findDuplicateKeys(deduped).isEmpty())
        return failConfig("Duplicate key resolution left duplicate lines.");
    const QByteArray patched = content::patchProperties(deduped, {{QStringLiteral("server-name"), QStringLiteral("Renamed")}});
    if (!patched.startsWith(QByteArray::fromHex("efbbbf")))
        return failConfig("patchProperties lost UTF-8 BOM.");
    if (!patched.contains("\r\n"))
        return failConfig("patchProperties lost CRLF endings.");
    if (!patched.contains("# Vendor header") || !patched.contains("; Secondary comment"))
        return failConfig("patchProperties lost comments.");
    if (!patched.contains("future-unknown-flag=preserve_me") || !patched.contains("server-name=Renamed"))
        return failConfig("patchProperties lost unknown key or updated value.");

    // Security input checks: embedded NUL, invalid UTF-8, traversal, hostname in server-public-ip
    if (content::validateConfig(QStringLiteral("server.properties"), QByteArray("server-name=bad\0val", 19)).isEmpty())
        return failConfig("NUL byte check failed.");
    if (content::validateConfig(QStringLiteral("server.properties"), QByteArray("\xFF\xFE\xFD")).isEmpty())
        return failConfig("Invalid UTF-8 check failed.");
    if (content::validateConfig(QStringLiteral("server.properties"), "server-public-ip=example.duckdns.org\n").isEmpty())
        return failConfig("DuckDNS hostname in server-public-ip must be rejected.");
    if (!content::validateConfig(QStringLiteral("server.properties"), "transport=nethernet\nserver-public-ip=198.51.100.42\nserver-udp-ports=19132-19134, 19140\nserver-ip=\n").isEmpty())
        return failConfig("Valid NetherNet literals & port ranges were wrongly rejected.");
    if (content::validateConfig(QStringLiteral("server.properties"), "server-udp-ports=19140-19130\n").isEmpty())
        return failConfig("Inverted UDP port range must be rejected.");
    if (content::validateConfig(QStringLiteral("server.properties"), "level-name=../../escape\n").isEmpty())
        return failConfig("Path traversal in level-name must be rejected.");
    if (content::validateConfig(QStringLiteral("server.properties"), "online-mode=false\nallow-list=true\n").isEmpty())
        return failConfig("online-mode=false + allow-list=true must be rejected.");

    // 3. ServerManager + atomic save, rollback, history, import/export, port conflict checks
    const QString regDir = rootDir.filePath("registry");
    const QString s1Dir = rootDir.filePath("srv1");
    const QString s2Dir = rootDir.filePath("srv2");
    rootDir.mkpath("srv1");
    rootDir.mkpath("srv2");
    const QString dummyExe = rootDir.filePath("fixture.exe");
    content::saveBytes(dummyExe, "placeholder");
    content::saveBytes(QDir(s1Dir).filePath("server.properties"),
        "server-name=Alpha\nmax-players=10\nserver-port=19132\nserver-portv6=19133\ntransport=nethernet\nrcon-password=TopSecret123\ncustom-unknown=hello\n");
    content::saveBytes(QDir(s2Dir).filePath("server.properties"),
        "server-name=Beta\nserver-port=19132\nserver-portv6=19135\n");

    ServerManager manager(regDir);
    QString id1, id2;
    const auto err1 = manager.store(makeDummyServer(QString{}, QStringLiteral("Alpha"), s1Dir, dummyExe), &id1);
    const auto err2 = manager.store(makeDummyServer(QString{}, QStringLiteral("Beta"), s2Dir, dummyExe), &id2);
    if (!err1.isEmpty() || !err2.isEmpty())
        return failConfig(QStringLiteral("Server registration failed: %1 %2").arg(err1, err2));

    // Port conflicts (offline potential conflict + NetherNet external missing server-public-ip)
    const auto *srv1 = manager.find(id1);
    const auto *srv2 = manager.find(id2);
    if (!srv1 || !srv2) return failConfig("Registered servers not found.");
    const auto s1Props = content::properties(content::readConfig(s1Dir, QStringLiteral("server.properties")).original);
    const auto netFindings = content::checkPortConflicts(srv1->definition(), s1Props, manager.servers(), true, false);
    bool sawPotentialOffline = false, sawMissingPublicIp = false;
    for (const auto &f : netFindings) {
        if (f.severity == content::PortConflictFinding::Severity::PotentialOffline && f.port == 19132)
            sawPotentialOffline = true;
        if (f.key == QStringLiteral("server-public-ip"))
            sawMissingPublicIp = true;
    }
    if (!sawPotentialOffline || !sawMissingPublicIp)
        return failConfig("Offline duplicate port classification or NetherNet missing server-public-ip warning missing.");

    // Export masks secret + Import skips target-specific & warns mismatch
    content::ConfigDraft d1;
    d1.load(srv1->definition(), content::readConfig(s1Dir, QStringLiteral("server.properties")));
    const QByteArray exported = content::exportProperties(d1, {}, false);
    if (exported.contains("TopSecret123"))
        return failConfig("exportProperties leaked sensitive line.");
    const auto impPlan = content::planImportProperties(exported, srv2->definition(), QStringLiteral("levilamina"), QStringLiteral("1.26.60.6"));
    if (!impPlan.error.isEmpty() || impPlan.warnings.isEmpty()
        || impPlan.proposed.contains("server-port") || impPlan.proposed.contains("level-name"))
        return failConfig("Import plan failed to protect target-bound keys or warn on loader mismatch.");

    // 4. UI integration: ConfigurationWorkspace sections, sync, invalid raw draft preservation, server switch isolation, save, external change, RTL
    manager.select(id1);
    ConfigurationWorkspace workspace(manager);
    workspace.resize(1120, 760);

    // Search works even before sections are lazily created
    workspace.searchForTesting(QStringLiteral("public ip"));
    if (workspace.searchResultCountForTesting() < 1)
        return failConfig("Settings search did not match before visiting Network tab.");

    workspace.setPropertyForTesting(QStringLiteral("max-players"), QStringLiteral("24"));
    if (workspace.draftDirtyCountForTesting() != 1)
        return failConfig("Dirty counter did not track single structured edit.");

    // Synchronize invalid raw bytes -> preserve invalid raw text without wiping draft
    workspace.openSection(QStringLiteral("advanced"));
    workspace.setRawTextForTesting("bad_line_without_equals\nserver-name=KeptInvalid");
    if (workspace.draftPropertyForTesting(QStringLiteral("max-players")) != QStringLiteral("24"))
        return failConfig("Temporarily invalid raw text destroyed structured draft state.");

    // Switch to srv2 -> draft isolation check
    manager.select(id2);
    if (workspace.draftDirtyCountForTesting() != 0)
        return failConfig("Draft dirtiness leaked to second server.");
    manager.select(id1);
    if (workspace.draftDirtyCountForTesting() < 1)
        return failConfig("Switching back lost first server unsaved draft.");

    // Restore valid change and commit cleanly -> history recorded -> rollback verified
    workspace.setRawTextForTesting(content::readConfig(s1Dir, QStringLiteral("server.properties")).original);
    workspace.setPropertyForTesting(QStringLiteral("max-players"), QStringLiteral("24"));
    workspace.setPropertyForTesting(QStringLiteral("server-public-ip"), QStringLiteral("198.51.100.42"));
    if (const QString saveErr = workspace.reviewAndCommitForTesting(true); !saveErr.isEmpty())
        return failConfig(QStringLiteral("Commit failed: %1").arg(saveErr));

    const auto afterSave = content::readConfig(s1Dir, QStringLiteral("server.properties"));
    const auto afterProps = content::properties(afterSave.original);
    if (afterProps.value("max-players") != "24" || afterProps.value("server-public-ip") != "198.51.100.42"
        || afterProps.value("custom-unknown") != "hello")
        return failConfig("Saved server.properties lost expected changes or unknown property.");

    const auto history = content::loadConfigHistory(s1Dir);
    if (history.isEmpty() || content::readConfigRevisionBytes(s1Dir, history.first().id).isEmpty())
        return failConfig("Configuration revision history was not persisted.");

    if (!content::Transaction::rollbackLatest(s1Dir).isEmpty())
        return failConfig("Transaction rollback failed.");
    if (content::properties(content::readConfig(s1Dir, QStringLiteral("server.properties")).original).value("max-players") != "10")
        return failConfig("Rollback did not restore original max-players=10.");

    // External modification preserves dirty draft
    workspace.setPropertyForTesting(QStringLiteral("server-name"), QStringLiteral("UnsavedUserDraft"));
    workspace.simulateExternalChangeForTesting("server-name=DiskExternal\nmax-players=12\nserver-port=19132\nserver-portv6=19133\n");
    if (workspace.draftPropertyForTesting(QStringLiteral("server-name")) != QStringLiteral("UnsavedUserDraft"))
        return failConfig("External file modification overwrote unsaved draft.");

    // Verify all 5 sections instantiate cleanly (performance moved to PerformanceWorkspace -> tuning)
    for (const auto &sec : {"general", "gameplay", "network", "gamerules", "advanced"}) {
        workspace.openSection(QString::fromLatin1(sec));
        QApplication::processEvents();
        if (workspace.currentSection() != QLatin1String(sec))
            return failConfig(QStringLiteral("Could not switch to section %1").arg(QLatin1String(sec)));
    }
    workspace.setAppearance(Theme::make(true), false);
    workspace.setLayoutDirection(Qt::RightToLeft);
    QApplication::processEvents();

    // 5. Game Rules verification
    if (!gamerulesSupported(srv1->definition()) || gamerulesSupported(makeDummyServer("l", "L", s2Dir, dummyExe, "1.26.60.6", {}, "0.18.0")))
        return failConfig("gamerulesSupported check failed.");
    if (gamerulesUnavailableReason(srv1->definition(), false).isEmpty())
        return failConfig("Offline gamerule reason missing.");
    GamerulesPage grPage(manager);
    if (grPage.ruleCountForTesting() < 12)
        return failConfig("Expected expanded Bedrock game rule catalog.");
    // Offline server starts in Offline state; live reading for wrong server or zero session rejected
    if (grPage.stateForRuleForTesting(QStringLiteral("keepinventory")) != GamerulesPage::RuleState::Offline)
        return failConfig("Expected Offline state for stopped Endstone server.");
    if (grPage.applyLiveReadingForTesting(id2, 1, QStringLiteral("keepinventory"), QStringLiteral("keepinventory = true")))
        return failConfig("Stale/mismatched server live reading should be ignored.");
    if (!grPage.applyLiveReadingForTesting(id1, 1, QStringLiteral("keepinventory"), QStringLiteral("keepinventory = true"))
        || grPage.stateForRuleForTesting(QStringLiteral("keepinventory")) != GamerulesPage::RuleState::Confirmed
        || grPage.valueForRuleForTesting(QStringLiteral("keepinventory")) != QStringLiteral("true"))
        return failConfig("Confirmed live game rule reading failed.");

    // 6. Config parsing, patching & search latency benchmarks (60-key & 1000-key fixtures)
    auto makeSynth = [](int keys) {
        QByteArray b("# Synthetic properties fixture\n");
        for (int i = 0; i < keys; ++i)
            b += QByteArray("synthetic-prop-") + QByteArray::number(i) + "=" + QByteArray::number(i) + "\n";
        b += "server-port=19132\nserver-portv6=19133\nmax-players=10\nlevel-name=Bedrock level\n";
        return b;
    };
    const QByteArray fixture60 = makeSynth(60);
    const QByteArray fixture1000 = makeSynth(1000);
    QElapsedTimer timer;
    timer.start();
    const auto p60 = content::patchProperties(fixture60, {{"max-players", "20"}});
    const auto e60 = content::validateConfig(QStringLiteral("server.properties"), p60);
    const qint64 us60 = timer.nsecsElapsed() / 1000;
    timer.restart();
    const auto p1000 = content::patchProperties(fixture1000, {{"max-players", "20"}});
    const auto e1000 = content::validateConfig(QStringLiteral("server.properties"), p1000);
    const qint64 us1000 = timer.nsecsElapsed() / 1000;
    timer.restart();
    const auto searchHits = content::searchSchema(modernSchema, QStringLiteral("port"));
    const qint64 usSearch = timer.nsecsElapsed() / 1000;
    if (!e60.isEmpty() || !e1000.isEmpty() || searchHits.isEmpty())
        return failConfig("Synthetic fixture validation/search failed.");

    std::fprintf(stderr, "Config benchmark: 60-key patch+validate=%lld us, 1000-key patch+validate=%lld us, schema search=%lld us (%d hits)\n",
        static_cast<long long>(us60), static_cast<long long>(us1000), static_cast<long long>(usSearch), int(searchHits.size()));
    std::fprintf(stderr, "Phase12Configuration PASSED (all schema, network, NetherNet, draft, rollback, history, gamerules, and UI checks passed).\n");
    return 0;
}
