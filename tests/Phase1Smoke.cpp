#include "ui/MainWindow.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ContentPage.hpp"
#include "ui/pages/MarketplacePage.hpp"

#include <QAction>
#include <QComboBox>
#include <QApplication>
#include <QDialog>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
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
        auto *indicator = window.findChild<QWidget *>("sidebarSelectionIndicator");
        auto *dashboard = window.findChild<QToolButton *>("dashboardNav");
        auto *toggle = window.findChild<QToolButton *>("sidebarToggle");
        auto *status = window.findChild<QLabel *>("dashboardStatus");
        if (!stack || !sidebar || !toggle || !status || status->text() != "Offline")
            return fail("initial dashboard is missing");
        const auto highlightsDashboard = [=] {
            return indicator && dashboard && indicator->isVisible()
                && indicator->geometry() == dashboard->geometry();
        };
        if (!waitFor(highlightsDashboard))
            return fail("the initial sidebar highlight must be on Dashboard");
        auto *navigationLayout = dashboard->parentWidget()->layout();
        const auto margins = navigationLayout->contentsMargins();
        navigationLayout->setContentsMargins(margins.left(), margins.top() + 10, margins.right(), margins.bottom());
        navigationLayout->activate();
        if (!waitFor(highlightsDashboard))
            return fail("the sidebar highlight did not follow Dashboard after the layout moved");
        navigationLayout->setContentsMargins(margins);
        navigationLayout->activate();
        if (capture && !window.grab().save(screenshots.filePath("dashboard-dark.png")))
            return fail("dark screenshot failed");

        const int expanded = sidebar->width();
        toggle->click();
        if (!waitFor([=] { return sidebar->width() == 62; }))
            return fail("animated collapse did not finish");
        if (!waitFor(highlightsDashboard))
            return fail("the sidebar highlight did not follow Dashboard after collapse");
        if (window.findChild<QToolButton *>("serversNav")->toolTip().isEmpty())
            return fail("compact sidebar buttons are missing tooltips");
        if (!QSettings().value("sidebar/compact", false).toBool())
            return fail("compact sidebar state was not persisted");
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-sidebar-compact.png")))
            return fail("compact sidebar screenshot failed");
        toggle->click();
        if (!waitFor([=] { return sidebar->width() == expanded; }))
            return fail("animated expansion did not finish");
        if (!waitFor(highlightsDashboard))
            return fail("the sidebar highlight did not follow Dashboard after expansion");

        // Verify responsive collapse on narrow resize without clobbering persisted preference
        window.resize(980, 720);
        if (!waitFor([=] { return sidebar->width() == 62; }))
            return fail("responsive narrow collapse did not trigger");
        window.resize(1320, 900);
        if (!waitFor([=] { return sidebar->width() == expanded; }))
            return fail("responsive wide restore did not trigger");

        // Verify legacy settings migration helper
        QString migratedSection;
        if (MainWindow::migrateLegacyPageName("plugins", &migratedSection) != Page::Content || migratedSection != "plugins")
            return fail("legacy plugins page migration failed");
        if (MainWindow::migrateLegacyPageName("optimization", &migratedSection) != Page::Performance || migratedSection != "optimization")
            return fail("legacy optimization page migration failed");
        if (MainWindow::migrateLegacyPageName("gamerules", &migratedSection) != Page::Configuration || migratedSection != "gamerules")
            return fail("legacy gamerules page migration failed");
        if (MainWindow::migrateLegacyPageName("backups", &migratedSection) != Page::Worlds || migratedSection != "backups")
            return fail("legacy backups page migration failed");
        if (MainWindow::migrateLegacyPageName("files", &migratedSection) != Page::Configuration || migratedSection != "advanced")
            return fail("legacy files page migration failed");
        if (MainWindow::migrateLegacyPageName("9", &migratedSection) != Page::Configuration)
            return fail("legacy numeric page migration failed");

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
                if (QString::fromLatin1(action) == "createServer"
                    && !dialog->grab().save(screenshots.filePath("v1.2.0-wizard-dark.png")))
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

        static_assert(static_cast<int>(Page::Count) == 8, "Eight primary sidebar destinations required.");
        for (const auto *obsolete : {"filesNav", "settingsNav", "pluginsNav", "addonsNav", "backupsNav",
                                      "schedulerNav", "extensionsNav", "downloadNav", "catalogueNav",
                                      "optimizationNav", "gamerulesNav"}) {
            if (window.findChild<QToolButton *>(QString::fromLatin1(obsolete)))
                return fail("obsolete standalone sidebar destination still exists");
        }
        for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
            auto *button = window.findChild<QToolButton *>(pageIcon(static_cast<Page>(i)) + "Nav");
            if (!button || !button->isVisible())
                return fail("primary navigation button is missing");
            button->click();
            if (!button->isChecked() || stack->currentWidget()->property("pageIndex").toInt() != i)
                return fail("navigation and page stack are out of sync");
        }

        // Verify unified workspaces and contextual dialogs
        const auto *transition = window.findChild<QWidget *>("pageTransition");
        if (!transition) return fail("page transition widget is missing");
        const auto settleTransition = [&] {
            waitFor([&] { return !transition->isVisible(); });
            QEventLoop pause;
            QTimer::singleShot(220, &pause, &QEventLoop::quit);
            pause.exec();
        };

        window.findChild<QToolButton *>("contentNav")->click();
        settleTransition();
        const auto background = stack->grab().toImage();
        if (background.isNull()
            || background.pixelColor(background.width() / 2, background.height() * 9 / 10) != Theme::make(false).background)
            return fail("Content repaint did not preserve the themed page background");
        auto *contentTabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("contentSectionTabs"));
        if (!contentTabs) return fail("Content section tabs missing");
        const auto shortSettle = [] {
            QEventLoop pause;
            QTimer::singleShot(90, &pause, &QEventLoop::quit);
            pause.exec();
            QApplication::processEvents();
        };
        contentTabs->setCurrentId("addons", true);
        if (auto *addonsPage = dynamic_cast<ContentPage *>(window.findChild<QWidget *>("addonsContentPage"))) {
            addonsPage->renderSyntheticInventoryForTesting(4);
            shortSettle();
            if (capture && !window.grab().save(screenshots.filePath("v1.2.0-addons-cards-dark.png")))
                return fail("could not capture Add-ons cards dark screenshot");
        }
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-content-workspace.png")))
            return fail("could not capture Content workspace");
        contentTabs->setCurrentId("plugins", true);
        if (auto *pluginsPage = dynamic_cast<ContentPage *>(window.findChild<QWidget *>("pluginsContentPage"))) {
            pluginsPage->renderSyntheticInventoryForTesting(4);
            shortSettle();
            if (capture && !window.grab().save(screenshots.filePath("v1.2.0-plugins-cards-dark.png")))
                return fail("could not capture Plugins cards dark screenshot");
            for (auto *btn : pluginsPage->findChildren<QPushButton *>()) {
                if (btn->text() == "View Details") {
                    btn->click();
                    break;
                }
            }
            shortSettle();
            if (capture && pluginsPage->inDetailView() && !window.grab().save(screenshots.filePath("v1.2.0-content-detail-dark.png")))
                return fail("could not capture Content detail screenshot");
            if (auto *back = pluginsPage->findChild<QPushButton *>("pluginsDetailBack"))
                back->click();
        }

        contentTabs->setCurrentId("marketplace", true);
        if (auto *mp = window.findChild<QWidget *>("marketplacePage")) {
            auto *mpPage = static_cast<MarketplacePage *>(mp);
            marketplace::MarketplaceListing demo1;
            demo1.provider = marketplace::ProviderId::GitHubReleases;
            demo1.id = "github.com/BuilderH7X/endstone-optimizer";
            demo1.title = "Endstone Optimizer";
            demo1.author = "BuilderH7X";
            demo1.summary = "Native performance tuning, pack optimizer and async world preparation addon suite.";
            demo1.fullDescription = demo1.summary + "\n\nSupports Endstone 0.11.x server runtime profiling.";
            demo1.license = "Apache-2.0";
            demo1.kind = marketplace::ContentKind::UtilityTool;
            demo1.loaderRequirement = "endstone";
            demo1.platforms = {"any"};
            demo1.supportedBedrockVersions = {"1.26.70"};
            marketplace::MarketplaceRelease r1;
            r1.id = "v1.0.0";
            r1.version = "v1.0.0";
            r1.fileName = "endstone-optimizer-1.0.0.zip";
            r1.downloadMode = marketplace::DownloadMode::DirectDownload;
            r1.downloadUrl = QUrl("https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/optimizer.zip");
            demo1.releases.append(r1);

            marketplace::MarketplaceListing demo2;
            demo2.provider = marketplace::ProviderId::LeviMc;
            demo2.id = "github.com/LiteLDev/LeviOptimize";
            demo2.title = "LeviOptimize";
            demo2.author = "LiteLDev";
            demo2.summary = "Native LeviLamina performance enhancement mod via official Lip package registry.";
            demo2.kind = marketplace::ContentKind::LeviLaminaMod;
            demo2.loaderRequirement = "levilamina";
            demo2.platforms = {"win-x64"};
            demo2.supportedBedrockVersions = {"1.26.60.6"};
            marketplace::MarketplaceRelease r2;
            r2.id = "0.18.0";
            r2.version = "0.18.0";
            r2.downloadMode = marketplace::DownloadMode::LipPlanOnly;
            demo2.releases.append(r2);

            marketplace::MarketplaceListing demo3;
            demo3.provider = marketplace::ProviderId::CurseForge;
            demo3.id = "cf-bedrock-pack";
            demo3.title = "Vibrant Survival Add-on";
            demo3.author = "BedrockCreators";
            demo3.summary = "Server-side survival progression behavior & resource pack for Bedrock Dedicated Server.";
            demo3.kind = marketplace::ContentKind::Addon;
            demo3.loaderRequirement = "bedrock";
            demo3.platforms = {"any"};
            demo3.supportedBedrockVersions = {"1.26.70"};
            demo3.downloadCount = 12850;
            marketplace::MarketplaceRelease r3;
            r3.id = "1.4.2";
            r3.version = "1.4.2.mcaddon";
            r3.downloadMode = marketplace::DownloadMode::ExternalBrowserOnly;
            demo3.releases.append(r3);

            mpPage->service().setListingsForTesting(marketplace::ProviderId::GitHubReleases, {demo1},
                {marketplace::ProviderId::GitHubReleases, "github", "GitHub Releases", marketplace::ProviderStatus::Ready, {}, QDateTime::currentDateTimeUtc(), false, false, 1});
            mpPage->service().setListingsForTesting(marketplace::ProviderId::LeviMc, {demo2},
                {marketplace::ProviderId::LeviMc, "levimc", "LeviMC Catalogue", marketplace::ProviderStatus::Ready, {}, QDateTime::currentDateTimeUtc(), false, false, 1});
            mpPage->service().setListingsForTesting(marketplace::ProviderId::CurseForge, {demo3},
                {marketplace::ProviderId::CurseForge, "curseforge", "CurseForge (Bedrock)", marketplace::ProviderStatus::Ready, {}, QDateTime::currentDateTimeUtc(), false, false, 1});
            mpPage->setOfflineModeForTesting(true);
            mpPage->service().cancelAll();
            mpPage->renderSeededForTesting();
            settleTransition();
            if (capture && !window.grab().save(screenshots.filePath("v1.2.0-marketplace-dark.png")))
                return fail("could not capture Marketplace dark screenshot");
            if (auto *firstView = mp->findChild<QPushButton *>()) {
                for (auto *btn : mp->findChildren<QPushButton *>()) {
                    if (btn->text() == "View Details") {
                        btn->click();
                        break;
                    }
                }
                settleTransition();
                if (capture && mpPage->inDetailView() && !window.grab().save(screenshots.filePath("v1.2.0-marketplace-detail.png")))
                    return fail("could not capture Marketplace detail screenshot");
                if (auto *back = mp->findChild<QPushButton *>("marketplaceDetailBack"))
                    back->click();
            }
        }

        window.findChild<QToolButton *>("performanceNav")->click();
        settleTransition();
        auto *perfTabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("performanceSectionTabs"));
        if (!perfTabs) return fail("Performance section tabs missing");
        if (capture) {
            perfTabs->setCurrentId("overview", true);
            settleTransition();
            if (!window.grab().save(screenshots.filePath("v1.2.0-perf-overview-dark.png")))
                return fail("could not capture Performance Overview dark screenshot");
            perfTabs->setCurrentId("multicore", true);
            settleTransition();
            if (!window.grab().save(screenshots.filePath("v1.2.0-perf-multicore-dark.png")))
                return fail("could not capture Performance Multicore dark screenshot");
            perfTabs->setCurrentId("benchmarks", true);
            settleTransition();
            if (!window.grab().save(screenshots.filePath("v1.2.0-perf-benchmarks-dark.png")))
                return fail("could not capture Performance Benchmarks dark screenshot");
        }
        perfTabs->setCurrentId("metrics", true);
        settleTransition();
        auto *optimization = window.findChild<QPushButton *>("openOptimizationCenter");
        if (!optimization) return fail("Optimization Center entry is missing");
        optimization->click();
        if (!waitFor([&] { return perfTabs->currentId() == "optimization"
            && stack->currentWidget()->findChild<QPlainTextEdit *>("optimizationAdvisorReport"); }))
            return fail("Optimization section inside Performance did not open");
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-performance-workspace.png")))
            return fail("could not capture Performance workspace");

        window.findChild<QToolButton *>("configurationNav")->click();
        settleTransition();
        auto *configTabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("configurationSectionTabs"));
        if (!configTabs) return fail("Configuration section tabs missing");
        auto *advFilesBtn = window.findChild<QPushButton *>("openAdvancedFilesButton");
        if (!advFilesBtn) return fail("Contextual advanced file browser button is missing");
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-configuration-workspace.png")))
            return fail("could not capture Configuration workspace");
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-config-general-dark.png")))
            return fail("could not capture Configuration General dark screenshot");
        configTabs->setCurrentId("network", true);
        settleTransition();
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-config-network-dark.png")))
            return fail("could not capture Configuration Network dark screenshot");
        if (capture) {
            if (auto *docBtn = window.findChild<QPushButton *>("configOpenNetworkDoctorButton")) {
                QTimer::singleShot(120, &window, [&] {
                    if (auto *nd = window.findChild<QDialog *>("networkDoctorDialog")) {
                        nd->grab().save(screenshots.filePath("v1.2.0-network-doctor-dark.png"));
                        nd->reject();
                    }
                });
                docBtn->click();
            }
        }
        configTabs->setCurrentId("advanced", true);
        settleTransition();
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-config-advanced-dark.png")))
            return fail("could not capture Configuration Advanced dark screenshot");
        configTabs->setCurrentId("general", true);
        settleTransition();
        advFilesBtn->click();
        auto *filesDialog = window.findChild<QDialog *>("advancedFilesDialog");
        if (!filesDialog || !waitFor([=] { return filesDialog->isVisible(); }))
            return fail("Contextual advanced file browser dialog did not open");
        filesDialog->close();
        waitFor([&] { return !window.findChild<QDialog *>("advancedFilesDialog"); });

        window.findChild<QToolButton *>("worldsNav")->click();
        settleTransition();
        auto *worldsTabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("worldsSectionTabs"));
        if (!worldsTabs) return fail("Worlds section tabs missing");
        worldsTabs->setCurrentId("backups", true);
        if (capture && !window.grab().save(screenshots.filePath("v1.2.0-worlds-workspace.png")))
            return fail("could not capture Worlds & Backups workspace");

        // Open compact Settings & Tools menu -> Application Settings dialog
        auto *settingsBtn = window.findChild<QPushButton *>("sidebarSettingsButton");
        if (!settingsBtn) return fail("compact bottom Settings & Tools button is missing");
        settingsBtn->click();
        auto *settingsMenu = window.findChild<QMenu *>("appSettingsMenu");
        auto *openPrefs = window.findChild<QAction *>("openApplicationSettingsAction");
        if (!settingsMenu || !openPrefs) return fail("Settings & Tools menu or Application Settings action is missing");
        openPrefs->trigger();
        settingsMenu->close();
        auto *settingsDialog = window.findChild<QDialog *>("applicationSettingsDialog");
        if (!settingsDialog || !waitFor([=] { return settingsDialog->isVisible(); }))
            return fail("Application Settings dialog did not open");
        if (capture && !settingsDialog->grab().save(screenshots.filePath("v1.2.0-settings-dialog.png")))
            return fail("could not capture Settings dialog");
        auto *theme = settingsDialog->findChild<QComboBox *>("themeOptions");
        auto *motion = settingsDialog->findChild<QComboBox *>("motionOptions");
        if (!theme || !motion)
            return fail("appearance settings are missing");
        theme->setCurrentIndex(1);
        motion->setCurrentIndex(1);
        settingsDialog->close();
        waitFor([&] { return !window.findChild<QDialog *>("applicationSettingsDialog"); });
        toggle->click();
        if (sidebar->width() != 62)
            return fail("reduced motion still animates the sidebar");
        toggle->click();

        if (capture) {
            window.findChild<QToolButton *>("configurationNav")->click();
            QApplication::processEvents();
            if (!window.grab().save(screenshots.filePath("v1.2.0-config-general-light.png")))
                return fail("could not capture Configuration General light screenshot");
            if (auto *cfgTabsLight = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("configurationSectionTabs"))) {
                cfgTabsLight->setCurrentId("network", true);
                QApplication::processEvents();
                if (auto *docBtn = window.findChild<QPushButton *>("configOpenNetworkDoctorButton")) {
                    QTimer::singleShot(120, &window, [&] {
                        if (auto *nd = window.findChild<QDialog *>("networkDoctorDialog")) {
                            nd->grab().save(screenshots.filePath("v1.2.0-network-doctor-light.png"));
                            nd->reject();
                        }
                    });
                    docBtn->click();
                }
                cfgTabsLight->setCurrentId("general", true);
            }
            window.findChild<QToolButton *>("contentNav")->click();
            contentTabs->setCurrentId("addons", true);
            QApplication::processEvents();
            if (!window.grab().save(screenshots.filePath("v1.2.0-addons-cards-light.png")))
                return fail("could not capture Add-ons cards light screenshot");
            contentTabs->setCurrentId("marketplace", true);
            QApplication::processEvents();
            if (!window.grab().save(screenshots.filePath("v1.2.0-marketplace-light.png")))
                return fail("could not capture Marketplace light screenshot");
            window.findChild<QToolButton *>("performanceNav")->click();
            QApplication::processEvents();
            if (auto *perfTabsLight = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>("performanceSectionTabs"))) {
                perfTabsLight->setCurrentId("overview", true);
                QApplication::processEvents();
                if (!window.grab().save(screenshots.filePath("v1.2.0-perf-overview-light.png")))
                    return fail("could not capture Performance Overview light screenshot");
                perfTabsLight->setCurrentId("metrics", true);
            }
        }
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

    // Verify Arabic RTL layout direction handling on MainWindow & Sidebar
    reopened.setLayoutDirection(Qt::RightToLeft);
    reopened.findChild<QToolButton *>("sidebarToggle")->click();
    reopened.findChild<QToolButton *>("contentNav")->click();
    QApplication::processEvents();
    if (reopened.layoutDirection() != Qt::RightToLeft || sidebar->layoutDirection() != Qt::RightToLeft)
        return fail("RTL layout direction did not propagate to sidebar");
    if (capture && !reopened.grab().save(screenshots.filePath("v1.2.0-rtl-arabic.png")))
        return fail("RTL screenshot failed");
    if (auto *rtlTabs = dynamic_cast<SectionTabs *>(reopened.findChild<QWidget *>("contentSectionTabs"))) {
        rtlTabs->setCurrentId("addons", true);
        if (auto *rtlAddons = dynamic_cast<ContentPage *>(reopened.findChild<QWidget *>("addonsContentPage"))) {
            rtlAddons->renderSyntheticInventoryForTesting(4);
            QEventLoop pause;
            QTimer::singleShot(90, &pause, &QEventLoop::quit);
            pause.exec();
            QApplication::processEvents();
            if (capture && !reopened.grab().save(screenshots.filePath("v1.2.0-addons-cards-rtl.png")))
                return fail("Add-ons cards RTL screenshot failed");
        }
        rtlTabs->setCurrentId("marketplace", true);
        if (auto *rtlMp = dynamic_cast<MarketplacePage *>(reopened.findChild<QWidget *>("marketplacePage"))) {
            rtlMp->setOfflineModeForTesting(true);
            waitFor([rtlMp] { return !rtlMp->busy(); });
        }
        {
            QEventLoop loop;
            QTimer::singleShot(60, &loop, &QEventLoop::quit);
            loop.exec();
        }
        QApplication::processEvents();
        if (capture && !reopened.grab().save(screenshots.filePath("v1.2.0-marketplace-rtl.png")))
            return fail("Marketplace RTL screenshot failed");
    }
    reopened.findChild<QToolButton *>("configurationNav")->click();
    QApplication::processEvents();
    if (capture && !reopened.grab().save(screenshots.filePath("v1.2.0-config-general-rtl.png")))
        return fail("Configuration General RTL screenshot failed");
    return 0;
}
