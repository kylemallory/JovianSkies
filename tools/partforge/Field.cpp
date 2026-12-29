#include "Skin.h"

#include <algorithm>
#include <array>
#include <array>
#include <cmath>
#include <map>

namespace forge {

// ---------------- Transforms and boxes ----------------

Xf Xf::operator*(const Xf& o) const {
    Xf r;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) {
        r.m[i][j] = 0;
        for (int k = 0; k < 3; ++k) r.m[i][j] += m[i][k] * o.m[k][j];
    }
    r.t = map(o.t);
    return r;
}
Xf Xf::inverse() const {
    sj::Mat3 a;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) a.m[i][j] = m[i][j];
    a = a.inverse();
    Xf r;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = a.m[i][j];
    r.t = -r.dir(t);
    return r;
}
double Xf::det() const {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}
Xf Xf::turn(const sj::Quat& q) { Xf x; q.toMatrix(x.m); return x; }
Xf Xf::size(double a, double b, double c) { Xf x; x.m[0][0] = a; x.m[1][1] = b; x.m[2][2] = c; return x; }

void Box3::add(const Vec3& p) {
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
}
double Box3::distance(const Vec3& p) const {
    if (empty()) return 1e30;
    const double x = std::max({lo.x - p.x, 0.0, p.x - hi.x}), y = std::max({lo.y - p.y, 0.0, p.y - hi.y}), z = std::max({lo.z - p.z, 0.0, p.z - hi.z});
    return std::sqrt(x * x + y * y + z * z);
}

Vec3 Field::gradient(const Vec3& p, double h) const {
    return {(d({p.x + h, p.y, p.z}) - d({p.x - h, p.y, p.z})) / (2 * h), (d({p.x, p.y + h, p.z}) - d({p.x, p.y - h, p.z})) / (2 * h),
            (d({p.x, p.y, p.z + h}) - d({p.x, p.y, p.z - h})) / (2 * h)};
}

// ---------------- Blending ----------------

static double blendMin(double a, double b, Blend k) {
    if (k.r <= 0) return std::min(a, b);
    if (k.chamfer) return std::min({a, b, (a + b - k.r) * std::sqrt(0.5)});
    // Quadratic smooth minimum; 1.17 makes a right-angled joint's fillet about as deep as a circular one of radius r
    const double w = k.r * 1.17, h = std::max(w - std::fabs(a - b), 0.0) / w;
    return std::min(a, b) - h * h * w * 0.25;
}
double combine(Op op, Blend k, double a, double c) {
    if (k.facet > 0 && !k.chamfer && k.r > 0) {   // from a fillet toward a flat chamfer
        const double flat = combine(op, {k.r, true}, a, c);
        return k.facet >= 1 ? flat : flat * k.facet + combine(op, {k.r}, a, c) * (1 - k.facet);
    }
    switch (op) {
    case Op::Add: return blendMin(a, c, k);
    case Op::Cut: return -blendMin(-a, c, k);
    case Op::Common: return -blendMin(-a, -c, k);
    }
    return a;
}

