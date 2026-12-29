#include "assets/Shapes.h"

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

MeshData chamferBox(float sx, float sy, float sz, float c) {
    const float X = sx / 2, Y = sy / 2, Z = sz / 2;
    c = std::clamp(c, 0.f, 0.45f * std::min({sx, sy, sz}));
    if (c <= 0) return box(sx, sy, sz);
    MeshData m;
    // Each corner (signs i, j, k) becomes three points, one on each of the faces that met there
    auto A = [&](int i, int j, int k) { return QVector3D(i * X, j * (Y - c), k * (Z - c)); };   // on the x face
    auto B = [&](int i, int j, int k) { return QVector3D(i * (X - c), j * Y, k * (Z - c)); };   // on the y face
    auto C = [&](int i, int j, int k) { return QVector3D(i * (X - c), j * (Y - c), k * Z); };   // on the z face
    // Convex and centred on the origin, so each face's outward normal agrees with its centroid
    auto poly = [&](std::initializer_list<QVector3D> pts) {
        std::vector<QVector3D> v(pts);
        QVector3D ctr;
        for (const QVector3D& q : v) ctr += q;
        ctr /= float(v.size());
        for (size_t n = 1; n + 1 < v.size(); ++n) m.tri(v[0], v[n], v[n + 1], ctr);
    };
    for (int s : {-1, 1}) {
        poly({A(s, -1, -1), A(s, 1, -1), A(s, 1, 1), A(s, -1, 1)});
        poly({B(-1, s, -1), B(1, s, -1), B(1, s, 1), B(-1, s, 1)});
        poly({C(-1, -1, s), C(1, -1, s), C(1, 1, s), C(-1, 1, s)});
    }
    for (int i : {-1, 1})
        for (int j : {-1, 1}) {
            poly({A(i, j, -1), B(i, j, -1), B(i, j, 1), A(i, j, 1)});   // the edges along z
            poly({A(i, -1, j), C(i, -1, j), C(i, 1, j), A(i, 1, j)});   // along y
            poly({B(-1, i, j), C(-1, i, j), C(1, i, j), B(1, i, j)});   // along x
            for (int k : {-1, 1}) poly({A(i, j, k), B(i, j, k), C(i, j, k)});
        }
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

MeshData lathe(const std::vector<std::pair<float, float>>& profile, int seg, float phiStart, float phiLen, bool flat) {
    MeshData m;
    auto P = [&](size_t k, int i) {
        const float phi = phiStart + phiLen * float(i) / seg, r = profile[k].first;
        return QVector3D(r * std::sin(phi), -r * std::cos(phi), profile[k].second);
    };
    for (size_t k = 0; k + 1 < profile.size(); ++k) {
        const float dr = profile[k + 1].first - profile[k].first, dz = profile[k + 1].second - profile[k].second;
        for (int i = 0; i < seg; ++i) {
            const QVector3D a = P(k, i), b = P(k, i + 1), c = P(k + 1, i + 1), d = P(k + 1, i);
            const float phi = phiStart + phiLen * (i + 0.5f) / seg;
            const QVector3D radial(std::sin(phi), -std::cos(phi), 0);
            const QVector3D hint = (radial * dz - QVector3D(0, 0, dr)).normalized();   // outward
            if (flat) {
                if ((a - d).lengthSquared() > 1e-10f) m.tri(a, b, c, hint);
                if ((b - c).lengthSquared() > 1e-10f || (a - d).lengthSquared() <= 1e-10f) m.tri(a, c, d, hint);
            } else {
                auto n = [&](int j) {
                    const float ph = phiStart + phiLen * float(j) / seg;
                    return (QVector3D(std::sin(ph), -std::cos(ph), 0) * dz - QVector3D(0, 0, dr)).normalized();
                };
                const QVector3D na = n(i), nb = n(i + 1);
                m.vert(a, na); m.vert(b, nb); m.vert(c, nb);
                m.vert(a, na); m.vert(c, nb); m.vert(d, na);
            }
        }
    }
    return m;
}

} // namespace gen
