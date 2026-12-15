#include "BridgeRuntime.hpp"

#include <algorithm>

namespace experimental_bridge {
namespace {
constexpr std::size_t kMaxInventorySlots = 36;
constexpr std::size_t kMaxLogEntries = 500;
} // namespace

BridgeResult HookCoordinator::registerHook(const HookDescriptor &desc, std::string *reason)
{
    if (desc.ownerMod.empty() || desc.targetSymbol.empty()) {
        if (reason) *reason = "Hook owner and target symbol must not be empty.";
        return BridgeResult::InvalidState;
    }
    if (!desc.targetBdsVersion.empty() && desc.targetBdsVersion != activeBdsVersion_) {
        if (reason) *reason = "Target BDS version does not match active runtime.";
        return BridgeResult::UnsupportedVersion;
    }
    for (const auto &existing : hooks_) {
        if (existing.targetSymbol == desc.targetSymbol && (existing.exclusive || desc.exclusive)) {
            if (reason) {
                *reason = "Exclusive hook conflict on symbol '" + desc.targetSymbol + "' with mod '" + existing.ownerMod + "'.";
            }
            return BridgeResult::Conflict;
        }
    }
    hooks_.push_back(desc);
    return BridgeResult::Ok;
}

void HookCoordinator::unregisterModHooks(std::string_view ownerMod)
{
    hooks_.erase(std::remove_if(hooks_.begin(), hooks_.end(),
                                [ownerMod](const HookDescriptor &h) { return h.ownerMod == ownerMod; }),
                 hooks_.end());
}

std::vector<HookDescriptor> HookCoordinator::hooksForSymbol(std::string_view symbol) const
{
    std::vector<HookDescriptor> out;
    for (const auto &h : hooks_)
        if (h.targetSymbol == symbol) out.push_back(h);
    return out;
}

ModLifecycleHost::ModLifecycleHost(std::string modName, std::string activeBdsVersion)
    : modName_(std::move(modName)),
      ownerThreadId_(std::this_thread::get_id()),
      hooks_(std::move(activeBdsVersion))
{
}

BridgeResult ModLifecycleHost::load(std::unordered_map<std::string, std::string> initialConfig)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Unloaded) return BridgeResult::InvalidState;
    config_ = std::move(initialConfig);
    phase_ = LifecyclePhase::Loaded;
    log(LogSeverity::Info, "Mod loaded");
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::enable()
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Loaded && phase_ != LifecyclePhase::Disabled)
        return BridgeResult::InvalidState;
    phase_ = LifecyclePhase::Enabled;
    log(LogSeverity::Info, "Mod enabled");
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::disable()
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Enabled) return BridgeResult::InvalidState;
    tasks_.clear();
    joinSubs_.clear();
    chatSubs_.clear();
    commands_.clear();
    hooks_.unregisterModHooks(modName_);
    phase_ = LifecyclePhase::Disabled;
    log(LogSeverity::Info, "Mod disabled and host resources released");
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::unload()
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ == LifecyclePhase::Enabled) {
        if (const auto r = disable(); r != BridgeResult::Ok) return r;
    }
    if (phase_ == LifecyclePhase::Unloaded) return BridgeResult::Ok;
    for (auto &slot : players_) {
        if (slot.active) {
            slot.active = false;
            ++slot.generation;
        }
    }
    for (auto &slot : worlds_) {
        if (slot.active) {
            slot.active = false;
            ++slot.generation;
        }
    }
    for (auto &slot : entities_) {
        if (slot.active) {
            slot.active = false;
            ++slot.generation;
        }
    }
    config_.clear();
    phase_ = LifecyclePhase::Unloaded;
    log(LogSeverity::Info, "Mod unloaded cleanly");
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::setConfig(std::string key, std::string value)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ == LifecyclePhase::Unloaded) return BridgeResult::InvalidState;
    config_[std::move(key)] = std::move(value);
    return BridgeResult::Ok;
}

std::string ModLifecycleHost::configValue(std::string_view key, std::string_view fallback) const
{
    if (const auto it = config_.find(std::string(key)); it != config_.end())
        return it->second;
    return std::string(fallback);
}

