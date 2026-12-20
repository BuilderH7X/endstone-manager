#include "content/Backups.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "marketplace/MarketplaceSecurity.hpp"
#include "server/ServerManager.hpp"
#include "server/ServerProcess.hpp"
#include "services/ReleaseNotesSanitizer.hpp"
#include "services/RuntimeUpdater.hpp"
#include "services/SelfUpdater.hpp"
#include "services/UpdateEngine.hpp"
#include "services/UpdateRegistry.hpp"
#include "services/WindowWatchdog.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/UpdatesPage.hpp"
#include "ui/pages/WhatsNewDialog.hpp"
#include "ui/themes/Theme.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QMainWindow>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <algorithm>
#include <cstring>
#include <random>
#include <QMetaObject>
#include <QPushButton>
#include <QProgressBar>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QtCore/qglobal.h>
#include <cstdio>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {

int failS3(const QString &msg)
{
    std::fprintf(stderr, "Stage 3 Updates test failed: %s\n", qPrintable(msg));
    return 1;
}

template <class Pred>
bool waitForS3(Pred pred, int timeoutMs = 15000)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < timeoutMs) {
        if (pred())
            return true;
        QApplication::processEvents(QEventLoop::AllEvents, 25);
    }
    return pred();
}

class UpdateFixtureReply final : public QNetworkReply {
public:
    UpdateFixtureReply(const QNetworkRequest &request, QByteArray bytes, bool interrupted, bool hold, QObject *parent)
        : QNetworkReply(parent), bytes_(std::move(bytes)), interrupted_(interrupted), hold_(hold)
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        timer_.setInterval(8);
        connect(&timer_, &QTimer::timeout, this, [this] {
            available_ = qMin(offset_ + 16384, bytes_.size());
            emit readyRead();
            if (isFinished()) return;
            if (interrupted_ && offset_ < bytes_.size())
                complete(QNetworkReply::RemoteHostClosedError);
            else if (offset_ == bytes_.size())
                complete(QNetworkReply::NoError);
            else if (hold_)
                timer_.stop();
        });
        timer_.start();
    }
    void abort() override { complete(QNetworkReply::OperationCanceledError); }
    qint64 bytesAvailable() const override { return available_ - offset_ + QIODevice::bytesAvailable(); }

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const qsizetype size = qMin<qint64>(maxSize, available_ - offset_);
        if (size > 0)
            std::memcpy(data, bytes_.constData() + offset_, size);
        offset_ += size;
        return size > 0 ? size : (isFinished() ? -1 : 0);
    }

private:
    void complete(NetworkError error)
    {
        if (isFinished()) return;
        timer_.stop();
        if (error != QNetworkReply::NoError)
            setError(error, QStringLiteral("Fixture transfer stopped"));
        setFinished(true);
        emit finished();
    }

    QByteArray bytes_;
    qsizetype offset_ = 0, available_ = 0;
    bool interrupted_;
    bool hold_;
    QTimer timer_;
};

class UpdateFixtureNetwork final : public QNetworkAccessManager {
public:
    QByteArray manifest, package;
    bool interrupt = false;
    bool hold = false;
    int downloads = 0;

protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        const bool checksum = request.url().fileName() == QStringLiteral("SHA256SUMS");
        if (!checksum) ++downloads;
        return new UpdateFixtureReply(request, checksum ? manifest : package, !checksum && interrupt, !checksum && hold, this);
    }
};

QString verifyUpdateTransfer(const QString &folder)
{
    using namespace updates;
    const QDir source(folder);
    if (!QDir().mkpath(folder))
        return QStringLiteral("Could not prepare update fixture folder");
    ManagerReleaseInfo release;
    release.version = "1.3.2";
    release.tagName = "v1.3.2";
    const QString base = QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.2/");
    release.sha256SumsUrl = QUrl(base + "SHA256SUMS");
#ifdef Q_OS_WIN
    const auto mode = InstallMode::WindowsPortable;
    auto &asset = release.windowsPortable;
    asset.name = "EndstoneManager-1.3.2-Windows-x64-Portable.zip";
    const auto bin = QStringLiteral("EndstoneManager.exe");
#else
    const auto mode = InstallMode::LinuxPortable;
    auto &asset = release.linuxTarball;
    asset.name = "EndstoneManager-1.3.2-Linux-x86_64.tar.gz";
    const auto bin = QStringLiteral("EndstoneManager");
#endif
    QByteArray payload(128 * 1024, Qt::Uninitialized);
    std::mt19937 rng(42);
    std::ranges::generate(payload, [&] { return char(rng()); });
    if (!content::saveBytes(source.filePath(bin), payload))
        return QStringLiteral("Could not write update payload fixture");
    const auto archive = source.filePath(asset.name);
#ifdef Q_OS_WIN
    if (const auto error = content::writeZip(archive, folder, {bin}); !error.isEmpty())
        return error;
#else
    if (!content::saveBytes(source.filePath("launch.sh"), "#!/bin/sh\nexit 0\n"))
        return QStringLiteral("Could not write launch fixture");
    QProcess tar;
    tar.start(QStringLiteral("tar"), {"-czf", archive, "-C", folder, bin, "launch.sh"});
    if (!tar.waitForFinished(10000) || tar.exitCode() != 0)
        return QStringLiteral("Could not create Linux update fixture");
#endif
    asset.downloadUrl = QUrl(base + asset.name);
    asset.sizeBytes = QFileInfo(archive).size();
    const auto sha = content::sha256File(archive);
    asset.sha256 = QByteArray::fromHex(sha);
    UpdateFixtureNetwork network;
    network.manifest = sha + "  " + asset.name.toUtf8() + '\n';
    network.package = content::boundedRead(archive, 1024 * 1024);
    SelfUpdateController controller(nullptr, &network);
    int finished = 0, phaseCount = 0;
    bool cancel = true, ok = false, measured = false;
    QString path;
    QObject::connect(&controller, &SelfUpdateController::downloadPhaseChanged, &controller, [&](auto) { ++phaseCount; });
    QObject::connect(&controller, &SelfUpdateController::downloadProgress, &controller, [&](qint64 received, qint64 total) {
        measured |= received > 0 && received < total && total == asset.sizeBytes;
        if (cancel) controller.cancelDownload();
    });
    QObject::connect(&controller, &SelfUpdateController::stageCompleted, &controller,
        [&](bool success, const QString &staged, const QString &) {
            ++finished;
            path = staged;
            ok = success;
        });
    controller.downloadAndStage(release, asset, mode);
    controller.downloadAndStage(release, asset, mode);
    if (!waitForS3([&] { return finished == 1; }) || ok || !measured || network.downloads != 1 || !path.isEmpty())
        return QStringLiteral("Cancelled transfer did not report real progress or allowed a duplicate download");

    cancel = false;
    network.interrupt = true;
    controller.downloadAndStage(release, asset, mode);
    if (!waitForS3([&] { return finished == 2; }) || ok || !path.isEmpty())
        return QStringLiteral("Interrupted transfer incorrectly staged an update");

    network.interrupt = false;
    controller.downloadAndStage(release, asset, mode);
    if (!waitForS3([&] { return finished == 3; }) || !ok || phaseCount != 7 || content::sha256File(path) != sha)
        return QStringLiteral("Retry did not stream, verify and stage the correct update");
    const auto stagedPath = path;
    controller.clearStagedPackage();
    if (QFileInfo::exists(stagedPath))
        return QStringLiteral("Clearing the verified package left a stale file");
    return {};
}

