#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QStyleFactory>

#ifdef ENDSTONE_SMOKE_TEST
int runPhase1SmokeTest();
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
    if (application.arguments().contains(QStringLiteral("--smoke-test")))
        return runPhase1SmokeTest();
#endif

    MainWindow window;
    window.show();
    return application.exec();
}
