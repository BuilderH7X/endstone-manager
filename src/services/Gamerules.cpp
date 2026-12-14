#include "services/Gamerules.hpp"
#include "server/ServerProcess.hpp"

#include <QRegularExpression>

bool gamerulesSupported(const ServerDefinition &server)
{
    return server.leviLamina.isEmpty() && server.endstone == "0.11.17"
        && (server.minecraft == "26.70" || server.minecraft == "1.26.70" || server.minecraft == "1.26.70.3");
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
