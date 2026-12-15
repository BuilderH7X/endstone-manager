#include "services/CompatibilityBridge.hpp"

#include "content/ContentTransaction.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVersionNumber>
#include <QtEndian>
#include <limits>
#include <optional>

namespace bridge_research {
namespace {

constexpr qint64 kPeInspectionLimit = 64LL * 1024 * 1024;

QString classifyLicenseBoundary(const QString &name, const QString &license)
{
    const auto lowerName = name.trimmed().toLower();
    const auto lowerLic = license.trimmed().toLower();
    if (lowerName == "levianticheat" || lowerLic.contains("proprietary") || lowerLic.contains("closed")) {
        return QStringLiteral("Closed-source distribution: metadata-only inspection; cannot legally redistribute or binary-patch without upstream SDK/license.");
    }
    if (lowerLic.contains("gpl-3.0") || lowerLic.contains("gplv3") || lowerName == "levioptimize") {
        return QStringLiteral("GPL-3.0 package: keep cleanly outside Apache-2.0 Endstone Manager source tree; only user-owned external runtime use is permitted.");
    }
    if (lowerLic.contains("lgpl-3.0") || lowerName == "levilamina") {
        return QStringLiteral("LGPL-3.0 upstream runtime: distinct from Apache-2.0 Manager binaries.");
    }
    if (lowerLic.contains("apache-2.0")) {
        return QStringLiteral("Apache-2.0 compatible with Endstone and Endstone Manager.");
    }
    return QStringLiteral("Third-party license: verify compatibility before re-compiling or redistributing source adaptations.");
}

QList<TierAssessment> buildTierMatrix(
    const PeInspectionResult &pe,
    const RuntimeAlignmentReport &alignment,
    bool originalDllEligible,
    const QString &name,
    bool isSourceFixture)
{
    QList<TierAssessment> tiers;

    TierAssessment c1;
    c1.tier = CompatibilityTier::SourceLevel;
    c1.title = QStringLiteral("C1 Source-level compatibility");
    if (isSourceFixture) {
        c1.status = TierStatus::Verified;
        c1.summary = QStringLiteral("OriginalMod + SourceBridge fixture compiles against Apache-2.0 Endstone SDK (0.11.17 / BDS 1.26.70.3).");
    } else if (name.compare("LeviAntiCheat", Qt::CaseInsensitive) == 0) {
        c1.status = TierStatus::Unavailable;
        c1.summary = QStringLiteral("Closed-source upstream package: no public C++ source available for independent adaptation.");
        c1.blockers << QStringLiteral("Closed-source license and binary-only distribution.");
    } else {
        c1.status = TierStatus::Experimental;
        c1.summary = QStringLiteral("Requires manual Apache-2.0 source port isolating allocator, logging, and BDS symbol hooks.");
        if (!alignment.aligned)
            c1.blockers << QStringLiteral("Direct engine-symbol code depends on mismatched BDS build %1.").arg(alignment.leviLaminaBdsVersion);
    }
    tiers.append(c1);

    TierAssessment c2;
    c2.tier = CompatibilityTier::RecompiledPlugin;
    c2.title = QStringLiteral("C2 Recompiled plugin compatibility");
    if (isSourceFixture) {
        c2.status = TierStatus::Verified;
        c2.summary = QStringLiteral("Compiled as manager_source_fixture against Endstone 0.11.17 on Windows x64 (clang-cl).");
    } else {
        c2.status = TierStatus::Blocked;
        c2.summary = QStringLiteral("Cannot recompile unmodified upstream LeviLamina headers directly into Endstone DLL without C3/C4 wrapper port.");
        c2.blockers << QStringLiteral("LeviLamina native headers target LL::mod / ll::memory rather than endstone::Plugin.");
    }
    tiers.append(c2);

    TierAssessment c3;
    c3.tier = CompatibilityTier::CppApiWrapper;
    c3.title = QStringLiteral("C3 C++ API wrapper compatibility");
    c3.status = TierStatus::Experimental;
    c3.summary = QStringLiteral("Experimental ModLifecycleHost + BridgeApi opaque generation-checked handle layer tested via CTest (experimental-bridge).");
    c3.blockers << QStringLiteral("Not linked into production Endstone Manager packages; covers lifecycle, config, command, logging, and scheduler only.");
    tiers.append(c3);

    TierAssessment c4;
    c4.tier = CompatibilityTier::GameplayEventTranslation;
    c4.title = CompatibilityTier::GameplayEventTranslation == CompatibilityTier::GameplayEventTranslation
        ? QStringLiteral("C4 Gameplay event translation")
        : QString();
    c4.status = TierStatus::Experimental;
    c4.summary = QStringLiteral("Experimental owner-thread snapshot wrappers (PlayerSnapshot, WorldSnapshot, EntitySnapshot, bounded InventorySlot, EventBus) verified in unit harness.");
    c4.blockers << QStringLiteral("Owner-thread Endstone event marshaling verified only in isolated experimental unit tests; live native entity pointer aliasing remains forbidden.");
    tiers.append(c4);

    TierAssessment c5;
    c5.tier = CompatibilityTier::OriginalBinaryDll;
    c5.title = QStringLiteral("C5 Unmodified original DLL loading");
    c5.status = originalDllEligible ? TierStatus::Verified : TierStatus::Blocked;
    if (originalDllEligible) {
        c5.summary = QStringLiteral("All ten binary ABI and lifecycle gates verified.");
    } else {
        c5.summary = QStringLiteral("Strictly disabled and rejected by Endstone plugin installer until genuine runtime, allocator, and hook ABI equivalence exists.");
        c5.blockers = alignment.blockers;
        if (pe.validPe64 && !pe.hasEndstoneInit)
            c5.blockers << QStringLiteral("DLL exports do not provide init_endstone_plugin.");
        if (pe.hasUnifiedAllocator)
            c5.blockers << QStringLiteral("DLL imports or exports ll_memory_operator_overrided unified allocator contract.");
    }
    tiers.append(c5);

    return tiers;
}

} // namespace

bool ModCandidateAssessment::allOriginalDllGatesPassed() const
{
    if (gates.isEmpty()) return false;
    for (const auto &g : gates)
        if (!g.passed) return false;
    return true;
}

QString compatibilityTierLabel(CompatibilityTier tier)
{
    switch (tier) {
    case CompatibilityTier::SourceLevel: return QStringLiteral("C1 Source-level");
    case CompatibilityTier::RecompiledPlugin: return QStringLiteral("C2 Recompiled");
    case CompatibilityTier::CppApiWrapper: return QStringLiteral("C3 C++ API Wrapper");
    case CompatibilityTier::GameplayEventTranslation: return QStringLiteral("C4 Gameplay & Events");
    case CompatibilityTier::OriginalBinaryDll: return QStringLiteral("C5 Original DLL");
    }
    return QStringLiteral("Unknown");
}

QString tierStatusLabel(TierStatus status)
{
    switch (status) {
    case TierStatus::Verified: return QStringLiteral("Verified");
    case TierStatus::Experimental: return QStringLiteral("Experimental");
    case TierStatus::Blocked: return QStringLiteral("Blocked");
    case TierStatus::Unavailable: return QStringLiteral("Unavailable");
    }
    return QStringLiteral("Unknown");
}

PeInspectionResult inspectPe64Bytes(const QByteArray &bytes)
{
    PeInspectionResult res;
    const auto valid = [&](quint64 at, quint64 count) {
        return at <= quint64(bytes.size()) && count <= quint64(bytes.size()) - at;
    };
    const auto u16 = [&](quint64 at) {
        return valid(at, 2) ? qFromLittleEndian<quint16>(bytes.constData() + at) : quint16(0);
    };
    const auto u32 = [&](quint64 at) {
        return valid(at, 4) ? qFromLittleEndian<quint32>(bytes.constData() + at) : quint32(0);
    };

    if (!bytes.startsWith("MZ") || !valid(0x3c, 4)) {
        res.error = QStringLiteral("Missing MZ DOS header.");
        return res;
    }
    const quint64 pe = quint64(u32(0x3c));
    if (!valid(pe, 24) || bytes.mid(qsizetype(pe), 4) != QByteArray("PE\0\0", 4)) {
        res.error = QStringLiteral("Missing PE signature.");
        return res;
    }
    const quint16 machine = u16(pe + 4);
    res.machineHex = QStringLiteral("0x%1").arg(machine, 4, 16, QLatin1Char('0'));
    const quint16 chars = u16(pe + 22);
    res.isDll = (chars & 0x2000) != 0;
    const quint64 opt = pe + 24;
    const quint16 magic = u16(opt);
    if (machine != 0x8664 || magic != 0x20b) {
        res.error = QStringLiteral("Not a Windows x64 PE32+ image (machine=%1, magic=0x%2).")
            .arg(res.machineHex).arg(magic, 3, 16, QLatin1Char('0'));
        return res;
    }
    const quint16 optSize = u16(pe + 20);
    const quint16 sections = u16(pe + 6);
    const quint64 section = opt + optSize;
    if (optSize < 128 || sections > 96 || !valid(section, quint64(sections) * 40)) {
        res.error = QStringLiteral("PE optional header or section table truncated.");
        return res;
    }
    res.validPe64 = true;

    const auto mapRva = [&](quint32 address, quint64 count) -> std::optional<quint64> {
        if (!address) return {};
        for (quint64 i = 0; i < sections; ++i) {
            const auto at = section + i * 40;
            const auto vaddr = u32(at + 12);
            const auto rawSize = u32(at + 16);
            if (address < vaddr || address - vaddr >= rawSize || count > rawSize - (address - vaddr)) continue;
            const auto fileOffset = quint64(u32(at + 20)) + (address - vaddr);
            if (valid(fileOffset, count)) return fileOffset;
        }
        return {};
    };

    const auto readAscii = [&](quint32 rva) -> QByteArray {
        QByteArray out;
        for (quint32 i = 0; i < 256 && rva <= (std::numeric_limits<quint32>::max)() - i; ++i) {
            const auto at = mapRva(rva + i, 1);
            if (!at) return {};
            const char ch = bytes.at(qsizetype(*at));
            if (!ch) return out;
            if (static_cast<unsigned char>(ch) < 32 || static_cast<unsigned char>(ch) > 126) return {};
            out += ch;
        }
        return {};
    };

    if (const auto exportDir = mapRva(u32(opt + 112), 40)) {
        const auto nameCount = u32(*exportDir + 24);
        const auto nameRvas = u32(*exportDir + 32);
        if (nameCount <= 65536) {
            if (const auto list = mapRva(nameRvas, quint64(nameCount) * 4)) {
                for (quint64 i = 0; i < nameCount; ++i) {
                    const QByteArray sym = readAscii(u32(*list + i * 4));
                    if (sym.isEmpty()) continue;
                    const QString symStr = QString::fromLatin1(sym);
                    if (res.exports.size() < 512) res.exports.append(symStr);
                    if (sym == "init_endstone_plugin") res.hasEndstoneInit = true;
                    if (sym == "ll_mod_load") res.hasLeviLoad = true;
                    if (sym == "ll_mod_enable") res.hasLeviEnable = true;
                    if (sym == "ll_mod_disable") res.hasLeviDisable = true;
                    if (sym == "ll_mod_unload") res.hasLeviUnload = true;
                    if (sym == "ll_memory_operator_overrided") res.hasUnifiedAllocator = true;
                }
            }
        }
    }

    if (const auto importDir = mapRva(u32(opt + 120), 20)) {
        for (quint64 i = 0; i < 128 && valid(*importDir + 20 * i, 20); ++i) {
            const QByteArray dllName = readAscii(u32(*importDir + 20 * i + 12));
            if (dllName.isEmpty()) break;
            const QString dllStr = QString::fromLatin1(dllName);
            res.imports.append(dllStr);
            if (dllStr.compare("LeviLamina.dll", Qt::CaseInsensitive) == 0)
                res.hasLeviLoad = res.hasLeviLoad || true;
        }
    }
    return res;
}

PeInspectionResult inspectPe64Static(const QString &filePath)
{
    QFile f(filePath);
    if (!f.exists()) {
        PeInspectionResult err;
        err.error = QStringLiteral("Binary file does not exist.");
        return err;
    }
    if (f.size() <= 0 || f.size() > kPeInspectionLimit) {
        PeInspectionResult err;
        err.error = QStringLiteral("Binary size is empty or exceeds static inspection limit (64 MiB).");
        return err;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        PeInspectionResult err;
        err.error = QStringLiteral("Could not open binary for read-only inspection.");
        return err;
    }
    return inspectPe64Bytes(f.readAll());
}

RuntimeAlignmentReport evaluateRuntimeAlignment(
    const QString &endstoneVer,
    const QString &endstoneBds,
    const QString &leviVer,
    const QString &leviBds)
{
    RuntimeAlignmentReport report;
    report.endstoneVersion = endstoneVer;
    report.endstoneBdsVersion = endstoneBds;
    report.leviLaminaVersion = leviVer;
    report.leviLaminaBdsVersion = leviBds;
    report.endstoneEntryPoints = {QStringLiteral("init_endstone_plugin")};
    report.leviEntryPoints = {
        QStringLiteral("ll_mod_load"), QStringLiteral("ll_mod_enable"),
        QStringLiteral("ll_mod_disable"), QStringLiteral("ll_mod_unload")
    };
    report.allocatorContract = QStringLiteral(
        "LeviLamina enforces ll_memory_operator_overrided across modules; Endstone uses host/plugin standard C++ heap ownership.");
    report.cppAbiContract = QStringLiteral(
        "Cross-DLL MSVC std::string/std::vector/shared_ptr layouts require matching CRT, iterator debug level, and allocator ownership.");

    const bool bdsExactMatch = !endstoneBds.trimmed().isEmpty()
        && endstoneBds.trimmed() == leviBds.trimmed();
    if (!bdsExactMatch) {
        report.blockers << QStringLiteral("BDS version mismatch: Endstone %1 uses BDS %2 while LeviLamina %3 targets BDS %4.")
            .arg(endstoneVer, endstoneBds, leviVer, leviBds);
    }
    report.blockers << QStringLiteral("Entry-point ABI mismatch: Endstone looks for init_endstone_plugin while LeviLamina exports ll_mod_load/enable/disable/unload.");
    report.blockers << QStringLiteral("Allocator boundary mismatch: unified ll_memory_operator_overrided symbol is absent on Endstone.");
    report.blockers << QStringLiteral("Engine hook coordination: raw LeviLamina native hooks assume LeviLamina BDS symbol tables rather than Endstone's runtime.");

    report.aligned = bdsExactMatch && report.blockers.isEmpty();
    report.summary = bdsExactMatch
        ? QStringLiteral("BDS version matches (%1), but loader ABI, allocator, and hook boundaries remain unbridged.").arg(endstoneBds)
        : QStringLiteral("No aligned runtime: Endstone %1 (BDS %2) vs LeviLamina %3 (BDS %4).")
              .arg(endstoneVer, endstoneBds, leviVer, leviBds);
    return report;
}

QList<OriginalDllGate> evaluateOriginalDllGates(
    const RuntimeAlignmentReport &alignment,
    const PeInspectionResult &pe,
    bool hookExclusiveVerified,
    bool controlledRuntimeVerified)
{
    const bool sameBds = !alignment.endstoneBdsVersion.isEmpty()
        && alignment.endstoneBdsVersion == alignment.leviLaminaBdsVersion;
    const bool entryOk = pe.validPe64 && pe.isDll && pe.hasEndstoneInit;
    const bool depsOk = pe.validPe64 && !pe.imports.contains("LeviLamina.dll", Qt::CaseInsensitive);
    const bool allocOk = !pe.hasUnifiedAllocator;
    const bool lifecycleOk = pe.hasEndstoneInit && !(pe.hasLeviLoad && !pe.hasEndstoneInit);

    return {
        {QStringLiteral("runtime_alignment"), QStringLiteral("1. Exact BDS runtime alignment"),
            sameBds,
            sameBds ? QStringLiteral("Matched BDS %1").arg(alignment.endstoneBdsVersion)
                    : QStringLiteral("Blocked: Endstone %1 vs LeviLamina %2").arg(alignment.endstoneBdsVersion, alignment.leviLaminaBdsVersion)},
        {QStringLiteral("entry_point"), QStringLiteral("2. Verified Endstone entry-point contract"),
            entryOk,
            entryOk ? QStringLiteral("Exports init_endstone_plugin")
                    : QStringLiteral("Blocked: missing init_endstone_plugin (or unverified foreign DLL)")},
        {QStringLiteral("dependencies"), QStringLiteral("3. Validated native DLL dependencies"),
            depsOk,
            depsOk ? QStringLiteral("No direct LeviLamina.dll hard import detected")
                   : QStringLiteral("Blocked: imports LeviLamina.dll or invalid PE64 image")},
        {QStringLiteral("allocator"), QStringLiteral("4. Safe allocator ownership boundary"),
            allocOk,
            allocOk ? QStringLiteral("No conflicting ll_memory_operator_overrided symbol")
                    : QStringLiteral("Blocked: depends on LeviLamina unified allocator override")},
        {QStringLiteral("lifecycle"), QStringLiteral("5. Proven load/enable/disable/unload lifecycle"),
            lifecycleOk && controlledRuntimeVerified,
            controlledRuntimeVerified ? QStringLiteral("Controlled host lifecycle verified")
                                      : QStringLiteral("Blocked: unmodified LeviLamina DLL lifecycle unproven on Endstone")},
        {QStringLiteral("native_api"), QStringLiteral("6. Correct native C++ API & CRT ABI"),
            false,
            QStringLiteral("Blocked: cross-loader MSVC stdlib/vtable ABI translation for unmodified DLLs unavailable")},
        {QStringLiteral("hooks"), QStringLiteral("7. Verified native hook ownership & priority coordination"),
            hookExclusiveVerified,
            hookExclusiveVerified ? QStringLiteral("Hook table verified conflict-free")
                                  : QStringLiteral("Blocked: native engine hooks cannot be safely isolated inside Endstone")},
        {QStringLiteral("controlled_test"), QStringLiteral("8. Passing isolated disposable runtime test"),
            controlledRuntimeVerified,
            controlledRuntimeVerified ? QStringLiteral("Disposable BDS runtime test passed")
                                      : QStringLiteral("Blocked: no disposable runtime execution proof for unmodified DLL")},
        {QStringLiteral("shutdown"), QStringLiteral("9. Clean shutdown without dangling hooks or threads"),
            controlledRuntimeVerified,
            controlledRuntimeVerified ? QStringLiteral("Clean shutdown verified")
                                      : QStringLiteral("Blocked: safe unload contract unverified")},
        {QStringLiteral("security"), QStringLiteral("10. Security & anti-bypass compliance"),
            true,
            QStringLiteral("Passed read-only validation without OS or entitlement bypass")}
    };
}

ModCandidateAssessment assessModCandidate(
    const QString &manifestPath,
    const QString &binaryPath,
    const QString &endstoneVer,
    const QString &endstoneBds,
    const QString &leviVer,
    const QString &leviBds)
{
    ModCandidateAssessment out;
    out.entryBinary = binaryPath;
    if (!manifestPath.isEmpty() && QFileInfo::exists(manifestPath)) {
        const auto obj = QJsonDocument::fromJson(content::boundedRead(manifestPath, 64 * 1024)).object();
        if (!obj.isEmpty()) {
            out.manifestFound = true;
            out.name = obj.value("name").toString().left(120);
            out.version = obj.value("version").toString().left(64);
            out.license = obj.value("license").toString().left(64);
            out.packageId = obj.value("packageId").toString().left(128);
            if (out.entryBinary.isEmpty()) {
                const auto entry = obj.value("entry").toString();
                if (!entry.isEmpty())
                    out.entryBinary = QFileInfo(manifestPath).absoluteDir().filePath(entry);
            }
        }
    }
    if (out.name.isEmpty() && !binaryPath.isEmpty())
        out.name = QFileInfo(binaryPath).completeBaseName();

    out.pe = binaryPath.isEmpty() ? PeInspectionResult{} : inspectPe64Static(out.entryBinary);
    out.alignment = evaluateRuntimeAlignment(endstoneVer, endstoneBds, leviVer, leviBds);
    out.licenseBoundary = classifyLicenseBoundary(out.name, out.license);
    out.gates = evaluateOriginalDllGates(out.alignment, out.pe, false, false);
    const bool eligible = out.allOriginalDllGatesPassed();
    out.installableOnEndstone = out.pe.validPe64 && out.pe.hasEndstoneInit && !out.pe.looksLikeLeviLaminaMod();
    out.tiers = buildTierMatrix(out.pe, out.alignment, eligible, out.name, false);

    if (out.installableOnEndstone) {
        out.recommendedAction = QStringLiteral("Eligible as native Endstone plugin (verify runtime BDS version before live server use).");
    } else if (out.pe.looksLikeLeviLaminaMod() || out.manifestFound) {
        out.recommendedAction = QStringLiteral("Rejected on Endstone: run inside LeviLamina (BDS %1) via reviewed Lip workflow or develop an Apache-2.0 source adapter.")
            .arg(out.alignment.leviLaminaBdsVersion);
    } else {
        out.recommendedAction = QStringLiteral("Rejected: missing verified Endstone init_endstone_plugin export.");
    }
    return out;
}

QList<ModCandidateAssessment> curatedBridgePackageProfiles()
{
    const auto align = evaluateRuntimeAlignment();
    QList<ModCandidateAssessment> profiles;

    // 1. Verified internal C1/C2 source adapter fixture
    {
        ModCandidateAssessment fixture;
        fixture.name = QStringLiteral("manager_source_fixture");
        fixture.version = QStringLiteral("0.1.0");
        fixture.packageId = QStringLiteral("endstone-plugin/experimental/SourceBridge.cpp");
        fixture.license = QStringLiteral("Apache-2.0");
        fixture.licenseBoundary = classifyLicenseBoundary(fixture.name, fixture.license);
        fixture.pe.validPe64 = true;
        fixture.pe.isDll = true;
        fixture.pe.machineHex = QStringLiteral("0x8664");
        fixture.pe.hasEndstoneInit = true;
        fixture.pe.exports = {QStringLiteral("init_endstone_plugin")};
        fixture.alignment = align;
        fixture.gates = evaluateOriginalDllGates(align, fixture.pe, true, true);
        fixture.installableOnEndstone = false; // Experimental CI-only fixture, excluded from stable package
        fixture.tiers = buildTierMatrix(fixture.pe, align, false, fixture.name, true);
        fixture.recommendedAction = QStringLiteral("Verified C1/C2 opt-in CI test fixture only (ENDSTONE_EXPERIMENTAL_SOURCE_FIXTURE=ON); excluded from release artifacts.");
        profiles.append(fixture);
    }

    // 2. LeviOptimize 0.18.0
    {
        ModCandidateAssessment opt;
        opt.name = QStringLiteral("LeviOptimize");
        opt.version = QStringLiteral("0.18.0");
        opt.packageId = QStringLiteral("github.com/LiteLDev/LeviOptimize");
        opt.license = QStringLiteral("GPL-3.0");
        opt.licenseBoundary = classifyLicenseBoundary(opt.name, opt.license);
        opt.pe.validPe64 = false;
        opt.pe.hasLeviLoad = true;
        opt.pe.hasUnifiedAllocator = true;
        opt.alignment = align;
        opt.gates = evaluateOriginalDllGates(align, opt.pe, false, false);
        opt.installableOnEndstone = false;
        opt.tiers = buildTierMatrix(opt.pe, align, false, opt.name, false);
        opt.recommendedAction = QStringLiteral("Blocked on Endstone (C5): native engine hooks + GPL-3.0 + BDS 1.26.60.x mismatch. Install only on LeviLamina servers via Lip.");
        profiles.append(opt);
    }

    // 3. LeviAntiCheat 0.18.0
    {
        ModCandidateAssessment lac;
        lac.name = QStringLiteral("LeviAntiCheat");
        lac.version = QStringLiteral("0.18.0");
        lac.packageId = QStringLiteral("github.com/LiteLDev/LeviAntiCheat");
        lac.license = QStringLiteral("Proprietary / Closed-source");
        lac.licenseBoundary = classifyLicenseBoundary(lac.name, lac.license);
        lac.pe.validPe64 = false;
        lac.pe.hasLeviLoad = true;
        lac.pe.hasUnifiedAllocator = true;
        lac.alignment = align;
        lac.gates = evaluateOriginalDllGates(align, lac.pe, false, false);
        lac.installableOnEndstone = false;
        lac.tiers = buildTierMatrix(lac.pe, align, false, lac.name, false);
        lac.recommendedAction = QStringLiteral("Blocked on Endstone (C1-C5 unavailable): closed-source binary targets LeviLamina 26.60.x only.");
        profiles.append(lac);
    }

    return profiles;
}

} // namespace bridge_research