void ModLifecycleHost::log(LogSeverity severity, std::string message)
{
    if (logs_.size() >= kMaxLogEntries) logs_.erase(logs_.begin());
    logs_.emplace_back(severity, std::move(message));
}

BridgeResult ModLifecycleHost::registerCommand(std::string name, CommandHandler handler)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Enabled || name.empty() || !handler)
        return BridgeResult::InvalidState;
    commands_[std::move(name)] = std::move(handler);
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::dispatchCommand(const CommandInvocation &invocation, std::string *reply) const
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Enabled) return BridgeResult::InvalidState;
    const auto it = commands_.find(invocation.command);
    if (it == commands_.end()) return BridgeResult::InvalidHandle;
    std::string out;
    const bool ok = it->second(invocation, out);
    if (reply) *reply = std::move(out);
    return ok ? BridgeResult::Ok : BridgeResult::InvalidState;
}

BridgeResult ModLifecycleHost::scheduleTask(TaskCallback task)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Enabled || !task) return BridgeResult::InvalidState;
    if (tasks_.size() >= 1024) return BridgeResult::LimitExceeded;
    tasks_.push_back(std::move(task));
    return BridgeResult::Ok;
}

std::size_t ModLifecycleHost::runPendingTasks()
{
    if (!onOwnerThread() || phase_ != LifecyclePhase::Enabled) return 0;
    std::vector<TaskCallback> batch;
    batch.swap(tasks_);
    for (auto &fn : batch) fn();
    return batch.size();
}

PlayerHandle ModLifecycleHost::registerPlayer(std::string uuid, std::string name, int dimensionId)
{
    if (!onOwnerThread()) return {};
    players_.push_back(Slot<PlayerSnapshot>{});
    playerInventories_.emplace_back(kMaxInventorySlots);
    const std::uint32_t idx = static_cast<std::uint32_t>(players_.size() - 1);
    auto &slot = players_.back();
    slot.active = true;
    PlayerHandle handle{idx, slot.generation};
    slot.value = PlayerSnapshot{handle, std::move(uuid), std::move(name), dimensionId, 0.0, 64.0, 0.0, 1, true};
    return handle;
}

BridgeResult ModLifecycleHost::despawnPlayer(PlayerHandle handle)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= players_.size()) return BridgeResult::InvalidHandle;
    auto &slot = players_[handle.index];
    if (!slot.active || slot.generation != handle.generation) return BridgeResult::StaleHandle;
    slot.active = false;
    slot.value.online = false;
    ++slot.generation;
    playerInventories_[handle.index].clear();
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::readPlayer(PlayerHandle handle, PlayerSnapshot &out) const
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= players_.size()) return BridgeResult::InvalidHandle;
    const auto &slot = players_[handle.index];
    if (!slot.active || slot.generation != handle.generation) return BridgeResult::StaleHandle;
    out = slot.value;
    return BridgeResult::Ok;
}

WorldHandle ModLifecycleHost::registerWorld(std::string name, std::string dimensionName)
{
    if (!onOwnerThread()) return {};
    worlds_.push_back(Slot<WorldSnapshot>{});
    const std::uint32_t idx = static_cast<std::uint32_t>(worlds_.size() - 1);
    auto &slot = worlds_.back();
    slot.active = true;
    WorldHandle handle{idx, slot.generation};
    slot.value = WorldSnapshot{handle, std::move(name), std::move(dimensionName), 0, true};
    return handle;
}

BridgeResult ModLifecycleHost::unloadWorld(WorldHandle handle)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= worlds_.size()) return BridgeResult::InvalidHandle;
    auto &slot = worlds_[handle.index];
    if (!slot.active || slot.generation != handle.generation) return BridgeResult::StaleHandle;
    slot.active = false;
    slot.value.loaded = false;
    ++slot.generation;
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::readWorld(WorldHandle handle, WorldSnapshot &out) const
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= worlds_.size()) return BridgeResult::InvalidHandle;
    const auto &slot = worlds_[handle.index];
    if (!slot.active || slot.generation != handle.generation) return BridgeResult::StaleHandle;
    out = slot.value;
    return BridgeResult::Ok;
}

