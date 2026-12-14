#pragma once

#include <array>

namespace telemetry {
inline constexpr int defaultIntervalMs = 250;
inline constexpr int minimizedIntervalMs = 1000;
inline constexpr std::array intervalsMs{50, 100, 250, 500, 1000, 2000, 5000};

constexpr int supportedInterval(int requested)
{
    for (const auto interval : intervalsMs)
        if (requested == interval) return interval;
    return defaultIntervalMs;
}
}
