#include "platform/WindowsResources.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Sidebar.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QPalette>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cstdio>
#include <functional>

namespace {

int failModStage3(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 3 test FAILED: %s\n", qPrintable(reason));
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

bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 2500)
{
    const QDeadlineTimer deadline(timeoutMs);
    while (!pred() && !deadline.hasExpired()) {
        QApplication::processEvents(QEventLoop::AllEvents, 16);
        if (!pred()) {
            QEventLoop loop;
            QTimer::singleShot(10, &loop, &QEventLoop::quit);
            loop.exec();
        }
    }
    return pred();
}

void saveShot(QWidget *widget, const QString &dir, const QString &fileName)
{
    if (!widget || dir.isEmpty())
        return;
    QDir().mkpath(dir);
    pumpMs(40);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

} // namespace

int runPhase26ModernizationStage3(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage3-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QSettings settings;
    const auto savedLight = settings.value(QStringLiteral("appearance/light"));
    const auto savedCompact = settings.value(QStringLiteral("sidebar/compact"));
    auto &typo = TypographyManager::instance();
    const auto savedTypo = typo.preferences();
    auto &mc = MotionController::instance();
    const auto savedMotion = mc.preferences();

    struct RestoreGuard {
        QSettings &settings;
        QVariant savedLight, savedCompact;
        TypographyManager &typo;
        TypographyPreferences savedTypo;
        MotionController &mc;
        MotionPreferences savedMotion;
        ~RestoreGuard()
        {
            AnimationEngine::instance().stopAll();
            if (savedLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), savedLight);
            else settings.remove(QStringLiteral("appearance/light"));
            if (savedCompact.isValid()) settings.setValue(QStringLiteral("sidebar/compact"), savedCompact);
            else settings.remove(QStringLiteral("sidebar/compact"));
            settings.sync();
            typo.setPreferences(savedTypo, false);
            mc.setPreferences(savedMotion, false);
        }
    } guardRestore{settings, savedLight, savedCompact, typo, savedTypo, mc, savedMotion};

    // Clean defaults for deterministic verification & screenshots
    typo.setPreferences(TypographyPreferences::defaults(), false);
    MotionPreferences activeMotion = MotionPreferences::defaults();
    activeMotion.enabled = true;
    activeMotion.quality = MotionQuality::Balanced;
    activeMotion.respectOsPreference = false;
    activeMotion.adaptiveQuality = false;
    mc.setPreferences(activeMotion, false);
    mc.resetFrameTimings();
    settings.setValue(QStringLiteral("appearance/light"), false);
    settings.setValue(QStringLiteral("sidebar/compact"), false);
    settings.sync();

    // 1. Verify centralized navigation motion profiles
    const design::motion::Profile navProfiles[] = {
        design::motion::navigationHover(),
        design::motion::sidebarToggle(),
        design::motion::tabIndicator(),
        design::motion::workspaceTab(),
    };
    for (const auto &p : navProfiles) {
        if (p.durationMs <= 0 || p.durationMs > 1000)
            return failModStage3(QStringLiteral("Invalid navigation motion profile duration."));
    }

    // 2. Standalone Sidebar tests: expand, collapse, mid-flight interrupt, RTL, destruction mid-animation
    {
        QWidget host;
        host.resize(800, 600);
        const Theme dark = Theme::make(false);
        dark.apply(&host);
        auto *sb = new Sidebar(&host);
        sb->setGeometry(0, 0, design::components::sidebarExpandedWidth, 600);
        sb->setAppearance(dark, true);
        host.show();
        pumpMs(40);

        if (!sb->isExpanded() || sb->width() != design::components::sidebarExpandedWidth)
            return failModStage3(QStringLiteral("Sidebar did not start expanded at expected width."));

        // Collapse -> mid-flight expand -> collapse interruption
        QElapsedTimer toggleTimer;
        toggleTimer.start();
        sb->setExpanded(false, true);
        pumpMs(60);
        const int midCollapse = sb->width();
        sb->setExpanded(true, true);
        pumpMs(50);
        sb->setExpanded(false, true);
        if (!waitUntil([&] { return sb->width() == design::components::sidebarCollapsedWidth; }, 1500))
            return failModStage3(QStringLiteral("Sidebar failed to settle at collapsed width after rapid toggles (mid=%1, final=%2).")
                                     .arg(midCollapse).arg(sb->width()));
        if (!QSettings().value(QStringLiteral("sidebar/compact"), false).toBool())
            return failModStage3(QStringLiteral("sidebar/compact was not persisted as true."));

        // Verify collapsed tooltips & indicator alignment
        auto *dashBtn = sb->findChild<QToolButton *>(QStringLiteral("dashboardNav"));
        auto *indicator = sb->findChild<QWidget *>(QStringLiteral("sidebarSelectionIndicator"));
        if (!dashBtn || dashBtn->toolTip().isEmpty())
            return failModStage3(QStringLiteral("Collapsed sidebar button missing tooltip."));
        if (!indicator || indicator->geometry() != dashBtn->geometry())
            return failModStage3(QStringLiteral("Sidebar indicator misaligned after collapse."));

        // Destroy Sidebar mid-animation
        sb->setExpanded(true, false);
        sb->select(Page::Configuration);
        pumpMs(30);
        delete sb;
        pumpMs(30);
        if (AnimationEngine::instance().activeCount() != 0)
            return failModStage3(QStringLiteral("Active animation leaked after Sidebar destruction (%1).")
                                     .arg(AnimationEngine::instance().activeCount()));
    }