namespace {

// max(a, b) with a true circular (or chamfered) outer edge: the edge treatment of boxes, cylinders and extrusions
double edgeMax(double a, double b, double round, double chamfer) {
    if (chamfer > 0) return std::max({a, b, (a + b + chamfer) * std::sqrt(0.5)});
    if (round > 0) {
        const double x = std::max(a + round, 0.0), y = std::max(b + round, 0.0);
        return x > 0 && y > 0 ? std::sqrt(x * x + y * y) - round : std::max(a, b);
    }
    if (a > 0 && b > 0) return std::sqrt(a * a + b * b);
    return std::max(a, b);
}

struct BoxF : Field {
    Vec3 h; double r, c;
    double d(const Vec3& p) const override {
        const double x = std::fabs(p.x) - h.x, y = std::fabs(p.y) - h.y, z = std::fabs(p.z) - h.z;
        if (c > 0) {
            const double k = std::sqrt(0.5), third = std::sqrt(1.0 / 3);
            return std::max({x, y, z, (x + y + c) * k, (y + z + c) * k, (x + z + c) * k, (x + y + z + 2 * c) * third});
        }
        const double ax = std::max(x + r, 0.0), ay = std::max(y + r, 0.0), az = std::max(z + r, 0.0);
        return std::sqrt(ax * ax + ay * ay + az * az) + std::min(std::max({x, y, z}) + r, 0.0) - r;
    }
};
struct EllipsoidF : Field {
    Vec3 r;
    double d(const Vec3& p) const override {
        const Vec3 a{p.x / r.x, p.y / r.y, p.z / r.z}, b{a.x / r.x, a.y / r.y, a.z / r.z};
        const double k0 = norm(a), k1 = norm(b);
        return k1 < 1e-9 ? -std::min({r.x, r.y, r.z}) : k0 * (k0 - 1) / k1;
    }
};
struct CylinderF : Field {
    double r0, r1, h, r, c, cosA;
    double d(const Vec3& p) const override {
        const double k = (p.z + h) / (2 * h), side = (std::hypot(p.x, p.y) - (r0 + (r1 - r0) * k)) * cosA;
        return edgeMax(side, std::fabs(p.z) - h, r, c);
    }
};
struct CapsuleF : Field {
    double r0, r1, h;
    double d(const Vec3& p) const override {   // the hull of two spheres
        const double q = std::hypot(p.x, p.y), z = p.z + h, L = 2 * h, b = (r0 - r1) / L, a = std::sqrt(std::max(0.0, 1 - b * b));
        const double k = -b * q + a * z;
        if (k < 0) return std::hypot(q, z) - r0;
        if (k > a * L) return std::hypot(q, z - L) - r1;
        return q * a + z * b - r0;
    }
};
struct TorusF : Field {
    double R, r;
    double d(const Vec3& p) const override { return std::hypot(std::hypot(p.x, p.y) - R, p.z) - r; }
};
struct HalfF : Field { double d(const Vec3& p) const override { return p.z; } };

// Signed distance to a closed outline. axis: edges lying on x = 0 are inside the solid of revolution, not its surface
double polygon(const std::vector<P2>& v, double x, double y, bool axis = false) {
    double best = 1e30; bool in = false;
    for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
        const double ex = v[j].x - v[i].x, ey = v[j].y - v[i].y, wx = x - v[i].x, wy = y - v[i].y;
        const double l = ex * ex + ey * ey, t = l > 0 ? std::clamp((wx * ex + wy * ey) / l, 0.0, 1.0) : 0;
        const double dx = wx - ex * t, dy = wy - ey * t;
        if (!axis || v[i].x > 1e-9 || v[j].x > 1e-9) best = std::min(best, dx * dx + dy * dy);
        if ((v[i].y > y) != (v[j].y > y) && x < (v[j].x - v[i].x) * (y - v[i].y) / (v[j].y - v[i].y) + v[i].x) in = !in;
    }
    return in ? -std::sqrt(best) : std::sqrt(best);
}
struct ExtrudeF : Field {
    std::vector<P2> o; double h, r, c, taper;
    double d(const Vec3& p) const override {
        const double k = 1 + (taper - 1) * std::clamp((p.z + h) / (2 * h), 0.0, 1.0);
        return edgeMax(polygon(o, p.x / k, p.y / k) * k, std::fabs(p.z) - h, r, c);
    }
};
struct RevolveF : Field {
    std::vector<P2> o;
    double d(const Vec3& p) const override { return polygon(o, std::max(std::hypot(p.x, p.y), 1e-9), p.z, true); }
};

// ---------------- Spline sweep ----------------

struct SweepF : Field {
    std::vector<Section> k;
    Vec3 up;
    double cap0, cap1;
    static constexpr int kSteps = 12;     // samples per span for the first guess at the nearest point
    std::vector<Vec3> samples;

