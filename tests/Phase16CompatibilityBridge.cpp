#include "services/CompatibilityBridge.hpp"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstdio>

namespace {
int failPhase8(const QString &reason)
{
    std::fprintf(stderr, "Phase 16 (CompatibilityBridge) FAILED: %s\n", qPrintable(reason));
    return 1;
}

void writeU16(QByteArray &buf, int off, quint16 v)
{
    qToLittleEndian(v, reinterpret_cast<uchar *>(buf.data() + off));
}

void writeU32(QByteArray &buf, int off, quint32 v)
{
    qToLittleEndian(v, reinterpret_cast<uchar *>(buf.data() + off));
}

// Builds a minimal valid x64 PE32+ DLL image purely in memory (never loaded or executed).
QByteArray makeSyntheticPe64Dll(const QStringList &exportNames, const QStringList &importDlls)
{
    QByteArray pe(4096, '\0');
    pe[0] = 'M';
    pe[1] = 'Z';
    const int peOff = 0x80;
    writeU32(pe, 0x3c, static_cast<quint32>(peOff));
    pe[peOff + 0] = 'P';
    pe[peOff + 1] = 'E';
    writeU16(pe, peOff + 4, 0x8664); // AMD64
    writeU16(pe, peOff + 6, 1);      // 1 section (.rdata)
    writeU16(pe, peOff + 20, 240);   // SizeOfOptionalHeader
    writeU16(pe, peOff + 22, 0x2022);// EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | DLL

    const int opt = peOff + 24;
    writeU16(pe, opt, 0x020b);       // PE32+

    const int secOff = opt + 240;
    const quint32 secRva = 0x1000;
    const int secRaw = 0x400;
    const quint32 secRawSize = 0xC00;
    QByteArray secName(".rdata");
    pe.replace(secOff, secName.size(), secName);
    writeU32(pe, secOff + 8, secRawSize);
    writeU32(pe, secOff + 12, secRva);
    writeU32(pe, secOff + 16, secRawSize);
    writeU32(pe, secOff + 20, static_cast<quint32>(secRaw));

    int cursor = secRaw;
    // Export directory (40 bytes)
    if (!exportNames.isEmpty()) {
        const int expOff = cursor;
        writeU32(pe, opt + 112, secRva + static_cast<quint32>(expOff - secRaw));
        writeU32(pe, opt + 116, 40);
        writeU32(pe, expOff + 24, static_cast<quint32>(exportNames.size()));
        const int namePtrTable = expOff + 40;
        writeU32(pe, expOff + 32, secRva + static_cast<quint32>(namePtrTable - secRaw));
        int strOff = namePtrTable + exportNames.size() * 4;
        for (int i = 0; i < exportNames.size(); ++i) {
            const QByteArray sym = exportNames[i].toLatin1();
            writeU32(pe, namePtrTable + i * 4, secRva + static_cast<quint32>(strOff - secRaw));
            pe.replace(strOff, sym.size(), sym);
            strOff += sym.size() + 1;
        }
        cursor = (strOff + 15) & ~15;
    }

    // Import descriptors (20 bytes each + null terminator)
    if (!importDlls.isEmpty()) {
        const int impOff = cursor;
        writeU32(pe, opt + 120, secRva + static_cast<quint32>(impOff - secRaw));
        writeU32(pe, opt + 124, static_cast<quint32>((importDlls.size() + 1) * 20));
        int strOff = impOff + (importDlls.size() + 1) * 20;
        for (int i = 0; i < importDlls.size(); ++i) {
            const QByteArray dll = importDlls[i].toLatin1();
            writeU32(pe, impOff + i * 20 + 12, secRva + static_cast<quint32>(strOff - secRaw));
            pe.replace(strOff, dll.size(), dll);
            strOff += dll.size() + 1;
        }
    }

    return pe;
}
} // namespace

