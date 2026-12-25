#include "services/EndKeepService.hpp"

#include "server/ServerDefinition.hpp"
#include "server/ServerProcess.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <QtConcurrentRun>

namespace endkeep {
namespace {

QVersionNumber parseCleanVersion(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
        s = s.mid(1);
    static const QRegularExpression re(QStringLiteral(R"(^(\d+)(?:\.(\d+))?(?:\.(\d+))?)"));
    const auto m = re.match(s);
    if (!m.hasMatch())
        return {};
    const int maj = m.captured(1).toInt();
    const int min = m.captured(2).isEmpty() ? 0 : m.captured(2).toInt();
    const int pat = m.captured(3).isEmpty() ? 0 : m.captured(3).toInt();
    return QVersionNumber(maj, min, pat);
}

bool versionInRange(const QVersionNumber &v, const QVersionNumber &minInc, const QVersionNumber &maxExc)
{
    if (v.isNull())
        return false;
    return QVersionNumber::compare(v, minInc) >= 0 && QVersionNumber::compare(v, maxExc) < 0;
}

QString normalizeOs(const QString &raw)
{
    const QString lower = raw.trimmed().toLower();
    if (lower.startsWith(QStringLiteral("win"))) return QStringLiteral("windows");
    if (lower.contains(QStringLiteral("linux")) || lower == QLatin1String("ubuntu")
        || lower == QLatin1String("debian") || lower == QLatin1String("fedora")
        || lower == QLatin1String("arch"))
        return QStringLiteral("linux");
    return lower;
}

QString normalizeArch(const QString &raw)
{
    const QString lower = raw.trimmed().toLower();
    if (lower == QLatin1String("x86_64") || lower == QLatin1String("amd64") || lower == QLatin1String("x64"))
        return QStringLiteral("x86_64");
    return lower;
}

int defaultCommandRunner(const QString &program, const QStringList &args, QString *output)
{
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(program, args);
    if (!proc.waitForStarted(10000)) {
        if (output) *output = QStringLiteral("Failed to launch %1: %2").arg(program, proc.errorString());
        return -1;
    }
    if (!proc.waitForFinished(180000)) {
        proc.kill();
        proc.waitForFinished(3000);
        if (output) *output = QStringLiteral("Command timed out after 180 seconds.");
        return -2;
    }
    if (output)
        *output = QString::fromUtf8(proc.readAll()).trimmed();
    return proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : -3;
}

QString fileSha256Hex(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!f.atEnd()) {
        const QByteArray chunk = f.read(65536);
        if (chunk.isEmpty()) break;
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

} // namespace

QString resolveServerPython(const ServerProcess *server)
{
    if (!server)
        return {};
    const auto &def = server->definition();
    if (!def.runtime.trimmed().isEmpty() && QFileInfo::exists(def.runtime))
        return QFileInfo(def.runtime).absoluteFilePath();

    // Check if the server executable itself is Python or lives inside a dedicated venv.
    if (!def.executable.trimmed().isEmpty()) {
        const QFileInfo exeInfo(def.executable);
        const QString base = exeInfo.baseName().toLower();
        if (base == QLatin1String("python") || base == QLatin1String("python3") || base.startsWith(QStringLiteral("python3."))) {
            if (exeInfo.isFile())
                return exeInfo.absoluteFilePath();
        }
        const QDir exeDir = exeInfo.absoluteDir();
        for (const QString &rel : {QStringLiteral("python.exe"), QStringLiteral("python3"), QStringLiteral("python"),
                                    QStringLiteral("Scripts/python.exe"), QStringLiteral("bin/python3"), QStringLiteral("bin/python")}) {
            const QString cand = exeDir.filePath(rel);
            if (QFileInfo(cand).isFile())
                return QFileInfo(cand).absoluteFilePath();
        }
        // Check parent pyvenv.cfg (e.g. launcher script placed in .venv/Scripts/endstone.exe)
        QDir parent = exeDir;
        for (int up = 0; up < 2; ++up, parent.cdUp()) {
            for (const QString &rel : {QStringLiteral("Scripts/python.exe"), QStringLiteral("bin/python3"), QStringLiteral("bin/python")}) {
                const QString cand = parent.filePath(rel);
                if (QFileInfo(cand).isFile())
                    return QFileInfo(cand).absoluteFilePath();
            }
        }
    }

    // Check common dedicated venv locations inside the server directory (never system Python).
    if (!def.directory.trimmed().isEmpty()) {
        const QDir root(def.directory);
        for (const QString &rel : {
                 QStringLiteral(".venv/Scripts/python.exe"),
                 QStringLiteral("venv/Scripts/python.exe"),
                 QStringLiteral("python/python.exe"),
                 QStringLiteral(".venv/bin/python"),
                 QStringLiteral(".venv/bin/python3"),
                 QStringLiteral("venv/bin/python"),
                 QStringLiteral("venv/bin/python3"),
                 QStringLiteral("python/bin/python3")
             }) {
            const QString cand = root.filePath(rel);
            if (QFileInfo(cand).isFile())
                return QFileInfo(cand).absoluteFilePath();
        }
    }
    return {};
}

EnvironmentProbe probeServerEnvironment(ServerProcess *server)
{
    EnvironmentProbe p;
#ifdef Q_OS_WIN
    p.osName = QStringLiteral("windows");
#elif defined(Q_OS_LINUX)
    p.osName = QStringLiteral("linux");
#else
    p.osName = normalizeOs(QSysInfo::kernelType());
#endif
    p.cpuArch = normalizeArch(QSysInfo::currentCpuArchitecture());

    if (!server)
        return p;

    p.hasServer = true;
    p.serverRunning = server->running();
    const auto &def = server->definition();
    p.isLeviLamina = !def.leviLamina.isEmpty();
    p.endstoneVersion = def.endstone.trimmed();
    p.pythonExecutable = resolveServerPython(server);

    // Check authenticated companion plugin list for active EndKeep verification.
    if (server->running() && server->companion().supports(QStringLiteral("plugins"))) {
        for (const auto &v : server->companion().plugins()) {
            const auto obj = v.toObject();
            const QString name = obj.value(QStringLiteral("name")).toString().toLower();
            if (name == QLatin1String("endkeep") || name == QLatin1String("endstone_endkeep") || name == QLatin1String("endstone-endkeep")) {
                p.activeInCompanion = true;
                if (p.installedVersion.isEmpty())
                    p.installedVersion = obj.value(QStringLiteral("version")).toString().trimmed();
                break;
            }
        }
    }

    // Query the dedicated server Python interpreter (never system Python) for version, glibc, and dist metadata.
    if (!p.pythonExecutable.isEmpty()) {
        QProcess proc;
        const QString script = QStringLiteral(
            "import sys, platform, importlib.metadata as m\n"
            "print('PY=' + '.'.join(map(str, sys.version_info[:3])))\n"
            "libc = platform.libc_ver()\n"
            "print('GLIBC=' + (libc[1] if libc[0].lower() == 'glibc' else ''))\n"
            "try:\n"
            "    print('ENDKEEP=' + m.version('endstone-endkeep'))\n"
            "except Exception:\n"
            "    print('ENDKEEP=')\n");
        proc.start(p.pythonExecutable, {QStringLiteral("-c"), script});
        if (proc.waitForStarted(3000) && proc.waitForFinished(5000) && proc.exitCode() == 0) {
            const QString out = QString::fromUtf8(proc.readAllStandardOutput());
            for (const QString &line : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const QString t = line.trimmed();
                if (t.startsWith(QStringLiteral("PY=")))
                    p.pythonVersion = t.mid(3).trimmed();
                else if (t.startsWith(QStringLiteral("GLIBC=")))
                    p.glibcVersion = t.mid(6).trimmed();
                else if (t.startsWith(QStringLiteral("ENDKEEP=")) && !t.mid(8).trimmed().isEmpty())
                    p.installedVersion = t.mid(8).trimmed();
            }
        }
    }
    return p;
}

EndKeepCompatibility evaluateCompatibility(const EnvironmentProbe &probe)
{
    EndKeepCompatibility c;
    c.pythonExecutable = probe.pythonExecutable;

    if (!probe.hasServer) {
        c.status = CompatibilityStatus::NoServer;
        c.statusLabel = QStringLiteral("No server selected");
        c.reason = QStringLiteral("Select an Endstone server to inspect EndKeep v0.7.0 compatibility.");
        return c;
    }

    if (probe.isLeviLamina) {
        c.status = CompatibilityStatus::Incompatible;
        c.statusLabel = QStringLiteral("Endstone only");
        c.reason = QStringLiteral("EndKeep is an Endstone Python plugin and cannot be installed directly on LeviLamina servers.");
        return c;
    }

    if (probe.activeInCompanion) {
        c.status = CompatibilityStatus::ActiveVerified;
        c.statusLabel = QStringLiteral("Active — verified after startup");
        c.reason = probe.installedVersion.isEmpty()
            ? QStringLiteral("EndKeep was reported as loaded by the authenticated server companion.")
            : QStringLiteral("EndKeep %1 was reported as loaded by the authenticated server companion.").arg(probe.installedVersion);
        return c;
    }

    if (!probe.installedVersion.isEmpty()) {
        c.status = CompatibilityStatus::InstalledRestartRequired;
        c.statusLabel = QStringLiteral("Installed — restart required");
        c.reason = QStringLiteral("EndKeep %1 is installed in the server Python environment. Restart the server when ready to activate it.")
                       .arg(probe.installedVersion);
        return c;
    }

    const QString os = normalizeOs(probe.osName);
    const QString arch = normalizeArch(probe.cpuArch);
    if (arch != QLatin1String("x86_64")) {
        c.status = CompatibilityStatus::Incompatible;
        c.statusLabel = QStringLiteral("Unsupported architecture");
        c.reason = QStringLiteral("EndKeep v0.7.0 publishes x86-64 wheels only (detected: %1).").arg(probe.cpuArch);
        return c;
    }
    if (os == QLatin1String("windows")) {
        c.assetName = QString::fromLatin1(kWindowsWheelName);
        c.expectedSha256 = QString::fromLatin1(kWindowsWheelSha256);
    } else if (os == QLatin1String("linux")) {
        const QVersionNumber glibc = parseCleanVersion(probe.glibcVersion);
        if (glibc.isNull() || QVersionNumber::compare(glibc, QVersionNumber(2, 34)) < 0) {
            c.status = CompatibilityStatus::Incompatible;
            c.statusLabel = QStringLiteral("glibc 2.34+ required");
            c.reason = probe.glibcVersion.isEmpty()
                ? QStringLiteral("Could not confirm glibc 2.34 or newer on this Linux environment.")
                : QStringLiteral("Detected glibc %1; EndKeep v0.7.0 Linux wheel requires glibc 2.34 or newer.").arg(probe.glibcVersion);
            return c;
        }
        c.assetName = QString::fromLatin1(kLinuxWheelName);
        c.expectedSha256 = QString::fromLatin1(kLinuxWheelSha256);
    } else {
        c.status = CompatibilityStatus::Incompatible;
        c.statusLabel = QStringLiteral("Unsupported OS");
        c.reason = QStringLiteral("EndKeep v0.7.0 supports Windows and Linux x86-64 only (detected: %1).").arg(probe.osName);
        return c;
    }
    c.downloadUrl = QString::fromLatin1(kDownloadBaseUrl) + c.assetName;

    const QVersionNumber endstoneVer = parseCleanVersion(probe.endstoneVersion);
    if (endstoneVer.isNull()) {
        c.status = CompatibilityStatus::Incompatible;
        c.statusLabel = QStringLiteral("Endstone required");
        c.reason = QStringLiteral("No compatible Endstone version (>=0.11,<0.12) was detected on this server.");
        return c;
    }
    if (!versionInRange(endstoneVer, QVersionNumber(0, 11, 0), QVersionNumber(0, 12, 0))) {
        c.status = CompatibilityStatus::Incompatible;
        c.statusLabel = QStringLiteral("Incompatible Endstone");
        c.reason = QStringLiteral("Detected Endstone %1; EndKeep v0.7.0 requires Endstone >=0.11,<0.12.").arg(probe.endstoneVersion);
        return c;
    }

    if (probe.pythonExecutable.isEmpty()) {
        c.status = CompatibilityStatus::Incompatible;
        c.statusLabel = QStringLiteral("Server Python unavailable");
        c.reason = QStringLiteral("Could not locate a dedicated Python interpreter for this server. Automatic installation will not fall back to system Python.");
        return c;
    }

    const QVersionNumber pyVer = parseCleanVersion(probe.pythonVersion);
    if (!versionInRange(pyVer, QVersionNumber(3, 12, 0), QVersionNumber(3, 16, 0))) {
        c.status = CompatibilityStatus::Incompatible;
        c.statusLabel = QStringLiteral("Incompatible Python");
        c.reason = probe.pythonVersion.isEmpty()
            ? QStringLiteral("Could not determine the server Python version (requires >=3.12,<3.16).")
            : QStringLiteral("Detected server Python %1; EndKeep v0.7.0 requires Python >=3.12,<3.16.").arg(probe.pythonVersion);
        return c;
    }

    if (probe.serverRunning) {
        c.status = CompatibilityStatus::ServerRunning;
        c.canInstall = false;
        c.statusLabel = QStringLiteral("Stop server to install");
        c.reason = QStringLiteral("Environment is compatible, but modifying server plugins while the server is running is unsafe. Stop the server gracefully first.");
        return c;
    }

    c.status = CompatibilityStatus::Compatible;
    c.canInstall = true;
    c.statusLabel = QStringLiteral("Compatible · Ready to install");
    c.reason = QStringLiteral("Compatible with Endstone %1 and server Python %2 (%3 / %4).")
                   .arg(probe.endstoneVersion, probe.pythonVersion, os, arch);
    return c;
}

bool isOfficialEndKeepUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0)
        return false;
    return url.toString(QUrl::FullyEncoded).startsWith(QLatin1String(kDownloadBaseUrl), Qt::CaseInsensitive);
}

