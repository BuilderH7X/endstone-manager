#include "services/LipManager.hpp"
#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "platform/ProcessTree.hpp"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>

namespace {
constexpr qsizetype maxLipOutput = 256 * 1024;
constexpr auto lipExeDigest = "4a1b587d26821324deebac85fa55bba866047249eaaf3d8b7ab440991e16e4ec";

QString trLip(const char *text)
{
    return QCoreApplication::translate("LipManager", text);
}

QString normalizeSpecBase(const QString &spec)
{
    return spec.section('@', 0, 0).section('#', 0, 0).trimmed();
}
} // namespace

bool validateLipPackageSpec(const QString &spec, QString *error)
{
    const QString trimmed = spec.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 160 || trimmed.startsWith('-')
        || trimmed.contains(QLatin1String(".."))) {
        if (error) *error = trLip("Invalid Lip package specification.");
        return false;
    }
    static const QRegularExpression re(
        QStringLiteral(R"(^github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+(?:#[A-Za-z0-9_.-]+)?(?:@[A-Za-z0-9_.+-]+)?$)"));
    if (!re.match(trimmed).hasMatch()) {
        if (error) *error = trLip("Lip package spec must match github.com/owner/repo[#variant][@version].");
        return false;
    }
    return true;
}

bool isProtectedCoreLipPackage(const QString &spec)
{
    const QString base = normalizeSpecBase(spec);
    return base.compare(QLatin1String("github.com/LiteLDev/bds"), Qt::CaseInsensitive) == 0
        || base.compare(QLatin1String("github.com/LiteLDev/LeviLamina"), Qt::CaseInsensitive) == 0
        || base.compare(QLatin1String("github.com/LiteLDev/PreLoader"), Qt::CaseInsensitive) == 0
        || base.compare(QLatin1String("github.com/LiteLDev/PeEditor"), Qt::CaseInsensitive) == 0;
}

QList<LipInstalledPackage> listInstalledLipPackages(const QString &workspace, QString *error)
{
    QList<LipInstalledPackage> list;
    const QString rel = QStringLiteral(".lip/state.json");
    if (!QDir::isAbsolutePath(workspace) || !content::pathWithoutLinks(workspace, rel)) {
        if (error) *error = trLip("Selected workspace path or .lip/state.json link check is invalid.");
        return list;
    }
    const QString statePath = QDir(workspace).filePath(rel);
    if (!QFileInfo::exists(statePath)) {
        if (error) *error = trLip("No Lip installation state (.lip/state.json) found in this workspace.");
        return list;
    }
    const QByteArray raw = content::boundedRead(statePath, 4 * 1024 * 1024);
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = trLip("Could not parse .lip/state.json.");
        return list;
    }
    const QJsonObject root = doc.object();
    if (root.value("format").toInt() != 4 || root.value("side").toString() != "server") {
        if (error) *error = trLip("Unsupported Lip state format or non-server workspace.");
        return list;
    }
    const QJsonValue pkgsVal = root.value("packages");
    if (pkgsVal.isObject()) {
        const QJsonObject pkgs = pkgsVal.toObject();
        for (auto it = pkgs.constBegin(); it != pkgs.constEnd(); ++it) {
            const QJsonObject obj = it.value().toObject();
            LipInstalledPackage p;
            p.spec = it.key();
            p.version = obj.value("version").toString();
            p.lockedCore = isProtectedCoreLipPackage(p.spec);
            p.explicitRoot = obj.value("explicit_installed").toBool(true);
            if (p.spec.contains("LeviOptimize", Qt::CaseInsensitive))
                p.category = QStringLiteral("Performance");
            else if (p.spec.contains("LeviAntiCheat", Qt::CaseInsensitive))
                p.category = QStringLiteral("Protection & Anti-Cheat");
            else if (p.spec.contains("LeviStone", Qt::CaseInsensitive))
                p.category = QStringLiteral("Python Plugin Bridge");
            else
                p.category = p.lockedCore ? QStringLiteral("Core Runtime") : QStringLiteral("Mod");
            list.append(std::move(p));
        }
    }
    return list;
}

