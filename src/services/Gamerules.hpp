#pragma once

#include "server/ServerDefinition.hpp"

#include <optional>

struct GameruleDefinition {
    const char *id;
    const char *category;
    const char *description;
    int maximum = -1;
};

inline constexpr GameruleDefinition gameruleDefinitions[]{
    {"dodaylightcycle", QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows the day and night cycle to progress.")},
    {"doweathercycle", QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows the weather to change naturally.")},
    {"keepinventory", QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Players retain their inventory after death.")},
    {"domobloot", QT_TRANSLATE_NOOP("GamerulesPage", "Mobs"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Controls item drops from mobs.")},
    {"spawnradius", QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Radius in blocks around the world spawn point."), 128}
};

bool gamerulesSupported(const ServerDefinition &server);
std::optional<QString> parseGameruleReading(const QString &line, const QString &rule);
