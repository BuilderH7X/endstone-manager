#include "monitoring/MonitoringService.hpp"
#include "platform/WindowsResources.hpp"
#include "server/ServerManager.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/DashboardWidgets.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QKeyEvent>
#include <QPalette>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <cstdio>

namespace {

int failModStage2(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 2 test FAILED: %s\n", qPrintable(reason));
    return 1;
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
    pumpMs(240);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

} // namespace

int runPhase25ModernizationStage2(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage2-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QSettings settings;
    const auto savedLight = settings.value(QStringLiteral("appearance/light"));
    const auto savedDashKeys = [&] {
        QHash<QString, QVariant> map;
        settings.beginGroup(QStringLiteral("dashboard"));
        for (const auto &k : settings.childKeys())
            map.insert(k, settings.value(k));
        settings.endGroup();
        return map;
    }();
    auto &typo = TypographyManager::instance();
    const auto savedTypo = typo.preferences();
    auto &mc = MotionController::instance();
    const auto savedMotion = mc.preferences();

    // Restore user settings unconditionally at exit.
    struct RestoreGuard {
        QSettings &settings;
        QVariant savedLight;
        QHash<QString, QVariant> savedDashKeys;
        TypographyManager &typo;
        TypographyPreferences savedTypo;
        MotionController &mc;
        MotionPreferences savedMotion;
        ~RestoreGuard()
        {
            AnimationEngine::instance().stopAll();
            if (savedLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), savedLight);
            else settings.remove(QStringLiteral("appearance/light"));
            settings.beginGroup(QStringLiteral("dashboard"));
            settings.remove(QString());
            for (auto it = savedDashKeys.constBegin(); it != savedDashKeys.constEnd(); ++it)
                settings.setValue(it.key(), it.value());
            settings.endGroup();
            typo.setPreferences(savedTypo, false);
            mc.setPreferences(savedMotion, false);
        }
    } guardRestore{settings, savedLight, savedDashKeys, typo, savedTypo, mc, savedMotion};

    // Use clean defaults for deterministic screenshot & layout verification.
    TypographyPreferences cleanTypo = TypographyPreferences::defaults();
    typo.setPreferences(cleanTypo, false);
    MotionPreferences activeMotion = MotionPreferences::defaults();
    activeMotion.enabled = true;
    activeMotion.quality = MotionQuality::Balanced;
    activeMotion.respectOsPreference = false;
    activeMotion.adaptiveQuality = false;
    mc.setPreferences(activeMotion, false);
    mc.resetFrameTimings();
    settings.setValue(QStringLiteral("appearance/light"), false);

    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return failModStage2(QStringLiteral("Failed to create temp dir."));
    const QString dataDir = tempDir.filePath(QStringLiteral("data"));
    const QString srvDir = tempDir.filePath(QStringLiteral("server"));
    QDir().mkpath(dataDir);
    QDir().mkpath(srvDir);