    // Cubic Hermite through the keys (Catmull-Rom, one-sided at the ends). u: span + fraction.
    template <class T, class G> T curve(double u, G get, T* deriv = nullptr) const {
        const int n = int(k.size()), i = std::clamp(int(u), 0, n - 2);
        const double t = u - i, t2 = t * t, t3 = t2 * t;
        const T a = get(k[size_t(i)]), b = get(k[size_t(i) + 1]);
        const T ma = i > 0 ? (b - get(k[size_t(i) - 1])) * 0.5 : b - a, mb = i + 2 < n ? (get(k[size_t(i) + 2]) - a) * 0.5 : b - a;
        if (deriv) *deriv = a * (6 * t2 - 6 * t) + ma * (3 * t2 - 4 * t + 1) + b * (6 * t - 6 * t2) + mb * (3 * t2 - 2 * t);
        return a * (2 * t3 - 3 * t2 + 1) + ma * (t3 - 2 * t2 + t) + b * (3 * t2 - 2 * t3) + mb * (t3 - t2);
    }
    // Section figures: monotone (no overshoot past the keys, which would bulge between equal sections)
    double figure(double u, double Section::*f) const {
        const int n = int(k.size()), i = std::clamp(int(u), 0, n - 2);
        const double t = u - i, t2 = t * t, t3 = t2 * t;
        auto v = [&](int j) { return k[size_t(j)].*f; };
        auto slope = [&](int j) {
            if (j == 0 || j == n - 1) return 0.0 + (j == 0 ? v(1) - v(0) : v(n - 1) - v(n - 2));
            const double a = v(j) - v(j - 1), b = v(j + 1) - v(j);
            return a * b <= 0 ? 0.0 : 2 * a * b / (a + b);
        };
        return v(i) * (2 * t3 - 3 * t2 + 1) + slope(i) * (t3 - 2 * t2 + t) + v(i + 1) * (3 * t2 - 2 * t3) + slope(i + 1) * (t3 - t2);
    }
    double d(const Vec3& p) const override {
        const double last = double(k.size() - 1);
        size_t best = 0; double bd = 1e30;
        for (size_t i = 0; i < samples.size(); ++i) { const double q = norm2(p - samples[i]); if (q < bd) { bd = q; best = i; } }
        double u = double(best) / kSteps;
        Vec3 c, t;
        auto at = [](const Section& s) { return s.at; };
        for (int it = 0; it < 4; ++it) {   // Newton on (p - c(u)) . c'(u) = 0, taking c'' as small
            c = curve<Vec3>(std::min(u, last), at, &t);
            const double du = dot(p - c, t) / std::max(norm2(t), 1e-18);
            u = std::clamp(u + std::clamp(du, -0.2, 0.2), 0.0, last);
        }
        c = curve<Vec3>(u, at, &t);
        const Vec3 T = normalized(t);
        Vec3 Y = normalized(up - T * dot(up, T), {0, 1, 0});
        Vec3 X = cross(Y, T);
        const double tw = figure(u, &Section::twist) * sj::kDeg;
        if (tw != 0) { const Vec3 x = X * std::cos(tw) + Y * std::sin(tw); Y = Y * std::cos(tw) - X * std::sin(tw); X = x; }
        const Vec3 q = p - c;
        const double x = dot(q, X), y = dot(q, Y);
        const double a = std::max(figure(u, &Section::side), 1e-5), b = std::max(y >= 0 ? figure(u, &Section::front) : figure(u, &Section::back), 1e-5);
        double s;
        if (k[0].corner >= 0) {   // rounded rectangle
            const double r = std::min({figure(u, &Section::corner), a, b});
            const double qx = std::fabs(x) - a + r, qy = std::fabs(y) - b + r;
            s = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) + std::min(std::max(qx, qy), 0.0) - r;
        } else {   // superellipse g(x, y) = 1; g is homogeneous, so (g - 1) / |grad g| is close to the distance
            const double e = figure(u, &Section::power), ax = std::fabs(x) / a, ay = std::fabs(y) / b;
            const double m = std::max(ax, ay);
            if (m < 1e-7) s = -std::min(a, b);
            else {
                const double g = m * std::pow(std::pow(ax / m, e) + std::pow(ay / m, e), 1 / e);
                const double gx = std::pow(ax / g, e - 1) / a, gy = std::pow(ay / g, e - 1) / b;
                s = (g - 1) / std::max(std::hypot(gx, gy), 1e-9);
            }
        }
        // Each end's plane applies to its own half only, so a strongly curved spine isn't cut by the far end's plane
        if (u < 0.5 * last) s = edgeMax(s, -dot(p - k.front().at, startT), cap0, 0);
        else s = edgeMax(s, dot(p - k.back().at, endT), cap1, 0);
        return s;
    }
    Vec3 startT, endT;
};

