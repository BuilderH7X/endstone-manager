#pragma once

#include "server/ServerDefinition.hpp"

#include <optional>

struct GameruleDefinition {
    const char *id;
    const char *title;
    const char *category;
    const char *description;
    int maximum = -1; // -1 = boolean (true/false); >= 0 = integer [0, maximum]
};

// Verified Minecraft Bedrock Edition game rules only (no Java-only rules).
inline constexpr GameruleDefinition gameruleDefinitions[]{
    {"keepinventory", QT_TRANSLATE_NOOP("GamerulesPage", "Keep Inventory"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Players retain their inventory and experience after death.")},
    {"domobspawning", QT_TRANSLATE_NOOP("GamerulesPage", "Mob Spawning"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Mobs"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Enables natural spawning of mobs across loaded chunks.")},
    {"mobgriefing", QT_TRANSLATE_NOOP("GamerulesPage", "Mob Griefing"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Mobs"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows mobs such as creepers and endermen to alter blocks.")},
    {"dodaylightcycle", QT_TRANSLATE_NOOP("GamerulesPage", "Daylight Cycle"),
        QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows the day and night cycle to progress.")},
    {"doweathercycle", QT_TRANSLATE_NOOP("GamerulesPage", "Weather Cycle"),
        QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows the weather to change naturally.")},
    {"pvp", QT_TRANSLATE_NOOP("GamerulesPage", "Player vs. Player (PvP)"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Combat"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Permits direct player-versus-player combat.")},
    {"dofiretick", QT_TRANSLATE_NOOP("GamerulesPage", "Fire Spread"),
        QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows fire to spread to nearby flammable blocks and burn out.")},
    {"naturalregeneration", QT_TRANSLATE_NOOP("GamerulesPage", "Natural Regeneration"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Restores player health naturally when hunger is full.")},
    {"domobloot", QT_TRANSLATE_NOOP("GamerulesPage", "Mob Loot Drops"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Mobs"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Controls item and experience drops when mobs die.")},
    {"falldamage", QT_TRANSLATE_NOOP("GamerulesPage", "Fall Damage"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Combat"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Applies damage when players land from heights.")},
    {"firedamage", QT_TRANSLATE_NOOP("GamerulesPage", "Fire Damage"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Combat"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Applies damage to players standing in fire or lava.")},
    {"drowningdamage", QT_TRANSLATE_NOOP("GamerulesPage", "Drowning Damage"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Combat"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Applies damage when players run out of air underwater.")},
    {"showcoordinates", QT_TRANSLATE_NOOP("GamerulesPage", "Show Coordinates"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Displays X/Y/Z block coordinates in the client HUD.")},
    {"spawnradius", QT_TRANSLATE_NOOP("GamerulesPage", "World Spawn Radius"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Radius in blocks around the world spawn point."), 128},
    {"randomtickspeed", QT_TRANSLATE_NOOP("GamerulesPage", "Random Tick Speed"),
        QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Frequency of random block ticks such as crop growth and leaf decay (Bedrock default 1)."), 4096}
};

bool gamerulesSupported(const ServerDefinition &server);
QString gamerulesUnavailableReason(const ServerDefinition &server, bool running);
std::optional<QString> parseGameruleReading(const QString &line, const QString &rule);
