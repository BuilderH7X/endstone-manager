#include "console/LogExport.hpp"
#include "monitoring/MonitoringService.hpp"
#include "ui/pages/ConsolePage.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QToolButton>
#include <cstdio>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#endif

namespace {
bool until(const std::function<bool()> &condition, int milliseconds = 8000)
{
    const QDeadlineTimer deadline(milliseconds);
    while (!condition() && !deadline.hasExpired()) {
        QEventLoop loop;
        QTimer::singleShot(12, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return condition();
}

int failure(const char *message)
{
    std::fprintf(stderr, "Console test: %s\n", message);
    return 1;
}

bool contains(const QAbstractItemModel *model, const QString &needle)
{
    for (int i = model->rowCount() - 1; i >= 0; --i)
        if (model->index(i, 0).data().toString().contains(needle))
            return true;
    return false;
}

bool registerFixture(ServerManager &manager, const QString &folder, const QString &executable, int port)
{
    QDir().mkpath(folder);
    ServerDefinition server;
    server.name = QFileInfo(folder).fileName();
    server.directory = folder;
    server.executable = QFileInfo(executable).absoluteFilePath();
    server.port = port;
    server.ipv6Port = port + 1;
    return manager.store(server).isEmpty();
}

struct Usage { double cpuMs = 0, workingMiB = 0, peakMiB = 0; };
Usage usage()
{
    Usage result;
#ifdef Q_OS_WIN
    FILETIME created{}, exited{}, kernel{}, user{};
    const auto ticks = [](FILETIME value) {
        return (quint64(value.dwHighDateTime) << 32) | quint64(value.dwLowDateTime);
    };
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        result.cpuMs = (ticks(kernel) + ticks(user)) / 10000.0;
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        result.workingMiB = counters.WorkingSetSize / (1024.0 * 1024.0);
        result.peakMiB = counters.PeakWorkingSetSize / (1024.0 * 1024.0);
    }
#endif
    return result;
}
}

int runPhase3Console(const QString &fixture, bool benchmark, bool monitoring)
{
    QTemporaryDir folder;
    if (!folder.isValid()) return failure("cannot create temporary data");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
    auto preferences = ConsolePreferences::load();
    preferences.diskDirectory = folder.filePath("logs");
    preferences.rotateMiB = 1;
    preferences.save();

    const auto formatted = terminalText(u"\033[1;4;38;2;10;20;30mStyled\033[0m Plain\033]52;c;bad\007", true, true);
    if (formatted.text != "Styled Plain" || formatted.styles.size() != 1
        || formatted.styles[0].foreground != QColor(10, 20, 30)
        || !formatted.styles[0].bold || !formatted.styles[0].underline)
        return failure("ANSI style or unsupported escape handling");
    const auto raw = QStringLiteral("[12:00:01 INFO]: <Steve> §aHello");
    const auto chat = parseLog(1, 1, "test", "OUT", raw);
    if (chat.category != LogCategory::Chat || chat.player != "Steve" || !chat.message.endsWith("Hello")
        || !chat.raw.contains(QChar(0xa7)))
        return failure("Bedrock chat formatting, player detection, or raw preservation");
    LogQuery query;
    query.regex = true;
    query.text = "[";
    if (query.prepare().isEmpty()) return failure("invalid regex not rejected");
    query.regex = false;
    query.wholeWord = true;
    query.text = "hello";
    if (!query.prepare().isEmpty() || query.positions(chat.message).size() != 1)
        return failure("whole-word search did not locate text");

    ServerManager manager(folder.filePath("registry"));
    auto resourcePrefs = MonitoringPreferences::load();
    resourcePrefs.enabled = monitoring;
    resourcePrefs.save();
    MonitoringService monitor(manager);
    if (!registerFixture(manager, folder.filePath("Console one"), fixture, 44010))
        return failure("first server registration");
    auto *first = manager.active();
    if (!registerFixture(manager, folder.filePath("Console two"), fixture, 44020))
        return failure("second server registration");
    auto *second = manager.active();
    manager.select(first->definition().id);
    ConsolePage page(manager);
    page.resize(1240, 760);
    page.show();
    auto *output = page.findChild<QListView *>("consoleOutput");
    auto *entry = page.findChild<QLineEdit *>("consoleCommand");
    auto *search = page.findChild<QLineEdit *>("consoleSearch");
    auto *pause = page.findChild<QPushButton *>("consolePause");
    auto *regex = page.findChild<QCheckBox *>("consoleRegex");
    if (!output || !entry || !search || !pause || !regex)
        return failure("console controls missing");
    first->start();
    second->start();
    if (!until([&] { return first->state() == ServerProcess::State::Online && second->state() == ServerProcess::State::Online; }))
        return failure("fixture servers failed to start");
    if (!first->submitCommand("format-test") || !until([&] { return contains(output->model(), "tail-marker"); }))
        return failure("partial chunks, carriage returns, or long log lines");
    if (!contains(output->model(), "Snow ☃") || !contains(output->model(), "Progress 99%")
        || !contains(output->model(), "Unknown marker") || !until([&] { return contains(output->model(), "test stderr"); }))
        return failure("UTF-8, ANSI, unknown output, or stderr was lost");
    search->setText("Snow");
    if (!until([&] { return output->model()->rowCount() == 1 && contains(output->model(), "Snow"); }))
        return failure("retained search did not narrow the virtual view");
    regex->setChecked(true);
    search->setText("[");
    if (!until([&] { return output->model()->rowCount() == 1; }))
        return failure("invalid search discarded the previous results");
    search->clear();
    regex->setChecked(false);
    if (!until([&] { return contains(output->model(), "Progress 99%"); }))
        return failure("clearing search did not restore retained rows");
    const int beforePause = output->model()->rowCount();
    pause->click();
    first->submitCommand("say during pause");
    QEventLoop quiet;
    QTimer::singleShot(200, &quiet, &QEventLoop::quit);
    quiet.exec();
    if (output->model()->rowCount() != beforePause)
        return failure("paused view changed");
    pause->click();
    if (!until([&] { return contains(output->model(), "received: say during pause"); }))
        return failure("resuming did not catch up");

    auto *send = page.findChild<QToolButton *>("sendButton");
    entry->setText("/say history ☃");
    send->click();
    if (!until([&] { return contains(output->model(), "received: say history ☃"); }))
        return failure("slash or Unicode command forwarding failed");
    QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QApplication::sendEvent(entry, &up);
    if (entry->text() != "/say history ☃")
        return failure("per-server command history recall");
    entry->setText("lis");
    QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QApplication::sendEvent(entry, &tab);
    if (entry->text() != "list")
        return failure("tab completion did not use verified commands");
    entry->setText("/li");
    QKeyEvent slashTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QApplication::sendEvent(entry, &slashTab);
    if (entry->text() != "/list")
        return failure("tab completion lost the optional command slash");
    if (destructiveCommand("gamerule spawnradius") || !destructiveCommand("gamerule\tspawnradius\t12")
        || !destructiveCommand("kick \"Fixture Player\""))
        return failure("confirmation did not distinguish game rule queries from writes or player actions.");
    manager.select(second->definition().id);
    if (!until([&] { return contains(output->model(), "Server started.") && !contains(output->model(), "Snow"); }))
        return failure("console selection exposed another server's entries");
    manager.select(first->definition().id);
    if (!until([&] { return contains(output->model(), "Snow"); }))
        return failure("returning to a server lost its retained messages");

    const auto burn = [&](const QString &request, int count, const char *name) {
        qint64 maxGap = 0;
        QElapsedTimer clock, heartbeat;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &page, [&] { maxGap = qMax(maxGap, heartbeat.restart()); });
        heartbeat.start();
        timer.start(16);
        const auto before = usage();
        const auto sequence = first->sequence();
        const auto marker = QStringLiteral("surge done %1").arg(count);
        clock.start();
        if (!first->submitCommand(request) || !until([&] {
            return first->sequence() >= sequence + count + 2 && contains(output->model(), marker);
        }, 25000)) return false;
        const auto elapsed = clock.elapsed();
        const auto after = usage();
        QElapsedTimer paint;
        paint.start();
        const auto image = output->viewport()->grab();
        timer.stop();
        std::fprintf(stderr, "%s: %d entries, %lld ms end-to-end, %.0f rows/s, %.1f ms CPU, %.1f MiB resident, %.1f MiB peak, %lld ms longest event gap, %.2f ms viewport paint\n",
            name, count, static_cast<long long>(elapsed), count * 1000.0 / qMax(qint64(1), elapsed),
            after.cpuMs - before.cpuMs, after.workingMiB, after.peakMiB, static_cast<long long>(maxGap),
            paint.nsecsElapsed() / 1000000.0);
        return !image.isNull();
    };
    if (benchmark && !burn("surge 10000 paced", 10000, "Paced"))
        return failure("paced output");
    const int burst = benchmark ? 65000 : 12000;
    if (!burn(QStringLiteral("surge %1").arg(burst), burst, "Burst"))
        return failure("burst output");
    if (first->logs().size() > 50000 || first->logBytes() > 48 * 1024 * 1024
        || (benchmark && first->evicted() == 0))
        return failure("ring buffer bounds");
    QElapsedTimer latency;
    latency.start();
    first->submitCommand("say latency");
    if (!until([&] { return contains(output->model(), "received: say latency"); }))
        return failure("command input after a burst");
    const auto commandMs = latency.elapsed();
    latency.restart();
    search->setText("bench 9999");
    if (!until([&] { return output->model()->rowCount() < 15; }))
        return failure("search under load");
    const auto searchMs = latency.elapsed();
    QList<LogPtr> exportable;
    for (const auto &log : first->logs()) exportable.append(log);
    latency.restart();
    const auto exportPath = folder.filePath("formatted.json");
    if (!exportLogs(exportPath, exportable, false).isEmpty())
        return failure("JSON export");
    const auto exportMs = latency.elapsed();
    const auto malicious = std::make_shared<LogEntry>(parseLog(1, 1, "test", "OUT", "=1+2"));
    const auto csv = folder.filePath("formula.csv");
    if (!exportLogs(csv, {malicious}, true).isEmpty())
        return failure("CSV export");
    QFile csvFile(csv);
    if (!csvFile.open(QIODevice::ReadOnly) || !csvFile.readAll().contains("\"'=1+2\""))
        return failure("CSV formula protection");
    first->stop();
    second->stop();
    if (!until([&] { return !manager.busy() && !first->diskStatus().busy && !second->diskStatus().busy; }))
        return failure("disk writer did not flush after shutdown");
    const auto disk = first->diskStatus();
    const auto files = QDir(first->logDirectory()).entryList({"manager-*.log"}, QDir::Files);
    if (files.size() < 2 || disk.dropped || first->captureDrops()) {
        std::fprintf(stderr, "Rotated files: %lld, disk drops: %llu, capture drops: %llu, writer error: %s\n",
            static_cast<long long>(files.size()), static_cast<unsigned long long>(disk.dropped),
            static_cast<unsigned long long>(first->captureDrops()), qPrintable(disk.error));
        return failure("disk rotation or unexpected dropped entries");
    }
    const auto invalid = folder.filePath("not-a-directory");
    QFile marker(invalid);
    marker.open(QIODevice::WriteOnly);
    marker.close();
    preferences.diskDirectory = invalid;
    first->setConsolePreferences(preferences);
    first->record("MANAGER", "Unwritable directory test");
    if (!until([&] { return first->diskStatus().dropped > 0; }))
        return failure("disk write failure was not reported");
    std::fprintf(stderr, "Command %.0f ms, search %.0f ms, JSON export %.0f ms (%lld entries), %llu entries evicted, %llu disk drops before failure test\n",
        static_cast<double>(commandMs), static_cast<double>(searchMs), static_cast<double>(exportMs),
        static_cast<long long>(exportable.size()), static_cast<unsigned long long>(first->evicted()),
        static_cast<unsigned long long>(disk.dropped));
    return 0;
}
