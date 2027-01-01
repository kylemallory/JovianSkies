// Leaves out the triangles nobody can see from outside a part: where rings, tubes and blocks run into each other, whatever is
// buried. It asks the question directly, by looking outward from many points on each triangle, so it needs no closed solids.
#include "Build.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace forge {
namespace {

struct Tri { Vec3 a, e1, e2, n; };

struct Tree {
    struct Node { Vec3 lo, hi; int left = -1, first = 0, count = 0; };   // left: the first of two children. -1: a leaf
    std::vector<Tri> tris;
    std::vector<Node> nodes;

    explicit Tree(std::vector<Tri> t) : tris(std::move(t)) { nodes.reserve(tris.size() * 2 + 1); nodes.emplace_back(); split(0, 0, int(tris.size())); }
    static double at(const Vec3& v, int k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }
    void split(int node, int first, int count) {
        Vec3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
        for (int i = first; i < first + count; ++i) for (const Vec3& p : {tris[size_t(i)].a, tris[size_t(i)].a + tris[size_t(i)].e1, tris[size_t(i)].a + tris[size_t(i)].e2}) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
        const Vec3 pad{1e-7, 1e-7, 1e-7};   // flat boxes still have an inside
        nodes[size_t(node)] = {lo - pad, hi + pad, -1, first, count};
        if (count <= 4) return;
        const Vec3 d = hi - lo;
        const int k = d.x >= d.y && d.x >= d.z ? 0 : d.y >= d.z ? 1 : 2, half = count / 2;
        std::nth_element(tris.begin() + first, tris.begin() + first + half, tris.begin() + first + count,
                         [k](const Tri& p, const Tri& q) { return at(p.a, k) * 3 + at(p.e1, k) + at(p.e2, k) < at(q.a, k) * 3 + at(q.e1, k) + at(q.e2, k); });
        const int left = int(nodes.size());
        nodes.emplace_back(); nodes.emplace_back();
        nodes[size_t(node)].left = left;
        split(left, first, half);
        split(left + 1, first + half, count - half);
    }
    static bool hit(const Tri& t, const Vec3& o, const Vec3& d) {
        const Vec3 p = cross(d, t.e2);
        const double det = dot(t.e1, p);
        if (std::fabs(det) < 1e-16) return false;
        const double k = 1 / det;
        const Vec3 s = o - t.a;
        const double u = dot(s, p) * k;
        if (u < 0 || u > 1) return false;
        const Vec3 r = cross(s, t.e1);
        const double v = dot(d, r) * k;
        return v >= 0 && u + v <= 1 && dot(t.e2, r) * k > 0;
    }
    // Is the view from `o` along `d` shut off? By either side of a triangle: the game and the preview draw both
    // `last` is the triangle that blocked the view a moment ago: from a point close by, it usually does again
    bool blocked(const Vec3& o, const Vec3& d, int& last) const {
        if (last >= 0 && hit(tris[size_t(last)], o, d)) return true;
        int stack[64], top = 0;
        stack[top++] = 0;
        const Vec3 inv{1 / d.x, 1 / d.y, 1 / d.z};
        while (top) {
            const Node& q = nodes[size_t(stack[--top])];
            double t0 = 0, t1 = 1e30;
            for (int k = 0; k < 3; ++k) {
                double a = (at(q.lo, k) - at(o, k)) * at(inv, k), b = (at(q.hi, k) - at(o, k)) * at(inv, k);
                if (a > b) std::swap(a, b);
                t0 = std::max(t0, a); t1 = std::min(t1, b);
            }
            if (t0 > t1) continue;
            if (q.left >= 0) { stack[top++] = q.left; stack[top++] = q.left + 1; continue; }
            for (int i = q.first; i < q.first + q.count; ++i) if (hit(tris[size_t(i)], o, d)) { last = i; return true; }
        }
        return false;
    }
};

// Sets of evenly spread directions, each set turned a little from the last. Neighbouring points use different sets, so together
// they look in many more directions than one point does
using Directions = std::vector<std::vector<Vec3>>;
Directions directions(int sets, int n) {
    Directions all;
    for (int s = 0; s < sets; ++s) {
        std::vector<Vec3> d;
        for (int i = 0; i < n; ++i) { const double z = 1 - 2 * (i + (s + 0.5) / sets) / n, r = std::sqrt(std::max(0.0, 1 - z * z)), a = i * 2.399963 + 0.37 + s * 0.91; d.push_back({r * std::cos(a), r * std::sin(a), z}); }
        all.push_back(std::move(d));
    }
    return all;
}

// step: how far apart the points on the triangle are
bool seen(const Tri& t, const Tree& tree, const Directions& dirs, double step, int most) {
    const auto parts = [&](const Vec3& e) { return std::clamp(int(std::ceil(norm(e) / step)), 2, most); };
    const int mu = parts(t.e1), mv = parts(t.e2);
    size_t set = 0;
    std::vector<int> last(dirs[0].size(), -1);
    for (int i = 0; i <= mu; ++i) for (int j = 0; j <= mv; ++j) {   // a grid over the triangle, drawn in slightly from its edges
        const double fu = double(i) / mu, fv = double(j) / mv;
        if (fu + fv > 1 + 1e-9) break;
        const double in = 0.97, u = in * fu + (1 - in) / 3, v = in * fv + (1 - in) / 3;
        const Vec3 at = t.a + t.e1 * u + t.e2 * v;
        const std::vector<Vec3>& look = dirs[set++ % dirs.size()];
        for (size_t q = 0; q < look.size(); ++q) {   // from whichever side of the triangle this direction leaves
            const double k = dot(look[q], t.n);
            if (std::fabs(k) > 0.02 && !tree.blocked(at + t.n * (k > 0 ? 2e-4 : -2e-4), look[q], last[q])) return true;
        }
    }
    return false;
}

} // namespace

