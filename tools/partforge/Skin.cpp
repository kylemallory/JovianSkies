#include "Skin.h"

#include <algorithm>
#include <cmath>

namespace forge {

std::vector<Mesh::Tri> turnSurface(std::vector<P2> v, bool closed, int sides, bool flat, double creaseDeg) {
    std::vector<Mesh::Tri> out;
    if (closed) {
        double area = 0;
        for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) area += v[j].x * v[i].y - v[i].x * v[j].y;
        if (area < 0) std::reverse(v.begin(), v.end());
        v.push_back(v.front());
    }
    const int n = int(v.size()) - 1;
    std::vector<P2> nr(static_cast<size_t>(n));
    std::vector<double> len(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double dx = v[size_t(i) + 1].x - v[size_t(i)].x, dy = v[size_t(i) + 1].y - v[size_t(i)].y;
        len[size_t(i)] = std::hypot(dx, dy);
        if (len[size_t(i)] > 0) nr[size_t(i)] = {dy / len[size_t(i)], -dx / len[size_t(i)]};
    }
    const double lim = std::cos(creaseDeg * sj::kDeg);
    auto onAxis = [&](int i) { return v[size_t(i)].x < 1e-9 && v[size_t(i) + 1].x < 1e-9; };
    // A band's normal at one of its ends: shared with the next band when the turn is gentle, weighted by length, so long
    // flats stay flat and the short bands of a rounded edge carry the turn
    auto normalAt = [&](int band, bool end) {
        int o = band + (end ? 1 : -1);
        if (closed) o = (o + n) % n;
        const P2 a = nr[size_t(band)];
        if (o < 0 || o >= n || onAxis(o) || len[size_t(o)] <= 0) return a;
        const P2 b = nr[size_t(o)];
        if (a.x * b.x + a.y * b.y < lim) return a;
        const double x = a.x * len[size_t(band)] + b.x * len[size_t(o)], y = a.y * len[size_t(band)] + b.y * len[size_t(o)], l = std::hypot(x, y);
        return l > 1e-12 ? P2{x / l, y / l} : a;
    };
    for (int i = 0; i < n; ++i) {
        if (len[size_t(i)] < 1e-9 || onAxis(i)) continue;
        const P2 a = v[size_t(i)], b = v[size_t(i) + 1], na = normalAt(i, false), nb = normalAt(i, true);
        for (int s = 0; s < sides; ++s) {
            const double t0 = 2 * sj::kPi * s / sides, t1 = 2 * sj::kPi * (s + 1) / sides, tm = (t0 + t1) / 2;
            auto at = [&](const P2& p, const P2& m, double t) {
                const double q = flat ? tm : t;
                return Mesh::Corner{{p.x * std::cos(t), p.x * std::sin(t), p.y}, {m.x * std::cos(q), m.x * std::sin(q), m.y}};
            };
            const Mesh::Corner c00 = at(a, na, t0), c01 = at(a, na, t1), c10 = at(b, nb, t0), c11 = at(b, nb, t1);
            if (a.x > 1e-9) out.push_back({{c00, c01, c11}, 0});
            if (b.x > 1e-9) out.push_back({{c00, c11, c10}, 0});
        }
    }
    return out;
}

