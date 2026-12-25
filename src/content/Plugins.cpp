#include "content/Plugins.hpp"
#include "content/ContentTransaction.hpp"
#include "content/ContentProvenance.hpp"
#include "content/PackageArchive.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/CompatibilityBridge.hpp"
#include "services/OptimizerIntegration.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>
#include <functional>
#include <limits>
#include <optional>

namespace content {
namespace {
constexpr char disabledPath[] = ".endstone-manager-content/disabled-plugins";
constexpr char pluginRecords[] = ".endstone-manager-content/plugins.json";
constexpr qint64 fileLimit = 256LL * 1024 * 1024;

QString normalized(QString name)
{
    name = name.trimmed().toLower();
    name.replace(QRegularExpression("[-_.]+"), "_");
    if (name.startsWith("endstone_")) name.remove(0, 9);
    return name;
}

QJsonObject records(const QString &root)
{
    if (!pathWithoutLinks(root, pluginRecords)) return {};
    return QJsonDocument::fromJson(boundedRead(QDir(root).filePath(pluginRecords), 2 * 1024 * 1024)).object();
}

QVersionNumber pythonVersion(const ServerDefinition &server)
{
    for (const auto &exe : {server.executable, server.runtime}) {
        auto parent = QFileInfo(exe).absoluteDir();
        for (int up = 0; up < 2; ++up, parent.cdUp()) {
            const auto cfg = boundedRead(parent.filePath("pyvenv.cfg"), 65536);
            const auto match = QRegularExpression("(?m)^version\\s*=\\s*(\\d+\\.\\d+\\.\\d+)\\s*$").match(QString::fromUtf8(cfg));
            if (match.hasMatch()) return QVersionNumber::fromString(match.captured(1));
        }
    }
    return {};
}

std::optional<bool> supportsPython(QString clause, const QVersionNumber &python)
{
    if (clause.isEmpty()) return true;
    if (python.isNull()) return {};
    static const QRegularExpression spec("^(>=|<=|==|!=|~=|>|<)\\s*(\\d+(?:\\.\\d+){0,2})(\\.\\*)?$");
    for (auto part : clause.split(',')) {
        const auto match = spec.match(part.trimmed());
        if (!match.hasMatch()) return {};
        const auto op = match.captured(1);
        const auto need = QVersionNumber::fromString(match.captured(2));
        if (!match.captured(3).isEmpty()) {
            if (op != "==" && op != "!=") return {};
            if (need.isPrefixOf(python) != (op == "==")) return false;
            continue;
        }
        const auto a = python.normalized(), b = need.normalized();
        if ((op == ">=" && a < b) || (op == "<=" && a > b) || (op == ">" && a <= b) || (op == "<" && a >= b)
            || (op == "==" && a != b) || (op == "!=" && a == b)
            || (op == "~=" && (a < b || a.majorVersion() != b.majorVersion()
                               || (need.segmentCount() == 3 && a.minorVersion() != b.minorVersion()))))
            return false;
    }
    return true;
}

void inspectWheel(PluginInfo &info, const ServerDefinition &server)
{
    auto metadata = wheelMetadata(info.path, info.error).replace("\r\n", "\n");
    if (!info.error.isEmpty()) return;
    QMultiHash<QByteArray, QString> tags;
    QByteArray key;
    for (const auto &line : metadata.split('\n')) {
        if (line.isEmpty()) break;
        const auto colon = line.indexOf(':');
        if (colon <= 0 || line.startsWith(' ') || line.startsWith('\t')) continue;
        key = line.left(colon).toLower();
        tags.insert(key, QString::fromUtf8(line.sliced(colon + 1).trimmed()).left(1000));
    }
    info.name = tags.value("name");
    info.version = tags.value("version");
    info.author = tags.value("author");
    info.description = tags.value("summary");
    info.packages = tags.values("requires-dist");
    const auto pieces = QFileInfo(info.path).completeBaseName().split('-');
    if (pieces.size() < 5 || !info.name.toLower().startsWith("endstone")
        || normalized(pieces.front()) != normalized(info.name) || info.version.isEmpty()) {
        info.error = QStringLiteral("The wheel filename and Endstone distribution metadata do not match.");
        return;
    }
    const auto python = pythonVersion(server);
    const auto supported = supportsPython(tags.value("requires-python"), python);
    const auto platform = pieces.back().split('.');
    const auto abi = pieces[pieces.size() - 2].split('.');
    const auto interpreter = pieces[pieces.size() - 3].split('.');
    const bool supportedPlatform = std::ranges::any_of(platform, [](const QString &tag) {
#ifdef Q_OS_LINUX
        return tag == "any" || tag == "linux_x86_64" || (tag.startsWith("manylinux") && tag.endsWith("_x86_64"));
#else
        return tag == "any" || tag == "win_amd64";
#endif
    });
    if (!supportedPlatform) {
        info.error = QStringLiteral("This Python wheel does not match the desktop platform.");
        return;
    }
    const auto cp = QStringLiteral("cp%1%2").arg(python.majorVersion()).arg(python.minorVersion());
    const auto py = QStringLiteral("py%1%2").arg(python.majorVersion()).arg(python.minorVersion());
    const bool generic = interpreter.contains("py3") && abi.contains("none");
    bool compatibleTag = generic || (!python.isNull() && ((interpreter.contains(cp) && (abi.contains(cp) || abi.contains("none"))) ||
                                                         (interpreter.contains(py) && abi.contains("none"))));
    if (!python.isNull() && abi.contains("abi3")) {
        for (const auto &tag : interpreter)
            if (tag.startsWith("cp3") && tag.sliced(3).toInt() <= python.minorVersion()) compatibleTag = true;
    }
    if (supported == false || (!python.isNull() && !compatibleTag)) {
        info.error = QStringLiteral("Wheel Python/ABI tags or Requires-Python conflict with the selected server runtime.");
        return;
    }
    info.compatibility = supported && compatibleTag ? QStringLiteral("Checks Passed") : QStringLiteral("Unknown Python compatibility");
    const auto family = QVersionNumber::fromString(server.endstone);
    for (auto package : info.packages) {
        package = package.section(';', 0, 0).trimmed();
        const auto match = QRegularExpression("^endstone\\s*\\(?\\s*([<>=~!].*?)\\)?$", QRegularExpression::CaseInsensitiveOption).match(package);
        if (match.hasMatch() && supportsPython(match.captured(1), family) == false)
            info.error = QStringLiteral("The wheel requires a different Endstone version.");
    }
}

QList<PluginInfo> installedLeviLaminaMods(const ServerDefinition &server)
{
    if (!pathWithoutLinks(server.directory, "mods")) return {};
    const QDir root(server.directory);
    const QDir mods(root.filePath("mods"));
    QHash<QString, QString> ownership;
    if (pathWithoutLinks(server.directory, ".lip/state.json")) {
        const auto state = QJsonDocument::fromJson(boundedRead(root.filePath(".lip/state.json"), 4 * 1024 * 1024)).object();
        if (state.value("format").toInt() == 4 && state.value("side").toString() == "server"
            && state.value("platform").toString() == "win-x64") {
            const auto packages = state.value("packages").toArray();
            for (const auto &raw : packages) {
                const auto package = raw.toObject();
                auto id = package.value("manifest").toObject().value("id").toString().left(256);
                if (id.isEmpty()) continue;
                const auto variant = package.value("variant").toString().left(64);
                if (!variant.isEmpty()) id += '#' + variant;
                const auto files = package.value("files").toArray();
                for (const auto &value : files) {
                    const auto path = value.toString();
                    if (path.startsWith("mods/", Qt::CaseInsensitive) && safeRelativePath(path))
                        ownership.insert(path.toCaseFolded(), id);
                }
            }
        }
    }
    QList<PluginInfo> result;
    QSet<QString> present;
    QHash<QString, QStringList> required;
    for (const auto &directory : mods.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
        if (result.size() >= 500) break;
        const auto relative = "mods/" + directory;
        const auto manifestPath = relative + "/manifest.json";
        if (!pathWithoutLinks(server.directory, manifestPath)) continue;
        const auto manifest = QJsonDocument::fromJson(boundedRead(root.filePath(manifestPath), 16 * 1024)).object();
        if (manifest.isEmpty()) continue;
        PluginInfo mod;
        mod.name = manifest.value("name").toString(directory).left(120);
        mod.version = manifest.value("version").toString().left(64);
        mod.description = manifest.value("description").toString().left(512);
        mod.author = manifest.value("author").toString().left(120);
        mod.packageId = ownership.value(manifestPath.toCaseFolded());
        mod.source = mod.packageId.isEmpty() ? QStringLiteral("Local mod directory") : mod.packageId;
        mod.type = QStringLiteral("LeviLamina mod");
        mod.path = root.filePath(relative);
        mod.status = QStringLiteral("Manifest present");
        mod.compatibility = QStringLiteral("Requires Runtime Verification");
        const auto type = manifest.value("type").toString();
        const auto dependencies = [&](const char *key, QStringList &list, bool checkPresence) {
            for (const auto &value : manifest.value(QString::fromLatin1(key)).toArray()) {
                if (list.size() >= 64) break;
                const auto dep = value.toObject();
                const auto name = dep.value("name").toString().left(120);
                const auto version = dep.value("version").toString().left(120);
                if (name.isEmpty()) continue;
                list.append(version.isEmpty() ? name : name + " " + version);
                mod.declaredDependencies.append(PluginDependency{name, version, !checkPresence});
                if (checkPresence) required[mod.path].append(name);
            }
        };
        dependencies("dependencies", mod.requiresPlugins, true);
        dependencies("optionalDependencies", mod.optionalPlugins, false);
        if (type == "preload-native") mod.type = QStringLiteral("LeviLamina preload component");
        if (mod.name != directory) {
            mod.error = QStringLiteral("The declared mod name does not match the directory.");
        } else if (type == "native" || type == "preload-native") {
            const auto entry = manifest.value("entry").toString();
            const auto binary = relative + '/' + entry;
            if (entry.isEmpty() || !entry.endsWith(".dll", Qt::CaseInsensitive)
                || !pathWithoutLinks(server.directory, binary) || !windowsX64Image(root.filePath(binary), true)) {
                mod.error = QStringLiteral("The declared entry is missing or is not a Windows x64 DLL.");
            } else {
                mod.status = QStringLiteral("Files present");
                mod.size = QFileInfo(root.filePath(binary)).size();
            }
        } else {
            mod.warnings.append(QStringLiteral("Native inventory could not verify this mod type."));
        }
        if (mod.error.isEmpty()) present.insert(mod.name);
        result.append(std::move(mod));
    }
    for (auto &mod : result) {
        for (const auto &name : required.value(mod.path)) {
            if (!present.contains(name))
                mod.warnings.append(QStringLiteral("Required mod not found on disk: %1").arg(name));
        }
    }
    return result;
}

void inspectDll(PluginInfo &info)
{
    const auto bytes = boundedRead(info.path, fileLimit);
    const auto valid = [&](quint64 at, quint64 count) {
        return at <= quint64(bytes.size()) && count <= quint64(bytes.size()) - at;
    };
    const auto u16 = [&](quint64 at) { return valid(at, 2) ? qFromLittleEndian<quint16>(bytes.constData() + at) : quint16(0); };
    const auto u32 = [&](quint64 at) { return valid(at, 4) ? qFromLittleEndian<quint32>(bytes.constData() + at) : quint32(0); };
    const auto pe = quint64(u32(0x3c));
    if (!bytes.startsWith("MZ") || !valid(pe, 24) || bytes.mid(pe, 4) != QByteArray("PE\0\0", 4)
        || u16(pe + 4) != 0x8664 || !(u16(pe + 22) & 0x2000) || u16(pe + 24) != 0x20b) {
        info.error = QStringLiteral("This is not a valid Windows x64 PE DLL.");
        return;
    }
    const auto opt = pe + 24;
    const auto optSize = u16(pe + 20);
    const auto section = opt + optSize;
    const auto sections = u16(pe + 6);
    if (optSize < 128 || sections > 96 || !valid(section, quint64(sections) * 40)) {
        info.error = QStringLiteral("The DLL PE sections or data directories are incomplete.");
        return;
    }
    const auto map = [&](quint32 address, quint64 count) -> std::optional<quint64> {
        if (!address) return {};
        for (quint64 i = 0; i < sections; ++i) {
            const auto at = section + i * 40;
            const auto base = u32(at + 12), rawSize = u32(at + 16);
            if (address < base || address - base >= rawSize || count > rawSize - (address - base)) continue;
            const auto file = quint64(u32(at + 20)) + address - base;
            if (valid(file, count)) return file;
        }
        return {};
    };
    const auto name = [&](quint32 address) {
        QByteArray result;
        for (quint32 i = 0; i < 256 && address <= (std::numeric_limits<quint32>::max)() - i; ++i) {
            const auto at = map(address + i, 1);
            if (!at) return QByteArray{};
            const auto ch = bytes.at(qsizetype(*at));
            if (!ch) return result;
            if (static_cast<unsigned char>(ch) < 32 || static_cast<unsigned char>(ch) > 126) return QByteArray{};
            result += ch;
        }
        return QByteArray{};
    };
    bool found = false;
    if (const auto table = map(u32(opt + 112), 40)) {
        const auto names = u32(*table + 24);
        const auto addresses = u32(*table + 32);
        if (names <= 65536)
            if (const auto list = map(addresses, quint64(names) * 4)) {
                for (quint64 i = 0; i < names; ++i) {
                    const auto symbol = name(u32(*list + i * 4));
                    if (symbol == "init_endstone_plugin") found = true;
                    if (symbol.startsWith("endstone_manager_sdk_")) info.protectedPlugin = true;
                }
            }
    }
    if (!found) {
        const auto pe = bridge_research::inspectPe64Bytes(bytes);
        if (pe.looksLikeLeviLaminaMod()) {
            info.compatibility = QStringLiteral("Blocked (LeviLamina Native Binary)");
            info.warnings.append(QStringLiteral("Unmodified LeviLamina native DLLs remain disabled on Endstone until runtime, allocator, and hook ABI gates pass."));
        }
        info.error = QStringLiteral("The DLL has no exported Endstone plugin entry point.");
        return;
    }
    if (const auto table = map(u32(opt + 120), 20)) {
        for (quint64 i = 0; i < 128 && valid(*table + 20 * i, 20); ++i) {
            const auto library = name(u32(*table + 20 * i + 12));
            if (library.isEmpty()) break;
            info.imports.append(QString::fromLatin1(library));
            const auto lower = library.toLower();
            if (lower.startsWith("api-ms-") || lower.startsWith("ext-ms-")) continue;
            const QString path = QString::fromLatin1(library);
            if (safeRelativePath(path) && !path.contains('/') &&
                !QFileInfo::exists(QFileInfo(info.path).absoluteDir().filePath(path)) &&
                !QFileInfo::exists(QDir(qEnvironmentVariable("WINDIR")).filePath("System32/" + path)))
                info.warnings.append(QStringLiteral("Import not found beside the DLL or in System32: %1. Check the server's loader search paths.").arg(path));
        }
    }
    info.compatibility = QStringLiteral("Requires Runtime Verification");
}

QString keyFor(const QString &root, const QString &path)
{
    if (root.isEmpty() || path.isEmpty()) return {};
    const auto relative = QDir::fromNativeSeparators(QDir(root).relativeFilePath(path));
    if (relative.isEmpty() || relative.startsWith(QLatin1String("../")) || relative.contains(QLatin1String("/../"))
        || QDir::isAbsolutePath(relative))
        return {};
    const QString disabledPrefix = QString::fromLatin1(disabledPath) + QLatin1Char('/');
    const bool inPlugins = relative.startsWith(QStringLiteral("plugins/"), Qt::CaseInsensitive);
    const bool inDisabled = relative.startsWith(disabledPrefix, Qt::CaseInsensitive);
    if (!inPlugins && !inDisabled) return {};
    const QString normalizedRel = inPlugins
        ? (QStringLiteral("plugins/") + relative.mid(8))
        : (disabledPrefix + relative.mid(disabledPrefix.size()));
    return safeRelativePath(normalizedRel) ? normalizedRel : QString{};
}
}

PluginInfo inspectPlugin(const QString &path, const ServerDefinition &server, bool hash)
{
    const QFileInfo file(path);
    PluginInfo result;
    result.path = file.absoluteFilePath();
    result.name = file.completeBaseName();
    result.size = file.size();
    result.protectedPlugin = file.fileName().compare(companionFileName, Qt::CaseInsensitive) == 0;
    if (!server.leviLamina.isEmpty()) {
        result.error = QStringLiteral("This package tool manages Endstone plugins. Use Lip for LeviLamina mods.");
        return result;
    }
    if (!file.isFile() || file.isSymLink() || result.size <= 0 || result.size > fileLimit || !safeRelativePath(file.fileName())) {
        result.error = QStringLiteral("Plugin package is unavailable or exceeds its size limit.");
        return result;
    }
    if (file.suffix().compare("dll", Qt::CaseInsensitive) == 0) {
        result.type = QStringLiteral("Native DLL");
        inspectDll(result);
#ifdef Q_OS_LINUX
        if (result.error.isEmpty()) result.error = QStringLiteral("Windows DLLs require Windows.");
#endif
    } else if (file.suffix().compare("so", Qt::CaseInsensitive) == 0) {
        result.type = QStringLiteral("Native ELF");
#ifdef Q_OS_LINUX
        const auto elf = boundedRead(result.path, fileLimit);
        if (elf.size() < 64 || !elf.startsWith(QByteArray("\x7f" "ELF", 4)) || elf[4] != 2 || elf[5] != 1
            || qFromLittleEndian<quint16>(elf.constData() + 16) != 3
            || qFromLittleEndian<quint16>(elf.constData() + 18) != 62 || !elf.contains("init_endstone_plugin"))
            result.error = QStringLiteral("Expected a Linux x86-64 ELF shared object with an Endstone entry point.");
        else result.compatibility = QStringLiteral("Requires Runtime Verification");
#else
        result.error = QStringLiteral("ELF shared libraries require Linux.");
#endif
    } else if (file.suffix().compare("whl", Qt::CaseInsensitive) == 0) {
        result.type = QStringLiteral("Python wheel");
        inspectWheel(result, server);
    } else {
        result.error = QStringLiteral("Select a native Endstone DLL or an Endstone Python wheel.");
    }
    if (hash && result.error.isEmpty()) {
        result.hash = sha256File(result.path, fileLimit);
        if (result.hash.isEmpty()) result.error = QStringLiteral("Could not hash the plugin package.");
    }
    return result;
}

QList<PluginInfo> installedPlugins(const ServerDefinition &server, const QJsonArray &loaded)
{
    if (!server.leviLamina.isEmpty()) return installedLeviLaminaMods(server);
    const auto saved = records(server.directory);
    QList<PluginInfo> result;
    QHash<QString, int> enabled;
    QSet<QString> matched;
    for (const auto &folder : {QStringLiteral("plugins"), QString::fromLatin1(disabledPath)}) {
        if (!pathWithoutLinks(server.directory, folder)) continue;
        const QDir dir(QDir(server.directory).filePath(folder));
        for (const auto &file : dir.entryInfoList({"*.dll", "*.whl", "*.so"}, QDir::Files | QDir::NoSymLinks)) {
            if (result.size() >= 500) break;
            auto item = inspectPlugin(file.absoluteFilePath(), server, false);
            const auto relative = folder + '/' + file.fileName();
            const auto record = saved.value(relative).toObject();
            item.source = record.value("source").toString();
            item.disabled = folder != "plugins";
            item.status = item.disabled ? "Disabled on disk" : "Installed";
            if (!item.disabled && item.error.isEmpty()) {
                const QString fname = file.fileName().toLower();
                if (fname == QString::fromLatin1(companionFileName).toLower()) {
                    const auto compState = inspectCompanion(server);
                    if (compState == CompanionInstallation::Verified) {
                        item.status = QStringLiteral("Installed & verified");
                        item.compatibility = QStringLiteral("Verified · %1").arg(server.endstone);
                        if (item.description.isEmpty())
                            item.description = QStringLiteral("Official SHA-256 verified companion bridge for Endstone %1.").arg(server.endstone);
                    } else if (compState == CompanionInstallation::Untrusted && companionSdkSupported(server.endstone)) {
                        item.compatibility = QStringLiteral("ABI OK · %1").arg(server.endstone);
                    }
                } else if (fname.startsWith(QLatin1String("endstone_optimizer.")) && optimizerRuntimeSupported(server)) {
                    item.status = QStringLiteral("Installed & compatible");
                    item.compatibility = QStringLiteral("Compatible · %1").arg(server.endstone);
                    if (item.description.isEmpty())
                        item.description = QStringLiteral("Official Endstone Optimizer for Endstone %1 / BDS %2.").arg(server.endstone, server.minecraft);
                }
            }
            const auto identity = normalized(item.name);
            if (!item.disabled) {
                ++enabled[identity];
                for (const auto &entry : loaded) {
                    const auto runtime = entry.toObject();
                    if (normalized(runtime.value("name").toString()) != identity) continue;
                    matched.insert(identity);
                    item.status = runtime.value("enabled").toBool() ? "Loaded and enabled" : "Loaded and disabled";
                    item.name = runtime.value("name").toString(item.name);
                    item.version = runtime.value("version").toString(item.version);
                    item.api = runtime.value("api").toString();
                    item.description = runtime.value("description").toString(item.description);
                    item.author = runtime.value("authors").toArray().at(0).toString(item.author);
                    for (const auto &dep : runtime.value("dependencies").toArray()) item.requiresPlugins.append(dep.toString());
                    item.compatibility = QStringLiteral("Runtime Verified for this session");
                    break;
                }
            }
            result.append(std::move(item));
        }
    }
    for (const auto &value : loaded) {
        const auto runtime = value.toObject();
        const auto name = runtime.value("name").toString();
        if (matched.contains(normalized(name))) continue;
        PluginInfo item;
        item.name = name;
        item.version = runtime.value("version").toString();
        item.description = runtime.value("description").toString();
        item.api = runtime.value("api").toString();
        item.status = runtime.value("enabled").toBool() ? "Loaded and enabled" : "Loaded and disabled";
        item.compatibility = QStringLiteral("Runtime Verified for this session");
        item.protectedPlugin = normalized(name) == "manager_bridge";
        ++enabled[normalized(name)];
        for (const auto &dep : runtime.value("dependencies").toArray()) item.requiresPlugins.append(dep.toString());
        result.append(std::move(item));
    }
    QHash<QString, QStringList> graph;
    for (const auto &item : result)
        if (!item.disabled) graph.insert(normalized(item.name), item.requiresPlugins);
    for (auto &item : result) {
        const auto identity = normalized(item.name);
        if (enabled.value(identity) > 1) item.warnings.append("Multiple enabled packages share this plugin identity.");
        for (const auto &dependency : item.requiresPlugins)
            if (!enabled.contains(normalized(dependency))) item.warnings.append("Missing required plugin: " + dependency);
        QSet<QString> visited;
        const std::function<bool(const QString &)> cycle = [&](const QString &key) {
            if (key == identity) return true;
            if (visited.contains(key)) return false;
            visited.insert(key);
            for (const auto &dep : graph.value(key)) if (cycle(normalized(dep))) return true;
            return false;
        };
        if (std::ranges::any_of(item.requiresPlugins, [&](const QString &dependency) { return cycle(normalized(dependency)); }))
            item.warnings.append("A required plugin dependency chain loops back to this plugin.");
    }
    return result;
}

QString installPlugin(const ServerDefinition &server, const PluginInfo &preview, const QString &replace, const QString &source)
{
    if (!server.leviLamina.isEmpty()) return QStringLiteral("Use Lip for LeviLamina mods.");
    if (!preview.error.isEmpty() || preview.protectedPlugin || preview.hash.isEmpty())
        return QStringLiteral("Use a validated package and the separate companion workflow for bridge updates.");
    Transaction transaction(server.directory, QStringLiteral("Installed Endstone plugin %1").arg(preview.name));
    if (!transaction.error().isEmpty()) return transaction.error();
    const auto name = QFileInfo(preview.path).fileName();
    const auto previous = replace.isEmpty() ? QString{} : keyFor(server.directory, replace);
    if (!replace.isEmpty() && previous.isEmpty()) return QStringLiteral("Invalid existing plugin path.");
    const auto target = (previous.startsWith(QString::fromLatin1(disabledPath) + '/')
        ? QString::fromLatin1(disabledPath) + '/' : QStringLiteral("plugins/")) + name;
    if (QFileInfo::exists(QDir(server.directory).filePath(target)) && previous.compare(target, Qt::CaseInsensitive) != 0)
        return QStringLiteral("The target filename already exists. Select the installed plugin and use Update.");
    if (!previous.isEmpty()) {
        const auto old = inspectPlugin(replace, server, false);
        if (old.protectedPlugin || normalized(old.name) != normalized(preview.name))
            return QStringLiteral("The update package identity differs from the selected plugin.");
        if (previous != target && !transaction.remove(previous)) return transaction.error();
    }
    const auto staged = QDir(transaction.directory()).filePath(name);
    if (!QFile::copy(preview.path, staged) || sha256File(staged, fileLimit) != preview.hash)
        return QStringLiteral("The package changed after the installation preview.");
    auto saved = records(server.directory);
    if (!previous.isEmpty()) saved.remove(previous);
    saved.insert(target, QJsonObject{{"sha256", QString::fromLatin1(preview.hash)}, {"source", source}, {"version", preview.version}});
    if (!transaction.replaceFromStage(staged, target) || !transaction.replaceFile(pluginRecords, QJsonDocument(saved).toJson()))
        return QStringLiteral("Could not stage plugin and installation metadata.");
    const auto commitErr = transaction.commit();
    if (commitErr.isEmpty()) {
        ProvenanceReceipt r;
        r.providerKey = source.startsWith("https://", Qt::CaseInsensitive) ? QStringLiteral("marketplace") : QStringLiteral("import");
        r.installMethod = r.providerKey;
        r.listingId = pluginIdentity(preview.name);
        r.title = preview.name;
        r.version = preview.version;
        r.packageId = pluginIdentity(preview.name);
        r.installedPath = QDir(server.directory).filePath(target);
        r.downloadUrl = source;
        r.installedSha256 = preview.hash;
        r.targetServerId = server.id;
        r.installedAt = QDateTime::currentDateTimeUtc();
        recordProvenanceReceipt(server.directory, r);
    }
    return commitErr;
}

QString pluginIdentity(const QString &name)
{
    return normalized(name);
}

QList<PluginDependency> pluginDependencies(const PluginInfo &plugin)
{
    if (!plugin.declaredDependencies.isEmpty()) return plugin.declaredDependencies;
    QList<PluginDependency> result;
    for (const auto &name : plugin.requiresPlugins)
        if (!name.isEmpty()) result.append(PluginDependency{name, {}, false});
    for (const auto &name : plugin.optionalPlugins)
        if (!name.isEmpty()) result.append(PluginDependency{name, {}, true});
    return result;
}

QString changePlugin(const ServerDefinition &server, const PluginInfo &plugin, bool remove)
{
    if (!server.leviLamina.isEmpty()) return QStringLiteral("Use Lip for LeviLamina mods.");
    if (plugin.protectedPlugin || (!plugin.path.isEmpty() && inspectPlugin(plugin.path, server, false).protectedPlugin))
        return QStringLiteral("Use the companion workflow for bridge changes.");
    const auto relative = keyFor(server.directory, plugin.path);
    if (relative.isEmpty()) {
        // Fallback for plugins reported from the companion runtime without a local plugins/ file (e.g. pip packages).
        if (remove && !plugin.name.trimmed().isEmpty()) {
            QString pyExe;
            for (const QString &cand : {server.runtime, server.executable}) {
                const QFileInfo fi(cand);
                if (!cand.isEmpty() && fi.isFile()) {
                    const QString base = fi.baseName().toLower();
                    if (base == QLatin1String("python") || base == QLatin1String("python3") || base.startsWith(QLatin1String("python3."))) {
                        pyExe = fi.absoluteFilePath();
                        break;
                    }
                    for (const QString &sib : {QStringLiteral("python.exe"), QStringLiteral("python3"), QStringLiteral("python")}) {
                        const QString p = fi.absoluteDir().filePath(sib);
                        if (QFileInfo(p).isFile()) { pyExe = QFileInfo(p).absoluteFilePath(); break; }
                    }
                    if (!pyExe.isEmpty()) break;
                }
            }
            if (!pyExe.isEmpty()) {
                QString pkg = plugin.name.trimmed();
                if (!pkg.startsWith(QLatin1String("endstone"), Qt::CaseInsensitive))
                    pkg = QStringLiteral("endstone-") + pkg;
                QProcess proc;
                proc.setProcessChannelMode(QProcess::MergedChannels);
                proc.start(pyExe, {QStringLiteral("-m"), QStringLiteral("pip"), QStringLiteral("uninstall"), QStringLiteral("-y"), pkg});
                if (proc.waitForStarted(5000) && proc.waitForFinished(60000) && proc.exitCode() == 0) {
                    removeProvenanceReceipts(server.directory, {plugin.packageId, pluginIdentity(plugin.name), plugin.name});
                    return {};
                }
                const QString out = QString::fromUtf8(proc.readAll()).trimmed().left(240);
                return QStringLiteral("Could not uninstall Python plugin %1: %2").arg(pkg, out.isEmpty() ? proc.errorString() : out);
            }
        }
        return QStringLiteral("This plugin has no removable file path in plugins/. Stop the server or uninstall it from its Python environment.");
    }

    // Clear Windows read-only attribute on the target file so disable/remove never fails unexpectedly.
    const QString fullSrc = QDir(server.directory).filePath(relative);
    if (QFileInfo(fullSrc).isFile()) {
        QFile f(fullSrc);
        const auto perms = f.permissions();
        if (!(perms & QFileDevice::WriteOwner))
            f.setPermissions(perms | QFileDevice::WriteOwner | QFileDevice::ReadOwner);
    }

    Transaction transaction(server.directory, QStringLiteral("%1 Endstone plugin %2")
        .arg(remove ? "Removed" : plugin.disabled ? "Enabled" : "Disabled", plugin.name));
    if (!transaction.error().isEmpty()) return transaction.error();
    auto saved = records(server.directory);
    if (remove) {
        if (!transaction.remove(relative)) return transaction.error();
        saved.remove(relative);
    } else {
        const auto target = (plugin.disabled ? QStringLiteral("plugins/") : QString::fromLatin1(disabledPath) + '/')
            + QFileInfo(plugin.path).fileName();
        // If a stale copy already sits at the destination (e.g. re-disabling after reinstall), journal-remove it first.
        const QString fullDst = QDir(server.directory).filePath(target);
        if (QFileInfo::exists(fullDst) && target.compare(relative, Qt::CaseInsensitive) != 0) {
            if (!transaction.remove(target))
                return transaction.error();
            saved.remove(target);
        }
        if (!transaction.move(relative, target)) return transaction.error();
        if (saved.contains(relative)) saved.insert(target, saved.take(relative));
    }
    if (!transaction.replaceFile(pluginRecords, QJsonDocument(saved).toJson()))
        return QStringLiteral("Could not stage installation metadata.");
    const auto commitErr = transaction.commit();
    if (!commitErr.isEmpty()) {
        if (commitErr.contains(QStringLiteral("rename"), Qt::CaseInsensitive)
            || commitErr.contains(QStringLiteral("move"), Qt::CaseInsensitive)
            || commitErr.contains(QStringLiteral("lock"), Qt::CaseInsensitive)) {
            return commitErr + QStringLiteral(" If the server is currently running, stop it first so the file lock is released.");
        }
        return commitErr;
    }
    if (remove)
        removeProvenanceReceipts(server.directory, {plugin.packageId, pluginIdentity(plugin.name), plugin.path});
    return {};
}
}
