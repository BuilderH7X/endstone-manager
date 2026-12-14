#include "ui/MainWindow.hpp"

#include <QComboBox>
#include <QApplication>
#include <QDialog>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <cstdio>

namespace {
bool waitFor(const std::function<bool()> &condition)
{
    const QDeadlineTimer timeout(6000);
    while (!condition() && !timeout.hasExpired()) {
        QEventLoop loop;
        QTimer::singleShot(16, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return condition();
}

int fail(const char *message)
{
    std::fprintf(stderr, "Phase 1 smoke test: %s\n", message);
    return 1;
}
}

int runPhase1SmokeTest(const QString &fixture)
{
    const QTemporaryDir location;
    if (!location.isValid())
        return fail("settings directory unavailable");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, location.path());
    const QDir screenshots(qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS"));
    const bool capture = qEnvironmentVariableIsSet("ENDSTONE_TEST_SCREENSHOTS");

    if (!fixture.isEmpty()) {
        const auto serverPath = location.filePath("Smoke server");
        QDir().mkpath(serverPath);
        ServerManager manager(location.filePath("registry"));
        ServerDefinition server;
        server.name = "Smoke server";
        server.directory = serverPath;
        server.executable = QFileInfo(fixture).absoluteFilePath();
        server.port = 43700;
        server.ipv6Port = 43701;
        if (!manager.store(server).isEmpty())
            return fail("could not create test server");
    }
    {
        MainWindow window(nullptr, location.filePath("registry"));
        window.show();
        auto *stack = window.findChild<QStackedWidget *>("pageStack");
        auto *sidebar = window.findChild<QWidget *>("sidebar");
        auto *toggle = window.findChild<QToolButton *>("sidebarToggle");
        auto *status = window.findChild<QLabel *>("dashboardStatus");
        if (!stack || !sidebar || !toggle || !status || status->text() != "Offline")
            return fail("initial dashboard is missing");
        if (capture && !window.grab().save(screenshots.filePath("dashboard-dark.png")))
            return fail("dark screenshot failed");

        const int expanded = sidebar->width();
        toggle->click();
        if (!waitFor([=] { return sidebar->width() == 62; }))
            return fail("animated collapse did not finish");
        toggle->click();
        if (!waitFor([=] { return sidebar->width() == expanded; }))
            return fail("animated expansion did not finish");

        window.findChild<QToolButton *>("serversNav")->click();
        const auto testWizard = [&](const char *action, const QString &path) {
            auto *launch = window.findChild<QPushButton *>(action);
            if (!launch)
                return false;
            launch->click();
            auto *dialog = window.findChild<QDialog *>();
            if (!dialog || !dialog->isVisible())
                return false;
            if (QString::fromLatin1(action) == "createServer") {
                auto *quick = dialog->findChild<QPushButton *>("wizardQuickInstall");
                if (!quick || !quick->isVisible() || quick->text() != "Download and set up")
                    return false;
            }
            if (capture) {
                auto *directory = dialog->findChild<QLineEdit *>("wizardDirectory");
                if (!directory) return false;
                directory->setText("D:/Bedrock/Harbor Workshop");
                QApplication::processEvents();
                if (!dialog->grab().save(screenshots.filePath(QString::fromLatin1(action) + ".png")))
                    return false;
            }
            auto *next = dialog->findChild<QPushButton *>("wizardNext");
            dialog->findChild<QLineEdit *>("wizardName")->setText(QFileInfo(path).fileName());
            dialog->findChild<QLineEdit *>("wizardDirectory")->setText(path);
            next->click();
            dialog->findChild<QComboBox *>("wizardMethod")->setCurrentIndex(2);
            dialog->findChild<QLineEdit *>("wizardExecutable")->setText(QFileInfo(fixture).absoluteFilePath());
            dialog->findChild<QPlainTextEdit *>("wizardArguments")->setPlainText("ui-test");
            next->click();
            next->click();
            if (next->text() != "Return to servers")
                return false;
            next->click();
            return waitFor([&] { return !window.findChild<QDialog *>(); });
        };
        const auto created = location.filePath("Created through wizard");
        if (!testWizard("createServer", created) || !QFileInfo(QDir(created).filePath("server.properties")).isFile())
            return fail("creation wizard did not prepare and register a server");
        const auto imported = location.filePath("Imported through wizard");
        QDir().mkpath(imported);
        const ServerProperties original{{"server-port", "43730"}, {"server-portv6", "43731"}, {"unknown-key", "original"}};
        if (!writeServerProperties(imported, original).isEmpty() || !testWizard("importServer", imported)
            || readServerProperties(imported) != original)
            return fail("import wizard modified the original configuration");

        for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
            auto *button = window.findChild<QToolButton *>(pageIcon(static_cast<Page>(i)) + "Nav");
            if (!button)
                return fail("navigation button is missing");
            if (!button->isVisible()) continue;
            button->click();
            if (!button->isChecked() || stack->currentWidget()->property("pageIndex").toInt() != i)
                return fail("navigation and page stack are out of sync");
        }

        auto *extensions = window.findChild<QToolButton *>("extensionsNav");
        if (!extensions) return fail("Extensions navigation entry is missing");
        extensions->click();
        const auto background = stack->grab().toImage();
        if (background.isNull()
            || background.pixelColor(background.width() / 2, background.height() * 9 / 10) != Theme::make(false).background)
            return fail("Extensions repaint did not preserve the themed page background");
        if (capture) {
            const auto *transition = window.findChild<QWidget *>("pageTransition");
            if (!transition) return fail("page transition widget is missing");
            window.findChild<QToolButton *>("performanceNav")->click();
            auto *optimization = window.findChild<QPushButton *>("openOptimizationCenter");
            if (!optimization) return fail("Optimization Center entry is missing");
            optimization->click();
            if (!waitFor([&] { return stack->currentWidget()->property("pageIndex").toInt() == static_cast<int>(Page::Optimization)
                && stack->currentWidget()->findChild<QPlainTextEdit *>("optimizationAdvisorReport") && !transition->isVisible(); })
                || !window.grab().save(screenshots.filePath("surprise-optimization-center.png")))
                return fail("could not capture the Optimization Center");
            window.findChild<QToolButton *>("extensionsNav")->click();
            if (!waitFor([&] { return !transition->isVisible(); })
                || !window.grab().save(screenshots.filePath("surprise-extensions.png")))
                return fail("could not capture Extensions");
        }
        window.findChild<QToolButton *>("settingsNav")->click();
        auto *theme = window.findChild<QComboBox *>("themeOptions");
        auto *motion = window.findChild<QComboBox *>("motionOptions");
        if (!theme || !motion)
            return fail("appearance settings are missing");
        theme->setCurrentIndex(1);
        motion->setCurrentIndex(1);
        toggle->click();
        if (sidebar->width() != 62)
            return fail("reduced motion still animates the sidebar");
        toggle->click();

        window.findChild<QToolButton *>("dashboardNav")->click();
        if (capture && !window.grab().save(screenshots.filePath("dashboard-light.png")))
            return fail("light screenshot failed");
        auto *stop = window.findChild<QPushButton *>("stopServer");
        auto *start = window.findChild<QPushButton *>("startServer");
        auto *restart = window.findChild<QPushButton *>("restartServer");
        auto *force = window.findChild<QPushButton *>("forceStopServer");
        if (!stop || !start || !restart || !force)
            return fail("server controls are missing");
        if (fixture.isEmpty())
            return fail("test process missing");
        start->click();
        if (status->text() != "Starting" || !waitFor([=] { return status->text() == "Online"; }))
            return fail("start did not transition to online");
        if (capture && !window.grab().save(screenshots.filePath("phase7-online-fixture.png")))
            return fail("online fixture screenshot failed");
        restart->click();
        if (status->text() != "Restarting" || !waitFor([=] { return stop->isEnabled() && status->text() == "Online"; })) {
            std::fprintf(stderr, "State at restart check: %s (%s)\n",
                         qPrintable(status->text()), qPrintable(status->toolTip()));
            return fail("restart did not complete the stop/start cycle");
        }

        window.findChild<QToolButton *>("consoleNav")->click();
        auto *command = stack->currentWidget()->findChild<QLineEdit *>("consoleCommand");
        auto *output = stack->currentWidget()->findChild<QListView *>("consoleOutput");
        if (!command || !output)
            return fail("console input or output is missing");
        command->setText("say phase one");
        stack->currentWidget()->findChild<QToolButton *>("sendButton")->click();
        if (!waitFor([=] {
            for (int i = 0; i < output->model()->rowCount(); ++i)
                if (output->model()->index(i, 0).data().toString().contains("received: say phase one")) return true;
            return false;
        }))
            return fail("server command did not reach the console");

        window.findChild<QToolButton *>("dashboardNav")->click();
        force->click();
        auto *cancel = window.findChild<QPushButton *>("cancelForceStop");
        if (!cancel || !cancel->isVisible())
            return fail("force stop did not ask for confirmation");
        cancel->click();
        if (!stop->isEnabled())
            return fail("cancelling force stop changed server state");
        force->click();
        bool clickedConfirmation = false;
        const auto confirmations = window.findChildren<QPushButton *>("confirmForceStop");
        for (auto *button : confirmations) {
            if (button->isVisible()) {
                button->click();
                clickedConfirmation = true;
                break;
            }
        }
        if (!clickedConfirmation || !waitFor([=] { return start->isEnabled(); }))
            return fail("confirming force stop did not stop the server");
        start->click();
        if (!waitFor([=] { return status->text() == "Online"; }))
            return fail("could not start server before closing");
        window.close();
        if (!window.isVisible())
            return fail("window closed before confirming shutdown");
        for (auto *button : window.findChildren<QPushButton *>("confirmForceStop"))
            if (button->isVisible())
                button->click();
        if (!waitFor([&] { return !window.isVisible(); }))
            return fail("stop all and exit did not wait for shutdown");
    }

    MainWindow reopened(nullptr, location.filePath("registry"));
    if (reopened.palette().color(QPalette::Window) != Theme::make(true).background)
        return fail("theme preference was not persisted");
    reopened.show();
    auto *sidebar = reopened.findChild<QWidget *>("sidebar");
    reopened.findChild<QToolButton *>("sidebarToggle")->click();
    if (sidebar->width() != 62)
        return fail("reduced-motion preference was not persisted");
    return 0;
}
