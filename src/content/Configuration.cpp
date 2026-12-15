#include "content/Configuration.hpp"
#include "content/ContentTransaction.hpp"
#include "content/PackageArchive.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <yaml-cpp/yaml.h>
#include <toml++/toml.hpp>
#include <limits>

namespace content {
namespace {
constexpr qint64 configLimit = 2 * 1024 * 1024;
constexpr char serverFile[] = "server.properties";

QString key(const QString &line)
{
    const auto trimmed = line.trimmed();
    if (trimmed.startsWith('#') || trimmed.startsWith(';')) return {};
    const auto found = line.indexOf('=');
    return found > 0 ? line.left(found).trimmed() : QString{};
}

bool editable(const QString &relative)
{
    if (relative == serverFile) return true;
    const auto extension = QFileInfo(relative).suffix().toLower();
    static const QSet<QString> supported{"json", "yaml", "yml", "toml", "ini", "properties", "txt", "conf", "cfg"};
    if (!supported.contains(extension)) return false;
    if (relative.startsWith("plugins/.local/") || relative.startsWith("config/.local/") || relative.startsWith("mods/.local/"))
        return false;
    return relative.startsWith("plugins/") || relative.startsWith("config/") || relative.startsWith("mods/");
}
}

bool isValidLiteralIp(const QString &value)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty()) return true;
    QHostAddress address;
    return address.setAddress(trimmed);
}

bool isValidUdpPortSpec(const QString &spec)
{
    const QString trimmed = spec.trimmed();
    if (trimmed.isEmpty()) return true;
    const QStringList parts = trimmed.split(',');
    for (const QString &rawPart : parts) {
        const QString part = rawPart.trimmed();
        if (part.isEmpty()) return false;
        const int dash = part.indexOf('-');
        if (dash >= 0) {
            if (part.indexOf('-', dash + 1) >= 0) return false;
            bool okStart = false, okEnd = false;
            const int start = part.left(dash).trimmed().toInt(&okStart);
            const int end = part.mid(dash + 1).trimmed().toInt(&okEnd);
            if (!okStart || !okEnd || start < 1 || end > 65535 || start > end)
                return false;
        } else {
            bool ok = false;
            const int port = part.toInt(&ok);
            if (!ok || port < 1 || port > 65535)
                return false;
        }
    }
    return true;
}

ConfigFile readConfig(const QString &root, const QString &relative, bool allowMissing)
{
    if (!editable(relative) || !pathWithoutLinks(root, relative))
        return {{}, false, QStringLiteral("Only supported configuration files in this server can be edited.")};
    QFile file(QDir(root).filePath(relative));
    if (!file.exists()) return {{}, false, allowMissing ? QString{} : QStringLiteral("The configuration file is unavailable.")};
    if (!file.open(QIODevice::ReadOnly) || file.size() > configLimit)
        return {{}, true, QStringLiteral("The configuration file cannot be read or is larger than 2 MiB.")};
    const auto bytes = file.read(configLimit + 1);
    if (file.error() != QFile::NoError || bytes.size() > configLimit)
        return {{}, true, QStringLiteral("The configuration could not be read within its size limit.")};
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString decoded = utf8(bytes);
    if (utf8.hasError() || decoded.contains(QChar::Null))
        return {{}, true, QStringLiteral("The editor supports UTF-8 text configuration files.")};
    return {bytes, true, {}};
}

ServerProperties properties(const QByteArray &bytes)
{
    ServerProperties values;
    auto text = QString::fromUtf8(bytes);
    if (text.startsWith(QChar::ByteOrderMark)) text.remove(0, 1);
    for (const auto &line : text.split('\n')) {
        const auto property = key(line);
        if (!property.isEmpty()) values.insert(property, line.sliced(line.indexOf('=') + 1).trimmed());
    }
    return values;
}

QList<DuplicateKeyFinding> findDuplicateKeys(const QByteArray &data)
{
    QMap<QString, DuplicateKeyFinding> seen;
    QStringList order;
    auto text = QString::fromUtf8(data);
    if (text.startsWith(QChar::ByteOrderMark)) text.remove(0, 1);
    const auto lines = text.split('\n');
    for (int i = 0; i < lines.size(); ++i) {
        const auto &line = lines.at(i);
        const auto property = key(line);
        if (property.isEmpty()) continue;
        if (!seen.contains(property)) {
            seen.insert(property, DuplicateKeyFinding{property, {}, {}});
            order.append(property);
        }
        auto &entry = seen[property];
        entry.lineNumbers.append(i + 1);
        entry.values.append(line.sliced(line.indexOf('=') + 1).trimmed());
    }
    QList<DuplicateKeyFinding> duplicates;
    for (const auto &name : order) {
        const auto &entry = seen.value(name);
        if (entry.lineNumbers.size() > 1)
            duplicates.append(entry);
    }
    return duplicates;
}