// ---------------- Combinations ----------------

struct XformF : Field {
    FieldP f; Xf inv; double s;
    double d(const Vec3& p) const override { return f->d(inv.map(p)) * s; }
};
struct CombineF : Field {
    FieldP a, b; Op op; Blend k;
    double d(const Vec3& p) const override {
        const double da = a->d(p);
        // Far from b: it can't change the result. 0.7 allows for fields that read a little short of the true distance
        const double far = b->box.distance(p) * 0.7;
        if (op != Op::Common && far > 0 && (op == Op::Add ? far > da + 1.5 * k.r : far > -da + 1.5 * k.r)) return da;
        return combine(op, k, da, b->d(p));
    }
};

// A closed triangle mesh as a solid. The sign comes from angle-weighted normals of the nearest face, edge or corner.
struct PolyF : Field {
    struct T { Vec3 p[3], n, e[3], v[3], mid; double r; };   // e: across the edge from p[k]; v: at p[k]
    std::vector<T> t;
    PolyF(const std::vector<Vec3>& P, const std::vector<std::array<int, 3>>& F) {
        std::vector<Vec3> vn(P.size());
        std::map<std::pair<int, int>, Vec3> en;
        auto key = [](int a, int b) { return std::pair(std::min(a, b), std::max(a, b)); };
        for (const auto& f : F) {
            const Vec3 n = normalized(cross(P[size_t(f[1])] - P[size_t(f[0])], P[size_t(f[2])] - P[size_t(f[0])]));
            for (size_t k = 0; k < 3; ++k) {
                const int a = f[k], b = f[(k + 1) % 3], c = f[(k + 2) % 3];
                en[key(a, b)] += n;
                vn[size_t(a)] += n * std::acos(std::clamp(dot(normalized(P[size_t(b)] - P[size_t(a)]), normalized(P[size_t(c)] - P[size_t(a)])), -1.0, 1.0));
            }
        }
        for (const Vec3& p : P) box.add(p);
        for (const auto& f : F) {
            T q;
            for (size_t k = 0; k < 3; ++k) { q.p[k] = P[size_t(f[k])]; q.v[k] = vn[size_t(f[k])]; q.e[k] = en[key(f[k], f[(k + 1) % 3])]; }
            q.n = cross(q.p[1] - q.p[0], q.p[2] - q.p[0]);
            if (norm(q.n) < 1e-16) continue;
            q.mid = (q.p[0] + q.p[1] + q.p[2]) / 3;
            q.r = std::sqrt(std::max({norm2(q.p[0] - q.mid), norm2(q.p[1] - q.mid), norm2(q.p[2] - q.mid)}));
            t.push_back(q);
        }
    }
    double d(const Vec3& p) const override {
        double best = 1e30, root = 1e15, sign = 1;
        for (const T& q : t) {
            const double reach = root + q.r;
            if (norm2(p - q.mid) > reach * reach) continue;
            Vec3 c, n;
            const Vec3 in = cross(q.n, q.p[1] - q.p[0]), in1 = cross(q.n, q.p[2] - q.p[1]), in2 = cross(q.n, q.p[0] - q.p[2]);
            if (dot(p - q.p[0], in) >= 0 && dot(p - q.p[1], in1) >= 0 && dot(p - q.p[2], in2) >= 0) { n = q.n; c = p - q.n * (dot(p - q.p[0], q.n) / norm2(q.n)); }
            else {
                double bd = 1e30;
                for (size_t k = 0; k < 3; ++k) {
                    const Vec3 a = q.p[k], ab = q.p[(k + 1) % 3] - a;
                    const double w = std::clamp(dot(p - a, ab) / norm2(ab), 0.0, 1.0);
                    const Vec3 x = a + ab * w;
                    if (const double dd = norm2(p - x); dd < bd) { bd = dd; c = x; n = w <= 0 ? q.v[k] : w >= 1 ? q.v[(k + 1) % 3] : q.e[k]; }
                }
            }
            if (const double dd = norm2(p - c); dd < best) { best = dd; root = std::sqrt(dd); sign = dot(p - c, n) < 0 ? -1 : 1; }
        }
        return sign * root;
    }
};
// Rings of eight points each, first to last along the axis, closed at both ends
FieldP polyOf(const std::vector<std::array<Vec3, 8>>& rings) {
    std::vector<Vec3> P; std::vector<std::array<int, 3>> F;
    for (const auto& r : rings) P.insert(P.end(), r.begin(), r.end());
    const int R = int(rings.size());
    for (int i = 0; i + 1 < R; ++i) for (int k = 0; k < 8; ++k) {
        const int a = i * 8 + k, b = i * 8 + (k + 1) % 8;
        F.push_back({a, b, b + 8}); F.push_back({a, b + 8, a + 8});
    }
    for (int k = 1; k < 7; ++k) { F.push_back({0, k + 1, k}); F.push_back({(R - 1) * 8, (R - 1) * 8 + k, (R - 1) * 8 + k + 1}); }
    return std::make_shared<PolyF>(P, F);
}
constexpr double kOct = 0.41421356;   // an octagon's half side over its half width

