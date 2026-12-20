#include "platform/WindowsResources.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Sidebar.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/TypographySettingsPage.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFontMetricsF>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QToolButton>
#include <QStackedWidget>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace {

int failStage4(const QString &reason)
{
    std::fprintf(stderr, "Stage 4 Design/Typography/Motion test FAILED: %s\n", qPrintable(reason));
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
    pumpMs(240);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

bool checkMultilingualLayout(const QFont &font, const QString &sample, QString *err)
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

} // namespace

int runPhase21Stage4DesignMotion(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage4-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};
    const int stressIdx = arguments.indexOf(QStringLiteral("--stage4-stress"));
    const int stressSeconds = stressIdx >= 0 ? qBound(1, arguments.value(stressIdx + 1).toInt(), 60) : 0;

    QTemporaryDir tempRoot;
    if (!tempRoot.isValid())
        return failStage4(QStringLiteral("Could not create temporary test directory."));

    // Backup settings so the test never pollutes the user's real preferences.
    const auto origTypo = TypographyManager::instance().preferences();
    const auto origMotion = MotionController::instance().preferences();
    const QString origAccent = Theme::savedAccentPreset();
    const QColor origCustomAccent = Theme::savedCustomAccent();
    QSettings settings;
    const QVariant origLight = settings.value(QStringLiteral("appearance/light"));
    const QVariant origAnim = settings.value(QStringLiteral("appearance/animations"));

    auto restoreSettings = [&] {
        TypographyManager::instance().setPreferences(origTypo, true);
        MotionController::instance().setPreferences(origMotion, true);
        Theme::saveAccentPreference(origAccent, origCustomAccent);
        if (origLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), origLight);
        else settings.remove(QStringLiteral("appearance/light"));
        if (origAnim.isValid()) settings.setValue(QStringLiteral("appearance/animations"), origAnim);
        else settings.remove(QStringLiteral("appearance/animations"));
    };

    // 1. Bundled SIL OFL fonts loaded once
    auto &tm = TypographyManager::instance();
    tm.initialize();
    for (const QString &fam : {QStringLiteral("Inter"), QStringLiteral("Manrope"), QStringLiteral("Outfit"),
                               QStringLiteral("Noto Sans"), QStringLiteral("Noto Sans Arabic"),
                               QStringLiteral("JetBrains Mono")}) {
        if (!tm.isFamilyAvailable(fam))
            return failStage4(QStringLiteral("Bundled font missing or unloaded: %1").arg(fam));
    }
    if (!tm.isMonospaceFont(QStringLiteral("JetBrains Mono")))
        return failStage4(QStringLiteral("JetBrains Mono was not detected as monospace."));
    if (tm.isMonospaceFont(QStringLiteral("Inter")))
        return failStage4(QStringLiteral("Inter was falsely detected as monospace."));

    // 2. Custom font import, duplicate detection, persistence, invalid rejection, removal & source preservation
    const QString userFontsDir = tm.userFontsDirectory();
    if (!userFontsDir.contains(QStringLiteral("user-fonts"), Qt::CaseInsensitive))
        return failStage4(QStringLiteral("user-fonts directory is not under AppDataLocation: %1").arg(userFontsDir));

    QFile bundledOutfit(QStringLiteral(":/fonts/Outfit-Variable.ttf"));
    if (!bundledOutfit.open(QIODevice::ReadOnly))
        return failStage4(QStringLiteral("Could not read bundled Outfit-Variable.ttf resource."));
    const QByteArray outfitBytes = bundledOutfit.readAll();
    bundledOutfit.close();

    const QString copyTtf = tempRoot.filePath(QStringLiteral("TestImport-Outfit.ttf"));
    const QString copyOtf = tempRoot.filePath(QStringLiteral("TestImport-Outfit.otf"));
    const QString badExt = tempRoot.filePath(QStringLiteral("not-a-font.txt"));
    const QString emptyTtf = tempRoot.filePath(QStringLiteral("empty.ttf"));
    const QString corruptTtf = tempRoot.filePath(QStringLiteral("corrupt.ttf"));
    {
        QFile f(copyTtf);
        if (!f.open(QIODevice::WriteOnly) || f.write(outfitBytes) != outfitBytes.size())
            return failStage4(QStringLiteral("Failed to stage temporary .ttf fixture."));
    }
    {
        QFile f(copyOtf);
        if (!f.open(QIODevice::WriteOnly) || f.write(outfitBytes) != outfitBytes.size())
            return failStage4(QStringLiteral("Failed to stage temporary .otf fixture."));
    }
    {
        QFile f(badExt);
        if (!f.open(QIODevice::WriteOnly)) return failStage4(QStringLiteral("Failed to write badExt fixture."));
        f.write("plain text");
    }
    {
        QFile f(emptyTtf);
        if (!f.open(QIODevice::WriteOnly)) return failStage4(QStringLiteral("Failed to write emptyTtf fixture."));
    }
    {
        QFile f(corruptTtf);
        if (!f.open(QIODevice::WriteOnly)) return failStage4(QStringLiteral("Failed to write corruptTtf fixture."));
        f.write("BAD!0123456789ABCDEF");
    }

    if (tm.importCustomFont(badExt).ok) return failStage4(QStringLiteral("Unsupported .txt extension was accepted."));
    if (tm.importCustomFont(emptyTtf).ok) return failStage4(QStringLiteral("Empty font file was accepted."));
    if (tm.importCustomFont(corruptTtf).ok) return failStage4(QStringLiteral("Corrupt magic font file was accepted."));

    const auto imp1 = tm.importCustomFont(copyTtf);
    if (!imp1.ok || imp1.duplicate || imp1.info.family.isEmpty())
        return failStage4(QStringLiteral("Valid TTF import failed: %1").arg(imp1.error));
    const auto impDup = tm.importCustomFont(copyOtf);
    if (!impDup.ok || !impDup.duplicate)
        return failStage4(QStringLiteral("SHA-256 duplicate import was not detected."));

    // Persistence across reload
    tm.reloadImportedFonts();
    bool foundAfterReload = false;
    for (const auto &info : tm.importedFonts()) {
        if (info.sha256 == imp1.info.sha256 && info.loaded) {
            foundAfterReload = true;
            break;
        }
    }
    if (!foundAfterReload)
        return failStage4(QStringLiteral("Imported font did not persist after reloadImportedFonts()."));

    // Select imported font then remove it -> safe fallback to Inter and original source file untouched
    TypographyPreferences customPrefs = TypographyPreferences::defaults();
    customPrefs.appFamily = imp1.info.family;
    tm.setPreferences(customPrefs, true);
    QString rmErr;
    if (!tm.removeImportedFont(imp1.info.id, &rmErr))
        return failStage4(QStringLiteral("Failed to remove imported font: %1").arg(rmErr));
    if (!QFile::exists(copyTtf))
        return failStage4(QStringLiteral("Removing imported font deleted the user's original source file."));
    if (tm.preferences().appFamily != QStringLiteral("Inter"))
        return failStage4(QStringLiteral("Removing active custom font did not fall back safely to Inter."));

    // 3. Multilingual & bold layout checks
    TypographyPreferences boldLarge = TypographyPreferences::defaults();
    boldLarge.baseFontSize = 16;
    boldLarge.boldMode = true;
    boldLarge.bodyWeight = 700;
    const QFont boldFont = tm.fontForRole(TypographyManager::Role::Body, boldLarge);
    const QStringList samples{
        QStringLiteral("Endstone Manager — Survival SMP"),
        QStringLiteral("مدير إندستون — الخادم متصل"),
        QStringLiteral("日本語サーバー管理パネル"),
        QStringLiteral("한국어 서버 관리 인터페이스"),
        QStringLiteral("中文服务器管理控制台"),
        QStringLiteral("Панель управления сервером")
    };
    for (const QString &s : samples) {
        QString err;
        if (!checkMultilingualLayout(boldFont, s, &err))
            return failStage4(err);
    }

    // 4. Design tokens: 7 accent presets + custom contrast safeguard + bounded icon cache
    int presetsChecked = 0;
    for (const auto &preset : design::accentPresets()) {
        const Theme dark = Theme::make(false, QString::fromLatin1(preset.id));
        const Theme light = Theme::make(true, QString::fromLatin1(preset.id));
        if (!dark.accent.isValid() || !light.accent.isValid())
            return failStage4(QStringLiteral("Invalid accent preset color: %1").arg(preset.id));
        if (design::contrastRatio(dark.accent, dark.card) < 2.8)
            return failStage4(QStringLiteral("Dark preset %1 contrast too low on card.").arg(preset.id));
        if (design::contrastRatio(light.accent, light.card) < 2.8)
            return failStage4(QStringLiteral("Light preset %1 contrast too low on card.").arg(preset.id));
        ++presetsChecked;
    }
    if (presetsChecked != 7)
        return failStage4(QStringLiteral("Expected 7 accent presets, found %1.").arg(presetsChecked));

    const Theme darkGuard = Theme::make(false, QStringLiteral("custom"), QColor("#121212"));
    const Theme lightGuard = Theme::make(true, QStringLiteral("custom"), QColor("#F7F7F7"));
    if (design::contrastRatio(darkGuard.accent, darkGuard.card) < 3.15)
        return failStage4(QStringLiteral("Dark custom accent contrast safeguard failed."));
    if (design::contrastRatio(lightGuard.accent, lightGuard.card) < 3.15)
        return failStage4(QStringLiteral("Light custom accent contrast safeguard failed."));

    // Exercise icon cache cap (512)
    for (int i = 0; i < 540; ++i) {
        const QColor c = QColor::fromHsv(i % 360, 180, 220);
        const int sz = 16 + (i % 5) * 4;
        const QIcon ic = interfaceIcon(QStringLiteral("dashboard"), c, sz);
        if (ic.isNull())
            return failStage4(QStringLiteral("interfaceIcon returned null icon during cache bound test."));
    }

    // 5. MotionController quality presets, speed scaling & controls
    auto &mc = MotionController::instance();
    MotionPreferences mp = MotionPreferences::defaults();
    mp.respectOsPreference = false;
    mp.adaptiveQuality = false;

    mp.enabled = false;
    mp.quality = MotionQuality::Off;
    mc.setPreferences(mp, false);
    if (mc.effectiveDuration(200, MotionController::Scope::PageTransition) != 0)
        return failStage4(QStringLiteral("MotionQuality::Off returned non-zero duration."));

    mp.enabled = true;
    mp.quality = MotionQuality::Reduced;
    mc.setPreferences(mp, false);
    const int durReduced = mc.effectiveDuration(200, MotionController::Scope::PageTransition);

    mp.quality = MotionQuality::Balanced;
    mp.speedMultiplier = 1.0;
    mc.setPreferences(mp, false);
    const int durBalanced1x = mc.effectiveDuration(200, MotionController::Scope::PageTransition);

    mp.speedMultiplier = 2.0;
    mc.setPreferences(mp, false);
    const int durBalanced2x = mc.effectiveDuration(200, MotionController::Scope::PageTransition);

    mp.speedMultiplier = 0.5;
    mc.setPreferences(mp, false);
    const int durBalanced05x = mc.effectiveDuration(200, MotionController::Scope::PageTransition);

    mp.quality = MotionQuality::Ultra;
    mp.speedMultiplier = 1.0;
    mc.setPreferences(mp, false);
    const int durUltra = mc.effectiveDuration(200, MotionController::Scope::PageTransition);

    if (!(durReduced > 0 && durReduced < durBalanced1x && durBalanced2x < durBalanced1x
          && durBalanced05x > durBalanced1x && durUltra > durBalanced1x)) {
        return failStage4(QStringLiteral("Motion duration ordering invalid: red=%1 bal1=%2 bal2=%3 bal05=%4 ultra=%5")
            .arg(durReduced).arg(durBalanced1x).arg(durBalanced2x).arg(durBalanced05x).arg(durUltra));
    }

    // Restore clean defaults for UI & screenshot checks
    mp.quality = MotionQuality::Balanced;
    mp.speedMultiplier = 1.0;
    mc.setPreferences(mp, true);
    mc.resetFrameTimings();
    tm.resetToDefaults(true);
    Theme::saveAccentPreference(QStringLiteral("purple"));
    settings.setValue(QStringLiteral("appearance/light"), false);
    settings.setValue(QStringLiteral("appearance/animations"), true);

    // 6. Control unit checks (ToggleSwitch, ActionButton::setLoading, ExpandableSection, SkeletonCard, StatusDot)
    {
        QWidget host;
        host.resize(400, 320);
        auto *sw = new ToggleSwitch(false, &host);
        sw->setAppearance(Theme::make(false));
        sw->setGeometry(10, 10, 44, 24);
        auto *btn = new ActionButton(QStringLiteral("Apply"), QStringLiteral("play"), true);
        btn->setParent(&host);
        btn->setGeometry(70, 10, 120, 36);
        auto *exp = new ExpandableSection(QStringLiteral("Details"), false, &host);
        exp->setGeometry(10, 60, 360, 120);
        exp->bodyLayout()->addWidget(new QLabel(QStringLiteral("Body content"), exp));
        auto *skel = new SkeletonCard(72, &host);
        skel->setGeometry(10, 200, 360, 72);
        auto *dot = new StatusDot(&host);
        dot->setGeometry(210, 18, 16, 16);
        host.show();
        pumpMs(40);

        sw->toggle();
        btn->setLoading(true);
        exp->setExpanded(true);
        dot->setStatus(Theme::make(false).accent, true);
        pumpMs(240);
        if (!sw->isChecked()) return failStage4(QStringLiteral("ToggleSwitch did not toggle."));
        if (!btn->isLoading()) return failStage4(QStringLiteral("ActionButton loading state failed."));
        if (!exp->isExpanded()) return failStage4(QStringLiteral("ExpandableSection did not expand."));
        exp->setExpanded(false);
        pumpMs(260);
        btn->setLoading(false);
        host.hide();
        pumpMs(40);
        if (mc.activeAnimationCount() != 0)
            return failStage4(QStringLiteral("Hidden widgets left %1 active animations running.").arg(mc.activeAnimationCount()));
    }

    // 7. Full MainWindow navigation, guard, CPU comparison, screenshots & stress
    TopLevelWindowGuard guard;
    MainWindow window(nullptr, tempRoot.filePath(QStringLiteral("manager-data")));
    window.resize(1280, 820);
    guard.allow(&window);
    guard.setAllowDialogs(true);
    guard.attach(qApp);
    window.show();
    pumpMs(150);
    int maxWin32Windows = TopLevelWindowGuard::countOwnProcessVisibleTopLevelWindows();

    auto *sidebar = static_cast<Sidebar *>(window.findChild<QWidget *>(QStringLiteral("sidebar")));
    if (!sidebar)
        return failStage4(QStringLiteral("Sidebar not found."));

    const QList<Page> allPages{
        Page::Dashboard, Page::Servers, Page::Console, Page::Players,
        Page::Performance, Page::Content, Page::Configuration, Page::Worlds
    };

    auto primarySelectionMatches = [&] (Page expected) {
        int count = 0;
        for (Page page : allPages) {
            auto *button = sidebar->findChild<QToolButton *>(pageIcon(page) + "Nav");
            if (!button || button->isChecked() != (page == expected))
                return false;
            count += button->isChecked();
        }
        return count == 1;
    };
    for (int pass = 0; pass < 2; ++pass)
        for (Page p : allPages) {
            window.navigate(p);
            if (!primarySelectionMatches(p))
                return failStage4(QStringLiteral("Primary navigation selected the wrong page."));
        }

    for (const auto &[page, name] : {std::pair{Page::Content, "contentWorkspaceStack"},
            std::pair{Page::Performance, "performanceWorkspaceStack"},
            std::pair{Page::Configuration, "configurationWorkspaceStack"},
            std::pair{Page::Worlds, "worldsWorkspaceStack"}}) {
        window.navigate(page);
        pumpMs(160);
        const auto *workspace = window.findChild<QStackedWidget *>(QString::fromLatin1(name));
        if (!workspace)
            return failStage4(QStringLiteral("Workspace stack was missing."));
        const auto buttons = window.findChildren<QPushButton *>(QStringLiteral("sectionTab"));
        for (auto *tab : buttons) {
            if (!tab->isVisible() || !tab->isEnabled()) continue;
            tab->click();
            const auto siblings = tab->parentWidget()->findChildren<QPushButton *>(QStringLiteral("sectionTab"), Qt::FindDirectChildrenOnly);
            for (auto *sibling : siblings)
                if (sibling->property("activeTab").toBool() != (sibling == tab))
                    return failStage4(QStringLiteral("Workspace selection did not match the clicked tab."));
            const auto *visibleSection = workspace->currentWidget();
            window.navigate(page, QStringLiteral("missing-section"));
            if (!tab->property("activeTab").toBool() || workspace->currentWidget() != visibleSection)
                return failStage4(QStringLiteral("A missing section changed the current tab."));
        }
    }

    // A focus ring must not share a persistent interior fill with hover.
    for (bool light : {false, true}) {
        QDialog focusHost;
        guard.allow(&focusHost);
        auto *column = new QVBoxLayout(&focusHost);
        auto *first = new QPushButton(QStringLiteral("First action"), &focusHost);
        auto *second = new QPushButton(QStringLiteral("Second action"), &focusHost);
        column->addWidget(first);
        column->addWidget(second);
        Theme::make(light).apply(&focusHost);
        focusHost.move(20, 30);
        focusHost.show();
        focusHost.activateWindow();
        first->setFocus(Qt::TabFocusReason);
        pumpMs(70);
        if (!first->hasFocus())
            return failStage4(QStringLiteral("The keyboard focus fixture did not activate."));
        const auto focused = first->grab().toImage();
        second->setFocus(Qt::TabFocusReason);
        pumpMs(30);
        const auto unfocused = first->grab().toImage();
        const QPoint inside(10, focused.height() / 2);
        if (focused == unfocused)
            return failStage4(QStringLiteral("The focused action has no visible focus indicator."));
        if (focused.pixelColor(inside) != unfocused.pixelColor(inside))
            return failStage4(QStringLiteral("Ordinary keyboard focus changes the action button interior fill."));
        focusHost.close();
    }
    window.activateWindow();
    window.navigate(Page::Dashboard);

    // Screenshot 1: Dashboard Dark Purple
    if (!screenshotDir.isEmpty())
        saveShot(&window, screenshotDir, QStringLiteral("01-dashboard-dark-purple.png"));

    // Screenshot 7 & 8: Content & Performance workspaces
    if (!screenshotDir.isEmpty()) {
        window.navigate(Page::Content);
        saveShot(&window, screenshotDir, QStringLiteral("07-content-workspace-dark.png"));
        window.navigate(Page::Performance);
        saveShot(&window, screenshotDir, QStringLiteral("08-performance-workspace-dark.png"));
        window.navigate(Page::Dashboard);
    }

    // Measure navigation CPU cost: Motion Balanced vs Off
    auto measureNavCycleMs = [&](bool enableMotion) {
        MotionPreferences m = MotionPreferences::defaults();
        m.respectOsPreference = false;
        m.enabled = enableMotion;
        m.quality = enableMotion ? MotionQuality::Balanced : MotionQuality::Off;
        mc.setPreferences(m, false);
        const auto startCpu = readManagerResources();
        QElapsedTimer wall;
        wall.start();
        for (int round = 0; round < 2; ++round) {
            for (Page p : allPages) {
                window.navigate(p);
                pumpMs(enableMotion ? 45 : 15);
                maxWin32Windows = qMax(maxWin32Windows, TopLevelWindowGuard::countOwnProcessVisibleTopLevelWindows());
            }
        }
        const qint64 elapsed = wall.elapsed();
        const auto endCpu = readManagerResources();
        double cpuMs = 0.0;
        if (startCpu.cpuTicks && endCpu.cpuTicks && *endCpu.cpuTicks >= *startCpu.cpuTicks)
            cpuMs = static_cast<double>(*endCpu.cpuTicks - *startCpu.cpuTicks) / 10000.0;
        return std::pair<qint64, double>{elapsed, qMax(0.0, cpuMs)};
    };

    const auto offMetrics = measureNavCycleMs(false);
    mc.resetFrameTimings();
    const auto balMetrics = measureNavCycleMs(true);
    const FrameTimingStats frameStats = mc.frameTimingStats();

    // Open Application Settings & inspect all 4 tabs + proportional console warning
    auto *settingsBtn = window.findChild<QPushButton *>(QStringLiteral("sidebarSettingsButton"));
    if (!settingsBtn)
        return failStage4(QStringLiteral("sidebarSettingsButton not found."));
    window.openApplicationSettings(QStringLiteral("general"));
    pumpMs(150);
    auto *settingsDlg = window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog"));
    if (!settingsDlg)
        return failStage4(QStringLiteral("applicationSettingsDialog did not open."));
    maxWin32Windows = qMax(maxWin32Windows, TopLevelWindowGuard::countOwnProcessVisibleTopLevelWindows());
    if (!screenshotDir.isEmpty())
        saveShot(settingsDlg, screenshotDir, QStringLiteral("03-settings-general-accents-dark.png"));

    // Switch to Typography tab, verify proportional console warning
    window.openApplicationSettings(QStringLiteral("typography"));
    pumpMs(150);
    auto *conCombo = settingsDlg->findChild<QComboBox *>(QStringLiteral("typographyConsoleFontCombo"));
    auto *monoWarn = settingsDlg->findChild<QWidget *>(QStringLiteral("typographyMonoWarning"));
    if (!conCombo || !monoWarn)
        return failStage4(QStringLiteral("Typography settings controls missing."));
    if (monoWarn->isVisible())
        return failStage4(QStringLiteral("Proportional warning should be hidden for JetBrains Mono."));
    conCombo->addItem(QStringLiteral("Inter"));
    conCombo->setCurrentIndex(conCombo->findText(QStringLiteral("Inter")));
    pumpMs(50);
    if (!monoWarn->isVisible())
        return failStage4(QStringLiteral("Proportional warning did not appear for Inter console font."));
    const int jmIdx = conCombo->findText(QStringLiteral("JetBrains Mono"));
    if (jmIdx >= 0) conCombo->setCurrentIndex(jmIdx);
    pumpMs(50);
    if (!screenshotDir.isEmpty())
        saveShot(settingsDlg, screenshotDir, QStringLiteral("04-settings-typography-dark.png"));

    // Motion tab screenshot
    window.openApplicationSettings(QStringLiteral("motion"));
    pumpMs(150);
    if (!screenshotDir.isEmpty())
        saveShot(settingsDlg, screenshotDir, QStringLiteral("06-settings-motion-dark.png"));

    // Updates tab smoke check
    window.openApplicationSettings(QStringLiteral("updates"));
    pumpMs(120);

    // Light theme screenshots (Typography & Dashboard)
    settings.setValue(QStringLiteral("appearance/light"), true);
    if (auto *themeCombo = settingsDlg->findChild<QComboBox *>(QStringLiteral("themeOptions")))
        themeCombo->setCurrentIndex(1);
    pumpMs(150);
    window.openApplicationSettings(QStringLiteral("typography"));
    if (!screenshotDir.isEmpty())
        saveShot(settingsDlg, screenshotDir, QStringLiteral("05-settings-typography-light.png"));
    settingsDlg->close();
    waitUntil([&] { return window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog")) == nullptr; }, 2000);
    window.navigate(Page::Dashboard);
    if (!screenshotDir.isEmpty())
        saveShot(&window, screenshotDir, QStringLiteral("02-dashboard-light-purple.png"));

    // Dark + Emerald accent screenshot
    settings.setValue(QStringLiteral("appearance/light"), false);
    Theme::saveAccentPreference(QStringLiteral("emerald"));
    window.openApplicationSettings(QStringLiteral("general"));
    pumpMs(100);
    if (auto *dlg = window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog"))) {
        if (auto *themeCombo = dlg->findChild<QComboBox *>(QStringLiteral("themeOptions")))
            themeCombo->setCurrentIndex(0);
        dlg->close();
        waitUntil([&] { return window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog")) == nullptr; }, 2000);
    }
    window.navigate(Page::Dashboard);
    if (!screenshotDir.isEmpty())
        saveShot(&window, screenshotDir, QStringLiteral("09-dashboard-emerald-accent-dark.png"));

    // Arabic RTL Typography check & screenshot
    Theme::saveAccentPreference(QStringLiteral("purple"));
    qApp->setLayoutDirection(Qt::RightToLeft);
    window.setLayoutDirection(Qt::RightToLeft);
    window.openApplicationSettings(QStringLiteral("typography"));
    pumpMs(150);
    if (!screenshotDir.isEmpty()) {
        if (auto *dlg = window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog")))
            saveShot(dlg, screenshotDir, QStringLiteral("10-rtl-arabic-typography-dark.png"));
    }
    if (auto *dlg = window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog"))) {
        dlg->close();
        waitUntil([&] { return window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog")) == nullptr; }, 2000);
    }
    qApp->setLayoutDirection(Qt::LeftToRight);
    window.setLayoutDirection(Qt::LeftToRight);

    // Optional bounded stress test (rapid page cycling, sidebar toggles, resize)
    if (stressSeconds > 0) {
        QElapsedTimer stressTimer;
        stressTimer.start();
        int step = 0;
        while (stressTimer.elapsed() < stressSeconds * 1000LL) {
            window.navigate(allPages[step % allPages.size()]);
            if (step % 5 == 0) sidebar->setExpanded(step % 10 != 0, false);
            if (step % 7 == 0) window.resize((step % 14 == 0) ? QSize(1120, 720) : QSize(1320, 840));
            pumpMs(35);
            ++step;
        }
        sidebar->setExpanded(true, false);
        window.resize(1280, 820);
        pumpMs(80);
    }

    // Window resize & hide safety
    window.resize(1024, 680);
    pumpMs(40);
    window.hide();
    pumpMs(60);
    mc.stopAllActive();
    if (mc.activeAnimationCount() != 0)
        return failStage4(QStringLiteral("Active animations remained after stopAllActive()."));

    const auto incidents = guard.incidents();
    guard.detach();
    const auto finalRes = readManagerResources();
    const double rssMiB = finalRes.workingSet.value_or(0) / (1024.0 * 1024.0);

    restoreSettings();

    if (!incidents.isEmpty()) {
        return failStage4(QStringLiteral("Unexpected top-level Qt window incident: %1 (%2)")
            .arg(incidents.first().className, incidents.first().eventName));
    }

    std::fprintf(stderr,
        "STAGE4_OK presets=%d bundledFonts=6 iconCacheProbe=540 offWallMs=%lld offCpuMs=%.1f "
        "balWallMs=%lld balCpuMs=%.1f frames=%d medianMs=%.2f p95Ms=%.2f p99Ms=%.2f maxMs=%.2f "
        "rssMiB=%.1f unexpectedQtWindows=%lld maxWin32Windows=%d stressSec=%d\n",
        presetsChecked,
        static_cast<long long>(offMetrics.first), offMetrics.second,
        static_cast<long long>(balMetrics.first), balMetrics.second,
        frameStats.sampleCount, frameStats.medianMs, frameStats.p95Ms, frameStats.p99Ms, frameStats.maxMs,
        rssMiB, static_cast<long long>(incidents.size()), maxWin32Windows, stressSeconds);
    return 0;
}
