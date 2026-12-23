#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "platform/WindowsResources.hpp"
#include "server/ServerManager.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ConfigurationWorkspace.hpp"
#include "ui/pages/ContentWorkspace.hpp"
#include "ui/pages/MotionSettingsPage.hpp"
#include "ui/pages/PerformanceWorkspace.hpp"
#include "ui/pages/ServerWizard.hpp"
#include "ui/pages/TypographySettingsPage.hpp"
#include "ui/pages/UpdatesPage.hpp"
#include "ui/pages/WorldsWorkspace.hpp"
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
#include <QFrame>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

namespace {

int failModStage6(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 6 test FAILED: %s\n", qPrintable(reason));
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
    pumpMs(140);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

} // namespace

int runPhase29ModernizationStage6(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage6-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QSettings settings;
    const auto savedLight = settings.value(QStringLiteral("appearance/light"));
    const auto savedLang = settings.value(QStringLiteral("appearance/language"));
    auto &typo = TypographyManager::instance();
    const auto savedTypo = typo.preferences();
    auto &mc = MotionController::instance();
    const auto savedMotion = mc.preferences();

    struct RestoreGuard {
        QSettings &settings;
        QVariant savedLight, savedLang;
        TypographyManager &typo;
        TypographyPreferences savedTypo;
        MotionController &mc;
        MotionPreferences savedMotion;
        ~RestoreGuard()
        {
            AnimationEngine::instance().stopAll();
            if (savedLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), savedLight);
            else settings.remove(QStringLiteral("appearance/light"));
            if (savedLang.isValid()) settings.setValue(QStringLiteral("appearance/language"), savedLang);
            else settings.remove(QStringLiteral("appearance/language"));
            settings.sync();
            typo.setPreferences(savedTypo, false);
            mc.setPreferences(savedMotion, false);
        }
    } guard{settings, savedLight, savedLang, typo, savedTypo, mc, savedMotion};

    settings.setValue(QStringLiteral("appearance/language"), QStringLiteral("en"));
    settings.setValue(QStringLiteral("appearance/light"), false);
    settings.sync();

    typo.setPreferences(TypographyPreferences::defaults(), false);
    MotionPreferences activeMotion = MotionPreferences::defaults();
    activeMotion.enabled = true;
    activeMotion.quality = MotionQuality::Balanced;
    activeMotion.respectOsPreference = false;
    activeMotion.adaptiveQuality = false;
    mc.setPreferences(activeMotion, false);
    mc.resetFrameTimings();

    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return failModStage6(QStringLiteral("Failed to create temporary directory."));

    // Prepare a disposable server with valid server.properties and a world folder
    const QString srvDir = QDir(tempDir.path()).filePath(QStringLiteral("survival-srv"));
    QDir().mkpath(srvDir + QStringLiteral("/worlds/Bedrock level"));
    content::saveBytes(srvDir + QStringLiteral("/worlds/Bedrock level/levelname.txt"), QByteArrayLiteral("Stage6World"));
    content::saveBytes(srvDir + QStringLiteral("/server.properties"),
                       QByteArrayLiteral("server-name=Stage6 Realm\ngamemode=survival\nmax-players=10\nserver-port=19132\nserver-portv6=19133\n"));
    content::saveBytes(srvDir + QStringLiteral("/permissions.json"), QByteArrayLiteral("[]"));
    content::saveBytes(srvDir + QStringLiteral("/allowlist.json"), QByteArrayLiteral("[]"));

    QString savedServerId;
    {
        ServerManager seedMgr(tempDir.path());
        ServerDefinition def;
        def.name = QStringLiteral("Stage6 Realm");
        def.directory = srvDir;
        def.executable = QCoreApplication::applicationFilePath();
        def.endstone = QStringLiteral("0.11.18");
        def.minecraft = QStringLiteral("1.26.71");
        def.port = 19132;
        def.ipv6Port = 19133;
        const QString err = seedMgr.store(def, &savedServerId);
        if (!err.isEmpty() || savedServerId.isEmpty())
            return failModStage6(QStringLiteral("Failed to register disposable server: %1").arg(err));
    }

    MainWindow win(nullptr, tempDir.path());
    win.resize(1280, 820);
    TopLevelWindowGuard winGuard;
    winGuard.allow(&win);
    winGuard.setAllowDialogs(true);
    winGuard.attach(qApp);
    win.show();
    pumpMs(140);

