#include "platform/WindowsResources.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Controls.hpp"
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
#include <QFontDatabase>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMenu>
#include <QPalette>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <cstdio>
#include <functional>

namespace {

int failModStage1(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 1 test FAILED: %s\n", qPrintable(reason));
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

bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 4000)
{
    const QDeadlineTimer deadline(timeoutMs);
    while (!pred() && !deadline.hasExpired()) {
        QApplication::processEvents(QEventLoop::AllEvents, 16);
        if (!pred()) {
            QEventLoop loop;
            QTimer::singleShot(12, &loop, &QEventLoop::quit);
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
    pumpMs(220);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

bool checkTextLayout(const QFont &font, const QString &sample, QString *err)
{
    QTextLayout layout(sample, font);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    if (!line.isValid()) {
        if (err) *err = QStringLiteral("Invalid QTextLine for sample: %1").arg(sample);
        return false;
    }
    line.setLineWidth(480);
    layout.endLayout();
    if (line.naturalTextWidth() <= 0.0 || line.height() <= 0.0) {
        if (err) *err = QStringLiteral("Zero advance/height for sample: %1").arg(sample);
        return false;
    }
    return true;
}

bool checkThemeSemanticTokens(const Theme &theme, QString *err)
{
    const struct {
        const char *name;
        QColor color;
    } checks[] = {
        {"background", theme.background},
        {"secondaryBackground", theme.secondaryBackground},
        {"elevatedSurface", theme.elevatedSurface},
        {"sidebar", theme.sidebar},
        {"card", theme.card},
        {"border", theme.border},
        {"separator", theme.separator},
        {"accent", theme.accent},
        {"secondaryAccent", theme.secondaryAccent},
        {"hoverAccent", theme.hoverAccent},
        {"pressed", theme.pressed},
        {"focus", theme.focus},
        {"disabled", theme.disabled},
        {"text", theme.text},
        {"muted", theme.muted},
        {"success", theme.success},
        {"error", theme.error},
        {"warning", theme.warning},
        {"info", theme.info},
        {"graphPrimary", theme.graphPrimary},
        {"graphSecondary", theme.graphSecondary},
        {"graphGrid", theme.graphGrid},
    };
    for (const auto &item : checks) {
        if (!item.color.isValid()) {
            if (err) *err = QStringLiteral("Invalid semantic token '%1'").arg(QString::fromLatin1(item.name));
            return false;
        }
    }
    return true;
}

} // namespace

int runPhase24ModernizationStage1(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage1-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QElapsedTimer startupTimer;
    startupTimer.start();

    auto &mc = MotionController::instance();
    const MotionPreferences savedMotion = mc.preferences();
    auto &engine = AnimationEngine::instance();

    MotionPreferences activePrefs = MotionPreferences::defaults();
    activePrefs.enabled = true;
    activePrefs.quality = MotionQuality::Balanced;
    activePrefs.speedMultiplier = 1.0;
    activePrefs.respectOsPreference = false;
    activePrefs.adaptiveQuality = false;
    mc.setPreferences(activePrefs, false);
    mc.resetFrameTimings();

    // 1. DesignTokens & Theme semantic tokens
    QString err;
    const Theme dark = Theme::make(false);
    const Theme light = Theme::make(true);
    if (!checkThemeSemanticTokens(dark, &err))
        return failModStage1(QStringLiteral("Dark theme: %1").arg(err));
    if (!checkThemeSemanticTokens(light, &err))
        return failModStage1(QStringLiteral("Light theme: %1").arg(err));

    const design::motion::Profile profiles[] = {
        design::motion::microInteraction(),
        design::motion::button(),
        design::motion::hover(),
        design::motion::cardEntrance(),
        design::motion::pageTransition(),
        design::motion::dialog(),
        design::motion::toast(),
        design::motion::expandable(),
    };
    for (const auto &p : profiles) {
        if (p.durationMs <= 0 || p.durationMs > 1000)
            return failModStage1(QStringLiteral("Motion profile duration out of bounds: %1").arg(p.durationMs));
    }

    // Color blending sanity
    const QColor blended = AnimationEngine::lerpColor(QColor(0, 0, 0), QColor(200, 100, 50), 0.5);
    if (std::abs(blended.red() - 100) > 2 || std::abs(blended.green() - 50) > 2 || std::abs(blended.blue() - 25) > 2)
        return failModStage1(QStringLiteral("AnimationEngine::lerpColor inaccurate."));

    // 2. Typography & bundled fonts + fallback + multilingual rendering
    auto &typo = TypographyManager::instance();
    const QStringList families = QFontDatabase::families();
    if (!families.contains(QStringLiteral("Inter"), Qt::CaseInsensitive))
        return failModStage1(QStringLiteral("Bundled font 'Inter' is not registered."));
    if (!families.contains(QStringLiteral("JetBrains Mono"), Qt::CaseInsensitive))
        return failModStage1(QStringLiteral("Bundled font 'JetBrains Mono' is not registered."));

    const QString appFamily = qApp->font().family();
    QWidget probeWidget;
    QDialog probeDialog(&probeWidget);
    QMenu probeMenu(&probeWidget);
    if (probeWidget.font().family() != appFamily || probeDialog.font().family() != appFamily
        || probeMenu.font().family() != appFamily) {
        return failModStage1(QStringLiteral("Global font inheritance mismatch (app=%1 widget=%2 dialog=%3 menu=%4).")
                                 .arg(appFamily, probeWidget.font().family(), probeDialog.font().family(), probeMenu.font().family()));
    }

    TypographyPreferences missingPref = typo.preferences();
    missingPref.appFamily = QStringLiteral("__NonExistentFont_Stage1_Check__");
    const QFont fallbackFont = typo.effectiveAppFont(missingPref);
    if (fallbackFont.family().compare(QStringLiteral("Inter"), Qt::CaseInsensitive) != 0)
        return failModStage1(QStringLiteral("Missing font did not fall back to Inter (got %1).").arg(fallbackFont.family()));

    const QString samples[] = {
        QStringLiteral("Endstone Manager · 1234567890 · TPS 20.0 · 99.4%"),
        QStringLiteral("لوحة التحكم · إدارة الخادم"),
        QStringLiteral("サーバー管理 · 服务器状态 · 서버 상태"),
        QStringLiteral("Сервер работает · ✓ ★ →"),
    };
    for (const auto &s : samples) {
        if (!checkTextLayout(qApp->font(), s, &err))
            return failModStage1(err);
    }

    // 3. AnimationEngine lifecycle tests
    QWidget host;
    host.resize(640, 480);
    dark.apply(&host);
    // Zero light-grey Fusion flash check on qApp->palette()
    if (qApp->palette().color(QPalette::Window).lightnessF() >= 0.25)
        return failModStage1(QStringLiteral("qApp->palette() Window color is too light in dark mode (%1).")
                                 .arg(qApp->palette().color(QPalette::Window).name()));
    light.apply(&host);
    if (qApp->palette().color(QPalette::Window).lightnessF() <= 0.65)
        return failModStage1(QStringLiteral("qApp->palette() Window color did not switch to light mode (%1).")
                                 .arg(qApp->palette().color(QPalette::Window).name()));
    dark.apply(&host);

    // PageTransition uses WA_NoSystemBackground so the themed incoming page crossfades smoothly underneath
    // while qApp->palette() keeps newly constructed surfaces dark (zero #F0F0F0 Fusion flash).
    PageTransition pt(&host);
    if (!pt.testAttribute(Qt::WA_TransparentForMouseEvents))
        return failModStage1(QStringLiteral("PageTransition must stay transparent for mouse events."));
    if (!pt.testAttribute(Qt::WA_NoSystemBackground))
        return failModStage1(QStringLiteral("PageTransition must keep WA_NoSystemBackground for true crossfade."));

    auto *child = new QWidget(&host);
    child->setGeometry(20, 20, 200, 80);
    host.show();
    child->show();
    pumpMs(40);

    // 3a. Fade attaches QGraphicsOpacityEffect while active and removes it when finishing at 1.0
    bool fadeDone = false;
    auto *fadeAnim = engine.fade(child, 0.2, 1.0, MotionController::Scope::MicroInteraction, 80,
                                 QStringLiteral("fadeTest"), [&fadeDone] { fadeDone = true; });
    if (!fadeAnim || !engine.isRunning(child, QStringLiteral("fadeTest")))
        return failModStage1(QStringLiteral("Fade animation did not start."));
    if (!qobject_cast<QGraphicsOpacityEffect *>(child->graphicsEffect()))
        return failModStage1(QStringLiteral("Fade animation did not attach QGraphicsOpacityEffect."));
    if (!waitUntil([&] { return fadeDone; }, 2000))
        return failModStage1(QStringLiteral("Fade animation did not complete."));
    pumpMs(30);
    if (child->graphicsEffect() != nullptr)
        return failModStage1(QStringLiteral("Fade animation leaked QGraphicsOpacityEffect after reaching opacity 1.0."));

    // 3b. Per-(target, key) replacement & cancel
    double lastScalar = -1.0;
    int firstDoneCount = 0;
    int secondDoneCount = 0;
    engine.animateScalar(child, QStringLiteral("scalar"), 0.0, 1.0, MotionController::Scope::MicroInteraction, 300,
                         [&](double v) { lastScalar = v; }, [&] { ++firstDoneCount; });
    if (engine.activeCount() < 1)
        return failModStage1(QStringLiteral("Expected active scalar animation."));
    engine.animateScalar(child, QStringLiteral("scalar"), 0.2, 0.8, MotionController::Scope::MicroInteraction, 80,
                         [&](double v) { lastScalar = v; }, [&] { ++secondDoneCount; });
    if (engine.activeCount() != 1)
        return failModStage1(QStringLiteral("Replacement animation left duplicate entries (active=%1).").arg(engine.activeCount()));
    if (!waitUntil([&] { return secondDoneCount == 1; }, 2000))
        return failModStage1(QStringLiteral("Replacement scalar animation did not finish."));
    if (firstDoneCount != 0)
        return failModStage1(QStringLiteral("Interrupted scalar animation fired finished callback."));
    if (std::abs(lastScalar - 0.8) > 0.02)
        return failModStage1(QStringLiteral("Final scalar value mismatch (got %1).").arg(lastScalar));

    // 3c. Color interpolation
    QColor lastColor;
    bool colorDone = false;
    engine.animateColor(child, QStringLiteral("color"), QColor(0, 0, 0), QColor(255, 128, 0),
                        MotionController::Scope::MicroInteraction, 80,
                        [&](const QColor &c) { lastColor = c; }, [&] { colorDone = true; });
    if (!waitUntil([&] { return colorDone; }, 2000))
        return failModStage1(QStringLiteral("Color animation did not complete."));
    if (lastColor != QColor(255, 128, 0))
        return failModStage1(QStringLiteral("Color animation final value mismatch."));

    // 3d. Expand / reverse / restore QWIDGETSIZE_MAX
    auto *expandTarget = new QWidget(&host);
    expandTarget->setGeometry(20, 120, 200, 0);
    expandTarget->hide();
    bool expandDone = false;
    engine.animateHeight(expandTarget, 0, 120, true, MotionController::Scope::Expandable, 180,
                         QStringLiteral("height"), [&] { expandDone = true; });
    pumpMs(40);
    bool collapseDone = false;
    engine.animateHeight(expandTarget, qMax(1, expandTarget->height()), 0, true, MotionController::Scope::Expandable, 80,
                         QStringLiteral("height"), [&] { collapseDone = true; });
    if (!waitUntil([&] { return collapseDone; }, 2000))
        return failModStage1(QStringLiteral("Reversed height animation did not finish."));
    if (expandTarget->isVisible() || expandTarget->maximumHeight() != QWIDGETSIZE_MAX)
        return failModStage1(QStringLiteral("Collapsed height animation did not hide widget or restore QWIDGETSIZE_MAX."));

    // 3e. Parallel & sequential groups
    auto *pTargetA = new QWidget(&host);
    auto *pTargetB = new QWidget(&host);
    pTargetA->setGeometry(20, 220, 80, 40);
    pTargetB->setGeometry(120, 220, 80, 40);
    pTargetA->show();
    pTargetB->show();
    bool parallelDone = false;
    auto *a1 = new QPropertyAnimation(pTargetA, "geometry");
    a1->setDuration(70);
    a1->setStartValue(pTargetA->geometry());
    a1->setEndValue(pTargetA->geometry().translated(10, 0));
    auto *a2 = new QPropertyAnimation(pTargetB, "geometry");
    a2->setDuration(70);
    a2->setStartValue(pTargetB->geometry());
    a2->setEndValue(pTargetB->geometry().translated(-10, 0));
    engine.runParallel(&host, QStringLiteral("par"), {a1, a2}, MotionController::Scope::PageTransition,
                       [&] { parallelDone = true; });
    if (!waitUntil([&] { return parallelDone; }, 2000))
        return failModStage1(QStringLiteral("Parallel animation group did not finish."));

    bool seqDone = false;
    auto *s1 = new QPropertyAnimation(pTargetA, "geometry");
    s1->setDuration(40);
    s1->setStartValue(pTargetA->geometry());
    s1->setEndValue(QRect(20, 220, 80, 40));
    auto *s2 = new QPropertyAnimation(pTargetB, "geometry");
    s2->setDuration(40);
    s2->setStartValue(pTargetB->geometry());
    s2->setEndValue(QRect(120, 220, 80, 40));
    engine.runSequential(&host, QStringLiteral("seq"), {s1, s2}, MotionController::Scope::PageTransition,
                         [&] { seqDone = true; });
    if (!waitUntil([&] { return seqDone; }, 2000))
        return failModStage1(QStringLiteral("Sequential animation group did not finish."));

    // 3f. Staggered entrance cap
    QList<QWidget *> cards;
    for (int i = 0; i < design::motion::maxCardEntranceStaggerItems + 4; ++i) {
        auto *w = new QWidget(&host);
        w->setGeometry(10, 10 + i * 20, 120, 16);
        w->show();
        cards.push_back(w);
    }
    engine.stopAll();
    engine.staggeredEntrance(cards, MotionController::Scope::CardEntrance);
    if (engine.activeCount() > design::motion::maxCardEntranceStaggerItems)
        return failModStage1(QStringLiteral("staggeredEntrance exceeded max cap (%1).")
                                 .arg(engine.activeCount()));
    engine.stopAll();

    // 3g. Widget destruction mid-animation safety
    auto *ephemeral = new QWidget(&host);
    ephemeral->setGeometry(50, 50, 100, 60);
    ephemeral->show();
    engine.fade(ephemeral, 1.0, 0.3, MotionController::Scope::MicroInteraction, 300);
    engine.slide(ephemeral, QPoint(0, 12), true, MotionController::Scope::CardEntrance, 300);
    engine.animateScalar(ephemeral, QStringLiteral("s"), 0.0, 1.0, MotionController::Scope::MicroInteraction, 300,
                         [](double) {});
    engine.animateColor(ephemeral, QStringLiteral("c"), dark.card, dark.hover,
                        MotionController::Scope::MicroInteraction, 300, [](const QColor &) {});
    delete ephemeral;
    pumpMs(40);
    if (engine.activeCount() != 0)
        return failModStage1(QStringLiteral("Active animation entries leaked after widget destruction (%1).")
                                 .arg(engine.activeCount()));

    // 3h. Hidden widget handling
    auto *hiddenW = new QWidget(&host);
    hiddenW->setGeometry(0, 0, 80, 40);
    hiddenW->hide();
    bool hiddenStepFinal = false;
    auto *hiddenAnim = engine.animateScalar(hiddenW, QStringLiteral("hs"), 0.0, 1.0,
                                            MotionController::Scope::MicroInteraction, 150,
                                            [&](double v) { hiddenStepFinal = (std::abs(v - 1.0) < 0.001); });
    if (hiddenAnim != nullptr || !hiddenStepFinal)
        return failModStage1(QStringLiteral("Hidden widget should snap immediately without starting an animation."));

    // 3i. Reduced / Off motion modes
    MotionPreferences offPrefs = activePrefs;
    offPrefs.quality = MotionQuality::Off;
    mc.setPreferences(offPrefs, false);
    bool offSnapped = false;
    if (engine.animateScalar(child, QStringLiteral("off"), 0.0, 1.0,
                             MotionController::Scope::MicroInteraction, 200,
                             [&](double v) { offSnapped = (std::abs(v - 1.0) < 0.001); }) != nullptr || !offSnapped)
        return failModStage1(QStringLiteral("MotionQuality::Off did not snap scalar animation immediately."));
    mc.setPreferences(activePrefs, false);

    // 3j. Upgraded widgets smoke check (ActionButton, ContentCard, ExpandableSection)
    auto *widgetLayout = new QVBoxLayout(child);
    auto *btn = new ActionButton(QStringLiteral("Start"), QStringLiteral("start"), true);
    btn->setAppearance(dark, true);
    auto *card = new ContentCard(QStringLiteral("Survival Server"), QStringLiteral("Zero-QSS hover color check"), child);
    card->setAppearance(dark);
    auto *section = new ExpandableSection(QStringLiteral("Advanced"), false, child);
    section->setAppearance(dark);
    section->bodyLayout()->addWidget(new QLabel(QStringLiteral("Details"), section));
    widgetLayout->addWidget(btn);
    widgetLayout->addWidget(card);
    widgetLayout->addWidget(section);
    pumpMs(40);
    card->playEntrance(0);
    section->setExpanded(true);
    pumpMs(260);
    section->setExpanded(false);
    pumpMs(260);
    engine.stopAll();
    if (engine.activeCount() != 0)
        return failModStage1(QStringLiteral("engine.stopAll() did not clear all active entries."));

    // 4. Full MainWindow integration & screenshot capture
    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return failModStage1(QStringLiteral("Failed to create temporary directory."));
    MainWindow window(nullptr, tempDir.path());
    window.resize(1280, 800);
    window.show();
    pumpMs(180);

    const qint64 startupMs = startupTimer.elapsed();
    if (qApp->palette().color(QPalette::Window).lightnessF() >= 0.25)
        return failModStage1(QStringLiteral("MainWindow dark theme did not synchronize qApp->palette()."));

    // Navigate key pages & capture screenshots (wait past transition so settled UI is inspected)
    window.navigate(Page::Dashboard);
    pumpMs(280);
    saveShot(&window, screenshotDir, QStringLiteral("01-dashboard-dark.png"));

    window.navigate(Page::Content);
    pumpMs(320);
    saveShot(&window, screenshotDir, QStringLiteral("02-content-dark.png"));

    window.navigate(Page::Console);
    pumpMs(280);
    saveShot(&window, screenshotDir, QStringLiteral("03-console-dark.png"));

    window.openApplicationSettings(QStringLiteral("general"));
    pumpMs(180);
    if (auto *settingsDlg = window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog"))) {
        saveShot(settingsDlg, screenshotDir, QStringLiteral("04-settings-general-dark.png"));
        window.openApplicationSettings(QStringLiteral("typography"));
        saveShot(settingsDlg, screenshotDir, QStringLiteral("05-settings-typography-dark.png"));
        settingsDlg->close();
        pumpMs(100);
    }

    // Confirm dialog animation test
    bool confirmResolved = false;
    window.confirm(QStringLiteral("Stage 1 Check"), QStringLiteral("Testing zero-flash dark dialog open."),
                   QStringLiteral("Confirm"), [&](bool) { confirmResolved = true; });
    pumpMs(160);
    if (auto *confirmDlg = window.findChild<QDialog *>(QStringLiteral("confirmation"))) {
        saveShot(confirmDlg, screenshotDir, QStringLiteral("06-confirm-dialog-dark.png"));
        confirmDlg->reject();
        waitUntil([&] { return confirmResolved; }, 1500);
    }

    // Toast animation test
    window.showToast(QStringLiteral("Modernization Stage 1 active"));
    pumpMs(180);

    engine.stopAll();
    const FrameTimingStats stats = mc.frameTimingStats();
    const ProcessCounters mem = readManagerResources();
    const double wsMiB = mem.workingSet ? static_cast<double>(*mem.workingSet) / (1024.0 * 1024.0) : -1.0;
    const double commitMiB = mem.privateCommit ? static_cast<double>(*mem.privateCommit) / (1024.0 * 1024.0) : -1.0;

    std::printf("Modernization Stage 1 PASSED | startup=%lldms | ws=%.1f MiB | commit=%.1f MiB | "
                "animSamples=%d | median=%.2fms | p95=%.2fms | max=%.2fms | appFont=%s\n",
                static_cast<long long>(startupMs), wsMiB, commitMiB,
                stats.sampleCount, stats.medianMs, stats.p95Ms, stats.maxMs,
                qPrintable(qApp->font().family()));

    mc.setPreferences(savedMotion, false);
    return 0;
}
