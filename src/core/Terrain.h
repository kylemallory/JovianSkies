#pragma once
// Procedural terrain for the Galilean moons: a deterministic height field (metres above the mean
// radius) from seeded gradient noise and crater fields, with a character per moon. Physics
// (collisions, altitude above ground) and rendering use the same function, so every machine with the
// same build and seed agrees where the ground is.
//
// Directions are unit vectors in the moon's body-fixed frame (World::toBodyFrame).

#include "core/Math.h"

#include <cstdint>

namespace sj::terrain {

// Height above the body's mean radius, m. Jupiter has none (returns 0).
double height(int body, const Vec3& dirBody, uint32_t seed);

// Close-up surface colour, as a multiplier on the body's global map (mean ~1): Europa's ice and
// reddish-brown ridges, Ganymede's bright and dark terrain, Callisto's dark ground and bright rims.
// Follows the same features as height(), so colour and relief line up.
Vec3 albedo(int body, const Vec3& dirBody, uint32_t seed);

// The largest |height| a body's terrain can reach (bounds for culling and collision checks), m.
double maxRelief(int body);

// Gradient noise in [-1, 1], continuous, deterministic (exposed for tests and shading).
double noise(const Vec3& p, uint32_t seed);

} // namespace sj::terrain