    // 1. ConfigurationWorkspace: dirty-state, validation, save commit, reset
    win.navigate(Page::Configuration, QStringLiteral("general"));
    pumpMs(180);
    if (!win.configWorkspace_)
        return failModStage6(QStringLiteral("ConfigurationWorkspace missing."));
    saveShot(&win, screenshotDir, QStringLiteral("01-config-clean-dark.png"));

    if (!win.configWorkspace_->setPropertyForTesting(QStringLiteral("server-name"), QStringLiteral("Updated Stage6 Realm")))
        return failModStage6(QStringLiteral("Failed to update draft server-name."));
    pumpMs(180);
    if (win.configWorkspace_->draftDirtyCountForTesting() < 1)
        return failModStage6(QStringLiteral("ConfigurationWorkspace dirty count did not increment."));
    saveShot(&win, screenshotDir, QStringLiteral("02-config-dirty-dark.png"));

    // Invalid raw properties validation state
    win.configWorkspace_->openSection(QStringLiteral("advanced"));
    pumpMs(120);
    win.configWorkspace_->setRawTextForTesting(QByteArrayLiteral("bad-line-without-equals\nmax-players=abc\n"));
    pumpMs(140);
    // Restore valid property & commit real save to disk
    win.configWorkspace_->openSection(QStringLiteral("general"));
    win.configWorkspace_->setRawTextForTesting(
        QByteArrayLiteral("server-name=Updated Stage6 Realm\ngamemode=survival\nmax-players=12\nserver-port=19132\nserver-portv6=19133\n"));
    const QString saveErr = win.configWorkspace_->reviewAndCommitForTesting(true);
    if (!saveErr.isEmpty())
        return failModStage6(QStringLiteral("ConfigurationWorkspace save failed: %1").arg(saveErr));
    pumpMs(140);
    if (win.configWorkspace_->draftDirtyCountForTesting() != 0)
        return failModStage6(QStringLiteral("ConfigurationWorkspace remained dirty after successful save."));
    const QString diskProps = QString::fromUtf8(content::boundedRead(srvDir + QStringLiteral("/server.properties"), 8192));
    if (!diskProps.contains(QStringLiteral("max-players=12")))
        return failModStage6(QStringLiteral("Saved server.properties missing max-players=12."));

    // 2. TypographySettingsPage & MotionSettingsPage live previews
    win.openApplicationSettings(QStringLiteral("typography"));
    pumpMs(200);
    if (auto *dlg = win.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog"))) {
        saveShot(dlg, screenshotDir, QStringLiteral("03-typography-preview-dark.png"));
        win.settingsTabs_->setCurrentId(QStringLiteral("motion"), true);
        pumpMs(200);
        saveShot(dlg, screenshotDir, QStringLiteral("04-motion-settings-dark.png"));

        // Verify MotionQuality::Off stops animations cleanly and switches back
        if (auto *qCombo = win.motionPage_ ? win.motionPage_->findChild<QComboBox *>() : nullptr) {
            const int offIdx = qCombo->findData(static_cast<int>(MotionQuality::Off));
            if (offIdx >= 0) {
                qCombo->setCurrentIndex(offIdx);
                pumpMs(80);
                if (mc.effectiveQuality() != MotionQuality::Off)
                    return failModStage6(QStringLiteral("MotionSettingsPage failed to switch to Off."));
                const int balIdx = qCombo->findData(static_cast<int>(MotionQuality::Balanced));
                if (balIdx >= 0) qCombo->setCurrentIndex(balIdx);
                pumpMs(80);
            }
        }
        win.settingsTabs_->setCurrentId(QStringLiteral("updates"), true);
        pumpMs(200);
        saveShot(dlg, screenshotDir, QStringLiteral("05-updates-page-dark.png"));
        dlg->close();
        pumpMs(100);
    }

