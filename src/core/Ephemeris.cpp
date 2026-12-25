#include "core/Ephemeris.h"

#include "core/Bodies.h"
#include "core/Constants.h"

#include <cmath>

namespace sj::ephem {

double julianDate(int y, int m, int d, double hourUT) {
    if (m <= 2) { y -= 1; m += 12; }
    const int A = y / 100, B = 2 - A + A / 4;
    return std::floor(365.25 * (y + 4716)) + std::floor(30.6001 * (m + 1)) + d + B - 1524.5 + hourUT / 24.0;
}

Vec3 jupiterHeliocentric(double jd) {
    const double T = (jd - kJ2000) / 36525.0;   // Julian centuries from J2000
    const double a = 5.20288700 + 0.00011607 * T;
    const double e = 0.04838624 - 0.00013253 * T;
    const double I = (1.30439695 - 0.00183714 * T) * kDeg;
    const double L = 34.39644051 + 3034.74612775 * T;      // mean longitude, deg
    const double peri = 14.72847983 + 0.21252668 * T;      // longitude of perihelion, deg
    const double node = 100.47390909 + 0.20469106 * T;     // longitude of the ascending node, deg
    const double M = std::remainder((L - peri) * kDeg, 2 * kPi);
    const double w = (peri - node) * kDeg, O = node * kDeg;
    double E = M;
    for (int i = 0; i < 12; ++i) E -= (E - e * std::sin(E) - M) / (1 - e * std::cos(E));
    const double xp = a * (std::cos(E) - e), yp = a * std::sqrt(1 - e * e) * std::sin(E);
    const double cw = std::cos(w), sw = std::sin(w), cO = std::cos(O), sO = std::sin(O), cI = std::cos(I), sI = std::sin(I);
    const Vec3 au{(cw * cO - sw * sO * cI) * xp + (-sw * cO - cw * sO * cI) * yp,
                  (cw * sO + sw * cO * cI) * xp + (-sw * sO + cw * cO * cI) * yp,
                  (sw * sI) * xp + (cw * sI) * yp};
    return au * kAU;
}

double moonLongitude(int b, double d) {
    const BodyInfo& m = kBodyInfo[b];
    return std::remainder((m.lon0Deg + std::fmod(m.rateDegDay * d, 360.0)) * kDeg, 2 * kPi);
}

Vec3 moonJovicentric(int b, double d) {
    if (b == kJupiter) return {};
    const double l = moonLongitude(b, d);
    return Vec3{std::cos(l), std::sin(l), 0} * kBodyInfo[b].orbitRadius;
}

double ioLongitude(double jd) { return moonLongitude(kIo, jd - kMoonEpochJD); }
Vec3 ioJovicentric(double jd) { return moonJovicentric(kIo, jd - kMoonEpochJD); }

double jupiterRotation(double jd) {
    return std::remainder((284.95 + 870.5360000 * (jd - kJ2000)) * kDeg, 2 * kPi);
}

Vec3 eclipticToEquatorial(const Vec3& e) {
    const double c = std::cos(kObliquity), s = std::sin(kObliquity);
    return {e.x, c * e.y - s * e.z, s * e.y + c * e.z};
}

Vec3 equatorialToEcliptic(const Vec3& q) {
    const double c = std::cos(kObliquity), s = std::sin(kObliquity);
    return {q.x, c * q.y + s * q.z, -s * q.y + c * q.z};
}

} // namespace sj::ephem
