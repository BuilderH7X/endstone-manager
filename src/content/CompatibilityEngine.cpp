#include "content/CompatibilityEngine.hpp"

#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMultiHash>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <QVersionNumber>
#include <QtConcurrentRun>
#include <miniz.h>

#include <algorithm>
#include <array>
#include <functional>

namespace content::compat {

namespace {

QString makeIssueId(const QString &code, const QString &itemId, const QString &fieldPath, const QString &detail)
{
    const QByteArray raw = (code + '|' + itemId + '|' + fieldPath + '|' + detail).toUtf8();
    const QByteArray digest = QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex();
    return QStringLiteral("%1_%2").arg(code, QString::fromLatin1(digest.left(12)));
}

int statusRank(CompatibilityStatus status)
{
    switch (status) {
    case CompatibilityStatus::Incompatible: return 5;
    case CompatibilityStatus::PotentiallyIncompatible: return 4;
    case CompatibilityStatus::CompatibleWithWarnings: return 3;
    case CompatibilityStatus::Unknown: return 2;
    case CompatibilityStatus::Compatible: return 1;
    case CompatibilityStatus::NotScanned: return 0;
    }
    return 0;
}

void escalateStatus(CompatibilityStatus &target, CompatibilityStatus candidate)
{
    if (statusRank(candidate) > statusRank(target))
        target = candidate;
}

CompatibilityStatus statusForSeverity(IssueSeverity sev)
{
    switch (sev) {
    case IssueSeverity::Critical:
    case IssueSeverity::Error:
        return CompatibilityStatus::Incompatible;
    case IssueSeverity::Warning:
        return CompatibilityStatus::CompatibleWithWarnings;
    case IssueSeverity::Notice:
    case IssueSeverity::Info:
        return CompatibilityStatus::Compatible;
    }
    return CompatibilityStatus::Unknown;
}

QString detectLoaderKind(const ServerDefinition &server)
{
    if (!server.leviLamina.isEmpty()) return QStringLiteral("LeviLamina");
    if (!server.endstone.isEmpty()) return QStringLiteral("Endstone");
    return QStringLiteral("Bedrock Dedicated");
}

QString cleanUuid(const QJsonValue &value)
{
    const QString text = value.toString().trimmed();
    static const QRegularExpression re(QStringLiteral("^[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$"));
    return (re.match(text).hasMatch() && !QUuid(text).isNull()) ? text.toLower() : QString{};
}

QString parseVersionText(const QJsonValue &value)
{
    if (value.isString()) {
        const QString s = value.toString().trimmed();
        static const QRegularExpression re(QStringLiteral("^(\\d{1,4})\\.(\\d{1,4})(?:\\.(\\d{1,4}))?(?:-[0-9A-Za-z._-]+)?$"));
        return re.match(s).hasMatch() ? s : QString{};
    }
    const QJsonArray arr = value.toArray();
    if (arr.size() < 2 || arr.size() > 3) return {};
    QList<int> parts;
    for (const auto &v : arr) {
        const int n = v.toInt(-1);
        if (n < 0 || n > 99999999) return {};
        parts.append(n);
    }
    while (parts.size() < 3) parts.append(0);
    return QVersionNumber(parts).toString();
}

bool satisfiesConstraint(const QVersionNumber &actual, const QString &constraint)
{
    if (constraint.trimmed().isEmpty()) return true;
    if (actual.isNull()) return false;
    static const QRegularExpression spec(QStringLiteral("^(>=|<=|==|!=|~=|>|<)\\s*(\\d+(?:\\.\\d+){0,2})(\\.\\*)?$"));
    const QStringList parts = constraint.split(',');
    for (const QString &rawPart : parts) {
        const QString part = rawPart.trimmed();
        if (part.isEmpty()) continue;
        const auto m = spec.match(part);
        if (!m.hasMatch()) {
            const auto exact = QVersionNumber::fromString(part);
            if (!exact.isNull()) {
                if (actual.normalized() != exact.normalized())
                    return false;
                continue;
            }
            return true; // Unrecognized expression left to heuristic check.
        }
        const QString op = m.captured(1);
        const auto need = QVersionNumber::fromString(m.captured(2));
        if (!m.captured(3).isEmpty()) {
            if (op == QLatin1String("==") && !need.isPrefixOf(actual)) return false;
            if (op == QLatin1String("!=") && need.isPrefixOf(actual)) return false;
            continue;
        }
        const auto a = actual.normalized();
        const auto b = need.normalized();
        if ((op == QLatin1String(">=") && a < b)
            || (op == QLatin1String("<=") && a > b)
            || (op == QLatin1String(">") && a <= b)
            || (op == QLatin1String("<") && a >= b)
            || (op == QLatin1String("==") && a != b)
            || (op == QLatin1String("!=") && a == b)
            || (op == QLatin1String("~=") && (a < b || a.majorVersion() != b.majorVersion()
                || (need.segmentCount() == 3 && a.minorVersion() != b.minorVersion())))) {
            return false;
        }
    }
    return true;
}

bool isSafeArchiveEntryPath(const QString &rawName, QString &reason)
{
    if (rawName.isEmpty()) {
        reason = QStringLiteral("Empty archive entry path.");
        return false;
    }
    if (rawName.contains(QChar('\0'))) {
        reason = QStringLiteral("Archive entry contains a NUL byte.");
        return false;
    }
    if (rawName.startsWith('/') || rawName.startsWith('\\')) {
        reason = QStringLiteral("Archive entry uses an absolute path.");
        return false;
    }
    if (rawName.size() >= 2 && rawName[0].isLetter() && rawName[1] == ':') {
        reason = QStringLiteral("Archive entry uses a drive-letter path.");
        return false;
    }
    QString normalized = rawName;
    normalized.replace('\\', '/');
    if (normalized.endsWith('/')) normalized.chop(1);
    const QStringList segments = normalized.split('/');
    for (const QString &seg : segments) {
        if (seg == QLatin1String("..")) {
            reason = QStringLiteral("Archive entry escapes the target root with '..'.");
            return false;
        }
        if (seg == QLatin1String(".")) {
            reason = QStringLiteral("Archive entry contains unsafe relative '.' segment.");
            return false;
        }
    }
    if (!safeRelativePath(normalized)) {
        reason = QStringLiteral("Archive entry violates safe path rules (reserved name, invalid characters, or length limit).");
        return false;
    }
    return true;
}

int pathDepth(const QString &path)
{
    QString normalized = path;
    normalized.replace('\\', '/');
    while (normalized.startsWith('/')) normalized.remove(0, 1);
    while (normalized.endsWith('/')) normalized.chop(1);
    if (normalized.isEmpty()) return 0;
    return static_cast<int>(normalized.count('/')) + 1;
}

void pushIssue(CompatibilityItemReport &item,
               CompatibilityReport *report,
               const QString &code,
               IssueSeverity severity,
               const QString &title,
               const QString &explanation,
               const QString &filePath,
               const QString &fieldPath,
               const QString &expectedValue,
               const QString &actualValue,
               const QString &impact,
               const QString &recommendedAction,
               SafeRemediationKind remediation = SafeRemediationKind::OpenFolder,
               const QString &remediationTarget = {})
{
    CompatibilityIssue issue;
    issue.code = code;
    issue.itemId = item.id;
    issue.itemName = item.name;
    issue.itemKind = item.kind;
    issue.severity = severity;
    issue.title = title;
    issue.explanation = explanation;
    issue.filePath = filePath;
    issue.fieldPath = fieldPath;
    issue.expectedValue = expectedValue;
    issue.actualValue = actualValue;
    issue.impact = impact;
    issue.recommendedAction = recommendedAction;
    issue.remediationKind = remediation;
    issue.remediationTarget = remediationTarget.isEmpty() ? item.path : remediationTarget;
    issue.id = makeIssueId(code, item.id, fieldPath, expectedValue + '|' + actualValue + '|' + title);

    item.issues.append(issue);
    if (report)
        report->issues.append(issue);
}

QString formatSummaryForItem(const CompatibilityItemReport &item)
{
    if (item.issues.isEmpty())
        return QStringLiteral("All static compatibility checks passed (runtime behavior unverified).");
    const int crit = item.criticalCount();
    const int err = item.errorCount();
    const int warn = item.warningCount();
    QStringList parts;
    if (crit > 0) parts.append(QStringLiteral("%1 critical").arg(crit));
    if (err > 0) parts.append(QStringLiteral("%1 error").arg(err));
    if (warn > 0) parts.append(QStringLiteral("%1 warning").arg(warn));
    if (parts.isEmpty()) parts.append(QStringLiteral("%1 notice(s)").arg(item.issues.size()));
    return QStringLiteral("%1 — %2.").arg(statusLabel(item.status), parts.join(QStringLiteral(", ")));
}

void finalizeItemStatus(CompatibilityItemReport &item)
{
    if (item.status == CompatibilityStatus::NotScanned)
        item.status = CompatibilityStatus::Compatible;
    for (const auto &issue : item.issues) {
        if (issue.code == QLatin1String("ENGINE_UNKNOWN")
            || issue.code == QLatin1String("MANIFEST_MISSING_ENGINE")
            || issue.code == QLatin1String("SCRIPT_CATALOG_UNKNOWN")
            || issue.code == QLatin1String("SCRIPT_MAJOR_UNKNOWN")) {
            escalateStatus(item.status, CompatibilityStatus::Unknown);
        } else if (issue.code == QLatin1String("DEP_OPTIONAL_MISSING")
                   || issue.code == QLatin1String("CONFLICT_FILE_OVERLAP")
                   || issue.code == QLatin1String("WORLD_REF_VERSION_MISMATCH")) {
            escalateStatus(item.status, CompatibilityStatus::CompatibleWithWarnings);
        } else if (issue.code == QLatin1String("DEP_CONFLICTING_CONSTRAINTS")
                   || issue.code == QLatin1String("SCRIPT_UI_NEWER")) {
            escalateStatus(item.status, CompatibilityStatus::PotentiallyIncompatible);
        } else {
            escalateStatus(item.status, statusForSeverity(issue.severity));
        }
    }
    item.summary = formatSummaryForItem(item);
}

void validateManifestObject(const QJsonObject &obj,
                            const QString &manifestPath,
                            const ServerDefinition &server,
                            CompatibilityItemReport &item,
                            CompatibilityReport *report)
{
    if (!obj.contains(QStringLiteral("format_version"))) {
        pushIssue(item, report, QStringLiteral("MANIFEST_MISSING_FORMAT"), IssueSeverity::Error,
                  QStringLiteral("Missing format_version"),
                  QStringLiteral("Bedrock manifests must declare a numeric format_version."),
                  manifestPath, QStringLiteral("format_version"),
                  QStringLiteral("1, 2, or 3"), QStringLiteral("missing"),
                  QStringLiteral("Bedrock Dedicated Server may reject or ignore this pack."),
                  QStringLiteral("Add a valid integer format_version field to manifest.json."));
    } else {
        const int fv = obj.value(QStringLiteral("format_version")).toInt(-1);
        if (fv < 1 || fv > 3) {
            pushIssue(item, report, QStringLiteral("MANIFEST_INVALID_FORMAT"), IssueSeverity::Error,
                      QStringLiteral("Unsupported manifest format_version"),
                      QStringLiteral("This pack declares a format_version outside Bedrock's supported range (1–3)."),
                      manifestPath, QStringLiteral("format_version"),
                      QStringLiteral("1, 2, or 3"), QString::number(fv),
                      QStringLiteral("Server will refuse to load this pack."),
                      QStringLiteral("Update or obtain a pack built for Bedrock format_version 2."));
        }
    }

    const QJsonObject header = obj.value(QStringLiteral("header")).toObject();
    if (header.isEmpty()) {
        pushIssue(item, report, QStringLiteral("MANIFEST_MISSING_HEADER"), IssueSeverity::Critical,
                  QStringLiteral("Missing header object"),
                  QStringLiteral("The manifest does not contain a header section."),
                  manifestPath, QStringLiteral("header"),
                  QStringLiteral("JSON object with name, uuid, version"), QStringLiteral("missing"),
                  QStringLiteral("Pack cannot be identified or loaded by Bedrock."),
                  QStringLiteral("Repair or re-download the pack archive."));
    } else {
        const QString hUuid = cleanUuid(header.value(QStringLiteral("uuid")));
        if (hUuid.isEmpty()) {
            pushIssue(item, report, QStringLiteral("MANIFEST_INVALID_UUID"), IssueSeverity::Error,
                      QStringLiteral("Invalid header UUID"),
                      QStringLiteral("The header.uuid field is missing, malformed, or nil."),
                      manifestPath, QStringLiteral("header.uuid"),
                      QStringLiteral("RFC 4122 UUID"), header.value(QStringLiteral("uuid")).toString(QStringLiteral("missing")),
                      QStringLiteral("World pack activation and dependency tracking cannot match this pack."),
                      QStringLiteral("Assign a valid non-nil UUID in manifest.json header.uuid."));
        } else {
            item.uuid = hUuid;
        }
        const QString hVer = parseVersionText(header.value(QStringLiteral("version")));
        if (hVer.isEmpty()) {
            pushIssue(item, report, QStringLiteral("MANIFEST_INVALID_VERSION"), IssueSeverity::Error,
                      QStringLiteral("Invalid header version"),
                      QStringLiteral("The header.version field is missing or not a valid version tuple."),
                      manifestPath, QStringLiteral("header.version"),
                      QStringLiteral("[major, minor, patch]"), QStringLiteral("invalid"),
                      QStringLiteral("Server cannot resolve pack version requirements."),
                      QStringLiteral("Provide a valid 3-part integer array or semantic version string."));
        } else {
            item.version = hVer;
        }
        if (header.contains(QStringLiteral("name")) && item.name.isEmpty())
            item.name = header.value(QStringLiteral("name")).toString().left(200);
    }

    const QJsonArray modules = obj.value(QStringLiteral("modules")).toArray();
    if (modules.isEmpty()) {
        pushIssue(item, report, QStringLiteral("MANIFEST_MISSING_MODULES"), IssueSeverity::Error,
                  QStringLiteral("Missing modules array"),
                  QStringLiteral("The manifest declares no loadable modules."),
                  manifestPath, QStringLiteral("modules"),
                  QStringLiteral("Non-empty array of modules"), QStringLiteral("empty or missing"),
                  QStringLiteral("Bedrock Dedicated Server cannot load any content from this pack."),
                  QStringLiteral("Add a valid data, resources, or script module entry."));
    }

    const QVersionNumber targetEngine = engineVersion(server.minecraft);
    const QString minEng = parseVersionText(header.value(QStringLiteral("min_engine_version")));
    if (minEng.isEmpty()) {
        pushIssue(item, report, QStringLiteral("MANIFEST_MISSING_ENGINE"), IssueSeverity::Notice,
                  QStringLiteral("No min_engine_version declared"),
                  QStringLiteral("The pack does not declare a minimum Bedrock version; runtime compatibility cannot be confirmed statically."),
                  manifestPath, QStringLiteral("header.min_engine_version"),
                  QStringLiteral("Bedrock version tuple"), QStringLiteral("missing"),
                  QStringLiteral("May load normally or fail if it relies on newer/removed features."),
                  QStringLiteral("Test inside a disposable world copy before production use."));
    } else if (!targetEngine.isNull()) {
        const QVersionNumber reqEngine = QVersionNumber::fromString(minEng);
        if (reqEngine > targetEngine) {
            pushIssue(item, report, QStringLiteral("RUNTIME_ENGINE_TOO_OLD"), IssueSeverity::Critical,
                      QStringLiteral("Server Bedrock version is too old"),
                      QStringLiteral("This pack requires a newer Bedrock Dedicated Server version than the active server reports."),
                      manifestPath, QStringLiteral("header.min_engine_version"),
                      QStringLiteral("≤ %1").arg(server.minecraft), minEng,
                      QStringLiteral("The pack will fail to load or behave incorrectly on this server."),
                      QStringLiteral("Update Bedrock Dedicated Server or install an older version of this pack."));
        } else if (reqEngine.majorVersion() == 1 && reqEngine.minorVersion() < 16 && targetEngine.minorVersion() >= 20) {
            pushIssue(item, report, QStringLiteral("RUNTIME_ENGINE_LEGACY"), IssueSeverity::Warning,
                      QStringLiteral("Legacy min_engine_version"),
                      QStringLiteral("This pack targets a very old Bedrock release and may reference deprecated schemas."),
                      manifestPath, QStringLiteral("header.min_engine_version"),
                      QStringLiteral("1.16.0 or newer recommended"), minEng,
                      QStringLiteral("Entities, commands, or JSON schemas may fail at runtime."),
                      QStringLiteral("Check server console logs after activating on a test world."));
        }
    }
}

void detectCyclesDfs(const QString &node,
                     const QHash<QString, QStringList> &adj,
                     QHash<QString, int> &color,
                     QStringList &stack,
                     QSet<QString> &reportedCycles,
                     QList<QStringList> &cycles)
{
    color[node] = 1; // visiting
    stack.append(node);
    const auto neighbors = adj.value(node);
    for (const QString &next : neighbors) {
        if (!adj.contains(next)) continue;
        const int state = color.value(next, 0);
        if (state == 1) {
            const int idx = stack.indexOf(next);
            if (idx >= 0) {
                QStringList cycle = stack.mid(idx);
                cycle.append(next);
                QStringList sorted = cycle;
                sorted.sort();
                const QString sig = sorted.join(QStringLiteral("|"));
                if (!reportedCycles.contains(sig)) {
                    reportedCycles.insert(sig);
                    cycles.append(cycle);
                }
            }
        } else if (state == 0) {
            detectCyclesDfs(next, adj, color, stack, reportedCycles, cycles);
        }
    }
    stack.removeLast();
    color[node] = 2; // done
}

} // namespace

QJsonObject CompatibilityIssue::toJson() const
{
    return QJsonObject{
        {QStringLiteral("id"), id},
        {QStringLiteral("code"), code},
        {QStringLiteral("itemId"), itemId},
        {QStringLiteral("itemName"), itemName},
        {QStringLiteral("itemKind"), contentKindKey(itemKind)},
        {QStringLiteral("severity"), severityKey(severity)},
        {QStringLiteral("title"), title},
        {QStringLiteral("explanation"), explanation},
        {QStringLiteral("filePath"), filePath},
        {QStringLiteral("fieldPath"), fieldPath},
        {QStringLiteral("expectedValue"), expectedValue},
        {QStringLiteral("actualValue"), actualValue},
        {QStringLiteral("impact"), impact},
        {QStringLiteral("recommendedAction"), recommendedAction},
        {QStringLiteral("remediationTarget"), remediationTarget}
    };
}

int CompatibilityItemReport::criticalCount() const
{
    return static_cast<int>(std::count_if(issues.cbegin(), issues.cend(),
        [](const CompatibilityIssue &i) { return i.severity == IssueSeverity::Critical; }));
}

int CompatibilityItemReport::errorCount() const
{
    return static_cast<int>(std::count_if(issues.cbegin(), issues.cend(),
        [](const CompatibilityIssue &i) { return i.severity == IssueSeverity::Error; }));
}

int CompatibilityItemReport::warningCount() const
{
    return static_cast<int>(std::count_if(issues.cbegin(), issues.cend(),
        [](const CompatibilityIssue &i) { return i.severity == IssueSeverity::Warning; }));
}

QJsonObject CompatibilityItemReport::toJson() const
{
    QJsonArray issueArr;
    for (const auto &i : issues) issueArr.append(i.toJson());
    return QJsonObject{
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("version"), version},
        {QStringLiteral("kind"), contentKindKey(kind)},
        {QStringLiteral("path"), path},
        {QStringLiteral("world"), world},
        {QStringLiteral("uuid"), uuid},
        {QStringLiteral("status"), statusKey(status)},
        {QStringLiteral("confidence"), confidenceLabel(confidence)},
        {QStringLiteral("summary"), summary},
        {QStringLiteral("dependencies"), QJsonArray::fromStringList(dependencies)},
        {QStringLiteral("conflictsWith"), QJsonArray::fromStringList(conflictsWith)},
        {QStringLiteral("activeInWorlds"), QJsonArray::fromStringList(activeInWorlds)},
        {QStringLiteral("issues"), issueArr}
    };
}