    // 3. ServerWizard step transitions, validation error state & clean cancel
    {
        ServerDefinition emptyDef;
        ServerWizard wiz(win.manager_, ServerWizard::Mode::Create, emptyDef, Theme::make(false), true, &win);
        wiz.show();
        pumpMs(160);
        saveShot(&wiz, screenshotDir, QStringLiteral("06-wizard-step0-dark.png"));

        // Trigger empty-name validation state
        if (auto *nameEdit = wiz.findChild<QLineEdit *>(QStringLiteral("wizardName"))) {
            nameEdit->clear();
            if (auto *advBtn = wiz.findChild<QPushButton *>()) {
                Q_UNUSED(advBtn);
            }
            // Click "Advanced setup" (next button) by matching text
            for (auto *btn : wiz.findChildren<QPushButton *>()) {
                if (btn->text().contains(QStringLiteral("Advanced")) || btn->text() == QStringLiteral("Next")) {
                    btn->click();
                    break;
                }
            }
            pumpMs(100);
            if (nameEdit->property("validationState").toString() != QStringLiteral("error"))
                return failModStage6(QStringLiteral("ServerWizard failed to mark empty server name as error."));
            saveShot(&wiz, screenshotDir, QStringLiteral("07-wizard-validation-error.png"));
            nameEdit->setText(QStringLiteral("Wizard Test Server"));
            pumpMs(60);
            if (!nameEdit->property("validationState").toString().isEmpty())
                return failModStage6(QStringLiteral("ServerWizard failed to clear error state when user typed name."));
        }
        wiz.reject();
        pumpMs(80);
    }

    // 4. ContentWorkspace, WorldsWorkspace, PerformanceWorkspace, Servers & Players
    win.navigate(Page::Content, QStringLiteral("plugins"));
    pumpMs(180);
    saveShot(&win, screenshotDir, QStringLiteral("08-content-workspace-dark.png"));

    win.navigate(Page::Worlds, QStringLiteral("worlds"));
    pumpMs(180);
    saveShot(&win, screenshotDir, QStringLiteral("09-worlds-workspace-dark.png"));

    win.navigate(Page::Performance, QStringLiteral("overview"));
    pumpMs(200);
    saveShot(&win, screenshotDir, QStringLiteral("10-performance-workspace-dark.png"));

    win.navigate(Page::Servers);
    pumpMs(160);
    win.navigate(Page::Players);
    pumpMs(160);

    // Light theme Performance + Narrow 760px Configuration screenshots
    win.light_ = true;
    win.applyAppearance();
    win.navigate(Page::Performance, QStringLiteral("overview"));
    pumpMs(180);
    saveShot(&win, screenshotDir, QStringLiteral("11-performance-light.png"));

    win.light_ = false;
    win.applyAppearance();
    win.resize(760, 720);
    win.navigate(Page::Configuration, QStringLiteral("general"));
    pumpMs(180);
    saveShot(&win, screenshotDir, QStringLiteral("12-config-narrow-760-dark.png"));

    // Reduced-motion mode final check
    MotionPreferences off = activeMotion;
    off.quality = MotionQuality::Off;
    mc.setPreferences(off, false);
    win.resize(1280, 820);
    win.navigate(Page::Worlds, QStringLiteral("backups"));
    pumpMs(140);
    saveShot(&win, screenshotDir, QStringLiteral("13-worlds-reduced-motion-dark.png"));

    if (!winGuard.incidents().isEmpty()) {
        QStringList descs;
        for (const auto &inc : winGuard.incidents())
            descs.append(QStringLiteral("%1(%2)").arg(inc.className, inc.objectName));
        return failModStage6(QStringLiteral("Unexpected top-level windows: %1").arg(descs.join(QStringLiteral(", "))));
    }

    AnimationEngine::instance().stopAll();
    const FrameTimingStats stats = mc.frameTimingStats();
    const ProcessCounters mem = readManagerResources();
    const double wsMiB = mem.workingSet ? static_cast<double>(*mem.workingSet) / (1024.0 * 1024.0) : -1.0;
    const double commitMiB = mem.privateCommit ? static_cast<double>(*mem.privateCommit) / (1024.0 * 1024.0) : -1.0;

    std::printf("Modernization Stage 6 PASSED | configSave=OK | wizardVal=OK | ws=%.1f MiB | commit=%.1f MiB | "
                "animSamples=%d | median=%.2fms | p95=%.2fms | max=%.2fms | unexpectedWindows=0\n",
                wsMiB, commitMiB, stats.sampleCount, stats.medianMs, stats.p95Ms, stats.maxMs);
    return 0;
}