QHash<QString, QString> parseSha256Sums(const QByteArray &data)
{
    QHash<QString, QString> out;
    static const QRegularExpression lineRe(QStringLiteral(R"(^([0-9a-fA-F]{64})\s+\*?([^\s]+)$)"));
    const QString text = QString::fromUtf8(data);
    for (const QString &line : text.split(QRegularExpression(QStringLiteral(R"(\r?\n)")), Qt::SkipEmptyParts)) {
        const auto m = lineRe.match(line.trimmed());
        if (m.hasMatch())
            out.insert(m.captured(2), m.captured(1).toLower());
    }
    return out;
}

bool verifyWheelIntegrity(const QString &wheelPath,
                          const QString &expectedAssetName,
                          const QHash<QString, QString> &sha256Sums,
                          const QString &pinnedSha256,
                          QString *error)
{
    if (expectedAssetName.isEmpty() || !sha256Sums.contains(expectedAssetName)) {
        if (error) *error = QStringLiteral("Official SHA256SUMS does not list asset '%1'.").arg(expectedAssetName);
        return false;
    }
    const QString authoritative = sha256Sums.value(expectedAssetName).toLower();
    if (!pinnedSha256.isEmpty() && authoritative != pinnedSha256.toLower()) {
        if (error) *error = QStringLiteral("Official SHA256SUMS checksum does not match pinned v0.7.0 digest for '%1'.").arg(expectedAssetName);
        return false;
    }
    const QString actual = fileSha256Hex(wheelPath);
    if (actual.isEmpty()) {
        if (error) *error = QStringLiteral("Could not compute SHA-256 of downloaded wheel.");
        return false;
    }
    if (actual != authoritative) {
        if (error) *error = QStringLiteral("Downloaded wheel SHA-256 mismatch (expected %1, got %2). Installation aborted.")
                                .arg(authoritative.left(16), actual.left(16));
        return false;
    }
    return true;
}

