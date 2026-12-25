#include "content/CompatibilityEngine.hpp"
#include "content/ContentProviderBoundary.hpp"
#include "server/ServerDefinition.hpp"
#include "server/ServerManager.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/CompatibilityPage.hpp"
#include "ui/pages/ContentWorkspace.hpp"

#include <QApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>
#include <memory>

namespace {

int failStage8(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 8 test FAILED: %s\n", qPrintable(reason));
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

class TestOnlyProvider final : public content::provider::IContentProvider {
public:
    content::provider::ProviderMetadata metadata() const override
    {
        content::provider::ProviderMetadata m;
        m.id = QStringLiteral("test-boundary-provider");
        m.displayName = QStringLiteral("Test Boundary Provider");
        m.version = QStringLiteral("0.1.0");
        m.licenseNotice = QStringLiteral("Apache-2.0");
        m.capabilities = content::provider::ProviderCapability::Search
                       | content::provider::ProviderCapability::DirectDownload;
        return m;
    }

    void search(const content::provider::ContentQuery &,
                std::function<void(const content::provider::SearchOutcome &)> callback) override
    {
        if (callback) {
            content::provider::SearchOutcome out;
            out.error.code = content::provider::ProviderErrorCode::Offline;
            callback(out);
        }
    }

    void resolveDownload(const content::provider::ContentDescriptor &,
                         const QString &,
                         std::function<void(const content::provider::DownloadOutcome &)> callback) override
    {
        if (callback) {
            content::provider::DownloadOutcome out;
            out.error.code = content::provider::ProviderErrorCode::Unsupported;
            callback(out);
        }
    }

    void cancel() override {}
};

bool writeJsonFile(const QString &path, const QJsonObject &obj)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    return f.write(bytes) == bytes.size();
}

} // namespace

