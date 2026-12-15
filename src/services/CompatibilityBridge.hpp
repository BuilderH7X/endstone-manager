#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace bridge_research {

enum class CompatibilityTier {
    SourceLevel,
    RecompiledPlugin,
    CppApiWrapper,
    GameplayEventTranslation,
    OriginalBinaryDll,
};

enum class TierStatus {
    Verified,
    Experimental,
    Blocked,
    Unavailable,
};

struct TierAssessment {
    CompatibilityTier tier = CompatibilityTier::SourceLevel;
    QString title;
    TierStatus status = TierStatus::Blocked;
    QString summary;
    QStringList blockers;
};

struct PeInspectionResult {
    bool validPe64 = false;
    bool isDll = false;
    QString machineHex;
    QStringList exports;
    QStringList imports;
    bool hasEndstoneInit = false;
    bool hasLeviLoad = false;
    bool hasLeviEnable = false;
    bool hasLeviDisable = false;
    bool hasLeviUnload = false;
    bool hasUnifiedAllocator = false;
    QString error;

    bool looksLikeLeviLaminaMod() const
    {
        return validPe64 && isDll && !hasEndstoneInit
            && (hasLeviLoad || hasLeviEnable || hasLeviDisable || hasLeviUnload || hasUnifiedAllocator);
    }
};

struct RuntimeAlignmentReport {
    QString endstoneVersion;
    QString endstoneBdsVersion;
    QString leviLaminaVersion;
    QString leviLaminaBdsVersion;
    QString architecture = QStringLiteral("x86_64");
    QStringList endstoneEntryPoints;
    QStringList leviEntryPoints;
    QString allocatorContract;
    QString cppAbiContract;
    bool aligned = false;
    QStringList blockers;
    QString summary;
};

struct OriginalDllGate {
    QString id;
    QString title;
    bool passed = false;
    QString evidence;
};

struct ModCandidateAssessment {
    QString name;
    QString version;
    QString packageId;
    QString license;
    QString entryBinary;
    QString licenseBoundary;
    bool manifestFound = false;
    bool installableOnEndstone = false;
    PeInspectionResult pe;
    RuntimeAlignmentReport alignment;
    QList<OriginalDllGate> gates;
    QList<TierAssessment> tiers;
    QString recommendedAction;

    bool allOriginalDllGatesPassed() const;
};

QString compatibilityTierLabel(CompatibilityTier tier);
QString tierStatusLabel(TierStatus status);

PeInspectionResult inspectPe64Bytes(const QByteArray &bytes);
PeInspectionResult inspectPe64Static(const QString &filePath);

RuntimeAlignmentReport evaluateRuntimeAlignment(
    const QString &endstoneVer = QStringLiteral("0.11.17"),
    const QString &endstoneBds = QStringLiteral("1.26.70.3"),
    const QString &leviVer = QStringLiteral("26.60.14"),
    const QString &leviBds = QStringLiteral("1.26.60.6"));

QList<OriginalDllGate> evaluateOriginalDllGates(
    const RuntimeAlignmentReport &alignment,
    const PeInspectionResult &pe,
    bool hookExclusiveVerified = false,
    bool controlledRuntimeVerified = false);

ModCandidateAssessment assessModCandidate(
    const QString &manifestPath,
    const QString &binaryPath,
    const QString &endstoneVer = QStringLiteral("0.11.17"),
    const QString &endstoneBds = QStringLiteral("1.26.70.3"),
    const QString &leviVer = QStringLiteral("26.60.14"),
    const QString &leviBds = QStringLiteral("1.26.60.6"));

QList<ModCandidateAssessment> curatedBridgePackageProfiles();

} // namespace bridge_research
