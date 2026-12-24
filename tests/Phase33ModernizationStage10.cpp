#include "content/Backups.hpp"
#include "server/ServerDefinition.hpp"
#include "services/EndKeepService.hpp"
#include "ui/MainWindow.hpp"
#include "ui/components/EndKeepCard.hpp"
#include "ui/pages/MaintenancePage.hpp"
#include "ui/pages/WorldsWorkspace.hpp"

#include <QApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QLabel>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

namespace {

int failStage10(const QString &reason)
{
    std::fprintf(stderr, "Modernization Stage 10 test FAILED: %s\n", qPrintable(reason));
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
    pumpMs(320);
    const QPixmap shot = widget->grab();
    if (!shot.isNull())
        shot.save(QDir(dir).filePath(fileName), "PNG");
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(data) == data.size();
}

endkeep::EnvironmentProbe makeWinCompatibleProbe()
{
    endkeep::EnvironmentProbe p;
    p.hasServer = true;
    p.serverRunning = false;
    p.isLeviLamina = false;
    p.osName = QStringLiteral("windows");
    p.cpuArch = QStringLiteral("x86_64");
    p.endstoneVersion = QStringLiteral("0.11.18");
    p.pythonExecutable = QStringLiteral("C:/srv/venv/Scripts/python.exe");
    p.pythonVersion = QStringLiteral("3.12.8");
    return p;
}

} // namespace

