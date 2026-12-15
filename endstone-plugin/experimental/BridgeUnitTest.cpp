#include "BridgeRuntime.hpp"

#include <cstdio>
#include <future>
#include <vector>

namespace {
using namespace experimental_bridge;

int failBridge(const char *msg)
{
    std::fprintf(stderr, "BridgeUnitTest FAILED: %s\n", msg);
    return 1;
}
} // namespace

int main()
{
    // 1. Repeated lifecycle cycles + config + command + scheduler cleanup
    ModLifecycleHost host("experimental_c3_c4_fixture", "1.26.70.3");
    if (host.enable() != BridgeResult::InvalidState)
        return failBridge("enable succeeded before load");

    for (int cycle = 0; cycle < 3; ++cycle) {
        if (host.load({{"mode", "research"}}) != BridgeResult::Ok || host.phase() != LifecyclePhase::Loaded)
            return failBridge("load cycle failed");
        if (host.enable() != BridgeResult::Ok || host.phase() != LifecyclePhase::Enabled)
            return failBridge("enable cycle failed");
        if (host.configValue("mode") != "research")
            return failBridge("config value lost");
        if (host.registerCommand("ping", [](const CommandInvocation &inv, std::string &reply) {
                reply = "pong:" + inv.senderName;
                return true;
            }) != BridgeResult::Ok)
            return failBridge("command register failed");
        std::string cmdOut;
        if (host.dispatchCommand({"ping", "Console", true, {}}, &cmdOut) != BridgeResult::Ok || cmdOut != "pong:Console")
            return failBridge("command dispatch failed");
        int ran = 0;
        if (host.scheduleTask([&ran] { ++ran; }) != BridgeResult::Ok)
            return failBridge("scheduleTask failed");
        if (host.runPendingTasks() != 1 || ran != 1 || host.pendingTaskCount() != 0)
            return failBridge("runPendingTasks failed");
        if (host.scheduleTask([] {}) != BridgeResult::Ok || host.disable() != BridgeResult::Ok
            || host.pendingTaskCount() != 0 || host.activeSubscriptions() != 0)
            return failBridge("disable did not clear pending tasks or subscriptions");
        if (host.unload() != BridgeResult::Ok || host.phase() != LifecyclePhase::Unloaded)
            return failBridge("unload failed");
    }

    // 2. Generation-checked C4 wrappers (Player, World, Entity, Inventory bounds)
    if (host.load() != BridgeResult::Ok || host.enable() != BridgeResult::Ok)
        return failBridge("reload after cycles failed");

    const auto player = host.registerPlayer("00000000-0000-4000-8000-000000000001", "Alex", 0);
    const auto world = host.registerWorld("Bedrock level", "Overworld");
    const auto mob = host.spawnEntity("minecraft:zombie", 0, 10.5, 64.0, -3.25);

    PlayerSnapshot pSnap;
    WorldSnapshot wSnap;
    EntitySnapshot eSnap;
    if (host.readPlayer(player, pSnap) != BridgeResult::Ok || pSnap.name != "Alex"
        || host.readWorld(world, wSnap) != BridgeResult::Ok || wSnap.name != "Bedrock level"
        || host.readEntity(mob, eSnap) != BridgeResult::Ok || eSnap.typeId != "minecraft:zombie")
        return failBridge("C4 wrapper snapshot reads failed");

    if (host.setPlayerSlot(player, 0, "minecraft:emerald", 16, 64) != BridgeResult::Ok)
        return failBridge("valid inventory write failed");
    if (host.setPlayerSlot(player, -1, "minecraft:emerald", 1, 64) != BridgeResult::OutOfBounds
        || host.setPlayerSlot(player, 0, "minecraft:emerald", 65, 64) != BridgeResult::OutOfBounds)
        return failBridge("out-of-bounds inventory write accepted");
    InventorySlot slotOut;
    if (host.readPlayerSlot(player, 0, slotOut) != BridgeResult::Ok || slotOut.itemId != "minecraft:emerald" || slotOut.count != 16)
        return failBridge("inventory read mismatch");

    // Despawn/remove & confirm stale handle rejection (prevents dangling pointer semantics)
    if (host.despawnPlayer(player) != BridgeResult::Ok
        || host.readPlayer(player, pSnap) != BridgeResult::StaleHandle
        || host.unloadWorld(world) != BridgeResult::Ok
        || host.readWorld(world, wSnap) != BridgeResult::StaleHandle
        || host.removeEntity(mob) != BridgeResult::Ok
        || host.readEntity(mob, eSnap) != BridgeResult::StaleHandle)
        return failBridge("stale generation handles were not rejected");

    // 3. Priority-ordered C4 event bus + cancellation
    std::vector<int> callOrder;
    host.subscribeChat(HookPriority::Low, [&callOrder](PlayerChatEventData &ev) {
        callOrder.push_back(3);
        if (!ev.cancelled) callOrder.push_back(99);
    });
    host.subscribeChat(HookPriority::Highest, [&callOrder](PlayerChatEventData &ev) {
        callOrder.push_back(1);
        ev.cancelled = true;
    });
    host.subscribeChat(HookPriority::Normal, [&callOrder](PlayerChatEventData &) {
        callOrder.push_back(2);
    });
    PlayerChatEventData chatEv{player, "hello", false};
    if (host.dispatchChatEvent(chatEv) != BridgeResult::Ok || !chatEv.cancelled
        || callOrder != std::vector<int>{1, 2, 3})
        return failBridge("event priority ordering or cancellation failed");

    // 4. Owner-thread affinity enforcement
    const auto workerRes = std::async(std::launch::async, [&host] {
        return host.scheduleTask([] {});
    }).get();
    if (workerRes != BridgeResult::WrongThread)
        return failBridge("off-thread call was not rejected with WrongThread");

    // 5. HookCoordinator version mismatch & exclusive conflict isolation
    std::string hookReason;
    if (host.hooks().registerHook({"bad_mod", "Level::tick", "1.26.60.6", HookPriority::Normal, true}, &hookReason)
        != BridgeResult::UnsupportedVersion)
        return failBridge("HookCoordinator accepted mismatched BDS version");
    if (host.hooks().registerHook({"experimental_c3_c4_fixture", "Level::tick", "1.26.70.3", HookPriority::Normal, true}, &hookReason)
        != BridgeResult::Ok)
        return failBridge("HookCoordinator rejected valid exclusive hook");
    if (host.hooks().registerHook({"conflicting_mod", "Level::tick", "1.26.70.3", HookPriority::Low, false}, &hookReason)
        != BridgeResult::Conflict)
        return failBridge("HookCoordinator failed to detect exclusive symbol collision");
    if (host.disable() != BridgeResult::Ok || host.hooks().totalHooks() != 0)
        return failBridge("disable failed to release mod hooks");

    std::fprintf(stderr, "BridgeUnitTest PASSED (C3/C4 lifecycle, generation handles, events, bounds, threads & hook safety verified).\n");
    return 0;
}
