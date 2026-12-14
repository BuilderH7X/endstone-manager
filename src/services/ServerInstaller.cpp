#include "services/ServerInstaller.hpp"
#include "services/Diagnostics.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThreadPool>
#include <QVersionNumber>
#include <algorithm>

namespace {
const QString portableName =
#ifdef Q_OS_WIN
    QStringLiteral("cpython-3.13.18%2B20261124-x86_64-pc-windows-msvc-install_only_stripped.tar.gz");
constexpr qint64 portableSize = 22380134;
constexpr char portableDigest[] = "a455077dd29dd8637b3ab6d745fc0a210d3504a0dd6bd31195ce1e11a81ec9ae";
#else
    QStringLiteral("cpython-3.13.18%2B20261124-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz");
constexpr qint64 portableSize = 35634173;
constexpr char portableDigest[] = "b56ceb4fc1d8f0c49b7bd4dc91cd176bad7b86a88b9fc509bae6b10b3ee36692";
#endif

QNetworkRequest officialRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "EndstoneManager");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(35000);
    return request;
}

const QString extractBundle = QStringLiteral(R"PS(
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($env:ENDSTONE_MANAGER_ARCHIVE)
try {
    if ($zip.Entries.Count -gt 256) { throw 'Unexpected bundle structure' }
    $wheel = $null
    foreach ($entry in $zip.Entries) {
        $parts = $entry.FullName -split '[/\\]'
        if ($entry.FullName -match '^[\\/]|:' -or $parts -contains '..' -or $parts -contains '.' -or
            (($entry.ExternalAttributes -shr 16) -band 0xf000) -eq 0xa000) { throw 'Unsafe bundle entry' }
        if ($entry.Name -match '^endstone-[0-9][A-Za-z0-9_.+-]*\.whl$') {
            if ($wheel -or $entry.Length -gt 268435456) { throw 'Unexpected wheel' }
            $wheel = $entry
        }
    }
    if (!$wheel) { throw 'No Endstone wheel in bundle' }
    [IO.Compression.ZipFileExtensions]::ExtractToFile($wheel, (Join-Path $env:ENDSTONE_MANAGER_STAGE $wheel.Name))
} finally { $zip.Dispose() }
)PS");
}

ServerInstaller::ServerInstaller(QObject *parent, QString dataDirectory)
    : QObject(parent), dataDirectory_(std::move(dataDirectory))
{
    timeout_.setSingleShot(true);
    connect(&timeout_, &QTimer::timeout, this, [this] {
        failure_ = tr("Installation command timed out.");
        tree_.terminate();
        process_.kill();
    });
    process_.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process_, &QProcess::started, this, [this] { tree_.started(process_.processId()); });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
        const auto bytes = process_.readAllStandardOutput();
        output_.append(bytes);
        if (output_.size() > 65536)
            output_.remove(0, output_.size() - 65536);
        // Preserve split UTF-8 sequences by publishing only complete lines.
        static constexpr qsizetype maxPartial = 16384;
        const qsizetype split = output_.lastIndexOf('\n');
        if (step_ != Step::Runtime && step_ != Step::Verify && step_ != Step::VerifyOptions && (split >= 0 || output_.size() > maxPartial)) {
            const qsizetype length = split >= 0 ? split + 1 : output_.size();
            emit output(QString::fromUtf8(output_.left(length)).trimmed());
            output_.remove(0, length);
        }
    });
    connect(&process_, &QProcess::finished, this, &ServerInstaller::processFinished);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(tr("Unable to run installer command: %1").arg(process_.errorString()));
    });
}

ServerInstaller::Release ServerInstaller::recommendedRelease()
{
    return {QStringLiteral("0.11.17"), QStringLiteral("26.70"), {}, {}, 0};
}

ServerInstaller::~ServerInstaller()
{
    if (reply_)
        reply_->disconnect(this);
    process_.disconnect(this);
    tree_.terminate();
}