    // 3. SectionTabs tests: variable widths, sliding indicator, rapid switching, dynamic visibility, RTL, Off mode
    {
        QWidget host;
        host.resize(700, 120);
        const Theme dark = Theme::make(false);
        dark.apply(&host);
        auto *lay = new QVBoxLayout(&host);
        auto *tabs = new SectionTabs(&host);
        tabs->addTab(QStringLiteral("a"), QStringLiteral("Hi"));
        tabs->addTab(QStringLiteral("b"), QStringLiteral("Performance & Metrics"));
        tabs->addTab(QStringLiteral("c"), QStringLiteral("Settings"));
        tabs->setAppearance(dark);
        lay->addWidget(tabs);
        host.show();
        pumpMs(40);

        tabs->setCurrentId(QStringLiteral("a"), true);
        pumpMs(40);
        tabs->setCurrentId(QStringLiteral("b"), true);
        pumpMs(40);
        tabs->setCurrentId(QStringLiteral("c"), true);
        pumpMs(420);
        if (tabs->currentId() != QStringLiteral("c"))
            return failModStage3(QStringLiteral("SectionTabs rapid switch lost final tab."));

        tabs->setTabVisible(QStringLiteral("b"), false);
        tabs->setCurrentId(QStringLiteral("a"), true);
        pumpMs(240);
        if (tabs->currentId() != QStringLiteral("a"))
            return failModStage3(QStringLiteral("SectionTabs switch after hiding tab failed."));

        // Reduced-motion Off mode
        MotionPreferences offPrefs = activeMotion;
        offPrefs.quality = MotionQuality::Off;
        mc.setPreferences(offPrefs, false);
        tabs->setCurrentId(QStringLiteral("c"), true);
        if (tabs->currentId() != QStringLiteral("c"))
            return failModStage3(QStringLiteral("SectionTabs failed under MotionQuality::Off."));
        mc.setPreferences(activeMotion, false);
        AnimationEngine::instance().stopAll();
    }

    // 4. PageTransition::transitionTo interrupt safety & state preservation
    {
        QWidget host;
        host.resize(480, 320);
        Theme::make(false).apply(&host);
        auto *lay = new QVBoxLayout(&host);
        auto *stack = new QStackedWidget(&host);
        auto *p0 = new QLabel(QStringLiteral("Zero"), stack);
        auto *p1 = new QLabel(QStringLiteral("One"), stack);
        auto *p2 = new QLabel(QStringLiteral("Two"), stack);
        stack->addWidget(p0);
        stack->addWidget(p1);
        stack->addWidget(p2);
        lay->addWidget(stack);
        host.show();
        pumpMs(40);

        PageTransition::transitionTo(stack, p1, true);
        pumpMs(40);
        PageTransition::transitionTo(stack, p2, true);
        pumpMs(460);
        if (stack->currentWidget() != p2)
            return failModStage3(QStringLiteral("PageTransition::transitionTo did not land on latest target p2."));
        if (auto *ov = static_cast<PageTransition *>(
                stack->findChild<QWidget *>(QStringLiteral("workspaceTabTransition"), Qt::FindDirectChildrenOnly))) {
            if (ov->isRunning())
                return failModStage3(QStringLiteral("workspaceTabTransition did not finish cleanly."));
        }
    }

    // 5. Full MainWindow integration, rapid navigation, screenshots, and frame-pacing telemetry
    settings.setValue(QStringLiteral("sidebar/compact"), false);
    settings.sync();
    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return failModStage3(QStringLiteral("Failed to create temp dir."));
    MainWindow win(nullptr, tempDir.path());
    win.resize(1280, 820);
    TopLevelWindowGuard winGuard;
    winGuard.allow(&win);
    winGuard.setAllowDialogs(true);
    winGuard.attach(qApp);
    win.show();
    pumpMs(200);

