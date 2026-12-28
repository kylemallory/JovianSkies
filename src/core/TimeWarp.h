#pragma once
// Time warp eases between rates instead of jumping: a steady pace on a log scale (one factor of 10 every
// kWarpDecadeSeconds of real time, up or down), so 1x -> 1000x takes ~7.5 s and the view never lurches.
// Easing down covers game time (from 1000x, ~800 game-seconds at this pace), so ahead of an event that must run at 1x
// (a turn onto a burn) the warp is capped by how fast it could still ease down in time: warpCeiling().

#include <algorithm>
#include <cmath>

namespace sj {

inline constexpr double kWarpDecadeSeconds = 2.5;   // real s per factor of 10

// Move `current` toward `target` by at most one log-scale step for `dtReal` real seconds.
inline double warpStep(double current, double target, double dtReal) {
    current = std::max(1.0, current);
    target = std::max(1.0, target);
    const double step = std::log(10.0) / kWarpDecadeSeconds * std::max(0.0, dtReal);   // ln(rate) per real second
    const double lc = std::log(current), lt = std::log(target);
    if (std::fabs(lt - lc) <= step) return target;   // arrived (exactly)
    return std::exp(lt > lc ? lc + step : lc - step);
}

// The highest warp from which easing down at the steady pace still reaches 1x within `gameSeconds` of game time.
// Easing from W, the rate falls as W e^(-kt); the game time it covers on the way to 1x is (W - 1) / k.
inline double warpCeiling(double gameSeconds) {
    const double k = std::log(10.0) / kWarpDecadeSeconds;
    return 1.0 + k * std::max(0.0, gameSeconds);
}

} // namespace sj