bool validateRepositorySeparation(const QString &managerBackupDir,
                                  const QString &endKeepRepoDir,
                                  QString *error)
{
    if (managerBackupDir.trimmed().isEmpty() || endKeepRepoDir.trimmed().isEmpty())
        return true;
    const QString a = serverPathKey(canonicalServerPath(managerBackupDir));
    const QString b = serverPathKey(canonicalServerPath(endKeepRepoDir));
    if (a.isEmpty() || b.isEmpty())
        return true;
    auto isNested = [](const QString &parent, const QString &child) {
        if (parent == child) return true;
        const QString prefix = parent.endsWith(QLatin1Char('/')) ? parent : (parent + QLatin1Char('/'));
        return child.startsWith(prefix);
    };
    if (isNested(a, b) || isNested(b, a)) {
        if (error) *error = QStringLiteral(
            "EndKeep's repository directory must be completely separate from Endstone Manager's backup directory "
            "to prevent recursive backups.");
        return false;
    }
    return true;
}

bool installStagedWheel(const QString &pythonExecutable,
                        const QString &wheelPath,
                        bool wasPreviouslyInstalled,
                        const CommandRunner &runner,
                        QString *error)
{
    const CommandRunner run = runner ? runner : defaultCommandRunner;
    if (pythonExecutable.trimmed().isEmpty() || wheelPath.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("Missing server Python interpreter or staged wheel path.");
        return false;
    }
    QString installOut;
    int rc = run(pythonExecutable,
                 {QStringLiteral("-m"), QStringLiteral("pip"), QStringLiteral("install"),
                  QStringLiteral("--no-input"), wheelPath},
                 &installOut);
    if (rc != 0 && installOut.contains(QStringLiteral("No module named pip"), Qt::CaseInsensitive)) {
        // Bootstrap pip inside the server's venv or fall back to uv if available.
        QString bootOut;
        if (run(pythonExecutable, {QStringLiteral("-m"), QStringLiteral("ensurepip"), QStringLiteral("--upgrade")}, &bootOut) == 0) {
            installOut.clear();
            rc = run(pythonExecutable,
                     {QStringLiteral("-m"), QStringLiteral("pip"), QStringLiteral("install"),
                      QStringLiteral("--no-input"), wheelPath},
                     &installOut);
        }
        if (rc != 0) {
            QString uvOut;
            const int uvRc = run(QStringLiteral("uv"),
                                 {QStringLiteral("pip"), QStringLiteral("install"),
                                  QStringLiteral("--python"), pythonExecutable, wheelPath},
                                 &uvOut);
            if (uvRc == 0) {
                rc = 0;
                installOut = uvOut;
            } else {
                installOut += QStringLiteral("\n") + uvOut;
            }
        }
    }
    if (rc != 0) {
        if (!wasPreviouslyInstalled) {
            QString rollbackOut;
            run(pythonExecutable,
                {QStringLiteral("-m"), QStringLiteral("pip"), QStringLiteral("uninstall"),
                 QStringLiteral("-y"), QStringLiteral("endstone-endkeep")},
                &rollbackOut);
        }
        if (error) *error = QStringLiteral("pip install failed (exit %1): %2").arg(rc).arg(installOut.left(400));
        return false;
    }

    QString verifyOut;
    const int vrc = run(pythonExecutable,
                        {QStringLiteral("-c"), QStringLiteral("import importlib.metadata as m; print(m.version('endstone-endkeep'))")},
                        &verifyOut);
    if (vrc != 0 || verifyOut.trimmed().isEmpty()) {
        if (!wasPreviouslyInstalled) {
            QString rollbackOut;
            run(pythonExecutable,
                {QStringLiteral("-m"), QStringLiteral("pip"), QStringLiteral("uninstall"),
                 QStringLiteral("-y"), QStringLiteral("endstone-endkeep")},
                &rollbackOut);
        }
        if (error) *error = QStringLiteral("Post-install verification failed: %1").arg(verifyOut.left(300));
        return false;
    }
    return true;
}