QJsonObject ScanCoverageSummary::toJson() const
{
    return QJsonObject{
        {QStringLiteral("scannedFiles"), scannedFiles},
        {QStringLiteral("scannedPacks"), scannedPacks},
        {QStringLiteral("scannedPlugins"), scannedPlugins},
        {QStringLiteral("scannedArchives"), scannedArchives},
        {QStringLiteral("skippedItems"), skippedItems},
        {QStringLiteral("skippedReasons"), QJsonArray::fromStringList(skippedReasons)},
        {QStringLiteral("staticChecksSummary"), staticChecksSummary},
        {QStringLiteral("runtimeDisclaimer"), runtimeDisclaimer}
    };
}

int CompatibilityReport::compatibleCount() const
{
    return static_cast<int>(std::count_if(items.cbegin(), items.cend(),
        [](const CompatibilityItemReport &i) { return i.status == CompatibilityStatus::Compatible; }));
}

int CompatibilityReport::warningItemCount() const
{
    return static_cast<int>(std::count_if(items.cbegin(), items.cend(),
        [](const CompatibilityItemReport &i) { return i.status == CompatibilityStatus::CompatibleWithWarnings; }));
}

int CompatibilityReport::potentiallyIncompatibleCount() const
{
    return static_cast<int>(std::count_if(items.cbegin(), items.cend(),
        [](const CompatibilityItemReport &i) { return i.status == CompatibilityStatus::PotentiallyIncompatible; }));
}

