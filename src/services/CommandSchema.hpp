#pragma once

#include "server/ServerDefinition.hpp"

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

struct CommandSuggestion {
    QString command;
    QString description;
    QString source;
    QString permissionHint;
};

QList<CommandSuggestion> suggestConsoleCommands(
    const ServerDefinition &server,
    const QString &input,
    const QStringList &onlinePlayers,
    const QJsonArray &companionCommands,
    const QStringList &commandHistory = {},
    bool gamerulesSupported = true);
