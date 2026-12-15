#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "services/Diagnostics.hpp"
#include "ui/pages/DiagnosticsCenter.hpp"
#include "platform/WindowsResources.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/animations/FeedbackParticles.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/themes/Theme.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPalette>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <algorithm>
#include <cstdio>
#include <thread>
#include <vector>

#ifdef ENDSTONE_HAS_MULTIMEDIA
#include <QAudioDevice>
#include <QMediaDevices>
#include <QSoundEffect>
#endif

namespace {
int fail(const char *reason)
{
    std::fprintf(stderr, "Phase 9: %s\n", reason);
    return 1;
}
#ifdef Q_OS_LINUX
std::optional<quint64> anonymousResidentBytes()
{
    QFile rollup("/proc/self/smaps_rollup");
    if (!rollup.open(QIODevice::ReadOnly)) return {};
    for (const auto &line : rollup.readAll().split('\n')) {
        if (!line.startsWith("Anonymous:")) continue;
        bool ok = false;
        const auto kib = line.simplified().split(' ').value(1).toULongLong(&ok);
        if (ok) return kib * 1024;
    }
    return {};
}
#endif
}

int runPhase9Polish()
{
    for (const auto light : {false, true}) {
        QWidget surface;
        const auto theme = Theme::make(light);
        auto palette = surface.palette();
        palette.setColor(QPalette::Window, theme.background);
        surface.setPalette(palette);
        surface.setAutoFillBackground(true);
        surface.resize(180, 100);
        PageTransition transition(&surface);
        surface.show();
        QApplication::processEvents();
        const auto pixelRatio = surface.devicePixelRatioF();
        QPixmap outgoing(qRound(90 * pixelRatio), qRound(100 * pixelRatio));
        outgoing.setDevicePixelRatio(pixelRatio);
        outgoing.fill(theme.accent);
        transition.play(outgoing, 1);
        const auto frame = surface.grab();
        const auto image = frame.toImage();
        const auto scale = frame.devicePixelRatio();
        if (image.pixelColor(qRound(145 * scale), qRound(50 * scale)) != theme.background)
            return fail("Transition exposed a background outside the active theme.");
        transition.play(outgoing, -1);
        surface.resize(200, 110);
        QApplication::processEvents();
        if (transition.isVisible()) return fail("Resizing retained an obsolete transition frame.");
        transition.play(outgoing, 1);
        surface.showMinimized();
        QApplication::processEvents();
        surface.showNormal();
        QApplication::processEvents();
        if (transition.isVisible()) return fail("Restoring a minimized window displayed an obsolete frame.");
        transition.play(outgoing, 1);
        surface.hide();
        surface.show();
        QApplication::processEvents();
        if (transition.isVisible()) return fail("Reopening the window displayed an obsolete frame.");
    }
    const QTemporaryDir temp;
    const auto logs = temp.filePath("diagnostics");
    const auto zip = temp.filePath("support.zip");
    if (!temp.isValid() || !QDir().mkpath(logs)
        || !content::saveBytes(QDir(logs).filePath("session.pending"), "interrupted"))
        return fail("Could not prepare the interrupted session fixture.");
    {
        Diagnostics diagnostics(logs, {2048, 128 * 1024, 14});
        if (!diagnostics.recoveredSession()) return fail("Unclean shutdown was not detected.");
        const auto before = diagnostics.snapshot().sequence;
        Diagnostics::setDeveloperMode(false);
        Diagnostics::record(Diagnostics::Level::Debug, Diagnostics::Area::Interface, "TEST-001", "Debug event.");
        if (diagnostics.snapshot().sequence != before) return fail("Debug filtering failed.");
        Diagnostics::setDeveloperMode(true, 15);
        Diagnostics::record(Diagnostics::Level::Debug, Diagnostics::Area::Interface, "TEST-001", "Debug event.");
        if (diagnostics.snapshot().sequence != before + 1) return fail("Developer Mode failed.");
        std::vector<std::thread> writers;
        for (int i = 0; i < 4; ++i) {
            writers.emplace_back([] {
                for (int event = 0; event < 1200; ++event)
                    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Application, "TEST-002", "Writer load fixture.", event);
            });
        }
        for (auto &writer : writers) writer.join();
        qWarning("password=PRIVATE_FIXTURE_TOKEN");
        const auto data = diagnostics.snapshot();
        if (data.events.size() != 2048 || data.pending > 2048 || data.events.back().code != "QT-001")
            return fail("Concurrent diagnostic buffers exceeded their cap or missed a Qt warning.");
        if (!diagnostics.exportBundle(zip, true, true).isEmpty() || diagnostics.exportBundle(zip, true, true).isEmpty())
            return fail("Support bundle export or existing archive protection failed.");
        QWidget parent;
        showDiagnosticsCenter(&parent);
        auto *dialog = parent.findChild<QDialog *>("diagnosticsCenter");
        const auto *table = dialog ? dialog->findChild<QTableView *>() : nullptr;
        if (!table || table->model()->rowCount() != 2048) return fail("Diagnostics Center did not load bounded history.");
        const auto screenshots = qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS");
        if (!screenshots.isEmpty() && !dialog->grab().save(QDir(screenshots).filePath("phase9-diagnostics.png")))
            return fail("Could not capture Diagnostics Center.");
    }
    const QDir directory(logs);
    const auto files = directory.entryInfoList({"diagnostic-*.jsonl"}, QDir::Files);
    if (directory.exists("session.pending") || files.size() < 2) return fail("Rotation or clean shutdown marker failed.");
    qint64 diskBytes = 0;
    for (const auto &file : files) {
        diskBytes += file.size();
        const auto bytes = content::boundedRead(file.absoluteFilePath(), 2048);
        if (bytes.isEmpty() || bytes.contains("PRIVATE_FIXTURE_TOKEN")) return fail("Rotated log limits or privacy failed.");
        for (const auto &line : bytes.split('\n'))
            if (!line.isEmpty() && !QJsonDocument::fromJson(line).isObject()) return fail("Invalid diagnostic record.");
    }
    if (diskBytes > 128 * 1024) return fail("Diagnostic disk retention exceeded its cap.");
    const auto extracted = temp.filePath("bundle");
    if (!QDir().mkdir(extracted) || !content::extractZip(zip, extracted, {}).isEmpty()
        || !QFileInfo::exists(QDir(extracted).filePath("application.json"))
        || content::boundedRead(QDir(extracted).filePath("diagnostics.jsonl"), 1024 * 1024).contains("PRIVATE_FIXTURE_TOKEN"))
        return fail("Support bundle privacy or ZIP validation failed.");
    const auto exported = content::boundedRead(QDir(extracted).filePath("diagnostics.jsonl"), 1024 * 1024);
    const auto exportedEvent = QJsonDocument::fromJson(exported.split('\n').value(0)).object();
    if (!exportedEvent.value("code").isString() || exportedEvent.contains("message"))
        return fail("Support bundles must contain only structured diagnostic data.");
    const auto manifest = QJsonDocument::fromJson(content::boundedRead(":/audio/manifest.json", 10000)).object();
    const auto clips = manifest.value("durationMs").toObject();
    const auto rate = manifest.value("sampleRate").toInt();
    if (clips.size() < 40 || rate != 24000) return fail("Original sound inventory is incomplete.");
    for (auto clip = clips.begin(); clip != clips.end(); ++clip) {
        QFile wav(":/audio/" + clip.key());
        if (!wav.open(QIODevice::ReadOnly) || wav.peek(12).mid(8) != "WAVE"
            || wav.size() != 44 + 2 * rate * clip.value().toInt() / 1000)
            return fail("A bundled sound is missing or its duration disagrees with the manifest.");
    }
    std::fprintf(stderr, "Phase 9: %lld PCM clips verified, %lld rotated diagnostic files, %lld bytes retained.\n",
                 static_cast<long long>(clips.size()), static_cast<long long>(files.size()), static_cast<long long>(diskBytes));
    return 0;
}

