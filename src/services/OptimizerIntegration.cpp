#include "services/OptimizerIntegration.hpp"
#include "services/Downloads.hpp"
#include "platform/ProcessTree.hpp"
#include "content/ContentTransaction.hpp"
#include "content/Configuration.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"
#include "server/ServerProcess.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace {
const auto version = QStringLiteral("1.2.0");
const auto releaseBase = QStringLiteral("https://github.com/BuilderH7X/endstone-optimizer/releases/download/v%1/").arg(version);
#ifdef Q_OS_WIN
const auto packageName = QStringLiteral("endstone-optimizer-v%1-windows-x64.zip").arg(version);
const auto pluginName = QStringLiteral("endstone_optimizer.dll");
const auto toolkitName = QStringLiteral("optimizer-tools.exe");
constexpr auto archiveDigest = "2c272885022a27a5409cdcf03fe941475428588a35029fb2d25680b2821683a9";
#else
const auto packageName = QStringLiteral("endstone-optimizer-v%1-linux-x86-64.zip").arg(version);
const auto pluginName = QStringLiteral("endstone_optimizer.so");
const auto toolkitName = QStringLiteral("optimizer-tools");
constexpr auto archiveDigest = "30d455c5a8e380ab0d3b8748549de973d6e8c27165e3fef34bd7de1ca135bb34";
#endif
constexpr qint64 archiveLimit = 16 * 1024 * 1024;

bool compatible(const ServerDefinition &server)
{
    if (!server.leviLamina.isEmpty()) return false;
    if (server.endstone == "0.11.17" && (server.minecraft == "26.70" || server.minecraft == "1.26.70" || server.minecraft == "1.26.70.3"))
        return true;
    if (server.endstone == "0.11.18" && (server.minecraft == "26.71" || server.minecraft == "1.26.71" || server.minecraft == "1.26.71.1"))
        return true;
    return false;
}

OptimizerAdvisorExport lastAdvisor(const QString &root)
{
    const QString relative = QStringLiteral("plugins/optimizer/reports");
    if (!content::pathWithoutLinks(root, relative)) return {};
    const auto directory = QDir(root).filePath(relative);
    QDirIterator reports(directory, {"advisor-*"}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    OptimizerAdvisorExport report;
    static const QRegularExpression id(QStringLiteral(R"(^advisor-[0-9-]{3,64}$)"));
    for (int scanned = 0; scanned < 256 && reports.hasNext(); ++scanned) {
        reports.next();
        if (!id.match(reports.fileName()).hasMatch()) continue;
        const auto path = relative + '/' + reports.fileName() + "/report.json";
        if (!content::pathWithoutLinks(root, path)) continue;
        const QFileInfo file(QDir(root).filePath(path));
        if (!file.isFile() || file.lastModified() <= report.modified) continue;
        const auto data = QJsonDocument::fromJson(content::boundedRead(file.absoluteFilePath(), 1024 * 1024)).object();
        const auto reportVersion = data.value("plugin").toString();
        if (data.value("schema_version").toInt() != 1 || data.value("kind").toString() != "advisor"
            || (reportVersion != version && reportVersion != "1.1.0" && reportVersion != "1.0.0" && reportVersion != "0.9.0")
            || (data.value("endstone").toString() != "0.11.17" && data.value("endstone").toString() != "0.11.18")
            || !data.value("advisor").isObject()) continue;
        report = {file.absoluteFilePath(), file.lastModified(), data};
    }
    return report;
}
}