int runPhase31ModernizationStage8(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage8-mod-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    // 1. Legacy route migration redirects obsolete marketplace/catalogue routes safely to Content/plugins
    {
        QString sec;
        if (MainWindow::migrateLegacyPageName(QStringLiteral("marketplace"), &sec) != Page::Content || sec != QLatin1String("plugins"))
            return failStage8("Legacy 'marketplace' route did not migrate to Content/plugins.");
        if (MainWindow::migrateLegacyPageName(QStringLiteral("levicatalogue"), &sec) != Page::Content || sec != QLatin1String("plugins"))
            return failStage8("Legacy 'levicatalogue' route did not migrate to Content/plugins.");
        if (MainWindow::migrateLegacyPageName(QStringLiteral("catalogue"), &sec) != Page::Content || sec != QLatin1String("plugins"))
            return failStage8("Legacy 'catalogue' route did not migrate to Content/plugins.");
        if (MainWindow::migrateLegacyPageName(QStringLiteral("15"), &sec) != Page::Content || sec != QLatin1String("plugins"))
            return failStage8("Legacy page index 15 did not migrate to Content/plugins.");
    }

    // 2. Settings migration removes ONLY obsolete provider-only settings & preserves unrelated preferences
    {
        QTemporaryDir settingsTmp;
        if (!settingsTmp.isValid())
            return failStage8("Could not create temporary QSettings directory.");
        QSettings testSettings(settingsTmp.filePath("stage8.ini"), QSettings::IniFormat);
        testSettings.setValue(QStringLiteral("appearance/light"), true);
        testSettings.setValue(QStringLiteral("audio/master"), 72);
        testSettings.setValue(QStringLiteral("notifications/enabled"), false);
        testSettings.setValue(QStringLiteral("extensions/importCenter"), QStringLiteral("enabled"));
        testSettings.setValue(QStringLiteral("extensions/leviCatalogue"), QStringLiteral("enabled"));
        testSettings.setValue(QStringLiteral("extensions/registry/curseforge/enabled"), true);
        testSettings.setValue(QStringLiteral("extensions/registry/mcpedl/enabled"), true);
        testSettings.setValue(QStringLiteral("marketplace/auth/curseforgeKey"), QStringLiteral("fake-secret-value"));
        testSettings.setValue(QStringLiteral("marketplace/auth/playfabEntityToken"), QStringLiteral("fake-entity-token"));
        testSettings.setValue(QStringLiteral("marketplace/providers/curseforge/enabled"), true);
        testSettings.setValue(QStringLiteral("marketplace/offlineMode"), true);
        testSettings.setValue(QStringLiteral("ui/lastSection"), QStringLiteral("marketplace"));
        testSettings.sync();

        MainWindow::migrateObsoleteMarketplaceSettings(testSettings);
        testSettings.sync();

        if (testSettings.contains(QStringLiteral("marketplace/auth/curseforgeKey"))
            || testSettings.contains(QStringLiteral("marketplace/auth/playfabEntityToken"))
            || testSettings.contains(QStringLiteral("marketplace/providers/curseforge/enabled"))
            || testSettings.contains(QStringLiteral("marketplace/offlineMode"))
            || testSettings.contains(QStringLiteral("extensions/leviCatalogue"))
            || testSettings.contains(QStringLiteral("extensions/registry/curseforge/enabled"))
            || testSettings.contains(QStringLiteral("extensions/registry/mcpedl/enabled"))) {
            return failStage8("Obsolete marketplace/provider settings were not removed by migration.");
        }
        if (testSettings.value(QStringLiteral("ui/lastSection")).toString() != QLatin1String("plugins"))
            return failStage8("Legacy ui/lastSection=marketplace was not migrated to plugins.");
        if (!testSettings.value(QStringLiteral("appearance/light")).toBool()
            || testSettings.value(QStringLiteral("audio/master")).toInt() != 72
            || testSettings.value(QStringLiteral("notifications/enabled")).toBool()
            || testSettings.value(QStringLiteral("extensions/importCenter")).toString() != QLatin1String("enabled")) {
            return failStage8("Unrelated application settings were altered during marketplace settings migration.");
        }
    }

    // 3. Contributor integration boundary starts EMPTY and supports register/find/unregister cleanly
    {
        auto &reg = content::provider::ContentProviderRegistry::instance();
        reg.clear();
        if (!reg.providers().isEmpty())
            return failStage8("ContentProviderRegistry must ship with zero built-in providers.");
        reg.registerProvider(std::make_shared<TestOnlyProvider>());
        if (reg.providers().size() != 1 || !reg.find(QStringLiteral("test-boundary-provider")))
            return failStage8("ContentProviderRegistry failed to register/find a test provider.");
        if (!reg.unregisterProvider(QStringLiteral("test-boundary-provider")) || !reg.providers().isEmpty())
            return failStage8("ContentProviderRegistry failed to unregister test provider cleanly.");
    }

    // 4. ContentWorkspace has NO marketplace page/tab and preserves Plugins, Add-ons, Compatibility, Extensions
    {
        QSettings settings;
        const auto savedLight = settings.value(QStringLiteral("appearance/light"));
        const auto savedOnboarding = settings.value(QStringLiteral("onboarding/seen"));
        struct RestoreGuard {
            QSettings &s;
            QVariant light, onboarding;
            ~RestoreGuard() {
                if (light.isValid()) s.setValue(QStringLiteral("appearance/light"), light);
                else s.remove(QStringLiteral("appearance/light"));
                if (onboarding.isValid()) s.setValue(QStringLiteral("onboarding/seen"), onboarding);
                else s.remove(QStringLiteral("onboarding/seen"));
            }
        } guard{settings, savedLight, savedOnboarding};

        QTemporaryDir dataDir;
        if (!dataDir.isValid())
            return failStage8("Could not create temporary UI test directory.");
        const QString srvDir = dataDir.filePath("srv");
        writeJsonFile(srvDir + "/behavior_packs/sample_bp/manifest.json", QJsonObject{
            {QStringLiteral("format_version"), 2},
            {QStringLiteral("header"), QJsonObject{
                {QStringLiteral("name"), QStringLiteral("Local Sample BP")},
                {QStringLiteral("description"), QStringLiteral("Stage 8 local pack check")},
                {QStringLiteral("uuid"), QStringLiteral("12341234-1234-4234-8234-123412341234")},
                {QStringLiteral("version"), QJsonArray{1, 0, 0}},
                {QStringLiteral("min_engine_version"), QJsonArray{1, 21, 0}}
            }},
            {QStringLiteral("modules"), QJsonArray{QJsonObject{
                {QStringLiteral("type"), QStringLiteral("data")},
                {QStringLiteral("uuid"), QStringLiteral("12341234-1234-4234-8234-123412341235")},
                {QStringLiteral("version"), QJsonArray{1, 0, 0}}
            }}}
        });
        ServerDefinition def;
        def.id = QStringLiteral("s8-srv");
        def.name = QStringLiteral("Local Server");
        def.directory = srvDir;
        def.minecraft = QStringLiteral("1.21.50");
        def.endstone = QStringLiteral("0.5.7");
        writeJsonFile(dataDir.filePath("servers.json"), QJsonObject{
            {QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("activeServer"), def.id},
            {QStringLiteral("servers"), QJsonArray{def.toJson()}}
        });

        settings.setValue(QStringLiteral("appearance/light"), false);
        settings.setValue(QStringLiteral("onboarding/seen"), true);

        MainWindow window(nullptr, dataDir.path());
        window.resize(1320, 860);
        window.show();
        pumpMs(100);

        window.navigate(Page::Content, QStringLiteral("plugins"));
        pumpMs(140);
        if (window.findChild<QWidget *>(QStringLiteral("marketplacePage")))
            return failStage8("Removed marketplacePage still exists in ContentWorkspace.");
        auto *tabs = dynamic_cast<SectionTabs *>(window.findChild<QWidget *>(QStringLiteral("contentSectionTabs")));
        if (!tabs)
            return failStage8("contentSectionTabs missing from ContentWorkspace.");

        // Attempt legacy navigation into ContentWorkspace
        window.contentWorkspace_->openSection(QStringLiteral("marketplace"));
        if (window.contentWorkspace_->currentSection() != QLatin1String("plugins"))
            return failStage8("ContentWorkspace allowed opening removed 'marketplace' section.");

        saveShot(&window, screenshotDir, QStringLiteral("01-content-plugins-dark.png"));

        window.navigate(Page::Content, QStringLiteral("addons"));
        pumpMs(160);
        saveShot(&window, screenshotDir, QStringLiteral("02-content-addons-dark.png"));

        window.navigate(Page::Content, QStringLiteral("compatibility"));
        pumpMs(140);
        int scans = 0;
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(&window.contentWorkspace_->compatibilityService(),
                         &content::compat::CompatibilityService::scanFinished,
                         &loop, [&](const content::compat::CompatibilityReport &) {
                             ++scans;
                             loop.quit();
                         });
        timer.start(10000);
        window.contentWorkspace_->compatibilityPage()->startScan(true);
        loop.exec();
        if (scans != 1)
            return failStage8("Compatibility Engine failed to run independently without marketplace providers.");
        pumpMs(120);
        saveShot(&window, screenshotDir, QStringLiteral("03-content-compat-dark.png"));

        window.navigate(Page::Content, QStringLiteral("curseforge"));
        pumpMs(120);
        saveShot(&window, screenshotDir, QStringLiteral("04-content-curseforge-dark.png"));

        window.light_ = true;
        window.applyAppearance();
        window.navigate(Page::Content, QStringLiteral("plugins"));
        saveShot(&window, screenshotDir, QStringLiteral("05-content-light.png"));

        window.resize(940, 700);
        window.navigate(Page::Content, QStringLiteral("compatibility"));
        saveShot(&window, screenshotDir, QStringLiteral("06-content-narrow.png"));

        window.close();
    }

    std::fprintf(stdout, "[Stage 8] ALL Modernization Stage 8 removal & boundary tests PASSED.\n");
    return 0;
}