int visibleTopLevelWin32Count()
{
#ifdef Q_OS_WIN
    struct Ctx {
        DWORD pid = 0;
        int visible = 0;
    } ctx{GetCurrentProcessId(), 0};
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto *c = reinterpret_cast<Ctx *>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == c->pid && IsWindowVisible(hwnd))
            ++c->visible;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.visible;
#else
    return 1;
#endif
}

int processRssMiB()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        return static_cast<int>(pmc.WorkingSetSize / (1024 * 1024));
#endif
    return 0;
}

} // namespace

int runPhase20Stage3Updates(const QStringList &arguments)
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid())
        return failS3("Could not allocate temporary test directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.filePath("ini"));
    qputenv("ENDSTONE_SKIP_STARTUP_UPDATES", "1");

    if (const auto err = verifyUpdateTransfer(temp.filePath("transfer-fixture")); !err.isEmpty())
        return failS3(err);

    QString fixturePath;
    QString updaterPath;
    QString screenshotDir;
    bool liveMode = false;
    for (int i = 2; i < arguments.size(); ++i) {
        const QString &a = arguments.at(i);
        if (a == QStringLiteral("--stage3-live")) {
            liveMode = true;
        } else if (a == QStringLiteral("--stage3-screenshots") && i + 1 < arguments.size()) {
            screenshotDir = arguments.at(++i);
        } else if (fixturePath.isEmpty() && QFileInfo::exists(a)) {
            fixturePath = a;
        } else if (updaterPath.isEmpty() && QFileInfo::exists(a)) {
            updaterPath = a;
        }
    }
    if (updaterPath.isEmpty()) {
        const QString sibling = QDir(QCoreApplication::applicationDirPath())
#ifdef Q_OS_WIN
            .filePath(QStringLiteral("EndstoneManagerUpdater.exe"));
#else
            .filePath(QStringLiteral("EndstoneManagerUpdater"));
#endif
        if (QFileInfo::exists(sibling))
            updaterPath = sibling;
    }

    // -------------------------------------------------------------------------
    // 1. Version comparison & normalization across SemVer, Bedrock, LeviLamina, PEP 440
    // -------------------------------------------------------------------------
    if (updates::compareVersions("1.2.0", "1.3.0") >= 0)
        return failS3("1.2.0 should be older than 1.3.0");
    if (updates::compareVersions("v1.3.0-preview.1", "v1.3.0") >= 0)
        return failS3("prerelease 1.3.0-preview.1 must sort older than final 1.3.0");
    if (updates::compareVersions("0.11.17rc1", "0.11.17") >= 0)
        return failS3("PEP 440 rc1 must sort older than final 0.11.17");
    if (updates::compareVersions("26.70", "1.26.70.3") >= 0)
        return failS3("Bedrock 26.70 (1.26.70.0) should sort older than 1.26.70.3");
    if (updates::compareVersions("1.26.70.3", "1.26.71.1") >= 0)
        return failS3("BDS 1.26.70.3 must sort older than 1.26.71.1");
    if (updates::compareVersions("26.60.14", "26.60.15") >= 0)
        return failS3("LeviLamina 26.60.14 must sort older than 26.60.15");

    // -------------------------------------------------------------------------
    // 2. Upstream release parsing + Stable vs Preview channel + Unknown/Offline semantics
    // -------------------------------------------------------------------------
    const QByteArray sampleManagerJson = R"JSON([
      {"tag_name":"v1.3.0-preview.2","name":"Endstone Manager 1.3.0 Preview 2","prerelease":true,"draft":false,
       "published_at":"2026-12-16T10:00:00Z","html_url":"https://github.com/BuilderH7X/endstone-manager/releases/tag/v1.3.0-preview.2",
       "body":"## Highlights\n- Dedicated Settings -> Updates tab\n- Preview channel support\n<script>alert(1)</script>[bad](javascript:alert(2))",
       "assets":[
         {"name":"EndstoneManager-1.3.0-preview.2-Windows-x64-Portable.zip","size":1234,"browser_download_url":"https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0-preview.2/EndstoneManager-1.3.0-preview.2-Windows-x64-Portable.zip","digest":"sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
         {"name":"EndstoneManager-1.3.0-preview.2-Linux-x86_64.tar.gz","size":1234,"browser_download_url":"https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0-preview.2/EndstoneManager-1.3.0-preview.2-Linux-x86_64.tar.gz","digest":"sha256:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"}
       ]},
      {"tag_name":"v1.3.0","name":"Endstone Manager v1.3.0 — The Experience Update","prerelease":false,"draft":false,
       "published_at":"2026-12-16T12:00:00Z","html_url":"https://github.com/BuilderH7X/endstone-manager/releases/tag/v1.3.0",
       "body":"# Endstone Manager v1.3.0\n## Highlights\n- Unified Updates Center inside Settings\n- One-click verified runtime backups\n## Bug Fixes\n- Fixed flashing navigation window",
       "assets":[
         {"name":"SHA256SUMS","size":128,"browser_download_url":"https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/SHA256SUMS"},
         {"name":"EndstoneManager-1.3.0-Windows-x64-Setup.exe","size":4096,"browser_download_url":"https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-1.3.0-Windows-x64-Setup.exe","digest":"sha256:cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"},
         {"name":"EndstoneManager-1.3.0-Windows-x64-Portable.zip","size":4096,"browser_download_url":"https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-1.3.0-Windows-x64-Portable.zip","digest":"sha256:dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd"},
         {"name":"EndstoneManager-1.3.0-Linux-x86_64.tar.gz","size":4096,"browser_download_url":"https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-1.3.0-Linux-x86_64.tar.gz","digest":"sha256:eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"},
         {"name":"EndstoneManager-Bridge-Endstone-0.11.17-Linux-x86_64.tar.gz","size":512,"browser_download_url":"https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-Bridge-Endstone-0.11.17-Linux-x86_64.tar.gz"}
       ]},
      {"tag_name":"v1.2.0","name":"Endstone Manager v1.2.0 — The Simplicity Update","prerelease":false,"draft":false,
       "published_at":"2026-12-15T07:07:33Z","html_url":"https://github.com/BuilderH7X/endstone-manager/releases/tag/v1.2.0",
       "body":"- Consolidated 8-tab navigation\n- Native marketplace storefront",
       "assets":[]},
      {"tag_name":"v1.1.0","name":"Endstone Manager v1.1.0 — The Surprise Update","prerelease":false,"draft":false,
       "published_at":"2026-12-14T11:29:08Z","html_url":"https://github.com/BuilderH7X/endstone-manager/releases/tag/v1.1.0",
       "body":"- Live telemetry & Performance Center",
       "assets":[]}
    ])JSON";
    QString assetError;
    const auto releases = updates::parseManagerReleasesJson(sampleManagerJson, assetError);
    const auto *stable = updates::selectTargetManagerRelease(releases, "1.2.0", updates::UpdateChannel::Stable);
    if (!assetError.isEmpty() || !stable
        || !updates::managerUpdateAsset(*stable, updates::InstallMode::LinuxPortable)
        || !updates::managerUpdateAsset(*stable, updates::InstallMode::WindowsPortable)
        || !updates::managerUpdateAsset(*stable, updates::InstallMode::WindowsInstaller)
        || updates::managerUpdateAsset(*stable, updates::InstallMode::LinuxSystemManaged)
        || stable->linuxTarball.sizeBytes != 4096 || stable->linuxBridge.sizeBytes != 512)
        return failS3("Installer selection confused the Linux companion with the application or chose the wrong install mode.");
    if (updates::updateDiskSpaceAvailable(0, 4096)
        || updates::updateDiskSpaceAvailable(128 * 1024 * 1024, 4096)
        || !updates::updateDiskSpaceAvailable(256 * 1024 * 1024, 4096))
        return failS3("Manager update space gate must reject unavailable or insufficient storage.");

    const QByteArray sampleEndstoneJson = R"([
      {"tag_name":"v0.11.17","prerelease":false,"draft":false,"published_at":"2026-12-13T02:00:58Z",
       "html_url":"https://github.com/EndstoneMC/endstone/releases/tag/v0.11.17",
       "body":"Added support for BDS version 1.26.70\n- Stability fixes",
       "assets":[
         {"name":"endstone-0.11.17-windows-x86_64.zip","size":21322798,"browser_download_url":"https://github.com/EndstoneMC/endstone/releases/download/v0.11.17/endstone-0.11.17-windows-x86_64.zip","digest":"sha256:1111111111111111111111111111111111111111111111111111111111111111"},
         {"name":"endstone-0.11.17-linux-x86_64.zip","size":51546434,"browser_download_url":"https://github.com/EndstoneMC/endstone/releases/download/v0.11.17/endstone-0.11.17-linux-x86_64.zip","digest":"sha256:2222222222222222222222222222222222222222222222222222222222222222"}
       ]}
    ])";
    const QByteArray sampleBdsJson = R"({
      "result":{"links":[
        {"downloadType":"serverBedrockWindows","downloadUrl":"https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-1.26.71.1.zip"},
        {"downloadType":"serverBedrockLinux","downloadUrl":"https://www.minecraft.net/bedrockdedicatedserver/bin-linux/bedrock-server-1.26.71.1.zip"},
        {"downloadType":"serverBedrockPreviewWindows","downloadUrl":"https://www.minecraft.net/bedrockdedicatedserver/bin-win-preview/bedrock-server-1.27.0.22.zip"},
        {"downloadType":"serverBedrockPreviewLinux","downloadUrl":"https://www.minecraft.net/bedrockdedicatedserver/bin-linux-preview/bedrock-server-1.27.0.22.zip"}
      ]}
    })";
    const QByteArray sampleLeviJson = R"([
      {"tag_name":"v26.60.14","prerelease":false,"draft":false,"published_at":"2026-12-07T15:34:58Z",
       "html_url":"https://github.com/LiteLDev/LeviLamina/releases/tag/v26.60.14",
       "body":"BDS version 1.26.60 support",
       "assets":[{"name":"levilamina-v26.60.14-server-release-windows-x64.zip","size":12328554,"browser_download_url":"https://github.com/LiteLDev/LeviLamina/releases/download/v26.60.14/levilamina-v26.60.14-server-release-windows-x64.zip"}]}
    ])";
    const QByteArray sampleOptimizerJson = R"([
      {"tag_name":"v1.0.0","prerelease":false,"draft":false,"published_at":"2026-12-13T22:05:42Z",
       "html_url":"https://github.com/BuilderH7X/endstone-optimizer/releases/tag/v1.0.0",
       "body":"Endstone Optimizer v1.0.0",
       "assets":[
         {"name":"endstone-optimizer-v1.0.0-windows-x64.zip","size":692365,"browser_download_url":"https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/endstone-optimizer-v1.0.0-windows-x64.zip"},
         {"name":"endstone-optimizer-v1.0.0-linux-x86-64.zip","size":1044266,"browser_download_url":"https://github.com/BuilderH7X/endstone-optimizer/releases/download/v1.0.0/endstone-optimizer-v1.0.0-linux-x86-64.zip"}
       ]}
    ])";

    QString pErr;
    const auto mgrParsed = updates::parseManagerReleasesJson(sampleManagerJson, pErr);
    if (!pErr.isEmpty() || mgrParsed.size() != 4)
        return failS3("Manager releases JSON parsing failed");
    const auto *stableOnly = updates::selectTargetManagerRelease(mgrParsed, "1.3.0-preview.1", updates::UpdateChannel::Stable);
    if (!stableOnly || stableOnly->version != QStringLiteral("1.3.0"))
        return failS3("Stable channel must pick 1.3.0 over 1.3.0-preview.2");
    if (updates::selectTargetManagerRelease(mgrParsed, "1.3.0", updates::UpdateChannel::Stable) != nullptr)
        return failS3("Up-to-date stable install should not select an update");

    const auto skipped = updates::releasesBetween("1.1.0", "1.3.0", mgrParsed, false);
    if (skipped.size() != 2)
        return failS3("releasesBetween(1.1.0 -> 1.3.0) should return 1.2.0 and 1.3.0");

    // Verify Markdown sanitizer removes script/js URIs while keeping allowlisted links
    const QString &san = mgrParsed.at(1).sanitizedNotes;
    if (san.contains("script", Qt::CaseInsensitive) || san.contains("javascript:", Qt::CaseInsensitive))
        return failS3("Sanitizer failed to strip script/javascript URI from release notes");
    if (!updates::isAllowedReleaseLink(QUrl("https://github.com/BuilderH7X/endstone-manager/releases/tag/v1.3.0"))
        || updates::isAllowedReleaseLink(QUrl("file:///C:/Windows/System32/calc.exe"))
        || updates::isAllowedReleaseLink(QUrl("javascript:alert(1)"))) {
        return failS3("Release link allowlist policy violated");
    }

    // Check PyPI parser
    const QByteArray samplePypi = R"({"info":{"version":"0.11.17"},"releases":{"0.11.17":[
        {"filename":"endstone-0.11.17-cp313-cp313-win_amd64.whl","size":21442101,"url":"https://files.pythonhosted.org/endstone-0.11.17-cp313-cp313-win_amd64.whl","digests":{"sha256":"9999999999999999999999999999999999999999999999999999999999999999"},"upload_time_iso_8601":"2026-12-13T02:00:00Z"},
        {"filename":"endstone-0.11.17-cp313-cp313-manylinux_2_31_x86_64.whl","size":51973973,"url":"https://files.pythonhosted.org/endstone-0.11.17-cp313-cp313-manylinux_2_31_x86_64.whl","digests":{"sha256":"8888888888888888888888888888888888888888888888888888888888888888"},"upload_time_iso_8601":"2026-12-13T02:00:00Z"}
    ]}})";
    const auto pypiParsed = updates::parseEndstonePypiJson(samplePypi, pErr);
    if (!pErr.isEmpty() || pypiParsed.isEmpty() || pypiParsed.first().version != "0.11.17")
        return failS3("PyPI endstone parser failed");

    // -------------------------------------------------------------------------
    // 3. Mocked Async UpdateEngine + Unknown/Offline + Compatibility Resolver
    // -------------------------------------------------------------------------
    updates::UpdateEngine engine(temp.filePath("u-cache"));
    ServerDefinition curSrv;
    curSrv.id = "srv-cur";
    curSrv.name = "Current Server";
    curSrv.directory = temp.filePath("srv-cur");
    curSrv.endstone = "0.11.17";
    curSrv.minecraft = "1.26.70.3";
    QDir().mkpath(curSrv.directory);

    // Before checkAll: remote entries must be VersionUnknown, NEVER UpToDate
    const auto preEntries = engine.entriesForServer(curSrv, updates::UpdateChannel::Stable);
    if (preEntries.isEmpty() || preEntries.first().status != UpdateStatus::VersionUnknown)
        return failS3("Unchecked Manager entry must report VersionUnknown, not UpToDate");

    engine.setHttpTransport([&](const marketplace::HttpRequest &req, QObject *, marketplace::HttpCallback cb) {
        marketplace::HttpResponse r;
        r.statusCode = 200;
        r.finalUrl = req.url;
        const QString u = req.url.toString();
        if (u.contains("BuilderH7X/endstone-manager")) r.body = sampleManagerJson;
        else if (u.contains("EndstoneMC/endstone")) r.body = sampleEndstoneJson;
        else if (u.contains("pypi.org")) r.body = samplePypi;
        else if (u.contains("minecraft-services.net")) r.body = sampleBdsJson;
        else if (u.contains("LiteLDev/LeviLamina")) r.body = sampleLeviJson;
        else if (u.contains("BuilderH7X/endstone-optimizer")) r.body = sampleOptimizerJson;
        else if (u.endsWith("SHA256SUMS"))
            r.body = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc  EndstoneManager-1.3.0-Windows-x64-Setup.exe\n";
        QTimer::singleShot(0, &engine, [cb = std::move(cb), r]() mutable { cb(r); });
    });

    bool chkDone = false;
    bool chkOk = false;
    QObject::connect(&engine, &updates::UpdateEngine::checkFinished, &engine, [&](bool ok) {
        chkDone = true;
        chkOk = ok;
    });
    engine.checkAll(true, updates::UpdateChannel::Stable);
    if (!waitForS3([&] { return chkDone; }) || !chkOk)
        return failS3("Mocked UpdateEngine::checkAll failed");

    // Verify BDS 1.26.71.1 vs Endstone 0.11.17 (BDS 1.26.70) is flagged IncompatibleUpdate!
    const auto compatCur = engine.compatibilityForServer(curSrv, updates::UpdateChannel::Stable);
    if (!compatCur.upstreamBedrockBlocked || compatCur.bedrockStatus != UpdateStatus::IncompatibleUpdate)
        return failS3("Expected upstream BDS 1.26.71.1 to be blocked as IncompatibleUpdate against Endstone 0.11.17 (1.26.70)");
    if (compatCur.latestUpstreamBedrock != "1.26.71.1" || !updates::bedrockVersionsMatch(compatCur.latestCompatibleBedrock, "1.26.70"))
        return failS3("Latest upstream vs compatible BDS mismatch");

    // Older server (0.11.15 / 1.26.50) should propose paired update to 0.11.17 / 1.26.70
    ServerDefinition oldSrv = curSrv;
    oldSrv.id = "srv-old";
    oldSrv.endstone = "0.11.15";
    oldSrv.minecraft = "1.26.50";
    const auto oldPlan = updates::buildRuntimeUpdatePlan(oldSrv, engine.snapshot(), updates::UpdateChannel::Stable, {}, temp.filePath("backups"));
    if (oldPlan.blocked || !oldPlan.pairedUpdate || oldPlan.proposedLoaderVersion != "0.11.17" || !updates::bedrockVersionsMatch(oldPlan.proposedBedrockVersion, "1.26.70"))
        return failS3("Expected paired update plan 0.11.15/1.26.50 -> 0.11.17/1.26.70");

    // Disallow upgrading BDS alone past Endstone support
    updates::RuntimeUpdateOptions unsafeOpts;
    unsafeOpts.updateLoader = false;
    unsafeOpts.customTargetBedrock = "1.26.71.1";
    const auto blockedPlan = updates::buildRuntimeUpdatePlan(curSrv, engine.snapshot(), updates::UpdateChannel::Stable, unsafeOpts, temp.filePath("backups"));
    if (!blockedPlan.blocked)
        return failS3("RuntimeUpdatePlan must block upgrading BDS past loader support");

    // -------------------------------------------------------------------------
    // 4. Package integrity security tests (SHA-256, traversal, missing checksum)
    // -------------------------------------------------------------------------
    const QString secRoot = temp.filePath("sec-pkg");
    QDir().mkpath(secRoot + "/good-src");
    QDir().mkpath(secRoot + "/good-src/user-fonts");
