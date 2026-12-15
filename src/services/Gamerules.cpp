#include "services/Gamerules.hpp"
#include "server/ServerProcess.hpp"

#include <QRegularExpression>

bool gamerulesSupported(const ServerDefinition &server)
{
    return server.leviLamina.isEmpty() && !server.endstone.isEmpty();
}

QString gamerulesUnavailableReason(const ServerDefinition &server, bool running)
{
    if (!server.leviLamina.isEmpty())
        return QStringLiteral("Live verified game rule readback requires a running Endstone server (LeviLamina console confirmation is scheduled for Phase 7). Offline LevelDB world files are never mutated directly.");
    if (server.endstone.isEmpty())
        return QStringLiteral("Live verified game rule readback requires an Endstone runtime. Offline LevelDB world files are not edited without dedicated runtime confirmation.");
    if (!running)
        return QStringLiteral("Start the Endstone server to read and apply live Minecraft game rules safely. Changes are not queued silently while offline, and world LevelDB files remain untouched.");
    return {};
}

std::optional<QString> parseGameruleReading(const QString &line, const QString &rule)
{
    if (line.size() > 256) return {};
    static const QRegularExpression value(QStringLiteral(R"(^([A-Za-z]+)\s*=\s*(true|false|[0-9]{1,9})\.?$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto message = ServerProcess::bedrockMessage(terminalText(line, false, false).text);
    const auto match = value.match(message);
    if (!match.hasMatch() || match.captured(1).compare(rule, Qt::CaseInsensitive)) return {};
    return match.captured(2).toLower();
}