QList<LipCuratedEntry> curatedLeviLaminaMods()
{
    return {
        {QStringLiteral("github.com/LiteLDev/LeviOptimize"), QStringLiteral("LeviOptimize"),
         QStringLiteral("Performance"), QStringLiteral("0.18.0"),
         trLip("Reviewed LeviLamina server optimization mod. Measure matched baseline vs. candidate FPS/MSPT directly rather than assuming universal TPS scaling."),
         false},
        {QStringLiteral("github.com/LiteLDev/LeviAntiCheat"), QStringLiteral("LeviAntiCheat"),
         QStringLiteral("Protection & Anti-Cheat"), QStringLiteral("0.18.0"),
         trLip("Verified native LeviLamina anti-cheat mod. Keeps online-mode authentication and unrelated server protections active."),
         false},
        {QStringLiteral("github.com/EndstoneMC/LeviStone"), QStringLiteral("LeviStone"),
         QStringLiteral("Python Plugin Bridge"), QStringLiteral("0.11.x"),
         trLip("Enables Python Endstone plugins inside LeviLamina; does NOT provide native C++ Endstone DLL ABI compatibility (e.g. endstone_optimizer.dll)."),
         true}
    };
}

namespace {
QString findVerifiedLipExe(const QString &cacheRoot, QString *error)
{
#ifndef Q_OS_WIN
    Q_UNUSED(cacheRoot);
    if (error) *error = trLip("Automated Lip mod installation currently targets verified Windows x64 workspaces.");
    return {};
#else
    const QDir cache(QDir(cacheRoot).filePath("lip-0.48.0-win-x64"));
    const QString exe = cache.filePath("lip.exe");
    if (!content::pathWithoutLinks(cache.path(), "lip.exe")
        || content::sha256File(exe, 20 * 1024 * 1024) != QByteArray(lipExeDigest)) {
        if (error) *error = trLip("Verified lip.exe not found in cache (%1). Run LeviLamina setup preview first.").arg(cache.path());
        return {};
    }
    return exe;
#endif
}

NetResult execLipCommand(const QString &exe, const QString &workspace, const QStringList &args, int timeoutMs)
{
    QProcess process;
    ProcessTree tree;
    process.setWorkingDirectory(workspace);
    process.setProcessChannelMode(QProcess::MergedChannels);
    if (!tree.prepare(process)) return {{}, trLip("Could not isolate the Lip process.")};
    process.start(exe, args);
    if (!process.waitForStarted(5000)) return {{}, trLip("Failed to start verified lip executable.")};
    tree.started(process.processId());
    process.closeWriteChannel();

    const QDeadlineTimer deadline(timeoutMs);
    QByteArray out;
    while (process.state() != QProcess::NotRunning && !deadline.hasExpired() && out.size() <= maxLipOutput) {
        process.waitForReadyRead(250);
        out += process.read(maxLipOutput + 1 - out.size());
    }
    if (process.state() != QProcess::NotRunning) {
        tree.terminate();
        process.kill();
        process.waitForFinished(2000);
        return {{}, trLip("Lip operation timed out or exceeded log limits.")};
    }
    out += process.read(maxLipOutput + 1 - out.size());
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        return {{}, trLip("Lip exited with code %1: %2").arg(process.exitCode()).arg(QString::fromUtf8(out).right(1200))};
    }
    return {out, {}};
}
} // namespace

