#include "ui/MainWindow.hpp"

#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <cstdio>

namespace {
bool waitFor(const std::function<bool()> &condition)
{
    const QDeadlineTimer timeout(3000);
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

int runPhase1SmokeTest()
{
    const QTemporaryDir location;
    if (!location.isValid())
        return fail("settings directory unavailable");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, location.path());
    const QDir screenshots(qEnvironmentVariable("ENDSTONE_TEST_SCREENSHOTS"));
    const bool capture = qEnvironmentVariableIsSet("ENDSTONE_TEST_SCREENSHOTS");

    {
        MainWindow window;
        window.show();
        auto *stack = window.findChild<QStackedWidget *>("pageStack");
        auto *sidebar = window.findChild<QWidget *>("sidebar");
        auto *toggle = window.findChild<QToolButton *>("sidebarToggle");
        auto *status = window.findChild<QLabel *>("dashboardStatus");
        if (!stack || !sidebar || !toggle || !status || status->text() != "Online")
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

        for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
            auto *button = window.findChild<QToolButton *>(pageIcon(static_cast<Page>(i)) + "Nav");
            if (!button)
                return fail("navigation button is missing");
            button->click();
            if (!button->isChecked() || stack->currentWidget()->property("pageIndex").toInt() != i)
                return fail("navigation and page stack are out of sync");
        }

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
        stop->click();
        if (status->text() != "Stopping" || !waitFor([=] { return start->isEnabled(); }))
            return fail("stop did not transition to offline");
        start->click();
        if (status->text() != "Starting" || !waitFor([=] { return stop->isEnabled(); }))
            return fail("start did not transition to online");
        restart->click();
        if (status->text() != "Stopping" || !waitFor([=] { return stop->isEnabled(); }))
            return fail("restart did not complete the stop/start cycle");

        window.findChild<QToolButton *>("consoleNav")->click();
        auto *command = stack->currentWidget()->findChild<QLineEdit *>("consoleCommand");
        auto *output = stack->currentWidget()->findChild<QPlainTextEdit *>("consoleOutput");
        if (!command || !output)
            return fail("console input or output is missing");
        command->setText("say phase one");
        stack->currentWidget()->findChild<QToolButton *>("sendButton")->click();
        if (!output->toPlainText().contains("say phase one"))
            return fail("demo command did not reach the console");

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
        if (!clickedConfirmation || !start->isEnabled())
            return fail("confirming force stop did not stop the demo");
    }

    MainWindow reopened;
    if (reopened.palette().color(QPalette::Window) != Theme::make(true).background)
        return fail("theme preference was not persisted");
    reopened.show();
    auto *sidebar = reopened.findChild<QWidget *>("sidebar");
    reopened.findChild<QToolButton *>("sidebarToggle")->click();
    if (sidebar->width() != 62)
        return fail("reduced-motion preference was not persisted");
    return 0;
}