EntityHandle ModLifecycleHost::spawnEntity(std::string typeId, int dimensionId, double x, double y, double z)
{
    if (!onOwnerThread()) return {};
    entities_.push_back(Slot<EntitySnapshot>{});
    const std::uint32_t idx = static_cast<std::uint32_t>(entities_.size() - 1);
    auto &slot = entities_.back();
    slot.active = true;
    EntityHandle handle{idx, slot.generation};
    slot.value = EntitySnapshot{handle, std::move(typeId), dimensionId, x, y, z, true};
    return handle;
}

BridgeResult ModLifecycleHost::removeEntity(EntityHandle handle)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= entities_.size()) return BridgeResult::InvalidHandle;
    auto &slot = entities_[handle.index];
    if (!slot.active || slot.generation != handle.generation) return BridgeResult::StaleHandle;
    slot.active = false;
    slot.value.alive = false;
    ++slot.generation;
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::readEntity(EntityHandle handle, EntitySnapshot &out) const
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= entities_.size()) return BridgeResult::InvalidHandle;
    const auto &slot = entities_[handle.index];
    if (!slot.active || slot.generation != handle.generation) return BridgeResult::StaleHandle;
    out = slot.value;
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::setPlayerSlot(PlayerHandle handle, int slot, std::string itemId, int count, int maxStack)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= players_.size()) return BridgeResult::InvalidHandle;
    const auto &pslot = players_[handle.index];
    if (!pslot.active || pslot.generation != handle.generation) return BridgeResult::StaleHandle;
    if (slot < 0 || static_cast<std::size_t>(slot) >= playerInventories_[handle.index].size()
        || maxStack <= 0 || count < 0 || count > maxStack)
        return BridgeResult::OutOfBounds;
    playerInventories_[handle.index][static_cast<std::size_t>(slot)] =
        InventorySlot{slot, std::move(itemId), count, maxStack};
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::readPlayerSlot(PlayerHandle handle, int slot, InventorySlot &out) const
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (handle.isNull() || handle.index >= players_.size()) return BridgeResult::InvalidHandle;
    const auto &pslot = players_[handle.index];
    if (!pslot.active || pslot.generation != handle.generation) return BridgeResult::StaleHandle;
    if (slot < 0 || static_cast<std::size_t>(slot) >= playerInventories_[handle.index].size())
        return BridgeResult::OutOfBounds;
    out = playerInventories_[handle.index][static_cast<std::size_t>(slot)];
    return BridgeResult::Ok;
}

SubscriptionHandle ModLifecycleHost::subscribeJoin(HookPriority priority, std::function<void(PlayerJoinEventData &)> fn)
{
    if (!onOwnerThread() || phase_ != LifecyclePhase::Enabled || !fn) return {};
    const std::uint32_t id = nextSubId_++;
    joinSubs_.push_back({id, priority, std::move(fn)});
    std::stable_sort(joinSubs_.begin(), joinSubs_.end(), [](const auto &a, const auto &b) {
        return static_cast<int>(a.priority) < static_cast<int>(b.priority);
    });
    return SubscriptionHandle{id, 1};
}

SubscriptionHandle ModLifecycleHost::subscribeChat(HookPriority priority, std::function<void(PlayerChatEventData &)> fn)
{
    if (!onOwnerThread() || phase_ != LifecyclePhase::Enabled || !fn) return {};
    const std::uint32_t id = nextSubId_++;
    chatSubs_.push_back({id, priority, std::move(fn)});
    std::stable_sort(chatSubs_.begin(), chatSubs_.end(), [](const auto &a, const auto &b) {
        return static_cast<int>(a.priority) < static_cast<int>(b.priority);
    });
    return SubscriptionHandle{id, 1};
}

BridgeResult ModLifecycleHost::dispatchJoinEvent(PlayerJoinEventData &event)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Enabled) return BridgeResult::InvalidState;
    for (const auto &sub : joinSubs_)
        sub.callback(event);
    return BridgeResult::Ok;
}

BridgeResult ModLifecycleHost::dispatchChatEvent(PlayerChatEventData &event)
{
    if (!onOwnerThread()) return BridgeResult::WrongThread;
    if (phase_ != LifecyclePhase::Enabled) return BridgeResult::InvalidState;
    for (const auto &sub : chatSubs_)
        sub.callback(event);
    return BridgeResult::Ok;
}

} // namespace experimental_bridge