void ServerInstaller::fetchReleases()
{
    auto *reply = network_.get(officialRequest(QUrl("https://api.github.com/repos/EndstoneMC/endstone/releases?per_page=40")));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit releasesReady(tr("Could not load official releases: %1").arg(reply->errorString()));
            return;
        }
        QList<Release> found;
        const auto results = QJsonDocument::fromJson(reply->readAll()).array();
        static const QRegularExpression tag(QStringLiteral(R"(^v(0\.11\.(?:[1-9][0-9]+|[0-9]))$)"));
        static const QRegularExpression hash(QStringLiteral(R"(^sha256:([a-fA-F0-9]{64})$)"));
        static const QRegularExpression bedrock(QStringLiteral(R"(Added support for BDS version 1\.(\d+\.\d+)\b)"));
        for (const auto &entry : results) {
            const auto item = entry.toObject();
            const auto match = tag.match(item["tag_name"].toString());
            if (item["draft"].toBool() || item["prerelease"].toBool() || !match.hasMatch())
                continue;
            if (match.captured(1).section('.', -1).toInt() < 15)
                continue;
            Release release;
            release.version = match.captured(1);
            release.minecraft = bedrock.match(item["body"].toString()).captured(1);
            for (const auto &value : item["assets"].toArray()) {
                const auto asset = value.toObject();
                const QString expected = QStringLiteral("endstone-%1-windows-x86_64.zip").arg(release.version);
                const QUrl link(asset["browser_download_url"].toString());
                const auto digest = hash.match(asset["digest"].toString());
                const QString versionPath = QStringLiteral("/EndstoneMC/endstone/releases/download/%1/%2")
                    .arg(match.captured(0), expected);
                if (asset["name"].toString() == expected && link.scheme() == "https" && link.host() == "github.com"
                    && link.path() == versionPath && digest.hasMatch()) {
                    release.bundle = link;
                    release.digest = QByteArray::fromHex(digest.captured(1).toLatin1());
                    release.bytes = asset["size"].toInteger();
                }
            }
            found.append(release);
        }
        std::ranges::sort(found, [](const Release &a, const Release &b) {
            return QVersionNumber::fromString(a.version) > QVersionNumber::fromString(b.version);
        });
        releases_ = found;
        emit releasesReady(found.isEmpty() ? tr("No supported stable release was found.") : QString{});
    });
}