LipOperationPlan previewLipOperation(const QString &cacheRoot,
                                     const QString &workspace,
                                     LipOperationPlan::Action action,
                                     const QString &packageSpec)
{
    LipOperationPlan plan;
    plan.action = action;
    plan.packageSpec = packageSpec.trimmed();

    QString err;
    if (!plan.packageSpec.isEmpty() || action != LipOperationPlan::Action::Update) {
        if (!validateLipPackageSpec(plan.packageSpec, &err)) {
            plan.error = err;
            return plan;
        }
    }
    if (action == LipOperationPlan::Action::Uninstall && isProtectedCoreLipPackage(plan.packageSpec)) {
        plan.error = trLip("Core bds / LeviLamina / PreLoader / PeEditor packages cannot be removed through mod management.");
        return plan;
    }

    QString stateErr;
    (void)listInstalledLipPackages(workspace, &stateErr);
    if (!stateErr.isEmpty()) {
        plan.error = stateErr;
        return plan;
    }

    const QString exe = findVerifiedLipExe(cacheRoot, &err);
    if (exe.isEmpty()) {
        plan.error = err;
        return plan;
    }

    QStringList args;
    if (action == LipOperationPlan::Action::Install)
        args = {"install", "--dry-run", plan.packageSpec};
    else if (action == LipOperationPlan::Action::Uninstall)
        args = {"uninstall", "--dry-run", plan.packageSpec};
    else
        args = plan.packageSpec.isEmpty() ? QStringList{"update", "--dry-run"} : QStringList{"update", "--dry-run", plan.packageSpec};

    const NetResult res = execLipCommand(exe, workspace, args, 180000);
    if (!res.error.isEmpty()) {
        plan.error = res.error;
        return plan;
    }
    plan.dryRunOutput = QString::fromUtf8(res.bytes);
    plan.summaryLines = plan.dryRunOutput.split('\n', Qt::SkipEmptyParts);
    return plan;
}

QString executeLipPlan(const QString &cacheRoot,
                       const QString &workspace,
                       const LipOperationPlan &plan,
                       bool userConfirmed)
{
    if (!userConfirmed)
        return trLip("Lip package mutation requires explicit operator confirmation.");
    if (!plan.error.isEmpty())
        return plan.error;

    QString err;
    if (!plan.packageSpec.isEmpty() || plan.action != LipOperationPlan::Action::Update) {
        if (!validateLipPackageSpec(plan.packageSpec, &err))
            return err;
    }
    if (plan.action == LipOperationPlan::Action::Uninstall && isProtectedCoreLipPackage(plan.packageSpec))
        return trLip("Core runtime packages are protected from mod removal.");

    const QString exe = findVerifiedLipExe(cacheRoot, &err);
    if (exe.isEmpty())
        return err;

    QLockFile lock(QDir(workspace).filePath(".endstone-manager-lip.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1000))
        return trLip("Another Lip operation holds the workspace lock.");

    const auto preBackup = content::readConfig(workspace, QStringLiteral(".lip/state.json"), true);
    if (!preBackup.error.isEmpty())
        return preBackup.error;

    QStringList args;
    if (plan.action == LipOperationPlan::Action::Install)
        args = {"install", "--yes", plan.packageSpec};
    else if (plan.action == LipOperationPlan::Action::Uninstall)
        args = {"uninstall", "--yes", plan.packageSpec};
    else
        args = plan.packageSpec.isEmpty() ? QStringList{"update", "--yes"} : QStringList{"update", "--yes", plan.packageSpec};

    const NetResult execRes = execLipCommand(exe, workspace, args, 240000);
    if (!execRes.error.isEmpty())
        return execRes.error;

    // Verify post-execution state parses cleanly; restore prior state.json record if corrupted.
    QString parseErr;
    (void)listInstalledLipPackages(workspace, &parseErr);
    if (!parseErr.isEmpty()) {
        QSaveFile restore(QDir(workspace).filePath(".lip/state.json"));
        if (restore.open(QIODevice::WriteOnly) && restore.write(preBackup.original) == preBackup.original.size())
            restore.commit();
        return trLip("Post-install Lip state verification failed: %1").arg(parseErr);
    }
    return {};
}
