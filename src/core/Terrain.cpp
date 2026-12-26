#include "core/Terrain.h"

#include "core/Bodies.h"

#include <algorithm>
#include <cmath>

namespace sj::terrain {

namespace {

inline uint32_t hash(int32_t x, int32_t y, int32_t z, uint32_t seed) {
    uint32_t h = seed ^ 0x9E3779B9u;
    h ^= uint32_t(x) * 0x85EBCA6Bu; h = (h << 13) | (h >> 19); h *= 5;
    h ^= uint32_t(y) * 0xC2B2AE35u; h = (h << 13) | (h >> 19); h *= 5;
    h ^= uint32_t(z) * 0x27D4EB2Fu; h = (h << 13) | (h >> 19); h *= 5;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return h;
}
inline double unit(uint32_t h) { return (h >> 8) * (1.0 / 16777216.0); }   // [0, 1)

inline double fade(double t) { return t * t * t * (t * (t * 6 - 15) + 10); }

// 12 gradient directions (edges of a cube), as in improved Perlin noise.
inline double grad(uint32_t h, double x, double y, double z) {
    switch (h % 12) {
    case 0: return x + y; case 1: return -x + y; case 2: return x - y; case 3: return -x - y;
    case 4: return x + z; case 5: return -x + z; case 6: return x - z; case 7: return -x - z;
    case 8: return y + z; case 9: return -y + z; case 10: return y - z; default: return -y - z;
    }
}

double fbm(const Vec3& p, int octaves, uint32_t seed, double gain = 0.5) {
    double sum = 0, amp = 1, norm = 0;
    Vec3 q = p;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * noise(q, seed + uint32_t(i) * 1013);
        norm += amp;
        amp *= gain;
        q = q * 2.03;
    }
    return sum / norm;
}

double ridged(const Vec3& p, int octaves, uint32_t seed) {   // sharp crests, in [0, 1]
    double sum = 0, amp = 1, norm = 0;
    Vec3 q = p;
    for (int i = 0; i < octaves; ++i) {
        const double n = 1.0 - std::fabs(noise(q, seed + uint32_t(i) * 7919));
        sum += amp * n * n;
        norm += amp;
        amp *= 0.5;
        q = q * 2.07;
    }
    return sum / norm;
}

// Craters on a jittered 3D grid of cell size `cell` (m): each cell may hold one, with a random
// radius; a bowl below the surroundings and a raised rim. Returns metres.
double craters(const Vec3& p, double cell, double chance, double depthRatio, uint32_t seed) {
    const Vec3 q = p / cell;
    const int cx = int(std::floor(q.x)), cy = int(std::floor(q.y)), cz = int(std::floor(q.z));
    double h = 0;
    for (int dz = -1; dz <= 1; ++dz)
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const uint32_t k = hash(cx + dx, cy + dy, cz + dz, seed);
                if (unit(k) > chance) continue;
                const Vec3 c{cx + dx + unit(hash(k, 1, 0, seed)), cy + dy + unit(hash(k, 2, 0, seed)), cz + dz + unit(hash(k, 3, 0, seed))};
                const double r = 0.12 + 0.33 * unit(hash(k, 4, 0, seed));   // in cells
                const double d = norm(q - c) / r;
                if (d > 1.6) continue;
                const double depth = depthRatio * r * cell * 2;
                if (d < 1) h += -depth * (1 - d * d) * 0.85 + depth * 0.15;                 // bowl
                else h += depth * 0.15 * std::exp(-((d - 1) * (d - 1)) / 0.06);            // rim and ejecta
            }
    return h;
}

