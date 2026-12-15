#pragma once

#include "GameplayWrappers.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace experimental_bridge {

struct HookDescriptor {
    std::string ownerMod;
    std::string targetSymbol;
    std::string targetBdsVersion;
    HookPriority priority = HookPriority::Normal;
    bool exclusive = false;
};

// Declarative hook registry: detects symbol collisions & version drift WITHOUT patching process memory.
class HookCoordinator {
public:
    explicit HookCoordinator(std::string activeBdsVersion)
        : activeBdsVersion_(std::move(activeBdsVersion)) {}

    BridgeResult registerHook(const HookDescriptor &desc, std::string *reason = nullptr);
    void unregisterModHooks(std::string_view ownerMod);
    std::vector<HookDescriptor> hooksForSymbol(std::string_view symbol) const;
    std::size_t totalHooks() const noexcept { return hooks_.size(); }

private:
    std::string activeBdsVersion_;
    std::vector<HookDescriptor> hooks_;
};

// Host-owned experimental C3/C4 lifecycle, scheduling, event dispatch, and bounded wrapper registry.
class ModLifecycleHost {
public:
    using CommandHandler = std::function<bool(const CommandInvocation &, std::string &reply)>;
    using TaskCallback = std::function<void()>;

    explicit ModLifecycleHost(std::string modName, std::string activeBdsVersion = "1.26.70.3");

    const std::string &modName() const noexcept { return modName_; }
    LifecyclePhase phase() const noexcept { return phase_; }
    bool onOwnerThread() const noexcept { return std::this_thread::get_id() == ownerThreadId_; }

    // Lifecycle transitions (repeatable load -> enable -> disable -> unload cycles)
    BridgeResult load(std::unordered_map<std::string, std::string> initialConfig = {});
    BridgeResult enable();
    BridgeResult disable();
    BridgeResult unload();

    // Config & logging
    BridgeResult setConfig(std::string key, std::string value);
    std::string configValue(std::string_view key, std::string_view fallback = {}) const;
    void log(LogSeverity severity, std::string message);
    const std::vector<std::pair<LogSeverity, std::string>> &logs() const noexcept { return logs_; }

    // Command registry
    BridgeResult registerCommand(std::string name, CommandHandler handler);
    BridgeResult dispatchCommand(const CommandInvocation &invocation, std::string *reply = nullptr) const;

    // Owner-thread scheduler (cancelled automatically on disable/unload)
    BridgeResult scheduleTask(TaskCallback task);
    std::size_t runPendingTasks();
    std::size_t pendingTaskCount() const noexcept { return tasks_.size(); }

    // Host-owned handle tables (C4 wrappers without dangling raw game pointers)
    PlayerHandle registerPlayer(std::string uuid, std::string name, int dimensionId = 0);
    BridgeResult despawnPlayer(PlayerHandle handle);
    BridgeResult readPlayer(PlayerHandle handle, PlayerSnapshot &out) const;

    WorldHandle registerWorld(std::string name, std::string dimensionName = "Overworld");
    BridgeResult unloadWorld(WorldHandle handle);
    BridgeResult readWorld(WorldHandle handle, WorldSnapshot &out) const;

    EntityHandle spawnEntity(std::string typeId, int dimensionId, double x, double y, double z);
    BridgeResult removeEntity(EntityHandle handle);
    BridgeResult readEntity(EntityHandle handle, EntitySnapshot &out) const;

    BridgeResult setPlayerSlot(PlayerHandle handle, int slot, std::string itemId, int count, int maxStack = 64);
    BridgeResult readPlayerSlot(PlayerHandle handle, int slot, InventorySlot &out) const;

    // Priority-ordered C4 event subscriptions (automatically cleared on disable/unload)
    SubscriptionHandle subscribeJoin(HookPriority priority, std::function<void(PlayerJoinEventData &)> fn);
    SubscriptionHandle subscribeChat(HookPriority priority, std::function<void(PlayerChatEventData &)> fn);
    BridgeResult dispatchJoinEvent(PlayerJoinEventData &event);
    BridgeResult dispatchChatEvent(PlayerChatEventData &event);
    std::size_t activeSubscriptions() const noexcept { return joinSubs_.size() + chatSubs_.size(); }

    HookCoordinator &hooks() noexcept { return hooks_; }

private:
    template <typename Snapshot>
    struct Slot {
        std::uint32_t generation = 1;
        bool active = false;
        Snapshot value;
    };

    template <typename Fn>
    struct EventSub {
        std::uint32_t id = 0;
        HookPriority priority = HookPriority::Normal;
        Fn callback;
    };

    std::string modName_;
    LifecyclePhase phase_ = LifecyclePhase::Unloaded;
    std::thread::id ownerThreadId_;
    std::unordered_map<std::string, std::string> config_;
    std::vector<std::pair<LogSeverity, std::string>> logs_;
    std::unordered_map<std::string, CommandHandler> commands_;
    std::vector<TaskCallback> tasks_;
    std::vector<Slot<PlayerSnapshot>> players_;
    std::vector<std::vector<InventorySlot>> playerInventories_;
    std::vector<Slot<WorldSnapshot>> worlds_;
    std::vector<Slot<EntitySnapshot>> entities_;
    std::uint32_t nextSubId_ = 1;
    std::vector<EventSub<std::function<void(PlayerJoinEventData &)>>> joinSubs_;
    std::vector<EventSub<std::function<void(PlayerChatEventData &)>>> chatSubs_;
    HookCoordinator hooks_;
};

} // namespace experimental_bridge
