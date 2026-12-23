#include "ui/MainWindow.hpp"
#include "ui/Language.hpp"
#include "ui/themes/TypographyManager.hpp"
#include "services/Diagnostics.hpp"
#include "services/WindowWatchdog.hpp"
#include "services/LeviLaminaPlan.hpp"
#include "services/LeviCatalogue.hpp"
#include <QTemporaryDir>
#include <cstdio>
#include "ui/pages/ReleaseInfo.hpp"

#include <QApplication>
#include <QFontDatabase>
#include <QDir>
#include <QSslSocket>
#include <QStyleFactory>
#include <QStandardPaths>
#include <cstring>

#ifdef ENDSTONE_SMOKE_TEST
int runPhase1SmokeTest(const QString &fixture);
int runPhase2Integration(const QString &fixture);
int runEndstoneIntegration(const QString &python, bool bundle, bool allowBedrock, const QString &bridgeDll, bool portable, bool optimizer);
int runPhase3Console(const QString &fixture, bool benchmark, bool monitoring);
int runPhase4Monitoring(const QString &fixture, bool soak, bool cadenceOnly);
int runPhase5Protocol();
int runPhase5PlayerModel();
int runPhase6Content();
int runPhase7Workspace();
int runPhase8Maintenance();
int runLiveDatabaseBackup(const QString &fixture);
int runPhase8Benchmark(int mebibytes);
int runPhase9Polish();
int runPhase9Audio();
int runPhase9Interaction(const QString &fixture, int seconds);
int runPhase10Marketplace(bool live);
int runPhase11ContentManagement();
int runPhase12Configuration();
int runPhase13SetupNetwork();
int runPhase14Performance();
int runPhase15CompanionLip();
int runPhase16CompatibilityBridge();
int runPhase17AdvancedManagement();
int runPhase18Stage1Fixes();
int runPhase19Stage2ContentRepair(const QString &screenshotDir = {});
int runPhase20Stage3Updates(const QStringList &arguments);
int runPhase21Stage4DesignMotion(const QStringList &arguments);
int runPhase22Stage5Redesign(const QStringList &arguments);
int runPhase23Stage6ReleaseCandidate(const QStringList &arguments);
int runPhase24ModernizationStage1(const QStringList &arguments);
int runPhase25ModernizationStage2(const QStringList &arguments);
int runPhase26ModernizationStage3(const QStringList &arguments);
int runPhase27ModernizationStage4(const QStringList &arguments);
int runPhase28ModernizationStage5(const QStringList &arguments);
int runPhase29ModernizationStage6(const QStringList &arguments);
int runPhase30ModernizationStage7(const QStringList &arguments);
int runStage61AddonActivation(const QString &bdsDir);
#ifdef Q_OS_WIN
int runLeviLaminaRuntimeFixture(const QString &tempRoot);
int runHeldSaveFixture(const QString &executable, const QString &directory);
int runBackupManagerCrashTest(const QString &fixture);
#endif
#endif

int main(int argc, char *argv[])
{
#ifdef Q_OS_LINUX
    if (argc > 1 && std::strcmp(argv[1], "--supervise-linux") == 0)
        return ProcessTree::superviseLinux(argc, argv);
#endif
    QApplication application(argc, argv);
    application.setOrganizationName(QStringLiteral("EndstoneManager"));
    application.setApplicationName(QStringLiteral("EndstoneManager"));
    application.setApplicationDisplayName(QStringLiteral("Endstone Manager"));
    application.setApplicationVersion(QStringLiteral(ENDSTONE_VERSION));
    application.setDesktopFileName(QStringLiteral("io.github.BuilderH7X.EndstoneManager"));
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_MEDIA_BACKEND")
        && QDir(application.applicationDirPath()).exists("multimedia/windowsmediaplugin.dll"))
        qputenv("QT_MEDIA_BACKEND", "windows");
#endif
    application.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    TypographyManager::instance().initialize();

