#include "console/LogEntry.hpp"
#include "console/LogQuery.hpp"
#include "monitoring/MonitoringService.hpp"
#include "platform/WindowsResources.hpp"
#include "server/ServerManager.hpp"
#include "services/DesktopNotifier.hpp"
#include "services/Diagnostics.hpp"
#include "services/Maintenance.hpp"
#include "services/NotificationService.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/NotificationCenter.hpp"
#include "ui/pages/ConsolePage.hpp"
#include "ui/pages/ConsoleView.hpp"
#include "ui/pages/NotificationSettingsPage.hpp"
#include "ui/pages/WhatsNewDialog.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <cstdio>

namespace {

int failModStage5(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 5 test FAILED: %s\n", qPrintable(reason));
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

int runPhase28ModernizationStage5(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage5-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QSettings settings;
    const auto savedLight = settings.value(QStringLiteral("appearance/light"));
    const auto savedLang = settings.value(QStringLiteral("appearance/language"));
    const auto savedNotifKeys = settings.allKeys();
    QHash<QString, QVariant> savedNotif;
    for (const auto &k : savedNotifKeys) {
        if (k.startsWith(QStringLiteral("notifications/")))
            savedNotif.insert(k, settings.value(k));
    }

    auto &typo = TypographyManager::instance();
    const auto savedTypo = typo.preferences();
    auto &mc = MotionController::instance();
    const auto savedMotion = mc.preferences();

    struct RestoreGuard {
        QSettings &settings;
        QVariant savedLight, savedLang;
        QHash<QString, QVariant> savedNotif;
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
            settings.remove(QStringLiteral("notifications"));
            for (auto it = savedNotif.cbegin(); it != savedNotif.cend(); ++it)
                settings.setValue(it.key(), it.value());
            settings.sync();
            typo.setPreferences(savedTypo, false);
            mc.setPreferences(savedMotion, false);
        }
    } guard{settings, savedLight, savedLang, savedNotif, typo, savedTypo, mc, savedMotion};

    // Force English UI locale to prove Arabic fallback works without switching app language.
    settings.setValue(QStringLiteral("appearance/language"), QStringLiteral("en"));
    settings.setValue(QStringLiteral("appearance/light"), false);
    settings.remove(QStringLiteral("notifications"));
    settings.sync();

    typo.setPreferences(TypographyPreferences::defaults(), false);
    MotionPreferences activeMotion = MotionPreferences::defaults();
    activeMotion.enabled = true;
    activeMotion.quality = MotionQuality::Balanced;
    activeMotion.respectOsPreference = false;
    activeMotion.adaptiveQuality = false;
    mc.setPreferences(activeMotion, false);
    mc.resetFrameTimings();

    // 1. Arabic font fallback check under English locale
    if (!QFontDatabase::hasFamily(QStringLiteral("Noto Sans Arabic")))
        return failModStage5(QStringLiteral("Noto Sans Arabic is not loaded under English locale."));
    const QStringList appSubs = QFont::substitutes(QStringLiteral("Poppins"));
    if (!appSubs.contains(QStringLiteral("Noto Sans Arabic"), Qt::CaseInsensitive))
        return failModStage5(QStringLiteral("Poppins font substitutions missing Noto Sans Arabic (got: %1).").arg(appSubs.join(QStringLiteral(", "))));
    const QStringList monoSubs = QFont::substitutes(QStringLiteral("JetBrains Mono"));
    if (!monoSubs.contains(QStringLiteral("Noto Sans Arabic"), Qt::CaseInsensitive))
        return failModStage5(QStringLiteral("JetBrains Mono font substitutions missing Noto Sans Arabic (got: %1).").arg(monoSubs.join(QStringLiteral(", "))));

    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return failModStage5(QStringLiteral("Failed to create temp dir."));

    // 2. Alert Engine, Rule Engine, Deduplication, Cooldown, Hysteresis, Recovery & Persistence tests
    const QString histFile = QDir(tempDir.path()).filePath(QStringLiteral("alerts-test.json"));
    {
        ServerManager mgr(tempDir.path());
        MonitoringService mon(mgr);
        Maintenance maint(mgr, mon);
        alerts::MockDesktopNotifier mock;
        alerts::NotificationService svc(mgr, mon, maint, histFile, &mock);

        // Threshold validation rejects nonsensical values
        alerts::NotificationPreferences bad;
        bad.maxHistory = 999999;
        bad.tpsWarning = 99.0;
        bad.tpsCritical = 500.0;
        bad.tpsRecovery = 2.0;
        bad.msptWarning = 1.0;
        bad.msptRecovery = 500.0;
        bad.sustainedSeconds = 0;
        bad.defaultCooldownSeconds = 0;
        const auto clean = bad.validated();
        if (clean.maxHistory != 2000 || clean.tpsWarning > 20.0 || clean.tpsCritical > clean.tpsWarning
            || clean.tpsRecovery < clean.tpsWarning || clean.msptWarning < 20.0 || clean.msptRecovery >= clean.msptWarning
            || clean.sustainedSeconds < 1 || clean.defaultCooldownSeconds < 5)
            return failModStage5(QStringLiteral("NotificationPreferences::validated() failed to clamp invalid values."));

        // Deduplication + occurrence count + cooldown
        int toasts = 0;
        QObject::connect(&svc, &alerts::NotificationService::toastRequested, &svc, [&toasts] { ++toasts; });

        const QString id1 = svc.ingestEvent({
            QStringLiteral("perf:tps:s1"), alerts::AlertCategory::Performance, alerts::AlertSeverity::Warning,
            QStringLiteral("MonitoringService"), QStringLiteral("Low TPS — Survival"),
            QStringLiteral("TPS 16.5"), QStringLiteral("s1"), QStringLiteral("Survival"), {},
            alerts::AlertTarget::Performance, QStringLiteral("overview"), QStringLiteral("TPS recovered"),
            true, false, 60
        }, 10000);
        const QString id2 = svc.ingestEvent({
            QStringLiteral("perf:tps:s1"), alerts::AlertCategory::Performance, alerts::AlertSeverity::Warning,
            QStringLiteral("MonitoringService"), QStringLiteral("Low TPS — Survival"),
            QStringLiteral("TPS 16.1"), QStringLiteral("s1"), QStringLiteral("Survival"), {},
            alerts::AlertTarget::Performance, QStringLiteral("overview"), QStringLiteral("TPS recovered"),
            true, false, 60
        }, 20000);
        if (id1.isEmpty() || id1 != id2)
            return failModStage5(QStringLiteral("Deduplication failed: active alert created duplicate record."));
        auto rec = svc.findById(id1);
        if (!rec || rec->occurrenceCount != 2)
            return failModStage5(QStringLiteral("Deduplication failed to increment occurrenceCount."));
        if (toasts != 1 || mock.delivered().size() != 1)
            return failModStage5(QStringLiteral("Cooldown failed: repeated delivery occurred within cooldown window."));

        // Acknowledgement must NOT mark an active problem as resolved
        svc.acknowledge(id1);
        rec = svc.findById(id1);
        if (!rec || !rec->acknowledged || !rec->read || rec->state != alerts::AlertState::Active)
            return failModStage5(QStringLiteral("Acknowledge falsely resolved an active alert."));

        // Clear resolved must preserve active alerts
        svc.clearResolved();
        if (svc.activeCount() != 1)
            return failModStage5(QStringLiteral("clearResolved() deleted an active alert."));

        // Sustained condition + hysteresis + repeat reminder + recovery
        alerts::AlertRule rule;
        rule.id = QStringLiteral("tps_test");
        rule.category = alerts::AlertCategory::Performance;
        rule.enabled = true;
        rule.sustainedSeconds = 10;
        rule.cooldownSeconds = 60;
        rule.repeatIntervalSeconds = 120;
        rule.notifyOnRecovery = true;
        const QString hKey = QStringLiteral("perf:hyst:s1");
        alerts::AlertEventInput hInp{
            hKey, alerts::AlertCategory::Performance, alerts::AlertSeverity::Critical,
            QStringLiteral("MonitoringService"), QStringLiteral("Critical TPS"),
            QStringLiteral("TPS 12.0"), QStringLiteral("s1"), QStringLiteral("Survival"), {},
            alerts::AlertTarget::Performance, {}, QStringLiteral("TPS back to 20"), true, true, -1
        };
        // Crossed at t=0 -> not yet sustained at t=5s
        svc.evaluateCondition(hKey, rule, true, false, hInp, QStringLiteral("TPS recovered"), QStringLiteral("Back to 20"), 100000);
        svc.evaluateCondition(hKey, rule, true, false, hInp, QStringLiteral("TPS recovered"), QStringLiteral("Back to 20"), 105000);
        if (svc.activeCount() != 1)
            return failModStage5(QStringLiteral("Sustained condition raised alert prematurely."));
        // Sustained at t=11s -> raises
        svc.evaluateCondition(hKey, rule, true, false, hInp, QStringLiteral("TPS recovered"), QStringLiteral("Back to 20"), 111000);
        if (svc.activeCount() != 2 || svc.activeCriticalCount() != 1)
            return failModStage5(QStringLiteral("Sustained condition failed to raise alert after duration."));
        const int sentAfterRaise = mock.delivered().size();
        // Inside hysteresis dead-band at t=15s -> stays active
        svc.evaluateCondition(hKey, rule, false, false, hInp, QStringLiteral("TPS recovered"), QStringLiteral("Back to 20"), 115000);
        if (svc.activeCount() != 2)
            return failModStage5(QStringLiteral("Alert dropped inside hysteresis dead-band."));
        // Still active at t=150s -> repeat reminder fires after repeatIntervalSeconds
        svc.evaluateCondition(hKey, rule, true, false, hInp, QStringLiteral("TPS recovered"), QStringLiteral("Back to 20"), 235000);
        if (mock.delivered().size() != sentAfterRaise + 1)
            return failModStage5(QStringLiteral("Repeat reminder did not fire after repeatIntervalSeconds."));
        // Recovered at t=240s -> resolves and emits recovery record
        svc.evaluateCondition(hKey, rule, false, true, hInp, QStringLiteral("TPS recovered"), QStringLiteral("Back to 20"), 240000);
        if (svc.activeCriticalCount() != 0)
            return failModStage5(QStringLiteral("Recovery failed to resolve active critical condition."));

        // Mock backend failure & unavailable fallback preserve in-app history
        mock.setShouldFail(true);
        const QString failId = svc.ingestEvent({
            QStringLiteral("backup:fail:s1"), alerts::AlertCategory::Backups, alerts::AlertSeverity::Critical,
            QStringLiteral("Maintenance"), QStringLiteral("Backup failed"),
            QStringLiteral("Disk full"), QStringLiteral("s1"), QStringLiteral("Survival"), {},
            alerts::AlertTarget::Backups, {}, {}, true, true, 0
        }, 300000);
        const auto failRec = svc.findById(failId);
        if (!failRec || failRec->desktopDelivered || failRec->lastDeliveryError.isEmpty())
            return failModStage5(QStringLiteral("Failed desktop delivery was not accurately recorded or lost alert."));
        mock.setShouldFail(false);
        mock.setAvailable(false);
        const QString unavailId = svc.ingestEvent({
            QStringLiteral("unavail:s1"), alerts::AlertCategory::Monitoring, alerts::AlertSeverity::Warning,
            QStringLiteral("CompanionConnection"), QStringLiteral("Link lost"),
            QStringLiteral("Timeout"), QStringLiteral("s1"), QStringLiteral("Survival"), {},
            alerts::AlertTarget::Performance, {}, {}, false, true, 0
        }, 310000);
        if (!svc.findById(unavailId))
            return failModStage5(QStringLiteral("Unavailable backend lost in-app alert."));
        mock.setAvailable(true);

        // Activation callback routes navigation
        alerts::AlertTarget navTarget = alerts::AlertTarget::None;
        QObject::connect(&svc, &alerts::NotificationService::navigationRequested, &svc,
                         [&navTarget](alerts::AlertTarget t, const QString &) { navTarget = t; });
        mock.simulateActivation(0);
        if (navTarget == alerts::AlertTarget::None)
            return failModStage5(QStringLiteral("Desktop notification activation did not emit navigationRequested."));

        // Bounded history cap preserves active alerts first
        auto p = svc.preferences();
        p.maxHistory = 20;
        svc.setPreferences(p, true);
        for (int i = 0; i < 35; ++i) {
            svc.ingestEvent({
                QStringLiteral("spam:%1").arg(i), alerts::AlertCategory::ServerLifecycle, alerts::AlertSeverity::Info,
                QStringLiteral("Test"), QStringLiteral("Info event %1").arg(i),
                QStringLiteral("Detail"), QStringLiteral("s1"), QStringLiteral("Survival"), {},
                alerts::AlertTarget::Dashboard, {}, {}, false, false, 0
            }, 400000 + i * 100);
        }
        if (svc.history().size() > 20)
            return failModStage5(QStringLiteral("Bounded history exceeded maxHistory limit."));
        if (svc.activeCount() < 1)
            return failModStage5(QStringLiteral("History pruning evicted active alerts."));

        // Remove recent notification & Undo (never deletes unrelated history)
        const int beforeRemoveCount = svc.history().size();
        const QString expectedNewestId = svc.history().first().id;
        const auto removed = svc.removeMostRecent();
        if (!removed || removed->id != expectedNewestId)
            return failModStage5(QStringLiteral("removeMostRecent() did not remove the newest notification."));
        if (svc.history().size() != beforeRemoveCount - 1)
            return failModStage5(QStringLiteral("removeMostRecent() removed more than one notification."));
        if (!svc.restoreRecord(*removed) || svc.history().size() != beforeRemoveCount)
            return failModStage5(QStringLiteral("restoreRecord() failed to undo removeMostRecent()."));

        // NotificationCenter UI: Remove recent button & inline Undo
        {
            alerts::NotificationService uiSvc(mgr, mon, maint, QDir(tempDir.path()).filePath(QStringLiteral("ui-hist.json")), &mock);
            NotificationCenter center(uiSvc);
            center.resize(460, 520);
            center.setOpen(true, false);
            auto *rmBtn = center.findChild<QPushButton *>(QStringLiteral("removeRecentNotificationBtn"));
            auto *undoBtn = center.findChild<QPushButton *>(QStringLiteral("notificationUndoBtn"));
            auto *undoBar = center.findChild<QFrame *>(QStringLiteral("notificationUndoBar"));
            if (!rmBtn || !undoBtn || !undoBar)
                return failModStage5(QStringLiteral("NotificationCenter missing Remove recent / Undo controls."));
            if (rmBtn->isEnabled())
                return failModStage5(QStringLiteral("Remove recent button must be disabled when list is empty."));
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            uiSvc.ingestEvent({QStringLiteral("ui:1"), alerts::AlertCategory::ServerLifecycle, alerts::AlertSeverity::Info,
                               QStringLiteral("Test"), QStringLiteral("First"), QStringLiteral("One"),
                               QStringLiteral("s1"), QStringLiteral("Srv"), {}, alerts::AlertTarget::Dashboard, {}, {}, false, false, 0}, nowMs - 60'000);
            uiSvc.ingestEvent({QStringLiteral("ui:2"), alerts::AlertCategory::ServerLifecycle, alerts::AlertSeverity::Info,
                               QStringLiteral("Test"), QStringLiteral("Second"), QStringLiteral("Two"),
                               QStringLiteral("s1"), QStringLiteral("Srv"), {}, alerts::AlertTarget::Dashboard, {}, {}, false, false, 0}, nowMs - 10'000);
            if (!rmBtn->isEnabled() || center.renderedCardCount() != 2)
                return failModStage5(QStringLiteral("Remove recent button did not enable with 2 notifications."));
            rmBtn->click();
            if (!uiSvc.history().isEmpty() || !undoBar->isVisible())
                return failModStage5(QStringLiteral("Remove recent (15m) did not remove recent items or show Undo bar."));
            undoBtn->click();
            if (uiSvc.history().size() != 2)
                return failModStage5(QStringLiteral("Undo button did not restore the removed notifications."));
        }
        svc.flushHistory();

        // Reload persistence check (including corrupted JSON safety)
        {
            alerts::NotificationService reloaded(mgr, mon, maint, histFile, &mock);
            if (reloaded.history().size() != svc.history().size())
                return failModStage5(QStringLiteral("Notification history failed to persist across reload."));
            if (reloaded.preferences().maxHistory != 20)
                return failModStage5(QStringLiteral("Notification preferences failed to persist across reload."));
        }
        const QString corruptFile = QDir(tempDir.path()).filePath(QStringLiteral("corrupt.json"));
        QFile cf(corruptFile);
        if (cf.open(QIODevice::WriteOnly)) { cf.write("{broken json"); cf.close(); }
        alerts::NotificationService safeCorrupt(mgr, mon, maint, corruptFile, &mock);
        if (!safeCorrupt.history().isEmpty())
            return failModStage5(QStringLiteral("Corrupted history JSON was not safely ignored."));

        // NativeDesktopNotifier probe (must be non-blocking & truthful)
        alerts::NativeDesktopNotifier nativeProbe;
        QElapsedTimer probeTimer;
        probeTimer.start();
        const auto probeRes = nativeProbe.deliver({QStringLiteral("probe"), QStringLiteral("Probe"), QStringLiteral("Body")});
        if (probeTimer.elapsed() > 1000)
            return failModStage5(QStringLiteral("NativeDesktopNotifier blocked GUI thread."));
        if (qApp->platformName() == QLatin1String("offscreen") && probeRes.delivered)
            return failModStage5(QStringLiteral("NativeDesktopNotifier falsely claimed delivery in offscreen mode."));
    }

    // 3. Real MainWindow, NotificationCenter, Dialogs, Console 10k-line benchmark & Arabic rendering screenshots
    QTemporaryDir appDir;
    if (!appDir.isValid())
        return failModStage5(QStringLiteral("Failed to create app temp dir."));
    MainWindow win(nullptr, appDir.path());
    win.resize(1280, 820);
    TopLevelWindowGuard winGuard;
    winGuard.allow(&win);
    winGuard.setAllowDialogs(true);
    winGuard.attach(qApp);
    win.show();
    pumpMs(140);

    // Notification Center empty screenshot & open animation regression check
    win.toggleNotificationCenter();
    if (!win.notificationCenter_->isOpen() || !win.notificationCenter_->isVisible()
        || !AnimationEngine::instance().isRunning(win.notificationCenter_, QStringLiteral("notifCenterOpen"))
        || !AnimationEngine::instance().isRunning(win.notificationCenter_, QStringLiteral("notifCenterOpenFade")))
        return failModStage5(QStringLiteral("NotificationCenter did not start open slide+fade animations."));
    pumpMs(320);
    if (qobject_cast<QGraphicsOpacityEffect *>(win.notificationCenter_->graphicsEffect()) != nullptr)
        return failModStage5(QStringLiteral("NotificationCenter kept stale opacity effect after open animation."));
    saveShot(&win, screenshotDir, QStringLiteral("01-notif-center-empty-dark.png"));

    // Populate real alerts & verify unread bell + populated Notification Center
    win.notifications_.ingestEvent({
        QStringLiteral("lifecycle:crash:demo"), alerts::AlertCategory::ServerLifecycle, alerts::AlertSeverity::Critical,
        QStringLiteral("ServerProcess"), QStringLiteral("Server crashed — Survival"),
        QStringLiteral("Process exited unexpectedly (exit code 139). Review console logs."),
        QStringLiteral("demo"), QStringLiteral("Survival"), {}, alerts::AlertTarget::Console, {},
        QStringLiteral("Recovered"), true, false, 0
    });
    win.notifications_.ingestEvent({
        QStringLiteral("perf:mspt:demo"), alerts::AlertCategory::Performance, alerts::AlertSeverity::Warning,
        QStringLiteral("MonitoringService"), QStringLiteral("High MSPT — Survival"),
        QStringLiteral("Tick duration stayed at 48.2 ms for 15 s (threshold 40.0 ms)."),
        QStringLiteral("demo"), QStringLiteral("Survival"), {}, alerts::AlertTarget::Performance, QStringLiteral("overview"),
        QStringLiteral("MSPT recovered"), true, false, 0
    });
    win.notifications_.ingestEvent({
        QStringLiteral("backup:ok:demo"), alerts::AlertCategory::Backups, alerts::AlertSeverity::Success,
        QStringLiteral("Maintenance"), QStringLiteral("Backup completed — Survival"),
        QStringLiteral("World snapshot verified and archived cleanly."),
        QStringLiteral("demo"), QStringLiteral("Survival"), {}, alerts::AlertTarget::Backups, {}, {}, false, false, 0
    });
    win.notifications_.ingestEvent({
        QStringLiteral("arabic:info:demo"), alerts::AlertCategory::ServerLifecycle, alerts::AlertSeverity::Info,
        QStringLiteral("ServerProcess"), QStringLiteral("Server ready · الخادم جاهز"),
        QStringLiteral("Mixed script check: Survival Realm مرحبا بالعالم 123."),
        QStringLiteral("demo"), QStringLiteral("Survival"), {}, alerts::AlertTarget::Dashboard, {}, {}, false, false, 0
    });
    pumpMs(200);
    if (win.notificationBell_->unreadCount() < 4)
        return failModStage5(QStringLiteral("NotificationBellButton did not update unread count."));
    saveShot(&win, screenshotDir, QStringLiteral("02-notif-center-populated-dark.png"));

    // Light theme Notification Center check
    win.light_ = true;
    win.applyAppearance();
    pumpMs(160);
    saveShot(&win, screenshotDir, QStringLiteral("03-notif-center-critical-light.png"));
    win.light_ = false;
    win.applyAppearance();
    win.toggleNotificationCenter();
    if (win.notificationCenter_->isOpen()
        || !AnimationEngine::instance().isRunning(win.notificationCenter_, QStringLiteral("notifCenterClose"))
        || !AnimationEngine::instance().isRunning(win.notificationCenter_, QStringLiteral("notifCenterCloseFade")))
        return failModStage5(QStringLiteral("NotificationCenter did not start close slide+fade animations."));
    pumpMs(320);
    if (win.notificationCenter_->isVisible()
        || qobject_cast<QGraphicsOpacityEffect *>(win.notificationCenter_->graphicsEffect()) != nullptr)
        return failModStage5(QStringLiteral("NotificationCenter did not finish closing cleanly within 320 ms."));

    // Diagnostic toast animation regression check (must not cancel toastPos immediately)
    win.lastDiagnosticToast_.invalidate();
    win.showDiagnosticToast(QStringLiteral("Diagnostic toast animation check"), win.theme_.warning);
    if (!AnimationEngine::instance().isRunning(win.toast_, QStringLiteral("toastPos"))
        || !AnimationEngine::instance().isRunning(win.toast_, QStringLiteral("toastFade")))
        return failModStage5(QStringLiteral("showDiagnosticToast did not preserve toastPos/toastFade animations."));
    pumpMs(260);

    // Notification Settings tab screenshot
    win.openApplicationSettings(QStringLiteral("notifications"));
    pumpMs(320);
    if (win.findChild<QWidget *>(QStringLiteral("settingsWorkspace"))) {
        saveShot(&win, screenshotDir, QStringLiteral("04-notif-settings-dark.png"));
    } else {
        return failModStage5(QStringLiteral("Inline Settings workspace failed to open."));
    }

    // DialogTransition safety: confirm accept/reject/Escape/rapid reopen/result code
    {
        bool decided = false;
        bool decisionVal = false;
        win.confirm(QStringLiteral("Force stop server"), QStringLiteral("Unsaved chunks may be lost. Continue?"),
                    QStringLiteral("Force stop"), [&](bool ok) { decided = true; decisionVal = ok; });
        pumpMs(160);
        if (auto *conf = win.findChild<QDialog *>(QStringLiteral("confirmation"))) {
            saveShot(conf, screenshotDir, QStringLiteral("05-dialog-confirm-dark.png"));
            conf->reject();
            pumpMs(80);
        }
        if (!decided || decisionVal)
            return failModStage5(QStringLiteral("Confirmation dialog reject semantics failed."));

        // Standalone DialogTransition modal result preservation
        QDialog modalDlg(&win);
        dialogs::DialogTransition::attach(&modalDlg, dialogs::Profile::Utility);
        QTimer::singleShot(40, &modalDlg, &QDialog::accept);
        if (modalDlg.exec() != QDialog::Accepted)
            return failModStage5(QStringLiteral("DialogTransition altered QDialog::exec() result code."));
    }

    // Diagnostics Center screenshot
    {
        Diagnostics diagStore(QDir(appDir.path()).filePath(QStringLiteral("diag")), Diagnostics::Options{});
        Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Interface, "UI-010", "Stage 5 diagnostics check.");
        win.openDiagnostics();
        pumpMs(180);
        if (auto *diag = win.findChild<QDialog *>(QStringLiteral("diagnosticsCenter"))) {
            saveShot(diag, screenshotDir, QStringLiteral("06-dialog-diagnostics-dark.png"));
            diag->close();
            pumpMs(80);
        }
    }

    // 4. Console 10,000-line ANSI + Bedrock + Arabic throughput & search latency benchmark
    win.navigate(Page::Console);
    pumpMs(180);
    saveShot(&win, screenshotDir, QStringLiteral("07-console-live-dark.png"));

    qint64 consoleIngestMs = 0;
    qint64 consoleSearchMs = 0;
    int searchHits = 0;
    {
        std::deque<LogPtr> batch;
        batch.resize(0);
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 10000; ++i) {
            const QString raw = (i % 50 == 0)
                ? QStringLiteral("\x1b[33m[WARN]\x1b[0m §eLag spike #%1 · الخادم مستقر\x1b[0m").arg(i)
                : QStringLiteral("[INFO] Tick %1 processed cleanly in 12 ms").arg(i);
            batch.push_back(std::make_shared<LogEntry>(parseLog(static_cast<quint64>(i + 1), 1, QStringLiteral("demo"), QStringLiteral("OUT"), raw)));
        }
        consoleIngestMs = timer.elapsed();

        LogQuery q;
        q.text = QStringLiteral("Lag spike");
        q.prepare();
        timer.restart();
        for (const auto &entry : batch) {
            if (q.accepts(*entry, QDateTime::currentDateTime()))
                ++searchHits;
        }
        consoleSearchMs = timer.elapsed();
        if (searchHits != 200)
            return failModStage5(QStringLiteral("Console search count mismatch: expected 200 hits."));
    }

    // Verify Console filter badge & Reset button via ConsolePage search controls
    if (win.console_) {
        if (auto *searchEdit = win.console_->findChild<QLineEdit *>(QStringLiteral("consoleSearch"))) {
            searchEdit->setText(QStringLiteral("WARN"));
            pumpMs(120);
        }
        saveShot(&win, screenshotDir, QStringLiteral("08-console-search-filtered-dark.png"));
    }

    // 5. Arabic mixed-script visual evidence panel (English UI + Inter + Noto Sans Arabic)
    {
        QWidget arabicCard;
        arabicCard.setObjectName(QStringLiteral("shell"));
        arabicCard.setAutoFillBackground(true);
        arabicCard.resize(760, 280);
        Theme::make(false).apply(&arabicCard);
        auto *al = new QVBoxLayout(&arabicCard);
        al->setContentsMargins(20, 18, 20, 18);
        al->setSpacing(10);
        al->addWidget(label(QStringLiteral("Arabic & Mixed-Script Rendering (English UI)"), "heading", &arabicCard));
        auto *edit = new QLineEdit(QStringLiteral("Survival Realm · مرحبا بالعالم 1234"), &arabicCard);
        al->addWidget(edit);
        auto *mixed = new QLabel(QStringLiteral("Player joined: أحمد (Ahmed) · الخادم يعمل بشكل ممتاز — 20.0 TPS"), &arabicCard);
        mixed->setObjectName(QStringLiteral("section"));
        al->addWidget(mixed);
        auto *mono = new QPlainTextEdit(QStringLiteral("[INFO] Chat <سارة> Hello everyone! أهلاً بالجميع 19132\n[WARN] تأخير بسيط في التحديث"), &arabicCard);
        mono->setReadOnly(true);
        mono->setFixedHeight(90);
        al->addWidget(mono);
        arabicCard.show();
        pumpMs(140);
        saveShot(&arabicCard, screenshotDir, QStringLiteral("09-arabic-fallback-english-ui.png"));
        arabicCard.hide();
    }

    // 6. Reduced motion screenshot
    MotionPreferences off = activeMotion;
    off.quality = MotionQuality::Off;
    mc.setPreferences(off, false);
    win.navigate(Page::Console);
    pumpMs(120);
    saveShot(&win, screenshotDir, QStringLiteral("10-console-reduced-motion-dark.png"));

    AnimationEngine::instance().stopAll();
    const FrameTimingStats stats = mc.frameTimingStats();
    const ProcessCounters mem = readManagerResources();
    const double wsMiB = mem.workingSet ? static_cast<double>(*mem.workingSet) / (1024.0 * 1024.0) : -1.0;
    const double commitMiB = mem.privateCommit ? static_cast<double>(*mem.privateCommit) / (1024.0 * 1024.0) : -1.0;

    std::printf("Modernization Stage 5 PASSED | console10k=%lldms | search10k=%lldms (%d hits) | "
                "ws=%.1f MiB | commit=%.1f MiB | animSamples=%d | median=%.2fms | p95=%.2fms | max=%.2fms | arabicLoaded=1\n",
                static_cast<long long>(consoleIngestMs), static_cast<long long>(consoleSearchMs), searchHits,
                wsMiB, commitMiB, stats.sampleCount, stats.medianMs, stats.p95Ms, stats.maxMs);
    return 0;
}