int CompatibilityReport::incompatibleCount() const
{
    return static_cast<int>(std::count_if(items.cbegin(), items.cend(),
        [](const CompatibilityItemReport &i) { return i.status == CompatibilityStatus::Incompatible; }));
}

int CompatibilityReport::unknownCount() const
{
    return static_cast<int>(std::count_if(items.cbegin(), items.cend(),
        [](const CompatibilityItemReport &i) {
            return i.status == CompatibilityStatus::Unknown || i.status == CompatibilityStatus::NotScanned;
        }));
}

int CompatibilityReport::criticalIssueCount() const
{
    return static_cast<int>(std::count_if(issues.cbegin(), issues.cend(),
        [](const CompatibilityIssue &i) { return i.severity == IssueSeverity::Critical; }));
}

int CompatibilityReport::errorIssueCount() const
{
    return static_cast<int>(std::count_if(issues.cbegin(), issues.cend(),
        [](const CompatibilityIssue &i) { return i.severity == IssueSeverity::Error; }));
}

int CompatibilityReport::warningIssueCount() const
{
    return static_cast<int>(std::count_if(issues.cbegin(), issues.cend(),
        [](const CompatibilityIssue &i) { return i.severity == IssueSeverity::Warning; }));
}

QJsonObject CompatibilityReport::toJson() const
{
    QJsonArray itemArr;
    for (const auto &it : items) itemArr.append(it.toJson());
    QJsonArray issueArr;
    for (const auto &iss : issues) issueArr.append(iss.toJson());
    return QJsonObject{
        {QStringLiteral("serverId"), serverId},
        {QStringLiteral("serverName"), serverName},
        {QStringLiteral("serverDirectory"), serverDirectory},
        {QStringLiteral("loaderKind"), loaderKind},
        {QStringLiteral("bedrockVersion"), bedrockVersion},
        {QStringLiteral("endstoneVersion"), endstoneVersion},
        {QStringLiteral("scanGeneration"), static_cast<qint64>(scanGeneration)},
        {QStringLiteral("scannedAtUtc"), scannedAtUtc.toUTC().toString(Qt::ISODateWithMs)},
        {QStringLiteral("durationMs"), durationMs},
        {QStringLiteral("cancelled"), cancelled},
        {QStringLiteral("summary"), QJsonObject{
            {QStringLiteral("totalItems"), totalItems()},
            {QStringLiteral("totalIssues"), totalIssues()},
            {QStringLiteral("compatible"), compatibleCount()},
            {QStringLiteral("warnings"), warningItemCount()},
            {QStringLiteral("potentiallyIncompatible"), potentiallyIncompatibleCount()},
            {QStringLiteral("incompatible"), incompatibleCount()},
            {QStringLiteral("unknown"), unknownCount()},
            {QStringLiteral("criticalIssues"), criticalIssueCount()},
            {QStringLiteral("errorIssues"), errorIssueCount()},
            {QStringLiteral("warningIssues"), warningIssueCount()}
        }},
        {QStringLiteral("coverage"), coverage.toJson()},
        {QStringLiteral("items"), itemArr},
        {QStringLiteral("issues"), issueArr}
    };
}

QString CompatibilityReport::toMarkdown() const
{
    QString out;
    out += QStringLiteral("# Endstone Manager Compatibility Report\n\n");
    out += QStringLiteral("- **Server:** %1 (`%2`)\n").arg(serverName, loaderKind);
    out += QStringLiteral("- **Bedrock Version:** %1\n").arg(bedrockVersion.isEmpty() ? QStringLiteral("Unknown") : bedrockVersion);
    if (!endstoneVersion.isEmpty())
        out += QStringLiteral("- **Endstone Version:** %1\n").arg(endstoneVersion);
    out += QStringLiteral("- **Scanned (UTC):** %1 (%2 ms)\n").arg(scannedAtUtc.toUTC().toString(Qt::ISODate), QString::number(durationMs));
    out += QStringLiteral("- **Items Scanned:** %1 | **Total Issues:** %2\n").arg(totalItems()).arg(totalIssues());
    out += QStringLiteral("- **Breakdown:** Compatible=%1, Warnings=%2, Potentially Incompatible=%3, Incompatible=%4, Unknown=%5\n\n")
        .arg(compatibleCount()).arg(warningItemCount()).arg(potentiallyIncompatibleCount())
        .arg(incompatibleCount()).arg(unknownCount());
    out += QStringLiteral("> %1\n\n").arg(coverage.runtimeDisclaimer);

    if (issues.isEmpty()) {
        out += QStringLiteral("No static compatibility issues were detected.\n");
        return out;
    }
    out += QStringLiteral("## Issues\n\n");
    for (const auto &iss : issues) {
        out += QStringLiteral("### [%1] %2 — %3\n").arg(severityLabel(iss.severity), iss.itemName, iss.title);
        out += QStringLiteral("- **Code:** `%1`\n").arg(iss.code);
        if (!iss.filePath.isEmpty())
            out += QStringLiteral("- **Location:** `%1` (`%2`)\n").arg(iss.filePath, iss.fieldPath);
        if (!iss.expectedValue.isEmpty() || !iss.actualValue.isEmpty())
            out += QStringLiteral("- **Expected:** %1 | **Actual:** %2\n").arg(iss.expectedValue, iss.actualValue);
        out += QStringLiteral("- **Explanation:** %1\n").arg(iss.explanation);
        out += QStringLiteral("- **Impact:** %1\n").arg(iss.impact);
        out += QStringLiteral("- **Recommended Action:** %1\n\n").arg(iss.recommendedAction);
    }
    return out;
}

QString contentKindLabel(ContentKind kind)
{
    switch (kind) {
    case ContentKind::BehaviorPack: return QStringLiteral("Behavior Pack");
    case ContentKind::ResourcePack: return QStringLiteral("Resource Pack");
    case ContentKind::WorldPack: return QStringLiteral("World Pack");
    case ContentKind::EndstonePlugin: return QStringLiteral("Endstone Plugin");
    case ContentKind::LeviLaminaMod: return QStringLiteral("LeviLamina Mod");
    case ContentKind::ArchivePackage: return QStringLiteral("Archive Package");
    case ContentKind::Unknown: return QStringLiteral("Unknown");
    }
    return QStringLiteral("Unknown");
}