QStringList ServerInstaller::pythonCandidates()
{
    QStringList paths;
    for (const auto &name : {"python.exe", "python3", "python"})
        paths.append(QStandardPaths::findExecutable(QString::fromLatin1(name)));
#ifdef Q_OS_WIN
    for (const auto &base : {qEnvironmentVariable("LOCALAPPDATA") + "/Programs/Python",
                             qEnvironmentVariable("ProgramFiles")}) {
        const QDir dir(base);
        for (const auto &entry : dir.entryList({"Python*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed))
            paths.append(dir.filePath(entry + "/python.exe"));
    }
#endif
    paths.removeIf([](const QString &path) {
        return path.isEmpty() || path.contains("/WindowsApps/", Qt::CaseInsensitive) || !QFileInfo(path).isFile();
    });
    paths.removeDuplicates();
    return paths;
}

QString ServerInstaller::leviLaminaVersion(const QString &directory)
{
    const QDir root(directory);
    const auto manifest = QStringLiteral("mods/LeviLamina/manifest.json");
    for (const auto &relative : {manifest, QStringLiteral("mods/LeviLamina/LeviLamina.dll"),
                                 QStringLiteral("bedrock_server_mod.exe")}) {
        if (!content::pathWithoutLinks(directory, relative) || !QFileInfo(root.filePath(relative)).isFile())
            return {};
    }
    const auto metadata = QJsonDocument::fromJson(content::boundedRead(root.filePath(manifest), 16 * 1024)).object();
    const auto version = metadata.value("version").toString();
    static const QRegularExpression versionPattern(QStringLiteral(R"(^[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}$)"));
    if (metadata.value("name").toString() != "LeviLamina" || metadata.value("entry").toString() != "LeviLamina.dll"
        || metadata.value("type").toString() != "preload-native" || !versionPattern.match(version).hasMatch())
        return {};
    return version;
}

QStringList ServerInstaller::endstoneCandidates(const QString &directory)
{
    QStringList candidates;
#ifdef Q_OS_WIN
    for (const auto &subdir : {".venv/Scripts/endstone.exe", "venv/Scripts/endstone.exe", "Scripts/endstone.exe", "endstone.exe"})
#else
    for (const auto &subdir : {".venv/bin/endstone", "venv/bin/endstone", "bin/endstone", "endstone"})
#endif
        if (!directory.isEmpty() && QFileInfo(QDir(directory).filePath(subdir)).isFile())
            candidates.append(QDir(directory).absoluteFilePath(subdir));
    const auto installed = QStandardPaths::findExecutable("endstone");
    if (!installed.isEmpty())
        candidates.append(installed);
    for (const auto &python : pythonCandidates()) {
        const auto path = QDir(QFileInfo(python).absolutePath()).filePath("Scripts/endstone.exe");
        if (QFileInfo(path).isFile())
            candidates.append(path);
    }
    candidates.removeDuplicates();
    return candidates;
}

void ServerInstaller::install(Method method, const Release &release, QString python, const QString &existingExecutable)
{
    if (busy())
        return;
    cancelled_ = false;
    failure_.clear();
    installedVersion_.clear();
    method_ = method;
    release_ = release;
    python_ = QDir::fromNativeSeparators(python.trimmed());
    existing_ = QDir::fromNativeSeparators(existingExecutable.trimmed());
    step_ = Step::Runtime;
    if (method_ == Method::Existing) {
        if (!QFileInfo(existing_).isAbsolute() || !QFileInfo(existing_).isFile())
            return finish(tr("Select an installed Endstone executable."));
        emit progress(80, tr("Verifying existing Endstone installation"));
        return beginProcess(Step::Verify, existing_, {"--version"});
    }
    if (!python_.isEmpty() && (!QFileInfo(python_).isAbsolute() || !QFileInfo(python_).isFile()
        || python_.contains("/WindowsApps/", Qt::CaseInsensitive)))
        return finish(tr("Select a regular 64-bit Python 3.11 or newer installation."));
    if (method_ == Method::Bundle && (release_.bundle.isEmpty() || release_.digest.size() != 32
        || release_.bytes <= 0 || release_.bytes > 268435456))
        return finish(tr("No supported, checksummed Windows bundle is available for this release."));
    const auto appData = dataDirectory_.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) : dataDirectory_;
    const QString root = QDir(appData).filePath("runtimes");
    if (!QDir().mkpath(root))
        return finish(tr("Cannot create the manager runtime directory."));
    const QStorageInfo storage(root);
    if (storage.isReady() && storage.bytesAvailable() < 384ll * 1024 * 1024)
        return finish(tr("At least 384 MB is needed to stage the Endstone runtime."));
    stage_ = std::make_unique<QTemporaryDir>(QDir(root).filePath("endstone-XXXXXX"));
    if (!stage_->isValid())
        return finish(tr("Could not create a staging directory."));
    if (python_.isEmpty()) return beginDownload(true);
    verifyRuntime();
}

void ServerInstaller::verifyRuntime()
{
    emit progress(qMax(8, downloadingPython_ ? 35 : 8), tr("Checking Python compatibility"));
    beginProcess(Step::Runtime, python_, {"-I", "-B", "-c",
        "import platform,struct,sys; sys.exit(0 if sys.version_info >= (3,11) and struct.calcsize('P') == 8 and platform.machine().lower() in ('amd64','x86_64') else 1)"});
}

void ServerInstaller::beginProcess(Step step, const QString &program, const QStringList &arguments)
{
    step_ = step;
    output_.clear();
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONDONTWRITEBYTECODE", "1");
    if (stage_) {
        env.insert("ENDSTONE_MANAGER_ARCHIVE", archive_.fileName());
        env.insert("ENDSTONE_MANAGER_STAGE", stage_->path());
    }
    process_.setWorkingDirectory(stage_ ? stage_->path() : QFileInfo(program).absolutePath());
    process_.setProcessEnvironment(env);
    if (!tree_.prepare(process_))
        return finish(tr("Could not isolate the installer process tree."));
    timeout_.start(step == Step::Package ? 300000 : 60000);
    process_.start(program, arguments);
}

void ServerInstaller::processFinished(int code, QProcess::ExitStatus status)
{
    timeout_.stop();
    tree_.release();
    output_.append(process_.readAllStandardOutput());
    if (!output_.trimmed().isEmpty())
        emit output(QString::fromUtf8(output_).trimmed());
    if (cancelled_ || !failure_.isEmpty())
        return finish(failure_);
    if (code != 0 || status != QProcess::NormalExit)
        return finish(step_ == Step::Runtime ? tr("Python is incompatible. Endstone needs 64-bit Python 3.11 or newer.")
            : tr("Installation command exited with code %1. Review the installation log.").arg(code));

    switch (step_) {
    case Step::RuntimeExtract:
#ifdef Q_OS_WIN
        python_ = QDir(stage_->path()).filePath("python/python.exe");
#else
        python_ = QDir(stage_->path()).filePath("python/bin/python3");
#endif
        if (!QFileInfo(python_).isFile()) return finish(tr("The verified Python archive did not contain its launcher."));
        if (!archive_.remove()) return finish(tr("Could not clean up the Python download."));
        return verifyRuntime();
    case Step::Runtime:
        if (method_ == Method::Bundle)
            return beginDownload();
        return createEnvironment();
    case Step::Extract: return createEnvironment();
    case Step::Environment: {
        QString package = release_.version.isEmpty() ? QStringLiteral("endstone")
                                                     : QStringLiteral("endstone==") + release_.version;
        if (method_ == Method::Bundle) {
            const auto wheels = QDir(stage_->path()).entryList({"endstone-*.whl"}, QDir::Files);
            if (wheels.size() != 1)
                return finish(tr("The bundle did not contain one installable Endstone wheel."));
            package = QDir(stage_->path()).filePath(wheels.first());
        }
        emit progress(56, tr("Installing Endstone and its dependencies"));
        return beginProcess(Step::Package, interpreter(), {"-I", "-B", "-m", "pip", "--isolated", "install", "--no-input",
            "--disable-pip-version-check", "--no-cache-dir", "--only-binary=:all:", "--index-url", "https://pypi.org/simple", package});
    }
    case Step::Package:
        emit progress(90, tr("Verifying the Endstone CLI"));
        return beginProcess(Step::Verify, interpreter(), {"-I", "-B", "-m", "endstone", "--version"});
    case Step::Verify: {
        static const QRegularExpression version(QStringLiteral(R"(\bversion\s+(\d+\.\d+\.\d+(?:[a-z0-9.+-]+)?)\b)"));
        const auto match = version.match(QString::fromUtf8(output_));
        installedVersion_ = match.captured(1);
        if (installedVersion_.isEmpty() || (!release_.version.isEmpty() && release_.version != installedVersion_))
            return finish(tr("The installed CLI did not report the selected Endstone version."));
        if (method_ == Method::Existing)
            return beginProcess(Step::VerifyOptions, existing_, {"--help"});
        return beginProcess(Step::VerifyOptions, interpreter(), {"-I", "-B", "-m", "endstone", "--help"});
    }
    case Step::VerifyOptions:
        if (!output_.contains("--server-folder") || !output_.contains("--no-interactive"))
            return finish(tr("This Endstone CLI does not support the server folder and piped console options."));
        return finish({});
    default: return finish(tr("Unexpected installation state."));
    }
}

void ServerInstaller::beginDownload(bool portablePython)
{
    downloadingPython_ = portablePython;
    downloadSize_ = portablePython ? portableSize : release_.bytes;
    downloadDigest_ = portablePython ? QByteArray::fromHex(portableDigest) : release_.digest;
    const auto url = portablePython ? QUrl("https://github.com/astral-sh/python-build-standalone/releases/download/20261124/" + portableName)
                                    : release_.bundle;
    archive_.setFileName(QDir(stage_->path()).filePath(portablePython ? "runtime.tar.gz" : "release.zip"));
    if (!archive_.open(QIODevice::WriteOnly))
        return finish(archive_.errorString());
    hash_.reset();
    received_ = 0;
    step_ = Step::Download;
    emit progress(portablePython ? 3 : 12, portablePython ? tr("Downloading portable Python") : tr("Downloading the official Windows bundle"));
    auto *reply = network_.get(officialRequest(url));
    reply_ = reply;
    connect(reply, &QNetworkReply::readyRead, this, &ServerInstaller::downloadData);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        downloadData();
        reply_->deleteLater();
        reply_.clear();
        archive_.close();
        if (cancelled_ || !failure_.isEmpty())
            return finish(failure_);
        if (reply->error() != QNetworkReply::NoError)
            return finish(tr("Download failed: %1").arg(reply->errorString()));
        if (received_ != downloadSize_ || hash_.result() != downloadDigest_)
            return finish(tr("Download size or SHA-256 verification failed."));
        if (downloadingPython_) {
            emit progress(31, tr("Extracting verified portable Python"));
#ifdef Q_OS_WIN
            const auto tar = QDir(qEnvironmentVariable("SystemRoot", "C:/Windows")).filePath("System32/tar.exe");
#else
            const auto tar = QStringLiteral("/usr/bin/tar");
#endif
            if (!QFileInfo(tar).isFile()) return finish(tr("The system tar executable was not found."));
            return beginProcess(Step::RuntimeExtract, tar, {"-xf", archive_.fileName(), "-C", stage_->path()});
        }
        emit progress(40, tr("Validating the archive and extracting the Endstone wheel"));
        const auto shell = QStandardPaths::findExecutable("powershell.exe");
        return beginProcess(Step::Extract, shell, {"-NoProfile", "-NonInteractive", "-Command", extractBundle});
    });
}