QString installOptimizerArchive(const ServerDefinition &server, const QByteArray &archive,
                                const QByteArray &checksums, const QString &source, bool updateExisting)
{
    if (!compatible(server)) return QStringLiteral("Optimizer %1 requires Endstone 0.11.17 (BDS 26.70) or 0.11.18 (BDS 26.71).").arg(version);
    if (archive.isEmpty() || archive.size() > archiveLimit || checksums.size() > 4096)
        return QStringLiteral("Invalid Optimizer package size.");
    const QRegularExpression checksum(QStringLiteral("^([a-fA-F0-9]{64})  %1$")
                                      .arg(QRegularExpression::escape(packageName)));
    QByteArray digest;
    for (const auto &line : checksums.split('\n')) {
        const auto match = checksum.match(QString::fromLatin1(line.trimmed()));
        if (!match.hasMatch()) continue;
        if (!digest.isEmpty()) return QStringLiteral("Duplicate Optimizer checksums.");
        digest = match.captured(1).toLatin1().toLower();
    }
    if (digest != archiveDigest || QCryptographicHash::hash(archive, QCryptographicHash::Sha256).toHex() != digest)
        return QStringLiteral("Optimizer download failed SHA-256 verification.");
    QTemporaryDir temporary;
    if (!temporary.isValid()) return QStringLiteral("Could not stage the Optimizer download.");
    const auto zip = temporary.filePath(packageName);
    const auto extracted = temporary.filePath("contents");
    if (!content::saveBytes(zip, archive) || !QDir().mkpath(extracted))
        return QStringLiteral("Could not stage the Optimizer download.");
    const content::ArchiveLimits limits{16, archiveLimit, 32 * 1024 * 1024, 0};
    const auto error = content::extractZip(zip, extracted, limits);
    if (!error.isEmpty()) return error;
    auto plugin = content::inspectPlugin(QDir(extracted).filePath(pluginName), server);
    plugin.version = version;
    QString replace;
    if (updateExisting) {
        const auto installed = content::installedPlugins(server, {});
        for (const auto &item : installed) {
            if (QFileInfo(item.path).fileName().compare(pluginName, Qt::CaseInsensitive) != 0) continue;
            if (!replace.isEmpty()) return QStringLiteral("Keep only one installed copy of Optimizer before updating.");
            if (!item.error.isEmpty() || item.protectedPlugin)
                return QStringLiteral("The installed file did not pass Endstone plugin validation.");
            if (QVersionNumber::fromString(item.version) > QVersionNumber::fromString(version))
                return QStringLiteral("The installed Optimizer is newer than this verified package.");
            replace = item.path;
        }
        if (!replace.isEmpty() && !plugin.hash.isEmpty() && content::sha256File(replace) == plugin.hash) return {};
    }
    return content::installPlugin(server, plugin, replace, source);
}

QString downloadOptimizer(const ServerDefinition &server, bool updateExisting)
{
    if (!compatible(server)) return QStringLiteral("Optimizer %1 requires Endstone 0.11.17 (BDS 26.70) or 0.11.18 (BDS 26.71).").arg(version);
    const auto checksums = downloadHttps(QUrl(releaseBase + "SHA256SUMS"), 4096);
    if (!checksums.error.isEmpty()) return checksums.error;
    const auto source = releaseBase + packageName;
    const auto archive = downloadHttps(QUrl(source), archiveLimit);
    if (!archive.error.isEmpty()) return archive.error;
    return installOptimizerArchive(server, archive.bytes, checksums.bytes, source, updateExisting);
}

