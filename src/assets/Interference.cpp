#include "assets/Interference.h"
#include <QVector3D>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace sj::asset {
namespace {

using Tri = std::array<QVector3D, 3>;

struct Box {
    QVector3D lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    void add(const QVector3D& p) {
        lo = QVector3D(std::min(lo.x(), p.x()), std::min(lo.y(), p.y()), std::min(lo.z(), p.z()));
        hi = QVector3D(std::max(hi.x(), p.x()), std::max(hi.y(), p.y()), std::max(hi.z(), p.z()));
    }
    bool overlaps(const Box& o, float m) const {   // m: how far they must overlap to count (touching is fine)
        return lo.x() + m < o.hi.x() && o.lo.x() + m < hi.x() && lo.y() + m < o.hi.y() && o.lo.y() + m < hi.y() && lo.z() + m < o.hi.z() &&
               o.lo.z() + m < hi.z();
    }
};

Box boxOf(const Tri& t) {
    Box b;
    for (const QVector3D& p : t) b.add(p);
    return b;
}

// Does segment p-q pass through the inside of triangle t? (Moller-Trumbore, with margins so that parts which only
// touch along a face or an edge don't count.)
bool segmentHits(const QVector3D& p, const QVector3D& q, const Tri& t) {
    const QVector3D d = q - p, e1 = t[1] - t[0], e2 = t[2] - t[0];
    const QVector3D h = QVector3D::crossProduct(d, e2);
    const float a = QVector3D::dotProduct(e1, h);
    if (std::fabs(a) < 1e-9f) return false;   // parallel (coplanar contact is touching, not passing through)
    const float f = 1 / a;
    const QVector3D s = p - t[0];
    const float u = f * QVector3D::dotProduct(s, h);
    if (u < 1e-4f || u > 1 - 1e-4f) return false;
    const QVector3D qq = QVector3D::crossProduct(s, e1);
    const float v = f * QVector3D::dotProduct(d, qq);
    if (v < 1e-4f || u + v > 1 - 1e-4f) return false;
    const float w = f * QVector3D::dotProduct(e2, qq);
    return w > 1e-3f && w < 1 - 1e-3f;
}

bool trisCross(const Tri& a, const Tri& b) {
    for (int i = 0; i < 3; ++i) {
        if (segmentHits(a[i], a[(i + 1) % 3], b)) return true;
        if (segmentHits(b[i], b[(i + 1) % 3], a)) return true;
    }
    return false;
}

struct NodeGeo {
    int group = 0;
    std::vector<Tri> local;   // in the group's frame
};

// The parts of two nodes, in world space, pass through each other somewhere
bool meet(const std::vector<Tri>& A, const Box& boxA, const std::vector<Tri>& B, const Box& boxB) {
    constexpr float kMargin = 0.002f;   // m
    if (!boxA.overlaps(boxB, kMargin)) return false;
    std::vector<std::pair<const Tri*, Box>> a, b;
    for (const Tri& t : A) { Box x = boxOf(t); if (x.overlaps(boxB, 0)) a.push_back({&t, x}); }
    if (a.empty()) return false;
    for (const Tri& t : B) { Box x = boxOf(t); if (x.overlaps(boxA, 0)) b.push_back({&t, x}); }
    for (const auto& [ta, ba] : a)
        for (const auto& [tb, bb] : b)
            if (ba.overlaps(bb, 0) && trisCross(*ta, *tb)) return true;
    return false;
}

}  // namespace