QString contentKindKey(ContentKind kind)
{
    switch (kind) {
    case ContentKind::BehaviorPack: return QStringLiteral("behavior_pack");
    case ContentKind::ResourcePack: return QStringLiteral("resource_pack");
    case ContentKind::WorldPack: return QStringLiteral("world_pack");
    case ContentKind::EndstonePlugin: return QStringLiteral("endstone_plugin");
    case ContentKind::LeviLaminaMod: return QStringLiteral("levilamina_mod");
    case ContentKind::ArchivePackage: return QStringLiteral("archive");
    case ContentKind::Unknown: return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

QString statusLabel(CompatibilityStatus status)
{
    switch (status) {
    case CompatibilityStatus::Compatible: return QStringLiteral("Compatible");
    case CompatibilityStatus::CompatibleWithWarnings: return QStringLiteral("Compatible with warnings");
    case CompatibilityStatus::PotentiallyIncompatible: return QStringLiteral("Potentially incompatible");
    case CompatibilityStatus::Incompatible: return QStringLiteral("Incompatible");
    case CompatibilityStatus::Unknown: return QStringLiteral("Unknown");
    case CompatibilityStatus::NotScanned: return QStringLiteral("Not scanned");
    }
    return QStringLiteral("Unknown");
}

QString statusKey(CompatibilityStatus status)
{
    switch (status) {
    case CompatibilityStatus::Compatible: return QStringLiteral("compatible");
    case CompatibilityStatus::CompatibleWithWarnings: return QStringLiteral("warnings");
    case CompatibilityStatus::PotentiallyIncompatible: return QStringLiteral("potentially_incompatible");
    case CompatibilityStatus::Incompatible: return QStringLiteral("incompatible");
    case CompatibilityStatus::Unknown: return QStringLiteral("unknown");
    case CompatibilityStatus::NotScanned: return QStringLiteral("not_scanned");
    }
    return QStringLiteral("unknown");
}

QString severityLabel(IssueSeverity severity)
{
    switch (severity) {
    case IssueSeverity::Info: return QStringLiteral("Info");
    case IssueSeverity::Notice: return QStringLiteral("Notice");
    case IssueSeverity::Warning: return QStringLiteral("Warning");
    case IssueSeverity::Error: return QStringLiteral("Error");
    case IssueSeverity::Critical: return QStringLiteral("Critical");
    }
    return QStringLiteral("Info");
}

QString severityKey(IssueSeverity severity)
{
    switch (severity) {
    case IssueSeverity::Info: return QStringLiteral("info");
    case IssueSeverity::Notice: return QStringLiteral("notice");
    case IssueSeverity::Warning: return QStringLiteral("warning");
    case IssueSeverity::Error: return QStringLiteral("error");
    case IssueSeverity::Critical: return QStringLiteral("critical");
    }
    return QStringLiteral("info");
}

QString confidenceLabel(VerificationConfidence confidence)
{
    switch (confidence) {
    case VerificationConfidence::StaticVerified: return QStringLiteral("Static verified (runtime unverified)");
    case VerificationConfidence::StaticHeuristic: return QStringLiteral("Static heuristic (runtime unverified)");
    case VerificationConfidence::Incomplete: return QStringLiteral("Incomplete static check");
    case VerificationConfidence::RuntimeUnverified: return QStringLiteral("Runtime unverified");
    }
    return QStringLiteral("Runtime unverified");
}

CompatibilityItemReport scanArchiveFile(const QString &archivePath,
                                        const ServerDefinition &server,
                                        const ScanLimits &limits,
                                        const std::atomic_bool *cancel)
{
    const QFileInfo fi(archivePath);
    CompatibilityItemReport item;
    item.id = QStringLiteral("archive:%1").arg(fi.absoluteFilePath().toLower());
    item.name = fi.fileName();
    item.path = fi.absoluteFilePath();
    item.kind = ContentKind::ArchivePackage;
    item.status = CompatibilityStatus::Compatible;
    item.confidence = VerificationConfidence::StaticVerified;

    if (!fi.exists() || !fi.isFile()) {
        item.confidence = VerificationConfidence::Incomplete;
        pushIssue(item, nullptr, QStringLiteral("ARCHIVE_MISSING"), IssueSeverity::Error,
                  QStringLiteral("Archive file not found"),
                  QStringLiteral("The specified package archive could not be accessed."),
                  archivePath, {}, QStringLiteral("Existing readable file"), QStringLiteral("missing"),
                  QStringLiteral("Package cannot be inspected or installed."),
                  QStringLiteral("Verify the file path and permissions."));
        finalizeItemStatus(item);
        return item;
    }

    QFile file(archivePath);
    if (!file.open(QIODevice::ReadOnly)) {
        item.confidence = VerificationConfidence::Incomplete;
        pushIssue(item, nullptr, QStringLiteral("ARCHIVE_UNREADABLE"), IssueSeverity::Error,
                  QStringLiteral("Cannot open archive"),
                  file.errorString(), archivePath, {}, QStringLiteral("Readable ZIP"), QStringLiteral("unreadable"),
                  QStringLiteral("Package cannot be inspected."),
                  QStringLiteral("Check file permissions and ensure it is not locked."));
        finalizeItemStatus(item);
        return item;
    }

    mz_zip_archive zip{};
    zip.m_pIO_opaque = &file;
    zip.m_pRead = [](void *context, mz_uint64 offset, void *buffer, size_t count) -> size_t {
        auto &input = *static_cast<QFile *>(context);
        if (offset > static_cast<mz_uint64>(input.size())
            || count > static_cast<size_t>(input.size() - static_cast<qint64>(offset))
            || !input.seek(static_cast<qint64>(offset))) {
            return 0;
        }
        const qint64 n = input.read(static_cast<char *>(buffer), static_cast<qint64>(count));
        return n > 0 ? static_cast<size_t>(n) : 0;
    };

    if (!mz_zip_reader_init(&zip, static_cast<mz_uint64>(file.size()), 0)) {
        item.confidence = VerificationConfidence::Incomplete;
        pushIssue(item, nullptr, QStringLiteral("ARCHIVE_CORRUPT"), IssueSeverity::Critical,
                  QStringLiteral("Invalid or corrupted ZIP archive"),
                  QStringLiteral("The file header or central directory could not be parsed as a valid ZIP package."),
                  archivePath, {}, QStringLiteral("Valid ZIP container"), QStringLiteral("invalid"),
                  QStringLiteral("Installing this archive is unsafe and will fail."),
                  QStringLiteral("Re-download the package from a trusted source."));
        finalizeItemStatus(item);
        return item;
    }

    const mz_uint entryCount = mz_zip_reader_get_num_files(&zip);
    if (entryCount > static_cast<mz_uint>(qMax(1, limits.maxArchiveEntries))) {
        pushIssue(item, nullptr, QStringLiteral("ARCHIVE_ENTRY_LIMIT"), IssueSeverity::Critical,
                  QStringLiteral("Archive exceeds entry count limit"),
                  QStringLiteral("The package contains more entries than permitted by security limits."),
                  archivePath, QStringLiteral("entries"),
                  QStringLiteral("≤ %1").arg(limits.maxArchiveEntries), QString::number(entryCount),
                  QStringLiteral("Potential archive bomb or denial-of-service package."),
                  QStringLiteral("Reject this untrusted archive."), SafeRemediationKind::None);
        mz_zip_reader_end(&zip);
        finalizeItemStatus(item);
        return item;
    }

    qint64 totalUncomp = 0;
    int manifestCount = 0;
    for (mz_uint i = 0; i < entryCount; ++i) {
        if (cancel && cancel->load()) {
            item.status = CompatibilityStatus::NotScanned;
            mz_zip_reader_end(&zip);
            return item;
        }
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st)) {
            pushIssue(item, nullptr, QStringLiteral("ARCHIVE_CORRUPT_ENTRY"), IssueSeverity::Error,
                      QStringLiteral("Corrupted ZIP entry"),
                      QStringLiteral("Failed to read archive metadata for an entry."),
                      archivePath, QStringLiteral("entry[%1]").arg(i),
                      QStringLiteral("Valid ZIP entry"), QStringLiteral("corrupt"),
                      QStringLiteral("Archive integrity cannot be trusted."),
                      QStringLiteral("Re-download the archive."));
            continue;
        }
        const size_t nameLen = mz_zip_reader_get_filename(&zip, i, nullptr, 0);
        if (nameLen < 2 || nameLen > 1024) {
            pushIssue(item, nullptr, QStringLiteral("ARCHIVE_UNSAFE_PATH"), IssueSeverity::Critical,
                      QStringLiteral("Unsafe archive filename length"),
                      QStringLiteral("Entry filename length is outside safe bounds."),
                      archivePath, QStringLiteral("entry[%1]").arg(i),
                      QStringLiteral("1..1023 bytes"), QString::number(nameLen),
                      QStringLiteral("Potential path parsing exploit."),
                      QStringLiteral("Do not install this archive."), SafeRemediationKind::None);
            continue;
        }
        QByteArray nameBuf(static_cast<qsizetype>(nameLen), '\0');
        mz_zip_reader_get_filename(&zip, i, nameBuf.data(), static_cast<mz_uint>(nameLen));
        nameBuf.chop(1);
        const QString entryName = QString::fromUtf8(nameBuf);

        QString unsafeReason;
        if (!isSafeArchiveEntryPath(entryName, unsafeReason)) {
            pushIssue(item, nullptr, QStringLiteral("ARCHIVE_PATH_TRAVERSAL"), IssueSeverity::Critical,
                      QStringLiteral("Unsafe archive path rejected"),
                      unsafeReason,
                      archivePath, entryName,
                      QStringLiteral("Safe relative path inside package root"), entryName,
                      QStringLiteral("Archive could attempt to write outside the server pack directory."),
                      QStringLiteral("Do not extract or install this archive."), SafeRemediationKind::None);
            continue;
        }

        if (pathDepth(entryName) > limits.maxDirectoryDepth) {
            pushIssue(item, nullptr, QStringLiteral("ARCHIVE_DEPTH_LIMIT"), IssueSeverity::Critical,
                      QStringLiteral("Archive directory depth limit exceeded"),
                      QStringLiteral("Entry nesting exceeds the maximum allowed directory depth."),
                      archivePath, entryName,
                      QStringLiteral("≤ %1 levels").arg(limits.maxDirectoryDepth), QString::number(pathDepth(entryName)),
                      QStringLiteral("Deep nesting can degrade filesystem operations or hide payloads."),
                      QStringLiteral("Reject this untrusted archive."), SafeRemediationKind::None);
            continue;
        }

        if (st.m_uncomp_size > static_cast<mz_uint64>(limits.maxArchiveEntryBytes)) {
            pushIssue(item, nullptr, QStringLiteral("ARCHIVE_FILE_SIZE_LIMIT"), IssueSeverity::Critical,
                      QStringLiteral("Archive entry exceeds size limit"),
                      QStringLiteral("A single compressed entry expands beyond the permitted safety limit."),
                      archivePath, entryName,
                      QStringLiteral("≤ %1 MiB").arg(limits.maxArchiveEntryBytes / (1024 * 1024)),
                      QStringLiteral("%1 MiB").arg(st.m_uncomp_size / (1024 * 1024)),
                      QStringLiteral("Potential zip-bomb package."),
                      QStringLiteral("Reject this untrusted archive."), SafeRemediationKind::None);
            continue;
        }

        if (st.m_uncomp_size > static_cast<mz_uint64>(qMax<qint64>(0, limits.maxArchiveTotalBytes - totalUncomp))) {
            pushIssue(item, nullptr, QStringLiteral("ARCHIVE_TOTAL_SIZE_LIMIT"), IssueSeverity::Critical,
                      QStringLiteral("Archive total uncompressed size limit exceeded"),
                      QStringLiteral("Combined uncompressed contents exceed the configured safety limit."),
                      archivePath, QStringLiteral("total_size"),
                      QStringLiteral("≤ %1 MiB").arg(limits.maxArchiveTotalBytes / (1024 * 1024)),
                      QStringLiteral("exceeds limit"),
                      QStringLiteral("Potential zip-bomb package."),
                      QStringLiteral("Reject this untrusted archive."), SafeRemediationKind::None);
            break;
        }
        totalUncomp += static_cast<qint64>(st.m_uncomp_size);

        if (!st.m_is_directory && QFileInfo(entryName).fileName().compare(QStringLiteral("manifest.json"), Qt::CaseInsensitive) == 0) {
            ++manifestCount;
            if (st.m_uncomp_size > static_cast<mz_uint64>(limits.maxJsonBytes)) {
                pushIssue(item, nullptr, QStringLiteral("MANIFEST_OVERSIZED"), IssueSeverity::Error,
                          QStringLiteral("Oversized manifest.json"),
                          QStringLiteral("Manifest exceeds maximum JSON size limit and was not parsed."),
                          archivePath, entryName,
                          QStringLiteral("≤ %1 MiB").arg(limits.maxJsonBytes / (1024 * 1024)),
                          QStringLiteral("%1 bytes").arg(st.m_uncomp_size),
                          QStringLiteral("Manifest validation skipped for safety."),
                          QStringLiteral("Inspect why manifest.json is unusually large."));
                continue;
            }
            QByteArray jsonBytes(static_cast<qsizetype>(st.m_uncomp_size), '\0');
            if (!mz_zip_reader_extract_to_mem(&zip, i, jsonBytes.data(), static_cast<size_t>(jsonBytes.size()), 0)) {
                pushIssue(item, nullptr, QStringLiteral("ARCHIVE_EXTRACT_MEM_FAIL"), IssueSeverity::Error,
                          QStringLiteral("Failed to read manifest from archive"),
                          QStringLiteral("CRC or decompression failed when reading manifest.json."),
                          archivePath, entryName,
                          QStringLiteral("Valid compressed manifest"), QStringLiteral("read failed"),
                          QStringLiteral("Cannot validate package metadata."),
                          QStringLiteral("Re-download the archive."));
                continue;
            }
            QJsonParseError err;
            const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject()) {
                pushIssue(item, nullptr, QStringLiteral("MANIFEST_MALFORMED_JSON"), IssueSeverity::Critical,
                          QStringLiteral("Malformed manifest.json"),
                          err.errorString(), archivePath, entryName,
                          QStringLiteral("Valid JSON object"), QStringLiteral("syntax error"),
                          QStringLiteral("Pack cannot be parsed or loaded."),
                          QStringLiteral("Fix JSON syntax errors or replace the package."));
            } else {
                validateManifestObject(doc.object(), archivePath + QStringLiteral(":") + entryName, server, item, nullptr);
            }
        }
    }

    if (manifestCount == 0 && item.issues.isEmpty()) {
        item.confidence = VerificationConfidence::Incomplete;
        pushIssue(item, nullptr, QStringLiteral("ARCHIVE_NO_MANIFEST"), IssueSeverity::Warning,
                  QStringLiteral("No manifest.json found in archive"),
                  QStringLiteral("No Bedrock manifest.json was detected inside this ZIP archive."),
                  archivePath, {}, QStringLiteral("manifest.json"), QStringLiteral("missing"),
                  QStringLiteral("Archive may not be a standard Bedrock pack."),
                  QStringLiteral("Verify the package format before importing."));
    }

    mz_zip_reader_end(&zip);
    finalizeItemStatus(item);
    return item;
}

