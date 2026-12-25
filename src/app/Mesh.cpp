#include "app/Mesh.h"

#include "core/ShipDesign.h"

#include <QQuaternion>

#include <algorithm>
#include <cmath>

void MeshData::vert(const QVector3D& p, const QVector3D& n, float u, float v) {
    data.insert(data.end(), {p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), u, v});
}

void MeshData::tri(const QVector3D& a, const QVector3D& b, const QVector3D& c, const QVector3D& hint) {
    QVector3D n = QVector3D::crossProduct(b - a, c - a).normalized();
    if (!hint.isNull() && QVector3D::dotProduct(n, hint) < 0) n = -n;
    vert(a, n); vert(b, n); vert(c, n);
}

void MeshData::append(const MeshData& o, const QMatrix4x4& m) {
    const QMatrix3x3 nm = m.normalMatrix();
    for (size_t i = 0; i + 7 < o.data.size(); i += 8) {
        const QVector3D p = m.map(QVector3D(o.data[i], o.data[i + 1], o.data[i + 2]));
        const float nx = o.data[i + 3], ny = o.data[i + 4], nz = o.data[i + 5];
        QVector3D n(nm(0, 0) * nx + nm(0, 1) * ny + nm(0, 2) * nz,
                    nm(1, 0) * nx + nm(1, 1) * ny + nm(1, 2) * nz,
                    nm(2, 0) * nx + nm(2, 1) * ny + nm(2, 2) * nz);
        vert(p, n.normalized(), o.data[i + 6], o.data[i + 7]);
    }
}

