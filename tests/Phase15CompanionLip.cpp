#include "companion/Frame.hpp"
#include "companion/WindowsCrypto.hpp"
#include "ipc/CompanionConnection.hpp"
#include "server/ServerDefinition.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/LipManager.hpp"
#include "services/LoaderCapabilities.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cstdio>

namespace {
int failPhase7(const QString &msg)
{
    std::fprintf(stderr, "Phase15CompanionLip FAILED: %s\n", qPrintable(msg));
    return 1;
}
} // namespace

int runPhase15CompanionLip()
{
    // 1. RFC 2104 HMAC-SHA-256 test vector (key = 0x0b * 20, data = "Hi There")
    const std::string key(20, '\x0b');
    const std::string mac = bridge::crypto::hmacSha256Hex(key, "Hi There");
    if (mac != "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7")
        return failPhase7(QStringLiteral("RFC 2104 HMAC-SHA-256 vector mismatch: %1").arg(QString::fromStdString(mac)));

    const std::string r1 = bridge::randomHex();
    const std::string r2 = bridge::randomHex();
    if (r1.size() != 64 || r2.size() != 64 || r1 == r2 || !bridge::hex(r1, 64))
        return failPhase7("Cross-platform CSPRNG randomHex failed 64-hex uniqueness check");

    // 2. Protocol v1 & v2 transcript isolation
    const std::string tV1 = bridge::transcript("server", "srv1", "sess1", r1, r2, 1);
    const std::string tV2 = bridge::transcript("server", "srv1", "sess1", r1, r2, 2);
    if (tV1 == tV2 || !bridge::isSupportedProtocol(1) || !bridge::isSupportedProtocol(2)
        || bridge::isSupportedProtocol(99)) {
        return failPhase7("Protocol v1/v2 version support or transcript separation failed");
    }

    // 3. CompanionConnection Protocol v2 default state & accessor sanity
    CompanionConnection conn;
    if (conn.protocolVersion() != bridge::version || !conn.peerLoader().isEmpty())
        return failPhase7("CompanionConnection initial state mismatch");

    // 4. LipManager validation & protection rules
    QString err;
    if (!validateLipPackageSpec("github.com/LiteLDev/LeviOptimize@0.18.0", &err)
        || !validateLipPackageSpec("github.com/EndstoneMC/LeviStone#win-x64", &err)) {
        return failPhase7("Valid Lip package spec rejected: " + err);
    }
    for (const char *raw : {"--dry-run", "github.com/foo/../bar", "github.com/foo/bar;calc", "arbitrary-pkg", ""}) {
        const QString bad = QString::fromLatin1(raw);
        if (validateLipPackageSpec(bad, &err))
            return failPhase7("Unsafe Lip spec accepted: " + bad);
    }
    if (!isProtectedCoreLipPackage("github.com/LiteLDev/LeviLamina")
        || !isProtectedCoreLipPackage("github.com/LiteLDev/bds#26.60")
        || isProtectedCoreLipPackage("github.com/LiteLDev/LeviOptimize")) {
        return failPhase7("Core runtime protection classification incorrect");
    }

    // Check unconfirmed execution block
    LipOperationPlan fakePlan;
    fakePlan.packageSpec = QStringLiteral("github.com/LiteLDev/LeviOptimize");
    if (executeLipPlan({}, {}, fakePlan, false).isEmpty())
        return failPhase7("executeLipPlan permitted mutation without user confirmation");

    // 5. .lip/state.json parsing & ownership tracking
    QTemporaryDir tmp;
    if (!tmp.isValid() || !QDir(tmp.path()).mkpath(".lip"))
        return failPhase7("Could not create temporary Lip workspace");
    QFile stateFile(QDir(tmp.path()).filePath(".lip/state.json"));
    if (!stateFile.open(QIODevice::WriteOnly))
        return failPhase7("Could not write mock .lip/state.json");
    stateFile.write(R"({
        "format": 4,
        "side": "server",
        "platform": "win-x64",
        "packages": {
            "github.com/LiteLDev/LeviLamina": {"version": "26.60.14", "explicit_installed": true},
            "github.com/LiteLDev/LeviOptimize": {"version": "0.18.0", "explicit_installed": true},
            "github.com/EndstoneMC/LeviStone": {"version": "0.11.0", "explicit_installed": true}
        }
    })");
    stateFile.close();

    QString listErr;
    const auto pkgs = listInstalledLipPackages(tmp.path(), &listErr);
    if (!listErr.isEmpty() || pkgs.size() != 3)
        return failPhase7(QStringLiteral("listInstalledLipPackages failed: %1 (count=%2)").arg(listErr).arg(pkgs.size()));
    bool sawOpt = false, sawLevi = false, sawStone = false;
    for (const auto &p : pkgs) {
        if (p.spec.contains("LeviOptimize") && p.category == "Performance") sawOpt = true;
        if (p.spec.contains("LeviLamina") && p.lockedCore) sawLevi = true;
        if (p.spec.contains("LeviStone") && p.category == "Python Plugin Bridge") sawStone = true;
    }
    if (!sawOpt || !sawLevi || !sawStone)
        return failPhase7("Lip ownership category or lockedCore classification mismatch");

    // 6. Curated mods & LoaderCapability matrix guarantees
    bool stoneFlaggedPythonOnly = false;
    for (const auto &c : curatedLeviLaminaMods()) {
        if (c.id.contains("LeviStone") && c.pythonOnlyEndstoneBridge)
            stoneFlaggedPythonOnly = true;
    }
    if (!stoneFlaggedPythonOnly)
        return failPhase7("Curated LeviStone failed Python-only boundary flag");

    const auto matrix = inspectLoaderCapabilities();
    bool sawLinuxEndstone = false, sawLinuxLeviUnsupported = false, sawWineDisabled = false, sawWinLeviSafe = false;
    for (const auto &entry : matrix) {
        if (entry.loader == LoaderKind::Endstone && entry.platform.contains("Linux") && entry.companionSupported)
            sawLinuxEndstone = true;
        if (entry.loader == LoaderKind::LeviLamina && entry.platform.contains("Native")
            && entry.support == PlatformSupport::UnsupportedNative)
            sawLinuxLeviUnsupported = true;
        if (entry.loader == LoaderKind::LeviLamina && entry.platform.contains("Wine")
            && entry.support == PlatformSupport::ExperimentalExternalEmulation && !entry.companionSupported)
            sawWineDisabled = true;
        if (entry.loader == LoaderKind::LeviLamina && entry.platform == "Windows x64"
            && !entry.liveDbBackupSupported && !entry.nativeEndstoneDllsSupported)
            sawWinLeviSafe = true;
    }
    if (!sawLinuxEndstone || !sawLinuxLeviUnsupported || !sawWineDisabled || !sawWinLeviSafe)
        return failPhase7("Loader capability matrix violated platform or ABI safety boundaries");

    std::fprintf(stderr, "Phase15CompanionLip PASSED (HMAC-SHA256 RFC2104, Protocol v1/v2, Lip spec guard, .lip/state.json %lld pkgs, & loader capability matrix verified).\n",
                 static_cast<long long>(pkgs.size()));
    return 0;
}