std::vector<Mesh::Tri> loftSurface(const std::vector<Section>& keys, const Vec3& up, int sides, int steps, double cap0, double cap1, bool open0, bool open1, double creaseDeg, bool flat) {
    const double last = double(keys.size() - 1);
    struct Ring { double u, along, inset; };   // along: past the point at u, on its tangent; inset: section made smaller
    std::vector<Ring> rings;
    auto least = [](const SpinePoint& s) { return std::min({s.side, s.front, s.back}); };
    // A rounded end: the straight part stops short by the radius, and two more rings turn the corner
    auto stop = [&](bool end, double cap) {
        const Vec3 tip = spineAt(keys, up, end ? last : 0).p;
        double lo = 0, hi = 0.9;   // within the end span
        for (int i = 0; i < 30; ++i) { const double m = (lo + hi) / 2; (norm(spineAt(keys, up, end ? last - m : m).p - tip) < cap ? lo : hi) = m; }
        return end ? last - hi : hi;
    };
    cap0 = open0 ? 0 : std::min(cap0, 0.98 * least(spineAt(keys, up, 0))); cap1 = open1 ? 0 : std::min(cap1, 0.98 * least(spineAt(keys, up, last)));
    const double u0 = cap0 > 0 ? stop(false, cap0) : 0, u1 = cap1 > 0 ? stop(true, cap1) : last;
    const double c45 = std::sqrt(0.5);
    if (cap0 > 0) { rings.push_back({u0, -cap0, cap0}); rings.push_back({u0, -cap0 * c45, cap0 * (1 - c45)}); }
    rings.push_back({u0, 0, 0});
    for (int i = 1; i < int(last) * steps; ++i) { const double u = double(i) / steps; if (u > u0 + 0.12 / steps && u < u1 - 0.12 / steps) rings.push_back({u, 0, 0}); }
    rings.push_back({u1, 0, 0});
    if (cap1 > 0) { rings.push_back({u1, cap1 * c45, cap1 * (1 - c45)}); rings.push_back({u1, cap1, cap1}); }

    auto point = [&](const Ring& r, double k) {   // k: 0..sides round the section
        SpinePoint s = spineAt(keys, up, r.u);
        const double t = 2 * sj::kPi * (k + 0.5) / sides, c = std::cos(t), q = std::sin(t);   // half a step round: a flat, not a ridge, at front and sides
        double x, y;
        const double b = q >= 0 ? s.front : s.back;
        if (s.corner >= 0) {   // each quarter of the points goes round one corner
            const double rr = std::min({s.corner, s.side, b}), m = std::fmod(k, sides / 4.0) / (sides / 4.0 - 1), a = std::clamp(m, 0.0, 1.0) * sj::kPi / 2;
            const int quarter = int(std::fmod(k, double(sides)) / (sides / 4.0));
            const double cx = std::cos(a), cy = std::sin(a), ex = quarter % 2 ? cy : cx, ey = quarter % 2 ? cx : cy;
            const double bb = quarter < 2 ? s.front : s.back;
            x = (quarter == 0 || quarter == 3 ? 1 : -1) * (s.side - rr + rr * ex); y = (quarter < 2 ? 1 : -1) * (bb - rr + rr * ey);
        } else {
            x = std::copysign(std::pow(std::fabs(c), 2 / s.power), c) * s.side; y = std::copysign(std::pow(std::fabs(q), 2 / s.power), q) * b;
        }
        if (r.inset > 0) { x *= (s.side - r.inset) / s.side; y *= (b - r.inset) / b; }
        return s.p + s.T * r.along + s.X * x + s.Y * y;
    };
    const int R = int(rings.size());
    std::vector<std::vector<Vec3>> P(static_cast<size_t>(R), std::vector<Vec3>(static_cast<size_t>(sides))), N = P, below = P, above = P;   // below, above: normals from the bands either side of a ring
    for (int i = 0; i < R; ++i) for (int k = 0; k < sides; ++k) P[size_t(i)][size_t(k)] = point(rings[size_t(i)], k);
    std::vector<Mesh::Tri> out;
    // Smooth normals, weighted by face size
    auto quad = [&](int i, int k, auto&& f) {
        const int k1 = (k + 1) % sides;
        const Vec3 &a = P[size_t(i)][size_t(k)], &b = P[size_t(i)][size_t(k1)], &c = P[size_t(i) + 1][size_t(k1)], &d = P[size_t(i) + 1][size_t(k)];
        f(i, k, k1, cross(c - a, d - b));
    };
    for (int i = 0; i + 1 < R; ++i) for (int k = 0; k < sides; ++k) quad(i, k, [&](int r, int a, int b, const Vec3& n) {
        for (int k2 : {a, b}) { above[size_t(r)][size_t(k2)] += n; below[size_t(r) + 1][size_t(k2)] += n; }
    });
    const double lim = std::cos(creaseDeg * sj::kDeg);
    for (int i = 0; i < R; ++i) for (int k = 0; k < sides; ++k) {
        Vec3 &u = above[size_t(i)][size_t(k)], &d = below[size_t(i)][size_t(k)];
        const Vec3 n = normalized(u + d);
        N[size_t(i)][size_t(k)] = n;
        const bool sharp = i > 0 && i + 1 < R && dot(normalized(u), normalized(d)) < lim;
        u = sharp ? normalized(u) : n; d = sharp ? normalized(d) : n;
    }
    auto cap = [&](int ring, bool end) {
        const SpinePoint s = spineAt(keys, up, rings[size_t(ring)].u);
        const Vec3 n = end ? s.T : -s.T;
        if ((end ? cap1 : cap0) > 0) for (Vec3& q : end ? below[size_t(ring)] : above[size_t(ring)]) q = n;
        if (flat) {   // no point in the middle: two triangles fewer
            const auto& q = P[size_t(ring)];
            for (int k = 1; k + 1 < sides; ++k) {
                if (end) out.push_back({{Mesh::Corner{q[0], n}, {q[size_t(k)], n}, {q[size_t(k) + 1], n}}, 0});
                else out.push_back({{Mesh::Corner{q[0], n}, {q[size_t(k) + 1], n}, {q[size_t(k)], n}}, 0});
            }
            return;
        }
        Vec3 mid;
        for (const Vec3& p : P[size_t(ring)]) mid += p / sides;
        for (int k = 0; k < sides; ++k) {
            const Vec3 &a = P[size_t(ring)][size_t(k)], &b = P[size_t(ring)][size_t((k + 1) % sides)];
            if (end) out.push_back({{Mesh::Corner{mid, n}, {a, n}, {b, n}}, 0}); else out.push_back({{Mesh::Corner{mid, n}, {b, n}, {a, n}}, 0});
        }
    };
    if (!open0) cap(0, false);
    if (!open1) cap(R - 1, true);
    for (int i = 0; i + 1 < R; ++i) for (int k = 0; k < sides; ++k) quad(i, k, [&](int r, int a, int b, const Vec3& face) {
        auto at = [&](int ring, int side, const auto& nr) { return Mesh::Corner{P[size_t(ring)][size_t(side)], nr[size_t(ring)][size_t(side)]}; };
        Mesh::Corner A = at(r, a, above), B = at(r, b, above), C = at(r + 1, b, below), D = at(r + 1, a, below);
        if (flat) A.n = B.n = C.n = D.n = normalized(face);
        out.push_back({{A, B, C}, 0}); out.push_back({{A, C, D}, 0});
    });
    return out;
}

} // namespace forge
