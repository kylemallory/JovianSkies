#pragma once
// Shape library: procedural primitives as triangle soup.
// Vertex layout: position (3), normal (3), uv (2). No OpenGL here (see app/Mesh.h for GPU upload).

#include <QMatrix4x4>
#include <QVector3D>

#include <utility>
#include <vector>

struct MeshData {
    std::vector<float> data;
    void vert(const QVector3D& p, const QVector3D& n, float u = 0, float v = 0);
    // Flat triangle; the normal is flipped to agree with `hint` when given.
    void tri(const QVector3D& a, const QVector3D& b, const QVector3D& c, const QVector3D& hint = {});
    void append(const MeshData& o, const QMatrix4x4& m = QMatrix4x4());
    int count() const { return int(data.size() / 8); }
    bool empty() const { return data.empty(); }
};

namespace gen {
MeshData box(float sx, float sy, float sz);
// A box with every edge cut at 45 degrees, c wide (clamped to 45% of the smallest side): six faces, twelve bevels and eight
// corner triangles. Flat shaded, so the bevels catch the light
MeshData chamferBox(float sx, float sy, float sz, float c);
// Along Z, centred: radius r0 at z = -len/2, r1 at z = +len/2. uv.y runs 0 -> 1 from -Z to +Z.
MeshData cylinderZ(float r0, float r1, float len, int seg, bool caps);
// three.js sphere parametrisation: x = -cos(phi) sin(theta), y = cos(theta), z = sin(phi) sin(theta).
MeshData sphere(float r, int ws, int hs, float phiStart = 0, float phiLen = 6.2831853f,
                float thStart = 0, float thLen = 3.14159265f);
MeshData torus(float R, float r, int rs, int ts, float arc = 6.2831853f);   // in the XY plane, axis Z
MeshData quadXZ(float w, float d);                                           // normal +Y
MeshData annulus(float rIn, float rOut, int seg);                            // XY plane, uv.y 0 inner -> 1 outer
// Surface of revolution about Z. profile: (radius, z) pairs. Angle phi is measured from -Y toward +X
// (x = r sin phi, y = -r cos phi), matching three.js LatheGeometry turned to lie along Z.
// flat = faceted shading (e.g. an octagonal hull with seg = 8).
MeshData lathe(const std::vector<std::pair<float, float>>& profile, int seg, float phiStart = 0,
               float phiLen = 6.2831853f, bool flat = false);
} // namespace gen