std::vector<Interference> findInterference(const Library& lib, const ShipModel& m, int samples) {
    std::vector<Interference> out;
    if (!m.def) return out;
    const ShipDef& def = *m.def;
    std::map<QString, const NodeDef*> nodeDef;
    for (const NodeDef& n : def.nodes) nodeDef[n.id] = &n;
    auto interior = [&](const QString& id) {   // interior-only here or above
        for (QString cur = id; !cur.isEmpty();) {
            auto it = nodeDef.find(cur);
            if (it == nodeDef.end()) return false;
            if (insideOnly(it->second->vis)) return true;
            cur = it->second->parent;
        }
        return false;
    };

    // Each node's own geometry, in its group's frame
    std::vector<NodeGeo> geo(m.nodes.size());
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        const ShipModel::NodeInfo& n = m.nodes[i];
        geo[i].group = n.group;
        const PartDef* p = n.part.isEmpty() ? nullptr : lib.part(n.part);
        if (!p || interior(n.id)) continue;
        for (const Piece& pc : p->pieces) {
            if (insideOnly(pc.vis)) continue;
            const std::vector<float>& d = pc.mesh.data;
            for (size_t k = 0; k + 24 <= d.size(); k += 24) {
                Tri t;
                for (int c = 0; c < 3; ++c) t[size_t(c)] = n.inGroup.map(QVector3D(d[k + 8 * c], d[k + 8 * c + 1], d[k + 8 * c + 2]));
                geo[i].local.push_back(t);
            }
        }
    }

    // The pairs to test: every two parts with geometry, except a part and the one it's mounted on
    struct Pair { size_t a, b; bool moving; int hits = 0; QString first; };
    std::vector<Pair> pairs;
    for (size_t i = 0; i < m.nodes.size(); ++i)
        for (size_t j = i + 1; j < m.nodes.size(); ++j) {
            if (geo[i].local.empty() || geo[j].local.empty()) continue;
            const NodeDef* ni = nodeDef.count(m.nodes[i].id) ? nodeDef[m.nodes[i].id] : nullptr;
            const NodeDef* nj = nodeDef.count(m.nodes[j].id) ? nodeDef[m.nodes[j].id] : nullptr;
            if (ni && nj && (ni->parent == nj->id || nj->parent == ni->id)) continue;
            pairs.push_back({i, j, geo[i].group != geo[j].group, 0, {}});
        }

    // The poses: a grid over the channels that move something, from each one's min to its max
    // (not the ones that only move interior parts, which aren't tested: the stick and throttle)
    auto onlyInside = [&](int c) {
        for (const NodeDef& nd : def.nodes)
            if (nd.joint.channel == def.channels[size_t(c)].name && !interior(nd.id)) return false;
        return true;
    };
    std::vector<int> chans;
    for (const ShipModel::Group& g : m.groups)
        if (g.channel >= 0 && std::find(chans.begin(), chans.end(), g.channel) == chans.end() && !onlyInside(g.channel)) chans.push_back(g.channel);
    int n = std::max(2, samples);
    auto total = [&](int s) { double t = 1; for (size_t k = 0; k < chans.size(); ++k) t *= s; return t; };
    while (n > 2 && total(n) > 400) --n;
    const int poses = int(total(n));
    std::vector<double> ch = m.defaults();
    std::vector<QMatrix4x4> world;
    std::vector<std::vector<Tri>> W(m.nodes.size());
    std::vector<Box> WB(m.nodes.size());
    for (int pi = 0; pi < poses; ++pi) {
        QString desc;
        int rest = pi;
        for (int c : chans) {
            const ChannelDef& cd = def.channels[size_t(c)];
            const int k = rest % n;
            rest /= n;
            ch[size_t(c)] = cd.min + (cd.max - cd.min) * k / (n - 1);
            desc += QString("%1%2 %3").arg(desc.isEmpty() ? "" : ", ", cd.name).arg(ch[size_t(c)], 0, 'g', 3);
        }
        m.pose(QMatrix4x4(), ch, world);
        for (size_t i = 0; i < m.nodes.size(); ++i) {
            W[i].resize(geo[i].local.size());
            WB[i] = Box();
            const QMatrix4x4& g = world[size_t(geo[i].group)];
            for (size_t k = 0; k < geo[i].local.size(); ++k)
                for (int c = 0; c < 3; ++c) { W[i][k][size_t(c)] = g.map(geo[i].local[k][size_t(c)]); WB[i].add(W[i][k][size_t(c)]); }
        }
        for (Pair& p : pairs) {
            if (!p.moving && pi > 0) continue;   // parts that move together meet in every pose or none
            if (meet(W[p.a], WB[p.a], W[p.b], WB[p.b])) {
                if (!p.hits) p.first = p.moving ? (desc.isEmpty() ? QString("at rest") : desc) : QString("at rest");
                ++p.hits;
            }
        }
    }
    for (const Pair& p : pairs)
        if (p.hits) out.push_back({m.nodes[p.a].id, m.nodes[p.b].id, p.first, p.hits, p.moving ? poses : 1});
    return out;
}

}  // namespace sj::asset