namespace gen {

MeshData box(float sx, float sy, float sz) {
    MeshData m;
    const float x = sx / 2, y = sy / 2, z = sz / 2;
    const QVector3D c[8] = {{-x, -y, -z}, {x, -y, -z}, {x, y, -z}, {-x, y, -z}, {-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z}};
    auto quad = [&](int a, int b, int cc, int d, QVector3D n) { m.tri(c[a], c[b], c[cc], n); m.tri(c[a], c[cc], c[d], n); };
    quad(0, 1, 2, 3, {0, 0, -1}); quad(4, 5, 6, 7, {0, 0, 1});
    quad(0, 1, 5, 4, {0, -1, 0}); quad(3, 2, 6, 7, {0, 1, 0});
    quad(0, 3, 7, 4, {-1, 0, 0}); quad(1, 2, 6, 5, {1, 0, 0});
    return m;
}

MeshData cylinderZ(float r0, float r1, float len, int seg, bool caps) {
    MeshData m;
    const float z0 = -len / 2, z1 = len / 2;
    const float slope = (r0 - r1) / len;
    for (int i = 0; i < seg; ++i) {
        const float a0 = 6.2831853f * i / seg, a1 = 6.2831853f * (i + 1) / seg;
        const float u0 = float(i) / seg, u1 = float(i + 1) / seg;
        const QVector3D n0 = QVector3D(std::cos(a0), std::sin(a0), slope).normalized();
        const QVector3D n1 = QVector3D(std::cos(a1), std::sin(a1), slope).normalized();
        const QVector3D p00(r0 * std::cos(a0), r0 * std::sin(a0), z0), p01(r0 * std::cos(a1), r0 * std::sin(a1), z0);
        const QVector3D p10(r1 * std::cos(a0), r1 * std::sin(a0), z1), p11(r1 * std::cos(a1), r1 * std::sin(a1), z1);
        m.vert(p00, n0, u0, 0); m.vert(p01, n1, u1, 0); m.vert(p11, n1, u1, 1);
        m.vert(p00, n0, u0, 0); m.vert(p11, n1, u1, 1); m.vert(p10, n0, u0, 1);
        if (caps) {
            m.tri({0, 0, z0}, p01, p00, {0, 0, -1});
            m.tri({0, 0, z1}, p10, p11, {0, 0, 1});
        }
    }
    return m;
}

MeshData sphere(float r, int ws, int hs, float phiStart, float phiLen, float thStart, float thLen) {
    MeshData m;
    auto P = [&](int ix, int iy, QVector3D& n, float& u, float& v) {
        u = float(ix) / ws; v = float(iy) / hs;
        const float phi = phiStart + u * phiLen, th = thStart + v * thLen;
        n = QVector3D(-std::cos(phi) * std::sin(th), std::cos(th), std::sin(phi) * std::sin(th));
        return n * r;
    };
    for (int iy = 0; iy < hs; ++iy)
        for (int ix = 0; ix < ws; ++ix) {
            QVector3D na, nb, nc, nd; float ua, va, ub, vb, uc, vc, ud, vd;
            const QVector3D a = P(ix, iy, na, ua, va), b = P(ix + 1, iy, nb, ub, vb);
            const QVector3D c = P(ix + 1, iy + 1, nc, uc, vc), d = P(ix, iy + 1, nd, ud, vd);
            m.vert(a, na, ua, va); m.vert(b, nb, ub, vb); m.vert(c, nc, uc, vc);
            m.vert(a, na, ua, va); m.vert(c, nc, uc, vc); m.vert(d, nd, ud, vd);
        }
    return m;
}

MeshData torus(float R, float r, int rs, int ts, float arc) {
    MeshData m;
    auto P = [&](int j, int i, QVector3D& n) {
        const float u = float(i) / ts * arc, v = float(j) / rs * 6.2831853f;
        const QVector3D p((R + r * std::cos(v)) * std::cos(u), (R + r * std::cos(v)) * std::sin(u), r * std::sin(v));
        n = (p - QVector3D(R * std::cos(u), R * std::sin(u), 0)).normalized();
        return p;
    };
    for (int j = 0; j < rs; ++j)
        for (int i = 0; i < ts; ++i) {
            QVector3D na, nb, nc, nd;
            const QVector3D a = P(j, i, na), b = P(j, i + 1, nb), c = P(j + 1, i + 1, nc), d = P(j + 1, i, nd);
            m.vert(a, na); m.vert(b, nb); m.vert(c, nc);
            m.vert(a, na); m.vert(c, nc); m.vert(d, nd);
        }
    return m;
}

MeshData quadXZ(float w, float d) {
    MeshData m;
    const QVector3D n(0, 1, 0);
    const float x = w / 2, z = d / 2;
    m.vert({-x, 0, -z}, n, 0, 0); m.vert({x, 0, -z}, n, 1, 0); m.vert({x, 0, z}, n, 1, 1);
    m.vert({-x, 0, -z}, n, 0, 0); m.vert({x, 0, z}, n, 1, 1); m.vert({-x, 0, z}, n, 0, 1);
    return m;
}

static void crescentArm(MeshData& m, double th0, double th1);

MeshData annulus(float rIn, float rOut, int seg) {
    MeshData m;
    const QVector3D n(0, 0, 1);
    for (int i = 0; i < seg; ++i) {
        const float a0 = 6.2831853f * i / seg, a1 = 6.2831853f * (i + 1) / seg;
        const QVector3D i0(rIn * std::cos(a0), rIn * std::sin(a0), 0), i1(rIn * std::cos(a1), rIn * std::sin(a1), 0);
        const QVector3D o0(rOut * std::cos(a0), rOut * std::sin(a0), 0), o1(rOut * std::cos(a1), rOut * std::sin(a1), 0);
        m.vert(i0, n, 0, 0); m.vert(o0, n, 0, 1); m.vert(o1, n, 1, 1);
        m.vert(i0, n, 0, 0); m.vert(o1, n, 1, 1); m.vert(i1, n, 1, 0);
    }
    return m;
}

MeshData crescent() {
    using namespace sj::metis;
    MeshData m;
    crescentArm(m, kArcStartDeg, -90 - kArcGapDeg);
    crescentArm(m, -90 + kArcGapDeg, kArcEndDeg);
    return m;
}

static void crescentArm(MeshData& m, double th0, double th1) {
    using namespace sj::metis;
    const float h = float(kHalfThickness);
    std::vector<QVector3D> outer, inner;
    const int n = std::max(2, int(std::round((th1 - th0) / 5)));
    for (int i = 0; i <= n; ++i) {
        const double th = th0 + (th1 - th0) * i / n;
        const double a = th * sj::kDeg, ro = crescentOuter(th);
        outer.push_back(QVector3D(float(ro * std::cos(a)), 0, float(ro * std::sin(a))));
        inner.push_back(QVector3D(float(kRin * std::cos(a)), 0, float(kRin * std::sin(a))));
    }
    const QVector3D up(0, h, 0), dn(0, -h, 0);
    for (size_t i = 0; i + 1 < outer.size(); ++i) {
        const QVector3D o0 = outer[i], o1 = outer[i + 1], i0 = inner[i], i1 = inner[i + 1];
        // Bevelled top/bottom: inset the faces slightly and chamfer the outer edge.
        m.tri(o0 * 0.985f + up, o1 * 0.985f + up, i1 + up, {0, 1, 0});
        m.tri(o0 * 0.985f + up, i1 + up, i0 + up, {0, 1, 0});
        m.tri(o0 * 0.985f + dn, o1 * 0.985f + dn, i1 + dn, {0, -1, 0});
        m.tri(o0 * 0.985f + dn, i1 + dn, i0 + dn, {0, -1, 0});
        const QVector3D radial = ((o0 + o1) * 0.5f).normalized();
        const QVector3D upMid(0, h * 0.55f, 0), dnMid(0, -h * 0.55f, 0);
        m.tri(o0 * 0.985f + up, o1 * 0.985f + up, o1 + upMid, radial + QVector3D(0, 1, 0));
        m.tri(o0 * 0.985f + up, o1 + upMid, o0 + upMid, radial + QVector3D(0, 1, 0));
        m.tri(o0 + upMid, o1 + upMid, o1 + dnMid, radial);
        m.tri(o0 + upMid, o1 + dnMid, o0 + dnMid, radial);
        m.tri(o0 + dnMid, o1 + dnMid, o1 * 0.985f + dn, radial - QVector3D(0, 1, 0));
        m.tri(o0 + dnMid, o1 * 0.985f + dn, o0 * 0.985f + dn, radial - QVector3D(0, 1, 0));
        m.tri(i0 + up, i1 + up, i1 + dn, -radial);
        m.tri(i0 + up, i1 + dn, i0 + dn, -radial);
    }
    auto cap = [&](size_t i, QVector3D hint) {
        const QVector3D o = outer[i], in = inner[i];
        m.tri(o + up, in + up, in + dn, hint);
        m.tri(o + up, in + dn, o + dn, hint);
    };
    cap(0, (outer[0] - outer[1]).normalized());
    cap(outer.size() - 1, (outer.back() - outer[outer.size() - 2]).normalized());
}

Polyhedron soccerBall() {
    const float phi = (1 + std::sqrt(5.0f)) / 2;
    Polyhedron P;
    auto addCyclic = [](std::vector<QVector3D>& out, float a, float b, float c) {
        for (int sa : {-1, 1}) for (int sb : {-1, 1}) for (int sc : {-1, 1}) {
            if ((a == 0 && sa < 0) || (b == 0 && sb < 0) || (c == 0 && sc < 0)) continue;
            const float x = a * sa, y = b * sb, z = c * sc;
            out.push_back({x, y, z}); out.push_back({y, z, x}); out.push_back({z, x, y});
        }
    };
    std::vector<QVector3D> v;
    addCyclic(v, 0, 1, 3 * phi);
    addCyclic(v, 1, 2 + phi, 2 * phi);
    addCyclic(v, phi, 2, phi * phi * phi);
    for (int i = 0; i < int(v.size()); ++i)
        for (int j = i + 1; j < int(v.size()); ++j)
            if (std::fabs((v[i] - v[j]).length() - 2.0f) < 1e-3f) P.edges.push_back({i, j});
    std::vector<QVector3D> c;
    addCyclic(c, 0, 1, phi);                                    // pentagons
    for (int sx : {-1, 1}) for (int sy : {-1, 1}) for (int sz : {-1, 1}) c.push_back(QVector3D(sx, sy, sz));   // hexagons
    addCyclic(c, 0, 1 / phi, phi);                              // hexagons
    // Orient: a hexagon centre straight ahead (+Z).
    QQuaternion rot = QQuaternion::rotationTo(QVector3D(1, 1, 1).normalized(), {0, 0, 1});
    {   // Roll about Z so the forward hexagon's top edge midpoint sits straight up: the hexagon's
        // mirror plane (a mirror plane of the whole cage) is then the pod's vertical plane.
        std::vector<QVector3D> fwd;
        for (const QVector3D& p : v) { const QVector3D q = rot.rotatedVector(p.normalized()); if (q.z() > 0.9f) fwd.push_back(q); }
        QVector3D best; float bestLen = 1e9f;
        for (size_t i = 0; i < fwd.size(); ++i)
            for (size_t j = i + 1; j < fwd.size(); ++j) {
                const float len = (fwd[i] - fwd[j]).length();
                if (len < bestLen - 1e-4f) { bestLen = len; best = (fwd[i] + fwd[j]) / 2; }
            }
        const float a = std::atan2(best.y(), best.x());
        rot = QQuaternion::fromAxisAndAngle(0, 0, 1, 90.0f - a * 57.2957795f) * rot;
    }
    for (QVector3D& p : v) P.verts.push_back(rot.rotatedVector(p.normalized()));
    for (size_t k = 0; k < c.size(); ++k) {
        const QVector3D cn = rot.rotatedVector(c[k].normalized());
        const int n = k < 12 ? 5 : 6;
        std::vector<int> idx(P.verts.size());
        for (size_t i = 0; i < idx.size(); ++i) idx[i] = int(i);
        std::partial_sort(idx.begin(), idx.begin() + n, idx.end(), [&](int a, int b) {
            return QVector3D::dotProduct(P.verts[a], cn) > QVector3D::dotProduct(P.verts[b], cn); });
        idx.resize(n);
        const QVector3D ref = (P.verts[idx[0]] - cn * QVector3D::dotProduct(P.verts[idx[0]], cn)).normalized();
        const QVector3D ref2 = QVector3D::crossProduct(cn, ref);
        std::sort(idx.begin(), idx.end(), [&](int a, int b) {
            return std::atan2(QVector3D::dotProduct(P.verts[a], ref2), QVector3D::dotProduct(P.verts[a], ref)) <
                   std::atan2(QVector3D::dotProduct(P.verts[b], ref2), QVector3D::dotProduct(P.verts[b], ref)); });
        P.faces.push_back(idx);
        P.centers.push_back(cn);
    }
    return P;
}

} // namespace gen

void GpuMesh::upload(QOpenGLExtraFunctions* f, const MeshData& d) {
    count = d.count();
    vao_.create();
    vao_.bind();
    vbo_.create();
    vbo_.bind();
    vbo_.allocate(d.data.data(), int(d.data.size() * sizeof(float)));
    f->glEnableVertexAttribArray(0);
    f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
    f->glEnableVertexAttribArray(1);
    f->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    f->glEnableVertexAttribArray(2);
    f->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    vao_.release();
    vbo_.release();
}

void GpuMesh::draw(QOpenGLExtraFunctions* f) const {
    if (!count) return;
    const_cast<QOpenGLVertexArrayObject&>(vao_).bind();
    f->glDrawArrays(GL_TRIANGLES, 0, count);
    const_cast<QOpenGLVertexArrayObject&>(vao_).release();
}
