#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QStyleFactory>

#ifdef ENDSTONE_SMOKE_TEST
int runPhase1SmokeTest(const QString &fixture);
int runPhase2Integration(const QString &fixture);
int runEndstoneIntegration(const QString &python, bool bundle, bool allowBedrock, const QString &bridgeDll);
int runPhase3Console(const QString &fixture, bool benchmark, bool monitoring);
int runPhase4Monitoring(const QString &fixture, bool soak);
int runPhase5Protocol();
int runPhase5PlayerModel();
int runPhase6Content();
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
    if (arguments.value(1) == "--smoke-test")
        return runPhase1SmokeTest(arguments.value(2));
    if (arguments.value(1) == "--process-test")
        return runPhase2Integration(arguments.value(2));
    if (arguments.value(1) == "--endstone-test")
        return runEndstoneIntegration(arguments.value(2), arguments.contains("--bundle"), arguments.contains("--bedrock"),
            arguments.contains("--bridge") ? arguments.value(arguments.indexOf("--bridge") + 1) : QString{});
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
#endif

    MainWindow window;
    window.show();
    return application.exec();
}
