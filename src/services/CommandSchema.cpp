#include "services/CommandSchema.hpp"
#include "services/Gamerules.hpp"

#include <QRegularExpression>
#include <QSet>

QList<CommandSuggestion> suggestConsoleCommands(
    const ServerDefinition &server,
    const QString &input,
    const QStringList &onlinePlayers,
    const QJsonArray &companionCommands,
    const QStringList &commandHistory,
    bool gamerulesEnabled)
{
    QList<CommandSuggestion> out;
    QSet<QString> seen;
    const auto add = [&](const QString &cmd, const QString &desc, const QString &source, const QString &perm) {
        const QString key = cmd.toLower();
        if (cmd.isEmpty() || seen.contains(key)) return;
        seen.insert(key);
        out.append({cmd, desc, source, perm});
    };

    const QList<CommandSuggestion> baseBds{
        {"difficulty peaceful", "Set difficulty to peaceful", "BDS", "console/operator"},
        {"difficulty easy", "Set difficulty to easy", "BDS", "console/operator"},
        {"difficulty normal", "Set difficulty to normal", "BDS", "console/operator"},
        {"difficulty hard", "Set difficulty to hard", "BDS", "console/operator"},
        {"help", "List available server commands", "BDS", "console/operator"},
        {"list", "List connected online players", "BDS", "console/operator"},
        {"say", "Broadcast a chat message", "BDS", "console/operator"},
        {"save hold", "Hold LevelDB world writes for snapshot", "BDS", "console"},
        {"save query", "Query active snapshot file lengths", "BDS", "console"},
        {"save resume", "Resume LevelDB world writes", "BDS", "console"},
        {"stop", "Gracefully stop the dedicated server", "BDS", "console"},
        {"time set day", "Set world time to day", "BDS", "console/operator"},
        {"weather clear", "Clear world weather", "BDS", "console/operator"}
    };
    for (const auto &entry : baseBds)
        add(entry.command, entry.description, entry.source, entry.permissionHint);

    if (!server.leviLamina.isEmpty()) {
        add("ll version", "Show LeviLamina loader version", "LeviLamina", "console");
        add("ll list", "List loaded LeviLamina mods", "LeviLamina", "console");
    } else if (!server.endstone.isEmpty()) {
        add("plugins", "List loaded Endstone plugins", "Endstone", "console/operator");
        add("version", "Display Endstone and BDS runtime versions", "Endstone", "console/operator");
    }

    if (gamerulesEnabled) {
        add("gamerule", "gamerule <rule> [value]", "BDS", "console/operator");
        for (const auto &rule : gameruleDefinitions) {
            const QString syntax = QStringLiteral("gamerule ") + QLatin1String(rule.id);
            add(syntax, rule.maximum < 0 ? QStringLiteral("%1 <true|false>").arg(syntax)
                                         : QStringLiteral("%1 <0–%2>").arg(syntax).arg(rule.maximum),
                "BDS Gamerule", "console/operator");
            if (rule.maximum < 0) {
                add(syntax + " true", "Enable gamerule", "BDS Gamerule", "console/operator");
                add(syntax + " false", "Disable gamerule", "BDS Gamerule", "console/operator");
            }
        }
    }

    static const QRegularExpression namePattern(QStringLiteral(R"(^[A-Za-z0-9_](?:[A-Za-z0-9_ ]{0,30}[A-Za-z0-9_])?$)"));
    const QString trimmed = (input.startsWith('/') ? input.mid(1) : input).trimmed();
    const QString cmdHead = trimmed.section(' ', 0, 0).toLower();
    if (cmdHead == "kick" || cmdHead == "op" || cmdHead == "deop" || cmdHead == "ban" || cmdHead == "tell") {
        for (const auto &player : onlinePlayers) {
            if (!namePattern.match(player).hasMatch()) continue;
            add(QStringLiteral("%1 \"%2\"").arg(cmdHead, player),
                QStringLiteral("Target online player %1").arg(player),
                "Live Player", "operator");
        }
    }

    static const QRegularExpression cmdRegex(QStringLiteral("^[a-zA-Z0-9_:.\\-]{1,64}$"));
    for (const auto &val : companionCommands) {
        const auto obj = val.toObject();
        const QString name = obj.value("name").toString();
        if (!cmdRegex.match(name).hasMatch()) continue;
        const QString desc = obj.value("description").toString();
        const QString perm = obj.value("permission").toString(obj.value("permissions").toString());
        add(name, desc.isEmpty() ? QStringLiteral("Plugin command") : desc, QStringLiteral("Companion Plugin"), perm);
        for (const auto &alias : obj.value("aliases").toArray()) {
            const QString a = alias.toString();
            if (cmdRegex.match(a).hasMatch())
                add(a, QStringLiteral("Alias for %1").arg(name), QStringLiteral("Companion Plugin"), perm);
        }
    }

    for (const auto &hist : commandHistory) {
        if (hist.trimmed().isEmpty() || hist.contains("secret", Qt::CaseInsensitive)) continue;
        add(hist.trimmed(), QStringLiteral("Recent command history"), QStringLiteral("History"), {});
    }

    if (trimmed.isEmpty()) return out;
    QList<CommandSuggestion> filtered;
    for (const auto &s : out) {
        if (s.command.contains(trimmed, Qt::CaseInsensitive)
            || s.description.contains(trimmed, Qt::CaseInsensitive))
            filtered.append(s);
    }
    return filtered;
}
