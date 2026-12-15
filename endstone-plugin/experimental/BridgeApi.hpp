#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace experimental_bridge {

// Explicit C-style error boundary so C++ exceptions never propagate across plugin ABI boundaries.
enum class BridgeResult : std::int32_t {
    Ok = 0,
    InvalidState = 1,
    WrongThread = 2,
    InvalidHandle = 3,
    StaleHandle = 4,
    OutOfBounds = 5,
    Conflict = 6,
    UnsupportedVersion = 7,
    LimitExceeded = 8,
};

constexpr std::string_view resultMessage(BridgeResult code) noexcept
{
    switch (code) {
    case BridgeResult::Ok: return "ok";
    case BridgeResult::InvalidState: return "invalid lifecycle state";
    case BridgeResult::WrongThread: return "owner thread required";
    case BridgeResult::InvalidHandle: return "invalid handle";
    case BridgeResult::StaleHandle: return "stale generation handle";
    case BridgeResult::OutOfBounds: return "out of bounds";
    case BridgeResult::Conflict: return "conflict";
    case BridgeResult::UnsupportedVersion: return "unsupported runtime version";
    case BridgeResult::LimitExceeded: return "limit exceeded";
    }
    return "unknown";
}

// Non-owning generational handle; storage remains owned inside the host runtime allocator.
template <typename Tag>
struct OpaqueHandle {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    bool isNull() const noexcept { return generation == 0; }
    friend bool operator==(const OpaqueHandle &, const OpaqueHandle &) = default;
};

struct PlayerTag {};
struct WorldTag {};
struct EntityTag {};
struct SubscriptionTag {};

using PlayerHandle = OpaqueHandle<PlayerTag>;
using WorldHandle = OpaqueHandle<WorldTag>;
using EntityHandle = OpaqueHandle<EntityTag>;
using SubscriptionHandle = OpaqueHandle<SubscriptionTag>;

enum class LifecyclePhase {
    Unloaded,
    Loaded,
    Enabled,
    Disabled,
};

enum class LogSeverity {
    Info,
    Warning,
    Error,
};

enum class HookPriority {
    Highest = 0,
    High = 1,
    Normal = 2,
    Low = 3,
    Monitor = 4,
};

} // namespace experimental_bridge