struct MixF : Field { FieldP a, b; double t; double d(const Vec3& p) const override { return a->d(p) * (1 - t) + b->d(p) * t; } };

struct OffsetF : Field { FieldP f; double r; double d(const Vec3& p) const override { return f->d(p) - r; } };
struct ShellF : Field { FieldP f; double t; double d(const Vec3& p) const override { const double a = f->d(p); return std::max(a, -a - t); } };
struct GrooveF : Field {
    FieldP f, g; double w, depth;
    double d(const Vec3& p) const override {
        const double a = f->d(p);
        if (a < -4 * depth || a > 4 * depth + w) return a;
        // a V with its sides at about 60 degrees: it catches the light at any angle, and needs few triangles
        const double c = std::fabs(g->d(p)), v = (c * depth - (depth + a) * w * 0.5) / std::hypot(depth, w * 0.5);
        return std::max(a, -v);
    }
};
struct RaisedF : Field {
    FieldP f, g; double h, soft;
    double d(const Vec3& p) const override {
        const double a = f->d(p);
        if (std::fabs(a) > 6 * std::fabs(h) + 4 * soft) return a;
        const double t = std::clamp(-g->d(p) / soft, 0.0, 1.0);
        return a - h * t * t * (3 - 2 * t);
    }
};

template <class T> std::shared_ptr<T> mk(const Vec3& half) {
    auto f = std::make_shared<T>();
    f->box.add(half); f->box.add(-half);
    return f;
}

} // namespace

