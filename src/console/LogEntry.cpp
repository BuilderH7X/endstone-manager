#include "console/LogEntry.hpp"

#include <QRegularExpression>
#include <QStringList>
#include <array>

namespace {
const std::array<QColor, 16> terminalColors{"#1d2026", "#ef6464", "#68cb82", "#e9b949",
    "#699fe9", "#c478dc", "#57c7cb", "#cdd2dc",
    "#87909f", "#ff8a8a", "#92e5a4", "#ffdc82", "#9fc5ff", "#e5a5ff", "#9ce5e7", "#ffffff"};
const std::array<QColor, 16> minecraftColors{"#1d2026", "#5555ff", "#00aa00", "#00aaaa",
    "#e04848", "#aa00aa", "#ffaa00", "#aaaaaa", "#777777", "#7777ff", "#55ff55",
    "#55ffff", "#ff5555", "#ff55ff", "#ffff55", "#ffffff"};

QColor indexedColor(int value)
{
    if (value < 0 || value > 255)
        return {};
    if (value < 16)
        return terminalColors[value];
    if (value >= 232)
        return QColor::fromRgb(8 + (value - 232) * 10, 8 + (value - 232) * 10, 8 + (value - 232) * 10);
    const int cube = value - 16;
    const auto component = [](int n) { return n ? 55 + n * 40 : 0; };
    return QColor::fromRgb(component(cube / 36), component(cube / 6 % 6), component(cube % 6));
}

void applySgr(LogStyle &style, QStringView parameters)
{
    const auto values = parameters.split(';');
    const auto isByte = [](int n) { return n >= 0 && n <= 255; };
    for (qsizetype i = 0; i < values.size(); ++i) {
        bool valid = false;
        const int code = values[i].toInt(&valid);
        if (!valid && !values[i].isEmpty())
            continue;
        if (code == 0) style = {};
        else if (code == 1 || code == 22) style.bold = code == 1;
        else if (code == 3 || code == 23) style.italic = code == 3;
        else if (code == 4 || code == 24) style.underline = code == 4;
        else if (code == 9 || code == 29) style.strike = code == 9;
        else if (code == 39) style.foreground = {};
        else if (code == 49) style.background = {};
        else if (code >= 30 && code <= 37) style.foreground = terminalColors[code - 30];
        else if (code >= 90 && code <= 97) style.foreground = terminalColors[8 + code - 90];
        else if (code >= 40 && code <= 47) style.background = terminalColors[code - 40];
        else if (code >= 100 && code <= 107) style.background = terminalColors[8 + code - 100];
        else if ((code == 38 || code == 48) && i + 1 < values.size()) {
            auto &color = code == 38 ? style.foreground : style.background;
            const int mode = values[++i].toInt();
            if (mode == 5 && i + 1 < values.size())
                color = indexedColor(values[++i].toInt());
            else if (mode == 2 && i + 3 < values.size()) {
                const int red = values[++i].toInt(), green = values[++i].toInt(), blue = values[++i].toInt();
                if (isByte(red) && isByte(green) && isByte(blue))
                    color = QColor::fromRgb(red, green, blue);
            }
        }
    }
}

qsizetype controlEnd(QStringView source, qsizetype pos, bool ansi, LogStyle &style)
{
    const auto length = source.size();
    const bool csi = source[pos] == QChar(0x9b)
        || (pos + 1 < length && source[pos] == QChar(0x1b) && source[pos + 1] == '[');
    if (csi) {
        const auto start = pos + (source[pos] == QChar(0x9b) ? 1 : 2);
        for (auto i = start; i < length; ++i) {
            const auto ch = source[i].unicode();
            if (ch >= 0x40 && ch <= 0x7e) {
                if (ansi && ch == 'm' && i - start <= 96)
                    applySgr(style, source.sliced(start, i - start));
                return i + 1;
            }
            if (ch < 0x20 || ch > 0x3f)
                return i;
        }
        return length;
    }
    const auto type = source[pos] == QChar(0x1b) && pos + 1 < length ? source[pos + 1] : QChar{};
    if (type == ']' || type == 'P' || type == '_' || type == '^' || type == 'X'
        || source[pos] == QChar(0x9d) || source[pos] == QChar(0x90)) {
        for (auto i = pos + (type.isNull() ? 1 : 2); i < length; ++i) {
            if (source[i] == QChar(7) || source[i] == QChar(0x9c))
                return i + 1;
            if (source[i] == QChar(0x1b) && i + 1 < length && source[i + 1] == '\\')
                return i + 2;
        }
        return length;
    }
    if (!type.isNull() && type.unicode() >= 0x20 && type.unicode() <= 0x7e)
        return pos + 2;
    return pos + 1;
}
}

