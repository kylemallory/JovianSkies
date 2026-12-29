#pragma once
// Solids as signed distance fields: negative inside, positive outside, about a metre per metre near the surface.
//
// Fields are what lets shapes flow into each other: a union, cut or intersection can carry a blend radius (a fillet) or a
// chamfer. They also give exact surface normals, so a mesh with few triangles still shades as the smooth shape.

#include "core/Math.h"

#include <memory>
#include <vector>

namespace forge {

using sj::Vec3;
struct P2 { double x = 0, y = 0; };

// Affine map: a rotation, possibly mirrored, with one uniform scale.
struct Xf {
    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    Vec3 t;
    Vec3 map(const Vec3& p) const { return dir(p) + t; }
    Vec3 dir(const Vec3& p) const {
        return {m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z, m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z, m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z};
    }
    Xf operator*(const Xf& o) const;
    Xf inverse() const;
    double scale() const { return norm(Vec3{m[0][0], m[1][0], m[2][0]}); }
    double det() const;
    static Xf move(const Vec3& p) { Xf x; x.t = p; return x; }
    static Xf turn(const sj::Quat& q);
    static Xf size(double sx, double sy, double sz);
};

struct Box3 {
    Vec3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
    bool empty() const { return lo.x > hi.x; }
    void add(const Vec3& p);
    void add(const Box3& b) { if (!b.empty()) { add(b.lo); add(b.hi); } }
    Box3 grown(double r) const { Box3 b = *this; if (!empty()) { b.lo -= Vec3{r, r, r}; b.hi += Vec3{r, r, r}; } return b; }
    double distance(const Vec3& p) const;
};

struct Field {
    Box3 box;   // encloses the solid
    virtual ~Field() = default;
    virtual double d(const Vec3& p) const = 0;
    Vec3 gradient(const Vec3& p, double h = 2e-6) const;
};
using FieldP = std::shared_ptr<const Field>;

enum class Op { Add, Cut, Common };
struct Blend { double r = 0; bool chamfer = false; double facet = 0; };   // r: about the radius of the fillet left at a right-angled joint
double combine(Op op, Blend b, double a, double c);

// --- Shapes. All are centred on the origin; those with an axis run along Z, like the game's shape library ---
FieldP makeBox(const Vec3& size, double round, double chamfer);
FieldP makeEllipsoid(const Vec3& r);
FieldP makeCylinder(double r0, double r1, double length, double round, double chamfer);
FieldP makeCapsule(double r0, double r1, double length);
FieldP makeTorus(double R, double r);
FieldP makeHalfspace();   // solid below z = 0

// A closed outline in the XY plane, extruded along Z. taper: scale of the outline at +Z relative to -Z.
FieldP makeExtrude(const std::vector<P2>& outline, double depth, double round, double chamfer, double taper);
// A closed outline of (radius, z) turned about Z.
FieldP makeRevolve(const std::vector<P2>& outline);

// A cross-section keyed along a spline. Half sizes: x is `side` both ways, y is `front` (+) and `back` (-).
// corner < 0: a superellipse (power 2 is an ellipse, higher is squarer). Otherwise a rectangle with that corner radius.
struct Section {
    Vec3 at;
    double side = 0.01, front = 0.01, back = 0.01, power = 2, corner = -1, twist = 0;
};
// up: the direction (made square to the spine) that `front` faces. capStart/capEnd: rounding of the two ends.
FieldP makeSweep(const std::vector<Section>& keys, const Vec3& up, double capStart, double capEnd);

// The same sections joined by flat facets: each is a rectangle with its corners cut, as far as `power` or `corner` says. The
// ends are chamfered by capStart/capEnd.
FieldP makeFacetedSweep(const std::vector<Section>& keys, const Vec3& up, double capStart, double capEnd);
FieldP makeFacetedCapsule(double r0, double r1, double length);
FieldP makeFacetedEllipsoid(const Vec3& r);

// --- Combinations and modifiers ---
FieldP mixed(FieldP a, FieldP b, double t);           // a at t = 0, b at 1, and forms between
FieldP transformed(FieldP f, const Xf& x);
FieldP combined(FieldP a, FieldP b, Op op, Blend blend);
FieldP offset(FieldP f, double r);                    // r > 0 grows and rounds convex edges
FieldP shell(FieldP f, double thickness);             // hollow, wall inside the surface
FieldP groove(FieldP f, FieldP cutter, double width, double depth);   // a panel line where the cutter's surface meets f
FieldP raised(FieldP f, FieldP region, double height, double soft);   // f's surface moved out (or in) inside a region

// Outline helper: points with optional corner radii (tessellated), or a smooth closed curve through them.
struct OutlinePoint { P2 p; double r = 0; };
// arcDeg, spanSteps: how finely round corners and smooth spans are divided (coarse for surfaces meshed directly).
std::vector<P2> outline(const std::vector<OutlinePoint>& pts, bool smooth, bool closed = true, double arcDeg = 7.5, int spanSteps = 14);

} // namespace forge
