#pragma once
// The pilot's environment: radiation from Jupiter's magnetosphere and the pod's oxygen.
// Both are tracked and shown; neither harms the pilot yet (crew effects are a later milestone: design notes, 2026-12-29).

namespace sj {

class Ship;

// Oxygen: one pilot uses about 0.84 kg a day (NASA's planning figure). The pod carries three days' worth, enough for a
// trip between the moons; it's refilled at every spawn.
inline constexpr double kO2Use = 0.84 / 86400;     // kg/s
inline constexpr double kO2Reserve = 3 * 0.84;      // kg
inline constexpr double kO2Caution = 0.25, kO2Critical = 0.10;   // fractions of the reserve

// Radiation: the pod's walls, tanks and the pilot's suit stop about 99% of the dose outside (electrons mostly; the
// fraction of protons and ions that get through dominates what's left).
inline constexpr double kPodShielding = 0.01;
inline constexpr double kDoseCaution = 0.25, kDoseCritical = 1.0;   // Sv received: blood changes; radiation sickness

// Unshielded dose rate, Sv/s, at distance r (m) from Jupiter's centre. Log-interpolated from published estimates
// for the radiation belts (about 36 Sv a day at Io's orbit, 5.4 at Europa's, 0.08 at Ganymede's, 0.0001 at Callisto's).
double jovianDoseRate(double r);

// Advances the pilot's oxygen and radiation dose by dt, with the ship rJupiter metres from Jupiter's centre.
void stepLifeSupport(Ship& s, double dt, double rJupiter);

} // namespace sj