FieldP makeBox(const Vec3& s, double round, double chamfer) {
    auto f = mk<BoxF>(s * 0.5);
    f->h = s * 0.5;
    const double m = 0.499 * std::min({s.x, s.y, s.z});
    f->r = std::min(round, m); f->c = std::min(chamfer, m);
    return f;
}
FieldP makeEllipsoid(const Vec3& r) { auto f = mk<EllipsoidF>(r); f->r = r; return f; }
FieldP makeCylinder(double r0, double r1, double L, double round, double chamfer) {
    const double R = std::max(r0, r1);
    auto f = mk<CylinderF>({R, R, L / 2});
    f->r0 = r0; f->r1 = r1; f->h = L / 2; f->cosA = L / std::hypot(L, r1 - r0);
    const double m = 0.499 * std::min(L, 2 * std::max(1e-6, std::min(r0, r1)));
    f->r = std::min(round, m); f->c = std::min(chamfer, m);
    return f;
}
FieldP makeCapsule(double r0, double r1, double L) {
    const double R = std::max(r0, r1);
    auto f = mk<CapsuleF>({R, R, L / 2 + R});
    f->r0 = r0; f->r1 = r1; f->h = std::max(L / 2, 1e-6);
    return f;
}
FieldP makeTorus(double R, double r) { auto f = mk<TorusF>({R + r, R + r, r}); f->R = R; f->r = r; return f; }
FieldP makeHalfspace() { return mk<HalfF>({1e3, 1e3, 1e3}); }
FieldP makeExtrude(const std::vector<P2>& o, double depth, double round, double chamfer, double taper) {
    auto f = std::make_shared<ExtrudeF>();
    f->o = o; f->h = depth / 2; f->r = round; f->c = chamfer; f->taper = taper;
    const double k = std::max(1.0, taper);
    for (const P2& p : o) { f->box.add({p.x * k, p.y * k, depth / 2}); f->box.add({p.x, p.y, -depth / 2}); }
    return f;
}
FieldP makeRevolve(const std::vector<P2>& o) {
    auto f = std::make_shared<RevolveF>();
    f->o = o;
    for (const P2& p : o) { f->box.add({p.x, p.x, p.y}); f->box.add({-p.x, -p.x, p.y}); }
    return f;
}
FieldP makeSweep(const std::vector<Section>& keys, const Vec3& up, double c0, double c1) {
    auto f = std::make_shared<SweepF>();
    f->k = keys; f->up = up;
    auto lim = [](const Section& s, double c) { return std::min(c, 0.98 * std::min({s.side, s.front, s.back})); };
    f->cap0 = lim(keys.front(), c0); f->cap1 = lim(keys.back(), c1);
    auto at = [](const Section& s) { return s.at; };
    const int n = int(keys.size() - 1) * SweepF::kSteps;
    double R = 0;
    for (const Section& s : keys) R = std::max({R, std::hypot(s.side, s.front), std::hypot(s.side, s.back)});
    for (int i = 0; i <= n; ++i) f->samples.push_back(f->curve<Vec3>(double(i) / SweepF::kSteps, at));
    for (const Vec3& p : f->samples) f->box.add(p);
    f->box = f->box.grown(R);
    f->curve<Vec3>(0, at, &f->startT); f->curve<Vec3>(double(keys.size() - 1), at, &f->endT);
    f->startT = normalized(f->startT); f->endT = normalized(f->endT);
    return f;
}

SpinePoint spineAt(const std::vector<Section>& keys, const Vec3& up, double u) {
    SweepF f; f.k = keys;
    Vec3 t;
    SpinePoint s;
    s.p = f.curve<Vec3>(u, [](const Section& k) { return k.at; }, &t);
    s.T = normalized(t);
    s.Y = normalized(up - s.T * dot(up, s.T), {0, 1, 0});
    s.X = cross(s.Y, s.T);
    const double a = f.figure(u, &Section::twist) * sj::kDeg;
    const Vec3 x = s.X * std::cos(a) + s.Y * std::sin(a); s.Y = s.Y * std::cos(a) - s.X * std::sin(a); s.X = x;
    s.side = f.figure(u, &Section::side); s.front = f.figure(u, &Section::front); s.back = f.figure(u, &Section::back);
    s.power = f.figure(u, &Section::power); s.corner = keys[0].corner >= 0 ? f.figure(u, &Section::corner) : -1;
    return s;
}