namespace sj::asset {

CockpitRays::CockpitRays(const Library& lib, const ShipModel& m, const QVector3D& eye) : eye_(eye) {
    // Everything the seat sees, in the ship frame: interior and always-drawn pieces, not exterior-only ones or glass
    std::vector<QMatrix4x4> g;
    m.pose(QMatrix4x4(), m.defaults(), g);
    for (size_t gi = 0; gi < m.groups.size(); ++gi)
        for (const Piece& pc : m.groups[gi].pieces) {
            if (pc.vis == Vis::Exterior || pc.vis == Vis::Pilot) continue;
            if (size_t(pc.material) < lib.materials().size() && lib.materials()[size_t(pc.material)].name == QLatin1String("Glass")) continue;
            for (int v = 0; v + 2 < pc.mesh.count(); v += 3)
                for (int k = 0; k < 3; ++k) {
                    const float* f = &pc.mesh.data[size_t(v + k) * 8];
                    tris_.push_back(g[gi].map(QVector3D(f[0], f[1], f[2])));
                }
        }
}

bool CockpitRays::blocked(const QVector3D& d) const {   // Moller-Trumbore; the first 5 cm are the pilot's own head
    for (size_t t = 0; t + 2 < tris_.size(); t += 3) {
        const QVector3D e1 = tris_[t + 1] - tris_[t], e2 = tris_[t + 2] - tris_[t];
        const QVector3D p = QVector3D::crossProduct(d, e2);
        const float det = QVector3D::dotProduct(e1, p);
        if (std::fabs(det) < 1e-9f) continue;
        const float inv = 1.0f / det;
        const QVector3D s0 = eye_ - tris_[t];
        const float u = QVector3D::dotProduct(s0, p) * inv;
        if (u < 0 || u > 1) continue;
        const QVector3D q = QVector3D::crossProduct(s0, e1);
        const float v = QVector3D::dotProduct(d, q) * inv;
        if (v < 0 || u + v > 1) continue;
        const float dist = QVector3D::dotProduct(e2, q) * inv;
        if (dist > 0.05f && dist < 200.0f) return true;
    }
    return false;
}

QVector3D CockpitRays::dir(double yawDeg, double pitchDeg) {
    const double y = yawDeg * 3.14159265358979 / 180, p = pitchDeg * 3.14159265358979 / 180;
    return QVector3D(float(std::sin(y) * std::cos(p)), float(std::sin(p)), float(std::cos(y) * std::cos(p)));   // +x is left
}

CockpitView cockpitView(const Library& lib, const ShipModel& m, const QVector3D& eye, double pitchDeg) {
    const CockpitRays rays(lib, m, eye);
    CockpitView r;
    r.clear.resize(360);
    for (int i = 0; i < 360; ++i) {
        r.clear[size_t(i)] = !rays.blocked(CockpitRays::dir(i - 180, pitchDeg));
        if (i >= 90 && i <= 270 && r.clear[size_t(i)]) ++r.forward;
    }
    for (int i = 180; i <= 359; ++i) if (r.clear[size_t(i)]) r.left = i - 180;
    for (int i = 180; i >= 0; --i) if (r.clear[size_t(i)]) r.right = 180 - i;
    return r;
}

}  // namespace sj::asset