int runPhase9Interaction(const QString &fixture, int seconds)
{
    const QTemporaryDir temp;
    if (!temp.isValid()) return fail("Could not create the UI stress fixture.");
    const auto captures = qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS");
    const auto capture = [&captures](QWidget &widget, const QString &name) {
        return captures.isEmpty() || widget.grab().save(QDir(captures).filePath("phase9-" + name + ".png"));
    };
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    if (const int interval = qEnvironmentVariableIntValue("ENDSTONE_TEST_MONITORING_INTERVAL"); interval > 0) {
        QSettings settings;
        settings.setValue("monitoring/interval", interval);
    }
    Diagnostics diagnostics(temp.filePath("diagnostics"), {});
    const auto total = seconds >= 60 ? 10 : 3;
    QElapsedTimer startup;
    startup.start();
    MainWindow window(nullptr, temp.filePath("registry"));
    window.show();
    QApplication::processEvents();
    const auto startupMs = startup.elapsed();
    auto &manager = window.manager_;
    for (int i = 0; i < total; ++i) {
        ServerDefinition def;
        def.name = QStringLiteral("Fixture server %1").arg(i + 1);
        def.directory = temp.filePath(QString::number(i));
        def.executable = fixture;
        def.port = 45900 + 2 * i;
        def.ipv6Port = def.port + 1;
        if (!QDir().mkpath(def.directory) || !manager.store(def).isEmpty())
            return fail("Could not register fixture servers.");
    }
    const auto wait = [](const auto &condition, int milliseconds) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!condition() && elapsed.elapsed() < milliseconds) {
            QEventLoop loop;
            QTimer::singleShot(15, &loop, &QEventLoop::quit);
            loop.exec();
        }
        return condition();
    };
    const auto servers = manager.servers();
    for (auto *server : servers) server->start();
    if (!wait([&] {
        return std::all_of(servers.begin(), servers.end(), [](auto *server) { return server->state() == ServerProcess::State::Online; });
    }, 10000)) return fail("Fixture servers did not reach readiness.");
    const auto nav = [&window](const QString &name) {
        auto *button = window.findChild<QToolButton *>(name + "Nav");
        if (!button || !button->isVisible()) return false;
        button->click();
        return button->isChecked();
    };
    if (!capture(window, "dashboard")) return fail("Could not capture dashboard.");
    window.openApplicationSettings();
    QApplication::processEvents();
    auto *settingsDialog = window.findChild<QDialog *>("applicationSettingsDialog");
    if (!settingsDialog) return fail("Could not open Application Settings dialog.");
    QComboBox *profile = nullptr;
    for (auto *box : settingsDialog->findChildren<QComboBox *>())
        if (box->accessibleName() == "Effects profile") profile = box;
    if (!profile) return fail("Effects profile settings are missing.");
    for (int index = 0; index < profile->count(); ++index) {
        profile->setCurrentIndex(index);
        if (!capture(window, "effects-" + profile->currentData().toString())) return fail("Could not capture effects settings.");
    }
    if (!captures.isEmpty()) {
        bool audioCaptured = false;
        if (auto *sound = window.findChild<SoundManager *>()) {
            QTimer::singleShot(50, &window, [&] {
                if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                    audioCaptured = capture(*dialog, "audio-settings");
                    dialog->accept();
                }
            });
            sound->settings();
        }
        if (!audioCaptured) return fail("Could not capture the audio settings.");
        showDiagnosticsCenter(&window);
        if (auto *dialog = window.findChild<QDialog *>("diagnosticsCenter")) {
            if (!capture(*dialog, "diagnostics-themed")) return fail("Could not capture themed diagnostics.");
            dialog->close();
        }
        profile->setCurrentIndex(1);
        for (int i = 0; i < 12; ++i) {
            if (i == 0) nav("dashboard");
            if (i == 4) nav("console");
            if (i == 8) nav("dashboard");
            wait([] { return false; }, 60);
            if (!window.grab().save(QDir(captures).filePath(QString("release-nav-%1.png").arg(i, 2, 10, QChar('0')))))
                return fail("Could not save the navigation demonstration.");
        }
    }
    auto *theme = settingsDialog->findChild<QComboBox *>("themeOptions");
    FeedbackParticles *particles = nullptr;
    for (auto *child : window.centralWidget()->children())
        if ((particles = dynamic_cast<FeedbackParticles *>(child))) break;
    if (!theme || !particles) return fail("Theme settings or feedback overlay are missing.");
    QElapsedTimer duration;
    duration.start();
    qint64 iterations = 0, longest = 0, nextReport = 60000;
    const auto initial = readManagerResources();
    while (duration.elapsed() < seconds * 1000LL) {
        const auto at = duration.elapsed();
        profile->setCurrentIndex(iterations % profile->count());
        if (iterations % 20 == 0) theme->setCurrentIndex(1 - theme->currentIndex());
        if (!nav("console") || !nav("dashboard")) return fail("Navigation failed during stress.");
        particles->burst({400, 90}, QColor("#63e686"), 48, iterations % 2 != 0);
        if (!iterations && !captures.isEmpty()) {
            wait([] { return false; }, 95);
            if (!capture(window, "lifecycle-particles")) return fail("Could not capture the lifecycle overlay.");
        }
        if (iterations % 12 == 0) {
            auto *server = servers.at((iterations / 12) % servers.size());
            manager.select(server->definition().id);
            if (!server->submitCommand("say phase9 fixture"))
                return fail("The managed fixture did not accept console traffic.");
        }
        if (at >= nextReport) {
            if (std::any_of(servers.cbegin(), servers.cend(), [](const auto *server) {
                return server->state() != ServerProcess::State::Online || server->captureDrops() || server->diskStatus().dropped;
            })) return fail("A fixture stopped or lost console entries during the soak.");
            const auto resources = readManagerResources();
            const auto telemetry = window.monitoring_.diagnostics();
            std::size_t maxSamples = 0;
            qint64 maxHistoryAge = 0;
            qsizetype consoleBytes = 0;
            for (const auto *server : servers) {
                consoleBytes += server->logBytes();
                const auto *data = window.monitoring_.data(server->definition().id);
                if (!data || data->history.empty()) continue;
                if (data->history.size() > MonitoringService::historySampleLimit)
                    return fail("Process telemetry history exceeded its per-server sample cap.");
                maxSamples = qMax(maxSamples, data->history.size());
                maxHistoryAge = qMax(maxHistoryAge,
                    data->history.back().monotonicMs - data->history.front().monotonicMs);
            }
            std::fprintf(stderr, "Soak checkpoint %lld s, %lld cycles, %s working set, %lld telemetry history bytes.\n",
                static_cast<long long>(at / 1000), static_cast<long long>(iterations),
                qPrintable(formatBytes(resources.workingSet)), static_cast<long long>(telemetry.historyBytes));
            std::fprintf(stderr, "Soak retention: %zu samples and %lld ms max per server, %lld console bytes",
                maxSamples, static_cast<long long>(maxHistoryAge), static_cast<long long>(consoleBytes));
#ifdef Q_OS_LINUX
            std::fprintf(stderr, ", %s anonymous resident", qPrintable(formatBytes(anonymousResidentBytes())));
#endif
            std::fputs(".\n", stderr);
            nextReport += 60000;
        }
        wait([] { return false; }, seconds >= 60 ? 240 : 50);
        longest = qMax(longest, duration.elapsed() - at);
        ++iterations;
    }
    const auto final = readManagerResources();
    std::fprintf(stderr, "UI stress with %d servers: %lld cycles, %lld ms startup, %lld ms longest cycle, %s to %s working set, CPU %s.\n",
                 total, static_cast<long long>(iterations), static_cast<long long>(startupMs), static_cast<long long>(longest),
                 qPrintable(formatBytes(initial.workingSet)), qPrintable(formatBytes(final.workingSet)),
                 qPrintable(formatPercent(processCpu(initial.cpuTicks, final.cpuTicks, duration.elapsed(), readHostResources().processors))));
    for (auto *server : servers) server->stop();
    if (!wait([&manager] { return !manager.busy(); }, 6000)) return fail("Clean fixture shutdown failed.");
    return 0;
}

