#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QFontDatabase>
#include <QDir>
#include <QPainter>
#include <QSplashScreen>
#include <QStyleFactory>

#ifdef ENDSTONE_SMOKE_TEST
int runPhase1SmokeTest(const QString &fixture);
int runPhase2Integration(const QString &fixture);
int runEndstoneIntegration(const QString &python, bool bundle, bool allowBedrock, const QString &bridgeDll, bool portable);
int runPhase3Console(const QString &fixture, bool benchmark, bool monitoring);
int runPhase4Monitoring(const QString &fixture, bool soak);
int runPhase5Protocol();
int runPhase5PlayerModel();
int runPhase6Content();
int runPhase7Workspace();
int runPhase8Maintenance();
int runPhase8Benchmark(int mebibytes);
#endif

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    application.setOrganizationName(QStringLiteral("EndstoneManager"));
    application.setApplicationName(QStringLiteral("EndstoneManager"));
    application.setApplicationDisplayName(QStringLiteral("Endstone Manager"));
    application.setApplicationVersion(QStringLiteral(ENDSTONE_VERSION));
    application.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

#ifdef ENDSTONE_SMOKE_TEST
    const auto arguments = application.arguments();
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsSet("ENDSTONE_TEST_SCREENSHOTS") && application.platformName() == "offscreen") {
        const QDir fonts(qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts");
        for (const auto &file : {"segoeui.ttf", "segoeuib.ttf", "consola.ttf"})
            QFontDatabase::addApplicationFont(fonts.filePath(QString::fromLatin1(file)));
    }
#endif
    if (arguments.value(1) == "--smoke-test")
        return runPhase1SmokeTest(arguments.value(2));
    if (arguments.value(1) == "--process-test")
        return runPhase2Integration(arguments.value(2));
    if (arguments.value(1) == "--endstone-test")
        return runEndstoneIntegration(arguments.value(2), arguments.contains("--bundle"), arguments.contains("--bedrock"),
            arguments.contains("--bridge") ? arguments.value(arguments.indexOf("--bridge") + 1) : QString{},
            arguments.contains("--portable-setup"));
    if (arguments.value(1) == "--console-test")
        return runPhase3Console(arguments.value(2), arguments.contains("--benchmark"), arguments.contains("--monitoring"));
    if (arguments.value(1) == "--monitor-test")
        return runPhase4Monitoring(arguments.value(2), arguments.contains("--soak"));
    if (arguments.value(1) == "--bridge-protocol")
        return runPhase5Protocol();
    if (arguments.value(1) == "--player-model")
        return runPhase5PlayerModel();
    if (arguments.value(1) == "--content-test")
        return runPhase6Content();
    if (arguments.value(1) == "--workspace-test")
        return runPhase7Workspace();
    if (arguments.value(1) == "--maintenance-test")
        return runPhase8Maintenance();
    if (arguments.value(1) == "--maintenance-benchmark")
        return runPhase8Benchmark(arguments.value(2) == "1024" ? 1024 : 100);
#endif

    const QSettings settings;
    const bool artwork = settings.value("appearance/artwork", true).toBool()
        && !settings.value("appearance/lowResource", false).toBool();
    QPixmap startup(350, 145);
    startup.fill(QColor("#101a22"));
    QPainter painter(&startup);
    const QIcon icon(":/icons/app_logo.svg");
    icon.paint(&painter, QRect(31, 48, 50, 50));
    painter.setPen(QColor("#f1f5f9"));
    auto font = painter.font();
    font.setPixelSize(21);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(QRect(97, 44, 245, 36), Qt::AlignVCenter, QObject::tr("Endstone Manager"));
    font.setPixelSize(12);
    font.setBold(false);
    painter.setFont(font);
    painter.setPen(QColor("#9eadbc"));
    painter.drawText(QRect(98, 79, 220, 22), Qt::AlignVCenter, QStringLiteral("v" ENDSTONE_VERSION));
    painter.end();
    QSplashScreen splash(startup);
    if (artwork) splash.show();
    MainWindow window;
    window.show();
    if (artwork) splash.finish(&window);
    return application.exec();
}
