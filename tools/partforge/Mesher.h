#pragma once
// Field -> low-poly mesh: dual contouring (keeps sharp edges sharp), then edge collapse down to a surface tolerance that
// is measured against the field itself, then normals from the field.

#include "Field.h"

#include <array>
#include <memory>
#include <vector>

namespace forge {

struct Paint { FieldP region; int material = 0; };   // the surface inside `region` gets `material` (1, 2, ...; 0 is the body's)

struct MeshOptions {
    double detail = 0;       // grid cell, metres: the smallest feature kept. 0: from the size
    double tolerance = 0;    // how far the triangles may stray from the true surface, metres. 0: from the size
    double density = 1;      // divides the tolerance: triangles come out about in proportion
    double crease = 40;      // degrees between neighbouring faces beyond which an edge shades sharp
    int maxTriangles = 0;    // 0: whatever the tolerance needs
};

struct Mesh {
    struct Corner { Vec3 p, n; };
    struct Tri { std::array<Corner, 3> c; int material = 0; };
    std::vector<Tri> tris;
    int denseTriangles = 0;      // before simplification
    int openEdges = 0;           // edges with a face missing: 0 for a closed mesh
    double deviation = 0;        // largest distance found between the triangles and the surface, metres
    double detail = 0, tolerance = 0;   // as used
};

// Meshing in steps, so a part's bodies can share one triangle budget: construct (dense mesh, simplified to the
// tolerance), loosen() as often as needed, then finish().
class Mesher {
public:
    Mesher(const Field& f, const std::vector<Paint>& paints, MeshOptions opt);
    ~Mesher();
    int triangles() const;
    void loosen(double factor);   // multiplies the tolerance and simplifies further
    Mesh finish();
private:
    struct Impl;
    std::unique_ptr<Impl> i_;
};
Mesh meshField(const Field& f, const std::vector<Paint>& paints, MeshOptions opt);

} // namespace forge
