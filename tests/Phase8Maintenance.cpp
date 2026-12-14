#include "content/Backups.hpp"
#include "content/ContentTransaction.hpp"
#include "monitoring/MonitoringService.hpp"
#include "platform/WindowsResources.hpp"
#include "server/ServerManager.hpp"
#include "services/Maintenance.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/MaintenancePage.hpp"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtConcurrentRun>
#include <cstdio>

namespace {
int fail(const QString &error)
{
    std::fprintf(stderr,"Phase 8: %s\n",qPrintable(error));
    return 1;
}
}

int runLiveDatabaseBackup(const QString &fixture)
{
    const QTemporaryDir temp;
    const QDir root(temp.filePath("server"));
    const QString database = "worlds/Fixture world/db";
    if (!temp.isValid() || !root.mkpath(database)
        || !content::saveBytes(root.filePath(database + "/CURRENT"), "MANIFEST-000001\n")
        || !content::saveBytes(root.filePath(database + "/MANIFEST-000001"), "manifest")
        || !content::saveBytes(root.filePath(database + "/000001.log"), "backupextra data")
        || !content::saveBytes(root.filePath(database + "/000002.ldb"), "unreported file")
        || !content::saveBytes(root.filePath("worlds/Fixture world/level.dat"), "metadata")
        || !writeServerProperties(root.path(), {{"level-name", "Fixture world"}}).isEmpty())
        return fail("Could not prepare the live database fixture.");
    ServerManager manager(temp.filePath("registry"));
    ServerDefinition definition;
    definition.name = "Live database";
    definition.directory = root.path();
    definition.executable = fixture;
    definition.arguments = {"live-database"};
    definition.port = 28940;
    definition.ipv6Port = 28941;
    if (const auto error = manager.store(definition); !error.isEmpty()) return fail(error);
    auto *server = manager.active();
    const auto id = server->definition().id;
    MonitoringService monitor(manager);
    Maintenance scheduler(manager, monitor);
    if (const auto error = scheduler.setRepository(id, temp.filePath("backups")); !error.isEmpty()) return fail(error);
    const content::BackupRepository repository(scheduler.repository(id));
    const auto wait = [](const auto &condition) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!condition() && elapsed.elapsed() < 16000) {
            QEventLoop loop;
            QTimer::singleShot(25, &loop, &QEventLoop::quit);
            loop.exec();
        }
        return condition();
    };
    server->start();
    if (!wait([&] { return server->state() == ServerProcess::State::Online || server->state() == ServerProcess::State::Error; })
        || server->state() != ServerProcess::State::Online)
        return fail(QStringLiteral("Fixture did not start. %1").arg(server->detail()));
    const auto pid = server->pid();
    const QJsonObject configuration{{"name","Configuration-only fixture"},{"server",id},{"action","backup"},
        {"kind",int(content::BackupKind::Configuration)}};
    if (!scheduler.runManual(configuration).contains("permission to stop") || scheduler.busy() || server->pid() != pid)
        return fail("A configuration backup used the live database path.");
    const auto due = QDateTime::currentDateTimeUtc().addSecs(60);
    const QJsonObject task{{"name","Automatic database fixture"},{"server",id},{"action","backup"},
        {"trigger","once"},{"anchor",due.toMSecsSinceEpoch()},{"enabled",true},{"verify",true}};
    if (const auto error = scheduler.saveTask(task); !error.isEmpty()) return fail(error);
    const auto captures = qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS");
    std::unique_ptr<MaintenancePage> showcase;
    if (!captures.isEmpty()) {
        showcase = std::make_unique<MaintenancePage>(manager, scheduler, false);
        const auto theme = Theme::make(false);
        theme.apply(showcase.get());
        showcase->setAutoFillBackground(true);
        showcase->resize(1600, 900);
        showcase->show();
        QObject::connect(&scheduler, &Maintenance::databaseProgressChanged, showcase.get(),
                         [page = showcase.get(), captures](const QString &, int progress) {
            if (progress < 0) return;
            if (auto *summary = page->findChild<QLabel *>("maintenancePageSummary"))
                summary->setText("Fixture server · world database backup");
            page->grab().save(QDir(captures).filePath(QString("release-backup-%1.png").arg(progress, 3, 10, QChar('0'))));
        });
    }
    scheduler.advance(due);
    if (!wait([&] { return !scheduler.busy(); }) || server->pid() != pid || server->state() != ServerProcess::State::Online)
        return fail("Database backup interrupted the server or never finished.");
    const auto history = scheduler.history().first().toObject();
    if (history.value("status") != "Completed")
        return fail(history.value("detail").toString());
    showcase.reset();
    QString error;
    const auto saved = history.value("backup").toString();
    const auto manifest = repository.manifest(saved,error);
    if (!error.isEmpty() || manifest.value("consistency") != "bedrock-live"
        || manifest.value("roots").toArray() != QJsonArray{database})
        return fail("The automatic database backup recorded the wrong scope or consistency.");
    if (content::boundedRead(root.filePath(database + "/000001.log"), 64) != "backupextra data")
        return fail("Live capture modified the source file.");
    if (const auto error = scheduler.runManual({{"name","Cancel live backup"},{"server",id},{"action","backup"},
        {"kind",int(content::BackupKind::Database)}}); !error.isEmpty()) return fail(error);
    scheduler.cancel(id);
    if (!wait([&] { return !scheduler.busy(); }) || scheduler.history().first().toObject().value("status") != "Cancelled"
        || repository.backups(id).size() != 1 || server->pid() != pid)
        return fail("Cancelled live backup failed to resume saving or published a new backup.");
    const auto beforeBad = server->sequence();
    if (!server->submitCommand("bad snapshot")
        || !scheduler.runManual({{"name","Short-source fixture"},{"server",id},{"action","backup"},
            {"kind",int(content::BackupKind::Database)}}).isEmpty()
        || !wait([&] { return !scheduler.busy(); })
        || scheduler.history().first().toObject().value("status") != "Failed" || repository.backups(id).size() != 1
        || std::none_of(server->logs().begin(), server->logs().end(), [beforeBad](const auto &entry) {
            return entry->sequence > beforeBad && entry->message == "Changes to the world are resumed.";
        }))
        return fail("A short source produced a backup or failed to resume saving.");
    if (!scheduler.runManual({{"name","Crash fixture"},{"server",id},{"action","backup"},
            {"kind",int(content::BackupKind::Database)}}).isEmpty() || !server->submitCommand("crash")
        || !wait([&] { return !scheduler.busy(); })
        || scheduler.history().first().toObject().value("status") != "Failed" || repository.backups(id).size() != 1)
        return fail("A server crash during a live backup produced a backup or left the task active.");
    if (!wait([&] { return !server->running(); }) || !repository.restore(saved, server->definition()).isEmpty()
        || content::boundedRead(root.filePath(database + "/000001.log"), 64) != "backup"
        || QFileInfo::exists(root.filePath(database + "/000002.ldb"))
        || content::boundedRead(root.filePath("worlds/Fixture world/level.dat"), 64) != "metadata")
        return fail("Database restore did not replace db atomically or preserve world metadata.");
    const auto archive = temp.filePath("world-database.zip");
    if (!repository.exportData(saved, archive).isEmpty()) return fail("Database archive export failed.");
    const auto portable = repository.importData(server->definition(), archive);
    if (!portable.error.isEmpty() || repository.manifest(portable.id, error).value("kind").toInt() != int(content::BackupKind::Database)
        || !repository.restore(portable.id, server->definition()).isEmpty()
        || content::boundedRead(root.filePath("worlds/Fixture world/level.dat"), 64) != "metadata")
        return fail("Portable database round trip did not preserve database-only scope.");
    if (!scheduler.runManual(configuration).isEmpty() || !wait([&] { return !scheduler.busy(); }))
        return fail("Offline configuration backup did not complete.");
    const auto configurationRun = scheduler.history().first().toObject();
    const auto configurationManifest = repository.manifest(configurationRun.value("backup").toString(), error);
    if (configurationRun.value("status") != "Completed" || !error.isEmpty()
        || configurationManifest.value("kind").toInt(-1) != int(content::BackupKind::Configuration)
        || configurationManifest.value("consistency") != "offline"
        || configurationManifest.value("roots").toArray().contains(database))
        return fail("An offline configuration backup did not preserve the selected scope.");
    return 0;
}