int runPhase9Audio()
{
#ifdef ENDSTONE_HAS_MULTIMEDIA
    const auto output = QMediaDevices::defaultAudioOutput();
    if (output.isNull()) return fail("No audio output device is available.");
    for (const auto &path : {"ui/click", "server/online", "server/offline", "notifications/warning"}) {
        QSoundEffect effect(output);
        effect.setVolume(.30f);
        QElapsedTimer elapsed;
        QEventLoop playback;
        bool played = false, completed = false;
        QObject::connect(&effect, &QSoundEffect::statusChanged, &playback, [&] {
            if (effect.status() == QSoundEffect::Ready) effect.play();
            if (effect.status() == QSoundEffect::Error) playback.quit();
        });
        QObject::connect(&effect, &QSoundEffect::playingChanged, &playback, [&] {
            if (effect.isPlaying()) played = true;
            else if (played) {
                completed = true;
                playback.quit();
            }
        });
        QTimer::singleShot(2500, &playback, &QEventLoop::quit);
        elapsed.start();
        effect.setSource(QUrl("qrc:/audio/" + QString::fromLatin1(path) + ".wav"));
        if (!completed && effect.status() != QSoundEffect::Error) playback.exec();
        if (!completed) return fail("The multimedia backend did not report completed playback.");
        std::fprintf(stderr, "%s reached completed playback after %lld ms.\n", path, static_cast<long long>(elapsed.elapsed()));
    }
    return 0;
#else
    return fail("This build does not include Qt Multimedia.");
#endif
}
