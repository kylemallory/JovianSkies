#include "assets/ShipSpecBuild.h"

#include <QJsonArray>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>

namespace sj::asset {

namespace {

Vec3 v3(const QVector3D& q) { return {q.x(), q.y(), q.z()}; }
double num(const QJsonObject& o, const char* key, double def) { return o.contains(key) ? o.value(key).toDouble(def) : def; }
Vec3 vec(const QJsonObject& o, const char* key, Vec3 def) {
    const QJsonArray a = o.value(key).toArray();
    return a.size() == 3 ? Vec3{a[0].toDouble(), a[1].toDouble(), a[2].toDouble()} : def;
}

struct Box { QVector3D lo, hi; bool ok = false; };
Box bounds(const PartDef& p, bool exteriorOnly) {   // the part's geometry, in its own frame
    Box b;
    b.lo = QVector3D(1e9f, 1e9f, 1e9f);
    b.hi = -b.lo;
    for (const Piece& pc : p.pieces) {
        if (exteriorOnly && insideOnly(pc.vis)) continue;
        for (size_t i = 0; i + 2 < pc.mesh.data.size(); i += 8) {
            const QVector3D v(pc.mesh.data[i], pc.mesh.data[i + 1], pc.mesh.data[i + 2]);
            b.lo = QVector3D(std::min(b.lo.x(), v.x()), std::min(b.lo.y(), v.y()), std::min(b.lo.z(), v.z()));
            b.hi = QVector3D(std::max(b.hi.x(), v.x()), std::max(b.hi.y(), v.y()), std::max(b.hi.z(), v.z()));
            b.ok = true;
        }
    }
    if (!b.ok) b.lo = b.hi = QVector3D();
    return b;
}

// A part's box in the body frame, for hit tests: p is inside when R p + t lies within [lo, hi]
// The hull for hits, contact and the own-hull inhibit: every exterior surface of the ship marked on a grid of
// kHullCell cubes (body frame). Marking surfaces rather than filling each part's box keeps openings open: a ring's hole,
// the gap between a gun and the hull.
constexpr double kHullCell = 0.25;   // m

struct HullGrid {
    Vec3 lo;
    int nx = 0, ny = 0, nz = 0;
    std::vector<unsigned char> occ;
    bool at(const Vec3& p) const {
        const int i = int(std::floor((p.x - lo.x) / kHullCell)), j = int(std::floor((p.y - lo.y) / kHullCell)), k = int(std::floor((p.z - lo.z) / kHullCell));
        if (i < 0 || j < 0 || k < 0 || i >= nx || j >= ny || k >= nz) return false;
        return occ[(size_t(k) * ny + j) * nx + i] != 0;
    }
};

HullGrid rasterize(const std::vector<std::array<Vec3, 3>>& tris) {
    HullGrid g;
    if (tris.empty()) return g;
    Vec3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
    for (const auto& t : tris)
        for (const Vec3& p : t) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; }
    g.lo = lo - Vec3{kHullCell, kHullCell, kHullCell};
    g.nx = int((hi.x - g.lo.x) / kHullCell) + 2; g.ny = int((hi.y - g.lo.y) / kHullCell) + 2; g.nz = int((hi.z - g.lo.z) / kHullCell) + 2;
    g.occ.assign(size_t(g.nx) * g.ny * g.nz, 0);
    for (const auto& t : tris) {
        // Sample the triangle at a third of a cell, so every cell its surface passes through is marked
        const double edge = std::max({norm(t[1] - t[0]), norm(t[2] - t[0]), norm(t[2] - t[1])});
        const int n = std::max(1, int(std::ceil(edge / (kHullCell / 3))));
        for (int a = 0; a <= n; ++a)
            for (int b = 0; a + b <= n; ++b) {
                const Vec3 p = t[0] + (t[1] - t[0]) * (double(a) / n) + (t[2] - t[0]) * (double(b) / n);
                const int i = int((p.x - g.lo.x) / kHullCell), j = int((p.y - g.lo.y) / kHullCell), k = int((p.z - g.lo.z) / kHullCell);
                if (i >= 0 && j >= 0 && k >= 0 && i < g.nx && j < g.ny && k < g.nz) g.occ[(size_t(k) * g.ny + j) * g.nx + i] = 1;
            }
    }
    return g;
}

} // namespace