QByteArray deduplicateKeys(const QByteArray &data, const QMap<QString, QString> &resolvedValues)
{
    static const QByteArray utf8Bom("\xEF\xBB\xBF", 3);
    const bool hasBom = data.startsWith(utf8Bom);
    auto text = QString::fromUtf8(hasBom ? data.mid(3) : data);
    if (text.startsWith(QChar::ByteOrderMark)) text.remove(0, 1);
    auto lines = text.split('\n');
    const auto duplicates = findDuplicateKeys(data);
    QSet<QString> targetKeys;
    for (const auto &dup : duplicates) {
        if (resolvedValues.contains(dup.key))
            targetKeys.insert(dup.key);
    }
    if (targetKeys.isEmpty()) return data;

    QSet<QString> keptFirst;
    QStringList rebuilt;
    rebuilt.reserve(lines.size());
    for (const auto &line : lines) {
        const auto property = key(line);
        if (property.isEmpty() || !targetKeys.contains(property)) {
            rebuilt.append(line);
            continue;
        }
        if (!keptFirst.contains(property)) {
            keptFirst.insert(property);
            const auto offset = line.indexOf('=') + 1;
            const auto remainingText = line.sliced(offset);
            int spacing = 0;
            while (spacing < remainingText.size() && (remainingText[spacing] == ' ' || remainingText[spacing] == '\t'))
                ++spacing;
            const auto chosen = resolvedValues.value(property);
            rebuilt.append(line.left(offset + spacing) + chosen + (line.endsWith('\r') ? QStringLiteral("\r") : QString{}));
        }
    }
    QByteArray out = rebuilt.join('\n').toUtf8();
    if (hasBom) out.prepend(utf8Bom);
    return out;
}

QByteArray patchProperties(const QByteArray &bytes, const ServerProperties &changes)
{
    static const QByteArray utf8Bom("\xEF\xBB\xBF", 3);
    auto remaining = changes;
    const bool hasBom = bytes.startsWith(utf8Bom);
    auto text = QString::fromUtf8(hasBom ? bytes.mid(3) : bytes);
    if (text.startsWith(QChar::ByteOrderMark)) text.remove(0, 1);
    const bool crlf = text.contains("\r\n");
    auto lines = text.split('\n');
    for (auto &line : lines) {
        const auto property = key(line);
        if (property.isEmpty() || !changes.contains(property)) continue;
        const auto match = changes.value(property);
        const auto offset = line.indexOf('=') + 1;
        const auto remainingText = line.sliced(offset);
        if (remainingText.trimmed() != match) {
            int spacing = 0;
            while (spacing < remainingText.size() && (remainingText[spacing] == ' ' || remainingText[spacing] == '\t')) ++spacing;
            line = line.left(offset + spacing) + match + (line.endsWith('\r') ? "\r" : "");
        }
        remaining.remove(property);
    }
    if (!remaining.isEmpty()) {
        if (text.isEmpty()) lines.clear();
        else if (!text.endsWith('\n') && crlf) lines.last() += '\r';
        if (!lines.isEmpty() && lines.back().isEmpty()) lines.removeLast();
        for (auto it = remaining.cbegin(); it != remaining.cend(); ++it)
            lines.append(it.key() + '=' + it.value() + (crlf ? "\r" : ""));
        lines.append(QString{});
    }
    QByteArray out = lines.join('\n').toUtf8();
    if (hasBom) out.prepend(utf8Bom);
    return out;
}