QString manualInstallInstructions(const EndKeepCompatibility &compat)
{
    QStringList lines;
    lines << QStringLiteral("EndKeep %1 — Independent Third-Party Endstone Plugin").arg(QLatin1String(kRecommendedTag));
    lines << QString::fromUtf8(kAttributionLine);
    lines << QString::fromUtf8(kLicenseNotice);
    lines << QStringLiteral("Repository: %1").arg(QLatin1String(kRepositoryUrl));
    lines << QStringLiteral("Release:    %1").arg(QLatin1String(kReleaseUrl));
    lines << QString{};
    lines << QStringLiteral("Requirements:");
    lines << QStringLiteral("  - Endstone >=0.11,<0.12");
    lines << QStringLiteral("  - Python >=3.12,<3.16");
    lines << QStringLiteral("  - Windows or Linux x86-64 (Linux requires glibc 2.34 or newer)");
    lines << QStringLiteral("  - Dependencies: zstandard>=0.23,<1, tomlkit>=0.13,<1");
    lines << QString{};
    if (!compat.assetName.isEmpty()) {
        lines << QStringLiteral("Manual installation (stop your server first):");
        lines << QStringLiteral("  1. Download %1 and SHA256SUMS from the official v0.7.0 release.").arg(compat.assetName);
        lines << QStringLiteral("  2. Verify the wheel SHA-256 matches %1.").arg(compat.expectedSha256);
        lines << QStringLiteral("  3. Run using your server's own Python interpreter:");
        lines << QStringLiteral("     <server-python> -m pip install %1").arg(compat.assetName);
        lines << QStringLiteral("  4. Start your server and run /backup status to confirm EndKeep loaded.");
    } else {
        lines << QStringLiteral("Manual installation:");
        lines << QStringLiteral("  Download the matching wheel from the official v0.7.0 release and verify SHA256SUMS before installing into a compatible Endstone Python environment.");
    }
    lines << QString{};
    lines << QStringLiteral("Important v0.7.0 & data-safety notes:");
    lines << QStringLiteral("  - Keep EndKeep's backup repository separate from Endstone Manager's backup directory.");
    lines << QStringLiteral("  - EndKeep primarily backs up the active world; server settings and plugins may need separate coverage.");
    lines << QStringLiteral("  - Storage savings vary by server; EndKeep maintains repository/raw/latest/work data that can use temporary disk space.");
    lines << QStringLiteral("  - v0.7.0 migrates config key commands.confirm_delete -> commands.require_confirmation.");
    lines << QStringLiteral("  - Restore-on-restart in v0.7.0 is documented for native Endstone only (not LeviStone or other compatibility layers).");
    return lines.join(QLatin1Char('\n'));
}

