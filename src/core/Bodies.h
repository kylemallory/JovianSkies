#pragma once
// Jupiter and the Galilean moons: physical data and orbits (moons on circular orbits in Jupiter's
// equatorial plane, mean longitudes from Meeus, "Astronomical Algorithms" ch. 44).

#include <cmath>

namespace sj {

enum Body : int { kJupiter = 0, kIo = 1, kEuropa = 2, kGanymede = 3, kCallisto = 4, kBodyCount = 5 };

struct BodyInfo {
    const char* name;
    double mu;            // GM, m^3/s^2
    double radius;        // equatorial, m
    double polarRadius;   // m
    double orbitRadius;   // about Jupiter, m (0 for Jupiter)
    double lon0Deg;       // mean longitude at JD 2443000.5, deg
    double rateDegDay;    // mean motion, deg/day
    double albedo;        // geometric albedo
};

inline constexpr BodyInfo kBodyInfo[kBodyCount] = {
    {"Jupiter", 1.26686534e17, 7.1492e7, 6.6854e7, 0, 0, 0, 0.52},
    {"Io", 5.959916e12, 1.8216e6, 1.8216e6, 4.217e8, 106.07719, 203.488955790, 0.63},
    {"Europa", 3.202739e12, 1.5608e6, 1.5608e6, 6.711e8, 175.73161, 101.374724735, 0.67},
    {"Ganymede", 9.887834e12, 2.6341e6, 2.6341e6, 1.0704e9, 120.55883, 50.317609207, 0.43},
    {"Callisto", 7.179289e12, 2.4103e6, 2.4103e6, 1.8827e9, 84.44459, 21.571071177, 0.22},
};

// Sphere of influence about Jupiter: a (m/M)^(2/5). Io ~7,800 km, Europa ~9,700, Ganymede ~24,300,
// Callisto ~37,700. Inside it, the moon is the body that matters for orbits and altitude.
inline double soiRadius(int b) {
    if (b == kJupiter) return INFINITY;
    return kBodyInfo[b].orbitRadius * std::pow(kBodyInfo[b].mu / kBodyInfo[kJupiter].mu, 0.4);
}

// Shooter ids for crashing into a body (never a kill): Io -2, Jupiter -3, Europa -4, Ganymede -5, Callisto -6.
inline int bodyShooterId(int b) { return b == kIo ? -2 : b == kJupiter ? -3 : -2 - b; }
inline int bodyOfShooter(int id) { return id == -2 ? kIo : id == -3 ? kJupiter : (id <= -4 && id >= -6) ? -2 - id : -1; }

} // namespace sj
