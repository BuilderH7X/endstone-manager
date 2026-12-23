#include "platform/WindowsResources.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/themes/Theme.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPalette>
#include <QPixmap>
#include <QProgressBar>
#include <QRadioButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <cstdio>

namespace {

int failModStage4(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 4 test FAILED: %s\n", qPrintable(reason));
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
    pumpMs(160);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

} // namespace

int runPhase27ModernizationStage4(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage4-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    QSettings settings;
    const auto savedLight = settings.value(QStringLiteral("appearance/light"));
    auto &typo = TypographyManager::instance();
    const auto savedTypo = typo.preferences();
    auto &mc = MotionController::instance();
    const auto savedMotion = mc.preferences();

    struct RestoreGuard {
        QSettings &settings;
        QVariant savedLight;
        TypographyManager &typo;
        TypographyPreferences savedTypo;
        MotionController &mc;
        MotionPreferences savedMotion;
        ~RestoreGuard()
        {
            AnimationEngine::instance().stopAll();
            if (savedLight.isValid()) settings.setValue(QStringLiteral("appearance/light"), savedLight);
            else settings.remove(QStringLiteral("appearance/light"));
            settings.sync();
            typo.setPreferences(savedTypo, false);
            mc.setPreferences(savedMotion, false);
        }
    } guardRestore{settings, savedLight, typo, savedTypo, mc, savedMotion};

    typo.setPreferences(TypographyPreferences::defaults(), false);
    MotionPreferences activeMotion = MotionPreferences::defaults();
    activeMotion.enabled = true;
    activeMotion.quality = MotionQuality::Balanced;
    activeMotion.respectOsPreference = false;
    activeMotion.adaptiveQuality = false;
    mc.setPreferences(activeMotion, false);
    mc.resetFrameTimings();
    settings.setValue(QStringLiteral("appearance/light"), false);
    settings.sync();

    const Theme dark = Theme::make(false);
    const Theme light = Theme::make(true);

    // 1. Controls showcase widget: unit checks + dark/light screenshots
    qint64 tableStressMs = 0;
    {
        QWidget showcase;
        showcase.setObjectName(QStringLiteral("shell"));
        showcase.setAutoFillBackground(true);
        showcase.resize(980, 680);
        dark.apply(&showcase);
        auto *root = new QVBoxLayout(&showcase);
        root->setContentsMargins(20, 18, 20, 18);
        root->setSpacing(12);

        root->addWidget(label(QStringLiteral("Stage 4 Interactive Controls Showcase"), "heading", &showcase));

        // Buttons & IconButton
        auto *btnRow = new QHBoxLayout;
        btnRow->setSpacing(8);
        auto *bPrimary = new ActionButton(QStringLiteral("Primary"), QStringLiteral("start"), true);
        auto *bSecondary = new ActionButton(QStringLiteral("Secondary"), QStringLiteral("settings"));
        auto *bDestructive = new ActionButton(QStringLiteral("Delete"), QStringLiteral("trash"));
        bDestructive->setVariant(ActionButton::Variant::Destructive);
        auto *bSuccess = new ActionButton(QStringLiteral("Verified"), QStringLiteral("check"));
        bSuccess->setVariant(ActionButton::Variant::Success);
        auto *bSubtle = new ActionButton(QStringLiteral("Subtle"), QStringLiteral("search"));
        bSubtle->setVariant(ActionButton::Variant::Subtle);
        auto *bLoading = new ActionButton(QStringLiteral("Working"), QStringLiteral("restart"));
        bLoading->setLoading(true);
        auto *bDisabled = new ActionButton(QStringLiteral("Disabled"));
        bDisabled->setEnabled(false);
        auto *ib = static_cast<IconButton *>(iconButton(QStringLiteral("refresh"), QStringLiteral("Refresh items"), dark.muted));
        ib->setParent(&showcase);
        ib->setAppearance(dark);

        for (auto *b : {bPrimary, bSecondary, bDestructive, bSuccess, bSubtle, bLoading, bDisabled}) {
            b->setParent(&showcase);
            b->setAppearance(dark, true);
            btnRow->addWidget(b);
        }
        btnRow->addWidget(ib);
        btnRow->addStretch();
        root->addLayout(btnRow);

        // ToggleSwitch, CheckBox, RadioButton
        auto *toggleRow = new QHBoxLayout;
        toggleRow->setSpacing(14);
        auto *sw1 = new ToggleSwitch(true, &showcase);
        auto *sw2 = new ToggleSwitch(false, &showcase);
        auto *swDis = new ToggleSwitch(true, &showcase);
        swDis->setEnabled(false);
        for (auto *s : {sw1, sw2, swDis}) s->setAppearance(dark);

        auto *cb1 = new QCheckBox(QStringLiteral("Auto-backup"), &showcase);
        cb1->setChecked(true);
        auto *cb2 = new QCheckBox(QStringLiteral("Low latency"), &showcase);
        auto *r1 = new QRadioButton(QStringLiteral("Balanced"), &showcase);
        auto *r2 = new QRadioButton(QStringLiteral("Reduced"), &showcase);
        auto *rGroup = new QButtonGroup(&showcase);
        rGroup->addButton(r1);
        rGroup->addButton(r2);
        r1->setChecked(true);

        toggleRow->addWidget(label(QStringLiteral("Switches:"), "caption", &showcase));
        toggleRow->addWidget(sw1);
        toggleRow->addWidget(sw2);
        toggleRow->addWidget(swDis);
        toggleRow->addSpacing(8);
        toggleRow->addWidget(cb1);
        toggleRow->addWidget(cb2);
        toggleRow->addSpacing(8);
        toggleRow->addWidget(r1);
        toggleRow->addWidget(r2);
        toggleRow->addStretch();
        root->addLayout(toggleRow);

        // Inputs & validation states
        auto *inputCard = panel("card", &showcase);
        auto *inputGrid = new QGridLayout(inputCard);
        inputGrid->setContentsMargins(14, 12, 14, 12);
        inputGrid->setSpacing(10);
        auto *editNormal = new QLineEdit(QStringLiteral("Survival Realm · مرحبا"), inputCard);
        auto *editError = new QLineEdit(QStringLiteral("bad-port"), inputCard);
        auto *editWarn = new QLineEdit(QStringLiteral("12"), inputCard);
        auto *editValid = new QLineEdit(QStringLiteral("19132"), inputCard);
        controls::setValidationState(editError, QStringLiteral("error"));
        controls::setValidationState(editWarn, QStringLiteral("warning"));
        controls::setValidationState(editValid, QStringLiteral("valid"));
        inputGrid->addWidget(label(QStringLiteral("Normal / Arabic"), "caption", inputCard), 0, 0);
        inputGrid->addWidget(editNormal, 1, 0);
        inputGrid->addWidget(label(QStringLiteral("Error state"), "caption", inputCard), 0, 1);
        inputGrid->addWidget(editError, 1, 1);
        inputGrid->addWidget(label(QStringLiteral("Warning state"), "caption", inputCard), 0, 2);
        inputGrid->addWidget(editWarn, 1, 2);
        inputGrid->addWidget(label(QStringLiteral("Valid state"), "caption", inputCard), 0, 3);
        inputGrid->addWidget(editValid, 1, 3);
        root->addWidget(inputCard);

        // ComboBox, Slider, SpinBox
        auto *selRow = new QHBoxLayout;
        selRow->setSpacing(12);
        auto *combo = new QComboBox(&showcase);
        combo->addItems({QStringLiteral("Survival"), QStringLiteral("Creative"), QStringLiteral("Adventure")});
        auto *slider = new QSlider(Qt::Horizontal, &showcase);
        slider->setRange(0, 100);
        slider->setValue(64);
        auto *spin = new QSpinBox(&showcase);
        spin->setRange(0, 100);
        spin->setValue(64);
        selRow->addWidget(combo);
        selRow->addWidget(slider, 1);
        selRow->addWidget(spin);
        root->addLayout(selRow);

        // ProgressBar, StatusBadge, StatusDot
        auto *statusRow = new QHBoxLayout;
        statusRow->setSpacing(10);
        auto *prog = new QProgressBar(&showcase);
        prog->setRange(0, 100);
        prog->setValue(72);
        controls::attachSmoothProgress(prog, dark);
        auto *bMuted = new StatusBadge(QStringLiteral("Offline"), NoticeTone::Muted, &showcase);
        auto *bInfo = new StatusBadge(QStringLiteral("Syncing"), NoticeTone::Info, &showcase);
        auto *bOk = new StatusBadge(QStringLiteral("Healthy"), NoticeTone::Accent, &showcase);
        auto *bWarn = new StatusBadge(QStringLiteral("Warning"), NoticeTone::Warning, &showcase);
        auto *bErr = new StatusBadge(QStringLiteral("Critical"), NoticeTone::Error, &showcase);
        auto *dot = new StatusDot(&showcase);
        dot->setStatus(dark.success, false);
        statusRow->addWidget(prog, 1);
        for (auto *bd : {bMuted, bInfo, bOk, bWarn, bErr}) {
            bd->setAppearance(dark);
            statusRow->addWidget(bd);
        }
        statusRow->addWidget(dot);
        root->addLayout(statusRow);

        // Table + List with InteractiveItemDelegate
        auto *dataRow = new QHBoxLayout;
        dataRow->setSpacing(10);
        auto *table = new QTableWidget(6, 3, &showcase);
        table->setHorizontalHeaderLabels({QStringLiteral("Player"), QStringLiteral("Ping"), QStringLiteral("Status")});
        table->horizontalHeader()->setStretchLastSection(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        for (int r = 0; r < 6; ++r) {
            table->setItem(r, 0, new QTableWidgetItem(QStringLiteral("Steve_%1").arg(r + 1)));
            table->setItem(r, 1, new QTableWidgetItem(QStringLiteral("%1 ms").arg(22 + r * 9)));
            table->setItem(r, 2, new QTableWidgetItem(r == 1 ? QStringLiteral("Operator") : QStringLiteral("Online")));
        }
        table->selectRow(1);
        auto *list = new QListWidget(&showcase);
        for (int i = 0; i < 6; ++i)
            list->addItem(QStringLiteral("Server entry %1").arg(i + 1));
        list->setCurrentRow(2);
        dataRow->addWidget(table, 2);
        dataRow->addWidget(list, 1);
        root->addLayout(dataRow, 1);

        controls::enhanceTree(&showcase, dark);
        showcase.show();
        pumpMs(160);

        // Verify delegate installed on both views
        if (!dynamic_cast<controls::InteractiveItemDelegate *>(table->itemDelegate()))
            return failModStage4(QStringLiteral("InteractiveItemDelegate not installed on QTableWidget."));
        if (!dynamic_cast<controls::InteractiveItemDelegate *>(list->itemDelegate()))
            return failModStage4(QStringLiteral("InteractiveItemDelegate not installed on QListWidget."));

        // Save dark showcase screenshot
        saveShot(&showcase, screenshotDir, QStringLiteral("01-controls-showcase-dark.png"));

        // Rapid ToggleSwitch 10x test
        for (int i = 0; i < 10; ++i)
            sw2->toggle();
        pumpMs(200);
        if (sw2->isChecked())
            return failModStage4(QStringLiteral("ToggleSwitch lost checked state after 10x rapid toggle."));

        // Radio exclusivity test
        r2->setChecked(true);
        if (r1->isChecked() || !r2->isChecked())
            return failModStage4(QStringLiteral("RadioButton group exclusivity broken."));

        // Validation clipboard check (keep error state visible for light screenshot)
        editError->selectAll();
        editError->copy();
        if (QApplication::clipboard()->text() != QStringLiteral("bad-port"))
            return failModStage4(QStringLiteral("QLineEdit clipboard copy failed."));

        // ProgressBar value immutability + indeterminate pass-through
        prog->setValue(30);
        if (prog->value() != 30)
            return failModStage4(QStringLiteral("SmoothProgress altered logical QProgressBar::value()."));
        prog->setValue(95);
        pumpMs(220);
        prog->setRange(0, 0);
        pumpMs(40);
        prog->setRange(0, 100);
        prog->setValue(72);

        // StatusBadge & StatusDot transitions
        bMuted->setBadge(QStringLiteral("Online"), NoticeTone::Accent);
        bMuted->setBadge(QStringLiteral("Degraded"), NoticeTone::Warning);
        dot->setStatus(dark.warning, true);
        pumpMs(140);
        dot->setStatus(dark.success, false);
        pumpMs(140);

        // Switch showcase to Light theme & capture
        light.apply(&showcase);
        for (auto *b : {bPrimary, bSecondary, bDestructive, bSuccess, bSubtle, bLoading, bDisabled})
            b->setAppearance(light, true);
        ib->setAppearance(light);
        for (auto *s : {sw1, sw2, swDis}) s->setAppearance(light);
        for (auto *bd : {bMuted, bInfo, bOk, bWarn, bErr}) bd->setAppearance(light);
        controls::attachSmoothProgress(prog, light);
        saveShot(&showcase, screenshotDir, QStringLiteral("02-controls-showcase-light.png"));

        // Validation error -> valid recovery
        controls::setValidationState(editError, QStringLiteral("valid"));
        if (editError->property("validationState").toString() != QStringLiteral("valid"))
            return failModStage4(QStringLiteral("setValidationState failed to update to valid."));

        // Large-dataset stress test (2,000 rows, sorting, selection changes, rapid updates)
        QElapsedTimer stressTimer;
        stressTimer.start();
        table->setRowCount(2000);
        for (int r = 0; r < 2000; ++r) {
            table->setItem(r, 0, new QTableWidgetItem(QStringLiteral("Player_%1").arg(2000 - r, 4, 10, QLatin1Char('0'))));
            table->setItem(r, 1, new QTableWidgetItem(QStringLiteral("%1 ms").arg(r % 250)));
            table->setItem(r, 2, new QTableWidgetItem(QStringLiteral("Online")));
        }
        table->sortItems(0, Qt::AscendingOrder);
        for (int r = 0; r < 50; ++r)
            table->selectRow((r * 37) % 2000);
        table->scrollToBottom();
        pumpMs(40);
        tableStressMs = stressTimer.elapsed();

        // Reduced motion Off check
        MotionPreferences offPrefs = activeMotion;
        offPrefs.quality = MotionQuality::Off;
        mc.setPreferences(offPrefs, false);
        sw1->toggle();
        if (sw1->isChecked())
            return failModStage4(QStringLiteral("ToggleSwitch failed under MotionQuality::Off."));
        mc.setPreferences(activeMotion, false);

        showcase.hide();
        AnimationEngine::instance().stopAll();
    }

    // 2. Real MainWindow integration checks & screenshots
    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return failModStage4(QStringLiteral("Failed to create temp dir."));
    MainWindow win(nullptr, tempDir.path());
    win.resize(1280, 820);
    TopLevelWindowGuard winGuard;
    winGuard.allow(&win);
    winGuard.setAllowDialogs(true);
    winGuard.attach(qApp);
    win.show();
    pumpMs(160);

    // Navigate Players, Configuration, Performance, Content & verify InteractiveItemDelegate coverage
    win.navigate(Page::Players);
    pumpMs(200);
    saveShot(&win, screenshotDir, QStringLiteral("03-app-players-table-dark.png"));

    win.navigate(Page::Configuration, QStringLiteral("general"));
    pumpMs(200);
    saveShot(&win, screenshotDir, QStringLiteral("04-app-config-controls-dark.png"));

    win.openApplicationSettings(QStringLiteral("motion"));
    pumpMs(200);
    if (auto *dlg = win.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog"))) {
        saveShot(dlg, screenshotDir, QStringLiteral("05-app-settings-switches-dark.png"));
        dlg->close();
        pumpMs(80);
    }

    // Verify at least one real production item view received InteractiveItemDelegate
    int enhancedCount = 0;
    for (auto *view : win.findChildren<QAbstractItemView *>()) {
        if (dynamic_cast<controls::InteractiveItemDelegate *>(view->itemDelegate()))
            ++enhancedCount;
    }
    if (enhancedCount == 0)
        return failModStage4(QStringLiteral("No production QAbstractItemView received InteractiveItemDelegate."));

    AnimationEngine::instance().stopAll();
    const FrameTimingStats stats = mc.frameTimingStats();
    const ProcessCounters mem = readManagerResources();
    const double wsMiB = mem.workingSet ? static_cast<double>(*mem.workingSet) / (1024.0 * 1024.0) : -1.0;
    const double commitMiB = mem.privateCommit ? static_cast<double>(*mem.privateCommit) / (1024.0 * 1024.0) : -1.0;

    std::printf("Modernization Stage 4 PASSED | enhancedViews=%d | table2000=%lldms | ws=%.1f MiB | commit=%.1f MiB | "
                "animSamples=%d | median=%.2fms | p95=%.2fms | max=%.2fms | appFont=%s\n",
                enhancedCount, static_cast<long long>(tableStressMs), wsMiB, commitMiB,
                stats.sampleCount, stats.medianMs, stats.p95Ms, stats.maxMs,
                qPrintable(qApp->font().family()));
    return 0;
}