int dropHidden(Built& b, bool quick) {
    int dropped = 0;
    std::vector<Tri> each[3];
    std::vector<Tri> walls[3];
    for (int v = 0; v < 3; ++v) for (const auto& [name, m] : b.geo[v]) for (size_t i = 0; i + 23 < m.data.size(); i += 24) {
        const float* d = &m.data[i];
        Tri t; t.a = {d[0], d[1], d[2]}; t.e1 = Vec3{d[8], d[9], d[10]} - t.a; t.e2 = Vec3{d[16], d[17], d[18]} - t.a; t.n = normalized(cross(t.e1, t.e2));
        each[v].push_back(t);
        if (name != "Glass" && name != "TintedGlass") walls[v].push_back(t);
    }
    const Directions few = directions(1, 96), many = directions(8, 160);
    const double size = std::max({b.hi.x() - b.lo.x(), b.hi.y() - b.lo.y(), b.hi.z() - b.lo.z()});
    for (int v = 0; v < 3; ++v) {
        if (each[v].empty()) continue;
        std::vector<Tri> w = walls[0];   // what is drawn whenever this is
        if (v) w.insert(w.end(), walls[v].begin(), walls[v].end());
        if (w.empty()) continue;
        const Tree tree(std::move(w));
        std::vector<char> keep(each[v].size(), 0);
        std::atomic<size_t> next{0};
        std::vector<std::thread> workers;
        for (int k = std::clamp(int(std::thread::hardware_concurrency()) / 3, 1, 6); k > 0; --k) workers.emplace_back([&] {
            for (size_t i; (i = next++) < keep.size();)   // most are seen at a glance; make sure of the rest
                keep[i] = seen(each[v][i], tree, few, size / 20, 5) || (!quick && seen(each[v][i], tree, many, size / 80, 20)); });
        for (std::thread& t : workers) t.join();
        size_t at = 0;
        for (auto it = b.geo[v].begin(); it != b.geo[v].end();) {
            MeshData kept;
            for (size_t i = 0; i + 23 < it->second.data.size(); i += 24, ++at) {
                if (keep[at]) kept.data.insert(kept.data.end(), it->second.data.begin() + std::ptrdiff_t(i), it->second.data.begin() + std::ptrdiff_t(i) + 24);
                else ++dropped;
            }
            it->second = std::move(kept);
            it = it->second.empty() ? b.geo[v].erase(it) : std::next(it);
        }
    }
    b.triangles -= dropped;
    return dropped;
}

} // namespace forge