#ifdef ENDSTONE_SMOKE_TEST
    const auto arguments = application.arguments();
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsSet("ENDSTONE_TEST_SCREENSHOTS") && application.platformName() == "offscreen") {
        const QDir fonts(qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts");
        for (const auto &file : {"segoeui.ttf", "segoeuib.ttf", "consola.ttf"})
            QFontDatabase::addApplicationFont(fonts.filePath(QString::fromLatin1(file)));
    }
    if (arguments.value(1) == "--levilamina-runtime-fixture") {
        if (arguments.value(3) != "--accept-minecraft-terms") return 1;
        return runLeviLaminaRuntimeFixture(arguments.value(2));
    }
    if (arguments.value(1) == "--levilamina-plan-test") {
        if (arguments.value(2).isEmpty()) return 1;
        const auto plan = previewLeviLaminaSetup(arguments.value(2));
        std::fprintf(stderr, "%s\n", qPrintable(plan.error.isEmpty() ? plan.packages.join('\n') : plan.error));
        return plan.error.isEmpty() ? 0 : 1;
    }
    if (arguments.value(1) == "--lip-changes-test") {
        const auto plan = previewLeviLaminaChanges(arguments.value(2), arguments.value(3), arguments.value(4));
        std::fprintf(stderr, "%s\n", qPrintable(plan.error.isEmpty() ? QString::fromUtf8(plan.bytes) : plan.error));
        return plan.error.isEmpty() ? 0 : 1;
    }
    if (arguments.value(1) == "--held-save-fixture")
        return runHeldSaveFixture(arguments.value(2), arguments.value(3));
    if (arguments.value(1) == "--backup-manager-crash-test")
        return runBackupManagerCrashTest(arguments.value(2));
#endif
    if (arguments.value(1) == "--smoke-test")
        return runPhase1SmokeTest(arguments.value(2));
    if (arguments.value(1) == "--process-test")
        return runPhase2Integration(arguments.value(2));
    if (arguments.value(1) == "--endstone-test")
        return runEndstoneIntegration(arguments.value(2), arguments.contains("--bundle"), arguments.contains("--bedrock"),
            arguments.contains("--bridge") ? arguments.value(arguments.indexOf("--bridge") + 1) : QString{},
            arguments.contains("--portable-setup"), arguments.contains("--optimizer"));
    if (arguments.value(1) == "--console-test")
        return runPhase3Console(arguments.value(2), arguments.contains("--benchmark"), arguments.contains("--monitoring"));
    if (arguments.value(1) == "--monitor-test")
        return runPhase4Monitoring(arguments.value(2), arguments.contains("--soak"), arguments.contains("--cadence"));
    if (arguments.value(1) == "--bridge-protocol")
        return runPhase5Protocol();
    if (arguments.value(1) == "--player-model")
        return runPhase5PlayerModel();
    if (arguments.value(1) == "--content-test")
        return runPhase6Content();
    if (arguments.value(1) == "--catalogue-test") {
        const QTemporaryDir cache;
        if (!cache.isValid()) return 1;
        const auto result = loadLeviCatalogue(cache.filePath("levimc.json"));
        QString error;
        const auto releases = leviCatalogueReleases("github.com/LiteLDev/LeviOptimize", "1.26.60.6", error);
        if (!result.error.isEmpty() || !error.isEmpty() || result.entries.isEmpty() || releases.isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(result.error + ' ' + error));
            return 1;
        }
        QUrl image;
        for (const auto &entry : result.entries) {
            if (entry.id.compare("github.com/CoralFans-Dev/CoralFans", Qt::CaseInsensitive) == 0) {
                image = entry.thumbnail;
                break;
            }
        }
        const auto thumbnailPath = cache.filePath("thumbnails");
        if (image.isEmpty() || !loadLeviThumbnail(image, thumbnailPath, true).isNull()
            || loadLeviThumbnail(image, thumbnailPath, false).isNull()
            || loadLeviThumbnail(image, thumbnailPath, true).isNull()
            || !clearLeviThumbnailCache(thumbnailPath) || !loadLeviThumbnail(image, thumbnailPath, true).isNull()) {
            std::fprintf(stderr, "Official LeviMC thumbnail download, offline reuse, or clear failed.\n");
            return 1;
        }
        std::fprintf(stderr, "Official LeviMC thumbnail downloaded, loaded offline, and cleared.\n");
        std::fprintf(stderr, "Official LeviMC catalogue: %lld Windows server entries; %lld matching LeviOptimize release rows.\n",
            static_cast<long long>(result.entries.size()), static_cast<long long>(releases.size()));
        return 0;
    }
    if (arguments.value(1) == "--workspace-test")
        return runPhase7Workspace();
    if (arguments.value(1) == "--maintenance-test")
        return runPhase8Maintenance();
    if (arguments.value(1) == "--live-database-test")
        return runLiveDatabaseBackup(arguments.value(2));
    if (arguments.value(1) == "--maintenance-benchmark")
        return runPhase8Benchmark(arguments.value(2) == "1024" ? 1024 : 100);
    if (arguments.value(1) == "--polish-test")
        return runPhase9Polish();
    if (arguments.value(1) == "--translation-test") {
        for (const auto &language : interfaceLanguages()) {
            InterfaceTranslator catalog(language.code);
            if (language.code == "en") {
                if (!catalog.isEmpty()) return 1;
                continue;
            }
            if (!application.installTranslator(&catalog)) return 1;
            const auto title = pageTitle(Page::Worlds);
            const auto settingsTitle = QCoreApplication::translate("QWidget", "Settings & Tools");
            if (title.isEmpty() || title == "Worlds & Backups"
                || settingsTitle.isEmpty() || settingsTitle == "Settings & Tools"
                || QCoreApplication::translate("Navigation", "Missing translation") != "Missing translation")
                return 1;
            application.removeTranslator(&catalog);
        }
        return 0;
    }
    if (arguments.value(1) == "--release-test")
        return QPixmap(":/branding/icon_master.png").size() == QSize(1024, 1024)
            && QSslSocket::supportsSsl()
            && newerRelease("0.9.0", "v1.0.0")
            && newerRelease("1.0.0-preview.10", "v1.0.0")
            && newerRelease("1.0.0-preview.9", "v1.0.0-preview.10")
            && !newerRelease("1.0.0", "v1.0.0-preview.10")
            && !newerRelease("1.0.0", "v2.1.0/../../file")
            && !newerRelease("1.0.0", "v2.1.0\n")
            && !newerRelease("1.0.0", "v1.0.0") ? 0 : 1;
    if (arguments.value(1) == "--audio-test")
        return runPhase9Audio();
    if (arguments.value(1) == "--polish-interaction")
        return runPhase9Interaction(arguments.value(2), qBound(2, arguments.value(3).toInt(), 14400));
    if (arguments.value(1) == "--marketplace-test")
        return runPhase10Marketplace(arguments.contains("--live"));
    if (arguments.value(1) == "--content-management-test")
        return runPhase11ContentManagement();
    if (arguments.value(1) == "--configuration-test")
        return runPhase12Configuration();
    if (arguments.value(1) == "--setup-network-test")
        return runPhase13SetupNetwork();
    if (arguments.value(1) == "--performance-test")
        return runPhase14Performance();
    if (arguments.value(1) == "--companion-lip-test")
        return runPhase15CompanionLip();
    if (arguments.value(1) == "--compatibility-bridge-test")
        return runPhase16CompatibilityBridge();
    if (arguments.value(1) == "--advanced-management-test")
        return runPhase17AdvancedManagement();
    if (arguments.value(1) == "--stage1-test")
        return runPhase18Stage1Fixes();
    if (arguments.value(1) == "--stage2-test") {
        const int ssIdx = arguments.indexOf(QStringLiteral("--stage2-screenshots"));
        return runPhase19Stage2ContentRepair(ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{});
    }
    if (arguments.value(1) == "--stage3-test")
        return runPhase20Stage3Updates(arguments);
    if (arguments.value(1) == "--stage4-test")
        return runPhase21Stage4DesignMotion(arguments);
    if (arguments.value(1) == "--stage5-test")
        return runPhase22Stage5Redesign(arguments);
    if (arguments.value(1) == "--stage6-test")
        return runPhase23Stage6ReleaseCandidate(arguments);
    if (arguments.value(1) == "--modernization-stage1-test")
        return runPhase24ModernizationStage1(arguments);
    if (arguments.value(1) == "--modernization-stage2-test")
        return runPhase25ModernizationStage2(arguments);
    if (arguments.value(1) == "--modernization-stage3-test")
        return runPhase26ModernizationStage3(arguments);
    if (arguments.value(1) == "--modernization-stage4-test")
        return runPhase27ModernizationStage4(arguments);
    if (arguments.value(1) == "--modernization-stage5-test")
        return runPhase28ModernizationStage5(arguments);
    if (arguments.value(1) == "--modernization-stage6-test")
        return runPhase29ModernizationStage6(arguments);
    if (arguments.value(1) == "--modernization-stage7-test")
        return runPhase30ModernizationStage7(arguments);
    if (arguments.value(1) == "--stage61-addon-activation")
        return runStage61AddonActivation(arguments.value(2));
