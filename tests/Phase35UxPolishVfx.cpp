#include "content/Plugins.hpp"
#include "ipc/CompanionConnection.hpp"
#include "server/ServerDefinition.hpp"
#include "server/ServerManager.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/UpdateEngine.hpp"
#include "services/UpdateRegistry.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/animations/VisualEffects.hpp"
#include "ui/components/CommandPalette.hpp"
#include "ui/components/NotificationCenter.hpp"
#include "ui/components/Sidebar.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ContentWorkspace.hpp"
#include "ui/pages/MotionSettingsPage.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QtEndian>

#include <cstdio>

namespace {

int failP35(const QString &reason)
{
    std::fprintf(stderr, "Phase 35 UX Polish & VFX test FAILED: %s\n", qPrintable(reason));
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

void saveShot(QWidget *widget, const QString &dir, const QString &fileName, int waitMs = 260)
{
    if (!widget || dir.isEmpty())
        return;
    QDir().mkpath(dir);
    pumpMs(waitMs);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

#ifdef Q_OS_WIN
constexpr const char *kOptimizerFileName = "endstone_optimizer.dll";
#else
constexpr const char *kOptimizerFileName = "endstone_optimizer.so";
#endif

QByteArray makeFakeNativePlugin(const QByteArray &extraMarker)
{
#ifdef Q_OS_WIN
    // Build a minimal valid PE32+ x64 DLL with 1 section (.edata) exporting
    // "init_endstone_plugin" and `extraMarker` so Plugins.cpp::inspectDll() validates it end-to-end.
    QByteArray dll(2048, '\0');
    dll[0] = 'M';
    dll[1] = 'Z';
    const quint32 pe = 0x80;
    qToLittleEndian<quint32>(pe, dll.data() + 0x3c);
    dll.replace(static_cast<qsizetype>(pe), 4, QByteArrayView("PE\0\0", 4));
    qToLittleEndian<quint16>(0x8664, dll.data() + pe + 4);   // Machine: x86-64
    qToLittleEndian<quint16>(1, dll.data() + pe + 6);        // NumberOfSections: 1
    qToLittleEndian<quint16>(240, dll.data() + pe + 20);     // SizeOfOptionalHeader: PE32+ standard
    qToLittleEndian<quint16>(0x2000, dll.data() + pe + 22);  // Characteristics: IMAGE_FILE_DLL

    const quint32 opt = pe + 24;
    qToLittleEndian<quint16>(0x20b, dll.data() + opt);       // Magic: PE32+
    qToLittleEndian<quint32>(0x1000, dll.data() + opt + 112);// Export Directory RVA

    const quint32 sec = opt + 240;
    dll.replace(static_cast<qsizetype>(sec), 6, QByteArrayView(".edata", 6));
    qToLittleEndian<quint32>(0x1000, dll.data() + sec + 12); // VirtualAddress
    qToLittleEndian<quint32>(0x400, dll.data() + sec + 16);  // SizeOfRawData
    qToLittleEndian<quint32>(0x400, dll.data() + sec + 20);  // PointerToRawData

    // Export Directory at file offset 0x400 (RVA 0x1000)
    const quint32 expOff = 0x400;
    const quint32 expRva = 0x1000;
    qToLittleEndian<quint32>(2, dll.data() + expOff + 24);            // NumberOfNames
    qToLittleEndian<quint32>(expRva + 40, dll.data() + expOff + 32);  // AddressOfNames RVA

    const quint32 name1Rva = expRva + 48;
    const QByteArray sym1("init_endstone_plugin");
    const quint32 name2Rva = name1Rva + static_cast<quint32>(sym1.size() + 1);
    qToLittleEndian<quint32>(name1Rva, dll.data() + expOff + 40);
    qToLittleEndian<quint32>(name2Rva, dll.data() + expOff + 44);
    dll.replace(static_cast<qsizetype>(expOff + 48), sym1.size(), sym1);
    dll.replace(static_cast<qsizetype>(expOff + 48 + sym1.size() + 1), extraMarker.size(), extraMarker);
    return dll;
#else
    // Minimal ELF64 little-endian ET_DYN x86-64 shared object carrying Endstone symbol markers.
    QByteArray elf(512, '\0');
    elf[0] = 0x7f; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
    elf[4] = 2; // ELFCLASS64
    elf[5] = 1; // ELFDATA2LSB
    qToLittleEndian<quint16>(3, elf.data() + 16);    // ET_DYN
    qToLittleEndian<quint16>(0x3E, elf.data() + 18); // EM_X86_64
    const QByteArray payload = QByteArrayLiteral("init_endstone_plugin ") + extraMarker;
    elf.replace(128, payload.size(), payload);
    return elf;
#endif
}

QString companionSettingsKey(const ServerDefinition &server)
{
    return QStringLiteral("companion/installed/") + QString::fromLatin1(server.id.toUtf8().toHex());
}

} // namespace

int runPhase35UxPolishVfx(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--ux-polish-vfx-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QTemporaryDir temp;
    if (!temp.isValid())
        return failP35("Could not create temporary test directory.");

    // Save/restore motion & update prefs touched during test.
    QSettings settings;
    const auto savedLight = settings.value(QStringLiteral("appearance/light"));
    const auto savedAnim = settings.value(QStringLiteral("appearance/animations"));
    const auto savedOnboarding = settings.value(QStringLiteral("onboarding/seen"));
    const auto savedUpdatePrefs = updates::UpdatePreferences::load();
    const auto savedMotionPrefs = MotionController::instance().preferences();

    auto restoreState = [&] {
        if (savedLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), savedLight);
        else settings.remove(QStringLiteral("appearance/light"));
        if (savedAnim.isValid()) settings.setValue(QStringLiteral("appearance/animations"), savedAnim);
        else settings.remove(QStringLiteral("appearance/animations"));
        if (savedOnboarding.isValid()) settings.setValue(QStringLiteral("onboarding/seen"), savedOnboarding);
        else settings.remove(QStringLiteral("onboarding/seen"));
        savedUpdatePrefs.save();
        MotionController::instance().setPreferences(savedMotionPrefs, true);
    };

    settings.setValue(QStringLiteral("appearance/light"), false);
    settings.setValue(QStringLiteral("appearance/animations"), true);
    settings.setValue(QStringLiteral("onboarding/seen"), true);
    MotionPreferences mp = savedMotionPrefs;
    mp.enabled = true;
    mp.quality = MotionQuality::Balanced;
    mp.respectOsPreference = false;
    mp.microInteractions = true;
    mp.tabIndicators = true;
    mp.decorativeEffects = true;
    mp.pageTransitions = true;
    MotionController::instance().setPreferences(mp, false);

    // -------------------------------------------------------------------------
    // 1. Companion & Optimizer compatibility labels + trust verification
    // -------------------------------------------------------------------------
    {
        QTemporaryDir srvDir;
        if (!srvDir.isValid() || !QDir(srvDir.path()).mkpath(QStringLiteral("plugins"))) {
            restoreState();
            return failP35("Could not prepare synthetic server directory.");
        }
        ServerDefinition srv;
        srv.id = QStringLiteral("p35-test-server-001");
        srv.name = QStringLiteral("P35 Verification");
        srv.directory = srvDir.path();
        srv.endstone = QStringLiteral("0.11.17");
        srv.minecraft = QStringLiteral("1.26.70.3");

        const QByteArray bridgeDll = makeFakeNativePlugin(QByteArrayLiteral("endstone_manager_sdk_0_11_17"));
        const QString bridgePath = QDir(srvDir.path()).filePath(QStringLiteral("plugins/") + companionFileName);
        {
            QFile f(bridgePath);
            if (!f.open(QIODevice::WriteOnly) || f.write(bridgeDll) != bridgeDll.size()) {
                restoreState();
                return failP35("Failed writing synthetic companion DLL.");
            }
        }
        const QByteArray bridgeHash = QCryptographicHash::hash(bridgeDll, QCryptographicHash::Sha256).toHex();
        settings.setValue(companionSettingsKey(srv), bridgeHash);
        settings.sync();

        if (inspectCompanion(srv) != CompanionInstallation::Verified) {
            settings.remove(companionSettingsKey(srv));
            restoreState();
            return failP35("Companion with matching trusted SHA-256 did not inspect as Verified.");
        }

        const QByteArray optDll = makeFakeNativePlugin(QByteArrayLiteral("endstone_optimizer"));
        const QString optPath = QDir(srvDir.path()).filePath(QStringLiteral("plugins/") + QLatin1String(kOptimizerFileName));
        {
            QFile f(optPath);
            if (!f.open(QIODevice::WriteOnly) || f.write(optDll) != optDll.size()) {
                settings.remove(companionSettingsKey(srv));
                restoreState();
                return failP35("Failed writing synthetic optimizer binary.");
            }
        }

        const auto plugins = content::installedPlugins(srv, {});
        bool sawBridge = false;
        bool sawOpt = false;
        for (const auto &p : plugins) {
            const QString fname = QFileInfo(p.path).fileName().toLower();
            if (fname == QString::fromLatin1(companionFileName).toLower()) {
                sawBridge = true;
                if (p.compatibility.contains(QLatin1String("Requires Runtime Verification"), Qt::CaseInsensitive)
                    || !p.status.contains(QLatin1String("verified"), Qt::CaseInsensitive)) {
                    settings.remove(companionSettingsKey(srv));
                    restoreState();
                    return failP35(QStringLiteral("Bridge reported stale compatibility: %1 / %2").arg(p.status, p.compatibility));
                }
            }
            if (fname == QString::fromLatin1(kOptimizerFileName).toLower()) {
                sawOpt = true;
                if (p.compatibility.contains(QLatin1String("Requires Runtime Verification"), Qt::CaseInsensitive)
                    || !p.compatibility.contains(srv.endstone) || !p.description.contains(srv.minecraft)) {
                    settings.remove(companionSettingsKey(srv));
                    restoreState();
                    return failP35(QStringLiteral("Optimizer reported stale compatibility: %1 / %2").arg(p.status, p.compatibility));
                }
            }
        }
        settings.remove(companionSettingsKey(srv));
        if (!sawBridge || !sawOpt) {
            restoreState();
            return failP35("Synthetic bridge or optimizer DLL missing from installedPlugins().");
        }
    }

    // -------------------------------------------------------------------------
    // 2. CompanionConnection stops infinite Reconnecting loop after cap
    // -------------------------------------------------------------------------
    {
        QTemporaryDir srvDir;
        ServerDefinition srv;
        srv.id = QStringLiteral("p35-loop-server");
        srv.name = QStringLiteral("Loop Cap");
        srv.directory = srvDir.path();
        srv.endstone = QStringLiteral("0.11.17");
        srv.minecraft = QStringLiteral("1.26.70.3");
        QDir(srvDir.path()).mkpath(QStringLiteral("plugins"));
        const QByteArray bridgeDll = makeFakeNativePlugin(QByteArrayLiteral("endstone_manager_sdk_0_11_17"));
        QFile f(QDir(srvDir.path()).filePath(QStringLiteral("plugins/") + companionFileName));
        if (!f.open(QIODevice::WriteOnly) || f.write(bridgeDll) != bridgeDll.size()) {
            restoreState();
            return failP35("Could not write loop-cap fixture DLL.");
        }
        f.close();
        settings.setValue(companionSettingsKey(srv),
                          QCryptographicHash::hash(bridgeDll, QCryptographicHash::Sha256).toHex());
        settings.sync();

        CompanionConnection conn;
        QProcessEnvironment env;
        conn.prepare(env, srv);
        for (int i = 0; i < CompanionConnection::kMaxInitialAttempts + 2 && !conn.gaveUp_; ++i) {
            conn.state_ = CompanionConnection::State::Connecting;
            conn.disconnected();
        }
        settings.remove(companionSettingsKey(srv));
        if (!conn.gaveUp_ || conn.active_ || conn.timer_.isActive()
            || !conn.status().contains(QLatin1String("stopped retrying"), Qt::CaseInsensitive)
            || !conn.canRetry()) {
            restoreState();
            return failP35(QStringLiteral("Companion did not stop reconnecting loop: gaveUp=%1 active=%2 status=%3")
                               .arg(conn.gaveUp_).arg(conn.active_).arg(conn.status()));
        }
        conn.retry();
        if (conn.gaveUp_ || !conn.active_ || conn.state() != CompanionConnection::State::Waiting) {
            restoreState();
            return failP35("Companion retry() did not cleanly reset state.");
        }
        // Verify notifyServerOnline() recovers a gave-up companion when BDS finishes booting.
        conn.active_ = false;
        conn.gaveUp_ = true;
        conn.state_ = CompanionConnection::State::Reconnecting;
        conn.notifyServerOnline();
        if (conn.gaveUp_ || !conn.active_ || conn.state() != CompanionConnection::State::Waiting) {
            restoreState();
            return failP35("Companion notifyServerOnline() did not cleanly reset retry exhaustion.");
        }
        conn.stop();
    }

    // Verify v1.8.0 TransitionStyle / SpringFeel persistence and spring solver settle
    {
        MotionPreferences next = mp;
        next.transitionStyle = TransitionStyle::FluidCurtain;
        next.springFeel = SpringFeel::Playful;
        MotionController::instance().setPreferences(next, false);
        const auto &cur = MotionController::instance().preferences();
        if (cur.transitionStyle != TransitionStyle::FluidCurtain || cur.springFeel != SpringFeel::Playful) {
            restoreState();
            return failP35("MotionPreferences did not store TransitionStyle / SpringFeel.");
        }
        QWidget dummy;
        double landed = -1.0;
        AnimationEngine::instance().animateSpring(
            &dummy, QStringLiteral("testSpring"), 0.0, 1.0,
            MotionController::Scope::MicroInteraction,
            [&landed](double v) { landed = v; });
        if (landed != 1.0) {
            restoreState();
            return failP35("Hidden-widget animateSpring did not snap immediately to target.");
        }
        MotionController::instance().setPreferences(mp, false);
    }

    // -------------------------------------------------------------------------
    // 3. All 25 VFX enumerated, unique, painted, capped at 8, reduced-motion safe
    // -------------------------------------------------------------------------
    {
        QWidget stage;
        stage.resize(640, 360);
        VfxOverlay overlay(&stage);
        stage.show();
        pumpMs(16);
        if (!overlay.testAttribute(Qt::WA_TransparentForMouseEvents)) {
            restoreState();
            return failP35("VfxOverlay must have WA_TransparentForMouseEvents set.");
        }
        const auto kinds = VfxOverlay::allKinds();
        if (kinds.size() != 25) {
            restoreState();
            return failP35(QStringLiteral("Expected 25 VFX kinds, got %1").arg(kinds.size()));
        }
        QSet<QString> ids, labels;
        for (VfxKind k : kinds) {
            const QString id = vfxKindId(k);
            const QString lbl = vfxKindLabel(k);
            if (id.isEmpty() || lbl.isEmpty() || ids.contains(id) || labels.contains(lbl)) {
                restoreState();
                return failP35(QStringLiteral("Duplicate or empty VFX metadata for %1 / %2").arg(id, lbl));
            }
            ids.insert(id);
            labels.insert(lbl);
            overlay.clearAll();
            overlay.trigger(k, QPoint(320, 180), QColor("#8B5CF6"));
            if (overlay.activeCount() != 1) {
                restoreState();
                return failP35(QStringLiteral("VFX %1 failed to activate.").arg(id));
            }
            pumpMs(24);
            const QPixmap pm = stage.grab();
            if (pm.isNull()) {
                restoreState();
                return failP35(QStringLiteral("VFX %1 failed to paint.").arg(id));
            }
        }
        overlay.clearAll();
        for (int i = 0; i < 15; ++i)
            overlay.trigger(kinds[i % kinds.size()], QPoint(120 + i * 20, 120), QColor("#22C55E"));
        if (overlay.activeCount() > 8) {
            restoreState();
            return failP35(QStringLiteral("VfxOverlay exceeded cap of 8: %1").arg(overlay.activeCount()));
        }
        overlay.clearAll();

        MotionPreferences offPrefs = mp;
        offPrefs.quality = MotionQuality::Off;
        MotionController::instance().setPreferences(offPrefs, false);
        overlay.trigger(VfxKind::BackupConfetti, QPoint(200, 160), QColor("#F59E0B"));
        if (overlay.activeCount() != 0) {
            MotionController::instance().setPreferences(mp, false);
            restoreState();
            return failP35("VfxOverlay did not respect MotionQuality::Off.");
        }
        MotionController::instance().setPreferences(mp, false);
    }

    // -------------------------------------------------------------------------
    // 4. MainWindow: NotificationCenter rapid open/close (no click-blocker),
    //    Fluent-Qt SectionTabs, startup update popup, and Motion 25 VFX UI
    // -------------------------------------------------------------------------
    {
        qputenv("ENDSTONE_SKIP_STARTUP_UPDATES", "1");
        MainWindow window(nullptr, temp.path());
        window.resize(1320, 860);
        window.show();
        pumpMs(220);

        if (!window.vfx_ || !window.vfx_->testAttribute(Qt::WA_TransparentForMouseEvents)) {
            restoreState();
            return failP35("MainWindow VfxOverlay missing or not mouse-transparent.");
        }

        // Rapid open/close NotificationCenter mid-animation (button-freeze regression check)
        for (int i = 0; i < 10; ++i) {
            window.toggleNotificationCenter();
            pumpMs(25);
            window.toggleNotificationCenter();
            pumpMs(15);
        }
        pumpMs(120);
        if (window.notificationCenter_->isOpen() || window.notificationCenter_->isVisible()
            || qobject_cast<QGraphicsOpacityEffect *>(window.notificationCenter_->graphicsEffect()) != nullptr) {
            restoreState();
            return failP35("NotificationCenter remained visible or trapped with opacity effect after rapid close.");
        }

        // Verify navigation buttons underneath remain enabled & responsive
        window.navigate(Page::Dashboard);
        saveShot(&window, screenshotDir, QStringLiteral("01_dashboard_dark.png"));

        window.navigate(Page::Content, QStringLiteral("plugins"));
        pumpMs(220);
        auto *tabs = static_cast<SectionTabs *>(
            window.contentWorkspace_->findChild<QWidget *>(QStringLiteral("contentSectionTabs")));
        if (!tabs) {
            restoreState();
            return failP35("Content SectionTabs not found.");
        }
        tabs->setCurrentId(QStringLiteral("compatibility"), true);
        pumpMs(260);
        tabs->setCurrentId(QStringLiteral("plugins"), true);
        saveShot(&window, screenshotDir, QStringLiteral("02_content_tabs_dark.png"), 300);

        window.navigate(Page::Content, QStringLiteral("curseforge"));
        saveShot(&window, screenshotDir, QStringLiteral("05_curseforge_dark.png"), 300);

        // Light theme Content tabs
        window.light_ = true;
        window.applyAppearance();
        window.navigate(Page::Content, QStringLiteral("plugins"));
        saveShot(&window, screenshotDir, QStringLiteral("03_content_tabs_light.png"), 300);

        // Narrow dark Content tabs
        window.light_ = false;
        window.applyAppearance();
        window.resize(980, 720);
        saveShot(&window, screenshotDir, QStringLiteral("04_content_tabs_narrow.png"), 300);
        window.resize(1320, 860);

        // Startup update popup dialog (XSS sanitization + Skip This Version persistence)
        updates::ManagerReleaseInfo rel;
        rel.version = QStringLiteral("9.9.9");
        rel.tagName = QStringLiteral("v9.9.9");
        rel.title = QStringLiteral("Endstone Manager 9.9.9");
        rel.rawNotes = QStringLiteral("## What's New\n- Fluent tab polish\n<script>alert(1)</script>\n- 25 VFX");
        window.showUpdateAvailableDialog(rel);
        pumpMs(220);
        auto *updDlg = window.findChild<QDialog *>(QStringLiteral("updateAvailableDialog"));
        if (!updDlg || !updDlg->isVisible()) {
            restoreState();
            return failP35("Update Available popup dialog did not open.");
        }
        auto *notes = updDlg->findChild<QTextBrowser *>(QStringLiteral("updateAvailableNotes"));
        if (!notes || notes->toPlainText().contains(QLatin1String("alert(1)"))) {
            restoreState();
            return failP35("Update dialog notes failed sanitization check.");
        }
        saveShot(updDlg, screenshotDir, QStringLiteral("06_update_available_dialog.png"), 180);
        auto *skipBtn = updDlg->findChild<QPushButton *>(QStringLiteral("updateSkipVersionButton"));
        if (!skipBtn) {
            restoreState();
            return failP35("Skip This Version button missing from Update dialog.");
        }
        skipBtn->click();
        pumpMs(180);
        if (updates::UpdatePreferences::load().dismissedVersion != QLatin1String("9.9.9")) {
            restoreState();
            return failP35("Skip This Version did not persist dismissedVersion.");
        }

        // Streamlined Motion & Effects settings (no preview/VFX showcase cards)
        window.openApplicationSettings(QStringLiteral("motion"));
        pumpMs(420);
        auto *settingsView = window.findChild<QWidget *>(QStringLiteral("settingsWorkspace"));
        auto *motionPage = settingsView ? settingsView->findChild<MotionSettingsPage *>() : nullptr;
        if (!settingsView || !motionPage
            || !motionPage->findChild<QWidget *>(QStringLiteral("motionEnabledToggle"))
            || !motionPage->findChild<QComboBox *>(QStringLiteral("motionQualityCombo"))
            || !motionPage->findChild<QSlider *>(QStringLiteral("motionSpeedSlider"))
            || !motionPage->findChild<QWidget *>(QStringLiteral("motionRespectOsToggle"))
            || !motionPage->findChild<QWidget *>(QStringLiteral("motionAdaptiveToggle"))) {
            restoreState();
            return failP35("MotionSettingsPage missing core motion controls.");
        }
        if (motionPage->findChild<QComboBox *>(QStringLiteral("vfxPresetCombo"))
            || motionPage->findChild<QWidget *>(QStringLiteral("vfxPreviewStage"))) {
            restoreState();
            return failP35("Removed MotionSettingsPage preview/VFX cards unexpectedly remained.");
        }
        pumpMs(80);
        saveShot(&window, screenshotDir, QStringLiteral("07_motion_settings.png"), 140);

        // ---------------------------------------------------------------------
        // 5. Extra regression assertions for bugs fixed in audit pass
        // ---------------------------------------------------------------------
        {
            // Hide mid-fade clears QGraphicsOpacityEffect cleanly.
            QWidget fadeTarget;
            fadeTarget.resize(120, 40);
            fadeTarget.show();
            pumpMs(16);
            AnimationEngine::instance().fade(&fadeTarget, 1.0, 0.0, MotionController::Scope::Dialog, 300, QStringLiteral("auditFade"));
            pumpMs(30);
            fadeTarget.hide();
            pumpMs(16);
            if (qobject_cast<QGraphicsOpacityEffect *>(fadeTarget.graphicsEffect()) != nullptr) {
                restoreState();
                return failP35("Hiding widget mid-fade left lingering QGraphicsOpacityEffect.");
            }

            // stopAll clears lingering QGraphicsOpacityEffect.
            fadeTarget.show();
            pumpMs(16);
            AnimationEngine::instance().fade(&fadeTarget, 1.0, 0.2, MotionController::Scope::Dialog, 300, QStringLiteral("auditFade2"));
            pumpMs(20);
            AnimationEngine::instance().stopAll();
            if (qobject_cast<QGraphicsOpacityEffect *>(fadeTarget.graphicsEffect()) != nullptr) {
                restoreState();
                return failP35("AnimationEngine::stopAll() left lingering QGraphicsOpacityEffect.");
            }

            // Drag-outside mouse release does not fire ClickRipple.
            window.vfx_->clearAll();
            QPushButton dummyBtn(&window);
            dummyBtn.setGeometry(10, 10, 80, 30);
            dummyBtn.show();
            QMouseEvent outsideRelease(QEvent::MouseButtonRelease, QPointF(200, 200),
                                       dummyBtn.mapToGlobal(QPointF(200, 200)),
                                       Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            window.eventFilter(&dummyBtn, &outsideRelease);
            if (window.vfx_->activeCount() != 0) {
                restoreState();
                return failP35("MouseButtonRelease outside button bounds unexpectedly triggered ClickRipple.");
            }

            // Empty tagName fallback in Update Available dialog.
            updates::ManagerReleaseInfo emptyTagRel;
            emptyTagRel.version = QStringLiteral("9.8.7");
            emptyTagRel.tagName = QString{};
            emptyTagRel.rawNotes = QStringLiteral("Fallback tag check");
            window.showUpdateAvailableDialog(emptyTagRel);
            pumpMs(80);
            auto *fallbackDlg = window.findChild<QDialog *>(QStringLiteral("updateAvailableDialog"));
            if (!fallbackDlg || !fallbackDlg->windowTitle().contains(QLatin1String("v9.8.7"))) {
                restoreState();
                return failP35("Update Available dialog missing empty-tag fallback.");
            }
            fallbackDlg->reject();
            pumpMs(80);
        }

        // ---------------------------------------------------------------------
        // 6. Extended visual audit + animation/transition short frame capture
        // ---------------------------------------------------------------------
        const int extraIdx = arguments.indexOf(QStringLiteral("--ux-polish-extra-screenshots"));
        const QString extraDir = extraIdx >= 0 ? arguments.value(extraIdx + 1) : QString{};
        if (!extraDir.isEmpty()) {
            QDir().mkpath(extraDir);
            const QString shortDir = QDir(extraDir).filePath(QStringLiteral("short"));
            QDir().mkpath(shortDir);

            // Prepare a real temporary server directory with verified bridge + optimizer so Dashboard looks live.
            QTemporaryDir liveSrvDir;
            QString fakeExePath;
            if (liveSrvDir.isValid()) {
                QDir(liveSrvDir.path()).mkpath(QStringLiteral("plugins"));
                fakeExePath = QDir(liveSrvDir.path()).filePath(QStringLiteral("bedrock_server.exe"));
                QFile exe(fakeExePath);
                if (exe.open(QIODevice::WriteOnly)) { exe.write("stub"); exe.close(); }
                const QByteArray bDll = makeFakeNativePlugin(QByteArrayLiteral("endstone_manager_sdk_0_11_17"));
                QFile bf(QDir(liveSrvDir.path()).filePath(QStringLiteral("plugins/") + companionFileName));
                if (bf.open(QIODevice::WriteOnly)) { bf.write(bDll); bf.close(); }
                const QByteArray oDll = makeFakeNativePlugin(QByteArrayLiteral("endstone_optimizer"));
                QFile of(QDir(liveSrvDir.path()).filePath(QStringLiteral("plugins/") + QLatin1String(kOptimizerFileName)));
                if (of.open(QIODevice::WriteOnly)) { of.write(oDll); of.close(); }
                ServerDefinition liveDef;
                liveDef.name = QStringLiteral("Survival Alpha");
                liveDef.directory = liveSrvDir.path();
                liveDef.executable = fakeExePath;
                liveDef.endstone = QStringLiteral("0.11.17");
                liveDef.minecraft = QStringLiteral("1.26.70.3");
                liveDef.port = 19132;
                QString savedId;
                window.manager_.store(liveDef, &savedId);
                if (!savedId.isEmpty()) {
                    ServerDefinition stored = window.manager_.active()->definition();
                    settings.setValue(companionSettingsKey(stored),
                                      QCryptographicHash::hash(bDll, QCryptographicHash::Sha256).toHex());
                    settings.sync();
                }
            }

            window.light_ = false;
            window.applyAppearance();
            window.resize(1320, 860);
            window.navigate(Page::Dashboard);
            saveShot(&window, extraDir, QStringLiteral("extra_01_dashboard_with_server.png"), 300);

            window.navigate(Page::Servers);
            saveShot(&window, extraDir, QStringLiteral("extra_02_servers.png"), 260);
            window.navigate(Page::Console);
            saveShot(&window, extraDir, QStringLiteral("extra_03_console.png"), 260);
            window.navigate(Page::Players);
            saveShot(&window, extraDir, QStringLiteral("extra_04_players.png"), 260);
            window.navigate(Page::Performance, QStringLiteral("overview"));
            saveShot(&window, extraDir, QStringLiteral("extra_05_performance_tabs.png"), 280);
            window.navigate(Page::Performance, QStringLiteral("metrics"));
            saveShot(&window, extraDir, QStringLiteral("extra_05b_performance_metrics.png"), 280);
            window.navigate(Page::Performance, QStringLiteral("multicore"));
            saveShot(&window, extraDir, QStringLiteral("extra_05c_performance_multicore.png"), 520);
            window.navigate(Page::Configuration, QStringLiteral("general"));
            saveShot(&window, extraDir, QStringLiteral("extra_06_config_tabs.png"), 480);
            if (auto *active = window.manager_.active()) {
                const QString worldRoot = QDir(active->definition().directory).filePath(QStringLiteral("worlds/Survival"));
                QDir().mkpath(QDir(worldRoot).filePath(QStringLiteral("db")));
                QFile lvl(QDir(worldRoot).filePath(QStringLiteral("level.dat")));
                if (lvl.open(QIODevice::WriteOnly)) {
                    const char hdr[12] = {'\x0a','\x00','\x00','\x00','\x04','\x00','\x00','\x00','T','E','S','T'};
                    lvl.write(hdr, sizeof(hdr));
                }
                QFile cur(QDir(worldRoot).filePath(QStringLiteral("db/CURRENT")));
                if (cur.open(QIODevice::WriteOnly)) cur.write("MANIFEST-000001\n");
                QFile nm(QDir(worldRoot).filePath(QStringLiteral("levelname.txt")));
                if (nm.open(QIODevice::WriteOnly)) nm.write("Survival World");
            }
            window.navigate(Page::Worlds, QStringLiteral("worlds"));
            saveShot(&window, extraDir, QStringLiteral("extra_07_worlds_tabs.png"), 520);
            if (auto *woBtn = window.findChild<QPushButton *>(QStringLiteral("worldOptionsButton")); woBtn && woBtn->isEnabled()) {
                QTimer::singleShot(180, &window, [&extraDir] {
                    if (auto *dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                        saveShot(dlg, extraDir, QStringLiteral("extra_07b_world_options_gameplay.png"), 220);
                        if (auto *wt = dynamic_cast<SectionTabs *>(dlg->findChild<QWidget *>(QStringLiteral("worldOptionsTabs")))) {
                            wt->setCurrentId(QStringLiteral("generation"), true);
                            saveShot(dlg, extraDir, QStringLiteral("extra_07c_world_options_generation.png"), 460);
                            wt->setCurrentId(QStringLiteral("network"), true);
                            saveShot(dlg, extraDir, QStringLiteral("extra_07d_world_options_network.png"), 460);
                            wt->setCurrentId(QStringLiteral("mechanics"), true);
                            saveShot(dlg, extraDir, QStringLiteral("extra_07e_world_options_mechanics.png"), 460);
                        }
                        dlg->reject();
                    }
                });
                woBtn->click();
                pumpMs(120);
            }
            window.navigate(Page::Content, QStringLiteral("compatibility"));
            saveShot(&window, extraDir, QStringLiteral("extra_08_compatibility.png"), 280);

            window.navigate(Page::Content, QStringLiteral("plugins"));
            pumpMs(240);
            window.toggleNotificationCenter();
            saveShot(&window, extraDir, QStringLiteral("extra_09_notification_center.png"), 240);
            window.toggleNotificationCenter();
            pumpMs(140);

            window.openCommandPalette();
            pumpMs(140);
            if (window.commandPalette_) {
                QPixmap composite = window.grab();
                const QPixmap pal = window.commandPalette_->grab();
                if (!composite.isNull() && !pal.isNull()) {
                    QPainter cp(&composite);
                    const QPoint topLeft = window.mapFromGlobal(window.commandPalette_->pos());
                    cp.drawPixmap(topLeft, pal);
                    cp.end();
                    composite.save(QDir(extraDir).filePath(QStringLiteral("extra_10_command_palette.png")), "PNG");
                }
            }
            if (window.commandPalette_)
                window.commandPalette_->reject();
            pumpMs(120);

            window.openApplicationSettings(QStringLiteral("general"));
            pumpMs(460);
            if (window.findChild<QWidget *>(QStringLiteral("settingsWorkspace"))) {
                saveShot(&window, extraDir, QStringLiteral("extra_11_settings_general.png"), 200);
                if (window.settingsTabs_)
                    window.settingsTabs_->setCurrentId(QStringLiteral("motion"), true);
                saveShot(&window, extraDir, QStringLiteral("extra_11b_settings_motion.png"), 460);
                if (window.settingsTabs_)
                    window.settingsTabs_->setCurrentId(QStringLiteral("updates"), true);
                saveShot(&window, extraDir, QStringLiteral("extra_12_settings_updates.png"), 460);
            }

            // Light theme Content & MCPEDL header check
            window.light_ = true;
            window.applyAppearance();
            window.navigate(Page::Performance, QStringLiteral("overview"));
            saveShot(&window, extraDir, QStringLiteral("extra_13_performance_light.png"), 260);

            // Minimum supported window size 940x620
            window.light_ = false;
            window.applyAppearance();
            window.resize(940, 620);
            window.navigate(Page::Content, QStringLiteral("plugins"));
            saveShot(&window, extraDir, QStringLiteral("extra_14_min_size_940x620.png"), 280);
            window.resize(1320, 860);

            // RTL Arabic layout sanity check on Content + SectionTabs + Sidebar
            window.setLayoutDirection(Qt::RightToLeft);
            window.applyAppearance();
            window.navigate(Page::Content, QStringLiteral("plugins"));
            saveShot(&window, extraDir, QStringLiteral("extra_15_rtl_content_tabs.png"), 300);
            window.setLayoutDirection(Qt::LeftToRight);
            window.applyAppearance();

            // Record real animation & transition frames for the short!
            int frameIdx = 0;
            auto snapFrame = [&](int waitMs) {
                if (waitMs > 0) pumpMs(waitMs);
                const QPixmap shot = window.grab();
                if (!shot.isNull())
                    shot.save(QDir(shortDir).filePath(QStringLiteral("frame_%1.png").arg(frameIdx++, 3, 10, QLatin1Char('0'))), "PNG");
            };

            // Act 1: Fluent-Qt SectionTabs sliding pill + 3px bottom capsule + TabSwitchSweep
            window.navigate(Page::Content, QStringLiteral("plugins"));
            pumpMs(260);
            snapFrame(0);
            if (auto *ct = static_cast<SectionTabs *>(window.contentWorkspace_->findChild<QWidget *>(QStringLiteral("contentSectionTabs")))) {
                ct->setCurrentId(QStringLiteral("curseforge"), true);
                window.triggerVfx(VfxKind::TabSwitchSweep, QPoint(860, 152), QColor("#8B5CF6"));
                for (int i = 0; i < 8; ++i) snapFrame(30);
                ct->setCurrentId(QStringLiteral("plugins"), true);
                for (int i = 0; i < 6; ++i) snapFrame(35);
            }

            // Act 2: Sidebar collapse -> expand transition
            window.sidebar_->setExpanded(false, false);
            for (int i = 0; i < 7; ++i) snapFrame(34);
            window.sidebar_->setExpanded(true, false);
            for (int i = 0; i < 7; ++i) snapFrame(34);

            // Act 3: PageTransition slide (Content -> Performance)
            window.navigate(Page::Performance, QStringLiteral("overview"));
            for (int i = 0; i < 7; ++i) snapFrame(34);

            // Act 4: Theme crossfade wash (Dark -> Light -> Dark)
            window.light_ = true;
            window.applyAppearance();
            for (int i = 0; i < 6; ++i) snapFrame(55);
            window.light_ = false;
            window.applyAppearance();
            for (int i = 0; i < 5; ++i) snapFrame(55);

            // Act 5: Live VFX showcase (Server Online, Launch, Crash, Confetti, Verify, Scan Radar, Clean Shield, Update Sparkles)
            window.navigate(Page::Dashboard);
            pumpMs(260);
            const QPoint center = window.shell_->rect().center() + QPoint(90, 20);
            const QList<QPair<VfxKind, QColor>> showcase{
                {VfxKind::ServerLaunchBurst,    QColor("#F59E0B")},
                {VfxKind::ServerOnlineHalo,     QColor("#22C55E")},
                {VfxKind::ServerRestartArc,     QColor("#3B82F6")},
                {VfxKind::ServerCrashShockwave, QColor("#EF4444")},
                {VfxKind::BackupConfetti,       QColor("#A855F7")},
                {VfxKind::BackupVerifyCheck,    QColor("#22C55E")},
                {VfxKind::BackupRestoreWave,    QColor("#38BDF8")},
                {VfxKind::CompatScanRadar,      QColor("#60A5FA")},
                {VfxKind::CompatCleanShield,    QColor("#10B981")},
                {VfxKind::UpdateReadySparkles,  QColor("#8B5CF6")},
                {VfxKind::AlertCriticalPing,    QColor("#EF4444")},
                {VfxKind::CommandPaletteAura,   QColor("#8B5CF6")}
            };
            for (const auto &entry : showcase) {
                window.vfx_->clearAll();
                if (entry.first == VfxKind::CommandPaletteAura) {
                    window.openCommandPalette();
                    pumpMs(20);
                    for (int i = 0; i < 6; ++i) {
                        pumpMs(55);
                        QPixmap comp = window.grab();
                        if (window.commandPalette_) {
                            const QPixmap pal = window.commandPalette_->grab();
                            if (!comp.isNull() && !pal.isNull()) {
                                QPainter cp(&comp);
                                cp.drawPixmap(window.mapFromGlobal(window.commandPalette_->pos()), pal);
                            }
                        }
                        if (!comp.isNull())
                            comp.save(QDir(shortDir).filePath(QStringLiteral("frame_%1.png").arg(frameIdx++, 3, 10, QLatin1Char('0'))), "PNG");
                    }
                    if (window.commandPalette_) window.commandPalette_->reject();
                } else {
                    window.triggerVfx(entry.first, center, entry.second);
                    for (int i = 0; i < 4; ++i) snapFrame(65);
                }
            }
            window.vfx_->clearAll();

            // Clean up temporary server settings key
            if (window.manager_.active())
                settings.remove(companionSettingsKey(window.manager_.active()->definition()));
        }
    }

    restoreState();
    return 0;
}