namespace {
NetResult runOptimizerToolkit(const QStringList &arguments, int timeout)
{
    const auto archive = downloadHttps(QUrl(releaseBase + packageName), archiveLimit);
    if (!archive.error.isEmpty()) return {{}, archive.error};
    if (QCryptographicHash::hash(archive.bytes, QCryptographicHash::Sha256).toHex() != archiveDigest)
        return {{}, QObject::tr("Optimizer Toolkit download failed SHA-256 verification.")};

    const QTemporaryDir stage;
    const auto files = stage.filePath("contents");
    if (!stage.isValid() || !content::saveBytes(stage.filePath(packageName), archive.bytes) || !QDir().mkpath(files))
        return {{}, QObject::tr("Could not stage the Optimizer Toolkit.")};
    const content::ArchiveLimits limits{16, archiveLimit, 32 * 1024 * 1024, 0};
    const auto extractError = content::extractZip(stage.filePath(packageName), files, limits);
    if (!extractError.isEmpty()) return {{}, extractError};
    const auto program = QDir(files).filePath(toolkitName);
    if (!content::pathWithoutLinks(files, toolkitName) || !QFileInfo(program).isFile())
        return {{}, QObject::tr("The verified archive did not contain the Optimizer Toolkit.")};
#ifndef Q_OS_WIN
    if (!QFile::setPermissions(program, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
        return {{}, QObject::tr("Could not make the verified Toolkit executable.")};
#endif
    QProcess process;
    ProcessTree tree;
    process.setWorkingDirectory(stage.path());
    if (!tree.prepare(process)) return {{}, QObject::tr("Could not isolate the Optimizer Toolkit process.")};
    process.start(program, arguments);
    if (!process.waitForStarted(5000)) return {{}, QObject::tr("Could not start the verified Toolkit.")};
    tree.started(process.processId());
    if (!process.waitForFinished(timeout)) {
        tree.terminate();
        process.kill();
        process.waitForFinished(5000);
        return {{}, QObject::tr("The Optimizer Toolkit timed out.")};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const auto error = QString::fromUtf8(process.readAllStandardError()).trimmed();
#ifdef Q_OS_LINUX
        if (error.contains("libc++.so.1: cannot open") || error.contains("libc++abi.so.1: cannot open"))
            return {{}, QObject::tr("The Optimizer Toolkit requires LLVM 18 C++ runtime libraries. On Ubuntu 24.04, install libc++1-18 and libc++abi1-18.")};
#endif
        return {{}, QObject::tr("The Optimizer Toolkit failed. %1").arg(error.left(300))};
    }
    const auto output = process.readAllStandardOutput();
    if (output.size() > 2 * 1024 * 1024) return {{}, QObject::tr("The Toolkit output exceeded its size limit.")};
    return {output, {}};
}
}

OptimizerToolkitReport compareOptimizerReports(const QString &baseline, const QString &current)
{
    const QFileInfo first(baseline), second(current);
    for (const auto &file : {first, second}) {
        if (!file.isFile() || file.isSymLink() || file.size() > 64 * 1024 * 1024)
            return {{}, QObject::tr("Choose two local advisor JSON reports no larger than 64 MiB each.")};
    }
    if (first.canonicalFilePath() == second.canonicalFilePath())
        return {{}, QObject::tr("Choose two distinct advisor reports.")};
    const auto result = runOptimizerToolkit({"compare", first.absoluteFilePath(), second.absoluteFilePath()}, 30000);
    if (!result.error.isEmpty()) return {{}, result.error};
    const auto report = QJsonDocument::fromJson(result.bytes).object();
    if (report.value("schema_version").toInt() != 1 || !report.value("metadata_match").isBool()
        || !report.value("differences").isArray() || !report.value("metrics").isObject())
        return {{}, QObject::tr("The Toolkit returned an unsupported comparison.")};
    return {report, {}};
}

OptimizerToolkitReport inspectOptimizerPack(const QString &directory, const QString &profile)
{
    const QFileInfo pack(directory);
    if (!pack.isDir() || !content::pathWithoutLinks(pack.absoluteFilePath(), "manifest.json"))
        return {{}, QObject::tr("Choose a loose pack directory with a safe manifest path.")};
    QStringList arguments{"inspect", pack.absoluteFilePath()};
    if (!profile.isEmpty()) {
        const QFileInfo file(profile);
        if (!file.isFile() || file.isSymLink() || file.size() > 64 * 1024 * 1024)
            return {{}, QObject::tr("Choose a local profiling report no larger than 64 MiB.")};
        arguments.append(file.absoluteFilePath());
    }
    const auto result = runOptimizerToolkit(arguments, 30000);
    if (!result.error.isEmpty()) return {{}, result.error};
    const auto report = QJsonDocument::fromJson(result.bytes).object();
    if (report.value("schema_version").toInt() != 1 || !report.value("pack_id").isString()
        || !report.value("source_findings").isArray())
        return {{}, QObject::tr("The Toolkit returned an unsupported report.")};
    return {report, {}};
}

#ifdef Q_OS_WIN
OptimizerToolkitReport bakeOptimizerPacks(const QString &bedrock, const QString &directory, const QString &workspace)
{
    const QFileInfo input(directory), output(workspace);
    const auto canonicalParent = output.dir().canonicalPath();
    if (!input.isDir() || canonicalParent.isEmpty() || output.exists() || output.isSymLink()
        || !content::pathWithoutLinks(canonicalParent, output.fileName()))
        return {{}, QObject::tr("Choose a loose pack collection and a new workspace in an existing safe directory.")};
    const auto target = QDir(canonicalParent).filePath(output.fileName());
    const auto result = runOptimizerToolkit({"optimize-packs", QFileInfo(bedrock).absoluteFilePath(),
        input.absoluteFilePath(), target}, 240000);
    if (!result.error.isEmpty()) return {{}, result.error};
    if (!content::pathWithoutLinks(target, "result.json"))
        return {{}, QObject::tr("The Toolkit report path is unsafe.")};
    const auto report = QJsonDocument::fromJson(content::boundedRead(
        QDir(target).filePath("result.json"), 2 * 1024 * 1024)).object();
    if (report.value("schema_version").toInt() != 1 || !report.value("original_unchanged").toBool()
        || report.value("original_files").toObject().isEmpty() || report.value("optimized_files").toObject().isEmpty()
        || report.value("minimum_client").toString() != "1.26.40")
        return {{}, QObject::tr("The Toolkit returned an unsupported archive validation report.")};
    return {report, {}};
}
#endif

bool optimizerRuntimeSupported(const ServerDefinition &server)
{
    return compatible(server);
}

bool optimizerBinaryPresent(const ServerDefinition &server)
{
    const auto relative = "plugins/" + pluginName;
    return content::pathWithoutLinks(server.directory, relative)
        && QFileInfo(QDir(server.directory).filePath(relative)).isFile();
}

OptimizerAdvisorExport latestOptimizerAdvisor(const ServerDefinition &server)
{
    if (!server.leviLamina.isEmpty()) return {};
    return lastAdvisor(server.directory);
}

QString applyOptimizerTuning(const ServerDefinition &server, const OptimizerAdvisorExport &report)
{
    const QString reportVer = report.data.value("plugin").toString();
    const QString reportEndstone = report.data.value("endstone").toString();
    const QString reportBedrock = report.data.value("bedrock").toString();
    if (!compatible(server) || report.data.value("schema_version").toInt() != 1
        || report.data.value("kind").toString() != "advisor"
        || (reportVer != version && reportVer != "1.1.0" && reportVer != "1.0.0")
        || (reportEndstone != "0.11.17" && reportEndstone != "0.11.18")
        || (reportBedrock != "26.70" && reportBedrock != "1.26.70.3"
            && reportBedrock != "26.71" && reportBedrock != "1.26.71.1"))
        return QStringLiteral("Use an advisor export from Optimizer v%1 (or v1.1.0 / v1.0.0) on the matching Bedrock runtime.").arg(version);
    const auto tuning = report.data.value("tuning").toObject();
    const auto list = tuning.value("recommendations").toArray();
    if (tuning.value("schema_version").toInt() != 1 || list.isEmpty() || list.size() > 3)
        return QStringLiteral("The report does not contain a supported tuning plan.");
    const auto config = content::readConfig(server.directory, "server.properties");
    if (!config.error.isEmpty()) return config.error;
    const auto existing = content::properties(config.original);
    auto text = QString::fromUtf8(config.original);
    if (text.startsWith(QChar::ByteOrderMark)) text.remove(0, 1);
    const QMap<QString, QPair<int, int>> ranges{{"max-threads", {0, 1024}}, {"tick-distance", {4, 12}},
                                               {"view-distance", {5, 65535}}};
    ServerProperties changes;
    for (const auto &entry : list) {
        const auto item = entry.toObject();
        const auto property = item.value("property").toString();
        if (!ranges.contains(property) || changes.contains(property))
            return QStringLiteral("The tuning plan contains an unsupported or duplicate setting.");
        const auto [minimum, maximum] = ranges.value(property);
        const int from = item.value("original").toInt(-1);
        const int to = item.value("proposed").toInt(-1);
        const QRegularExpression line(QStringLiteral("(?m)^[ \\t]*%1[ \\t]*=").arg(QRegularExpression::escape(property)));
        auto matches = line.globalMatch(text);
        if (!matches.hasNext()) return QStringLiteral("A reviewed setting is missing from server.properties.");
        matches.next();
        if (matches.hasNext() || from < minimum || from > maximum || to < minimum || to > maximum
            || existing.value(property) != QString::number(from))
            return QStringLiteral("A reviewed setting changed or has an invalid value. Export a new advisor report.");
        changes.insert(property, QString::number(to));
    }
    return content::commitConfig(server, "server.properties", config, content::patchProperties(config.original, changes));
}

QString setOptimizerProfile(const ServerDefinition &server, const QString &profile)
{
    if (!compatible(server) || (profile != "safe" && profile != "balanced" && profile != "extreme"))
        return QStringLiteral("Choose a supported profile on a compatible Endstone server.");
    const auto relative = QStringLiteral("plugins/optimizer/config.json");
    const auto config = content::readConfig(server.directory, relative);
    if (!config.error.isEmpty()) return config.error;
    auto root = QJsonDocument::fromJson(config.original).object();
    const auto schema = root.value("schema_version").toInt();
    if (schema < 1 || schema > 3 || !root.value("general").isObject())
        return QStringLiteral("The installed Optimizer configuration has an unsupported format.");
    auto general = root.value("general").toObject();
    if (general.value("profile").toString() == profile) return {};
    general.insert("profile", profile);
    root.insert("general", general);
    return content::commitConfig(server, relative, config, QJsonDocument(root).toJson());
}

QStringList leviOptimizerInventory(const ServerDefinition &server)
{
    if (server.leviLamina.isEmpty()) return {};
    QStringList lines{QObject::tr("LeviLamina %1 · Bedrock %2").arg(server.leviLamina, server.minecraft)};
    bool detected = false;
    for (const auto &mod : content::installedPlugins(server, {})) {
        if (mod.name != "LeviOptimize" && mod.name != "LeviAntiCheat") continue;
        detected = true;
        lines << QObject::tr("%1 %2 · %3").arg(mod.name, mod.version,
            mod.error.isEmpty() ? QObject::tr("Installed files found") : mod.error);
        if (!mod.requiresPlugins.isEmpty())
            lines << QObject::tr("Declared requirements: %1").arg(mod.requiresPlugins.join(", "));
        lines.append(mod.warnings);
    }
    if (!detected) lines << QObject::tr("No LeviOptimize or LeviAntiCheat manifest was found.");
    if (optimizerBinaryPresent(server))
        lines << QObject::tr("The Endstone Optimizer binary belongs to the Endstone loader.");
    lines << QObject::tr("Active native mod modules and hook overlap are unverified.");
    return lines;
}

QString optimizerSummary(ServerProcess &server)
{
    const auto &definition = server.definition();
    const bool installed = optimizerBinaryPresent(definition);
    QStringList lines{installed ? QStringLiteral("Native Optimizer file present") : QStringLiteral("Optimizer file absent"),
                      compatible(definition) ? QStringLiteral("Configured runtime matches Optimizer v1.2.0 / v%1").arg(version)
                                             : QStringLiteral("Configured runtime differs from Optimizer v1.2.0 / v%1 requirements").arg(version)};
    if (server.optimizer().isConnected()) {
        lines << QStringLiteral("IPC connected · Optimizer v%1 (protocol v%2)")
                     .arg(server.optimizer().optimizerVersion())
                     .arg(server.optimizer().protocolVersion());
        const auto snap = server.optimizer().snapshot();
        if (!snap.isEmpty()) {
            const auto wp = snap.value("world_preparation").toObject();
            lines << QStringLiteral("Gate A: %1 · Gate B: %2 · World Prep: %3")
                         .arg(snap.value("gate_a_status").toString("unsupported"),
                              snap.value("gate_b_status").toString("open"),
                              wp.value("state").toString("idle"));
        }
    }
    for (const auto &value : server.companion().plugins()) {
        const auto plugin = value.toObject();
        if (plugin.value("name").toString().compare("Optimizer", Qt::CaseInsensitive) == 0) {
            lines << QStringLiteral("Companion detected Optimizer %1").arg(plugin.value("version").toString().left(32));
            break;
        }
    }
    const auto report = latestOptimizerAdvisor(definition).data;
    if (report.isEmpty()) {
        lines << QStringLiteral("No compatible advisor export. Use /eo advisor export to create one.");
        return lines.join('\n');
    }
    const auto advisor = report.value("advisor").toObject();
    const auto optimization = report.value("optimization").toObject();
    const auto parallel = optimization.value("parallel").toObject();
    const auto evidence = advisor.value("evidence").toObject();
    const auto topology = evidence.value("topology").toObject();
    const auto metric = [](const QJsonValue &value) {
        return value.isDouble() ? value.toVariant().toString() : QStringLiteral("unavailable");
    };
    lines << QStringLiteral("Saved advisor export · %1 profile · %2")
                 .arg(report.value("profile").toString().left(32), advisor.value("state").toString().left(32))
          << QStringLiteral("Active engine modules %1 · Optimizer engine workers %2")
                 .arg(metric(optimization.value("active_engine_modules")), metric(parallel.value("optimizer_workers")))
          << QStringLiteral("Sampled TPS %1 · MSPT %2 · OS logical CPUs %3")
                 .arg(metric(evidence.value("sampled_tps_mean")), metric(evidence.value("sampled_mspt_mean")),
                      metric(topology.value("os_online_logical")))
          << QStringLiteral("Working set bytes %1 · Private commit bytes %2 · Bottleneck %3")
                 .arg(metric(evidence.value("working_set_bytes")), metric(evidence.value("private_commit_bytes")),
                      advisor.value("bottleneck").toString().left(40));
    const auto findings = advisor.value("findings").toArray();
    for (qsizetype index = 0; index < qMin<qsizetype>(8, findings.size()); ++index)
        lines << findings.at(index).toObject().value("recommendation").toString().left(240);
    const auto tuning = report.value("tuning").toObject().value("recommendations").toArray();
    for (qsizetype index = 0; index < qMin<qsizetype>(8, tuning.size()); ++index) {
        const auto proposal = tuning.at(index).toObject();
        lines << QStringLiteral("Review %1").arg(proposal.value("property").toString().left(60));
    }
    return lines.join('\n');
}
