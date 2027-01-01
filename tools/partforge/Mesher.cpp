#include "Mesher.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <queue>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace forge {
namespace {

template <class F> void parallel(int n, F&& f) {
    // Few threads: whole bodies are meshed side by side already (meshPart), and the game or a build may be running too
    const int T = std::clamp(int(std::thread::hardware_concurrency()) / 4, 1, 4);
    std::atomic<int> next{0};
    std::vector<std::thread> th;
    for (int t = 0; t < T; ++t) th.emplace_back([&] { for (int i; (i = next++) < n;) f(i); });
    for (auto& t : th) t.join();
}

// Distance and direction to the surface, corrected for fields that aren't quite true distances
double trueDistance(const Field& f, const Vec3& p, Vec3* n = nullptr) {
    const Vec3 g = f.gradient(p);
    const double l = std::max(norm(g), 1e-3);
    if (n) *n = g / l;
    return f.d(p) / l;
}

// ---------------- Quadrics ----------------

struct Quadric {   // sum of squared distances to planes: p'Ap + 2b.p + c
    double a[6] = {0, 0, 0, 0, 0, 0};   // xx xy xz yy yz zz
    Vec3 b; double c = 0, w = 0;        // w: total weight
    void plane(const Vec3& n, double d, double w) {
        this->w += w;
        a[0] += w * n.x * n.x; a[1] += w * n.x * n.y; a[2] += w * n.x * n.z; a[3] += w * n.y * n.y; a[4] += w * n.y * n.z; a[5] += w * n.z * n.z;
        b += n * (w * d); c += w * d * d;
    }
    void add(const Quadric& o) { for (int i = 0; i < 6; ++i) a[i] += o.a[i]; b += o.b; c += o.c; w += o.w; }
    double at(const Vec3& p) const {
        return a[0] * p.x * p.x + 2 * a[1] * p.x * p.y + 2 * a[2] * p.x * p.z + a[3] * p.y * p.y + 2 * a[4] * p.y * p.z + a[5] * p.z * p.z + 2 * dot(b, p) + c;
    }
    // The minimum, moving from `from` only in directions the planes actually fix (so flat areas don't fly off)
    Vec3 minimum(const Vec3& from, double cut) const {
        double A[3][3] = {{a[0], a[1], a[2]}, {a[1], a[3], a[4]}, {a[2], a[4], a[5]}}, V[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        for (int sweep = 0; sweep < 12; ++sweep)
            for (int p = 0; p < 2; ++p) for (int q = p + 1; q < 3; ++q) {
                if (std::fabs(A[p][q]) < 1e-15) continue;
                const double th = (A[q][q] - A[p][p]) / (2 * A[p][q]), t = (th >= 0 ? 1 : -1) / (std::fabs(th) + std::sqrt(th * th + 1));
                const double cs = 1 / std::sqrt(t * t + 1), s = t * cs;
                for (int k = 0; k < 3; ++k) { const double x = A[k][p], y = A[k][q]; A[k][p] = cs * x - s * y; A[k][q] = s * x + cs * y; }
                for (int k = 0; k < 3; ++k) { const double x = A[p][k], y = A[q][k]; A[p][k] = cs * x - s * y; A[q][k] = s * x + cs * y; }
                for (int k = 0; k < 3; ++k) { const double x = V[k][p], y = V[k][q]; V[k][p] = cs * x - s * y; V[k][q] = s * x + cs * y; }
            }
        const Vec3 r = Vec3{a[0] * from.x + a[1] * from.y + a[2] * from.z, a[1] * from.x + a[3] * from.y + a[4] * from.z, a[2] * from.x + a[4] * from.y + a[5] * from.z} + b;
        const double top = std::max({A[0][0], A[1][1], A[2][2]});
        Vec3 out = from;
        for (int k = 0; k < 3; ++k) {
            if (A[k][k] < cut * top || A[k][k] < 1e-14) continue;
            const Vec3 e{V[0][k], V[1][k], V[2][k]};
            out -= e * (dot(e, r) / A[k][k]);
        }
        return out;
    }
};

struct IMesh { std::vector<Vec3> v; std::vector<std::array<int, 3>> f; std::vector<int> mat; };

// ---------------- Dual contouring ----------------
// One vertex per separate sheet of surface in a cell (as in dual marching cubes), so thin gaps and touching parts stay
// manifold, placed where the planes at the cell's edge crossings meet, so sharp edges and corners come out sharp.

IMesh contour(const Field& f, double h) {
    const Box3 b = f.box.grown(2.5 * h);
    const Vec3 ext = b.hi - b.lo;
    const int nx = int(std::ceil(ext.x / h)) + 1, ny = int(std::ceil(ext.y / h)) + 1, nz = int(std::ceil(ext.z / h)) + 1;
    if (double(nx) * ny * nz > 9e7) throw std::runtime_error("the grid is too fine for this size (raise detail=)");
    const Vec3 o = b.lo + Vec3{0.137, 0.211, 0.173} * (0.5 * h);   // off the round numbers parts are drawn on
    auto P = [&](int x, int y, int z) { return o + Vec3{x * h, y * h, z * h}; };
    auto id = [&](int x, int y, int z) { return (size_t(z) * ny + y) * nx + x; };
    std::vector<float> g(size_t(nx) * ny * nz);
    constexpr int B = 6;
    const int bz = (nz + B - 1) / B;
    parallel(bz, [&](int k) {
        for (int j = 0; j * B < ny; ++j) for (int i = 0; i * B < nx; ++i) {
            const int x1 = std::min(nx, (i + 1) * B), y1 = std::min(ny, (j + 1) * B), z1 = std::min(nz, (k + 1) * B);
            const double c = f.d(P(i * B, j * B, k * B) + Vec3{1, 1, 1} * (0.5 * (B - 1) * h));
            const bool far = std::fabs(c) > 2.2 * std::sqrt(3.0) * 0.5 * B * h;   // no surface in the block, with a wide margin
            for (int z = k * B; z < z1; ++z) for (int y = j * B; y < y1; ++y) for (int x = i * B; x < x1; ++x)
                g[id(x, y, z)] = far ? float(c) : float(f.d(P(x, y, z)));
        }
    });

    IMesh m;
    static const int E[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    static const int F[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};   // corners in ring order
    static int edgeOf[8][8]; static bool init = false;
    if (!init) { for (int e = 0; e < 12; ++e) edgeOf[E[e][0]][E[e][1]] = edgeOf[E[e][1]][E[e][0]] = e; init = true; }

    struct Cell { std::array<int, 12> v; };   // vertex index per cell edge, -1 when not crossed
    std::vector<std::unordered_map<size_t, Cell>> cells(static_cast<size_t>(nz));   // per layer
    std::vector<std::vector<Vec3>> verts(static_cast<size_t>(nz));
    parallel(nz - 1, [&](int z) {
        for (int y = 0; y + 1 < ny; ++y) for (int x = 0; x + 1 < nx; ++x) {
            float d[8]; int in = 0;
            for (int c = 0; c < 8; ++c) { d[c] = g[id(x + (c & 1), y + (c >> 1 & 1), z + (c >> 2))]; in |= (d[c] < 0) << c; }
            if (in == 0 || in == 255) continue;
            int group[12];
            for (int e = 0; e < 12; ++e) group[e] = ((in >> E[e][0]) & 1) != ((in >> E[e][1]) & 1) ? e : -1;
            auto root = [&](int e) { while (group[e] != e) e = group[e]; return e; };
            auto join = [&](int a, int c) { group[root(a)] = root(c); };
            for (const auto& q : F) {
                int cr[4], n = 0;
                for (int k = 0; k < 4; ++k) { const int e = edgeOf[q[k]][q[(k + 1) & 3]]; if (group[e] >= 0) cr[n++] = k; }
                auto eid = [&](int k) { return edgeOf[q[k & 3]][q[(k + 1) & 3]]; };
                if (n == 2) join(eid(cr[0]), eid(cr[1]));
                else if (n == 4)   // two inside corners diagonally opposite: keep them apart (both cells see the same face, so agree)
                    for (int k = 0; k < 4; ++k) if (in >> q[k] & 1) join(eid(k), eid(k + 3));
            }
            Cell cell; cell.v.fill(-1);
            for (int r = 0; r < 12; ++r) {
                if (group[r] != r) continue;
                Quadric q; Vec3 mean; int n = 0;
                for (int e = 0; e < 12; ++e) {
                    if (group[e] < 0 || root(e) != r) continue;
                    auto cp = [&](int c) { return P(x + (c & 1), y + (c >> 1 & 1), z + (c >> 2)); };
                    Vec3 a = cp(E[e][0]), c = cp(E[e][1]);
                    if (d[E[e][0]] >= 0) std::swap(a, c);          // a inside
                    // False position with halving (Illinois): a few evaluations where bisection takes eighteen
                    double da = std::min(-1e-12, f.d(a)), dc = std::max(1e-12, f.d(c));
                    Vec3 p = (a + c) * 0.5;
                    for (int it = 0, kept = 0; it < 10; ++it) {
                        p = a + (c - a) * (da / (da - dc));
                        const double dp = f.d(p);
                        if (std::fabs(dp) < 1e-5 * h) break;
                        if (dp < 0) { a = p; da = dp; if (kept == 1) dc /= 2; kept = 1; } else { c = p; dc = dp; if (kept == -1) da /= 2; kept = -1; }
                    }
                    const Vec3 nrm = normalized(f.gradient(p, h * 1e-3));
                    q.plane(nrm, -dot(nrm, p), 1);
                    mean += p; ++n;
                }
                mean = mean / n;
                Vec3 p = q.minimum(mean, 0.08);
                const Vec3 lo = P(x, y, z), hi = P(x + 1, y + 1, z + 1);
                p = {std::clamp(p.x, lo.x, hi.x), std::clamp(p.y, lo.y, hi.y), std::clamp(p.z, lo.z, hi.z)};
                const int vi = int(verts[size_t(z)].size());
                verts[size_t(z)].push_back(p);
                for (int e = 0; e < 12; ++e) if (group[e] >= 0 && root(e) == r) cell.v[size_t(e)] = vi;
            }
            cells[size_t(z)].emplace(size_t(y) * nx + x, cell);
        }
    });
    std::vector<int> base(size_t(nz) + 1, 0);
    for (int z = 0; z < nz; ++z) { base[size_t(z) + 1] = base[size_t(z)] + int(verts[size_t(z)].size()); m.v.insert(m.v.end(), verts[size_t(z)].begin(), verts[size_t(z)].end()); }
    // A quad around every crossed grid edge
    const int st[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const int eAt[3][2][2] = {{{0, 1}, {2, 3}}, {{4, 5}, {6, 7}}, {{8, 9}, {10, 11}}};   // [axis][second offset][first offset] -> cell edge
    for (int z = 1; z + 1 < nz; ++z) for (int y = 1; y + 1 < ny; ++y) for (int x = 1; x + 1 < nx; ++x)
        for (int ax = 0; ax < 3; ++ax) {
            const bool a = g[id(x, y, z)] < 0, c = g[id(x + st[ax][0], y + st[ax][1], z + st[ax][2])] < 0;
            if (a == c) continue;
            const int u = ax == 0 ? 1 : 0, w = ax == 2 ? 1 : 2;   // the other two axes, in ascending order
            int q[4];
            const int ring[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
            for (int k = 0; k < 4; ++k) {   // the edge sits at offset 1 - ring in the neighbouring cell
                int cxyz[3] = {x, y, z};
                cxyz[u] -= 1 - ring[k][0]; cxyz[w] -= 1 - ring[k][1];
                const Cell& cl = cells[size_t(cxyz[2])].at(size_t(cxyz[1]) * nx + cxyz[0]);
                q[k] = base[size_t(cxyz[2])] + cl.v[size_t(eAt[ax][1 - ring[k][1]][1 - ring[k][0]])];
            }
            const bool flip = (ax == 1) == a;   // outward: from inside to outside along the axis
            if (flip) std::swap(q[1], q[3]);
            const bool diag = norm2(m.v[size_t(q[0])] - m.v[size_t(q[2])]) <= norm2(m.v[size_t(q[1])] - m.v[size_t(q[3])]);
            auto tri = [&](int i, int j, int k) { if (i != j && j != k && i != k) m.f.push_back({i, j, k}); };
            if (diag) { tri(q[0], q[1], q[2]); tri(q[0], q[2], q[3]); }
            else { tri(q[0], q[1], q[3]); tri(q[1], q[2], q[3]); }
        }
    m.mat.assign(m.f.size(), 0);
    return m;
}

// ---------------- Paint seams ----------------
// Splits triangles where a region's surface crosses them, so the colour changes along a clean line.

void cutSeam(IMesh& m, const Field& f, const Paint& paint, double h) {
    const Field& g = *paint.region;
    std::vector<double> s(m.v.size());
    auto toSeam = [&](Vec3 p) {   // onto both surfaces
        for (int i = 0; i < 6; ++i) {
            Vec3 n1, n2;
            const double d1 = trueDistance(f, p, &n1), d2 = trueDistance(g, p, &n2);
            const double c = dot(n1, n2), det = 1 - c * c;
            if (det < 0.02) return p - n1 * d1;
            p -= n1 * ((d1 - c * d2) / det) + n2 * ((d2 - c * d1) / det);
        }
        return p;
    };
    std::vector<std::vector<int>> round(m.v.size());
    for (size_t i = 0; i < m.f.size(); ++i) for (int v : m.f[i]) round[size_t(v)].push_back(int(i));
    auto folds = [&](size_t v, Vec3 to) {   // would moving it turn a face over, or flatten it? On a plate nothing later would mend that
        for (int o : round[v]) {
            Vec3 a[3], b[3];
            for (size_t k = 0; k < 3; ++k) { a[k] = m.v[size_t(m.f[size_t(o)][k])]; b[k] = m.f[size_t(o)][k] == int(v) ? to : a[k]; }
            const Vec3 n0 = cross(a[1] - a[0], a[2] - a[0]), n1 = cross(b[1] - b[0], b[2] - b[0]);
            if (dot(n0, n1) < 0.5 * norm(n0) * norm(n1) || norm(n1) < 0.1 * norm(n0)) return true;
        }
        return false;
    };
    for (size_t i = 0; i < m.v.size(); ++i) {
        s[i] = g.d(m.v[i]);
        if (std::fabs(s[i]) < 0.28 * h) {   // nearly on the seam: move it there rather than cut a sliver
            const Vec3 q = toSeam(m.v[i]);
            if (norm(q - m.v[i]) < 0.45 * h && !folds(i, q)) { m.v[i] = q; s[i] = 0; }
        }
    }
    std::unordered_map<uint64_t, int> cut;
    auto mid = [&](int a, int b) {
        const uint64_t key = (uint64_t(std::min(a, b)) << 32) | uint32_t(std::max(a, b));
        auto it = cut.find(key);
        if (it != cut.end()) return it->second;
        // Where the edge itself crosses. Moving the point off the edge, onto the exact seam, folded the faces beside it
        const Vec3 pa = m.v[size_t(a)], ab = m.v[size_t(b)] - pa;
        double lo = 0, hi = 1;
        for (int k = 0; k < 24; ++k) { const double t = (lo + hi) / 2; ((g.d(pa + ab * t) < 0) == (s[size_t(a)] < 0) ? lo : hi) = t; }
        m.v.push_back(pa + ab * ((lo + hi) / 2));
        s.push_back(0);
        return cut[key] = int(m.v.size()) - 1;
    };
    std::vector<std::array<int, 3>> out; std::vector<int> mat;
    for (size_t i = 0; i < m.f.size(); ++i) {
        const auto t = m.f[i];
        auto put = [&](int a, int b, int c, bool in) { out.push_back({a, b, c}); mat.push_back(in ? paint.material : m.mat[i]); };
        int pos = 0, neg = 0;
        for (int v : t) { pos += s[size_t(v)] > 0; neg += s[size_t(v)] < 0; }
        if (!pos || !neg) {
            bool in = neg > 0;
            if (!pos && !neg) in = g.d((m.v[size_t(t[0])] + m.v[size_t(t[1])] + m.v[size_t(t[2])]) / 3) < 0;
            put(t[0], t[1], t[2], in);
            continue;
        }
        for (int k = 0; k < 3; ++k) {
            const int a = t[size_t(k)], b = t[size_t((k + 1) % 3)], c = t[size_t((k + 2) % 3)];
            const double sa = s[size_t(a)], sb = s[size_t(b)], sc = s[size_t(c)];
            if (sa == 0 && sb * sc < 0) { const int q = mid(b, c); put(a, b, q, sb < 0); put(a, q, c, sc < 0); break; }
            if (sa != 0 && sa * sb < 0 && sa * sc < 0) {   // a alone on its side
                const int q = mid(a, b), r = mid(a, c);
                put(a, q, r, sa < 0); put(q, b, c, sb < 0); put(q, c, r, sb < 0);
                break;
            }
        }
    }
    m.f = std::move(out); m.mat = std::move(mat);
}

// ---------------- Simplification ----------------

class Simplifier {
public:
    Simplifier(IMesh& m, const Field& f, const std::vector<Paint>& paints, double tol, double cell) : m_(m), f_(f), paints_(paints), tol_(tol), near_(4 * cell) {
        const size_t n = m.v.size();
        q_.resize(n); faces_.resize(n); stamp_.assign(n, 0); seam_.assign(n, 0); dead_.assign(m.f.size(), 0);
        for (size_t i = 0; i < m.f.size(); ++i) for (int v : m.f[i]) faces_[size_t(v)].push_back(int(i));
        for (size_t i = 0; i < m.f.size(); ++i) {
            const auto& t = m.f[i];
            const Vec3 c = cross(at(t[1]) - at(t[0]), at(t[2]) - at(t[0]));
            const double area = norm(c);
            if (area < 1e-16) continue;
            const Vec3 nr = c / area;
            for (int v : t) q_[size_t(v)].plane(nr, -dot(nr, at(t[0])), area);
            for (int k = 0; k < 3; ++k) {   // seams also hold their line: a plane standing on the edge
                const int a = t[size_t(k)], b = t[size_t((k + 1) % 3)];
                if (a > b) continue;
                const int o = across(int(i), a, b);
                if (o >= 0 && m.mat[size_t(o)] == m.mat[i]) continue;
                const Vec3 e = at(b) - at(a), w = normalized(cross(e, nr));
                const double wgt = 4 * norm2(e);
                for (int v : {a, b}) { q_[size_t(v)].plane(w, -dot(w, at(a)), wgt); ++seam_[size_t(v)]; }
            }
        }
        alive_ = int(m.f.size());
    }

    int alive() const { return alive_; }
    void loosen(double k) { tol_ *= k; run(); }
    void run() {
        for (size_t i = 0; i < m_.f.size(); ++i) if (!dead_[i]) for (int k = 0; k < 3; ++k) push(m_.f[i][size_t(k)], m_.f[i][size_t((k + 1) % 3)]);
        drain();
    }
    void compact() {
        IMesh o; std::vector<int> remap(m_.v.size(), -1);
        for (size_t i = 0; i < m_.f.size(); ++i) {
            if (dead_[i]) continue;
            std::array<int, 3> t{};
            for (size_t k = 0; k < 3; ++k) { int& r = remap[size_t(m_.f[i][k])]; if (r < 0) { r = int(o.v.size()); o.v.push_back(at(m_.f[i][k])); } t[k] = r; }
            o.f.push_back(t); o.mat.push_back(m_.mat[i]);
        }
        m_ = std::move(o);
    }

private:
    struct Item { double cost, off; int a, b; unsigned sa, sb; Vec3 p; // Ties (flat faces collapse at no cost) break by vertex, not by the standard library's heap, so every platform builds
    // the same mesh
    bool operator<(const Item& o) const { return cost != o.cost ? cost > o.cost : a != o.a ? a > o.a : b > o.b; } };
    const Vec3& at(int v) const { return m_.v[size_t(v)]; }
    static bool has(const std::array<int, 3>& t, int v) { return t[0] == v || t[1] == v || t[2] == v; }
    int across(int face, int a, int b) const { for (int o : faces_[size_t(a)]) if (o != face && !dead_[size_t(o)] && has(m_.f[size_t(o)], b)) return o; return -1; }

    void push(int a, int b) {
        if (a > b) std::swap(a, b);
        int shared = 0, mats[2] = {0, 0};
        for (int o : faces_[size_t(a)]) if (!dead_[size_t(o)] && has(m_.f[size_t(o)], b)) { if (shared < 2) mats[shared] = m_.mat[size_t(o)]; ++shared; }
        if (shared != 2) return;
        const bool onSeam = mats[0] != mats[1];
        const int sa = seam_[size_t(a)], sb = seam_[size_t(b)];
        if (sa && sb && !onSeam) return;              // would weld two seams together
        if ((sa && sa != 2) || (sb && sb != 2)) return;   // where seams meet: fixed
        Quadric q = q_[size_t(a)]; q.add(q_[size_t(b)]);
        const Vec3 mid = (at(a) + at(b)) * 0.5;
        Vec3 best;
        if (sa && !sb) best = at(a);
        else if (sb && !sa) best = at(b);
        else {
            best = q.minimum(mid, 1e-3);
            if (norm(best - mid) > 1.0 * norm(at(a) - at(b))) best = mid;
            for (const Vec3& c : {mid, at(a), at(b)}) if (q.at(c) < q.at(best) - 1e-18) best = c;
        }
        // The small length term evens out triangle sizes on flat areas, where every position costs nothing
        const double cost = std::max(0.0, q.at(best)) + 1e-7 * norm2(at(a) - at(b)) * norm2(at(a) - at(b));
        heap_.push({cost, std::sqrt(std::max(0.0, q.at(best)) / std::max(q.w, 1e-30)), a, b, stamp_[size_t(a)], stamp_[size_t(b)], best});
    }

    bool fits(const Vec3& p) const { return std::fabs(trueDistance(f_, p)) <= tol_; }

    bool allowed(const Item& it) const {
        // Link condition: the only vertices next to both ends are the two opposite the edge, or the mesh would pinch
        std::vector<int> na, nb;
        for (int o : faces_[size_t(it.a)]) for (int v : m_.f[size_t(o)]) if (v != it.a) na.push_back(v);
        for (int o : faces_[size_t(it.b)]) for (int v : m_.f[size_t(o)]) if (v != it.b) nb.push_back(v);
        for (auto* n : {&na, &nb}) { std::sort(n->begin(), n->end()); n->erase(std::unique(n->begin(), n->end()), n->end()); }
        int common = 0;
        for (int v : na) common += std::binary_search(nb.begin(), nb.end(), v);
        if (common != 2) return false;
        // While triangles are still about the size of the grid, planes that all but agree are proof enough. Measuring against
        // the field is for the larger ones, where it matters (this halves the time)
        const bool measure = it.off > 0.1 * tol_ || std::any_of(na.begin(), na.end(), [&](int v) { return norm2(at(v) - it.p) > near_ * near_; }) ||
                             std::any_of(nb.begin(), nb.end(), [&](int v) { return norm2(at(v) - it.p) > near_ * near_; });
        if (measure && !fits(it.p)) return false;
        for (int side = 0; side < 2; ++side) {
            const int v = side ? it.b : it.a, other = side ? it.a : it.b;
            for (int o : faces_[size_t(v)]) {
                const auto& t = m_.f[size_t(o)];
                if (has(t, other)) continue;
                Vec3 c[3], was[3];
                for (int k = 0; k < 3; ++k) { was[k] = at(t[size_t(k)]); c[k] = t[size_t(k)] == v ? it.p : was[k]; }
                const Vec3 n0 = cross(was[1] - was[0], was[2] - was[0]), n1 = cross(c[1] - c[0], c[2] - c[0]);
                const double l1 = norm(n1), l0 = norm(n0);
                const double e1 = std::max({norm2(c[1] - c[0]), norm2(c[2] - c[1]), norm2(c[0] - c[2])}), e0 = std::max({norm2(was[1] - was[0]), norm2(was[2] - was[1]), norm2(was[0] - was[2])});
                if (l1 < 0.02 * e1 && l1 * e0 < 1.0001 * l0 * e1) return false;        // no new slivers
                if (l0 > 1e-14 && dot(n0, n1) < (measure ? 0.1 : 0.8) * l0 * l1) return false;
                int k = 0;
                while (t[size_t(k)] != v) ++k;
                const int vb = t[size_t((k + 1) % 3)];
                const Vec3 y = c[(k + 1) % 3];
                if (measure) {
                    // Distance and direction at the middle, from four samples round it
                    const Vec3 ctr = (c[0] + c[1] + c[2]) / 3;
                    constexpr double e = 2e-6;
                    const double s1 = f_.d(ctr + Vec3{e, -e, -e}), s2 = f_.d(ctr + Vec3{-e, -e, e}), s3 = f_.d(ctr + Vec3{-e, e, -e}), s4 = f_.d(ctr + Vec3{e, e, e});
                    const Vec3 g0 = Vec3{s1 - s2 - s3 + s4, -s1 - s2 + s3 + s4, -s1 + s2 - s3 + s4} / (4 * e);
                    const double slope = std::max(norm(g0), 1e-3);
                    const Vec3 g = g0 / slope;
                    if (std::fabs(s1 + s2 + s3 + s4) > 4 * tol_ * slope) return false;
                    if (l1 > 0 && dot(n1, g) < 0.6 * l1) return false;                     // must face the way the surface does
                    // The edge leaving the moved vertex. The one coming in belongs to the next face round, and the far one hasn't
                    // changed, so each new edge is measured once
                    for (double w : {0.5, 0.25, 0.75}) if (std::fabs(f_.d(it.p * w + y * (1 - w))) > tol_ * slope) return false;
                }
                if (seam_[size_t(v)] && seam_[size_t(vb)]) {   // a seam edge must also stay on its line
                    const int q = across(o, v, vb);
                    if (q >= 0 && m_.mat[size_t(q)] != m_.mat[size_t(o)] && !onLine((it.p + y) * 0.5, m_.mat[size_t(o)], m_.mat[size_t(q)])) return false;
                }
            }
        }
        return true;
    }
    bool onLine(const Vec3& p, int ma, int mb) const {
        for (const Paint& s : paints_) if ((s.material == ma || s.material == mb) && std::fabs(trueDistance(*s.region, p)) <= 1.5 * tol_) return true;
        return false;
    }

    void drain() {
        while (!heap_.empty()) {
            const Item it = heap_.top(); heap_.pop();
            if (stamp_[size_t(it.a)] != it.sa || stamp_[size_t(it.b)] != it.sb || faces_[size_t(it.a)].empty() || faces_[size_t(it.b)].empty()) continue;
            if (!allowed(it)) continue;
            const bool aOn = seam_[size_t(it.a)], bOn = seam_[size_t(it.b)];
            auto& fa = faces_[size_t(it.a)]; auto& fb = faces_[size_t(it.b)];
            for (int o : fb) {
                auto& t = m_.f[size_t(o)];
                if (has(t, it.a)) {
                    dead_[size_t(o)] = 1; --alive_;
                    for (int v : t) if (v != it.b) { auto& l = faces_[size_t(v)]; l.erase(std::remove(l.begin(), l.end(), o), l.end()); }
                } else {
                    for (int& v : t) if (v == it.b) v = it.a;
                    fa.push_back(o);
                }
            }
            fb.clear();
            m_.v[size_t(it.a)] = it.p;
            q_[size_t(it.a)].add(q_[size_t(it.b)]);
            seam_[size_t(it.a)] = aOn || bOn ? 2 : 0;
            ++stamp_[size_t(it.a)]; ++stamp_[size_t(it.b)];
            std::vector<int> ring;   // in order, for the same reason
            for (int o : fa) for (int v : m_.f[size_t(o)]) if (v != it.a) ring.push_back(v);
            std::sort(ring.begin(), ring.end()); ring.erase(std::unique(ring.begin(), ring.end()), ring.end());
            for (int v : ring) push(it.a, v);
        }
    }

    IMesh& m_; const Field& f_; const std::vector<Paint>& paints_; double tol_, near_;
    std::vector<Quadric> q_;
    std::vector<std::vector<int>> faces_;
    std::vector<unsigned> stamp_;
    std::vector<int> seam_;
    std::vector<char> dead_;
    std::priority_queue<Item> heap_;
    int alive_ = 0;
};

// ---------------- Normals ----------------
// Each corner takes the surface's own normal a little way in from the vertex (so at a sharp edge each face gets its own
// side's). Corners at a vertex within the crease angle share one, weighted by face size: large flat faces stay flat, and the
// fillets between them carry the turn.

void shade(const IMesh& m, const Field& f, double creaseDeg, Mesh& out) {
    const double lim = std::cos(creaseDeg * sj::kDeg);
    std::vector<std::vector<std::pair<int, int>>> at(m.v.size());
    std::vector<std::array<Vec3, 3>> n(m.f.size());
    std::vector<double> area(m.f.size());
    for (size_t i = 0; i < m.f.size(); ++i) {
        const auto& t = m.f[i];
        const Vec3 p[3] = {m.v[size_t(t[0])], m.v[size_t(t[1])], m.v[size_t(t[2])]}, c = (p[0] + p[1] + p[2]) / 3;
        const Vec3 fn = cross(p[1] - p[0], p[2] - p[0]);
        area[i] = norm(fn);
        // The triangle's middle: a corner sitting on a sharp edge can sample the face beyond it, so one that disagrees with
        // the middle by more than the crease, where the middle agrees with the flat triangle, takes the middle's
        const Vec3 gc = normalized(f.gradient(c), normalized(fn));
        const bool middleFlat = dot(gc, normalized(fn)) >= lim;
        for (size_t k = 0; k < 3; ++k) {
            Vec3 g = normalized(f.gradient(p[k] + (c - p[k]) * 0.12), normalized(fn));
            if (middleFlat && dot(g, gc) < lim) g = gc;
            if (dot(g, fn) < 0.25 * area[i]) g = normalized(fn);
            n[i][k] = g;
            at[size_t(t[k])].push_back({int(i), int(k)});
        }
    }
    out.tris.resize(m.f.size());
    for (size_t v = 0; v < at.size(); ++v)
        for (const auto& [i, k] : at[v]) {
            Vec3 s;
            for (const auto& [j, l] : at[v]) if (dot(n[size_t(i)][size_t(k)], n[size_t(j)][size_t(l)]) >= lim) s += n[size_t(j)][size_t(l)] * (area[size_t(j)] + 1e-12);
            out.tris[size_t(i)].c[size_t(k)] = {m.v[v], normalized(s, n[size_t(i)][size_t(k)])};
        }
    for (size_t i = 0; i < m.f.size(); ++i) out.tris[i].material = m.mat[i];
}

} // namespace

struct Mesher::Impl {
    const Field& f; const std::vector<Paint>& paints; MeshOptions opt;
    IMesh m; Mesh out;
    std::unique_ptr<Simplifier> s;
};

Mesher::Mesher(const Field& f, const std::vector<Paint>& paints, MeshOptions opt) {
    if (f.box.empty()) throw std::runtime_error("the body is empty");
    const double diag = norm(f.box.hi - f.box.lo);
    if (diag > 500) throw std::runtime_error("the body has no limits (a plane needs something to cut)");
    if (opt.detail <= 0) opt.detail = diag / 110;
    if (opt.tolerance <= 0) opt.tolerance = std::min(diag / 900, 0.2 * opt.detail);
    opt.tolerance /= opt.density;
    i_.reset(new Impl{f, paints, opt, contour(f, opt.detail), {}, nullptr});
    if (i_->m.f.empty()) throw std::runtime_error("the body has no surface (features smaller than detail= are lost)");
    for (const Paint& p : paints) cutSeam(i_->m, f, p, opt.detail);
    i_->out.detail = opt.detail; i_->out.tolerance = opt.tolerance;
    i_->out.denseTriangles = int(i_->m.f.size());
    i_->s = std::make_unique<Simplifier>(i_->m, f, paints, opt.tolerance, opt.detail);
    i_->s->run();
    if (opt.maxTriangles > 0) for (int k = 0; k < 14 && triangles() > opt.maxTriangles; ++k) loosen(1.35);
}
Mesher::~Mesher() = default;
int Mesher::triangles() const { return i_->s->alive(); }
void Mesher::loosen(double k) { i_->out.tolerance *= k; i_->s->loosen(k); }
Mesh meshField(const Field& f, const std::vector<Paint>& paints, MeshOptions opt) { return Mesher(f, paints, opt).finish(); }

Mesh Mesher::finish() {
    const Field& f = i_->f;
    IMesh& m = i_->m; Mesh& out = i_->out;
    i_->s->compact();
    std::unordered_map<uint64_t, int> edges;
    for (const auto& t : m.f) for (size_t k = 0; k < 3; ++k) {
        const int a = t[k], b = t[(k + 1) % 3];
        edges[(uint64_t(std::min(a, b)) << 32) | uint32_t(std::max(a, b))] += a < b ? 1 : 0x10000;
    }
    for (const auto& [e, n] : edges) if ((n & 0xffff) != (n >> 16)) ++out.openEdges;   // as many faces one way as the other
    for (const auto& t : m.f) {
        const Vec3 &a = m.v[size_t(t[0])], &b = m.v[size_t(t[1])], &c = m.v[size_t(t[2])];
        for (const Vec3& p : {(a + b + c) / 3, (a + b) * 0.5, (b + c) * 0.5, (a + c) * 0.5}) out.deviation = std::max(out.deviation, std::fabs(trueDistance(f, p)));
    }
    shade(m, f, i_->opt.crease, out);
    return out;
}

} // namespace forge