void ServerInstaller::downloadData()
{
    if (!reply_ || cancelled_ || !failure_.isEmpty())
        return;
    const auto bytes = reply_->readAll();
    received_ += bytes.size();
    if (received_ > downloadSize_ || archive_.write(bytes) != bytes.size()) {
        failure_ = tr("The download exceeded its expected size or could not be written.");
        if (reply_->isRunning())
            reply_->abort();
        return;
    }
    hash_.addData(bytes);
    emit progress((downloadingPython_ ? 3 : 12) + (27 * received_) / downloadSize_,
        downloadingPython_ ? tr("Downloading portable Python") : tr("Downloading the official Windows bundle"));
}

void ServerInstaller::createEnvironment()
{
    emit progress(45, tr("Creating an isolated Python environment"));
    beginProcess(Step::Environment, python_, {"-I", "-B", "-m", "venv", QDir(stage_->path()).filePath("venv")});
}

QString ServerInstaller::interpreter() const
{
#ifdef Q_OS_WIN
    return QDir(stage_->path()).filePath("venv/Scripts/python.exe");
#else
    return QDir(stage_->path()).filePath("venv/bin/python");
#endif
}

void ServerInstaller::cancel()
{
    if (!busy())
        return;
    cancelled_ = true;
    if (reply_)
        reply_->abort();
    else if (process_.state() != QProcess::NotRunning) {
        tree_.terminate();
        process_.kill();
    } else
        finish({});
}