// Flat-floored volcanic depressions (Io's paterae).
double paterae(const Vec3& p, double cell, double chance, double depth, uint32_t seed) {
    const Vec3 q = p / cell;
    const int cx = int(std::floor(q.x)), cy = int(std::floor(q.y)), cz = int(std::floor(q.z));
    double h = 0;
    for (int dz = -1; dz <= 1; ++dz)
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const uint32_t k = hash(cx + dx, cy + dy, cz + dz, seed ^ 0x51ED27u);
                if (unit(k) > chance) continue;
                const Vec3 c{cx + dx + unit(hash(k, 5, 0, seed)), cy + dy + unit(hash(k, 6, 0, seed)), cz + dz + unit(hash(k, 7, 0, seed))};
                const double r = 0.15 + 0.3 * unit(hash(k, 8, 0, seed));
                const double d = norm(q - c) / r;
                if (d < 1.15) h -= depth * (1.0 - std::clamp((d - 0.85) / 0.3, 0.0, 1.0));   // steep walls
            }
    return h;
}

inline double smoothstep(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }

} // namespace

double noise(const Vec3& p, uint32_t seed) {
    const int xi = int(std::floor(p.x)), yi = int(std::floor(p.y)), zi = int(std::floor(p.z));
    const double x = p.x - xi, y = p.y - yi, z = p.z - zi;
    const double u = fade(x), v = fade(y), w = fade(z);
    auto g = [&](int dx, int dy, int dz) { return grad(hash(xi + dx, yi + dy, zi + dz, seed), x - dx, y - dy, z - dz); };
    const double x00 = g(0, 0, 0) + u * (g(1, 0, 0) - g(0, 0, 0)), x10 = g(0, 1, 0) + u * (g(1, 1, 0) - g(0, 1, 0));
    const double x01 = g(0, 0, 1) + u * (g(1, 0, 1) - g(0, 0, 1)), x11 = g(0, 1, 1) + u * (g(1, 1, 1) - g(0, 1, 1));
    const double y0 = x00 + v * (x10 - x00), y1 = x01 + v * (x11 - x01);
    return std::clamp((y0 + w * (y1 - y0)) * 0.97, -1.0, 1.0);
}

double maxRelief(int body) {
    switch (body) {
    case kIo: return 9000;
    case kEuropa: return 1500;
    case kGanymede: return 4000;
    case kCallisto: return 5000;
    default: return 0;
    }
}

double height(int body, const Vec3& dir, uint32_t seed0) {
    if (body == kJupiter || body < 0 || body >= kBodyCount) return 0;
    const uint32_t seed = hash(body, 0, 0, seed0);
    const Vec3 p = dir * kBodyInfo[body].radius;   // metres on the sphere
    switch (body) {
    case kIo: {   // volcanic plains; rare, tall, blocky mountains; paterae. No impact craters (resurfaced).
        double h = 450 * fbm(p / 180e3, 9, seed);
        const double mask = smoothstep(0.35, 0.65, fbm(p / 900e3, 3, seed + 11));
        h += mask * 7000 * std::pow(ridged(p / 140e3, 6, seed + 12), 2.0);
        h += paterae(p, 110e3, 0.35, 450, seed + 13);
        h += 60 * fbm(p / 4e3, 5, seed + 14);    // small-scale roughness
        return h;
    }
    case kEuropa: {   // young ice: flat, criss-crossed by double ridges; chaos terrain; very few craters
        double h = 140 * fbm(p / 120e3, 7, seed);
        const double r1 = ridged(p / 55e3, 4, seed + 21), r2 = ridged(p / 23e3, 4, seed + 22);
        h += 260 * std::pow(r1, 6) + 140 * std::pow(r2, 6);
        h += 90 * smoothstep(0.5, 0.8, fbm(p / 300e3, 3, seed + 23)) * fbm(p / 6e3, 4, seed + 24);
        h += craters(p, 220e3, 0.04, 0.03, seed + 25);
        h += 15 * fbm(p / 1.5e3, 4, seed + 26);
        return h;
    }
    case kGanymede: {   // dark cratered terrain and bright grooved terrain
        const double bright = smoothstep(-0.1, 0.25, fbm(p / 700e3, 4, seed));
        double h = 400 * fbm(p / 150e3, 7, seed + 31);
        h += bright * 350 * std::pow(ridged(p / 18e3, 3, seed + 32), 3);                    // grooves
        h += (1 - 0.6 * bright) * (craters(p, 120e3, 0.35, 0.06, seed + 33) + craters(p, 30e3, 0.4, 0.07, seed + 34) +
                                   craters(p, 7e3, 0.45, 0.08, seed + 35));
        h += 25 * fbm(p / 2e3, 4, seed + 36);
        return h;
    }
    case kCallisto: {   // the most heavily cratered surface in the Solar System
        double h = 300 * fbm(p / 200e3, 6, seed);
        h += craters(p, 160e3, 0.5, 0.05, seed + 41) + craters(p, 40e3, 0.6, 0.06, seed + 42) +
             craters(p, 10e3, 0.65, 0.07, seed + 43) + craters(p, 2.5e3, 0.7, 0.08, seed + 44);
        h += 20 * fbm(p / 1e3, 4, seed + 45);
        return h;
    }
    default: return 0;
    }
}