CompatibilityReport scanServerBlocking(const ServerDefinition &server,
                                       const QJsonArray &companionPlugins,
                                       const ScanLimits &limits,
                                       const std::atomic_bool *cancel,
                                       quint64 generation)
{
    QElapsedTimer timer;
    timer.start();

    CompatibilityReport report;
    report.serverId = server.id;
    report.serverName = server.name;
    report.serverDirectory = server.directory;
    report.loaderKind = detectLoaderKind(server);
    report.bedrockVersion = server.minecraft;
    report.endstoneVersion = server.endstone;
    report.scanGeneration = generation;
    report.scannedAtUtc = QDateTime::currentDateTimeUtc();
    report.coverage.runtimeDisclaimer = QStringLiteral(
        "Static analysis checks manifests, versions, dependencies, conflicts, and world references. "
        "It cannot guarantee runtime gameplay behavior or detect arbitrary script bugs without running the server.");
    report.coverage.staticChecksSummary = QStringLiteral(
        "Checked Bedrock manifests, Endstone/LeviLamina plugin metadata, version compatibility, dependency graph, "
        "duplicate UUID/ID conflicts, file overlaps, and world activation references.");

    auto checkCancelled = [&]() -> bool {
        if (cancel && cancel->load()) {
            report.cancelled = true;
            report.durationMs = timer.elapsed();
            return true;
        }
        return false;
    };

    if (server.directory.isEmpty() || !QDir(server.directory).exists()) {
        report.coverage.skippedItems++;
        report.coverage.skippedReasons.append(QStringLiteral("Server directory does not exist."));
        report.durationMs = timer.elapsed();
        return report;
    }

    // 1. Scan Bedrock packs (global + per-world)
    QList<Pack> packs = installedPacks(server);
    if (checkCancelled()) return report;

    // Also inspect pack directories whose manifest.json exists or is oversized so we never silently skip broken packs.
    const QStringList worlds = listWorlds(server.directory);
    QHash<QString, QStringList> worldActiveRefs; // key: "uuid/version" -> worlds
    QHash<QString, QList<Pack>> packsByUuid;
    QMultiHash<QString, QString> moduleUuidOwners; // moduleUuid -> itemId

    int packItemIdx = 0;
    QHash<QString, int> packIndexById;
    QHash<QString, QString> packItemIdByKey;
    QHash<QString, QList<int>> itemIndicesByUuid;
    QHash<QString, QList<int>> itemIndicesByUuidVer;
    QHash<QString, int> itemIndexById;
    QHash<QString, QStringList> depAdj; // itemId -> target itemIds
    QHash<QString, QHash<QString, QSet<QString>>> requiredConstraintsByTargetUuid; // targetUuid -> requester -> versions

    for (const auto &pack : packs) {
        if (checkCancelled()) return report;
        if (report.items.size() >= limits.maxScannedItems) {
            report.coverage.skippedItems++;
            if (!report.coverage.skippedReasons.contains(QStringLiteral("Reached maximum scanned item safety limit.")))
                report.coverage.skippedReasons.append(QStringLiteral("Reached maximum scanned item safety limit."));
            break;
        }

        CompatibilityItemReport item;
        item.id = QStringLiteral("pack:%1:%2").arg(pack.world.isEmpty() ? QStringLiteral("global") : pack.world,
                                                   QFileInfo(pack.path).fileName().toLower());
        item.name = pack.name.isEmpty() ? QFileInfo(pack.path).fileName() : pack.name;
        item.version = pack.version;
        item.path = pack.path;
        item.world = pack.world;
        item.uuid = pack.uuid;
        item.kind = !pack.world.isEmpty() ? ContentKind::WorldPack
                  : (pack.kind == PackKind::Behavior ? ContentKind::BehaviorPack
                  : (pack.kind == PackKind::Resource ? ContentKind::ResourcePack : ContentKind::Unknown));
        item.status = CompatibilityStatus::Compatible;
        item.confidence = VerificationConfidence::StaticVerified;

        const QString manifestPath = QDir(pack.path).filePath(QStringLiteral("manifest.json"));
        report.coverage.scannedPacks++;
        report.coverage.scannedFiles++;

        // Map existing BedrockPacks static findings honestly into CompatibilityIssue records.
        for (const auto &fi : pack.issues) {
            IssueSeverity sev = IssueSeverity::Warning;
            QString code = fi.code.toUpper();
            QString title = fi.message;
            QString expected;
            QString actual;
            QString impact = QStringLiteral("Pack may fail to load or function incorrectly.");
            QString advice = QStringLiteral("Review the flagged manifest field and test in a disposable world.");

            switch (fi.finding) {
            case Finding::Unsupported:
                sev = IssueSeverity::Error;
                if (fi.code == QLatin1String("script_internal")) {
                    code = QStringLiteral("SCRIPT_INTERNAL_MODULE");
                    title = QStringLiteral("Internal Script API module is not allowed");
                    expected = QStringLiteral("Public stable Script API module");
                    actual = fi.field;
                } else if (fi.code == QLatin1String("manifest_format")) {
                    code = QStringLiteral("MANIFEST_INVALID_FORMAT");
                    title = QStringLiteral("Unsupported manifest format_version");
                    expected = QStringLiteral("1, 2, or 3");
                }
                break;
            case Finding::Incompatible:
                sev = IssueSeverity::Critical;
                if (fi.code == QLatin1String("manifest_json")) {
                    code = QStringLiteral("MANIFEST_MALFORMED_JSON");
                    title = QStringLiteral("Malformed manifest.json");
                    expected = QStringLiteral("Valid JSON object");
                    actual = QStringLiteral("parse error");
                    item.confidence = VerificationConfidence::Incomplete;
                } else if (fi.code == QLatin1String("engine_too_old")) {
                    code = QStringLiteral("RUNTIME_ENGINE_TOO_OLD");
                    title = QStringLiteral("Server Bedrock version is too old");
                    expected = QStringLiteral("≥ %1").arg(pack.minimumEngine);
                    actual = server.minecraft;
                    advice = QStringLiteral("Update Bedrock Dedicated Server or install an older pack version.");
                } else if (fi.code == QLatin1String("folder_type")) {
                    code = QStringLiteral("PACK_FOLDER_TYPE_MISMATCH");
                    title = QStringLiteral("Pack placed in wrong folder");
                    advice = QStringLiteral("Move behavior packs to behavior_packs and resource packs to resource_packs.");
                } else if (fi.code == QLatin1String("script_entry")) {
                    code = QStringLiteral("SCRIPT_ENTRY_MISSING");
                    title = QStringLiteral("Missing or unsafe script entry file");
                    advice = QStringLiteral("Verify the script entry path exists inside the pack.");
                } else if (fi.code == QLatin1String("script_newer")) {
                    code = QStringLiteral("SCRIPT_API_TOO_NEW");
                    title = QStringLiteral("Script API version exceeds verified server support");
                    advice = QStringLiteral("Update Bedrock Dedicated Server or use a compatible pack version.");
                } else if (fi.code == QLatin1String("header_fields")) {
                    code = QStringLiteral("MANIFEST_HEADER_INVALID");
                    title = QStringLiteral("Invalid manifest header UUID or version");
                } else if (fi.code == QLatin1String("module_identity")) {
                    code = QStringLiteral("MANIFEST_MODULE_INVALID");
                    title = QStringLiteral("Invalid or duplicate module UUID in manifest");
                }
                break;
            case Finding::Missing:
                // Handled cleanly in our unified dependency graph pass below for richer diagnostics.
                continue;
            case Finding::Conflict:
                // Handled cleanly in our unified conflict pass below.
                continue;
            case Finding::Experimental:
                sev = IssueSeverity::Warning;
                code = QStringLiteral("SCRIPT_EXPERIMENTAL_API");
                title = QStringLiteral("Requires Beta APIs / Experimental Gameplay");
                advice = QStringLiteral("Enable Beta APIs in world settings if you choose to run this pack.");
                break;
            case Finding::Warning:
                sev = IssueSeverity::Warning;
                break;
            case Finding::Unknown:
                sev = IssueSeverity::Notice;
                item.confidence = VerificationConfidence::StaticHeuristic;
                if (fi.code == QLatin1String("engine_unknown")) {
                    code = QStringLiteral("ENGINE_UNKNOWN");
                    title = QStringLiteral("Server Bedrock version is unknown");
                    advice = QStringLiteral("Set or detect the server's Bedrock version to verify compatibility.");
                } else if (fi.code == QLatin1String("engine_unspecified")) {
                    code = QStringLiteral("MANIFEST_MISSING_ENGINE");
                    title = QStringLiteral("No min_engine_version declared");
                } else if (fi.code == QLatin1String("script_catalog")) {
                    code = QStringLiteral("SCRIPT_CATALOG_UNKNOWN");
                    title = QStringLiteral("Unrecognized Script API module");
                } else if (fi.code == QLatin1String("script_major")) {
                    code = QStringLiteral("SCRIPT_MAJOR_UNKNOWN");
                    title = QStringLiteral("Unrecognized Script API major version");
                }
                break;
            }
            pushIssue(item, &report, code, sev, title, fi.message,
                      manifestPath, fi.field, expected, actual, impact, advice);
        }

        // Track module UUIDs across all packs for duplicate detection.
        for (const auto &mv : pack.manifest.value(QStringLiteral("modules")).toArray()) {
            const QString mUuid = cleanUuid(mv.toObject().value(QStringLiteral("uuid")));
            if (!mUuid.isEmpty())
                moduleUuidOwners.insert(mUuid, item.id);
        }

        // Track dependencies list for display.
        for (const auto &dep : pack.dependencies) {
            if (!dep.uuid.isEmpty()) {
                item.dependencies.append(QStringLiteral("%1 (%2)").arg(dep.uuid, dep.version));
                requiredConstraintsByTargetUuid[dep.uuid][item.id].insert(dep.version);
            } else if (!dep.module.isEmpty()) {
                item.dependencies.append(QStringLiteral("%1 %2").arg(dep.module, dep.version));
            }
        }

        if (!pack.uuid.isEmpty()) {
            packsByUuid[pack.uuid].append(pack);
            if (!pack.version.isEmpty())
                packItemIdByKey.insert(pack.uuid + '/' + pack.version, item.id);
        }

        packIndexById.insert(item.id, packItemIdx);
        itemIndexById.insert(item.id, report.items.size());
        if (!item.uuid.isEmpty()) {
            itemIndicesByUuid[item.uuid].append(report.items.size());
            itemIndicesByUuidVer[item.uuid + '/' + item.version].append(report.items.size());
        }
        ++packItemIdx;
        report.items.append(std::move(item));
    }

    // 2. Pack duplicate UUID & module UUID conflict detection (O(N) via hash indexes)
    for (auto it = packsByUuid.cbegin(); it != packsByUuid.cend(); ++it) {
        if (checkCancelled()) return report;
        const auto &list = it.value();
        if (list.size() < 2) continue;
        QHash<QString, int> countByVer;
        for (const auto &p : list) ++countByVer[p.version];
        for (auto vit = countByVer.cbegin(); vit != countByVer.cend(); ++vit) {
            if (vit.value() < 2) continue;
            const auto indices = itemIndicesByUuidVer.value(it.key() + '/' + vit.key());
            for (int itemIdx : indices) {
                auto &item = report.items[itemIdx];
                item.conflictsWith.append(QStringLiteral("Duplicate UUID %1 (%2)").arg(it.key(), vit.key()));
                pushIssue(item, &report, QStringLiteral("CONFLICT_DUPLICATE_UUID"), IssueSeverity::Error,
                          QStringLiteral("Duplicate pack UUID and version"),
                          QStringLiteral("Multiple installed packs share the same header UUID and version."),
                          QDir(item.path).filePath(QStringLiteral("manifest.json")), QStringLiteral("header.uuid"),
                          QStringLiteral("Unique pack UUID/version"), QStringLiteral("%1 (%2)").arg(it.key(), vit.key()),
                          QStringLiteral("Bedrock may load only one pack or report a collision."),
                          QStringLiteral("Remove the duplicate pack copy."));
            }
        }
    }

    {
        QHash<QString, QSet<QString>> moduleOwnersSet;
        for (auto it = moduleUuidOwners.cbegin(); it != moduleUuidOwners.cend(); ++it)
            moduleOwnersSet[it.key()].insert(it.value());
        for (auto it = moduleOwnersSet.cbegin(); it != moduleOwnersSet.cend(); ++it) {
            if (it.value().size() < 2) continue;
            const QString &mUuid = it.key();
            for (const QString &ownerId : it.value()) {
                const int itemIdx = itemIndexById.value(ownerId, -1);
                if (itemIdx < 0) continue;
                auto &item = report.items[itemIdx];
                item.conflictsWith.append(QStringLiteral("Module UUID %1").arg(mUuid));
                pushIssue(item, &report, QStringLiteral("CONFLICT_DUPLICATE_MODULE_UUID"), IssueSeverity::Error,
                          QStringLiteral("Duplicate module UUID across packs"),
                          QStringLiteral("Two or more packs declare the same module UUID, which causes Bedrock load conflicts."),
                          QDir(item.path).filePath(QStringLiteral("manifest.json")), QStringLiteral("modules[].uuid"),
                          QStringLiteral("Globally unique module UUID"), mUuid,
                          QStringLiteral("One of the conflicting packs may fail to register its module."),
                          QStringLiteral("Remove the duplicate pack or contact the pack author."));
            }
        }
    }

    // 3. Pack dependency graph, missing deps, version mismatches, conflicting constraints, cycles
    for (int idx = 0; idx < packs.size() && idx < report.items.size(); ++idx) {
        if (checkCancelled()) return report;
        const auto &pack = packs[idx];
        auto &item = report.items[idx];
        for (const auto &dep : pack.dependencies) {
            if (dep.uuid.isEmpty()) continue;
            const auto candidates = packsByUuid.value(dep.uuid);
            if (candidates.isEmpty()) {
                pushIssue(item, &report, QStringLiteral("DEP_MISSING"), IssueSeverity::Critical,
                          QStringLiteral("Missing required dependency"),
                          QStringLiteral("Required Bedrock pack dependency is not installed."),
                          QDir(pack.path).filePath(QStringLiteral("manifest.json")), QStringLiteral("dependencies"),
                          QStringLiteral("%1 (%2)").arg(dep.uuid, dep.version), QStringLiteral("not installed"),
                          QStringLiteral("This pack cannot be activated cleanly without its dependency."),
                          QStringLiteral("Install the required dependency pack matching this UUID and version."));
                continue;
            }
            bool exactMatch = false;
            QStringList availableVers;
            for (const auto &cand : candidates) {
                if (!availableVers.contains(cand.version))
                    availableVers.append(cand.version);
                if (cand.version == dep.version) {
                    exactMatch = true;
                    const QString targetId = packItemIdByKey.value(cand.uuid + '/' + cand.version);
                    if (!targetId.isEmpty())
                        depAdj[item.id].append(targetId);
                }
            }
            if (!exactMatch) {
                pushIssue(item, &report, QStringLiteral("DEP_VERSION_MISMATCH"), IssueSeverity::Error,
                          QStringLiteral("Dependency version mismatch"),
                          QStringLiteral("The dependency pack is installed, but not at the required version."),
                          QDir(pack.path).filePath(QStringLiteral("manifest.json")), QStringLiteral("dependencies"),
                          QStringLiteral("%1 (%2)").arg(dep.uuid, dep.version),
                          availableVers.join(QStringLiteral(", ")),
                          QStringLiteral("Server activation may fail or cause missing assets/scripts."),
                          QStringLiteral("Install the matching dependency version or update this pack."));
            }
        }
    }

    // Conflicting required version constraints on the same pack UUID
    for (auto it = requiredConstraintsByTargetUuid.cbegin(); it != requiredConstraintsByTargetUuid.cend(); ++it) {
        QSet<QString> distinctVersions;
        for (const auto &verSet : it.value()) {
            for (const QString &v : verSet)
                distinctVersions.insert(v);
        }
        if (distinctVersions.size() > 1) {
            const QStringList verList = distinctVersions.values();
            for (auto rit = it.value().cbegin(); rit != it.value().cend(); ++rit) {
                const int itemIdx = itemIndexById.value(rit.key(), -1);
                if (itemIdx < 0) continue;
                auto &item = report.items[itemIdx];
                pushIssue(item, &report, QStringLiteral("DEP_CONFLICTING_CONSTRAINTS"), IssueSeverity::Warning,
                          QStringLiteral("Conflicting dependency version requirements"),
                          QStringLiteral("Different packs require different versions of the same dependency UUID."),
                          QDir(item.path).filePath(QStringLiteral("manifest.json")), QStringLiteral("dependencies"),
                          QStringLiteral("Single consistent version"),
                          QStringLiteral("%1 requires {%2}").arg(it.key(), verList.join(QStringLiteral(", "))),
                          QStringLiteral("Activating both packs together in the same world may fail."),
                          QStringLiteral("Align pack versions so all dependents agree on the same dependency version."));
            }
        }
    }

    // 4. World activation integrity checks
    for (const QString &world : worlds) {
        if (checkCancelled()) return report;
        const auto wp = worldPacks(server.directory, world);
        if (!wp.error.isEmpty()) {
            CompatibilityItemReport worldItem;
            worldItem.id = QStringLiteral("world:%1").arg(world.toLower());
            worldItem.name = QStringLiteral("World: %1").arg(world);
            worldItem.kind = ContentKind::WorldPack;
            worldItem.path = QDir(server.directory).filePath(QStringLiteral("worlds/%1").arg(world));
            worldItem.world = world;
            worldItem.status = CompatibilityStatus::Incompatible;
            worldItem.confidence = VerificationConfidence::Incomplete;
            pushIssue(worldItem, &report, QStringLiteral("WORLD_CONFIG_MALFORMED"), IssueSeverity::Critical,
                      QStringLiteral("Malformed world pack configuration"),
                      wp.error, worldItem.path, QStringLiteral("world_*_packs.json"),
                      QStringLiteral("Valid JSON array"), QStringLiteral("invalid"),
                      QStringLiteral("World pack activation cannot be verified or edited safely."),
                      QStringLiteral("Inspect and repair world_behavior_packs.json and world_resource_packs.json."));
            finalizeItemStatus(worldItem);
            report.items.append(std::move(worldItem));
            continue;
        }

        const auto checkRefs = [&](const QJsonArray &refs, const QString &fileName) {
            const QString refPath = QDir(server.directory).filePath(QStringLiteral("worlds/%1/%2").arg(world, fileName));
            for (const auto &entry : refs) {
                const QJsonObject obj = entry.toObject();
                const QString pUuid = cleanUuid(obj.value(QStringLiteral("pack_id")));
                const QString pVer = parseVersionText(obj.value(QStringLiteral("version")));
                if (pUuid.isEmpty()) continue;
                worldActiveRefs[pUuid + '/' + pVer].append(world);
                const auto candidates = packsByUuid.value(pUuid);
                if (candidates.isEmpty()) {
                    CompatibilityItemReport refItem;
                    refItem.id = QStringLiteral("worldref:%1:%2").arg(world.toLower(), pUuid);
                    refItem.name = QStringLiteral("World '%1' missing pack").arg(world);
                    refItem.version = pVer;
                    refItem.uuid = pUuid;
                    refItem.world = world;
                    refItem.kind = ContentKind::WorldPack;
                    refItem.path = QFileInfo(refPath).absolutePath();
                    refItem.confidence = VerificationConfidence::StaticVerified;
                    pushIssue(refItem, &report, QStringLiteral("WORLD_REF_MISSING_PACK"), IssueSeverity::Error,
                              QStringLiteral("World references missing pack"),
                              QStringLiteral("The world configuration activates a pack UUID that is not installed."),
                              refPath, QStringLiteral("pack_id"),
                              QStringLiteral("Installed pack %1 (%2)").arg(pUuid, pVer), QStringLiteral("missing"),
                              QStringLiteral("Server will log a missing-pack error when loading this world."),
                              QStringLiteral("Install the missing pack or deactivate the stale reference from the world."));
                    finalizeItemStatus(refItem);
                    report.items.append(std::move(refItem));
                    continue;
                }
                const bool exact = std::any_of(candidates.cbegin(), candidates.cend(),
                    [&pVer](const Pack &p) { return p.version == pVer; });
                if (!exact && !pVer.isEmpty()) {
                    const auto indices = itemIndicesByUuid.value(pUuid);
                    for (int itemIdx : indices) {
                        auto &item = report.items[itemIdx];
                        pushIssue(item, &report, QStringLiteral("WORLD_REF_VERSION_MISMATCH"), IssueSeverity::Warning,
                                  QStringLiteral("World references a different pack version"),
                                  QStringLiteral("World '%1' requests a version that does not match the installed pack.").arg(world),
                                  refPath, QStringLiteral("version"),
                                  pVer, item.version,
                                  QStringLiteral("World may fail to activate this version."),
                                  QStringLiteral("Reactivate the installed version in the world's pack settings."));
                    }
                } else {
                    const auto indices = itemIndicesByUuidVer.value(pUuid + '/' + pVer);
                    for (int itemIdx : indices) {
                        auto &item = report.items[itemIdx];
                        if (!item.activeInWorlds.contains(world))
                            item.activeInWorlds.append(world);
                    }
                }
            }
        };
        checkRefs(wp.behavior, QStringLiteral("world_behavior_packs.json"));
        checkRefs(wp.resources, QStringLiteral("world_resource_packs.json"));
    }

    // 5. Bounded file-overlap conflict detection across installed packs
    if (!packs.isEmpty() && !checkCancelled()) {
        const QStringList overlaps = contentConflicts(packs, cancel);
        int addedOverlaps = 0;
        for (const QString &conflict : overlaps) {
            if (addedOverlaps >= 25) break;
            if (conflict.startsWith(QStringLiteral("Scan stopped"))) {
                report.coverage.skippedReasons.append(conflict);
                break;
            }
            for (auto &item : report.items) {
                if (item.kind == ContentKind::BehaviorPack || item.kind == ContentKind::ResourcePack || item.kind == ContentKind::WorldPack) {
                    if (conflict.contains(item.name)) {
                        item.conflictsWith.append(conflict.left(180));
                        pushIssue(item, &report, QStringLiteral("CONFLICT_FILE_OVERLAP"), IssueSeverity::Warning,
                                  QStringLiteral("Overlapping pack asset or identifier"),
                                  conflict, QDir(item.path).filePath(QStringLiteral("manifest.json")), QStringLiteral("assets"),
                                  QStringLiteral("Unique identifier/path"), QStringLiteral("collision"),
                                  QStringLiteral("Load order will determine which pack overrides the other."),
                                  QStringLiteral("Check pack load order in the world configuration or remove conflicting packs."));
                        ++addedOverlaps;
                        break;
                    }
                }
            }
        }
    }

    // 6. Plugins and LeviLamina mods inspection
    const QList<PluginInfo> plugins = installedPlugins(server, companionPlugins);
    QHash<QString, QStringList> pluginIdOwners;
    QHash<QString, QString> pluginItemIdByNormName;
    QHash<QString, QVersionNumber> pluginVerByNormName;
    QList<std::pair<QString, PluginInfo>> pluginItems;

    for (const auto &plugin : plugins) {
        if (checkCancelled()) return report;
        if (report.items.size() >= limits.maxScannedItems) {
            report.coverage.skippedItems++;
            break;
        }
        const bool isLeviMod = plugin.type.contains(QStringLiteral("LeviLamina"), Qt::CaseInsensitive);
        CompatibilityItemReport item;
        item.id = QStringLiteral("plugin:%1").arg(plugin.path.toLower());
        item.name = plugin.name.isEmpty() ? QFileInfo(plugin.path).fileName() : plugin.name;
        item.version = plugin.version;
        item.path = plugin.path;
        item.kind = isLeviMod ? ContentKind::LeviLaminaMod : ContentKind::EndstonePlugin;
        item.status = CompatibilityStatus::Compatible;
        item.confidence = plugin.error.isEmpty() ? VerificationConfidence::StaticVerified : VerificationConfidence::Incomplete;
        report.coverage.scannedPlugins++;
        report.coverage.scannedFiles++;

        if (isLeviMod && server.leviLamina.isEmpty()) {
            pushIssue(item, &report, QStringLiteral("LOADER_MISMATCH_LEVILAMINA"), IssueSeverity::Critical,
                      QStringLiteral("LeviLamina mod on non-LeviLamina server"),
                      QStringLiteral("Native LeviLamina mods cannot run on %1 servers.").arg(report.loaderKind),
                      plugin.path, QStringLiteral("loader"),
                      QStringLiteral("LeviLamina"), report.loaderKind,
                      QStringLiteral("Mod will not load; unmodified LeviLamina DLL compatibility remains disabled."),
                      QStringLiteral("Remove this mod or run it on a dedicated LeviLamina server."));
        } else if (!isLeviMod && server.endstone.isEmpty()) {
            pushIssue(item, &report, QStringLiteral("LOADER_MISMATCH_ENDSTONE"), IssueSeverity::Critical,
                      QStringLiteral("Endstone plugin on non-Endstone server"),
                      QStringLiteral("Endstone plugins require an Endstone server runtime."),
                      plugin.path, QStringLiteral("loader"),
                      QStringLiteral("Endstone"), report.loaderKind,
                      QStringLiteral("Plugin will not be loaded by %1.").arg(report.loaderKind),
                      QStringLiteral("Install Endstone on this server or remove the plugin."));
        }

        if (!plugin.error.isEmpty()) {
            pushIssue(item, &report, QStringLiteral("PLUGIN_INVALID"), IssueSeverity::Critical,
                      QStringLiteral("Plugin validation failed"),
                      plugin.error, plugin.path, QStringLiteral("metadata"),
                      QStringLiteral("Valid plugin package"), QStringLiteral("error"),
                      QStringLiteral("Plugin may fail to load or crash during startup."),
                      QStringLiteral("Review the plugin version, platform ABI, and installation files."));
        }
        for (const auto &warn : plugin.warnings) {
            pushIssue(item, &report, QStringLiteral("PLUGIN_WARNING"), IssueSeverity::Warning,
                      QStringLiteral("Plugin compatibility warning"),
                      warn, plugin.path, QStringLiteral("metadata"),
                      QString{}, QString{},
                      QStringLiteral("Plugin may behave unexpectedly at runtime."),
                      QStringLiteral("Verify the plugin logs after server startup."));
        }

        const QString norm = pluginIdentity(item.name);
        if (!norm.isEmpty()) {
            pluginIdOwners[norm].append(item.id);
            pluginItemIdByNormName.insert(norm, item.id);
            pluginVerByNormName.insert(norm, QVersionNumber::fromString(plugin.version));
        }
        const auto deps = pluginDependencies(plugin);
        for (const auto &d : deps)
            item.dependencies.append(d.constraint.isEmpty() ? d.name : QStringLiteral("%1 %2").arg(d.name, d.constraint));

        pluginItems.append({item.id, plugin});
        itemIndexById.insert(item.id, report.items.size());
        report.items.append(std::move(item));
    }

    // Duplicate plugin ID conflict check (O(N) via hash index)
    for (auto it = pluginIdOwners.cbegin(); it != pluginIdOwners.cend(); ++it) {
        if (it.value().size() < 2) continue;
        for (const QString &ownerId : it.value()) {
            const int itemIdx = itemIndexById.value(ownerId, -1);
            if (itemIdx < 0) continue;
            auto &item = report.items[itemIdx];
            item.conflictsWith.append(QStringLiteral("Duplicate plugin ID %1").arg(it.key()));
            pushIssue(item, &report, QStringLiteral("CONFLICT_DUPLICATE_PLUGIN_ID"), IssueSeverity::Error,
                      QStringLiteral("Duplicate plugin identifier"),
                      QStringLiteral("Multiple plugins normalize to the same identifier '%1'.").arg(it.key()),
                      item.path, QStringLiteral("name"),
                      QStringLiteral("Unique plugin name"), it.key(),
                      QStringLiteral("Server loader may skip one plugin or cause conflicting commands."),
                      QStringLiteral("Keep only one copy of this plugin."));
        }
    }

    // Plugin dependency graph checks (O(1) item lookup)
    for (const auto &[itemId, plugin] : pluginItems) {
        const int itemIdx = itemIndexById.value(itemId, -1);
        if (itemIdx < 0) continue;
        auto &item = report.items[itemIdx];
        for (const auto &dep : pluginDependencies(plugin)) {
            const QString targetNorm = pluginIdentity(dep.name);
            if (targetNorm.isEmpty()) continue;
            if (!pluginItemIdByNormName.contains(targetNorm)) {
                pushIssue(item, &report,
                          dep.optional ? QStringLiteral("DEP_OPTIONAL_MISSING") : QStringLiteral("DEP_MISSING"),
                          dep.optional ? IssueSeverity::Notice : IssueSeverity::Critical,
                          dep.optional ? QStringLiteral("Optional plugin dependency not installed")
                                       : QStringLiteral("Missing required plugin dependency"),
                          QStringLiteral("Plugin '%1' declares %2 dependency '%3'.")
                              .arg(item.name, dep.optional ? QStringLiteral("optional") : QStringLiteral("required"), dep.name),
                          plugin.path, QStringLiteral("dependencies"),
                          dep.constraint.isEmpty() ? dep.name : QStringLiteral("%1 %2").arg(dep.name, dep.constraint),
                          QStringLiteral("not installed"),
                          dep.optional ? QStringLiteral("Optional features provided by this dependency will be unavailable.")
                                       : QStringLiteral("Plugin may fail to enable on server startup."),
                          QStringLiteral("Install '%1' if required by this plugin.").arg(dep.name));
                continue;
            }
            const QString targetId = pluginItemIdByNormName.value(targetNorm);
            depAdj[itemId].append(targetId);
            if (!dep.constraint.isEmpty() && !satisfiesConstraint(pluginVerByNormName.value(targetNorm), dep.constraint)) {
                pushIssue(item, &report, QStringLiteral("DEP_VERSION_MISMATCH"), IssueSeverity::Error,
                          QStringLiteral("Plugin dependency version mismatch"),
                          QStringLiteral("Installed version of '%1' does not satisfy constraint '%2'.").arg(dep.name, dep.constraint),
                          plugin.path, QStringLiteral("dependencies"),
                          dep.constraint, pluginVerByNormName.value(targetNorm).toString(),
                          QStringLiteral("Plugin API calls may fail at runtime."),
                          QStringLiteral("Update '%1' to satisfy the declared constraint.").arg(dep.name));
            }
        }
    }

    // 7. Circular dependency detection across packs + plugins
    QHash<QString, int> color;
    QStringList stack;
    QSet<QString> reportedCycles;
    QList<QStringList> cycles;
    for (const QString &node : depAdj.keys()) {
        if (color.value(node, 0) == 0)
            detectCyclesDfs(node, depAdj, color, stack, reportedCycles, cycles);
    }
    for (const auto &cycle : cycles) {
        QStringList displayNames;
        displayNames.reserve(cycle.size());
        for (const QString &id : cycle) {
            const int idx = itemIndexById.value(id, -1);
            displayNames.append(idx >= 0 ? report.items[idx].name : id);
        }
        const QString cycleText = displayNames.join(QStringLiteral(" → "));
        for (const QString &id : cycle) {
            const int idx = itemIndexById.value(id, -1);
            if (idx < 0) continue;
            auto &item = report.items[idx];
            pushIssue(item, &report, QStringLiteral("DEP_CYCLE"), IssueSeverity::Error,
                      QStringLiteral("Circular dependency detected"),
                      QStringLiteral("Items form a circular dependency loop: %1").arg(cycleText),
                      item.path, QStringLiteral("dependencies"),
                      QStringLiteral("Acyclic dependency graph"), cycleText,
                      QStringLiteral("Loader may fail to determine a valid initialization order."),
                      QStringLiteral("Break the circular dependency between these packages."));
        }
    }

    // 8. Finalize honest item statuses
    for (auto &item : report.items)
        finalizeItemStatus(item);

    report.durationMs = timer.elapsed();
    return report;
}