#ifdef Q_OS_WIN
    const QString binRel = QStringLiteral("EndstoneManager.exe");
    const QString goodAssetName = QStringLiteral("EndstoneManager-1.3.0-Windows-x64-Portable.zip");
    const QString goodExt = QStringLiteral(".zip");
    const QString goodUrl = QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-1.3.0-Windows-x64-Portable.zip");
#else
    const QString binRel = QStringLiteral("EndstoneManager");
    const QString goodAssetName = QStringLiteral("EndstoneManager-1.3.0-Linux-x86_64.tar.gz");
    const QString goodExt = QStringLiteral(".tar.gz");
    const QString goodUrl = QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-1.3.0-Linux-x86_64.tar.gz");
#endif
    content::saveBytes(secRoot + "/good-src/" + binRel, QByteArrayLiteral("MZ-FAKE-MANAGER-V1.3.0"));
    const QString goodZip = secRoot + "/EndstoneManager-1.3.0-Windows-x64-Portable.zip";
    if (!content::writeZip(goodZip, secRoot + "/good-src", {binRel}).isEmpty())
        return failS3("Could not construct test portable zip");

    const QByteArray realZipSha = content::sha256File(goodZip);
    updates::ManagerReleaseInfo relTest;
    relTest.version = "1.3.0";
    relTest.tagName = "v1.3.0";
    updates::ReleaseAssetInfo assetTest;
    assetTest.name = QStringLiteral("EndstoneManager-1.3.0-Windows-x64-Portable.zip");
    assetTest.downloadUrl = QUrl(QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/") + assetTest.name);
    assetTest.sizeBytes = QFileInfo(goodZip).size();
    assetTest.sha256 = realZipSha;

#ifdef Q_OS_WIN
    if (!updates::verifyManagerPackage(relTest, assetTest, {}, goodZip, updates::InstallMode::WindowsPortable).ok)
        return failS3("Valid checksummed portable zip failed verification");

    auto badShaAsset = assetTest;
    badShaAsset.sha256 = QByteArray::fromHex("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
    if (updates::verifyManagerPackage(relTest, badShaAsset, {}, goodZip, updates::InstallMode::WindowsPortable).ok)
        return failS3("Invalid SHA-256 package must be rejected");

    auto noSumAsset = assetTest;
    noSumAsset.sha256.clear();
    if (updates::verifyManagerPackage(relTest, noSumAsset, {}, goodZip, updates::InstallMode::WindowsPortable).ok)
        return failS3("Missing publisher checksum must be rejected");

    auto badOriginAsset = assetTest;
    badOriginAsset.downloadUrl = QUrl("https://evil.example.com/EndstoneManager-1.3.0-Windows-x64-Portable.zip");
    if (updates::verifyManagerPackage(relTest, badOriginAsset, {}, goodZip, updates::InstallMode::WindowsPortable).ok)
        return failS3("Untrusted mirror URL must be rejected");

    // Corrupt archive with matching SHA-256 must still fail ZIP inspection
    const QString corruptZip = secRoot + "/EndstoneManager-1.3.0-Windows-x64-Corrupt.zip";
    content::saveBytes(corruptZip, QByteArrayLiteral("NOT-A-VALID-ZIP-PAYLOAD"));
    auto corruptAsset = assetTest;
    corruptAsset.name = QStringLiteral("EndstoneManager-1.3.0-Windows-x64-Portable.zip");
    corruptAsset.sizeBytes = QFileInfo(corruptZip).size();
    corruptAsset.sha256 = QByteArray::fromHex(content::sha256File(corruptZip));
    if (updates::verifyManagerPackage(relTest, corruptAsset, {}, corruptZip, updates::InstallMode::WindowsPortable).ok)
        return failS3("Corrupt portable zip must fail archive validation");

    // Setup.exe header & checksum check
    const QString fakeSetup = secRoot + "/EndstoneManager-1.3.0-Windows-x64-Setup.exe";
    content::saveBytes(fakeSetup, QByteArrayLiteral("MZ\x90\x00FAKE-SETUP-BODY"));
    updates::ReleaseAssetInfo setupAsset;
    setupAsset.name = QStringLiteral("EndstoneManager-1.3.0-Windows-x64-Setup.exe");
    setupAsset.downloadUrl = QUrl(QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/") + setupAsset.name);
    setupAsset.sizeBytes = QFileInfo(fakeSetup).size();
    setupAsset.sha256 = QByteArray::fromHex(content::sha256File(fakeSetup));
    if (!updates::verifyManagerPackage(relTest, setupAsset, {}, fakeSetup, updates::InstallMode::WindowsInstaller).ok)
        return failS3("Valid checksummed Setup.exe fixture failed verification");

    if (content::safeRelativePath(QStringLiteral("../escape.txt")))
        return failS3("Traversal relative path must be rejected");
#endif
    Q_UNUSED(goodExt);
    Q_UNUSED(goodUrl);
    Q_UNUSED(goodAssetName);

    // -------------------------------------------------------------------------
    // 5. Real Disposable Portable Manager Self-Update + Rollback via EndstoneManagerUpdater
    // -------------------------------------------------------------------------
    if (!updaterPath.isEmpty()) {
        const QString portRoot = temp.filePath("portable-test");
        const QString targetDir = portRoot + "/install";
        const QString stageDir = portRoot + "/stage";
        const QString rollbackDir = portRoot + "/rollback";
        const QString userFile = targetDir + "/user-data/servers.json";
        const QString fontFile = targetDir + "/user-data/user-fonts/CustomInter.ttf";
        QDir().mkpath(targetDir + "/user-data/user-fonts");
        QDir().mkpath(stageDir);
        content::saveBytes(targetDir + "/" + binRel, QByteArrayLiteral("BIN-V1.2.0"));
        content::saveBytes(userFile, QByteArrayLiteral("{\"servers\":[\"keep-me\"]}"));
        content::saveBytes(fontFile, QByteArrayLiteral("TTF-FONT-KEEP"));
        content::saveBytes(stageDir + "/" + binRel, QByteArrayLiteral("BIN-V1.3.0"));
        content::saveBytes(stageDir + "/release-marker.txt", QByteArrayLiteral("v1.3.0"));

        // A) Simulated failure -> verify rollback restores v1.2.0 and keeps user data/fonts intact
        updates::PortableManifestSpec failSpec;
        failSpec.parentPid = 0;
        failSpec.targetDir = targetDir;
        failSpec.stageDir = stageDir;
        failSpec.rollbackDir = rollbackDir + "-fail";
        failSpec.resultPath = portRoot + "/fail-result.json";
        failSpec.launchExe = binRel;
        failSpec.previousVersion = "1.2.0";
        failSpec.newVersion = "1.3.0";
        failSpec.relaunch = false;
        failSpec.simulateFailRelPath = binRel;
        QString invErr;
        if (updates::invokePortableUpdater(updaterPath, failSpec, true, &invErr))
            return failS3("Simulated failure portable updater should have exited non-zero and rolled back");
        const auto failRes = updates::consumeLastSelfUpdateResult(failSpec.resultPath);
        if (!failRes.present || failRes.succeeded || !failRes.rolledBack)
            return failS3("Portable updater failure result JSON did not record rolledBack=true");
        if (content::boundedRead(targetDir + "/" + binRel, 64) != QByteArrayLiteral("BIN-V1.2.0"))
            return failS3("Portable rollback failed to preserve BIN-V1.2.0");

        // B) Clean upgrade 1.2.0 -> 1.3.0 preserving user data + custom fonts
        updates::PortableManifestSpec okSpec = failSpec;
        okSpec.rollbackDir = rollbackDir + "-ok";
        okSpec.resultPath = portRoot + "/ok-result.json";
        okSpec.simulateFailRelPath.clear();
        if (!updates::invokePortableUpdater(updaterPath, okSpec, true, &invErr))
            return failS3("Portable updater upgrade failed: " + invErr);
        const auto okRes = updates::consumeLastSelfUpdateResult(okSpec.resultPath);
        if (!okRes.present || !okRes.succeeded || okRes.rolledBack)
            return failS3("Portable updater success result JSON missing");
        if (content::boundedRead(targetDir + "/" + binRel, 64) != QByteArrayLiteral("BIN-V1.3.0")
            || content::boundedRead(userFile, 256) != QByteArrayLiteral("{\"servers\":[\"keep-me\"]}")
            || content::boundedRead(fontFile, 64) != QByteArrayLiteral("TTF-FONT-KEEP")) {
            return failS3("Portable upgrade modified preserved user data or failed to replace binary");
        }
    }

    // Linux/Windows install mode detection sanity
    if (updates::detectInstallMode(temp.filePath("ini")) == updates::InstallMode::LinuxSystemManaged)
        return failS3("Writable temp dir misclassified as LinuxSystemManaged");

    // -------------------------------------------------------------------------
    // 6. Real Disposable Server Protection, Paired Runtime Update, Verified Backup, Boot & Rollback
    // -------------------------------------------------------------------------
    if (!fixturePath.isEmpty()) {
        ServerManager rtMgr(temp.filePath("rt-mgr"));
        const QString srvDir = temp.filePath("rt-srv");
        QDir().mkpath(srvDir + "/worlds/Bedrock level");
        content::saveBytes(srvDir + "/worlds/Bedrock level/levelname.txt", QByteArrayLiteral("Stage3World"));
        content::saveBytes(srvDir + "/server.properties", QByteArrayLiteral("server-name=Stage3Fixture\nserver-port=19132\n"));
        content::saveBytes(srvDir + "/permissions.json", QByteArrayLiteral("[]"));
        content::saveBytes(srvDir + "/allowlist.json", QByteArrayLiteral("[]"));

        ServerDefinition sdef;
        sdef.name = "Stage3 Disposable Server";
        sdef.directory = srvDir;
        sdef.executable = fixturePath;
        sdef.endstone = "0.11.15";
        sdef.minecraft = "1.26.50";
        QString sid;
        if (!rtMgr.store(sdef, &sid).isEmpty() || sid.isEmpty())
            return failS3("Could not register Stage3 disposable server");

        // Running server guard: start real fixture, confirm SelfUpdateController refuses while online, then stop cleanly
        auto *proc = rtMgr.find(sid);
        proc->start();
        if (!waitForS3([&] { return proc->state() == ServerProcess::State::Online; }, 12000))
            return failS3("EndstoneServerFixture did not become Online");
        if (updates::activeServerNames(rtMgr).isEmpty())
            return failS3("activeServerNames failed to detect running EndstoneServerFixture");

        updates::SelfUpdateController selfCtrl;
        QString blockMsg;
        if (selfCtrl.applyVerifiedPackage(relTest, assetTest, goodZip, updates::InstallMode::LinuxSystemManaged, &rtMgr, &blockMsg, false))
            return failS3("SelfUpdateController must refuse applying update while server is running");

        if (!updates::stopAllServersGracefully(rtMgr, 12000))
            return failS3("stopAllServersGracefully failed to stop running server cleanly");

        // Restore fixture baseline 0.11.15 / 1.26.50 after live running-guard check so rollback baseline is explicit
        sdef.id = sid;
        rtMgr.store(sdef);
        proc = rtMgr.find(sid);

        // Stage a distinct launcher whose version is reported by the fixture process at startup.
        const QString bRoot = temp.filePath("rt-backups");
        updates::RuntimeUpdateOptions runtimeOptions;
        runtimeOptions.customTargetLoader = "0.11.16";
        runtimeOptions.customTargetBedrock = "1.26.60";
        runtimeOptions.includeCompanion = false;
        const auto rtPlan = updates::buildRuntimeUpdatePlan(
            proc->definition(), engine.snapshot(), updates::UpdateChannel::Stable, runtimeOptions, bRoot);

        // Must refuse without user approval
        updates::RuntimeUpdateArtifacts rtArts;
        if (updates::applyRuntimeUpdatePlan(rtMgr, sid, rtPlan, rtArts, false, false, bRoot).ok)
            return failS3("Runtime update must require explicit user approval");

        if (updates::applyRuntimeUpdatePlan(rtMgr, sid, rtPlan, rtArts, true, false, bRoot).ok
            || proc->definition().executable != fixturePath)
            return failS3("Runtime update must refuse changing versions without a staged launcher");
        rtArts.replacementExecutable = temp.filePath("staged-" + QFileInfo(fixturePath).fileName());
        if (!QFile::copy(fixturePath, rtArts.replacementExecutable)
            || !QFile::setPermissions(rtArts.replacementExecutable, QFile::permissions(fixturePath)))
            return failS3("Could not stage a distinct disposable runtime launcher");
        const auto rtRes = updates::applyRuntimeUpdatePlan(rtMgr, sid, rtPlan, rtArts, true, true, bRoot);
        if (!rtRes.ok || !rtRes.backupVerified || !rtRes.startupVerified)
            return failS3("Runtime update + post-start verification failed: " + rtRes.error);
        // EndstoneServerFixture reports actual runtime stdout: Endstone 0.11.16 (Minecraft: 26.60)
        if (rtRes.detectedLoaderVersion != "0.11.16" || !updates::bedrockVersionsMatch(rtRes.detectedBedrockVersion, "1.26.60"))
            return failS3("Post-update startup probe did not capture genuine runtime version output: "
                + rtRes.detectedLoaderVersion + " / " + rtRes.detectedBedrockVersion);
        if (content::boundedRead(srvDir + "/worlds/Bedrock level/levelname.txt", 64) != QByteArrayLiteral("Stage3World"))
            return failS3("Runtime update did not preserve world data");

        // Rollback without world-revert confirmation must refuse; with confirmation must restore 0.11.15 / 1.26.50
        if (updates::rollbackRuntimeUpdate(rtMgr, sid, false, bRoot).ok)
            return failS3("Rollback after BDS forward upgrade must require world snapshot confirmation");
        const auto rbRes = updates::rollbackRuntimeUpdate(rtMgr, sid, true, bRoot);
        if (!rbRes.ok || proc->definition().endstone != "0.11.15" || proc->definition().minecraft != "1.26.50")
            return failS3("Runtime rollback did not restore 0.11.15 / 1.26.50: " + rbRes.error);
    }

    // -------------------------------------------------------------------------
    // 7. What's New once-per-version + History store + Credential redaction
    // -------------------------------------------------------------------------
    WhatsNewDialog::markVersionSeen({});
    {
        auto p = updates::UpdatePreferences::load();
        p.showWhatsNew = true;
        p.lastSeenVersion.clear();
        p.save();
    }
    if (!WhatsNewDialog::shouldShowOnStartup("1.3.0"))
        return failS3("What's New should show once for unseen version 1.3.0");
    WhatsNewDialog::markVersionSeen("1.3.0");
    if (WhatsNewDialog::shouldShowOnStartup("1.3.0"))
        return failS3("What's New must not repeat after version is marked seen");

    updates::UpdateHistoryStore histStore;
    updates::UpdateHistoryEntry he;
    he.component = "Endstone Runtime";
    he.serverName = "Stage3 Disposable";
    he.previousVersion = "0.11.15";
    he.newVersion = "0.11.17";
    he.result = "Succeeded";
    he.detail = "Token ghp_1234567890abcdefghijklmnop x-api-key: secretX must be redacted";
    histStore.append(he);
    const auto savedHist = histStore.entries();
    if (savedHist.isEmpty() || savedHist.first().detail.contains("ghp_") || savedHist.first().detail.contains("secretX"))
        return failS3("UpdateHistoryStore failed to redact secrets from detail log");

    // -------------------------------------------------------------------------
    // 8. UI, TopLevelWindowGuard, Performance & Desktop Screenshots
    // -------------------------------------------------------------------------
    UpdateFixtureNetwork uiNetwork;
    const QDir updateFixture(temp.filePath("transfer-fixture"));
#ifdef Q_OS_WIN
    const QString uiAssetName = "EndstoneManager-1.3.2-Windows-x64-Portable.zip";
#else
    const QString uiAssetName = "EndstoneManager-1.3.2-Linux-x86_64.tar.gz";
#endif
    const auto uiArchive = updateFixture.filePath(uiAssetName);
    const auto uiDigest = content::sha256File(uiArchive);
    uiNetwork.package = content::boundedRead(uiArchive, 1024 * 1024);
    uiNetwork.manifest = uiDigest + "  " + uiAssetName.toUtf8() + '\n';
    const QString uiBase = "https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.2/";
    const QJsonObject uiRelease{
        {"tag_name", "v1.3.2"}, {"name", "Controlled update fixture"}, {"prerelease", false}, {"draft", false},
        {"published_at", "2026-12-20T12:00:00Z"}, {"body", "## Updates\n- A controlled newer-version package."},
        {"assets", QJsonArray{
            QJsonObject{{"name", "SHA256SUMS"}, {"browser_download_url", uiBase + "SHA256SUMS"}},
            QJsonObject{{"name", uiAssetName}, {"size", uiNetwork.package.size()},
                {"browser_download_url", uiBase + uiAssetName}, {"digest", "sha256:" + QString::fromLatin1(uiDigest)}}
        }}
    };
    auto uiReleases = QJsonDocument::fromJson(sampleManagerJson).array();
    uiReleases.prepend(uiRelease);

    QElapsedTimer openTimer;
    TopLevelWindowGuard guard(qApp);
    MainWindow window(nullptr, temp.filePath("ui-data"));
    guard.allow(&window);
    guard.attach(qApp);
    window.resize(1280, 820);
    window.show();
    QApplication::processEvents();

    openTimer.start();
    window.openApplicationSettings(QStringLiteral("updates"));
    QApplication::processEvents();
    const qint64 updatesOpenMs = openTimer.elapsed();

    auto *settingsDlg = window.findChild<QDialog *>(QStringLiteral("applicationSettingsDialog"));
    auto *updatesPage = window.findChild<UpdatesPage *>(QStringLiteral("updatesPage"));
    if (!settingsDlg || !updatesPage)
        return failS3("Application Settings -> Updates tab missing inside MainWindow");
    guard.allow(settingsDlg);
    updatesPage->selfUpdater().useTestNetwork(uiNetwork);

    // Seed with mocked releases synchronously via transport
    updatesPage->engine().setHttpTransport([&](const marketplace::HttpRequest &req, QObject *o, marketplace::HttpCallback cb) {
        marketplace::HttpResponse r;
        r.statusCode = 200;
        r.finalUrl = req.url;
        const QString u = req.url.toString();
        if (u.endsWith("SHA256SUMS")) r.body = uiNetwork.manifest;
        else if (u.contains("BuilderH7X/endstone-manager")) r.body = QJsonDocument(uiReleases).toJson();
        else if (u.contains("EndstoneMC/endstone")) r.body = sampleEndstoneJson;
        else if (u.contains("pypi.org")) r.body = samplePypi;
        else if (u.contains("minecraft-services.net")) r.body = sampleBdsJson;
        else if (u.contains("LiteLDev/LeviLamina")) r.body = sampleLeviJson;
        else if (u.contains("BuilderH7X/endstone-optimizer")) r.body = sampleOptimizerJson;
        QTimer::singleShot(0, o, [cb = std::move(cb), r]() mutable { cb(r); });
    });
    updatesPage->checkAllUpdates(true);
    if (!waitForS3([&] { return !updatesPage->engine().busy(); }, 8000))
        return failS3("UpdatesPage async checkAllUpdates timed out");
    QApplication::processEvents();

    const auto captureWidget = [&](QWidget *w, const QString &name) {
        if (screenshotDir.isEmpty() || !w)
            return;
        QDir().mkpath(screenshotDir);
        QApplication::processEvents();
        w->grab().save(QDir(screenshotDir).filePath(name));
    };

    captureWidget(settingsDlg, QStringLiteral("stage3-updates-overview-dark.png"));

    QElapsedTimer histTimer;
    histTimer.start();
    updatesPage->openSection(QStringLiteral("releases"));
    QApplication::processEvents();
    const qint64 historyLoadMs = histTimer.elapsed();
    if (updatesPage->releaseHistoryCount() < 3)
        return failS3("Release History failed to list parsed official releases");
    captureWidget(settingsDlg, QStringLiteral("stage3-release-history.png"));

    if (auto *whatsBtn = updatesPage->findChild<QPushButton *>(QStringLiteral("openWhatsNewButton"))) {
        whatsBtn->click();
        QApplication::processEvents();
        if (auto *wn = updatesPage->findChild<QDialog *>(QStringLiteral("whatsNewDialog"))) {
            guard.allow(wn);
            captureWidget(wn, QStringLiteral("stage3-whats-new.png"));
            wn->close();
        }
    }

    updatesPage->openSection(QStringLiteral("preferences"));
    QApplication::processEvents();
    captureWidget(settingsDlg, QStringLiteral("stage3-updates-preferences.png"));

    updatesPage->openSection(QStringLiteral("overview"));
    QApplication::processEvents();
    auto *mgrBtn = updatesPage->findChild<QPushButton *>(QStringLiteral("managerSelfUpdateButton"));
    if (!mgrBtn) return failS3("The Manager update card is missing.");
    mgrBtn->click();
    auto *review = updatesPage->findChild<QDialog *>(QStringLiteral("managerSelfUpdateDialog"));
    if (!review) return failS3("The Manager update review did not open.");
    guard.allow(review);
    auto *download = review->findChild<QPushButton *>(QStringLiteral("downloadManagerUpdate"));
    auto *cancel = review->findChild<QPushButton *>(QStringLiteral("cancelManagerDownload"));
    auto *install = review->findChild<QPushButton *>(QStringLiteral("installManagerUpdate"));
    auto *bar = review->findChild<QProgressBar *>(QStringLiteral("managerUpdateProgress"));
    if (!download || !download->isEnabled() || !cancel || !install || !bar || !install->isHidden())
        return failS3("The advertised update must allow Download and withhold Install before verification.");
    captureWidget(review, QStringLiteral("stage3-updates-review-dialog.png"));
    uiNetwork.hold = true;
    download->click();
    if (!waitForS3([&] { return bar->value() > 0 && !cancel->isHidden(); }))
        return failS3("The review did not display real progress.");
    captureWidget(review, QStringLiteral("v1.3.1-updater-downloading.png"));
    cancel->click();
    if (!waitForS3([&] { return !updatesPage->selfUpdater().busy(); }) || download->isHidden() || !install->isHidden())
        return failS3("Cancel incorrectly left the update ready to install.");
    captureWidget(review, QStringLiteral("v1.3.1-updater-cancelled.png"));
    uiNetwork.hold = false;
    download->click();
    if (!waitForS3([&] { return !install->isHidden(); }))
        return failS3("A verified retry did not expose Install & Restart.");
    captureWidget(review, QStringLiteral("v1.3.1-updater-ready.png"));
    review->close();

    // Light theme + Arabic RTL visual verification
    window.settings_.setValue("appearance/light", true);
    window.light_ = true;
    window.applyAppearance();
    QApplication::processEvents();
    captureWidget(settingsDlg, QStringLiteral("stage3-updates-overview-light.png"));

    settingsDlg->setLayoutDirection(Qt::RightToLeft);
    QApplication::processEvents();
    captureWidget(settingsDlg, QStringLiteral("stage3-updates-rtl.png"));
    settingsDlg->setLayoutDirection(Qt::LeftToRight);

    const int relCount = updatesPage->releaseHistoryCount();
    const int cardCount = updatesPage->componentCardCount();
    const int maxWin32 = visibleTopLevelWin32Count();
    settingsDlg->close();
    window.hide();
    QApplication::processEvents();

    const int unexpectedCount = static_cast<int>(guard.incidents().size());
    if (unexpectedCount != 0) {
        QStringList descs;
        for (const auto &inc : guard.incidents())
            descs.append(QStringLiteral("%1(%2):%3").arg(inc.className, inc.objectName, inc.eventName));
        return failS3(QStringLiteral("TopLevelWindowGuard detected %1 unexpected windows: %2")
            .arg(unexpectedCount).arg(descs.join("; ")));
    }

    // -------------------------------------------------------------------------
    // 9. Optional Live Upstream Discovery Verification (--stage3-live)
    // -------------------------------------------------------------------------
    QString liveSummary = QStringLiteral("skipped");
    if (liveMode) {
        updates::UpdateEngine liveEng(temp.filePath("live-u-cache"));
        bool liveDone = false;
        QObject::connect(&liveEng, &updates::UpdateEngine::checkFinished, &liveEng, [&](bool) { liveDone = true; });
        liveEng.checkAll(true, updates::UpdateChannel::Stable);
        if (!waitForS3([&] { return liveDone; }, 35000))
            return failS3("Live UpdateEngine::checkAll timed out");
        const auto &snap = liveEng.snapshot();
        if (!snap.managerState.ok || snap.managerReleases.isEmpty()
            || !snap.endstoneState.ok || snap.endstoneReleases.isEmpty()
            || !snap.bdsState.ok || snap.bdsLinks.stableVersion.isEmpty()
            || !snap.leviLaminaState.ok || snap.leviLaminaReleases.isEmpty()
            || !snap.optimizerState.ok || snap.optimizerReleases.isEmpty()) {
            return failS3(QStringLiteral("Live upstream check failed: mgr=%1(%2) es=%3(%4) bds=%5(%6) ll=%7(%8) opt=%9(%10)")
                .arg(snap.managerState.ok).arg(snap.managerState.error)
                .arg(snap.endstoneState.ok).arg(snap.endstoneState.error)
                .arg(snap.bdsState.ok).arg(snap.bdsState.error)
                .arg(snap.leviLaminaState.ok).arg(snap.leviLaminaState.error)
                .arg(snap.optimizerState.ok).arg(snap.optimizerState.error));
        }
        const auto published = std::ranges::find(snap.managerReleases, QStringLiteral("1.3.0"), &updates::ManagerReleaseInfo::version);
#ifdef Q_OS_WIN
        const auto mode = updates::InstallMode::WindowsPortable;
#else
        const auto mode = updates::InstallMode::LinuxPortable;
#endif
        if (published == snap.managerReleases.end())
            return failS3("The published v1.3.0 transfer fixture is missing.");
        const auto *publicAsset = updates::managerUpdateAsset(*published, mode);
        if (!publicAsset)
            return failS3("The published transfer fixture has no platform package.");
        updates::SelfUpdateController publicTransfer;
        qint64 transferred = 0;
        bool transferFinished = false, integrityVerified = false;
        QString transferMessage;
        QObject::connect(&publicTransfer, &updates::SelfUpdateController::downloadProgress, &publicTransfer,
            [&](qint64 received, qint64) { transferred = received; });
        QObject::connect(&publicTransfer, &updates::SelfUpdateController::stageCompleted, &publicTransfer,
            [&](bool ok, const QString &, const QString &message) {
                integrityVerified = ok;
                transferMessage = message;
                transferFinished = true;
            });
        const QString actualVersion = QCoreApplication::applicationVersion();
        QCoreApplication::setApplicationVersion("1.2.0");
        publicTransfer.downloadAndStage(*published, *publicAsset, mode);
        QCoreApplication::setApplicationVersion(actualVersion);
        if (!waitForS3([&] { return transferFinished; }, 180000) || !integrityVerified || transferred != publicAsset->sizeBytes)
            return failS3("Live public update transfer failed: " + transferMessage);
        std::fprintf(stderr, "Live public update package: %lld bytes, checksummed and staged.\n",
            static_cast<long long>(transferred));
        publicTransfer.clearStagedPackage();

        liveSummary = QStringLiteral("Mgr=%1,Endstone=%2,BDS=%3(pre=%4),LeviLamina=%5,Optimizer=%6")
            .arg(snap.managerReleases.first().version,
                 snap.endstoneReleases.first().version,
                 snap.bdsLinks.stableVersion,
                 snap.bdsLinks.previewVersion,
                 snap.leviLaminaReleases.first().version,
                 snap.optimizerReleases.first().version);
    }

    std::fprintf(stderr,
        "Stage 3 metrics: updatesOpenMs=%lld, historyLoadMs=%lld, releaseCount=%d, cards=%d, rssMiB=%d, unexpectedQtWindows=%d, maxWin32Windows=%d, live=%s\n",
        static_cast<long long>(updatesOpenMs),
        static_cast<long long>(historyLoadMs),
        relCount,
        cardCount,
        processRssMiB(),
        unexpectedCount,
        maxWin32,
        qPrintable(liveSummary));
    return 0;
}