FieldP transformed(FieldP f, const Xf& x) {
    auto r = std::make_shared<XformF>();
    for (int i = 0; i < 8; ++i) r->box.add(x.map({i & 1 ? f->box.hi.x : f->box.lo.x, i & 2 ? f->box.hi.y : f->box.lo.y, i & 4 ? f->box.hi.z : f->box.lo.z}));
    r->inv = x.inverse(); r->s = x.scale(); r->f = std::move(f);
    return r;
}
FieldP makeFacetedSweep(const std::vector<Section>& keys, const Vec3& up, double cap0, double cap1) {
    const double last = double(keys.size() - 1);
    auto ring = [&](double u, double inset) {
        const SpinePoint s = spineAt(keys, up, u);
        const double a = std::max(s.side - inset, 1e-5), f = std::max(s.front - inset, 1e-5), b = std::max(s.back - inset, 1e-5), m = std::min({s.side, s.front, s.back});
        const double cut = std::min(s.corner >= 0 ? s.corner * 0.6 : 2 * (1 - std::pow(2, -1 / s.power)) * m, 0.9 * std::min({a, f, b}));   // through the curve's own corner point
        std::array<Vec3, 8> r;
        const double q[8][2] = {{a, f - cut}, {a - cut, f}, {cut - a, f}, {-a, f - cut}, {-a, cut - b}, {cut - a, -b}, {a - cut, -b}, {a, cut - b}};
        for (size_t k = 0; k < 8; ++k) r[k] = s.p + s.X * q[k][0] + s.Y * q[k][1];
        return r;
    };
    auto inward = [&](bool end, double cap) {   // how far along the end span `cap` metres is
        const double span = norm(keys[end ? keys.size() - 2 : 1].at - keys[end ? keys.size() - 1 : 0].at);
        return std::min(cap / span, 0.45);
    };
    std::vector<std::array<Vec3, 8>> r;
    if (cap0 > 0) { r.push_back(ring(0, cap0 * 0.6)); r.push_back(ring(inward(false, cap0 * 0.6), 0)); } else r.push_back(ring(0, 0));
    for (size_t i = 1; i + 1 < keys.size(); ++i) r.push_back(ring(double(i), 0));
    if (cap1 > 0) { r.push_back(ring(last - inward(true, cap1 * 0.6), 0)); r.push_back(ring(last, cap1 * 0.6)); } else r.push_back(ring(last, 0));
    return polyOf(r);
}
static std::array<Vec3, 8> octagon(double x, double y, double z) {
    const double s = kOct;
    return {Vec3{x, y * s, z}, {x * s, y, z}, {-x * s, y, z}, {-x, y * s, z}, {-x, -y * s, z}, {-x * s, -y, z}, {x * s, -y, z}, {x, -y * s, z}};
}
FieldP makeFacetedCapsule(double r0, double r1, double L) {
    const double h = L / 2, s = kOct;
    return polyOf({octagon(r0 * s, r0 * s, -h - r0), octagon(r0, r0, -h - r0 * s), octagon(r1, r1, h + r1 * s), octagon(r1 * s, r1 * s, h + r1)});
}
FieldP makeFacetedEllipsoid(const Vec3& r) {
    const double s = kOct;
    return polyOf({octagon(r.x * s, r.y * s, -r.z), octagon(r.x, r.y, -r.z * s), octagon(r.x, r.y, r.z * s), octagon(r.x * s, r.y * s, r.z)});
}
FieldP mixed(FieldP a, FieldP b, double t) {
    if (t <= 0) return a;
    if (t >= 1) return b;
    auto r = std::make_shared<MixF>();
    r->box = a->box; r->box.add(b->box);
    r->a = std::move(a); r->b = std::move(b); r->t = t;
    return r;
}
FieldP combined(FieldP a, FieldP b, Op op, Blend k) {
    auto r = std::make_shared<CombineF>();
    r->box = a->box;
    if (op == Op::Add) { r->box.add(b->box); r->box = r->box.grown(k.r * 0.3); }
    if (op == Op::Common) {
        const Box3& o = b->box;
        r->box.lo = {std::max(r->box.lo.x, o.lo.x), std::max(r->box.lo.y, o.lo.y), std::max(r->box.lo.z, o.lo.z)};
        r->box.hi = {std::min(r->box.hi.x, o.hi.x), std::min(r->box.hi.y, o.hi.y), std::min(r->box.hi.z, o.hi.z)};
    }
    r->a = std::move(a); r->b = std::move(b); r->op = op; r->k = k;
    return r;
}
FieldP offset(FieldP f, double r) { auto o = std::make_shared<OffsetF>(); o->box = f->box.grown(std::max(0.0, r)); o->f = std::move(f); o->r = r; return o; }
FieldP shell(FieldP f, double t) { auto o = std::make_shared<ShellF>(); o->box = f->box; o->f = std::move(f); o->t = t; return o; }
FieldP groove(FieldP f, FieldP g, double w, double depth) {
    auto o = std::make_shared<GrooveF>();
    o->box = f->box; o->f = std::move(f); o->g = std::move(g); o->w = w; o->depth = depth;
    return o;
}
FieldP raised(FieldP f, FieldP g, double h, double soft) {
    auto o = std::make_shared<RaisedF>();
    o->box = f->box.grown(std::max(0.0, h)); o->f = std::move(f); o->g = std::move(g); o->h = h; o->soft = std::max(soft, 1e-6);
    return o;
}