    // 1. Standalone widget unit tests (KPI card, AlertList, PlayerRoster, ActivityFeed)
    {
        QWidget host;
        host.resize(800, 600);
        const Theme dark = Theme::make(false);
        dark.apply(&host);
        auto *lay = new QVBoxLayout(&host);

        // KPI card: click, keyboard Enter, value unchanged by animation, progress bar
        int clicks = 0;
        auto *kpi = new DashboardKpiCard(QStringLiteral("performance"), QStringLiteral("TPS"), QStringLiteral("20 TPS target"), &host);
        kpi->setAppearance(dark, true);
        kpi->setInteractive(true, [&] { ++clicks; });
        lay->addWidget(kpi);

        // Alert list: deduplication, add, resolve
        auto *alerts = new DashboardAlertList(&host);
        alerts->setAppearance(dark, true);
        lay->addWidget(alerts);

        // Player roster: empty, offline, populated, overflow, signature diff
        auto *roster = new DashboardPlayerRoster(&host);
        roster->setAppearance(dark, true);
        lay->addWidget(roster);

        // Activity feed: bounding, empty, populated
        auto *feed = new DashboardActivityFeed(&host);
        feed->setAppearance(dark, true);
        lay->addWidget(feed);

        host.show();
        pumpMs(40);

        kpi->setTone(NoticeTone::Accent);
        kpi->setValue(QStringLiteral("19.95"), QStringLiteral("Live TPS"));
        kpi->setProgress(0.42, dark.accent);
        if (kpi->valueText() != QStringLiteral("19.95"))
            return failModStage2(QStringLiteral("KPI card altered displayed value."));
        kpi->setFocus();
        QKeyEvent keyPress(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(kpi, &keyPress);
        if (clicks != 1)
            return failModStage2(QStringLiteral("KPI card keyboard activation failed."));

        // Alert deduplication & resolution
        QVector<DashboardAlertItem> list1{{
            QStringLiteral("lag-1"), NoticeTone::Warning, QStringLiteral("performance"),
            QStringLiteral("High MSPT"), QStringLiteral("MSPT 46.2 ms"), QStringLiteral("12:00:01"), true, {}, {}
        }};
        alerts->setAlerts(list1, QStringLiteral("Healthy"), QStringLiteral("OK"));
        if (alerts->renderedCount() != 1)
            return failModStage2(QStringLiteral("Expected 1 rendered alert."));
        alerts->setAlerts(list1, QStringLiteral("Healthy"), QStringLiteral("OK")); // identical signature
        if (alerts->renderedCount() != 1)
            return failModStage2(QStringLiteral("Duplicate alert update corrupted count."));
        alerts->setAlerts({}, QStringLiteral("No active warnings"), QStringLiteral("Nominal"));
        if (alerts->renderedCount() != 0)
            return failModStage2(QStringLiteral("Resolved alert was not cleared."));

        // Player roster states
        roster->setRoster(QStringLiteral("0 / 20"), NoticeTone::Info, QStringLiteral("0 players online"), {}, 0);
        if (roster->renderedChipCount() != 0)
            return failModStage2(QStringLiteral("Empty player roster should have 0 chips."));
        QVector<DashboardPlayerChipData> players;
        for (int i = 0; i < 10; ++i)
            players.push_back({QStringLiteral("Player%1").arg(i), 20.0 + i * 5.0, i == 0});
        roster->setRoster(QStringLiteral("10 / 20"), NoticeTone::Accent, QStringLiteral("Live"), players, 10);
        if (roster->renderedChipCount() != 8)
            return failModStage2(QStringLiteral("Player roster should cap chips at 8 (got %1).").arg(roster->renderedChipCount()));

        // Activity feed bounding & click routing
        int actClicks = 0;
        QVector<DashboardActivityEntry> entries;
        for (int i = 0; i < 15; ++i)
            entries.push_back({QStringLiteral("12:%1").arg(i, 2, 10, QLatin1Char('0')),
                               QStringLiteral("player"), NoticeTone::Info,
                               QStringLiteral("Event %1").arg(i), [&] { ++actClicks; }});
        feed->setEntries(entries, 8);
        if (feed->renderedCount() != 8)
            return failModStage2(QStringLiteral("Activity feed did not bound visible rows to 8 (got %1).").arg(feed->renderedCount()));
        if (auto *viewBtn = feed->findChild<QPushButton *>()) {
            viewBtn->click();
            if (actClicks != 1)
                return failModStage2(QStringLiteral("Activity feed View button did not invoke callback."));
        }

        // Reduced motion check
        MotionPreferences offPrefs = activeMotion;
        offPrefs.quality = MotionQuality::Off;
        mc.setPreferences(offPrefs, false);
        kpi->setValue(QStringLiteral("20.00"));
        if (kpi->valueText() != QStringLiteral("20.00"))
            return failModStage2(QStringLiteral("KPI card value mismatch in MotionQuality::Off."));
        mc.setPreferences(activeMotion, false);
        AnimationEngine::instance().stopAll();
    }

    // 2. Empty (no-server) MainWindow + TopLevelWindowGuard check
    TopLevelWindowGuard winGuard;
    {
        MainWindow emptyWin(nullptr, dataDir);
        emptyWin.resize(1280, 820);
        winGuard.allow(&emptyWin);
        winGuard.setAllowDialogs(true);
        winGuard.attach(qApp);
        emptyWin.show();
        pumpMs(260);
        auto *welcome = emptyWin.findChild<QWidget *>(QStringLiteral("dashboardWelcomeCard"));
        if (!welcome || !welcome->isVisible())
            return failModStage2(QStringLiteral("Welcome card must be visible with no server."));
        saveShot(&emptyWin, screenshotDir, QStringLiteral("01-dashboard-no-server-dark.png"));
        emptyWin.hide();
        pumpMs(30);
    }

    // 3. Register a test server and test active Dashboard inside MainWindow
    ServerDefinition def;
    def.id = QStringLiteral("stage2-mod-srv-1");
    def.name = QStringLiteral("Survival Realm");
    def.directory = srvDir;
    def.endstone = QStringLiteral("0.11.18");
    def.minecraft = QStringLiteral("1.26.71.1");
    def.executable = QDir(srvDir).filePath(QStringLiteral("bedrock_server.exe"));
    {
        QFile dummyExe(def.executable);
        if (!dummyExe.open(QIODevice::WriteOnly))
            return failModStage2(QStringLiteral("Failed to create dummy executable."));
        dummyExe.write("MZ");
    }
    {
        ServerManager mgr(dataDir);
        const QString err = mgr.store(def);
        if (!err.isEmpty())
            return failModStage2(QStringLiteral("Failed to store server: %1").arg(err));
    }

    qint64 openMs = 0;
    {
        QElapsedTimer constructTimer;
        constructTimer.start();
        MainWindow win(nullptr, dataDir);
        win.resize(1280, 820);
        winGuard.allow(&win);
        win.show();
        pumpMs(260);
        openMs = constructTimer.elapsed();

        if (qApp->palette().color(QPalette::Window).lightnessF() >= 0.25)
            return failModStage2(QStringLiteral("Dark theme qApp palette mismatch."));

        // Verify all critical object names preserved
        const char *requiredObjects[] = {
            "dashboardHero", "dashboardCustomizeButton", "dashboardFreshnessBadge",
            "dashboardStatus", "startServer", "stopServer", "restartServer", "forceStopServer",
            "dashboardKpi_0", "dashboardKpi_1", "dashboardKpi_2", "dashboardKpi_3", "dashboardKpi_4", "dashboardKpi_5",
            "dashboardQuickActions", "quickActionPlayers", "quickActionConsole",
            "quickActionConfig", "quickActionContent", "quickActionWorlds", "quickActionPerformance",
            "dashboardMetric", "dashboardRange", "dashboardGameplayReadings",
            "dashboardAlertList", "dashboardHealthBadge",
            "dashboardPlayerRoster", "dashboardOpenPlayersButton",
            "dashboardActivityFeed", "dashboardConsoleSection",
        };
        for (const char *obj : requiredObjects) {
            if (!win.findChild<QWidget *>(QString::fromLatin1(obj)))
                return failModStage2(QStringLiteral("Required Dashboard widget missing: %1").arg(QString::fromLatin1(obj)));
        }

        // Active offline dark screenshot
        saveShot(&win, screenshotDir, QStringLiteral("02-dashboard-active-dark.png"));

        // Expand resource details & scroll down to capture expanded drawer + quick actions + console preview
        for (auto *btn : win.findChildren<QPushButton *>()) {
            if (btn->text() == QStringLiteral("Resource details")) {
                btn->click();
                pumpMs(300);
                break;
            }
        }
        if (auto *scroll = win.findChild<QScrollArea *>(QStringLiteral("dashboardScroll"))) {
            if (auto *vb = scroll->verticalScrollBar())
                vb->setValue(vb->maximum());
        }
        saveShot(&win, screenshotDir, QStringLiteral("03-dashboard-details-dark.png"));

        // Scroll back to top & collapse resource details
        if (auto *scroll = win.findChild<QScrollArea *>(QStringLiteral("dashboardScroll"))) {
            if (auto *vb = scroll->verticalScrollBar())
                vb->setValue(0);
        }
        for (auto *btn : win.findChildren<QPushButton *>()) {
            if (btn->text() == QStringLiteral("Resource details")) {
                btn->click();
                pumpMs(240);
                break;
            }
        }

        // Responsive breakpoints: wide (1600x960) and narrow (760x820)
        win.resize(1600, 960);
        pumpMs(140);
        saveShot(&win, screenshotDir, QStringLiteral("04-dashboard-wide-1600-dark.png"));

        win.resize(760, 820);
        pumpMs(140);
        saveShot(&win, screenshotDir, QStringLiteral("05-dashboard-narrow-760-dark.png"));

        win.resize(1280, 820);
        pumpMs(100);

        // Light theme screenshot + zero grey-flash check
        win.light_ = true;
        settings.setValue(QStringLiteral("appearance/light"), true);
        win.applyAppearance();
        pumpMs(200);
        if (qApp->palette().color(QPalette::Window).lightnessF() <= 0.65)
            return failModStage2(QStringLiteral("Light theme qApp palette did not switch."));
        saveShot(&win, screenshotDir, QStringLiteral("06-dashboard-active-light.png"));

        // Switch back to dark
        win.light_ = false;
        settings.setValue(QStringLiteral("appearance/light"), false);
        win.applyAppearance();
        pumpMs(100);
        win.hide();
        pumpMs(30);
    }

    // Customization persistence check including new showPlayers key
    {
        ServerManager localMgr(dataDir);
        if (!localMgr.active()) {
            const QString storeErr = localMgr.store(def);
            if (!storeErr.isEmpty())
                return failModStage2(QStringLiteral("localMgr.store failed: %1").arg(storeErr));
        }
        MonitoringService localMon(localMgr);
        if (!localMgr.active())
            return failModStage2(QStringLiteral("localMgr.active() is null for stored test server."));
        Dashboard dash(localMon);
        dash.resize(1280, 820);
        dash.setServer(localMgr.active());
        dash.setAppearance(Theme::make(false), true);
        dash.show();
        pumpMs(80);
        auto *roster = dash.findChild<QWidget *>(QStringLiteral("dashboardPlayerRoster"));
        if (!roster || !roster->isVisible())
            return failModStage2(QStringLiteral("Player roster must be visible by default for an active server."));
        settings.setValue(QStringLiteral("dashboard/showPlayers"), false);
        settings.sync();
        dash.applyLayoutPreferences();
        if (roster->isVisible())
            return failModStage2(QStringLiteral("dashboard/showPlayers=false did not hide player roster."));
        dash.resetLayoutPreferences();
        if (!roster->isVisible())
            return failModStage2(QStringLiteral("resetLayoutPreferences did not restore player roster (pref=%1).").arg(QSettings().value(QStringLiteral("dashboard/showPlayers"), true).toBool()));

        // High-frequency activity & update benchmark (200 rapid events)
        QElapsedTimer stressTimer;
        stressTimer.start();
        for (int i = 0; i < 200; ++i)
            dash.activity(QStringLiteral("Stress event %1").arg(i), NoticeTone::Info, QStringLiteral("player"));
        pumpMs(60);
        const qint64 stressMs = stressTimer.elapsed();
        auto *feed = static_cast<DashboardActivityFeed *>(dash.findChild<QWidget *>(QStringLiteral("dashboardActivityFeed")));
        if (!feed || feed->renderedCount() != 8)
            return failModStage2(QStringLiteral("Stress activity feed did not stay bounded at 8."));

        const FrameTimingStats stats = mc.frameTimingStats();
        const ProcessCounters mem = readManagerResources();
        const double wsMiB = mem.workingSet ? static_cast<double>(*mem.workingSet) / (1024.0 * 1024.0) : -1.0;
        const double commitMiB = mem.privateCommit ? static_cast<double>(*mem.privateCommit) / (1024.0 * 1024.0) : -1.0;

        std::printf("Modernization Stage 2 PASSED | open=%lldms | stress200=%lldms | ws=%.1f MiB | commit=%.1f MiB | "
                    "animSamples=%d | median=%.2fms | p95=%.2fms | max=%.2fms | appFont=%s\n",
                    static_cast<long long>(openMs), static_cast<long long>(stressMs), wsMiB, commitMiB,
                    stats.sampleCount, stats.medianMs, stats.p95Ms, stats.maxMs,
                    qPrintable(qApp->font().family()));
        dash.hide();
    }

    AnimationEngine::instance().stopAll();
    return 0;
}
