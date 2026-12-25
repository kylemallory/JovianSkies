#pragma once
// Low-precision ephemeris for the Sun-Jupiter-Io geometry.
//
// Jupiter: Keplerian elements and rates from JPL (Standish, "Approximate Positions of the Planets",
// table 1, valid 1800-2050), heliocentric, ecliptic and equinox of J2000. Accurate to well under a
// degree, which is all a sun direction and a sky orientation need.
// Io: mean longitude from Meeus, "Astronomical Algorithms" ch. 44 (circular orbit, period 1.769 d).
//
// World frame: Io-centred; Io's orbit (Jupiter's equator, taken to lie in the ecliptic) is the XZ plane
// and +Y is ecliptic north. ecliptic (x, y, z) -> world (x, z, -y), so orbits run counterclockwise seen from +Y.

#include "core/Math.h"

namespace sj::ephem {

inline constexpr double kAU = 1.495978707e11;            // m
inline constexpr double kJ2000 = 2451545.0;              // Julian date of J2000.0
inline constexpr double kObliquity = 23.43928 * kDeg;    // ecliptic vs. celestial equator (J2000)
inline constexpr double kSunRadius = 6.957e8;            // m
// Game epoch: 2026-12-25 15:00 UT. Jupiter is near half phase seen from Io, and Io is in sunlight.
inline constexpr double kGameEpoch = 2461400.125;

double julianDate(int year, int month, int day, double hourUT);
Vec3 jupiterHeliocentric(double jd);    // ecliptic J2000, m
// Moons take days since the moon epoch (JD 2443000.5), not a Julian date: a JD near 2.46e6 only
// resolves ~47 us in a double, which would make moons (and their surfaces) jitter by up to a metre.
inline constexpr double kMoonEpochJD = 2443000.5;
double moonLongitude(int body, double daysSinceMoonEpoch);   // mean longitude about Jupiter, rad (core/Bodies.h)
Vec3 moonJovicentric(int body, double daysSinceMoonEpoch);   // relative to Jupiter, ecliptic, m (orbit in the ecliptic plane)
double ioLongitude(double jd);          // Io's mean longitude about Jupiter, rad (from a JD; coarse)
Vec3 ioJovicentric(double jd);          // Io relative to Jupiter, ecliptic, m (from a JD; coarse)
double jupiterRotation(double jd);      // Jupiter's prime meridian angle (IAU System III), rad

inline Vec3 eclipticToWorld(const Vec3& e) { return {e.x, e.z, -e.y}; }
inline Vec3 worldToEcliptic(const Vec3& w) { return {w.x, -w.z, w.y}; }
// Celestial (equatorial J2000) <-> ecliptic: a rotation about the shared x axis (the vernal equinox).
Vec3 eclipticToEquatorial(const Vec3& e);
Vec3 equatorialToEcliptic(const Vec3& q);

} // namespace sj::ephem