qsizetype LogEntry::memoryCost() const
{
    return sizeof(LogEntry) + 64 + 2 * (raw.capacity() + message.capacity() + plugin.capacity() + player.capacity());
}

QString levelName(LogLevel level)
{
    static const QStringList names{"TRACE","DEBUG","INFO","WARN","ERROR","FATAL","UNKNOWN"};
    return names[static_cast<int>(level)];
}

QString categoryName(LogCategory category)
{
    static const QStringList names{"Server", "Endstone", "Plugin", "Chat", "Player", "Command",
                                   "Manager", "Installation", "Standard error"};
    return names[static_cast<int>(category)];
}

QColor bedrockMaterialColor(QChar code)
{
    switch (code.unicode()) {
    case 'g': return QColor(0xdd, 0xd6, 0x05);
    case 'h': return QColor(0xe3, 0xd4, 0xd1);
    case 'i': return QColor(0xce, 0xca, 0xca);
    case 'j': return QColor(0x44, 0x3a, 0x3b);
    case 'm': return QColor(0x97, 0x16, 0x07);
    case 'n': return QColor(0xb4, 0x68, 0x4d);
    case 'p': return QColor(0xde, 0xb1, 0x2d);
    case 'q': return QColor(0x47, 0xa0, 0x36);
    case 's': return QColor(0x2c, 0xba, 0xa8);
    case 't': return QColor(0x21, 0x49, 0x7b);
    case 'u': return QColor(0x9a, 0x5c, 0xc6);
    case 'v': return QColor(0xeb, 0x71, 0x14);
    default: return {};
    }
}

int hexNibble(QChar ch)
{
    const auto u = ch.unicode();
    if (u >= '0' && u <= '9') return u - '0';
    if (u >= 'a' && u <= 'f') return 10 + (u - 'a');
    return -1;
}

bool needsTerminalParse(QStringView source, bool minecraft)
{
    const auto *data = source.data();
    const auto len = source.size();
    for (qsizetype i = 0; i < len; ++i) {
        const auto v = data[i].unicode();
        if (v < 0x20) {
            if (v != '\t') return true;
        } else if (v >= 0x7f && v <= 0x9f) {
            return true;
        } else if (minecraft && v == 0xa7) {
            return true;
        } else if ((v >= 0x202a && v <= 0x202e) || (v >= 0x2066 && v <= 0x2069)) {
            return true;
        }
    }
    return false;
}

StyledLog terminalText(QStringView source, bool ansi, bool minecraft)
{
    if (!needsTerminalParse(source, minecraft))
        return {source.toString(), {}};
    StyledLog result;
    result.text.reserve(source.size());
    LogStyle style;
    int runStart = 0;
    const auto finishRun = [&] {
        const int size = static_cast<int>(result.text.size());
        if (size > runStart && (style.foreground.isValid() || style.background.isValid() || style.bold
            || style.italic || style.underline || style.strike) && result.styles.size() < 256) {
            style.offset = runStart;
            style.length = size - runStart;
            result.styles.append(style);
        }
        runStart = size;
    };
    for (qsizetype i = 0; i < source.size();) {
        const auto ch = source[i];
        if (ch == QChar(0x1b) || ch == QChar(0x9b) || ch == QChar(0x9d) || ch == QChar(0x90)) {
            finishRun();
            i = controlEnd(source, i, ansi, style);
            continue;
        }
        if (minecraft && ch == QChar(0xa7) && i + 1 < source.size()) {
            const QChar code = source[i + 1].toLower();
            const int index = hexNibble(code);
            // Bedrock uses m and n as colors. Java-only decoration codes are not assumed.
            if (index >= 0) {
                finishRun();
                style.foreground = minecraftColors[index];
                i += 2;
                continue;
            }
            if (code == 'l' || code == 'o' || code == 'r') {
                finishRun();
                if (code == 'l') style.bold = true;
                else if (code == 'o') style.italic = true;
                else style = {};
                i += 2;
                continue;
            }
            const QColor mat = bedrockMaterialColor(code);
            if (mat.isValid()) {
                finishRun();
                style.foreground = mat;
                i += 2;
                continue;
            }
        }
        const auto value = ch.unicode();
        if (ch == '\t' || (value >= 0x20 && !(value >= 0x7f && value <= 0x9f)
            && !(value >= 0x202a && value <= 0x202e) && !(value >= 0x2066 && value <= 0x2069)))
            result.text.append(ch);
        ++i;
    }
    finishRun();
    return result;
}

