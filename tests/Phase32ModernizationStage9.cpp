#include "console/LogEntry.hpp"
#include "content/CompatibilityEngine.hpp"
#include "server/ServerDefinition.hpp"
#include "services/ServerHealthSnapshot.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/CommandPalette.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ConsoleView.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/themes/Theme.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFont>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {

int failStage9(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 9 test FAILED: %s\n", qPrintable(reason));
    return 1;
}

double workingSetMiB()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc)))
        return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
#elif defined(Q_OS_LINUX)
    QFile f(QStringLiteral("/proc/self/statm"));
    if (f.open(QIODevice::ReadOnly)) {
        const auto parts = f.readAll().simplified().split(' ');
        if (parts.size() >= 2) {
            bool ok = false;
            const quint64 pages = parts[1].toULongLong(&ok);
            if (ok)
                return static_cast<double>(pages) * 4096.0 / (1024.0 * 1024.0);
        }
    }
#endif
    return -1.0;
}

double percentile(std::vector<double> values, double p)
{
    if (values.empty())
        return 0.0;
    std::sort(values.begin(), values.end());
    const double idx = p * static_cast<double>(values.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(idx);
    const std::size_t hi = std::min(lo + 1, values.size() - 1);
    const double frac = idx - static_cast<double>(lo);
    return values[lo] + (values[hi] - values[lo]) * frac;
}

QJsonObject statsJson(const std::vector<double> &values, const QString &unit = QStringLiteral("ms"))
{
    double sum = 0.0;
    double mx = 0.0;
    for (double v : values) {
        sum += v;
        if (v > mx) mx = v;
    }
    const double mean = values.empty() ? 0.0 : sum / static_cast<double>(values.size());
    return QJsonObject{
        {QStringLiteral("unit"), unit},
        {QStringLiteral("samples"), static_cast<int>(values.size())},
        {QStringLiteral("median"), percentile(values, 0.50)},
        {QStringLiteral("p95"), percentile(values, 0.95)},
        {QStringLiteral("max"), mx},
        {QStringLiteral("mean"), mean}
    };
}

bool writeText(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(data) == data.size();
}

QString makeUuid(int idx)
{
    return QStringLiteral("00000000-0000-4000-8000-%1").arg(idx, 12, 16, QLatin1Char('0'));
}

ServerDefinition buildCompatCorpus(const QString &root, int packCount)
{
    QDir().mkpath(root + QStringLiteral("/behavior_packs"));
    QDir().mkpath(root + QStringLiteral("/resource_packs"));
    QDir().mkpath(root + QStringLiteral("/worlds/SurvivalWorld"));

    QJsonArray worldBps;
    QJsonArray worldRps;

    for (int i = 0; i < packCount; ++i) {
        const bool isBp = (i % 2 == 0);
        const QString uuid = makeUuid(i + 1);
        const QString modUuid = makeUuid(10000 + i + 1);
        const QString dirName = QStringLiteral("%1_%2").arg(isBp ? QStringLiteral("bp") : QStringLiteral("rp")).arg(i, 3, 10, QLatin1Char('0'));
        const QString packDir = root + (isBp ? QStringLiteral("/behavior_packs/") : QStringLiteral("/resource_packs/")) + dirName;
        QDir().mkpath(packDir);

        QJsonObject header{
            {QStringLiteral("name"), QStringLiteral("Bench Pack %1").arg(i)},
            {QStringLiteral("description"), QStringLiteral("Deterministic benchmark fixture %1").arg(i)},
            {QStringLiteral("uuid"), uuid},
            {QStringLiteral("version"), QJsonArray{1, 0, i % 10}},
            {QStringLiteral("min_engine_version"), QJsonArray{1, 21, 0}}
        };
        QJsonObject mod{
            {QStringLiteral("type"), isBp ? QStringLiteral("data") : QStringLiteral("resources")},
            {QStringLiteral("uuid"), modUuid},
            {QStringLiteral("version"), QJsonArray{1, 0, i % 10}}
        };
        QJsonArray deps;
        if (i >= 2) {
            deps.append(QJsonObject{
                {QStringLiteral("uuid"), makeUuid(i - 1)},
                {QStringLiteral("version"), QJsonArray{1, 0, (i - 2) % 10}}
            });
        }
        if (i >= 4 && i % 5 == 0) {
            deps.append(QJsonObject{
                {QStringLiteral("uuid"), makeUuid(90000 + i)},
                {QStringLiteral("version"), QJsonArray{1, 0, 0}}
            });
        }
        QJsonObject manifest{
            {QStringLiteral("format_version"), 2},
            {QStringLiteral("header"), header},
            {QStringLiteral("modules"), QJsonArray{mod}},
            {QStringLiteral("dependencies"), deps}
        };
        writeText(packDir + QStringLiteral("/manifest.json"), QJsonDocument(manifest).toJson(QJsonDocument::Compact));

        if (!isBp && i % 10 == 1) {
            writeText(packDir + QStringLiteral("/textures/blocks/bench_shared.png"), "PNG");
        }
        if (i < packCount / 2) {
            QJsonObject ref{{QStringLiteral("pack_id"), uuid}, {QStringLiteral("version"), QJsonArray{1, 0, i % 10}}};
            if (isBp) worldBps.append(ref);
            else worldRps.append(ref);
        }
    }

    writeText(root + QStringLiteral("/worlds/SurvivalWorld/world_behavior_packs.json"),
              QJsonDocument(worldBps).toJson(QJsonDocument::Compact));
    writeText(root + QStringLiteral("/worlds/SurvivalWorld/world_resource_packs.json"),
              QJsonDocument(worldRps).toJson(QJsonDocument::Compact));
    writeText(root + QStringLiteral("/server.properties"),
              "server-name=Stage9Bench\nlevel-name=SurvivalWorld\nserver-port=19132\n");

    ServerDefinition s;
    s.id = QStringLiteral("bench-srv-%1").arg(packCount);
    s.name = QStringLiteral("Bench Server %1").arg(packCount);
    s.directory = root;
    s.minecraft = QStringLiteral("1.21.50.07");
    s.endstone = QStringLiteral("0.10.0");
    return s;
}

void pumpMs(int ms)
{
    const QDeadlineTimer deadline(ms);
    while (!deadline.hasExpired()) {
        QApplication::processEvents(QEventLoop::AllEvents, 16);
        if (!deadline.hasExpired()) {
            QEventLoop loop;
            QTimer::singleShot(qMin(16, static_cast<int>(deadline.remainingTime())), &loop, &QEventLoop::quit);
            loop.exec();
        }
    }
}

void saveShot(QWidget *widget, const QString &dir, const QString &fileName)
{
    if (!widget || dir.isEmpty())
        return;
    QDir().mkpath(dir);
    pumpMs(320);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

bool writeFakeBackupManifest(const QString &repoDir, const QString &serverId,
                             const QString &id, qint64 createdMs, const QString &verification)
{
    QJsonArray entries;
    entries.append(QJsonObject{
        {QStringLiteral("path"), QStringLiteral("server.properties")},
        {QStringLiteral("directory"), false},
        {QStringLiteral("size"), 12},
        {QStringLiteral("hash"), QString(64, QLatin1Char('a'))}
    });
    const QJsonObject manifest{
        {QStringLiteral("schema"), 1},
        {QStringLiteral("id"), id},
        {QStringLiteral("serverId"), serverId},
        {QStringLiteral("serverName"), QStringLiteral("Test Server")},
        {QStringLiteral("kind"), 0},
        {QStringLiteral("created"), createdMs},
        {QStringLiteral("completed"), createdMs + 1000},
        {QStringLiteral("bytes"), 12},
        {QStringLiteral("stored"), 12},
        {QStringLiteral("verification"), verification},
        {QStringLiteral("entries"), entries}
    };
    return writeText(QDir(repoDir).filePath(QStringLiteral("manifests/%1.json").arg(id)),
                     QJsonDocument(manifest).toJson(QJsonDocument::Compact));
}

} // namespace

int runPhase32ModernizationStage9(const QStringList &arguments)
{
    const int benchIdx = arguments.indexOf(QStringLiteral("--stage9-bench"));
    const QString benchPath = benchIdx >= 0 ? arguments.value(benchIdx + 1) : QString{};
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage9-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QJsonObject bench;
    bench.insert(QStringLiteral("timestampUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    bench.insert(QStringLiteral("workingSetStartMiB"), workingSetMiB());

    // B1: CompatibilityEngine scaling + cache hit/invalidation + verdict parity
    QJsonObject b1;
    content::compat::clearCacheForTesting();
    for (int count : {10, 50, 150}) {
        QTemporaryDir dir;
        if (!dir.isValid())
            return failStage9(QStringLiteral("Failed to create temp dir for compat benchmark."));
        const ServerDefinition srv = buildCompatCorpus(dir.path(), count);
        std::vector<double> coldMs;
        std::vector<double> warmMs;

        QElapsedTimer timer;
        timer.start();
        const auto cold = content::compat::scanServerBlocking(srv);
        coldMs.push_back(static_cast<double>(timer.nsecsElapsed()) / 1e6);
        const int itemCount = cold.totalItems();
        const int issueCount = cold.totalIssues();

        const auto [hitsBefore, missesBefore] = content::compat::cacheStatsForTesting();
        const int repeats = count == 150 ? 5 : 7;
        for (int r = 0; r < repeats; ++r) {
            timer.restart();
            const auto rep = content::compat::scanServerBlocking(srv);
            warmMs.push_back(static_cast<double>(timer.nsecsElapsed()) / 1e6);
            if (rep.totalItems() != itemCount || rep.totalIssues() != issueCount)
                return failStage9(QStringLiteral("CompatibilityEngine repeat scan count mismatch."));
        }
        const auto [hitsAfter, missesAfter] = content::compat::cacheStatsForTesting();
        if (hitsAfter <= hitsBefore)
            return failStage9(QStringLiteral("Expected manifest cache hits during repeat CompatibilityEngine scans."));

        // Verify cache invalidation when a manifest changes on disk (only on small corpus)
        if (count == 10) {
            const QString manifestPath = dir.path() + QStringLiteral("/behavior_packs/bp_000/manifest.json");
            QFile f(manifestPath);
            if (!f.open(QIODevice::ReadOnly))
                return failStage9(QStringLiteral("Failed to open test manifest for invalidation check."));
            auto doc = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
            auto hdr = doc.value(QStringLiteral("header")).toObject();
            hdr.insert(QStringLiteral("min_engine_version"), QJsonArray{1, 99, 0}); // incompatible!
            doc.insert(QStringLiteral("header"), hdr);
            QThread::msleep(25);
            if (!writeText(manifestPath, QJsonDocument(doc).toJson(QJsonDocument::Compact)))
                return failStage9(QStringLiteral("Failed to rewrite test manifest for invalidation check."));
            const auto afterEdit = content::compat::scanServerBlocking(srv);
            if (afterEdit.totalIssues() <= issueCount)
                return failStage9(QStringLiteral("Manifest cache failed to invalidate after file modification."));
            const auto [hitsPostEdit, missesPostEdit] = content::compat::cacheStatsForTesting();
            if (missesPostEdit <= missesAfter)
                return failStage9(QStringLiteral("Manifest cache miss counter did not increment after file edit."));
            Q_UNUSED(hitsPostEdit);
        }

        // Exact verdict parity against Stage 8 baseline for our deterministic corpus (10->1, 50->13, 150->43)
        const int expectedIssues = (count == 10) ? 1 : (count == 50 ? 13 : 43);
        if (itemCount != count || issueCount != expectedIssues)
            return failStage9(QStringLiteral("CompatibilityEngine parity mismatch for %1 packs: items=%2 issues=%3 (expected %4)")
                .arg(count).arg(itemCount).arg(issueCount).arg(expectedIssues));

        QJsonObject entry;
        entry.insert(QStringLiteral("packCount"), count);
        entry.insert(QStringLiteral("items"), itemCount);
        entry.insert(QStringLiteral("issues"), issueCount);
        entry.insert(QStringLiteral("coldMs"), coldMs.front());
        entry.insert(QStringLiteral("warm"), statsJson(warmMs));
        b1.insert(QStringLiteral("packs_%1").arg(count), entry);
    }
    bench.insert(QStringLiteral("B1_compatibility"), b1);

    // B2: Console parsing, terminalText, and delegate sizeHint/paint + cache/format parity
    {
        // Format parity check (ANSI + Bedrock material code)
        const auto plainCheck = terminalText(QStringLiteral("Simple plain log line 123"), true, true);
        if (plainCheck.text != QLatin1String("Simple plain log line 123") || !plainCheck.styles.isEmpty())
            return failStage9(QStringLiteral("Plain log fast-path altered output."));
        const auto matCheck = terminalText(QStringLiteral("\u00a7gGold\u00a7r \x1b[31mRed\x1b[0m"), true, true);
        if (matCheck.text != QLatin1String("Gold Red") || matCheck.styles.size() < 2)
            return failStage9(QStringLiteral("ANSI/Bedrock material formatting parity failed."));
        if (matCheck.styles.first().foreground != QColor(0xdd, 0xd6, 0x05))
            return failStage9(QStringLiteral("Bedrock material color 'g' mismatch."));

        QStringList rawLines;
        rawLines.reserve(10000);
        for (int i = 0; i < 10000; ++i) {
            const int kind = i % 5;
            if (kind == 0)
                rawLines.push_back(QStringLiteral("[2026-12-24 12:00:00.123 INFO] Server tick completed cleanly index=%1").arg(i));
            else if (kind == 1)
                rawLines.push_back(QStringLiteral("[2026-12-24 12:00:00.123 WARN] [PluginA] Slow event handler %1ms").arg(i % 50));
            else if (kind == 2)
                rawLines.push_back(QStringLiteral("\x1b[32m[INFO]\x1b[0m \x1b[1;36mANSI styled line\x1b[0m value=%1").arg(i));
            else if (kind == 3)
                rawLines.push_back(QStringLiteral("[INFO] \u00a7aBedrock \u00a7l\u00a7gMaterial\u00a7r message #%1").arg(i));
            else
                rawLines.push_back(QStringLiteral("[2026-12-24 12:00:00.123 INFO] <Player%1> Hello from server!").arg(i % 20));
        }

        QElapsedTimer timer;
        timer.start();
        std::deque<LogPtr> entries;
        for (int i = 0; i < 10000; ++i) {
            auto ptr = std::make_shared<LogEntry>(parseLog(static_cast<quint64>(i + 1), 1, QStringLiteral("srv"), QStringLiteral("OUT"), rawLines[i]));
            if (i < 500)
                entries.push_back(std::move(ptr));
        }
        const double parseMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;

        timer.restart();
        qsizetype styledChars = 0;
        for (int i = 0; i < 5000; ++i) {
            const auto st = terminalText(rawLines[i], true, true);
            styledChars += st.text.size();
        }
        const double termMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        if (styledChars <= 0)
            return failStage9(QStringLiteral("terminalText returned empty output."));

        ConsoleModel model;
        model.replace(entries);
        ConsoleDelegate delegate(nullptr);
        delegate.theme = Theme::make(false);
        delegate.preferences.ansi = true;
        delegate.preferences.minecraft = true;
        delegate.preferences.wrap = false;
        delegate.consoleFont = QFont(QStringLiteral("JetBrains Mono"), 10);

        QImage canvas(1024, 32, QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&canvas);
        QStyleOptionViewItem opt;
        opt.rect = QRect(0, 0, 1024, 24);
        opt.font = delegate.consoleFont;

        timer.restart();
        int totalH = 0;
        for (int pass = 0; pass < 10; ++pass) {
            for (int row = 0; row < 50; ++row) {
                const QModelIndex idx = model.index(row, 0);
                totalH += delegate.sizeHint(opt, idx).height();
                delegate.paint(&painter, opt, idx);
            }
        }
        const double paintMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;
        delegate.clearStyleCache();
        painter.end();
        if (totalH <= 0)
            return failStage9(QStringLiteral("ConsoleDelegate sizeHint returned zero."));

        bench.insert(QStringLiteral("B2_console"), QJsonObject{
            {QStringLiteral("parse10kMs"), parseMs},
            {QStringLiteral("terminalText5kMs"), termMs},
            {QStringLiteral("delegate500SizeHintPaintMs"), paintMs}
        });
    }

    // Feature 1: ServerHealthSnapshot + BackupReadiness + Credential Redaction
    {
        QTemporaryDir repoDir;
        if (!repoDir.isValid())
            return failStage9(QStringLiteral("Failed to create temp dir for backup readiness test."));
        health::clearBackupReadinessCache();

        const QDateTime now = QDateTime::fromString(QStringLiteral("2026-12-24T12:00:00Z"), Qt::ISODate);
        const QString srvId = QStringLiteral("health-test-srv");

        // Missing backups
        const auto missing = health::summarizeBackupReadiness(repoDir.path(), srvId, now, true);
        if (missing.state != health::BackupReadinessState::Missing)
            return failStage9(QStringLiteral("Expected Missing backup state for empty repo."));

        // Fresh verified backup (2h ago)
        const QString idFresh = QStringLiteral("11111111-1111-4111-8111-111111111111");
        if (!writeFakeBackupManifest(repoDir.path(), srvId, idFresh, now.addSecs(-7200).toMSecsSinceEpoch(), QStringLiteral("Integrity verified")))
            return failStage9(QStringLiteral("Failed to write fresh fake backup manifest."));
        const auto fresh = health::summarizeBackupReadiness(repoDir.path(), srvId, now, true);
        if (fresh.state != health::BackupReadinessState::Fresh || fresh.verifiedCount != 1)
            return failStage9(QStringLiteral("Expected Fresh + verifiedCount=1 backup state."));

        // Stale backup (10 days ago)
        QTemporaryDir staleRepo;
        const QString idStale = QStringLiteral("22222222-2222-4222-8222-222222222222");
        if (!writeFakeBackupManifest(staleRepo.path(), srvId, idStale, now.addDays(-10).toMSecsSinceEpoch(), QStringLiteral("Not verified")))
            return failStage9(QStringLiteral("Failed to write stale fake backup manifest."));
        const auto stale = health::summarizeBackupReadiness(staleRepo.path(), srvId, now, true);
        if (stale.state != health::BackupReadinessState::Stale)
            return failStage9(QStringLiteral("Expected Stale backup state for 10-day-old backup."));

        // Verification failed backup
        QTemporaryDir failRepo;
        const QString idFail = QStringLiteral("33333333-3333-4333-8333-333333333333");
        if (!writeFakeBackupManifest(failRepo.path(), srvId, idFail, now.addSecs(-600).toMSecsSinceEpoch(), QStringLiteral("Verification failed")))
            return failStage9(QStringLiteral("Failed to write failed fake backup manifest."));
        const auto failed = health::summarizeBackupReadiness(failRepo.path(), srvId, now, true);
        if (failed.state != health::BackupReadinessState::VerificationFailed)
            return failStage9(QStringLiteral("Expected VerificationFailed backup state."));

        // Redaction check in toJson() and toMarkdown()
        health::ServerHealthSnapshot snap;
        snap.generatedAtUtc = now;
        snap.serverId = srvId;
        snap.serverName = QStringLiteral("Survival token=supersecret123456");
        snap.loaderSummary = QStringLiteral("Endstone 0.11.18");
        snap.serverState = QStringLiteral("Online");
        snap.running = true;
        snap.level = health::HealthLevel::Attention;
        snap.score = 80;
        snap.backups = fresh;
        snap.hints.push_back({QStringLiteral("warning"), QStringLiteral("runtime"),
            QStringLiteral("Authorization: Bearer abcdef1234567890 secret leak test"),
            QStringLiteral("password=hunter2_do_not_export")});
        const QString md = snap.toMarkdown();
        const QString js = QString::fromUtf8(QJsonDocument(snap.toJson()).toJson(QJsonDocument::Compact));
        for (const QString &secret : {QStringLiteral("supersecret123456"), QStringLiteral("abcdef1234567890"), QStringLiteral("hunter2_do_not_export")}) {
            if (md.contains(secret) || js.contains(secret))
                return failStage9(QStringLiteral("ServerHealthSnapshot failed to redact credential: %1").arg(secret));
        }
    }

    // B3: Dashboard burst, B4: Startup + Navigation, Feature 2: Backup Readiness, Feature 3: Command Palette + Screenshots
    {
        QTemporaryDir dataDir;
        if (!dataDir.isValid())
            return failStage9(QStringLiteral("Failed to create temp dir for MainWindow benchmark."));
        QElapsedTimer timer;
        timer.start();
        MainWindow window(nullptr, dataDir.path());
        window.resize(1280, 800);
        window.show();
        pumpMs(80);
        const double startupMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;

        // Confirm CommandPalette is lazily constructed (null on startup)
        if (window.commandPalette_ != nullptr)
            return failStage9(QStringLiteral("CommandPalette should be lazily constructed on first Ctrl+K."));

        const QList<Page> routeOrder{
            Page::Console, Page::Content, Page::Configuration, Page::Performance,
            Page::Worlds, Page::Players, Page::Servers, Page::Dashboard,
            Page::Console, Page::Content, Page::Configuration, Page::Performance,
            Page::Worlds, Page::Players, Page::Servers, Page::Dashboard,
            Page::Console, Page::Content, Page::Configuration, Page::Dashboard
        };
        std::vector<double> switchMs;
        switchMs.reserve(routeOrder.size());
        for (Page p : routeOrder) {
            timer.restart();
            window.navigate(p);
            QApplication::processEvents(QEventLoop::AllEvents, 16);
            switchMs.push_back(static_cast<double>(timer.nsecsElapsed()) / 1e6);
        }

        // B3: Real Dashboard update bursts (activity + maintenance + updateStatus + updateMetrics)
        auto *dash = window.dashboard_;
        if (!dash)
            return failStage9(QStringLiteral("Dashboard not found in MainWindow."));
        window.navigate(Page::Dashboard);
        pumpMs(40);
        timer.restart();
        for (int i = 0; i < 200; ++i) {
            dash->setMaintenanceSummary(i % 2 == 0 ? QStringLiteral("Backup verified · 12m ago") : QStringLiteral("Backup verified · 13m ago"));
            dash->setBackupReadiness(i % 2 == 0 ? QStringLiteral("Backups: Fresh") : QStringLiteral("Backups: Fresh"), NoticeTone::Accent, QStringLiteral("Latest 2h ago"));
            dash->activity(QStringLiteral("Burst event %1").arg(i), NoticeTone::Info, QStringLiteral("system"));
        }
        QApplication::processEvents(QEventLoop::AllEvents, 16);
        const double dashBurstMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;

        // Feature 2: Clicking Backup Readiness badge navigates to Worlds & Backups
        if (auto *badge = dash->findChild<QLabel *>(QStringLiteral("dashboardBackupReadinessBadge"))) {
            QMouseEvent click(QEvent::MouseButtonRelease, QPointF(4, 4), QPointF(4, 4), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(badge, &click);
            pumpMs(30);
            if (window.page_ != Page::Worlds)
                return failStage9(QStringLiteral("Clicking Dashboard backup readiness badge did not navigate to Worlds."));
        } else {
            return failStage9(QStringLiteral("Dashboard backup readiness badge not found."));
        }

        // Feature 3: CommandPalette open, filter, execute, Esc
        window.openCommandPalette();
        if (!window.commandPalette_ || !window.commandPalette_->isVisible())
            return failStage9(QStringLiteral("CommandPalette failed to open."));
        window.commandPalette_->filterForTesting(QStringLiteral("compatibility"));
        if (window.commandPalette_->visibleCountForTesting() < 1)
            return failStage9(QStringLiteral("CommandPalette filter 'compatibility' returned 0 items."));
        if (!window.commandPalette_->executeCurrentForTesting())
            return failStage9(QStringLiteral("CommandPalette failed to execute filtered command."));
        pumpMs(320);
        if (window.page_ != Page::Content)
            return failStage9(QStringLiteral("CommandPalette 'Compatibility Check' did not navigate to Page::Content."));

        // Screenshot capture (Dark / Light / Narrow / Console / Health Report / Command Palette)
        if (!screenshotDir.isEmpty()) {
            // Ensure Dark theme first
            window.light_ = false;
            window.applyAppearance();
            window.navigate(Page::Dashboard);
            dash->setBackupReadiness(QStringLiteral("Backups: Fresh"), NoticeTone::Accent, QStringLiteral("1 verified backup · 2h ago"));
            saveShot(&window, screenshotDir, QStringLiteral("dashboard-dark.png"));

            window.navigate(Page::Console);
            saveShot(&window, screenshotDir, QStringLiteral("console-dark.png"));

            window.navigate(Page::Dashboard);
            window.openHealthReport();
            if (auto *hr = window.findChild<QDialog *>(QStringLiteral("serverHealthReportDialog"))) {
                saveShot(hr, screenshotDir, QStringLiteral("health-report-dark.png"));
                hr->close();
            }

            window.openCommandPalette();
            if (window.commandPalette_) {
                window.commandPalette_->filterForTesting(QString{});
                saveShot(window.commandPalette_, screenshotDir, QStringLiteral("command-palette-dark.png"));
                window.commandPalette_->reject();
            }

            // Light theme screenshots
            window.light_ = true;
            window.applyAppearance();
            window.navigate(Page::Dashboard);
            dash->setBackupReadiness(QStringLiteral("Backups: Fresh"), NoticeTone::Accent, QStringLiteral("1 verified backup · 2h ago"));
            saveShot(&window, screenshotDir, QStringLiteral("dashboard-light.png"));

            window.openHealthReport();
            if (auto *hr = window.findChild<QDialog *>(QStringLiteral("serverHealthReportDialog"))) {
                saveShot(hr, screenshotDir, QStringLiteral("health-report-light.png"));
                hr->close();
            }

            window.openCommandPalette();
            if (window.commandPalette_) {
                window.commandPalette_->filterForTesting(QStringLiteral("back"));
                saveShot(window.commandPalette_, screenshotDir, QStringLiteral("command-palette-light.png"));
                window.commandPalette_->reject();
            }

            // Narrow responsive screenshot (940x640)
            window.light_ = false;
            window.applyAppearance();
            window.resize(940, 640);
            window.navigate(Page::Dashboard);
            saveShot(&window, screenshotDir, QStringLiteral("dashboard-narrow.png"));
        }

        bench.insert(QStringLiteral("B3_dashboard"), QJsonObject{
            {QStringLiteral("burst200UpdatesMs"), dashBurstMs}
        });
        bench.insert(QStringLiteral("B4_startupAndNav"), QJsonObject{
            {QStringLiteral("startupAndShowMs"), startupMs},
            {QStringLiteral("navigation20"), statsJson(switchMs)},
            {QStringLiteral("workingSetAfterNavMiB"), workingSetMiB()}
        });
        window.close();
    }

    // B5: Audio dispatch overhead (MockSoundBackend)
    {
        auto mockPtr = std::make_unique<MockSoundBackend>();
        auto *mockRaw = mockPtr.get();
        QWidget dummyWindow;
        SoundManager sm(&dummyWindow, std::move(mockPtr));
        auto cfg = SoundSettings::defaults();
        cfg.enabled = true;
        cfg.muted = false;
        cfg.masterVolume = 60;
        cfg.playWhenMinimized = true;
        sm.applySettings(cfg, false);

        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 500; ++i) {
            sm.playEvent(SoundEvent::UiClick, true, 10000 + i * 200);
        }
        const double audioMs = static_cast<double>(timer.nsecsElapsed()) / 1e6;

        bench.insert(QStringLiteral("B5_audio"), QJsonObject{
            {QStringLiteral("dispatch500EventsMs"), audioMs},
            {QStringLiteral("mockPlays"), static_cast<int>(mockRaw->played().size())}
        });
    }

    bench.insert(QStringLiteral("workingSetEndMiB"), workingSetMiB());

    if (!benchPath.isEmpty()) {
        if (!writeText(benchPath, QJsonDocument(bench).toJson(QJsonDocument::Indented)))
            return failStage9(QStringLiteral("Failed to write benchmark JSON to %1").arg(benchPath));
        std::printf("Wrote Stage 9 benchmark results to %s\n", qPrintable(benchPath));
    }
    std::printf("Modernization Stage 9 test PASSED.\n");
    return 0;
}