int runPhase33ModernizationStage10(const QStringList &arguments)
{
    const int ssIdx = arguments.indexOf(QStringLiteral("--stage10-screenshots"));
    const QString screenshotDir = ssIdx >= 0 ? arguments.value(ssIdx + 1) : QString{};

    // 1. EndKeep compatibility matrix
    {
        // Windows x86-64 compatible
        const auto winOk = endkeep::evaluateCompatibility(makeWinCompatibleProbe());
        if (!winOk.canInstall || winOk.status != endkeep::CompatibilityStatus::Compatible
            || winOk.assetName != QLatin1String(endkeep::kWindowsWheelName)
            || winOk.expectedSha256 != QLatin1String(endkeep::kWindowsWheelSha256))
            return failStage10(QStringLiteral("Windows x64 compatible probe rejected or wrong wheel selected."));

        // Linux x86-64 with glibc 2.39 compatible
        auto linuxOkProbe = makeWinCompatibleProbe();
        linuxOkProbe.osName = QStringLiteral("linux");
        linuxOkProbe.glibcVersion = QStringLiteral("2.39");
        linuxOkProbe.pythonExecutable = QStringLiteral("/srv/venv/bin/python");
        const auto linuxOk = endkeep::evaluateCompatibility(linuxOkProbe);
        if (!linuxOk.canInstall || linuxOk.assetName != QLatin1String(endkeep::kLinuxWheelName)
            || linuxOk.expectedSha256 != QLatin1String(endkeep::kLinuxWheelSha256))
            return failStage10(QStringLiteral("Linux x64 glibc 2.39 probe rejected or wrong wheel selected."));

        // Linux glibc too old (< 2.34)
        auto linuxOld = linuxOkProbe;
        linuxOld.glibcVersion = QStringLiteral("2.31");
        if (endkeep::evaluateCompatibility(linuxOld).canInstall)
            return failStage10(QStringLiteral("Linux glibc 2.31 should be rejected."));

        // Linux unknown glibc
        auto linuxUnknown = linuxOkProbe;
        linuxUnknown.glibcVersion.clear();
        if (endkeep::evaluateCompatibility(linuxUnknown).canInstall)
            return failStage10(QStringLiteral("Linux with unknown glibc should be rejected."));

        // Endstone version out of range
        for (const QString &bad : {QStringLiteral(""), QStringLiteral("0.10.9"), QStringLiteral("0.12.0")}) {
            auto p = makeWinCompatibleProbe();
            p.endstoneVersion = bad;
            if (endkeep::evaluateCompatibility(p).canInstall)
                return failStage10(QStringLiteral("Endstone version '%1' should be rejected.").arg(bad));
        }

        // LeviLamina rejected
        auto levi = makeWinCompatibleProbe();
        levi.isLeviLamina = true;
        if (endkeep::evaluateCompatibility(levi).canInstall)
            return failStage10(QStringLiteral("LeviLamina server should be rejected."));

        // Python version out of range
        for (const QString &badPy : {QStringLiteral(""), QStringLiteral("3.11.9"), QStringLiteral("3.16.0")}) {
            auto p = makeWinCompatibleProbe();
            p.pythonVersion = badPy;
            if (endkeep::evaluateCompatibility(p).canInstall)
                return failStage10(QStringLiteral("Python version '%1' should be rejected.").arg(badPy));
        }

        // Missing server Python rejected (never falls back to system Python)
        auto noPy = makeWinCompatibleProbe();
        noPy.pythonExecutable.clear();
        if (endkeep::evaluateCompatibility(noPy).canInstall)
            return failStage10(QStringLiteral("Missing dedicated server Python should be rejected."));

        // Unsupported arch & OS rejected
        auto arm = makeWinCompatibleProbe();
        arm.cpuArch = QStringLiteral("arm64");
        if (endkeep::evaluateCompatibility(arm).canInstall)
            return failStage10(QStringLiteral("ARM64 architecture should be rejected."));

        auto mac = makeWinCompatibleProbe();
        mac.osName = QStringLiteral("darwin");
        if (endkeep::evaluateCompatibility(mac).canInstall)
            return failStage10(QStringLiteral("macOS should be rejected."));

        // Running server cannot install safely
        auto running = makeWinCompatibleProbe();
        running.serverRunning = true;
        const auto runRes = endkeep::evaluateCompatibility(running);
        if (runRes.canInstall || runRes.status != endkeep::CompatibilityStatus::ServerRunning)
            return failStage10(QStringLiteral("Running server must block automatic installation."));

        // InstalledRestartRequired vs ActiveVerified
        auto installed = makeWinCompatibleProbe();
        installed.installedVersion = QStringLiteral("0.7.0");
        const auto instRes = endkeep::evaluateCompatibility(installed);
        if (instRes.status != endkeep::CompatibilityStatus::InstalledRestartRequired
            || instRes.statusLabel != QStringLiteral("Installed — restart required"))
            return failStage10(QStringLiteral("Installed plugin before startup verification must report 'Installed — restart required'."));

        installed.activeInCompanion = true;
        const auto actRes = endkeep::evaluateCompatibility(installed);
        if (actRes.status != endkeep::CompatibilityStatus::ActiveVerified
            || actRes.statusLabel != QStringLiteral("Active — verified after startup"))
            return failStage10(QStringLiteral("Companion-confirmed plugin must report 'Active — verified after startup'."));
    }

    // 2. Official URL validation, SHA256SUMS parsing & wheel integrity
    {
        if (!endkeep::isOfficialEndKeepUrl(QUrl(QString::fromLatin1(endkeep::kDownloadBaseUrl) + QString::fromLatin1(endkeep::kWindowsWheelName))))
            return failStage10(QStringLiteral("Official HTTPS EndKeep wheel URL rejected."));
        if (endkeep::isOfficialEndKeepUrl(QUrl(QStringLiteral("http://github.com/ReallocAll/endkeep/releases/download/v0.7.0/test.whl"))))
            return failStage10(QStringLiteral("Insecure HTTP URL must be rejected."));
        if (endkeep::isOfficialEndKeepUrl(QUrl(QStringLiteral("https://evil.example.com/endstone_endkeep-0.7.0.whl"))))
            return failStage10(QStringLiteral("Non-official URL must be rejected."));

        QTemporaryDir dir;
        if (!dir.isValid())
            return failStage10(QStringLiteral("Failed to create temp dir for checksum test."));
        const QByteArray payload = "fake-wheel-bytes-for-sha256-test";
        const QString digest = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex()).toLower();
        const QString wheelPath = dir.filePath(QStringLiteral("test.whl"));
        if (!writeFile(wheelPath, payload))
            return failStage10(QStringLiteral("Failed to write test wheel."));
        const QByteArray sumsData = (digest + QStringLiteral("  test.whl\n")).toUtf8();
        const auto parsed = endkeep::parseSha256Sums(sumsData);
        if (parsed.value(QStringLiteral("test.whl")) != digest)
            return failStage10(QStringLiteral("parseSha256Sums failed."));

        QString err;
        if (!endkeep::verifyWheelIntegrity(wheelPath, QStringLiteral("test.whl"), parsed, digest, &err))
            return failStage10(QStringLiteral("verifyWheelIntegrity failed on valid file: %1").arg(err));
        if (endkeep::verifyWheelIntegrity(wheelPath, QStringLiteral("test.whl"), parsed, QString(64, QLatin1Char('0')), &err))
            return failStage10(QStringLiteral("verifyWheelIntegrity accepted mismatched pinned SHA-256."));
        if (endkeep::verifyWheelIntegrity(wheelPath, QStringLiteral("missing.whl"), parsed, digest, &err))
            return failStage10(QStringLiteral("verifyWheelIntegrity accepted unlisted asset."));
        writeFile(wheelPath, "tampered-wheel-bytes");
        if (endkeep::verifyWheelIntegrity(wheelPath, QStringLiteral("test.whl"), parsed, digest, &err))
            return failStage10(QStringLiteral("verifyWheelIntegrity accepted tampered file."));
    }

    // 3. Repository separation guard (prevents recursive backups)
    {
        QTemporaryDir root;
        const QString a = root.filePath(QStringLiteral("manager_backups"));
        const QString b = root.filePath(QStringLiteral("manager_backups/endkeep_inside"));
        const QString c = root.filePath(QStringLiteral("endkeep_backups"));
        QDir().mkpath(a);
        QDir().mkpath(b);
        QDir().mkpath(c);
        QString err;
        if (endkeep::validateRepositorySeparation(a, a, &err))
            return failStage10(QStringLiteral("Identical backup directories must be rejected."));
        if (endkeep::validateRepositorySeparation(a, b, &err))
            return failStage10(QStringLiteral("Nested backup directories must be rejected."));
        if (endkeep::validateRepositorySeparation(b, a, &err))
            return failStage10(QStringLiteral("Parent/child backup directories must be rejected."));
        if (!endkeep::validateRepositorySeparation(a, c, &err))
            return failStage10(QStringLiteral("Separate sibling backup directories must be accepted: %1").arg(err));
    }

    // 4. Mocked install & rollback verification (NOT claimed as real Endstone install)
    {
        int calls = 0;
        bool sawUninstall = false;
        QString err;
        const bool ok = endkeep::installStagedWheel(
            QStringLiteral("python"), QStringLiteral("wheel.whl"), false,
            [&](const QString &, const QStringList &args, QString *out) {
                ++calls;
                if (args.contains(QStringLiteral("install"))) { if (out) *out = QStringLiteral("ok"); return 0; }
                if (args.contains(QStringLiteral("-c"))) { if (out) *out = QStringLiteral("0.7.0"); return 0; }
                return 1;
            }, &err);
        if (!ok || calls != 2)
            return failStage10(QStringLiteral("Mocked install happy-path failed: %1").arg(err));

        // Failure triggers rollback when not previously installed
        sawUninstall = false;
        const bool failRes = endkeep::installStagedWheel(
            QStringLiteral("python"), QStringLiteral("wheel.whl"), false,
            [&](const QString &, const QStringList &args, QString *out) {
                if (args.contains(QStringLiteral("install"))) { if (out) *out = QStringLiteral("boom"); return 1; }
                if (args.contains(QStringLiteral("uninstall"))) { sawUninstall = true; return 0; }
                return 0;
            }, &err);
        if (failRes || !sawUninstall)
            return failStage10(QStringLiteral("Failed install did not trigger rollback uninstall."));

        // Previously installed plugin is NOT uninstalled on failed upgrade
        sawUninstall = false;
        const bool failUpgrade = endkeep::installStagedWheel(
            QStringLiteral("python"), QStringLiteral("wheel.whl"), true,
            [&](const QString &, const QStringList &args, QString *out) {
                if (args.contains(QStringLiteral("install"))) { if (out) *out = QStringLiteral("boom"); return 1; }
                if (args.contains(QStringLiteral("uninstall"))) { sawUninstall = true; return 0; }
                return 0;
            }, &err);
        if (failUpgrade || sawUninstall)
            return failStage10(QStringLiteral("Failed upgrade must not uninstall previously installed plugin."));
    }

    // 5. Existing Manager BackupRepository regression (independent of EndKeep)
    {
        QTemporaryDir base;
        const QString srvDir = base.filePath(QStringLiteral("server"));
        const QString repoDir = base.filePath(QStringLiteral("backups"));
        if (!writeFile(srvDir + QStringLiteral("/server.properties"), "server-name=Stage10Test\nlevel-name=World\n"))
            return failStage10(QStringLiteral("Failed to write backup fixture server.properties."));
        ServerDefinition s;
        s.id = QStringLiteral("stage10-backup-srv");
        s.name = QStringLiteral("Stage 10 Backup Server");
        s.directory = srvDir;
        content::BackupRepository repo(repoDir);
        content::BackupRequest req;
        req.kind = content::BackupKind::Configuration;
        req.description = QStringLiteral("Stage 10 regression backup");
        const auto created = repo.create(s, req);
        if (!created.error.isEmpty() || created.id.isEmpty())
            return failStage10(QStringLiteral("BackupRepository::create failed: %1").arg(created.error));
        const QString vErr = repo.verify(created.id, content::BackupCheck::Full);
        if (!vErr.isEmpty())
            return failStage10(QStringLiteral("BackupRepository::verify failed: %1").arg(vErr));
        QString lErr;
        const auto list = repo.backups(s.id, &lErr);
        if (!lErr.isEmpty() || list.size() != 1)
            return failStage10(QStringLiteral("BackupRepository::backups count mismatch."));
    }

    // 6. EndKeep Recommendation UI, mandatory ReallocAll attribution, MIT notice & Screenshots
    {
        QTemporaryDir dataDir;
        MainWindow window(nullptr, dataDir.path());
        window.resize(1280, 820);
        window.show();
        pumpMs(120);

        window.navigate(Page::Worlds, QStringLiteral("backups"));
        pumpMs(180);

        auto *attr = window.findChild<QLabel *>(QStringLiteral("endKeepAttributionLabel"));
        if (!attr)
            return failStage10(QStringLiteral("EndKeep attribution label not found in Backups tab."));
        const QString attrText = attr->text();
        if (!attrText.contains(QStringLiteral("Created and maintained by ReallocAll"))
            || !attrText.contains(QString::fromLatin1(endkeep::kRepositoryUrl))
            || !attrText.contains(QStringLiteral("MIT")))
            return failStage10(QStringLiteral("EndKeep attribution label missing mandatory ReallocAll/repo/MIT credit."));

        auto *title = window.findChild<QLabel *>(QStringLiteral("endKeepTitle"));
        if (!title || !title->text().contains(QStringLiteral("EndKeep v0.7.0")))
            return failStage10(QStringLiteral("EndKeep title missing 'EndKeep v0.7.0'."));

        // Verify details text mentions backup separation, v0.7.0 migration & native Endstone scope
        const QString instructions = endkeep::manualInstallInstructions(endkeep::evaluateCompatibility(makeWinCompatibleProbe()));
        for (const QString &needle : {
                 QStringLiteral("Created and maintained by ReallocAll"),
                 QStringLiteral("MIT License"),
                 QStringLiteral("commands.confirm_delete"),
                 QStringLiteral("commands.require_confirmation"),
                 QStringLiteral("LeviStone"),
                 QStringLiteral("separate from Endstone Manager")
             }) {
            if (!instructions.contains(needle))
                return failStage10(QStringLiteral("EndKeep instructions missing required note: %1").arg(needle));
        }

        if (!screenshotDir.isEmpty()) {
            window.light_ = false;
            window.applyAppearance();
            window.navigate(Page::Worlds, QStringLiteral("backups"));
            saveShot(&window, screenshotDir, QStringLiteral("backups-endkeep-dark.png"));

            window.navigate(Page::Dashboard);
            saveShot(&window, screenshotDir, QStringLiteral("dashboard-stage10-dark.png"));

            window.navigate(Page::Worlds, QStringLiteral("backups"));
            if (auto *card = window.findChild<QFrame *>(QStringLiteral("endKeepRecommendationCard"))) {
                // Trigger details dialog via Learn More button
                if (auto *learnBtn = card->findChild<QPushButton *>(QStringLiteral("endKeepLearnMoreButton"))) {
                    learnBtn->click();
                    if (auto *dlg = window.findChild<QDialog *>(QStringLiteral("endKeepDetailsDialog"))) {
                        saveShot(dlg, screenshotDir, QStringLiteral("endkeep-details-dark.png"));
                        dlg->close();
                    }
                }
            }

            window.light_ = true;
            window.applyAppearance();
            window.navigate(Page::Worlds, QStringLiteral("backups"));
            saveShot(&window, screenshotDir, QStringLiteral("backups-endkeep-light.png"));

            if (auto *card = window.findChild<QFrame *>(QStringLiteral("endKeepRecommendationCard"))) {
                if (auto *learnBtn = card->findChild<QPushButton *>(QStringLiteral("endKeepLearnMoreButton"))) {
                    learnBtn->click();
                    if (auto *dlg = window.findChild<QDialog *>(QStringLiteral("endKeepDetailsDialog"))) {
                        saveShot(dlg, screenshotDir, QStringLiteral("endkeep-details-light.png"));
                        dlg->close();
                    }
                }
            }
        }
        window.close();
    }

    std::printf("Modernization Stage 10 test PASSED.\n");
    return 0;
}