CompatibilityService::CompatibilityService(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<content::compat::CompatibilityReport>("content::compat::CompatibilityReport");
    connect(&watcher_, &QFutureWatcher<CompatibilityReport>::finished, this, [this] {
        const CompatibilityReport report = watcher_.result();
        const QString finishedServer = report.serverId;
        const bool wasCurrent = (report.scanGeneration == activeGeneration_ && finishedServer == activeServerId_);
        scanning_ = false;
        if (report.cancelled) {
            if (wasCurrent)
                emit scanCancelled(finishedServer);
            return;
        }
        if (!wasCurrent) {
            // Discard stale completion after server switch or forced rescan.
            return;
        }
        reports_.insert(finishedServer, report);
        emit scanFinished(report);
    });
}

CompatibilityService::~CompatibilityService()
{
    cancelScan();
    if (watcher_.isRunning())
        watcher_.waitForFinished();
}

const CompatibilityReport *CompatibilityService::lastReport(const QString &serverId) const
{
    const auto it = reports_.constFind(serverId);
    return it == reports_.cend() ? nullptr : &it.value();
}

bool CompatibilityService::hasReport(const QString &serverId) const
{
    return reports_.contains(serverId);
}

void CompatibilityService::requestScan(const ServerDefinition &server,
                                       const QJsonArray &companionPlugins,
                                       bool force,
                                       const ScanLimits &limits)
{
    if (server.id.isEmpty())
        return;
    if (scanning_ && activeServerId_ == server.id && !force)
        return; // Deduplicate concurrent scan for the same server.

    if (scanning_) {
        if (cancelToken_)
            cancelToken_->store(true);
        if (watcher_.isRunning())
            watcher_.waitForFinished();
    }

    activeServerId_ = server.id;
    activeGeneration_ = ++nextGeneration_;
    cancelToken_ = std::make_shared<std::atomic_bool>(false);
    scanning_ = true;
    emit scanStarted(server.id);

    const auto token = cancelToken_;
    const quint64 gen = activeGeneration_;
    watcher_.setFuture(QtConcurrent::run([server, companionPlugins, limits, token, gen] {
        return scanServerBlocking(server, companionPlugins, limits, token.get(), gen);
    }));
}

void CompatibilityService::cancelScan()
{
    if (cancelToken_)
        cancelToken_->store(true);
}

void CompatibilityService::clearServer(const QString &serverId)
{
    if (activeServerId_ == serverId && scanning_)
        cancelScan();
    reports_.remove(serverId);
}

void clearCacheForTesting()
{
    content::clearManifestCache();
}

std::pair<quint64, quint64> cacheStatsForTesting()
{
    return content::manifestCacheStats();
}

} // namespace content::compat
