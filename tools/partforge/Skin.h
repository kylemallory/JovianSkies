#pragma once
// Surfaces meshed directly, in regular rings: the tidy way to make round and tube-like shapes with very few triangles.
// They don't blend with anything (that's what bodies are for).

#include "Mesher.h"

namespace forge {

// A profile of (radius, z) turned about Z. Open profiles run with the outside on their right (upward = facing out).
std::vector<Mesh::Tri> turnSurface(std::vector<P2> profile, bool closed, int sides, bool flat, double creaseDeg);

// Sections along a spline, as makeSweep. steps: rings per span between keys. cap0/cap1: rounding of the ends.
// crease: rings where the surface turns more sharply than this shade as edges.
std::vector<Mesh::Tri> loftSurface(const std::vector<Section>& keys, const Vec3& up, int sides, int steps, double cap0, double cap1, bool open0, bool open1, double creaseDeg, bool flat = false);   // flat: every side shaded flat, as on a beam

// Exposed by the sweep so both agree on the curve
struct SpinePoint { Vec3 p, X, Y, T; double side, front, back, power, corner; };
SpinePoint spineAt(const std::vector<Section>& keys, const Vec3& up, double u);

} // namespace forge