LogEntry parseLog(quint64 sequence, quint64 session, const QString &serverId,
                  const QString &source, const QString &raw)
{
    LogEntry log;
    log.sequence = sequence;
    log.session = session;
    log.time = QDateTime::currentDateTime();
    log.serverId = serverId;
    log.source = source;
    log.raw = raw;
    log.message = raw.contains(QChar(0x1b)) || raw.contains(QChar(0xa7)) || raw.contains(QChar(0x9b))
        ? terminalText(raw, false, true).text : raw;
    if (source == "CMD") { log.category = LogCategory::Command; log.level = LogLevel::Info; }
    else if (source.startsWith("MANAGER")) {
        log.category = LogCategory::Manager;
        log.level = source.endsWith("ERROR") ? LogLevel::Error : LogLevel::Info;
    } else if (source == "INSTALL") { log.category = LogCategory::Installation; log.level = LogLevel::Info; }
    else {
        static const QRegularExpression prefix(QStringLiteral(
            R"(^\[(?:[\d./: -]+\s+)?(TRACE|DEBUG|INFO|WARN(?:ING)?|ERROR|FATAL|CRITICAL)\]\s*:?\s*)"),
            QRegularExpression::CaseInsensitiveOption);
        const bool startsWithBracket = log.message.startsWith(QLatin1Char('['));
        const auto header = startsWithBracket ? prefix.match(log.message) : QRegularExpressionMatch{};
        if (header.hasMatch()) {
            const auto token = header.captured(1).toUpper();
            if (token == "TRACE") log.level = LogLevel::Trace;
            else if (token == "DEBUG") log.level = LogLevel::Debug;
            else if (token == "INFO") log.level = LogLevel::Info;
            else if (token.startsWith("WARN")) log.level = LogLevel::Warning;
            else if (token == "ERROR") log.level = LogLevel::Error;
            else if (token == "FATAL" || token == "CRITICAL") log.level = LogLevel::Fatal;
        }
        if (source == "ERR") log.category = LogCategory::StandardError;
        if (log.message.contains("Endstone version:") || log.message.contains("[Endstone]"))
            log.category = LogCategory::Endstone;
        const auto payload = QStringView(log.message).sliced(header.hasMatch() ? header.capturedEnd() : qsizetype(0));
        if (!payload.isEmpty()) {
            const QChar first = payload.front();
            if (first == QLatin1Char('<')) {
                static const QRegularExpression chat(QStringLiteral(R"(^<([^<>\r\n]{1,48})>\s+)"));
                if (const auto match = chat.matchView(payload); match.hasMatch()) {
                    log.category = LogCategory::Chat;
                    log.player = match.captured(1);
                }
            } else if (first == QLatin1Char('P') && payload.startsWith(QLatin1String("Player "))) {
                static const QRegularExpression player(QStringLiteral(R"(^Player (?:connected|disconnected):\s*([^,]{1,64}))"));
                if (const auto match = player.matchView(payload); match.hasMatch()) {
                    log.category = LogCategory::Player;
                    log.player = match.captured(1).trimmed();
                }
            } else if (first == QLatin1Char('[') && header.hasMatch()) {
                static const QRegularExpression plugin(QStringLiteral(R"(^\[([A-Za-z0-9_.-]{1,48})\]\s+)"));
                if (const auto match = plugin.matchView(payload);
                    match.hasMatch() && match.captured(1) != "Endstone") {
                    log.category = LogCategory::Plugin;
                    log.plugin = match.captured(1);
                }
            }
        }
    }
    return log;
}

bool sensitiveCommand(const QString &command)
{
    static const QRegularExpression secret(QStringLiteral(
        R"((?:password|passwd|secret|token|credential|authorization|api[-_ ]?key|access[-_ ]?key|bearer|(?:^|\s)/?(?:login|register|auth|link)(?:\s|$)))"),
        QRegularExpression::CaseInsensitiveOption);
    return secret.match(command).hasMatch();
}

bool destructiveCommand(const QString &command)
{
    static const QRegularExpression spaces(QStringLiteral(R"(\s+)"));
    const auto parts = command.split(spaces, Qt::SkipEmptyParts);
    const auto name = parts.value(0).section(':', -1).toLower();
    if (name == "gamerule") return parts.size() > 2;
    return QStringList{"stop", "restart", "kill", "kick", "clear", "fill", "ban", "ban-ip",
                       "deop", "allowlist", "op", "reload"}.contains(name);
}
