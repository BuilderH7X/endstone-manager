#pragma once

#include "BridgeApi.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace experimental_bridge {

// Immutable value snapshots across the wrapper boundary: no raw game pointers exposed to callers.
struct PlayerSnapshot {
    PlayerHandle handle;
    std::string uuid;
    std::string name;
    int dimensionId = 0;
    double x = 0.0, y = 64.0, z = 0.0;
    int permissionLevel = 1;
    bool online = true;
};

struct WorldSnapshot {
    WorldHandle handle;
    std::string name;
    std::string dimensionName = "Overworld";
    std::int64_t timeTicks = 0;
    bool loaded = true;
};

struct EntitySnapshot {
    EntityHandle handle;
    std::string typeId;
    int dimensionId = 0;
    double x = 0.0, y = 64.0, z = 0.0;
    bool alive = true;
};

struct InventorySlot {
    int slot = 0;
    std::string itemId;
    int count = 0;
    int maxStack = 64;
};

struct PlayerJoinEventData {
    PlayerHandle player;
    std::string playerName;
    bool cancelled = false;
};

struct PlayerChatEventData {
    PlayerHandle player;
    std::string message;
    bool cancelled = false;
};

struct CommandInvocation {
    std::string command;
    std::string senderName;
    bool isConsole = false;
    std::vector<std::string> args;
};

} // namespace experimental_bridge
