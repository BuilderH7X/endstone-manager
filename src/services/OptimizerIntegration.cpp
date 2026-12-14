#include "services/OptimizerIntegration.hpp"
#include "services/Downloads.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"
#include "server/ServerProcess.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace {
const auto version = QStringLiteral("1.0.0");
const auto releaseBase = QStringLiteral("https://github.com/BuilderH7X/endstone-optimizer/releases/download/v%1/").arg(version);
#ifdef Q_OS_WIN
const auto packageName = QStringLiteral("endstone-optimizer-v%1-windows-x64.zip").arg(version);
const auto pluginName = QStringLiteral("endstone_optimizer.dll");
constexpr auto archiveDigest = "c8032ea0929241ce39c71424131c1998c17c99c47aac2ce728fc2349f5607571";
#else
const auto packageName = QStringLiteral("endstone-optimizer-v%1-linux-x86-64.zip").arg(version);
const auto pluginName = QStringLiteral("endstone_optimizer.so");
constexpr auto archiveDigest = "956186aae8f10e84893715bd85334be06746fc644b86a26f8c0652aaf4ecbc53";
#endif
constexpr qint64 archiveLimit = 16 * 1024 * 1024;

bool compatible(const ServerDefinition &server)
{
    return server.leviLamina.isEmpty() && server.endstone == "0.11.17" && (server.minecraft == "26.70" || server.minecraft == "1.26.70"
                                          || server.minecraft == "1.26.70.3");
}

QJsonObject lastAdvisor(const QString &root)
{
    const QString relative = QStringLiteral("plugins/optimizer/reports");
    if (!content::pathWithoutLinks(root, relative)) return {};
    const auto directory = QDir(root).filePath(relative);
    QDirIterator reports(directory, {"advisor-*"}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    QDateTime newest;
    QJsonObject report;
    static const QRegularExpression id(QStringLiteral(R"(^advisor-[0-9-]{3,64}$)"));
    for (int scanned = 0; scanned < 256 && reports.hasNext(); ++scanned) {
        reports.next();
        if (!id.match(reports.fileName()).hasMatch()) continue;
        const auto path = relative + '/' + reports.fileName() + "/report.json";
        if (!content::pathWithoutLinks(root, path)) continue;
        const QFileInfo file(QDir(root).filePath(path));
        if (!file.isFile() || file.lastModified() <= newest) continue;
        const auto data = QJsonDocument::fromJson(content::boundedRead(file.absoluteFilePath(), 1024 * 1024)).object();
        const auto reportVersion = data.value("plugin").toString();
        if (data.value("schema_version").toInt() != 1 || data.value("kind").toString() != "advisor"
            || (reportVersion != version && reportVersion != "0.9.0") || data.value("endstone").toString() != "0.11.17"
            || !data.value("advisor").isObject()) continue;
        newest = file.lastModified();
        report = data;
    }
    return report;
}
}

QString installOptimizerArchive(const ServerDefinition &server, const QByteArray &archive,
                                const QByteArray &checksums, const QString &source, bool updateExisting)
{
    if (!compatible(server)) return QStringLiteral("Optimizer %1 requires Endstone 0.11.17 and Bedrock 26.70.").arg(version);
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
    if (!compatible(server)) return QStringLiteral("Optimizer %1 requires Endstone 0.11.17 and Bedrock 26.70.").arg(version);
    const auto checksums = downloadHttps(QUrl(releaseBase + "SHA256SUMS"), 4096);
    if (!checksums.error.isEmpty()) return checksums.error;
    const auto source = releaseBase + packageName;
    const auto archive = downloadHttps(QUrl(source), archiveLimit);
    if (!archive.error.isEmpty()) return archive.error;
    return installOptimizerArchive(server, archive.bytes, checksums.bytes, source, updateExisting);
}

QString optimizerSummary(ServerProcess &server)
{
    const auto &definition = server.definition();
    const auto relative = QStringLiteral("plugins/") + pluginName;
    const QFileInfo file(QDir(definition.directory).filePath(relative));
    const bool installed = content::pathWithoutLinks(definition.directory, relative) && file.isFile();
    QStringList lines{installed ? QStringLiteral("Native Optimizer file present") : QStringLiteral("Optimizer file absent"),
                      compatible(definition) ? QStringLiteral("Configured runtime matches Optimizer %1").arg(version)
                                             : QStringLiteral("Configured runtime differs from Optimizer %1 requirements").arg(version)};
    for (const auto &value : server.companion().plugins()) {
        const auto plugin = value.toObject();
        if (plugin.value("name").toString().compare("Optimizer", Qt::CaseInsensitive) == 0) {
            lines << QStringLiteral("Companion detected Optimizer %1").arg(plugin.value("version").toString().left(32));
            break;
        }
    }
    const auto report = lastAdvisor(definition.directory);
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
                 .arg(optimization.value("active_engine_modules").toInt()).arg(parallel.value("optimizer_workers").toInt())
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