EndKeepInstaller::EndKeepInstaller(QObject *parent)
    : QObject(parent), network_(new QNetworkAccessManager(this))
{
}

EndKeepInstaller::~EndKeepInstaller()
{
    cancel();
}

void EndKeepInstaller::cancel()
{
    cancelled_ = true;
    if (reply_) {
        reply_->abort();
        reply_->deleteLater();
        reply_ = nullptr;
    }
    busy_ = false;
}

void EndKeepInstaller::finish(bool ok, const QString &message)
{
    busy_ = false;
    staging_.reset();
    emit finished(ok, message);
}

void EndKeepInstaller::start(const EndKeepCompatibility &compat)
{
    if (busy_)
        return;
    if (!compat.canInstall || !isOfficialEndKeepUrl(QUrl(compat.downloadUrl))) {
        emit finished(false, compat.reason.isEmpty() ? QStringLiteral("Environment is not eligible for automatic installation.") : compat.reason);
        return;
    }
    staging_ = std::make_unique<QTemporaryDir>();
    if (!staging_->isValid()) {
        emit finished(false, QStringLiteral("Could not create temporary staging directory."));
        return;
    }
    compat_ = compat;
    sums_.clear();
    wheelPath_.clear();
    cancelled_ = false;
    busy_ = true;

    emit progressChanged(QStringLiteral("Downloading official EndKeep v0.7.0 SHA256SUMS…"));
    QNetworkRequest req{QUrl(QString::fromLatin1(kSha256SumsUrl))};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("User-Agent", "EndstoneManager/1.8.0");
    reply_ = network_->get(req);
    connect(reply_, &QNetworkReply::finished, this, [this] {
        auto *r = reply_;
        reply_ = nullptr;
        if (!r) return;
        const QByteArray body = r->readAll();
        const auto err = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        if (cancelled_) { finish(false, QStringLiteral("Installation cancelled.")); return; }
        if (err != QNetworkReply::NoError) {
            finish(false, QStringLiteral("Failed to download SHA256SUMS: %1").arg(errStr));
            return;
        }
        sums_ = parseSha256Sums(body);
        if (!sums_.contains(compat_.assetName)) {
            finish(false, QStringLiteral("Official SHA256SUMS did not contain %1.").arg(compat_.assetName));
            return;
        }
        downloadWheel();
    });
}