int runPhase16CompatibilityBridge()
{
    using namespace bridge_research;

    // 1. Verify runtime alignment reports mismatch between verified releases
    const auto alignMismatch = evaluateRuntimeAlignment();
    if (alignMismatch.aligned || alignMismatch.blockers.size() < 4)
        return failPhase8("Runtime alignment failed to detect 1.26.70.3 vs 1.26.60.6 divergence");

    // Even when BDS matches hypothetically, C5 unmodified DLLs remain blocked by ABI/allocator/hook gates
    const auto alignHypothetical = evaluateRuntimeAlignment("0.11.17", "1.26.70.3", "26.70.0", "1.26.70.3");
    if (alignHypothetical.aligned || alignHypothetical.blockers.size() < 3)
        return failPhase8("Equal BDS version falsely marked Endstone and LeviLamina ABI-aligned");

    // 2. Static PE64 inspection on synthetic LeviLamina DLL vs Endstone DLL
    const QByteArray leviBytes = makeSyntheticPe64Dll(
        {"ll_mod_load", "ll_mod_enable", "ll_mod_disable", "ll_mod_unload", "ll_memory_operator_overrided"},
        {"LeviLamina.dll", "bedrock_server.dll"});
    const auto leviPe = inspectPe64Bytes(leviBytes);
    if (!leviPe.validPe64 || !leviPe.isDll || !leviPe.hasLeviLoad || !leviPe.hasUnifiedAllocator
        || leviPe.hasEndstoneInit || !leviPe.looksLikeLeviLaminaMod()
        || !leviPe.imports.contains("LeviLamina.dll")) {
        return failPhase8("Static PE64 inspector did not accurately identify LeviLamina symbols/imports");
    }

    const QByteArray endstoneBytes = makeSyntheticPe64Dll(
        {"init_endstone_plugin"},
        {"KERNEL32.dll"});
    const auto endstonePe = inspectPe64Bytes(endstoneBytes);
    if (!endstonePe.validPe64 || !endstonePe.hasEndstoneInit || endstonePe.looksLikeLeviLaminaMod())
        return failPhase8("Static PE64 inspector failed on valid Endstone synthetic plugin");

    // 3. Full mod candidate assessment & Section 61 gate rejection
    QTemporaryDir tmp;
    if (!tmp.isValid()) return failPhase8("Could not create temporary directory");
    const QString manifestPath = QDir(tmp.path()).filePath("manifest.json");
    const QString dllPath = QDir(tmp.path()).filePath("MockLeviMod.dll");
    {
        QFile mf(manifestPath);
        if (!mf.open(QIODevice::WriteOnly)) return failPhase8("Write manifest failed");
        mf.write(QJsonDocument(QJsonObject{
            {"name", "MockLeviMod"},
            {"version", "1.0.0"},
            {"entry", "MockLeviMod.dll"},
            {"license", "GPL-3.0"},
            {"type", "native"}
        }).toJson());
    }
    {
        QFile df(dllPath);
        if (!df.open(QIODevice::WriteOnly)) return failPhase8("Write synthetic DLL failed");
        df.write(leviBytes);
    }

    const auto assessed = assessModCandidate(manifestPath, dllPath);
    if (!assessed.manifestFound || assessed.installableOnEndstone || assessed.allOriginalDllGatesPassed()
        || assessed.gates.size() != 10 || assessed.tiers.size() != 5) {
        return failPhase8("Assessed LeviLamina mod candidate was not strictly rejected for Endstone");
    }
    if (assessed.tiers.back().tier != CompatibilityTier::OriginalBinaryDll
        || assessed.tiers.back().status != TierStatus::Blocked) {
        return failPhase8("C5 OriginalBinaryDll tier was not marked Blocked");
    }
    if (!assessed.licenseBoundary.contains("GPL-3.0"))
        return failPhase8("License boundary classification missed GPL-3.0");

    // 4. Curated research profiles (manager_source_fixture, LeviOptimize, LeviAntiCheat)
    const auto curated = curatedBridgePackageProfiles();
    if (curated.size() != 3)
        return failPhase8("Expected 3 curated compatibility bridge research profiles");
    if (curated[0].name != "manager_source_fixture"
        || curated[0].tiers[0].status != TierStatus::Verified
        || curated[0].installableOnEndstone) {
        return failPhase8("Source fixture profile C1/C2/experimental-exclusion check failed");
    }
    if (curated[1].name != "LeviOptimize" || curated[1].tiers[4].status != TierStatus::Blocked
        || !curated[1].licenseBoundary.contains("GPL-3.0")) {
        return failPhase8("LeviOptimize compatibility/license boundary mismatch");
    }
    if (curated[2].name != "LeviAntiCheat" || curated[2].tiers[0].status != TierStatus::Unavailable
        || curated[2].tiers[4].status != TierStatus::Blocked) {
        return failPhase8("LeviAntiCheat closed-source classification mismatch");
    }

    std::fprintf(stderr, "Phase 16 CompatibilityBridge PASSED (5-tier matrix, static PE64, 10 Section-61 gates & license boundaries verified).\n");
    return 0;
}