QString validateConfig(const QString &relative, const QByteArray &data)
{
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString decoded = decoder(data);
    if (data.size() > configLimit || decoder.hasError() || decoded.contains(QChar::Null))
        return QStringLiteral("Configuration must be UTF-8 text up to 2 MiB.");
    const auto format = QFileInfo(relative).suffix().toLower();
    if (format == "json") {
        QJsonParseError error;
        const auto doc = QJsonDocument::fromJson(data, &error);
        if (doc.isNull()) return QStringLiteral("JSON at byte %1: %2").arg(error.offset).arg(error.errorString());
    }
    if (format == "yaml" || format == "yml") {
        try {
            YAML::LoadAll(data.toStdString());
        } catch (const YAML::Exception &error) {
            return QStringLiteral("YAML syntax error at line %1, column %2.").arg(error.mark.line + 1).arg(error.mark.column + 1);
        }
    }
    if (format == "toml") {
        try {
            (void)toml::parse(std::string_view(data.constData(), size_t(data.size())));
        } catch (const toml::parse_error &error) {
            return QStringLiteral("TOML syntax error at line %1, column %2.").arg(error.source().begin.line).arg(error.source().begin.column);
        }
    }
    if (relative == serverFile || format == "ini" || format == "properties") {
        int number = 0;
        auto text = decoded;
        if (text.startsWith(QChar::ByteOrderMark)) text.remove(0, 1);
        for (const auto &line : text.split('\n')) {
            ++number;
            const auto trimmed = line.trimmed();
            if (trimmed.isEmpty() || trimmed.startsWith('#') || trimmed.startsWith(';')
                || (format == "ini" && trimmed.startsWith('[') && trimmed.endsWith(']'))) continue;
            if (key(line).isEmpty()) return QStringLiteral("Expected name=value on line %1.").arg(number);
        }
    }
    if (relative != serverFile) return {};
    auto values = properties(data);
    const auto defaults = ServerProperties{{"server-port", "19132"}, {"server-portv6", "19133"},
        {"max-players", "10"}, {"level-name", "Bedrock level"}};
    for (auto it = defaults.begin(); it != defaults.end(); ++it)
        if (!values.contains(it.key())) values.insert(it.key(), it.value());
    if (const auto error = checkServerProperties(values); !error.isEmpty()) return error;
    if (!safeRelativePath(values.value("level-name")) || values.value("level-name").contains('/'))
        return QStringLiteral("The world name is not a safe single directory name.");
    const auto range = [&](const QString &name, int minimum, int maximum) -> QString {
        if (!values.contains(name)) return {};
        bool ok = false;
        const auto number = values.value(name).toInt(&ok);
        if (!ok || number < minimum || number > maximum)
            return QStringLiteral("%1 must be between %2 and %3.").arg(name).arg(minimum).arg(maximum);
        return {};
    };
    if (const auto error = range("view-distance", 5, (std::numeric_limits<int>::max)()); !error.isEmpty()) return error;
    if (const auto error = range("tick-distance", 4, 12); !error.isEmpty()) return error;
    if (const auto error = range("max-threads", 0, 1024); !error.isEmpty()) return error;
    if (const auto error = range("player-idle-timeout", 0, 1440); !error.isEmpty()) return error;
    if (const auto error = range("compression-threshold", 0, 65535); !error.isEmpty()) return error;
    for (const auto &name : {"allow-cheats", "force-gamemode", "online-mode", "allow-list",
                             "enable-lan-visibility", "texturepack-required", "correct-player-movement",
                             "server-authoritative-block-breaking", "content-log-file-enabled",
                             "content-log-console-output-enabled", "emit-server-telemetry",
                             "disable-player-interaction"}) {
        if (values.contains(name) && values.value(name) != "true" && values.value(name) != "false")
            return QStringLiteral("%1 must be true or false.").arg(name);
    }
    const auto enumeration = [&](const QString &name, const QStringList &choices) {
        return values.contains(name) && !choices.contains(values.value(name));
    };
    if (enumeration("gamemode", {"survival","creative","adventure"})
        || enumeration("difficulty", {"peaceful","easy","normal","hard"})
        || enumeration("default-player-permission-level", {"visitor","member","operator"}))
        return QStringLiteral("Game mode, difficulty, or player permission level has an invalid value.");
    if (enumeration("transport", {"raknet", "nethernet"}))
        return QStringLiteral("transport must be raknet or nethernet.");
    if (enumeration("compression-algorithm", {"zlib", "snappy"}))
        return QStringLiteral("compression-algorithm must be zlib or snappy.");
    if (enumeration("server-authoritative-movement", {"client-auth", "server-auth", "server-auth-with-rewind"}))
        return QStringLiteral("server-authoritative-movement must be client-auth, server-auth, or server-auth-with-rewind.");
    if (enumeration("chat-restriction", {"None", "Dropped", "Disabled"}))
        return QStringLiteral("chat-restriction must be None, Dropped, or Disabled.");
    if (values.contains("server-ip") && !isValidLiteralIp(values.value("server-ip")))
        return QStringLiteral("server-ip must be blank or a valid literal IPv4/IPv6 address.");
    if (values.contains("server-public-ip") && !isValidLiteralIp(values.value("server-public-ip")))
        return QStringLiteral("server-public-ip must be blank or a literal IP address (do not enter a hostname or DuckDNS domain).");
    if (values.contains("server-udp-ports") && !isValidUdpPortSpec(values.value("server-udp-ports")))
        return QStringLiteral("server-udp-ports must contain valid ports or port ranges between 1 and 65535 (e.g. 19132 or 19132-19134).");
    return {};
}

QString commitConfig(const ServerDefinition &server, const QString &relative, const ConfigFile &original,
                     const QByteArray &updated)
{
    if (!original.error.isEmpty()) return original.error;
    if (const auto error = validateConfig(relative, updated); !error.isEmpty()) return error;
    Transaction transaction(server.directory, QStringLiteral("Updated configuration %1").arg(relative));
    if (!transaction.error().isEmpty()) return transaction.error();
    const auto current = readConfig(server.directory, relative, !original.exists);
    if (!current.error.isEmpty()) return current.error;
    if (current.exists != original.exists || current.original != original.original)
        return QStringLiteral("The configuration changed on disk. Reopen it before applying changes.");
    if (!transaction.replaceFile(relative, updated)) return QStringLiteral("Could not stage the edited configuration.");
    return transaction.commit();
}

QString maskedPreview(const QByteArray &data)
{
    auto lines = QString::fromUtf8(data).split('\n');
    static const QRegularExpression sensitive("(password|passcode|secret|token|api[_ -]?key|credential)",
                                               QRegularExpression::CaseInsensitiveOption);
    for (auto &line : lines)
        if (sensitive.match(line).hasMatch()) line = QStringLiteral("[hidden credential line]");
    return lines.join('\n');
}
}