#endif

    const QSettings settings;
    const auto language = settings.value("appearance/language", "en").toString();
    InterfaceTranslator catalog(language);
    if (!catalog.isEmpty()) {
        application.installTranslator(&catalog);
        if (language == "ar") application.setLayoutDirection(Qt::RightToLeft);
    }
    Diagnostics diagnostics(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("diagnostics"), {
        qBound(1, settings.value("diagnostics/fileMiB", 10).toInt(), 100) * 1024LL * 1024,
        qBound(1, settings.value("diagnostics/totalMiB", 100).toInt(), 1024) * 1024LL * 1024,
        settings.value("diagnostics/retentionDays", 14).toInt()
    });
    QIcon icon(":/branding/icon_32.png");
    icon.addFile(":/branding/icon_64.png");
    icon.addFile(":/branding/icon_128.png");
    icon.addFile(":/branding/icon_256.png");
    application.setWindowIcon(icon);
    MainWindow window;
    TopLevelWindowGuard windowGuard(&application);
    if (qEnvironmentVariableIsSet("ENDSTONE_WINDOW_DIAGNOSTICS")) {
        windowGuard.allow(&window);
        windowGuard.attach(&application);
    }
    window.show();
    if (!Diagnostics::safeMode())
        QTimer::singleShot(4000, &window, [&window] { window.runStartupUpdateFlow(); });
    return application.exec();
}