Vec3 albedo(int body, const Vec3& dir, uint32_t seed0) {
    if (body == kJupiter || body == kIo || body < 0 || body >= kBodyCount) return {1, 1, 1};
    const uint32_t seed = hash(body, 0, 0, seed0);
    const Vec3 p = dir * kBodyInfo[body].radius;
    auto mix = [](const Vec3& a, const Vec3& b, double t) { return a + (b - a) * std::clamp(t, 0.0, 1.0); };
    switch (body) {
    case kEuropa: {   // white-blue ice; double ridges stained reddish-brown (salts); mottled chaos regions
        const double r1 = ridged(p / 55e3, 4, seed + 21), r2 = ridged(p / 23e3, 4, seed + 22);
        const double lin = std::max(std::pow(r1, 6), 0.7 * std::pow(r2, 6));
        const double chaos = smoothstep(0.5, 0.8, fbm(p / 300e3, 3, seed + 23));
        Vec3 c = {1.04, 1.06, 1.12};
        c = mix(c, {0.72, 0.52, 0.38}, smoothstep(0.25, 0.7, lin) * 0.85);
        c = mix(c, {0.80, 0.66, 0.55}, chaos * (0.5 + 0.5 * fbm(p / 6e3, 3, seed + 24)));
        return c * (0.94 + 0.06 * fbm(p / 2e3, 3, seed + 27));
    }
    case kGanymede: {   // bright grooved terrain against dark, older cratered terrain
        const double bright = smoothstep(-0.1, 0.25, fbm(p / 700e3, 4, seed));
        const double groove = std::pow(ridged(p / 18e3, 3, seed + 32), 3);
        Vec3 c = mix(Vec3{0.62, 0.58, 0.54}, Vec3{1.22, 1.20, 1.18}, bright);
        c = c * (1.0 + 0.15 * bright * (groove - 0.3));
        const double rim = craters(p, 30e3, 0.4, 0.07, seed + 34) + craters(p, 7e3, 0.45, 0.08, seed + 35);
        c = c * std::clamp(1.0 + rim / 1500.0, 0.75, 1.5);   // fresh crater rims and ejecta are bright ice
        return c;
    }
    case kCallisto: {   // dark lag deposit; bright ice on crater rims and fresh ejecta
        const double rim = craters(p, 40e3, 0.6, 0.06, seed + 42) + craters(p, 10e3, 0.65, 0.07, seed + 43) +
                           craters(p, 2.5e3, 0.7, 0.08, seed + 44);
        Vec3 c = Vec3{0.82, 0.78, 0.74} * (0.9 + 0.1 * fbm(p / 20e3, 4, seed + 46));
        c = c * std::clamp(1.0 + rim / 600.0, 0.7, 2.2);
        return c;
    }
    default: return {1, 1, 1};
    }
}

} // namespace sj::terrain