std::vector<P2> outline(const std::vector<OutlinePoint>& v, bool smooth, bool closed, double arcDeg, int spanSteps) {
    std::vector<P2> out;
    const int n = int(v.size());
    if (smooth) {   // Catmull-Rom through the points
        const int spans = closed ? n : n - 1;
        auto at = [&](int i) { return closed ? v[size_t(((i % n) + n) % n)].p : v[size_t(std::clamp(i, 0, n - 1))].p; };
        for (int i = 0; i < spans; ++i) {
            const P2 a = at(i - 1), b = at(i), c = at(i + 1), e = at(i + 2);
            for (int s = 0; s < spanSteps; ++s) {
                const double t = double(s) / spanSteps, t2 = t * t, t3 = t2 * t;
                auto f = [&](double p0, double p1, double p2, double p3) {
                    return 0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (3 * p1 - p0 - 3 * p2 + p3) * t3);
                };
                out.push_back({f(a.x, b.x, c.x, e.x), f(a.y, b.y, c.y, e.y)});
            }
        }
        if (!closed) out.push_back(v.back().p);
        return out;
    }
    for (int i = 0; i < n; ++i) {
        const P2 b = v[size_t(i)].p, a = v[size_t((i + n - 1) % n)].p, c = v[size_t((i + 1) % n)].p;
        double ux = a.x - b.x, uy = a.y - b.y, wx = c.x - b.x, wy = c.y - b.y;
        const double lu = std::hypot(ux, uy), lw = std::hypot(wx, wy);
        const double r = v[size_t(i)].r;
        if (r <= 0 || lu < 1e-9 || lw < 1e-9 || (!closed && (i == 0 || i == n - 1))) { out.push_back(b); continue; }
        ux /= lu; uy /= lu; wx /= lw; wy /= lw;
        const double half = 0.5 * std::acos(std::clamp(ux * wx + uy * wy, -1.0, 1.0));
        if (half > 0.499 * sj::kPi) { out.push_back(b); continue; }
        const double cut = std::min({r / std::tan(half), 0.499 * lu, 0.499 * lw}), R = cut * std::tan(half);
        double mx = ux + wx, my = uy + wy; const double lm = std::hypot(mx, my);
        const double dist = R / std::sin(half), cx = b.x + mx / lm * dist, cy = b.y + my / lm * dist;
        const double a0 = std::atan2(b.y + uy * cut - cy, b.x + ux * cut - cx);
        double da = std::atan2(b.y + wy * cut - cy, b.x + wx * cut - cx) - a0;
        while (da > sj::kPi) da -= 2 * sj::kPi;
        while (da < -sj::kPi) da += 2 * sj::kPi;
        const int seg = std::max(1, int(std::ceil(std::fabs(da) / (arcDeg * sj::kDeg) - 1e-6)));
        for (int s = 0; s <= seg; ++s) out.push_back({cx + R * std::cos(a0 + da * s / seg), cy + R * std::sin(a0 + da * s / seg)});
    }
    return out;
}

} // namespace forge
