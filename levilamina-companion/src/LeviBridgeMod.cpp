// Native LeviLamina Companion Mod entrypoint built when LEVILAMINA_SDK_DIR is supplied.
// Targets verified LeviLamina 26.60.14 (BDS 1.26.60.6) without ABI assumptions across BDS releases.

#include "LeviBridgeTransport.hpp"

#include <chrono>
#include <memory>

#if defined(LEVILAMINA_SDK_PRESENT)
#include <ll/api/event/EventBus.h>
#include <ll/api/event/player/PlayerJoinEvent.h>
#include <ll/api/event/player/PlayerLeaveEvent.h>
#include <ll/api/event/server/ServerStoppingEvent.h>
#include <ll/api/mod/NativeMod.h>
#include <ll/api/mod/RegisterHelper.h>
#include <mc/server/ServerLevel.h>
#include <mc/world/level/Level.h>
#endif

namespace levi_bridge {

class CompanionMod {
public:
    bool load()
    {
        auto cfg = LaunchConfig::fromEnvironment();
        if (!cfg) return true; // Allows server launch outside paired Manager cleanly.
        server_ = std::make_unique<LeviBridgeServer>(std::move(*cfg));
        return true;
    }

    bool enable()
    {
        if (!server_) return true;
        TickMeasurement initial{};
        initial.timeUtcMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        server_->publishTick(initial);
        return true;
    }

    bool disable()
    {
        server_.reset();
        return true;
    }

private:
    std::unique_ptr<LeviBridgeServer> server_;
};

} // namespace levi_bridge