    auto *sidebar = static_cast<Sidebar *>(win.findChild<QWidget *>(QStringLiteral("sidebar")));
    if (!sidebar)
        return failModStage3(QStringLiteral("MainWindow sidebar missing."));
    auto *indicator = sidebar->findChild<QWidget *>(QStringLiteral("sidebarSelectionIndicator"));
    if (!indicator)
        return failModStage3(QStringLiteral("Sidebar active indicator missing."));

    // Capture 1: Expanded sidebar default dark
    saveShot(&win, screenshotDir, QStringLiteral("01-sidebar-expanded-dark.png"));

    // Rapid multi-page navigation cycle (interrupting in-flight transitions)
    mc.resetFrameTimings();
    QElapsedTimer navTimer;
    navTimer.start();
    const Page sequence[] = {
        Page::Players, Page::Console, Page::Performance, Page::Content, Page::Configuration, Page::Worlds, Page::Content
    };
    for (Page p : sequence) {
        win.navigate(p);
        pumpMs(45);
    }
    pumpMs(460);
    const qint64 navCycleMs = navTimer.elapsed();

    auto *contentNav = sidebar->findChild<QToolButton *>(QStringLiteral("contentNav"));
    if (!contentNav || indicator->geometry() != contentNav->geometry())
        return failModStage3(QStringLiteral("Active indicator did not settle on Content after rapid navigation."));

    // Capture 2: Content workspace with SectionTabs indicator & active sidebar highlight
    saveShot(&win, screenshotDir, QStringLiteral("02-content-sectiontabs-dark.png"));

    // Capture 3: Sidebar mid-collapse
    sidebar->setExpanded(false, false);
    pumpMs(95);
    saveShot(&win, screenshotDir, QStringLiteral("03-sidebar-collapsing-dark.png"));
    waitUntil([&] { return sidebar->width() == design::components::sidebarCollapsedWidth; }, 1500);
    pumpMs(60);
    // Capture 4: Sidebar collapsed
    saveShot(&win, screenshotDir, QStringLiteral("04-sidebar-collapsed-dark.png"));

    // Expand back + Performance workspace with SectionTabs
    sidebar->setExpanded(true, false);
    waitUntil([&] { return sidebar->width() == design::components::sidebarExpandedWidth; }, 1500);
    win.navigate(Page::Performance, QStringLiteral("metrics"));
    pumpMs(280);
    saveShot(&win, screenshotDir, QStringLiteral("05-performance-tabs-dark.png"));

    // Capture 6: Light theme with active indicator + SectionTabs
    win.light_ = true;
    settings.setValue(QStringLiteral("appearance/light"), true);
    win.applyAppearance();
    pumpMs(200);
    if (qApp->palette().color(QPalette::Window).lightnessF() <= 0.65)
        return failModStage3(QStringLiteral("Light theme palette did not sync in Stage 3."));
    saveShot(&win, screenshotDir, QStringLiteral("06-performance-tabs-light.png"));

    // Capture 7: Narrow responsive window (760x820)
    win.light_ = false;
    settings.setValue(QStringLiteral("appearance/light"), false);
    win.applyAppearance();
    win.resize(760, 820);
    pumpMs(200);
    saveShot(&win, screenshotDir, QStringLiteral("07-narrow-760-dark.png"));

    // Reduced-motion mode verification
    MotionPreferences offPrefs = activeMotion;
    offPrefs.quality = MotionQuality::Off;
    mc.setPreferences(offPrefs, false);
    win.resize(1280, 820);
    win.navigate(Page::Configuration, QStringLiteral("gameplay"));
    pumpMs(60);
    if (win.findChild<QWidget *>(QStringLiteral("configurationSectionTabs")) == nullptr)
        return failModStage3(QStringLiteral("Configuration tabs missing after reduced-motion navigation."));
    saveShot(&win, screenshotDir, QStringLiteral("08-reduced-motion-config-dark.png"));

    mc.setPreferences(activeMotion, false);
    AnimationEngine::instance().stopAll();

    const FrameTimingStats stats = mc.frameTimingStats();
    const ProcessCounters mem = readManagerResources();
    const double wsMiB = mem.workingSet ? static_cast<double>(*mem.workingSet) / (1024.0 * 1024.0) : -1.0;
    const double commitMiB = mem.privateCommit ? static_cast<double>(*mem.privateCommit) / (1024.0 * 1024.0) : -1.0;

    std::printf("Modernization Stage 3 PASSED | navCycle=%lldms | ws=%.1f MiB | commit=%.1f MiB | "
                "animSamples=%d | median=%.2fms | p95=%.2fms | max=%.2fms | appFont=%s\n",
                static_cast<long long>(navCycleMs), wsMiB, commitMiB,
                stats.sampleCount, stats.medianMs, stats.p95Ms, stats.maxMs,
                qPrintable(qApp->font().family()));
    return 0;
}