void ServerInstaller::finish(const QString &error)
{
    timeout_.stop();
    tree_.release();
    archive_.close();
    step_ = Step::Idle;
    const auto message = cancelled_ ? tr("Installation cancelled.") : error;
    const bool success = message.isEmpty();
    if (!success && !cancelled_)
        Diagnostics::record(Diagnostics::Level::Error, Diagnostics::Area::Setup, "SETUP-001",
                            "A runtime installation failed. Review the result in the server setup wizard.");
    const auto executable = success ? (method_ == Method::Existing ? existing_ : interpreter()) : QString{};
    const QStringList args = method_ == Method::Existing ? QStringList{"--server-folder", ".", "--no-interactive"}
        : QStringList{"-I", "-B", "-m", "endstone", "--server-folder", ".", "--no-interactive"};
    if (stage_ && stage_->isValid()) {
        const auto path = stage_->path();
        stage_->setAutoRemove(false);
        if (!success)
            QThreadPool::globalInstance()->start([path] { QDir(path).removeRecursively(); });
        else if (!archive_.fileName().isEmpty())
            archive_.remove();
    }
    stage_.reset();
    downloadingPython_ = false;
    archive_.setFileName({});
    if (success) {
        Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Setup, "SETUP-002",
                            "An Endstone runtime installation was verified.");
        emit progress(100, tr("Endstone verified"));
    } else if (cancelled_) {
        Diagnostics::record(Diagnostics::Level::Notice, Diagnostics::Area::Setup, "SETUP-003",
                            "An Endstone runtime installation was cancelled.");
    }
    emit complete(message, executable, args, installedVersion_, release_.minecraft);
}
