#pragma once
// Procedural mesh generation and GPU mesh wrapper.
// Vertex layout: position (3), normal (3), uv (2).

#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLVertexArrayObject>
#include <QVector3D>

#include <vector>

struct MeshData {
    std::vector<float> data;
    void vert(const QVector3D& p, const QVector3D& n, float u = 0, float v = 0);
    // Flat triangle; the normal is flipped to agree with `hint` when given.
    void tri(const QVector3D& a, const QVector3D& b, const QVector3D& c, const QVector3D& hint = {});
    void append(const MeshData& o, const QMatrix4x4& m);
    int count() const { return int(data.size() / 8); }
};

namespace gen {
MeshData box(float sx, float sy, float sz);
// Along Z, centred: radius r0 at z = -len/2, r1 at z = +len/2. uv.y runs 0 -> 1 from -Z to +Z.
MeshData cylinderZ(float r0, float r1, float len, int seg, bool caps);
// three.js sphere parametrisation: x = -cos(phi) sin(theta), y = cos(theta), z = sin(phi) sin(theta).
MeshData sphere(float r, int ws, int hs, float phiStart = 0, float phiLen = 6.2831853f,
                float thStart = 0, float thLen = 3.14159265f);
MeshData torus(float R, float r, int rs, int ts, float arc = 6.2831853f);   // in the XY plane, axis Z
MeshData quadXZ(float w, float d);                                           // normal +Y
MeshData annulus(float rIn, float rOut, int seg);                            // XY plane, uv.y 0 inner -> 1 outer
MeshData crescent();                                                         // Metis thrust-body arms

// Truncated icosahedron ("soccer ball") on the unit sphere, rotated so a hexagon faces +Z.
struct Polyhedron {
    std::vector<QVector3D> verts;
    std::vector<std::pair<int, int>> edges;
    std::vector<std::vector<int>> faces;   // vertex indices, ordered around the face
    std::vector<QVector3D> centers;        // unit face-centre directions
};
Polyhedron soccerBall();
} // namespace gen

class GpuMesh {
public:
    void upload(QOpenGLExtraFunctions* f, const MeshData& d);
    void draw(QOpenGLExtraFunctions* f) const;
    int count = 0;
private:
    QOpenGLVertexArrayObject vao_;
    QOpenGLBuffer vbo_{QOpenGLBuffer::VertexBuffer};
};