int runPhase8Maintenance()
{
    const QTemporaryDir temp;
    if (!temp.isValid()) return fail("Fixture workspace unavailable.");
    const auto root = temp.filePath("server");
    const auto path = [&](const QString &name) { return QDir(root).filePath(name); };
    if (!QDir().mkpath(path("worlds/Fixture/db")) || !QDir().mkpath(path("plugins/Fixture")))
        return fail("Could not prepare the fixture.");
    const auto bytes = QByteArray(1024 * 1024,'A');
    if (!content::saveBytes(path("worlds/Fixture/db/segment.ldb"),bytes)
        || !content::saveBytes(path("worlds/Fixture/db/unchanged.ldb"),bytes)
        || !content::saveBytes(path("worlds/Fixture/level.dat"),"fixture")
        || !content::saveBytes(path("server.properties"),"level-name=Fixture\n")
        || !content::saveBytes(path("plugins/Fixture/settings.json"),"{}")
        || !content::saveBytes(path(".companion-secret"),"fixture exclusion"))
        return fail("Could not write the fixture.");
    ServerDefinition server;
    server.id = "isolated-test";
    server.name = "Phase 8 fixture";
    server.directory = root;
    server.executable = QApplication::applicationFilePath();
    const content::BackupRepository repo(temp.filePath("repository"));
    QElapsedTimer elapsed;
    elapsed.start();
    const auto first = repo.create(server,{});
    if (!first.error.isEmpty()) return fail(first.error);
    const auto firstTime = elapsed.restart();
    const auto same = repo.create(server,{});
    if (!same.error.isEmpty()) return fail(same.error);
    QString error;
    if (repo.manifest(same.id,error).value("stored").toInteger(-1) != 0 || !error.isEmpty())
        return fail("Unchanged content was stored twice.");
    const auto unchangedTime = elapsed.restart();
    if (!QFile::remove(path("worlds/Fixture/db/segment.ldb"))
        || !content::saveBytes(path("worlds/Fixture/db/extra.ldb"),"new"))
        return fail("Could not update the fixture.");
    const auto later = repo.create(server,{content::BackupKind::World,{"Fixture"},"World snapshot"});
    if (!later.error.isEmpty()) return fail(later.error);
    const auto configs = repo.create(server,{content::BackupKind::Configuration,{},"Configuration"});
    if (!configs.error.isEmpty()) return fail(configs.error);
    if (repo.backups(server.id).size() != 4 || !repo.backups("other-server").isEmpty()
        || !repo.verify(first.id,content::BackupCheck::Full).isEmpty()
        || !repo.verify(later.id,content::BackupCheck::RecoverFiles).isEmpty())
        return fail("Repository reconstruction, scope isolation, or verification failed.");
    if (const auto issue = repo.restore(first.id,server,{"worlds/Fixture"}); !issue.isEmpty()) return fail(issue);
    if (!QFileInfo::exists(path("worlds/Fixture/db/segment.ldb")) || QFileInfo::exists(path("worlds/Fixture/db/extra.ldb")))
        return fail("Whole-world reconstruction retained deleted files.");
    if (!content::Transaction::rollbackLatest(root).isEmpty() || !QFileInfo::exists(path("worlds/Fixture/db/extra.ldb")))
        return fail("Pre-restore recovery state could not be recovered.");
    const auto zip = temp.filePath("portable.zip");
    if (const auto issue = repo.exportData(first.id,zip); !issue.isEmpty()) return fail(issue);
    const auto imported = repo.importData(server,zip);
    if (!imported.error.isEmpty() || !repo.verify(imported.id,content::BackupCheck::Full).isEmpty())
        return fail("Portable data round trip failed: " + imported.error);
    if (!repo.update(first.id,"Protected",true).isEmpty() || repo.remove(first.id).isEmpty()) return fail("A pinned manifest was deleted.");
    const auto eligible = repo.retention(server.id,{1,0,0,0,0,0},true,error);
    if (!error.isEmpty() || eligible.isEmpty() || !repo.verify(first.id,content::BackupCheck::Full).isEmpty())
        return fail("Retention removed referenced content: " + error);
    std::atomic_bool cancelled{true};
    if (repo.create(server,{},&cancelled).error.isEmpty()
        || content::BackupRepository(path("repository")).create(server,{}).error.isEmpty())
        return fail("Cancellation or overlap protection failed.");
    auto locked = content::lockOfflineDirectory(root);
    if (!locked || repo.create(server,{}).error.isEmpty()) return fail("The server lock allowed a concurrent backup.");
    locked.reset();
    const auto snapshot = repo.manifest(first.id,error);
    for (const auto &entry : snapshot.value("entries").toArray()) {
        const auto item = entry.toObject();
        const auto hash = item.value("hash").toString();
        if (hash.isEmpty()) continue;
        if (!content::saveBytes(QDir(repo.directory()).filePath("objects/" + hash),"EMB1-corruption")
            || repo.verify(first.id,content::BackupCheck::Full).isEmpty())
            return fail("Corrupted content was accepted.");
        break;
    }
    std::fprintf(stderr,"Backup fixture 2 MiB logical, initial %lld ms, repeated %lld ms, repeated new bytes 0\n",
        static_cast<long long>(firstTime),static_cast<long long>(unchangedTime));

    const auto after = QDateTime::fromString("2026-03-07T08:00:00Z",Qt::ISODate);
    const QJsonObject daily{{"trigger","daily"},{"zone","America/New_York"},{"time","02:30"}};
    if (Maintenance::nextOccurrence(daily,after).toString(Qt::ISODate) != "2026-03-09T06:30:00Z")
        return fail("Nonexistent local DST time was not skipped.");
    const QJsonObject monthly{{"trigger","monthly"},{"zone","UTC"},{"time","09:00"},{"day",31}};
    if (Maintenance::nextOccurrence(monthly,after).toString(Qt::ISODate) != "2026-03-31T09:00:00Z")
        return fail("Monthly schedule calculation failed.");
    const auto registry = temp.filePath("registry");
    try {
        ServerManager manager(registry);
        if (const auto issue = manager.store(server); !issue.isEmpty()) return fail(issue);
        MonitoringService monitor(manager);
        Maintenance scheduler(manager,monitor);
        const auto start = QDateTime::currentDateTimeUtc().addSecs(60);
        const auto id = manager.active()->definition().id;
        if (const auto issue = scheduler.saveTask({{"name","Fixture notification"},{"server",id},{"action","notify"},
            {"trigger","once"},{"anchor",start.toMSecsSinceEpoch()},{"enabled",true}}); !issue.isEmpty()) return fail(issue);
        scheduler.advance(start);
        scheduler.advance(start);
        if (scheduler.history().size() != 1 || scheduler.history().first().toObject().value("status").toString() != "Completed")
            return fail("A due execution did not complete exactly once in the scheduler fixture.");
        if (scheduler.runManual({{"name","Unsafe player assumption"},{"server",id},{"action","notify"},{"condition","empty"}}).isEmpty())
            return fail("Missing player telemetry was treated as zero.");
        if (const auto issue = scheduler.setRepository(id,temp.filePath("display-repository")); !issue.isEmpty()) return fail(issue);
        const content::BackupRepository display(scheduler.repository(id));
        content::BackupRequest shown;
        shown.description = "Controlled offline fixture";
        const auto result = display.create(manager.active()->definition(),shown);
        if (!result.error.isEmpty() || !display.verify(result.id,content::BackupCheck::Full).isEmpty())
            return fail("Could not prepare the visible backup fixture.");
    } catch (const std::exception &error) { return fail(QString::fromUtf8(error.what())); }
    {
        ServerManager manager(registry);
        MonitoringService monitor(manager);
        Maintenance scheduler(manager,monitor);
        if (scheduler.tasks().size() != 1 || scheduler.history().size() != 1) return fail("Task history did not survive restart.");
    }
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    QSettings().setValue("appearance/animations",false);
    MainWindow window(nullptr,registry);
    window.show();
    const auto screenshots = qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS");
    auto *worldsNav = window.findChild<QToolButton *>("worldsNav");
    if (!worldsNav) return fail("Worlds & Backups navigation was not installed.");
    worldsNav->click();
    auto *worldsTabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("worldsSectionTabs"));
    if (!worldsTabs) return fail("Worlds & Backups section tabs missing.");
    for (const auto name : {"backups", "scheduler"}) {
        worldsTabs->setCurrentId(QString::fromLatin1(name), true);
        QEventLoop wait;
        QTimer::singleShot(200, &wait, &QEventLoop::quit);
        wait.exec();
        if (QString::fromLatin1(name) == "backups")
            if (auto *summary = window.findChild<QLabel *>("maintenancePageSummary"))
                summary->setText(summary->text().replace(temp.path(), QStringLiteral("Fixture workspace")));
        if (!screenshots.isEmpty() && !window.grab().save(QDir(screenshots).filePath(QString("phase8-%1.png").arg(name))))
            return fail("Could not save maintenance screenshot.");
    }
    return 0;
}