bool buildShipSpec(const Library& lib, const ShipModel& model, ShipSpec& out, QStringList& problems) {
    const ShipDef& def = *model.def;
    const QJsonObject fl = def.flight;
    ShipSpec s;
    s.id = def.id.toStdString();
    s.name = def.name.toStdString();
    const QString ctl = fl.value("control").toString("fixed");
    s.control = ctl == "gimbal" ? ControlStyle::Gimbal : ctl == "turret" ? ControlStyle::Turret : ControlStyle::Fixed;
    s.station = ctl == "station";   // a fuel depot or station: never flown, so no drives or cockpit needed
    if (ctl != "gimbal" && ctl != "turret" && ctl != "fixed" && ctl != "station")
        problems << QString("%1: unknown control \"%2\" (gimbal, fixed, turret or station)").arg(def.id, ctl);

    // Node frames in the body frame: at rest, and with the radiators stowed and deployed
    auto frames = [&](const std::vector<double>& ch) {
        std::vector<QMatrix4x4> g, n;
        model.pose(QMatrix4x4(), ch, g);
        for (const ShipModel::NodeInfo& ni : model.nodes) n.push_back(g[size_t(ni.group)] * ni.inGroup);
        return n;
    };
    std::vector<double> ch = model.defaults();
    const int rc = model.channelIndex("radiator.extension");
    const std::vector<QMatrix4x4> rest = frames(ch);
    std::vector<QMatrix4x4> stowed = rest, deployed = rest;
    if (rc >= 0) { ch[size_t(rc)] = 0; stowed = frames(ch); ch[size_t(rc)] = 1; deployed = frames(ch); }
    // Ports are where they work: every channel at its top (a refuelling boom lowered and extended), the pilot's controls aside
    std::vector<double> chOut = model.defaults();
    for (size_t k = 0; k < chOut.size() && k < def.channels.size(); ++k)
        if (!def.channels[k].name.startsWith("control.")) chOut[k] = def.channels[k].max;
    const std::vector<QMatrix4x4> working = frames(chOut);

    // Which nodes ride the gimbal (decoupled): the subtree under flight.gimbal_root
    std::map<QString, QString> parentOf;
    for (const NodeDef& n : def.nodes) parentOf[n.id] = n.parent;
    auto under = [&](QString id, const QString& root) {
        if (root.isEmpty()) return false;
        for (int guard = 0; !id.isEmpty() && guard < 256; ++guard) { if (id == root) return true; id = parentOf[id]; }
        return false;
    };
    const QString gimbalRoot = s.control == ControlStyle::Gimbal ? fl.value("gimbal_root").toString() : QString();
    const QString cockpit = fl.value("cockpit").toString();
    if (s.control == ControlStyle::Gimbal && gimbalRoot.isEmpty()) problems << def.id + ": control \"gimbal\" needs flight.gimbal_root";

    std::vector<std::array<Vec3, 3>> hullTris;
    // Parts that move with the cockpit (a gimbal, a turret) stay out of the grid: the gimbal pod is the solid core sphere
    const QString moving = s.control == ControlStyle::Gimbal ? gimbalRoot : s.control == ControlStyle::Turret ? cockpit : QString();
    double bound = 0, podMass = 0, podR = 0;
    bool haveCockpit = false;
    QMatrix4x4 cockpitAt;   // the cockpit node in the body frame, at rest (the eye is given in its frame)
    int coilIndex = 0;
    int boomNode = -1;   // the resupply boom's coupling
    for (size_t i = 0; i < model.nodes.size(); ++i) {
        const ShipModel::NodeInfo& ni = model.nodes[i];
        if (ni.part.isEmpty()) continue;
        const PartDef* part = lib.part(ni.part);
        if (!part) continue;
        const QJsonObject& sp = part->specs;
        const QMatrix4x4& M = rest[i];
        const Box b = bounds(*part, false), bx = bounds(*part, true);
        const QVector3D c = (b.lo + b.hi) / 2, size = b.hi - b.lo;
        const bool decoupled = under(ni.id, gimbalRoot);

        // Mass: at the part's centre, with a solid box's moments (body axes, diagonal of the rotated tensor)
        const double m = num(sp, "mass_kg", 0);
        if (!sp.contains("mass_kg") && b.ok) problems << QString("%1: part %2 (node %3) has no mass_kg").arg(def.id, ni.part, ni.id);
        MassElement e;
        e.mass = m;
        e.pos = v3(stowed[i].map(c));
        e.deploy = v3(deployed[i].map(c)) - e.pos;
        e.decoupled = decoupled;
        {
            const double a = size.x(), bb = size.y(), cc = size.z();
            const Vec3 p{m * (bb * bb + cc * cc) / 12, m * (a * a + cc * cc) / 12, m * (a * a + bb * bb) / 12};
            Mat3 R;   // the node's axes in the body frame (unit columns)
            for (int k = 0; k < 3; ++k) {
                const QVector3D col = M.mapVector(QVector3D(k == 0, k == 1, k == 2)).normalized();
                R.m[0][k] = col.x(); R.m[1][k] = col.y(); R.m[2][k] = col.z();
            }
            double d[3];
            for (int r = 0; r < 3; ++r) d[r] = R.m[r][0] * R.m[r][0] * p.x + R.m[r][1] * R.m[r][1] * p.y + R.m[r][2] * R.m[r][2] * p.z;
            e.self = {d[0], d[1], d[2]};
        }
        const bool isCockpit = ni.id == cockpit;
        if (isCockpit) {
            haveCockpit = true;
            cockpitAt = M;
            e.kind = MassElement::Kind::Pod;
            s.jacketMax += num(sp, "jacket_water_kg", 0);
            podR = std::max({size.x(), size.y(), size.z()}) / 2;
            s.coreRadius = s.control == ControlStyle::Gimbal ? std::min({size.x(), size.y(), size.z()}) / 2 : 0;
        }
        if (sp.contains("slug_kg")) e.ammoMount = coilIndex;
        s.mass.push_back(e);
        if (decoupled) podMass += m;

        // Tanks: their contents, as a cylinder along the part's Z
        if (sp.contains("capacity_kg")) {
            MassElement t;
            t.kind = MassElement::Kind::Tank;
            t.pos = v3(M.map(c));
            t.tankR = (size.x() + size.y()) / 4;
            t.tankL = size.z();
            s.mass.push_back(t);
            s.propMax += num(sp, "capacity_kg", 0);
        }
        auto socketPos = [&](const char* id, Vec3 def) {
            const Socket* so = part->socket(id);
            return so ? v3(M.map(so->xf.map(QVector3D()))) : def;
        };
        // Drives: jet power from whatever declares it (fusion drives, or a reactor feeding the nozzles); each part marked
        // "nozzle" is a drive exit, pushing along +Z from its origin
        s.jetPower += num(sp, "jet_power_W", 0);
        if (sp.value("nozzle").toBool()) s.drives.push_back(v3(M.map(QVector3D())));
        // RCS blocks: five nozzles 0.2 m out from the block, exhausting up, down, outboard (+X, mirrored with the part), fore, aft
        if (part->category == "rcs" && sp.contains("thrust_N_each")) {
            const double f = num(sp, "thrust_N_each", 0);
            s.rcsExhaust = num(sp, "exhaust_velocity_m_s", s.rcsExhaust > 0 ? s.rcsExhaust : 5000);
            const QVector3D ex[5] = {{0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
            const int n = std::clamp(int(num(sp, "nozzles", 5)), 0, 5);
            for (int k = 0; k < n; ++k) {
                const Vec3 dirB = normalized(v3(M.mapVector(ex[k])));
                const Vec3 at = v3(M.map(QVector3D())) + dirB * 0.2;
                s.rcs.push_back({at, -dirB, f});
            }
        }
        // Weapons
        if (sp.contains("slug_kg")) {
            CoilgunSpec& cg = s.coilguns;
            cg.onPod = s.control == ControlStyle::Turret && under(ni.id, cockpit);
            cg.muzzles.push_back(socketPos("muzzle", v3(M.map(QVector3D()))));
            cg.rounds = int(num(sp, "rounds", 0));
            cg.slugMass = num(sp, "slug_kg", 0);
            cg.slugSpeed = num(sp, "muzzle_velocity_km_s", 0) * 1000;
            cg.slugLife = num(sp, "life_s", 3);
            cg.heat = num(sp, "heat_J", 64e6);
            cg.cooldown = num(sp, "recharge_s", 1.2);
            cg.align = num(fl, "coilgun_align_deg", 0.7) * kDeg;
            cg.timeout = num(fl, "coilgun_timeout_s", 4);
            ++coilIndex;
        }
        if (sp.contains("bolt_speed_km_s")) {
            RepeaterSpec& rp = s.repeaters;
            rp.muzzles.push_back(socketPos("muzzle", v3(M.map(QVector3D()))));   // at rest the pod frame is the body frame
            rp.rate = num(sp, "rate_hz", 8);
            rp.boltSpeed = num(sp, "bolt_speed_km_s", 0) * 1000;
            rp.boltLife = num(sp, "life_s", 1);
            rp.waste = num(sp, "waste_W", 6e6);
        }
        if (sp.contains("rejection_W")) s.radCapacity += num(sp, "rejection_W", 0);
        // Ports: a docking collar or refuelling point, facing the part's +Z from its "face" socket (or origin)
        // (the face socket's own +Z if it is turned), measured with moving parts out
        if (sp.contains("port")) {
            Port pt;
            pt.id = ni.id.toStdString();
            const QString ty = sp.value("port").toString();
            pt.type = ty == "fuel" ? Port::Type::Fuel : ty == "fuel-supply" ? Port::Type::FuelSupply : Port::Type::Dock;
            if (ty != "fuel" && ty != "fuel-supply" && ty != "dock")
                problems << QString("%1: part %2: unknown port \"%3\" (dock, fuel or fuel-supply)").arg(def.id, ni.part, ty);
            const QMatrix4x4& W = working[i];
            const Socket* face = part->socket("face");
            const QMatrix4x4 F = face ? W * face->xf : W;
            pt.pos = v3(F.map(QVector3D()));
            pt.dir = normalized(v3(F.mapVector(QVector3D(0, 0, 1))));
            if (pt.type == Port::Type::FuelSupply) {
                pt.reach = num(sp, "reach_m", 15);
                pt.rate = num(sp, "transfer_kg_s", 25);
            }
            s.ports.push_back(pt);
        }
        // The resupply boom: its coupling's port moves with the boom (Refuelling 2b)
        if (sp.contains("port") && sp.contains("boom_max_m")) { boomNode = int(i); s.boom.port = int(s.ports.size()) - 1; }
        // Hull: the part's exterior surfaces (radiators deployed), and the bounding sphere around everything
        if (bx.ok) {
            for (int k = 0; k < 8; ++k) {
                const QVector3D corner(k & 1 ? bx.hi.x() : bx.lo.x(), k & 2 ? bx.hi.y() : bx.lo.y(), k & 4 ? bx.hi.z() : bx.lo.z());
                bound = std::max({bound, norm(v3(deployed[i].map(corner))), norm(v3(M.map(corner)))});
            }
            if (moving.isEmpty() || !under(ni.id, moving))
                for (const Piece& pc : part->pieces) {
                    if (insideOnly(pc.vis)) continue;
                    const std::vector<float>& d = pc.mesh.data;
                    for (size_t v = 0; v + 23 < d.size(); v += 24) {
                        std::array<Vec3, 3> t;
                        for (int c = 0; c < 3; ++c) t[c] = v3(deployed[i].map(QVector3D(d[v + 8 * c], d[v + 8 * c + 1], d[v + 8 * c + 2])));
                        hullTris.push_back(t);
                    }
                }
        }
    }

    // Whole-ship figures from the flight block (defaults: the Metis's)
    const QJsonObject g = fl.value("g_limits").toObject();
    s.g = GLimits{num(g, "x_pos", 9), num(g, "x_neg", 4), num(g, "z_pos", 5), num(g, "z_neg", 2.5), num(g, "y", 3)};
    s.heatMax = num(fl, "heat_capacity_J", 4e9);
    s.wasteIdle = num(fl, "waste_idle_W", 2e6);
    s.wasteDrive = num(fl, "waste_drive_W", 15e6);
    s.bodyReject = num(fl, "body_reject_W", 0.4e6);
    s.tvcLever = num(fl, "tvc_lever", 0.23);
    s.rollLever = num(fl, "roll_lever", 0.17);
    s.podRate = num(fl, "pod_rate_deg_s", 300) * kDeg;
    s.podAccel = num(fl, "pod_accel_deg_s2", 1500) * kDeg;
    s.bodyRateMax = num(fl, "body_rate_max_deg_s", 200) * kDeg;
    s.alignTolerance = num(fl, "align_tolerance_deg", 5) * kDeg;
    {   // the eye is given in the cockpit's frame; the camera wants it in the body frame
        const Vec3 e = vec(fl, "eye", {});
        s.eye = v3(cockpitAt.map(QVector3D(float(e.x), float(e.y), float(e.z))));
    }
    // Turret limits from the ship's channels (degrees). Turret pitch is positive nose-down in the files; the spec's is
    // positive nose-up, about the turret's own X.
    for (const ChannelDef& c : def.channels) {
        if (c.name == "turret.yaw") { s.turretYawMin = c.min * kDeg; s.turretYawMax = c.max * kDeg; }
        if (c.name == "turret.pitch") { s.turretPitchMin = -c.max * kDeg; s.turretPitchMax = -c.min * kDeg; }
    }
    s.propMax += s.jacketMax;
    // A tanker's cargo is water in its own tanks: it gives what's above the rest, which it keeps to fly
    s.cargoWater = std::clamp(num(def.specs, "cargo_water_kg", 0), 0.0, s.propMax);
    s.podMass = podMass;
    s.podRadius = podR;
    s.boundRadius = bound + 0.5;
    auto grid = std::make_shared<HullGrid>(rasterize(hullTris));
    // The fingerprint covers the grid: its origin and size, then each run of marked cells (start, length)
    s.hullKey = {grid->lo.x, grid->lo.y, grid->lo.z, double(grid->nx), double(grid->ny), double(grid->nz), kHullCell};
    for (size_t c = 0; c < grid->occ.size();) {
        if (!grid->occ[c]) { ++c; continue; }
        size_t e = c;
        while (e < grid->occ.size() && grid->occ[e]) ++e;
        s.hullKey.push_back(double(c)); s.hullKey.push_back(double(e - c));
        c = e;
    }
    s.inHull = [grid](const Vec3& p, double) { return grid->at(p); };

    // The resupply boom's chain: the coupling's group back to the first group not moved by a boom channel, every frame and
    // joint copied as the renderer will pose them, so the core's face is the mesh's
    if (boomNode >= 0 && s.boom.port >= 0) {
        auto toFrame = [](const QMatrix4x4& m) {
            Frame f;
            f.p = v3(m.map(QVector3D()));
            f.q = Quat::fromBasis(normalized(v3(m.mapVector({1, 0, 0}))), normalized(v3(m.mapVector({0, 1, 0}))), normalized(v3(m.mapVector({0, 0, 1}))));
            return f;
        };
        auto boomCh = [](const QString& name) { for (int k = 0; k < kBoomChannels; ++k) if (name == boomChannelName(k)) return k; return -1; };
        const ShipModel::NodeInfo& cn = model.nodes[size_t(boomNode)];
        std::vector<int> chainGroups;
        int g = cn.group;
        while (g > 0 && boomCh(model.groups[size_t(g)].joint.channel) >= 0) { chainGroups.push_back(g); g = model.groups[size_t(g)].parent; }
        std::reverse(chainGroups.begin(), chainGroups.end());
        // A carriage under the boom (a group on boom.carriage, at or below the chain's root): the root is where it puts the
        // boom fully out, and the boom knows how far it slides
        std::vector<double> chv = model.defaults();
        double carriage = 0;
        const int cc = model.channelIndex(kCarriageChannel);
        for (int a = g; cc >= 0 && a > 0; a = model.groups[size_t(a)].parent) {
            const ShipModel::Group& A = model.groups[size_t(a)];
            if (A.joint.channel != kCarriageChannel || A.joint.type != JointType::Prismatic) continue;
            const ChannelDef& cd = model.def->channels[size_t(cc)];
            auto at = [&](double v) { return std::clamp(v * A.joint.scale + A.joint.offset, A.joint.min, A.joint.max); };
            carriage = std::fabs(at(cd.max) - at(cd.min));
            chv[size_t(cc)] = cd.max;
        }
        std::vector<QMatrix4x4> gp;
        model.pose(QMatrix4x4(), chv, gp);
        BoomSpec& b = s.boom;
        b.root = toFrame(gp[size_t(std::max(0, g))]);
        b.carriage = carriage;
        b.extLength = 0;
        for (int gi : chainGroups) {
            const ShipModel::Group& G = model.groups[size_t(gi)];
            BoomLink l;
            l.base = toFrame(G.base);
            l.type = G.joint.type == JointType::Revolute ? 1 : G.joint.type == JointType::Prismatic ? 2 : 0;
            l.axis = v3(G.joint.axis); l.pivot = v3(G.joint.pivot);
            l.channel = boomCh(G.joint.channel);
            l.scale = G.joint.scale; l.offset = G.joint.offset; l.min = G.joint.min; l.max = G.joint.max;
            if (l.type == 2) b.extLength += std::fabs(l.scale);
            b.links.push_back(l);
        }
        const PartDef* cp = lib.part(cn.part);
        const Socket* face = cp ? cp->socket("face") : nullptr;
        b.face = toFrame(cn.inGroup * (face ? face->xf : QMatrix4x4()));
        if (b.extLength <= 0) b.extLength = 1;
        // Limits and poses from the ship's channels: flight.resupply_boom gives "stowed" and "out" by channel name
        const QJsonObject poses = fl.value("resupply_boom").toObject();
        for (int k = 0; k < kBoomChannels; ++k) {
            b.lo[size_t(k)] = -1e9; b.hi[size_t(k)] = 1e9;
            double def0 = 0;
            for (const ChannelDef& cd : def.channels)
                if (cd.name == boomChannelName(k)) { b.lo[size_t(k)] = cd.min; b.hi[size_t(k)] = cd.max; def0 = cd.def; }
            b.stowed[size_t(k)] = poses.value("stowed").toObject().value(boomChannelName(k)).toDouble(def0);
            b.out[size_t(k)] = poses.value("out").toObject().value(boomChannelName(k)).toDouble(b.stowed[size_t(k)]);
        }
        if (chainGroups.empty()) { problems << def.id + ": the boom's coupling isn't on boom.* joints"; b.links.clear(); }
        else {   // the port is where the boom puts it out
            const Frame f = boomFace(b, b.out);
            s.ports[size_t(b.port)].pos = f.p;
            s.ports[size_t(b.port)].dir = f.q.rotate({0, 0, 1});
        }
    }

    bool ok = true;
    double total = 0;
    for (const MassElement& e : s.mass) total += e.mass;
    if (total <= 0) { problems << def.id + ": no mass (parts need mass_kg)"; ok = false; }
    if (!s.station && (s.drives.empty() || s.jetPower <= 0)) { problems << def.id + ": no drives (parts marked \"nozzle\", and jet_power_W somewhere)"; ok = false; }
    if (!s.station && !haveCockpit) { problems << def.id + ": no cockpit (flight.cockpit names the node)"; ok = false; }
    if (!s.station && s.rcs.empty()) problems << def.id + ": no RCS: it can't turn without thrusting";
    out = std::move(s);   // filled in even when it can't fly, so callers can report what's there
    return ok;
}

} // namespace sj::asset