void EndKeepInstaller::downloadWheel()
{
    const QUrl url(compat_.downloadUrl);
    if (!isOfficialEndKeepUrl(url)) {
        finish(false, QStringLiteral("Rejected non-official EndKeep download URL."));
        return;
    }
    emit progressChanged(QStringLiteral("Downloading %1…").arg(compat_.assetName));
    wheelPath_ = QDir(staging_->path()).filePath(compat_.assetName);
    QNetworkRequest req{url};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("User-Agent", "EndstoneManager/1.8.0");
    reply_ = network_->get(req);
    connect(reply_, &QNetworkReply::finished, this, [this] {
        auto *r = reply_;
        reply_ = nullptr;
        if (!r) return;
        const QByteArray bytes = r->readAll();
        const auto err = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        if (cancelled_) { finish(false, QStringLiteral("Installation cancelled.")); return; }
        if (err != QNetworkReply::NoError || bytes.isEmpty()) {
            finish(false, QStringLiteral("Failed to download wheel: %1").arg(errStr));
            return;
        }
        QFile f(wheelPath_);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(bytes) != bytes.size()) {
            finish(false, QStringLiteral("Could not write staged wheel file."));
            return;
        }
        f.close();
        emit progressChanged(QStringLiteral("Verifying wheel SHA-256 integrity…"));
        QString verifyErr;
        if (!verifyWheelIntegrity(wheelPath_, compat_.assetName, sums_, compat_.expectedSha256, &verifyErr)) {
            finish(false, verifyErr);
            return;
        }
        runInstall();
    });
}

void EndKeepInstaller::runInstall()
{
    emit progressChanged(QStringLiteral("Installing EndKeep v0.7.0 into server Python environment…"));
    const QString py = compat_.pythonExecutable;
    const QString whl = wheelPath_;
    auto *watcher = new QFutureWatcher<std::pair<bool, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const auto [ok, err] = watcher->result();
        watcher->deleteLater();
        if (ok)
            finish(true, QStringLiteral("Installed — restart required. Start the server and run /backup status to confirm EndKeep loaded."));
        else
            finish(false, err);
    });
    watcher->setFuture(QtConcurrent::run([py, whl]() -> std::pair<bool, QString> {
        QString err;
        const bool ok = installStagedWheel(py, whl, false, {}, &err);
        return {ok, err};
    }));
}

} // namespace endkeep