int runPhase8Benchmark(int mebibytes)
{
    const QTemporaryDir temp;
    if (!temp.isValid()) return fail("Benchmark workspace unavailable.");
    ServerDefinition server;
    server.id = "benchmark";
    server.name = "Synthetic benchmark";
    server.directory = temp.filePath("server");
    const QDir source(server.directory);
    if (!QDir().mkpath(source.filePath("worlds/Bench/db"))) return fail("Benchmark world directory could not be created.");
    const qsizetype blockSize = 256 * 1024;
    QByteArray data(blockSize,'\0');
    quint32 random = 0x7ac12099U;
    for (qsizetype i = 0; i < data.size() / 2; ++i) {
        random = random * 1664525U + 1013904223U;
        data[i] = char(random >> 24);
    }
    for (int file = 0; file < mebibytes / 4; ++file) {
        QFile segment(source.filePath(QString("worlds/Bench/db/%1.ldb").arg(file)));
        if (!segment.open(QIODevice::WriteOnly)) return fail(segment.errorString());
        data.replace(0,8,QByteArray::number(file).rightJustified(8,'0'));
        for (int part = 0; part < 16; ++part)
            if (segment.write(data) != data.size()) return fail(segment.errorString());
    }
    const content::BackupRepository repo(temp.filePath("repository"));
    qint64 guiGap = 0, prior = 0;
    quint64 peak = 0;
    QElapsedTimer time;
    time.start();
    QTimer sample;
    sample.setInterval(16);
    QObject::connect(&sample,&QTimer::timeout,&sample,[&]{
        const auto current = time.elapsed();
        guiGap = qMax(guiGap,current - prior);
        prior = current;
        peak = qMax(peak,readManagerResources().workingSet.value_or(0));
    });
    const auto cpuStart = readManagerResources().cpuTicks.value_or(0);
    sample.start();
    QString id;
    for (const auto &mode : {"initial","incremental","verify","restore"}) {
        QEventLoop loop;
        QFutureWatcher<content::BackupResult> watcher;
        QObject::connect(&watcher,&QFutureWatcherBase::finished,&loop,&QEventLoop::quit);
        const auto before = time.elapsed();
        watcher.setFuture(QtConcurrent::run([&,mode]() -> content::BackupResult {
            if (QString::fromLatin1(mode) == "verify") return {id,repo.verify(id,content::BackupCheck::Full)};
            if (QString::fromLatin1(mode) == "restore") return {id,repo.exportData(id,temp.filePath("reconstructed"))};
            return repo.create(server,{});
        }));
        if (!watcher.isFinished()) loop.exec();
        const auto result = watcher.result();
        if (!result.error.isEmpty()) return fail(result.error);
        id = result.id;
        QString error;
        const auto manifest = repo.manifest(id,error);
        std::fprintf(stderr,"Backup benchmark %d MiB %s: %lld ms, newly stored %lld bytes\n",mebibytes,mode,
            static_cast<long long>(time.elapsed() - before),static_cast<long long>(manifest.value("stored").toInteger()));
    }
    const auto cpuEnd = readManagerResources().cpuTicks.value_or(cpuStart);
    std::fprintf(stderr,"Backup benchmark manager CPU %.1f ms, peak working set %.1f MiB, max GUI timer gap %lld ms\n",
        (cpuEnd-cpuStart)/10000.0,peak/(1024.0*1024),static_cast<long long>(guiGap));
    return 0;
}
