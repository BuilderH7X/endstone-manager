#include "content/Configuration.hpp"
#include "monitoring/MonitoringService.hpp"
#include "platform/WindowsResources.hpp"
#include "server/ServerManager.hpp"
#include "services/NetworkDoctor.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/Sidebar.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ConfigurationWorkspace.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/pages/PerformanceWorkspace.hpp"
#include "ui/pages/ServerWizard.hpp"
#include "ui/themes/Theme.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <functional>

namespace {

int failStage5(const QString &reason)
{
    std::fprintf(stderr, "Stage 5 Redesign test FAILED: %s\n", qPrintable(reason));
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
    pumpMs(220);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

} // namespace

int runPhase22Stage5Redesign(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage5-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid())
        return failStage5(QStringLiteral("Failed to create temp directory."));

    QSettings settings;
    const QVariant origLight = settings.value(QStringLiteral("appearance/light"));
    const QString origAccent = Theme::savedAccentPreset();
    auto restore = [&] {
        if (origLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), origLight);
        else settings.remove(QStringLiteral("appearance/light"));
        Theme::saveAccentPreference(origAccent);
        settings.remove(QStringLiteral("dashboard"));
    };

    // 1. Verify Windows Firewall Plan targets exact exe + UDP port and never disables firewall
    {
        ServerDefinition fwDef;
        fwDef.id = QStringLiteral("stage5-fw-test");
        fwDef.name = QStringLiteral("Stage5 Test Server");
        fwDef.directory = tempRoot.filePath(QStringLiteral("fw-server"));
        QDir().mkpath(fwDef.directory);
        fwDef.executable = QDir(fwDef.directory).filePath(QStringLiteral("bedrock_server.exe"));
        QFile fakeExe(fwDef.executable);
        if (!fakeExe.open(QIODevice::WriteOnly))
            return failStage5(QStringLiteral("Failed to create dummy executable fixture."));
        fakeExe.write("MZ");
        fakeExe.close();

        ServerProperties props;
        props.insert(QStringLiteral("server-port"), QStringLiteral("19142"));
        props.insert(QStringLiteral("server-portv6"), QStringLiteral("19143"));
        const auto plan = network::buildWindowsFirewallPlan(fwDef, props);
        if (!plan.error.isEmpty())
            return failStage5(QStringLiteral("buildWindowsFirewallPlan failed: %1").arg(plan.error));
        if (plan.localPort != 19142 || plan.localIpv6Port != 19143)
            return failStage5(QStringLiteral("Firewall plan ports mismatch."));
        if (plan.protocol.compare(QStringLiteral("UDP"), Qt::CaseInsensitive) != 0)
            return failStage5(QStringLiteral("Firewall plan must use UDP only."));
        const QString joined = plan.addRuleArgs.join(QLatin1Char(' ')).toLower() + QLatin1Char(' ')
            + plan.manualCommands.join(QLatin1Char(' ')).toLower();
        if (joined.contains(QStringLiteral("disable")) || joined.contains(QStringLiteral("state off")))
            return failStage5(QStringLiteral("Firewall plan must never disable Windows Firewall."));
    }

    // 2. Stage a real server directory with server.properties including an unknown property
    const QString dataDir = tempRoot.filePath(QStringLiteral("manager-data"));
    const QString srvDir = tempRoot.filePath(QStringLiteral("survival-smp"));
    QDir().mkpath(srvDir);
    const QString propsPath = QDir(srvDir).filePath(QStringLiteral("server.properties"));
    {
        QFile pf(propsPath);
        if (!pf.open(QIODevice::WriteOnly))
            return failStage5(QStringLiteral("Could not write test server.properties."));
        pf.write(
            "server-name=Survival SMP\n"
            "gamemode=survival\n"
            "difficulty=normal\n"
            "max-players=12\n"
            "server-port=19132\n"
            "server-portv6=19133\n"
            "view-distance=16\n"
            "simulation-distance=4\n"
            "online-mode=true\n"
            "custom-unknown-prop=keep-me-123\n");
    }

    // 3. Test MainWindow with 0 servers -> First-Time Welcome View
    settings.setValue(QStringLiteral("appearance/light"), false);
    Theme::saveAccentPreference(QStringLiteral("purple"));
    TopLevelWindowGuard guard;
    {
        MainWindow window(nullptr, dataDir);
        window.resize(1280, 820);
        guard.allow(&window);
        guard.setAllowDialogs(true);
        guard.attach(qApp);
        window.show();
        pumpMs(180);

        auto *dashEmpty = window.findChild<QWidget *>(QStringLiteral("dashboardWelcomeCard"));
        auto *metricsEmpty = window.findChild<QWidget *>(QStringLiteral("dashboardQuickActions"));
        if (!dashEmpty || !dashEmpty->isVisible())
            return failStage5(QStringLiteral("Dashboard welcome card must be visible when no server is selected."));
        if (metricsEmpty && metricsEmpty->isVisible())
            return failStage5(QStringLiteral("Dashboard quick actions must be hidden when no server is selected."));
        if (!screenshotDir.isEmpty())
            saveShot(&window, screenshotDir, QStringLiteral("01-dashboard-welcome-dark.png"));
        window.hide();
        pumpMs(30);
    }

    // 4. Register a server & test active Dashboard + customization persistence
    ServerDefinition def;
    def.id = QStringLiteral("stage5-srv-1");
    def.name = QStringLiteral("Survival SMP");
    def.directory = srvDir;
    def.endstone = QStringLiteral("0.11.17");
    def.executable = QDir(srvDir).filePath(QStringLiteral("bedrock_server.exe"));
    {
        QFile dummyExe(def.executable);
        if (!dummyExe.open(QIODevice::WriteOnly))
            return failStage5(QStringLiteral("Failed to create dummy server executable."));
        dummyExe.write("MZ");
    }

    {
        ServerManager localMgr(dataDir);
        MonitoringService localMon(localMgr);
        QString storeErr = localMgr.store(def);
        if (!storeErr.isEmpty())
            return failStage5(QStringLiteral("Failed to store test server: %1").arg(storeErr));

        Dashboard activeDash(localMon);
        guard.allow(&activeDash);
        activeDash.resize(1120, 760);
        activeDash.setServer(localMgr.active());
        activeDash.setAppearance(Theme::make(false), true);
        activeDash.show();
        pumpMs(120);

        auto *welcomeActive = activeDash.findChild<QWidget *>(QStringLiteral("dashboardWelcomeCard"));
        auto *quickActive = activeDash.findChild<QWidget *>(QStringLiteral("dashboardQuickActions"));
        auto *healthBadge = activeDash.findChild<QWidget *>(QStringLiteral("dashboardHealthBadge"));
        if (!welcomeActive || welcomeActive->isVisible())
            return failStage5(QStringLiteral("Welcome card must hide once a server is active."));
        if (!quickActive || !quickActive->isVisible())
            return failStage5(QStringLiteral("Quick actions strip must be visible for an active server."));
        if (!healthBadge || !healthBadge->isVisible())
            return failStage5(QStringLiteral("Health badge missing on active Dashboard."));

        // Test Dashboard customization persistence + restore defaults
        settings.setValue(QStringLiteral("dashboard/showQuickActions"), false);
        activeDash.applyLayoutPreferences();
        if (quickActive->isVisible())
            return failStage5(QStringLiteral("Customization showQuickActions=false did not hide quick actions."));
        activeDash.resetLayoutPreferences();
        if (!quickActive->isVisible())
            return failStage5(QStringLiteral("resetLayoutPreferences did not restore quick actions."));
        activeDash.hide();
    }

    // Capture standalone active dashboard screenshot inside full shell for dark/light fidelity
    MainWindow winActive(nullptr, dataDir);
    winActive.resize(1280, 820);
    guard.allow(&winActive);
    winActive.show();
    pumpMs(200);
    QElapsedTimer t;
    t.start();
    winActive.navigate(Page::Dashboard);
    pumpMs(120);
    const qint64 dashboardOpenMs = t.elapsed();
    if (!screenshotDir.isEmpty())
        saveShot(&winActive, screenshotDir, QStringLiteral("02-dashboard-active-dark.png"));

    // Performance workspace overview
    t.restart();
    winActive.navigate(Page::Performance, QStringLiteral("overview"));
    pumpMs(150);
    const qint64 perfOpenMs = t.elapsed();
    auto *perfRange = winActive.findChild<QComboBox *>(QStringLiteral("perfOverviewRangeCombo"));
    auto *perfAdv = winActive.findChild<QWidget *>(QStringLiteral("performanceAdvancedDiagnostics"));
    auto *perfGraph = winActive.findChild<QWidget *>(QStringLiteral("perfOverviewGraph"));
    if (!perfRange || perfRange->count() < 6)
        return failStage5(QStringLiteral("Performance overview missing 6 time range presets (Live..24h)."));
    if (!perfAdv || !perfGraph)
        return failStage5(QStringLiteral("Performance overview missing graph or collapsible Advanced Diagnostics."));
    if (!screenshotDir.isEmpty())
        saveShot(&winActive, screenshotDir, QStringLiteral("04-performance-overview-dark.png"));

    // Configuration workspace
    t.restart();
    winActive.navigate(Page::Configuration);
    pumpMs(150);
    const qint64 configOpenMs = t.elapsed();
    auto *cfgWs = static_cast<ConfigurationWorkspace *>(winActive.findChild<QWidget *>(QStringLiteral("configurationSectionTabs"))
        ? winActive.stack_->currentWidget() : nullptr);
    if (!cfgWs)
        return failStage5(QStringLiteral("ConfigurationWorkspace not active."));
    if (!cfgWs->setPropertyForTesting(QStringLiteral("max-players"), QStringLiteral("20")))
        return failStage5(QStringLiteral("Failed to set max-players draft value."));
    if (cfgWs->draftDirtyCountForTesting() < 1)
        return failStage5(QStringLiteral("Configuration dirty count did not increment."));
    const QString saveErr = cfgWs->reviewAndCommitForTesting(true);
    if (!saveErr.isEmpty())
        return failStage5(QStringLiteral("Configuration save failed: %1").arg(saveErr));
    const auto reloaded = readServerProperties(srvDir);
    if (reloaded.value(QStringLiteral("max-players")) != QStringLiteral("20"))
        return failStage5(QStringLiteral("Saved max-players did not persist."));
    if (reloaded.value(QStringLiteral("custom-unknown-prop")) != QStringLiteral("keep-me-123"))
        return failStage5(QStringLiteral("Unknown property was lost on save."));
    if (!screenshotDir.isEmpty())
        saveShot(&winActive, screenshotDir, QStringLiteral("06-configuration-workspace-dark.png"));

    // Content workspace
    t.restart();
    winActive.navigate(Page::Content);
    pumpMs(150);
    const qint64 contentOpenMs = t.elapsed();
    if (!screenshotDir.isEmpty())
        saveShot(&winActive, screenshotDir, QStringLiteral("09-content-workspace-dark.png"));

    // Light theme captures (Dashboard, Performance, Sidebar contrast)
    settings.setValue(QStringLiteral("appearance/light"), true);
    winActive.light_ = true;
    winActive.applyAppearance();
    winActive.navigate(Page::Dashboard);
    pumpMs(160);
    if (!screenshotDir.isEmpty()) {
        saveShot(&winActive, screenshotDir, QStringLiteral("03-dashboard-active-light.png"));
        if (auto *sb = winActive.findChild<QWidget *>(QStringLiteral("sidebar")))
            saveShot(sb, screenshotDir, QStringLiteral("07-sidebar-light-contrast.png"));
    }
    winActive.navigate(Page::Performance, QStringLiteral("overview"));
    pumpMs(160);
    if (!screenshotDir.isEmpty())
        saveShot(&winActive, screenshotDir, QStringLiteral("05-performance-overview-light.png"));

    // Restore dark theme & verify ServerWizard firewall button exists
    settings.setValue(QStringLiteral("appearance/light"), false);
    winActive.light_ = false;
    winActive.applyAppearance();
    ServerWizard wiz(winActive.manager_, ServerWizard::Mode::Create, ServerDefinition{}, Theme::make(false), false, &winActive);
    wiz.resize(860, 680);
    wiz.show();
    pumpMs(120);
    if (!wiz.findChild<QPushButton *>(QStringLiteral("wizardNetworkDoctorButton"))
        || !wiz.findChild<QPushButton *>(QStringLiteral("wizardFirewallButton"))) {
        return failStage5(QStringLiteral("ServerWizard missing Network Doctor or Windows Firewall button."));
    }
    if (!screenshotDir.isEmpty())
        saveShot(&wiz, screenshotDir, QStringLiteral("08-server-wizard-setup-dark.png"));
    wiz.hide();

    // Rapid navigation across all 8 pages
    const QList<Page> pages{
        Page::Dashboard, Page::Servers, Page::Console, Page::Players,
        Page::Performance, Page::Content, Page::Configuration, Page::Worlds
    };
    for (Page p : pages) {
        winActive.navigate(p);
        pumpMs(25);
    }

    const int maxWin32 = TopLevelWindowGuard::countOwnProcessVisibleTopLevelWindows();
    const auto incidents = guard.incidents();
    guard.detach();
    const auto res = readManagerResources();
    const double rssMiB = res.workingSet.value_or(0) / (1024.0 * 1024.0);
    restore();

    if (!incidents.isEmpty()) {
        return failStage5(QStringLiteral("Unexpected top-level Qt window: %1 name=%2 (%3)")
            .arg(incidents.first().className, incidents.first().objectName, incidents.first().eventName));
    }

    std::fprintf(stderr,
        "STAGE5_OK dashboardOpenMs=%lld perfOpenMs=%lld configOpenMs=%lld contentOpenMs=%lld "
        "rssMiB=%.1f unexpectedQtWindows=0 maxWin32Windows=%d firewallChecked=1 unknownPropPreserved=1\n",
        static_cast<long long>(dashboardOpenMs),
        static_cast<long long>(perfOpenMs),
        static_cast<long long>(configOpenMs),
        static_cast<long long>(contentOpenMs),
        rssMiB, maxWin32);
    return 0;
}
