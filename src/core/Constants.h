#pragma once
// Physical constants for the Jovian system (SI units).

namespace sj::env {

inline constexpr double kG0 = 9.80665;               // standard gravity, m/s^2 (g-load reference)
inline constexpr double kMuIo = 5.959916e12;          // Io GM, m^3/s^2
inline constexpr double kRIo = 1.8216e6;              // Io mean radius, m
inline constexpr double kMuJupiter = 1.26686534e17;   // Jupiter GM, m^3/s^2
inline constexpr double kRJupiter = 7.1492e7;         // Jupiter equatorial radius, m
inline constexpr double kRJupiterPolar = 6.6854e7;    // Jupiter polar radius, m
inline constexpr double kIoOrbitRadius = 4.217e8;     // Io semi-major axis, m
inline constexpr double kIoPeriod = 152853.5;         // Io orbital (and rotation) period, s
inline constexpr double kJupiterDay = 35730.0;        // Jupiter rotation period, s

} // namespace sj::env
