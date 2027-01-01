// SJ-2 Metis: the procedural design from the original renderer, split into parts.
// Geometry constants come from core/ShipDesign.h (physics shares them).

#include "PartGen.h"

#include "core/ShipDesign.h"

#include <algorithm>
#include <cmath>

using namespace sj::metis;

namespace mgen {
struct Polyhedron {
    std::vector<QVector3D> verts;
    std::vector<std::pair<int, int>> edges;
    std::vector<std::vector<int>> faces;
    std::vector<QVector3D> centers;
};
static void crescentArm(MeshData& m, double th0, double th1);
#include "MetisShapes.inc"
} // namespace mgen

namespace {
const char* kFam = "metis";
QString pid(const char* n) { return partId(QString(kFam) + "/" + n); }
}

void buildMetis(Out& out) {
    const float tz = float(tankZ());
    const float L = float(kRadLength);

    {   // Crescent arm (the +X arm; the other is mirrored). Origin: the body origin.
        Part p;
        p.id = pid("crescent_arm");
        p.name = "Crescent thrust arm";
        p.category = "structure";
        p.attach = "structure.arm";
        p.description = "One arm of the boomerang thrust body. Carries a drive nacelle, two water tanks, a coilgun, "
                        "a droplet radiator emitter and a gimbal yoke bearing. Origin at the gimbal centre.";
        p.specs.set("mass_kg", 950);
        MeshData arm;
        mgen::crescentArm(arm, -90 + kArcGapDeg, kArcEndDeg);
        p.add("Hull", arm);
        p.add("Armor", gen::box(1.1f, 0.06f, 2.6f), T(3.0f, 0.4f, -1.6f) * rotY(31.5f));
        for (double th : {20.0, 10.0}) {
            const double a = th * sj::kDeg, r = crescentOuter(th) - 0.1;
            p.add("Accent", gen::box(0.05f, 0.04f, 0.45f), T(float(r * std::cos(a)), 0.38f, float(r * std::sin(a))) * rotY(float(90 - th)));
        }
        p.socket("nacelle", "drive.nacelle", {float(kNacelleX), 0, 0});
        p.socket("tank_dorsal", "tank.water", {2.95f, 0.55f, tz});
        p.socket("tank_ventral", "tank.water", {2.95f, -0.55f, tz});
        p.socket("coilgun", "weapon.coilgun", {4.85f, -0.15f, 0.9f});
        p.socket("radiator", "radiator.droplet", {float(kRadEmitterX), float(kRadEmitterY), 0});
        p.socket("yoke", "gimbal.yoke", {float(kRin - 0.05), 0, 0});
        out.write(p);
    }
    {   // Drive nacelle
        Part p;
        p.id = pid("drive_nacelle");
        p.name = "Fusion drive nacelle";
        p.category = "drive";
        p.attach = "drive.nacelle";
        p.description = "Variable-exhaust fusion drive and reactor in an armoured nacelle, with a foil-wrapped "
                        "superconducting ring and a tungsten shadow plate on the inboard side.";
        p.specs.set("mass_kg", 1900);
        p.specs.set("jet_power_W", 19.5e9);
        p.specs.set("exhaust_velocity_km_s", J::arr({50, 300}));
        p.add("Hull", gen::cylinderZ(0.7f, 0.7f, 4.4f, 24, false), T(0, 0, -0.2f));
        p.add("Armor", gen::cylinderZ(0.7f, 0.06f, 0.9f, 24, true), T(0, 0, 2.45f));
        p.add("Foil", gen::torus(0.8f, 0.26f, 14, 32), T(0, 0, 0.9f));
        p.add("Tungsten", gen::box(0.14f, 1.1f, 1.5f), T(-0.88f, 0, 0.9f));
        for (float z : {-1.4f, -0.4f}) p.add("Dark", gen::torus(0.71f, 0.04f, 6, 24), T(0, 0, z));
        p.socket("nozzle", "nozzle.magnetic", {0, 0, -2.55f});
        p.socket("rcs", "rcs.block", {0, 0, 3.05f});
        out.write(p);
    }
    {   // Magnetic nozzle cage
        Part p;
        p.id = pid("magnetic_nozzle");
        p.name = "Magnetic nozzle";
        p.category = "drive";
        p.attach = "nozzle.magnetic";
        p.description = "Copper field coils that shape the exhaust plasma, held by six struts.";
        p.specs.set("mass_kg", 650);
        p.add("Copper", gen::torus(0.4f, 0.11f, 10, 28));
        const float rings[4][2] = {{0.5f, -0.5f}, {0.66f, -0.85f}, {0.82f, -1.2f}, {0.98f, -1.55f}};
        for (auto& r : rings) p.add("Copper", gen::torus(r[0], 0.05f, 8, 36), T(0, 0, 0.15f + r[1]));
        for (int k = 0; k < 6; ++k) {
            const float a = k * 3.14159265f / 3;
            const QVector3D p0(std::cos(a) * 0.42f, std::sin(a) * 0.42f, 0), p1(std::cos(a) * 0.98f, std::sin(a) * 0.98f, -1.4f);
            p.add("Pipe", gen::box(0.05f, 0.05f, (p1 - p0).length()), orientZ((p0 + p1) / 2, p1 - p0));
        }
        out.write(p);
    }
    {   // Water tank: declared with inline shapes (the shape library, no OBJ)
        Part p;
        p.id = pid("water_tank");
        p.name = "Water tank";
        p.category = "tank";
        p.attach = "tank.water";
        p.description = "Gold-foil insulated water propellant tank. Four straddle the centre of mass so it does not move as they drain.";
        p.specs.set("mass_kg", 120);
        p.specs.set("capacity_kg", 1850);
        {
            J& s = p.shape("cylinder", "Gold");
            s.set("r", 0.45); s.set("length", 2.3); s.set("segments", 24); s.set("caps", false);
        }
        for (float z : {1.15f, -1.15f}) {
            J& s = p.shape("sphere", "Gold");
            s.set("r", 0.45); s.set("segments", 24); s.set("rings", 12); s.set("pos", v3(0, 0, z));
        }
        for (float z : {-0.6f, 0.6f}) {
            J& s = p.shape("torus", "Dark");
            s.set("R", 0.46); s.set("r", 0.025); s.set("sides", 6); s.set("segments", 24); s.set("pos", v3(0, 0, z));
        }
        out.write(p);
    }
    {   // Coilgun
        Part p;
        p.id = pid("coilgun");
        p.name = "Coilgun";
        p.category = "weapon";
        p.attach = "weapon.coilgun";
        p.description = "Body-fixed electromagnetic slug thrower with its capacitor bank. Real recoil; ammunition mass counts.";
        p.specs.set("mass_kg", 750);
        p.specs.set("slug_kg", 2); p.specs.set("muzzle_velocity_km_s", 8); p.specs.set("rounds", 24);
        p.specs.set("damage", 34); p.specs.set("recharge_s", 1.2);
        p.add("Pipe", gen::cylinderZ(0.1f, 0.1f, 5.6f, 12, false));
        for (float z = -1.6f; z <= 3.41f; z += 0.5f) p.add("Copper", gen::torus(0.15f, 0.04f, 6, 14), T(0, 0, z - 0.9f));
        p.add("Armor", gen::cylinderZ(0.17f, 0.17f, 0.3f, 12, true), T(0, 0, 2.8f));
        p.add("Dark", gen::box(0.4f, 0.5f, 1.8f), T(-0.3f, -0.1f, -1.9f));
        p.socket("muzzle", "muzzle", {0, 0, 3.0f});
        out.write(p);
    }
    {   // Droplet radiator emitter, struts and collector
        Part e;
        e.id = pid("droplet_emitter");
        e.name = "Droplet radiator emitter";
        e.category = "thermal";
        e.attach = "radiator.droplet";
        e.description = "Magnetically guided droplet radiator: a sheet of molten droplets at ~1,800 K flies to the collector. Fragile; stow for combat.";
        e.specs.set("mass_kg", 250); e.specs.set("rejection_W", 15e6); e.specs.set("temperature_K", 1800);
        e.add("Armor", gen::box(0.2f, 0.14f, 3.5f));
        e.add("Cyan", gen::box(0.06f, 0.06f, 3.3f), T(0.1f, 0.02f, 0));
        e.socket("deploy", "radiator.deploy", {0, 0, 0});
        out.write(e);
        Part s;
        s.id = pid("radiator_struts");
        s.name = "Radiator slider struts";
        s.category = "thermal";
        s.attach = "radiator.deploy";
        s.description = "Telescoping struts that carry the collector out along +X. Modelled at full extension.";
        s.specs.set("mass_kg", 40); s.specs.set("length_m", L);
        for (float z : {-1.72f, 1.72f}) s.add("Pipe", gen::box(L, 0.05f, 0.05f), T(L / 2, 0, z));
        out.write(s);
        Part c;
        c.id = pid("radiator_collector");
        c.name = "Droplet collector";
        c.category = "thermal";
        c.attach = "radiator.deploy";
        c.description = "Catches the droplet sheet and returns the coolant.";
        c.specs.set("mass_kg", 150);
        c.add("Armor", gen::box(0.16f, 0.12f, 3.5f));
        out.write(c);
    }
    {   // Gimbal yoke post: from the arm's inner edge to the outer ring's pitch bearing
        Part p;
        p.id = pid("gimbal_yoke_post");
        p.name = "Gimbal yoke post";
        p.category = "structure";
        p.attach = "gimbal.yoke";
        p.description = "Pitch-axis post and bearing joining the arm to the outer gimbal ring.";
        p.specs.set("mass_kg", 60);
        const float x0 = float(kRin - 0.05);
        p.add("Pipe", gen::cylinderZ(0.11f, 0.11f, float(kRin - kRingOuter) + 0.15f, 12, true), T(float(kRingOuter + kRin) / 2 - x0, 0, 0) * rotY(90));
        // The pitch pivot carries everything inboard (~40 kN each at 9 g): a housing about as deep as the arm (seen end-on
        // from the seat, only its size can say so), a collar with a bolt circle in the yaw housings' style, and cheek plates
        // above and below so the arm thickens round the joint
        p.add("Armor", gen::cylinderZ(0.3f, 0.3f, 0.3f, 24, true), rotY(90));
        p.add("Tungsten", gen::cylinderZ(0.34f, 0.34f, 0.03f, 24, true), T(-0.165f, 0, 0) * rotY(90));
        for (int k = 0; k < 10; ++k) {
            const float a = k * 36.f * float(sj::kDeg);
            p.add("Pipe", gen::cylinderZ(0.014f, 0.014f, 0.02f, 8, true), T(-0.19f, 0.3f * std::cos(a), 0.3f * std::sin(a)) * rotY(90));
        }
        // A doubler plate on the arm's face behind the housing, so the arm keeps its full depth through the joint (cheek
        // plates on the top and bottom edges were seen edge-on from the seat)
        // Dark and deeper than the arm (the arm's grey hid it), standing 1.5 cm proud, with six 4 cm metal bolts
        p.add("Armor", gen::box(0.03f, 1.0f, 1.2f), T(0.02f, 0, 0));
        for (float sy : {-1.f, 1.f}) for (float sz : {-1.f, 0.f, 1.f})
            p.add("Ring", gen::cylinderZ(0.02f, 0.02f, 0.02f, 10, true), T(-0.005f, sy * 0.42f, sz * 0.5f) * rotY(90));
        out.write(p);
    }
    {   // Sight ring
        Part p;
        p.id = pid("sight_ring");
        p.name = "Sight ring and avionics";
        p.category = "structure";
        p.attach = "structure.bridge";
        p.description = "Rear-centre ring joining the arms. Its 2.5 m opening lets the pilot see and shoot straight back past the drives. "
                        "Avionics bays sit above and below.";
        p.specs.set("mass_kg", 900);
        const float rz = float(kSightRingZ), rr = float(kSightRingR);
        p.add("Armor", gen::torus(rr, float(kSightRingTube), 8, 40));   // dark: from the seat it out-shone the roll bearing
        p.add("Dark", gen::torus(float(kSightHoleR) + 0.02f, 0.045f, 4, 32));
        p.add("Ring", gen::torus(rr, 0.02f, 3, 40), T(0, 0, float(kSightRingTube)));   // a metal lip (a lit ring read as a yellow plate from the seat)
        for (float sy : {-1.f, 1.f}) p.add("Armor", gen::box(0.8f, 0.42f, 0.62f), T(0, sy * (rr + 0.2f), 0));
        for (float sx : {-1.f, 1.f}) {
            const double a = (-90 + sx * kArcGapDeg) * sj::kDeg, r = (kRin + crescentOuter(-90 + sx * kArcGapDeg)) / 2;
            const QVector3D p0(float(r * std::cos(a)), 0, float(r * std::sin(a)) - rz), p1(sx * (rr + 0.12f), 0, 0);
            p.add("Armor", gen::box(0.34f, 0.5f, (p1 - p0).length() + 0.3f), orientZ((p0 + p1) / 2, p1 - p0));
        }
        p.socket("rcs_L", "rcs.block", {1.7f, 0, -3.25f - rz});
        p.socket("rcs_R", "rcs.block", {-1.7f, 0, -3.25f - rz});
        out.write(p);
    }
    {   // RCS block (+X version; mirror for -X)
        Part p;
        p.id = pid("rcs_block");
        p.name = "RCS block";
        p.category = "rcs";
        p.attach = "rcs.block";
        p.description = "Five-nozzle reaction control station: up, down, outboard (+X), fore and aft.";
        p.specs.set("mass_kg", 45); p.specs.set("nozzles", 5); p.specs.set("thrust_N_each", 80e3); p.specs.set("exhaust_velocity_m_s", 5000);
        p.add("Armor", gen::box(0.28f, 0.28f, 0.28f));
        const QVector3D ex[5] = {{0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        for (const QVector3D& e : ex) p.add("Dark", gen::cylinderZ(0.03f, 0.07f, 0.13f, 10, false), orientZ(e * 0.2f, e));
        out.write(p);
    }
    {   // Gimbal: outer ring (pitch), yaw yoke, pod
        Part o;
        o.id = pid("gimbal_outer_ring");
        o.name = "Outer gimbal ring";
        o.category = "gimbal";
        o.description = "Pitch ring. Doubles as the superconducting deflector coil.";
        o.specs.set("mass_kg", 400);
        // Dark armour grey: overhead from the seat it was the brightest thing in view (a light, polished ring in full sun)
        o.add("Armor", gen::torus(float(kRingOuter), 0.09f, 6, 44));
        o.add("Frame", gen::torus(float(kRingOuter) - 0.075f, 0.03f, 3, 44));   // the coil's winding, a dark band on the inner face
        for (float sy : {-1.f, 1.f}) {   // yaw bearing housings, where the yoke's stubs enter the ring (top and bottom): about
            // 26 kN each at 9 g, so the ring's biggest machined parts, twice its thickness, with a collar and a bolt circle
            o.add("Armor", gen::cylinderZ(0.13f, 0.13f, 0.3f, 12, true), T(0, sy * float(kRingOuter), 0) * rotX(90));   // dark: in sun, metal read as white plastic
            o.add("Tungsten", gen::cylinderZ(0.16f, 0.16f, 0.03f, 12, true), T(0, sy * (float(kRingOuter) - 0.165f), 0) * rotX(90));
            for (int k = 0; k < 8; ++k) {
                const float a = k * 45.f * float(sj::kDeg);
                o.add("Pipe", gen::cylinderZ(0.014f, 0.002f, 0.02f, 4, false),
                      T(0.125f * std::cos(a), sy * (float(kRingOuter) - 0.19f), 0.125f * std::sin(a)) * rotX(90));
            }
        }
        for (float sy : {-1.f, 1.f})
            o.add("Tungsten", gen::cylinderZ(0.08f, 0.08f, float(kRingOuter - kRingMiddle) + 0.1f, 8, false), T(0, sy * float(kRingOuter + kRingMiddle) / 2, 0) * rotX(90));
        out.write(o);
        Part m;
        m.id = pid("gimbal_yaw_yoke");
        m.name = "Yaw yoke";
        m.category = "gimbal";
        m.description = "Rear half-ring carrying the roll bearing.";
        m.specs.set("mass_kg", 250);
        QMatrix4x4 rotZ45; rotZ45.rotate(45, 0, 0, 1);
        for (int k = 0; k < 24; ++k) {   // a box-section half-ring (14 cm), behind the pod from the top stub to the bottom one
            const float a0 = float((-90 + k * 7.5) * sj::kDeg), a1 = float((-90 + (k + 1) * 7.5) * sj::kDeg), Rm = float(kRingMiddle);
            const QVector3D p0(0, Rm * std::sin(a0), -Rm * std::cos(a0)), p1(0, Rm * std::sin(a1), -Rm * std::cos(a1));
            m.add("Tungsten", gen::cylinderZ(0.099f, 0.099f, (p1 - p0).length() + 0.01f, 4, false), orientZ((p0 + p1) / 2, p1 - p0) * rotZ45);
        }
        m.add("Dark", gen::cylinderZ(0.32f, 0.28f, float(kRingMiddle - kPodR) + 0.05f, 16, true), T(0, 0, -float(kRingMiddle + kPodR) / 2));
        out.write(m);

        Part p;
        p.id = pid("cockpit_pod");
        p.name = "Soccer-ball cockpit pod";
        p.category = "cockpit";
        p.description = "Truncated-icosahedron cage with glass panels; a hexagon faces straight ahead. Rear and floor panels are opaque. "
                        "The pilot's eye is at the centre. A 600 kg water jacket doubles as radiation shielding.";
        p.specs.set("mass_kg", 1900); p.specs.set("jacket_water_kg", 600); p.specs.set("crew", 1);
        const mgen::Polyhedron P = mgen::soccerBall();
        const float R = float(kPodR);
        // Chamfered blocks, as in the cockpit interior: no square edges where the pilot can see or reach them
        auto box = [](float x, float y, float z) { return gen::chamferBox(x, y, z, std::min(0.025f, 0.3f * std::min({x, y, z}))); };
        // Frame members: box sections 2.6 cm across and 9 cm deep. The depth runs radially, so from the seat (the
        // centre) each member is seen end-on and stays thin, while from outside the cage reads as structure
        for (auto [i, j] : P.edges) {
            const QVector3D a = P.verts[size_t(i)] * (R + 0.01f), b = P.verts[size_t(j)] * (R + 0.01f);
            const QVector3D z = (b - a).normalized(), y = ((a + b) / 2).normalized(), x = QVector3D::crossProduct(y, z);
            QMatrix4x4 m(x.x(), y.x(), z.x(), (a.x() + b.x()) / 2, x.y(), y.y(), z.y(), (a.y() + b.y()) / 2,
                         x.z(), y.z(), z.z(), (a.z() + b.z()) / 2, 0, 0, 0, 1);
            // An open bar, 12 triangles: its ends are inside the nodes. The outer edges are cut so they catch the light
            const float w = 0.014f, hi = 0.055f, lo = -0.046f, c = 0.006f, h = (b - a).length() / 2 + 0.01f;
            MeshData bar, face;
            auto side = [&](MeshData& d, float x0, float y0, float x1, float y1, const QVector3D& n) {
                const QVector3D q0(x0, y0, -h), q1(x1, y1, -h), q2(x1, y1, h), q3(x0, y0, h);
                d.tri(q0, q1, q2, n); d.tri(q0, q2, q3, n);
            };
            side(bar, -w, lo, -w, hi - c, {-1, 0, 0}); side(bar, w, lo, w, hi - c, {1, 0, 0}); side(bar, -w + c, hi, w - c, hi, {0, 1, 0});
            side(bar, -w, hi - c, -w + c, hi, {-1, 1, 0}); side(bar, w, hi - c, w - c, hi, {1, 1, 0});
            p.add("Pipe", bar, m);
            // Its inner face, the one the pilot sees, is dark: struts silhouette against the sky rather than outshining a target
            side(face, -w, lo, w, lo, {0, -1, 0});
            p.add("Frame", face, m, Vis::Interior);
        }
        // A star at each node ties its three spars together (Kyle's idea; it was a ball and a hub): a point along each
        // spar, a valley in each corner between them and a raised middle. Six triangles outside, six inside
        for (size_t vi = 0; vi < P.verts.size(); ++vi) {
            const QVector3D v = P.verts[vi], at = v * (R + 0.01f);
            struct Spar { QVector3D dir, up; float angle; };
            std::vector<Spar> spars;
            const QVector3D ex = QVector3D::crossProduct(v, std::fabs(v.y()) < 0.9f ? QVector3D(0, 1, 0) : QVector3D(1, 0, 0)).normalized(), ey = QVector3D::crossProduct(v, ex);
            for (auto [ei, ej] : P.edges) {
                if (size_t(ei) != vi && size_t(ej) != vi) continue;
                const QVector3D w = P.verts[size_t(ei) == vi ? size_t(ej) : size_t(ei)];
                const QVector3D dir = (w - v).normalized();
                spars.push_back({dir, ((v + w) / 2).normalized(), std::atan2(QVector3D::dotProduct(dir, ey), QVector3D::dotProduct(dir, ex))});
            }
            std::sort(spars.begin(), spars.end(), [](const Spar& a, const Spar& b) { return a.angle < b.angle; });
            auto star = [&](const char* mat, float height, float rise, float reach, float valley, Vis vis) {   // height: the spars' face, out from their line
                const float s = height > 0 ? 1.f : -1.f;
                MeshData d;
                const QVector3D mid = at + v * (height + s * rise);
                for (size_t k = 0; k < spars.size(); ++k) {
                    const Spar &a = spars[k], &b = spars[(k + 1) % spars.size()];
                    const QVector3D ta = at + a.dir * reach + a.up * (height + s * 0.0015f), tb = at + b.dir * reach + b.up * (height + s * 0.0015f);
                    const QVector3D dip = at + (a.dir + b.dir).normalized() * valley + v * (height - s * 0.006f);
                    d.tri(mid, ta, dip, v * s); d.tri(mid, dip, tb, v * s);
                }
                p.add(mat, d, QMatrix4x4(), vis);
            };
            star("Foil", 0.055f, 0.010f, 0.085f, 0.030f, Vis::Always);
            star("Frame", -0.046f, 0.008f, 0.085f, 0.034f, Vis::Interior);
        }
        {   // A dim cyan line round the forward pane, on the inner edge of its frame: the gunsight window reads at a glance
            size_t fwd = 0;
            for (size_t f = 0; f < P.faces.size(); ++f) if (P.centers[f].z() > P.centers[fwd].z()) fwd = f;
            const auto& idx = P.faces[fwd];
            const QVector3D c = P.centers[fwd];
            for (size_t k = 0; k < idx.size(); ++k) {
                QVector3D a = P.verts[size_t(idx[k])] * (R - 0.038f), b = P.verts[size_t(idx[(k + 1) % idx.size()])] * (R - 0.038f);
                const QVector3D in = (c * (R - 0.038f) - (a + b) / 2).normalized() * 0.016f;
                p.add("Lens", gen::box(0.006f, 0.006f, (b - a).length() * 0.9f), orientZ((a + b) / 2 + in, b - a));
            }
        }
        for (size_t f = 0; f < P.faces.size(); ++f) {
            const QVector3D c = P.centers[f];
            const bool opaque = c.z() < -0.35f || (c.y() < -0.55f && c.z() < 0.35f);
            MeshData face, inner;
            const auto& idx = P.faces[f];
            QVector3D mid;
            for (int k : idx) mid += P.verts[size_t(k)];
            mid = mid / float(idx.size());
            for (size_t k = 0; k < idx.size(); ++k) {
                const QVector3D a = P.verts[size_t(idx[k])], b = P.verts[size_t(idx[(k + 1) % idx.size()])];
                face.tri(mid * R, a * R, b * R, c);
                inner.tri(mid * (R - 0.03f), a * (R - 0.03f), b * (R - 0.03f), -c);
            }
            if (opaque) {   // the water jacket: the inner skin sits 8 cm in, with the panel's edge showing its depth
                MeshData deep, rim;
                for (auto [ei, ej] : P.edges) {   // by the edge list: the face's corner order can't be relied on
                    if (std::find(idx.begin(), idx.end(), ei) == idx.end() || std::find(idx.begin(), idx.end(), ej) == idx.end()) continue;
                    const QVector3D a = P.verts[size_t(ei)], b = P.verts[size_t(ej)];
                    const QVector3D ia = mid + (a - mid) * 0.9f, ib = mid + (b - mid) * 0.9f;   // inset from the frame
                    deep.tri(mid * (R - 0.09f), ia * (R - 0.09f), ib * (R - 0.09f), -c);
                    const QVector3D n = QVector3D::crossProduct(ib - ia, c).normalized();
                    rim.tri(ia * (R - 0.03f), ib * (R - 0.03f), ib * (R - 0.09f), n);
                    rim.tri(ia * (R - 0.03f), ib * (R - 0.09f), ia * (R - 0.09f), n);
                }
                p.add("Hull", face);
                p.add("Wall", inner, QMatrix4x4(), Vis::Exterior);   // seen only through the glass from outside
                p.add("Tungsten", deep, QMatrix4x4(), Vis::Interior);   // mid grey: reads as a tank panel, not a hole
                p.add("Pipe", rim, QMatrix4x4(), Vis::Interior);
                p.add("Ring", gen::cylinderZ(0.032f, 0.034f, 0.035f, 6, false), orientZ(mid * (R - 0.107f), mid), Vis::Interior);   // fill port
                // capped: a blanking plug standing proud of the rim with a light face, so it can't read as an open hole
                p.add("Pipe", gen::cylinderZ(0.03f, 0.03f, 0.03f, 6, false), orientZ(mid * (R - 0.135f), mid), Vis::Interior);
                p.add("HullLight", gen::cylinderZ(0.001f, 0.03f, 0.005f, 6, false), orientZ(mid * (R - 0.1525f), mid), Vis::Interior);
                if (c.z() > -0.9f) {   // a seam band across the panel: it reads at its real size (not behind the seat: the bearing is there)
                    const QVector3D up0 = QVector3D::crossProduct(c, QVector3D(0, 1, 0)).length() > 0.1f ? QVector3D(0, 1, 0) : QVector3D(1, 0, 0);
                    const QVector3D across = QVector3D::crossProduct(c, up0).normalized();
                    p.add("Dark", gen::box(0.012f, 0.004f, 0.36f), orientZ(mid * (R - 0.094f) + QVector3D::crossProduct(across, c).normalized() * 0.09f, across), Vis::Interior);
                }
            }
            else {
                p.add("Glass", face, QMatrix4x4(), Vis::Exterior);   // from the seat you look out through the cage
                // The pane's retainer: a light flange inside each frame member, one per edge of this face
                for (auto [ei, ej] : P.edges) {
                    if (std::find(idx.begin(), idx.end(), ei) == idx.end() || std::find(idx.begin(), idx.end(), ej) == idx.end()) continue;
                    const QVector3D a = P.verts[size_t(ei)] * (R - 0.028f), b = P.verts[size_t(ej)] * (R - 0.028f);
                    const QVector3D in = (mid * (R - 0.028f) - (a + b) / 2).normalized() * 0.022f;
                    // a thin light line, run nearly to the node hubs, so the frame shows one crisp edge per pane and no gaps
                    // (only the face toward the seat: it is 6 mm deep)
                    const QVector3D along = (b - a) * 0.465f, out = mid.normalized(), ctr = (a + b) / 2 + in, across = in.normalized() * 0.004f;
                    MeshData strip;
                    auto quad = [&](const QVector3D& u, const QVector3D& v, const QVector3D& n) { strip.tri(u - along, v - along, v + along, n); strip.tri(u - along, v + along, u + along, n); };
                    quad(ctr - across - out * 0.003f, ctr + across - out * 0.003f, -out);
                    p.add("Ring", strip, QMatrix4x4(), Vis::Interior);
                }
            }
        }
        p.add("Dark", gen::cylinderZ(0.42f, 0.42f, 0.1f, 20, true), T(0, 0, -R - 0.02f));
        // Egress hatch on the panel behind the seat's left shoulder: a ring and a handle, seen from inside
        {
            // flat on that panel's inner skin: set by a rough bearing, its rim used to cut through to the outside
            const QVector3D want = QVector3D(0.55f, 0.25f, -0.8f).normalized();
            size_t hf = 0;
            for (size_t f = 1; f < P.faces.size(); ++f) if (QVector3D::dotProduct(P.centers[f], want) > QVector3D::dotProduct(P.centers[hf], want)) hf = f;
            QVector3D mid;
            for (int k : P.faces[hf]) mid += P.verts[size_t(k)];
            mid = mid / float(P.faces[hf].size());
            QMatrix4x4 hm = orientZ(mid * (R - 0.1f), mid);
            p.add("Pipe", gen::torus(0.26f, 0.022f, 4, 20), hm, Vis::Interior);
            p.add("Gold", gen::box(0.16f, 0.025f, 0.03f), hm * T(0, -0.18f, -0.03f), Vis::Interior);   // painted handle
        }
        // Forward of the chin and toed in 1.5 deg, so from the seat the barrels reach up toward the gunsight
        p.socket("repeater_L", "weapon.repeater", {0.5f, -0.98f, 0.3f}, {0, -1.5f, 0});
        p.socket("repeater_R", "weapon.repeater", {-0.5f, -0.98f, 0.3f}, {0, 1.5f, 0});
        p.socket("interior", "cockpit.interior", {0, 0, 0});
        out.write(p);
    }
    {   // Plasma repeater (under the pod's chin)
        Part p;
        p.id = pid("plasma_repeater");
        p.name = "Plasmoid repeater";
        p.category = "weapon";
        p.attach = "weapon.repeater";
        p.description = "Pod-mounted rapid-fire plasmoid gun. Reactor powered, no ammunition, heat limited.";
        p.specs.set("mass_kg", 90); p.specs.set("rate_hz", 8); p.specs.set("bolt_speed_km_s", 20); p.specs.set("damage", 4);
        p.add("Armor", gen::box(0.26f, 0.16f, 0.5f), T(0, 0.04f, 0.3f));
        p.add("Pipe", gen::cylinderZ(0.085f, 0.07f, 1.1f, 12, false), T(0, 0, 0.9f));
        for (float z : {0.65f, 0.9f, 1.15f}) p.add("Tungsten", gen::torus(0.095f, 0.016f, 6, 14), T(0, 0, z));   // field coils
        p.add("Cyan", gen::sphere(0.04f, 10, 8), T(0, 0, 1.47f));
        p.add("Foil", gen::torus(0.085f, 0.014f, 6, 16), T(0, 0, 1.42f));   // muzzle ring: frames the target from the seat
        // Field-coil emitter at the muzzle: a stack of confinement rings on a core, no ports (a plasma gun has no gas to turn
        // aside, so a muzzle brake was a firearm detail); from the seat the barrels still read as guns, not tubes
        p.add("Tungsten", gen::cylinderZ(0.075f, 0.075f, 0.16f, 12, true), T(0, 0, 1.31f));
        for (float z : {1.25f, 1.31f, 1.37f}) p.add("Frame", gen::torus(0.088f, 0.016f, 6, 16), T(0, 0, z));
        for (float sx : {-1.f, 1.f}) p.add("Frame", gen::box(0.06f, 0.08f, 0.08f), T(sx * 0.1f, 0.02f, 0.6f));   // trunnion blocks clasping the barrel
        p.add("Dark", gen::cylinderZ(0.015f, 0.015f, 0.35f, 8, true), T(0, 0.06f, -0.1f));   // power cable back into the shell
        p.add("HullLight", gen::cylinderZ(0.1f, 0.1f, 0.08f, 12, true), T(0, 0, 0.55f));   // cooling collar
        p.socket("muzzle", "muzzle", {0, 0, 1.55f});
        out.write(p);
    }
    {   // Cockpit interior: display bezels and the three screens (the seat and controls are their own parts)
        Part p;
        p.id = pid("cockpit_interior");
        p.name = "Cockpit interior";
        p.category = "cockpit";
        p.attach = "cockpit.interior";
        p.description = "Seen only from the seat: three displays (systems left, ship diagram on the centre console, navigation right) "
                        "kept out of the band the repeater fire rises through, and a status console strip above the forward view.";
        p.specs.set("mass_kg", 0);   // its mass is in the pod's
        const float d = float(sj::kDeg);
        // Every block in here has its edges chamfered (owner, 2026-12-29: square corners in a cockpit read as blocky, and
        // as lethal): 2.5 cm, or 30% of the thinnest side, so thin strips keep their shape
        // Strips and rods thinner than 2.5 cm are plain: their bevels would be a pixel wide, at 44 triangles for 12
        auto box = [](float x, float y, float z) {
            const float thin = std::min({x, y, z});
            return thin < 0.025f ? gen::box(x, y, z) : gen::chamferBox(x, y, z, std::min(0.025f, 0.3f * thin));
        };
        // A screen facing the eye at azimuth az (positive left), elevation e, distance rr: bezel 4 cm deep, and an arm
        // straight back to the shell so it is carried by structure
        // flat: the screen faces straight back at the pilot (parallel to the forward view), so it is drawn as a true
        // rectangle with level, upright text even well off to the side; otherwise it faces the eye (for the console,
        // which is looked down at)
        auto screen = [&](int display, float az, float e, float rr, float w, float h, bool flat = false, float turn = 0) {
            const QVector3D dir(std::sin(az * d) * std::cos(e * d), std::sin(e * d), std::cos(az * d) * std::cos(e * d));
            // Flat screens face straight back, parallel to the view plane: from the seat they read as true rectangles with
            // level, upright type (any turn toward the eye makes the rows converge and the type lean). The housing's inboard
            // side and its hood still show, as they sit well off the axis
            // square to the view (any tilt makes the type lean), or turned toward the pilot by turn degrees
            const float tz = (az > 0 ? 1.f : -1.f) * turn * d;
            const QVector3D fz = flat ? QVector3D(std::sin(tz), 0, std::cos(tz)) : dir;
            const QVector3D sx = (QVector3D(1, 0, 0) - QVector3D::dotProduct(QVector3D(1, 0, 0), fz) * fz).normalized();
            const QVector3D sy = QVector3D::crossProduct(fz, sx);
            QMatrix4x4 m(sx.x(), sy.x(), fz.x(), dir.x() * rr, sx.y(), sy.y(), fz.y(), dir.y() * rr, sx.z(), sy.z(), fz.z(), dir.z() * rr, 0, 0, 0, 1);
            // Everything on the housing comes from one bezel width bz, so the parts stay on it whatever the screen's size or
            // turn: the housing's chamfer stays inside the bezel (a wider one cut back behind the glass's edge and left the
            // trim strips floating), and the strips and hood sit on its face
            const float bz = 0.015f, depth = 0.07f;
            QMatrix4x4 bez = m; bez.translate(0, 0, depth / 2 + 0.002f);   // its front face 2 mm behind the glass (+Z runs away from the eye)
            // A flat screen's housing, trim, hood and glass are their own parts now (cockpit/display-left and -right, made
            // with tools/partforge and mounted as ship nodes); this draws only what carries them
            if (!flat) p.add("Frame", gen::chamferBox(w + 2 * bz, h + 2 * bz, depth, 0.6f * bz), bez);   // housing, 7 cm deep, a narrow dark bezel
            auto trim = [&](float x, float y, float sx, float sy) {   // a light strip on the bezel's face
                QMatrix4x4 t = m; t.translate(x, y, -0.003f);
                p.add("Tungsten", gen::box(sx, sy, 0.006f), t);
            };
            const float in = az > 0 ? -1.f : 1.f, out = -in;
            // a thin light lip on the top and inboard edges only: it catches the light without framing the screen in white
            if (!flat) {
                trim(in * (w / 2 + bz / 2), 0, 0.005f, h + bz);
                trim(0, h / 2 + bz / 2, w + bz, 0.005f);
            }
            if (flat) {
                // What the eye sees carrying it: a post from under the housing down to the coaming, a thin brace splayed
                // outboard, and the screen's cable down the post
                auto onCoaming = [&](float a) {
                    const float ce = -37.f;
                    return QVector3D(std::sin(a * d) * std::cos(ce * d), std::sin(ce * d), std::cos(a * d) * std::cos(ce * d)) * 0.97f;
                };
                const QVector3D top = m.map(QVector3D(0, -h / 2 - bz, 0.04f)), base = onCoaming(az * 0.92f);
                p.add("Frame", box(0.04f, 0.04f, (base - top).length()), orientZ((top + base) / 2, base - top));
                p.add("Tungsten", box(0.07f, 0.03f, 0.06f), orientZ(top, base - top));   // the clamp under the housing
                const QVector3D btop = m.map(QVector3D(out * w * 0.3f, -h / 2 - bz, 0.04f)), bbase = onCoaming(az * 1.18f);
                p.add("Frame", box(0.02f, 0.02f, (bbase - btop).length()), orientZ((btop + bbase) / 2, bbase - btop));
                {   // a web plate between post and brace, so the support reads as one solid piece, not a stand (outboard only)
                    MeshData web;
                    const QVector3D n = QVector3D::crossProduct(base - top, btop - top).normalized();
                    for (float sg : {1.f, -1.f}) { web.tri(top, base, bbase, n * sg); web.tri(top, bbase, btop, n * sg); }
                    p.add("Dark", web);
                }
                const QVector3D ctop = m.map(QVector3D(-out * 0.03f, -h / 2 - bz, 0.055f)), cbase = onCoaming(az * 0.92f) + QVector3D(-out * 0.03f, 0, 0.02f);
                p.add("Dark", gen::cylinderZ(0.0075f, 0.0075f, (cbase - ctop).length(), 6, true), orientZ((ctop + cbase) / 2, cbase - ctop));
            }
            QMatrix4x4 sm = m; sm.rotate(180, 0, 1, 0); sm.rotate(90, 1, 0, 0);
            if (!flat) p.add(QString("Display%1").arg(display), gen::quadXZ(w, h), sm);
            const float arm = 1.04f - rr - 0.045f;
            if (!flat && arm > 0.02f) p.add("Tungsten", box(0.04f, 0.04f, arm), orientZ(dir * (rr + 0.045f + arm / 2), dir));   // out to the shell
        };
        // Systems left and navigation right: fully in the default view, low and out of the line of fire
        // Side screens: inboard and up from where they were (15-33 deg out, 14-26 deg down), so both are whole in the
        // narrowest view players use (60 deg: about +-37 deg across, +-30 deg up and down)
                // Owner, 2026-12-29: another 25% (0.3875 x 0.2425 m), out and up with the bottom edge kept, and turned 8 deg in
        screen(0, 33.4f, -17.2f, 0.8f, 0.3875f, 0.2425f, true, 8.f);
        screen(2, -33.4f, -17.2f, 0.8f, 0.3875f, 0.2425f, true, 8.f);
        {   // A breaker strip on the left sill, beside the coaming's end
            const float az = 25.f, e = -39.5f;
            const QVector3D dir(std::sin(az * d) * std::cos(e * d), std::sin(e * d), std::cos(az * d) * std::cos(e * d));
            QMatrix4x4 m = T(dir * 0.97f); m.rotate(az, 0, 1, 0); m.rotate(-e, 1, 0, 0);
            p.add("Frame", box(0.13f, 0.035f, 0.05f), m);
            for (int k = 0; k < 5; ++k) p.add("Pipe", box(0.01f, 0.008f, 0.006f), m * T(-0.048f + k * 0.024f, 0.02f, -0.012f));   // breakers, unlit
        }
        // Coaming: a dark lip across the foot of the forward glass, so the guns rise from structure
        for (int k = -3; k <= 3; ++k) {
            const float az = k * 6.5f, e = -37.f;
            const QVector3D dir(std::sin(az * d) * std::cos(e * d), std::sin(e * d), std::cos(az * d) * std::cos(e * d));
            QMatrix4x4 m = T(dir * 0.98f); m.rotate(az, 0, 1, 0); m.rotate(-e, 1, 0, 0);
            p.add("Armor", gen::box(0.12f, 0.06f, 0.144f), m * T(0, 0, -0.008f));   // its far edge stops inside the pod's glass
            QMatrix4x4 top = m; top.translate(0, 0.032f, -0.045f);
            p.add("Ring", box(0.12f, 0.006f, 0.07f), top);    // a light top face, catching the light
            QMatrix4x4 lip = m; lip.translate(0, 0.033f, -0.082f);
            p.add("Ring", box(0.12f, 0.014f, 0.014f), lip);     // a metal edge (amber means caution, so no ochre on structure)
        }
        // The console under the forward view, below the band the repeater fire rises through: the ship diagram, and
        // under it the status strip (it used to hang in the overhead glass, where targets go in a turn)
        // It is open in the middle, a footwell: the pilot's shins pass through it to the footrests on the lower pane
        for (int k = -4; k <= 4; ++k) {
            if (std::abs(k) < 3) continue;
            const float az = k * 11.f;
            const QVector3D dir(std::sin(az * d) * std::cos(-60.f * d), std::sin(-60.f * d), std::cos(az * d) * std::cos(-60.f * d));
            QMatrix4x4 m = T(dir * 0.9f);
            m.rotate(az, 0, 1, 0); m.rotate(60.f, 1, 0, 0);
            p.add("Armor", box(0.175f, 0.5f, 0.05f), m);
            QMatrix4x4 top = m; top.translate(0, 0.25f, 0.02f);
            p.add("HullLight", box(0.175f, 0.02f, 0.09f), top);   // the shelf's top edge, a lighter metal
            QMatrix4x4 lip = m; lip.translate(0, 0.24f, -0.03f);
            p.add("Ring", box(0.175f, 0.006f, 0.006f), lip);   // a thin metal rim (cyan is the gunsight pane's)
        }
        for (float sx : {-1.f, 1.f}) p.add("Armor", box(0.02f, 0.5f, 0.1f), T(sx * 0.19f, -0.773f, 0.412f) * rotX(60));   // the footwell's cheeks
        // What the side screens' posts stand on: a rail from each end of the coaming, with a leg down to the console
        for (float sx : {-1.f, 1.f}) {
            auto bar = [&](QVector3D a, QVector3D b) { p.add("Armor", gen::box(0.05f, 0.03f, (b - a).length() + 0.03f), orientZ((a + b) / 2, b - a)); };
            const QVector3D end(sx * 0.27f, -0.6f, 0.73f), post(sx * 0.395f, -0.592f, 0.666f), brace(sx * 0.491f, -0.592f, 0.599f), shelf(sx * 0.363f, -0.66f, 0.565f);
            bar(end, post); bar(post, brace); bar(post, shelf);
        }
        // Raised to just under the gun tips (top edge about 29 deg down), whole in the default view
        screen(1, 0.f, -37.5f, 0.76f, 0.29f, 0.23f);
        for (float az : {-37.f, 37.f}) for (int r = 0; r < 2; ++r) for (int k = 0; k < 3; ++k) {   // switch caps either side
            const float a = az + (k - 1.f) * 6.f, e = -50.f - r * 8.f;
            const QVector3D dir(std::sin(a * d) * std::cos(e * d), std::sin(e * d), std::cos(a * d) * std::cos(e * d));
            {   // a tapered cap: no square corner toward the pilot, in 16 triangles
                QMatrix4x4 cap = orientZ(dir * 0.86f, dir); cap.scale(1.f, 0.85f, 1.f); cap.rotate(45, 0, 0, 1);
                p.add("Tungsten", gen::cylinderZ(0.038f, 0.046f, 0.03f, 4, true), cap);
            }
            p.add("Ring", box(0.05f, 0.04f, 0.008f), orientZ(dir * 0.842f, dir));
            // unlit caps at rest: lit cyan squares meant nothing and borrowed the gunsight's colour
            p.add("Pipe", box(0.016f, 0.016f, 0.005f), orientZ(dir * 0.836f, dir) * T(0, 0.01f, 0));
        }
        // The fittings that belong to the Metis pod's cage (grab handles on its members, the roll bearing and its union and
        // hoses, the water-jacket manifold) are a part of their own: hulls with a different shell mount bulkheads and
        // frames made for theirs, and these would float in them
        Part cage;
        cage.id = "cockpit/gimbal/cage-fittings";
        cage.name = "Pod cage fittings";
        cage.category = "cockpit";
        cage.description = "Seen only from the seat, inside the SJ-2's spherical pod: grab handles on the cage, the roll bearing behind "
                           "the seat with its rotary union and hoses, and the water-jacket manifold. Mount it on the cockpit interior.";
        cage.specs.set("mass_kg", 0);
        // Grab handles on the frame beside the screens: each runs along the most upright member near the bearing, on two
        // standoffs to it, so it is plainly bolted to structure (they once sat on a sphere and floated in the panes)
        {
            const mgen::Polyhedron P = mgen::soccerBall();
            const float R = float(kPodR);
            for (float sx : {-1.f, 1.f}) {
                const QVector3D want = QVector3D(sx * std::sin(62 * d), std::sin(-5 * d), std::cos(62 * d)).normalized();
                float bestScore = -1e9f; QVector3D ba, bb;
                for (auto [i, j] : P.edges) {
                    const QVector3D a = P.verts[size_t(i)].normalized(), b = P.verts[size_t(j)].normalized();
                    const QVector3D m = (a + b).normalized();
                    const float off = std::acos(std::clamp(QVector3D::dotProduct(m, want), -1.f, 1.f)) / d;   // deg from the bearing
                    if (off > 30) continue;
                    const float score = std::fabs((b - a).normalized().y()) * 40 - off;   // upright first, then near
                    if (score > bestScore) { bestScore = score; ba = a; bb = b; }
                }
                if (bestScore < -1e8f) continue;
                const QVector3D p0 = (ba + (bb - ba) * 0.28f) * (R - 0.19f), p1 = (ba + (bb - ba) * 0.72f) * (R - 0.19f);
                cage.add("Ring", gen::cylinderZ(0.012f, 0.012f, (p1 - p0).length(), 6, true), orientZ((p0 + p1) / 2, p1 - p0));
                for (const QVector3D& e : {p0, p1}) {   // standoffs out to the member's inner face
                    const QVector3D n = e.normalized(), q = n * (R - 0.055f);
                    cage.add("Tungsten", gen::cylinderZ(0.009f, 0.009f, (q - e).length(), 5, false), orientZ((e + q) / 2, q - e));
                    cage.add("Tungsten", box(0.04f, 0.04f, 0.012f), orientZ(q, n));   // foot plate on the member
                }
            }
        }
        {   // The pod hangs on its roll bearing, on the shell straight behind the seat (the yaw yoke carries it; the hoop
            // overhead is a stage further out and never touches the pod). From the seat: the bearing's ring and the struts
            // spreading its load into the cage's nodes (this part is drawn from the seat only)
            const mgen::Polyhedron P = mgen::soccerBall();
            const float R = float(kPodR), zr = -(0.915f * R - 0.06f);   // just inside the rear hexagon's panel (0.915 R out)
            cage.add("Frame", gen::torus(0.3f, 0.035f, 5, 24), T(0, 0, zr));
            cage.add("Tungsten", gen::torus(0.24f, 0.015f, 3, 24), T(0, 0, zr + 0.02f));   // the race, a step in
            for (const QVector3D& v : P.verts) {
                if (v.normalized().z() > -0.62f) continue;   // the nodes round the bearing
                const QVector3D q = v.normalized() * (R - 0.085f);   // inside the panels' faces: nearer, the foot plates' corners showed outside
                const QVector3D on = QVector3D(q.x(), q.y(), 0).normalized() * 0.3f + QVector3D(0, 0, zr);
                cage.add("Frame", gen::box(0.06f, 0.06f, (q - on).length()), orientZ((q + on) / 2, q - on));
                cage.add("Tungsten", gen::box(0.1f, 0.1f, 0.015f), orientZ(q - (q - on).normalized() * 0.01f, q - on));   // foot plate at the node
            }
            // Everything the pod needs crosses this joint: a rotary union on the axis (coolant, air, power and data),
            // with two coolant hoses to the nearest jacket ports and a cable bundle to the seat
            cage.add("Frame", gen::cylinderZ(0.1f, 0.1f, 0.03f, 12, true), T(0, 0, zr + 0.03f));
            cage.add("Pipe", gen::cylinderZ(0.07f, 0.07f, 0.12f, 12, true), T(0, 0, zr + 0.1f));
            cage.add("Ring", gen::torus(0.07f, 0.008f, 4, 12), T(0, 0, zr + 0.16f));
            auto line = [&](QVector3D a, QVector3D b, QVector3D bow, float r) {   // a hose: three straight runs with a gentle bend
                QVector3D prev = a;
                for (int k = 1; k <= 3; ++k) {
                    const float t = k / 3.f;
                    const QVector3D q = a + (b - a) * t + bow * (4 * t * (1 - t));
                    cage.add("Dark", gen::cylinderZ(r, r, (q - prev).length() + r, 6, false), orientZ((prev + q) / 2, q - prev));
                    prev = q;
                }
            };
            // the jacket port nearest the union: the opaque panel beside the rear one, up and to the right
            QVector3D port;
            float bestD = 1e9f;
            for (size_t f = 0; f < P.faces.size(); ++f) {
                const QVector3D cc = P.centers[f];
                if (cc.z() < -0.9f || !(cc.z() < -0.35f)) continue;
                QVector3D mid;
                for (int k : P.faces[f]) mid += P.verts[size_t(k)];
                mid = mid / float(P.faces[f].size());
                const QVector3D at = mid * (R - 0.13f);
                const float dd = (at - QVector3D(0, 0.4f, zr)).length();
                if (dd < bestD) { bestD = dd; port = at; }
            }
            for (float o : {-0.03f, 0.03f})
                line(QVector3D(o, 0.05f, zr + 0.12f), port + QVector3D(o, 0, 0), QVector3D(0, 0, 0.22f), 0.015f);   // bowed in, clear of the strut
            line(QVector3D(0, -0.06f, zr + 0.12f), QVector3D(0.17f, -0.2f, -0.49f), QVector3D(0, 0, 0.06f), 0.012f);   // to the seat back
            for (float sx : {-1.f, 1.f}) {   // the overhead console hangs from the cage's members by a strut at each end
                const QVector3D a(sx * 0.27f, 0.51f, 0.74f), b(sx * 0.326f, 0.611f, 0.868f);
                cage.add("Frame", box(0.022f, 0.022f, (b - a).length()), orientZ((a + b) / 2, b - a));
            }
        }
        {   // Water-jacket manifold round the back of the pod at shoulder height, valves where a look over either shoulder finds them
            // It follows the cage's members (never across open glass), clamped at each node
            const mgen::Polyhedron P = mgen::soccerBall();
            const float R = float(kPodR), rp = R - 0.115f;   // just inside the members' inner faces
            std::vector<int> clamped;
            for (auto [i, j] : P.edges) {
                const QVector3D a = P.verts[size_t(i)], b = P.verts[size_t(j)];
                if (a.z() > -0.25f || b.z() > -0.25f || std::fabs(a.y()) > 0.45f || std::fabs(b.y()) > 0.45f) continue;   // the band behind the seat
                const QVector3D pa = a * rp, pb = b * rp;
                cage.add("Pipe", gen::cylinderZ(0.0125f, 0.0125f, (pb - pa).length(), 5, false), orientZ((pa + pb) / 2, pb - pa));   // grey: copper read as a second frame colour
                for (int k : {int(i), int(j)}) if (std::find(clamped.begin(), clamped.end(), k) == clamped.end()) {   // one at each node, however many pipes meet there
                    clamped.push_back(k); const QVector3D v = P.verts[size_t(k)];
                    cage.add("Tungsten", gen::cylinderZ(0.02f, 0.02f, 0.03f, 6, false), orientZ(v * (R - 0.11f), v));   // pipe clamp
                }
            }
            for (float az : {125.f, 235.f}) {   // valves on the members nearest these bearings
                const QVector3D want(std::sin(az * d), 0.1f, std::cos(az * d));
                size_t best = 0;
                for (size_t k = 0; k < P.verts.size(); ++k) if ((P.verts[k] - want.normalized()).length() < (P.verts[best] - want.normalized()).length()) best = k;
                const QVector3D at = P.verts[best];
                cage.add("Tungsten", gen::box(0.07f, 0.07f, 0.06f), orientZ(at * (R - 0.13f), at));
                cage.add("Pipe", box(0.1f, 0.014f, 0.014f), orientZ(at * (R - 0.175f), at));   // T-handle, plain metal (it read as a lamp)
                cage.add("Pipe", box(0.014f, 0.014f, 0.05f), orientZ(at * (R - 0.155f), at));
            }
        }
        // The status console overhead, just inside the default view (25-35 deg up), above the gunsight pane: notices are
        // read without looking down. Its arm runs out to the shell along the line of sight, hidden behind it
        screen(3, 0.f, 34.f, 0.82f, 0.56f, 0.105f);   // near the top of the 80 deg view
        // The seat, the stick and throttle, the pilot's arms and the whole pilot are part forge parts (cockpit/flight-seat
        // and the rest), mounted as ship nodes about the eye so the controls can move with what is commanded
        out.write(p);
        out.write(cage);
    }

    // ---------------- Assembly ----------------
    Ship s;
    s.id = "metis";
    s.name = "SJ-2 Metis";
    s.cls = "Gimballed-pod fighter";
    s.flyable = true;
    s.description = "The crew pod sits in a three-axis gimbal at the centre of mass, inside a crescent thrust body. "
                    "The pilot aims the pod; the flight computer swings the body so the drives point where thrust is commanded.";
    s.specs.set("mass_dry_kg", 12000); s.specs.set("propellant_kg", kPropMax); s.specs.set("span_m", 10.6);
    s.specs.set("note", "Flight model, mass and hit volume come from core/ShipDesign.h for now.");
    s.channel("gimbal.pitch", -40, 40, 0, "Outer ring about X, deg (game: pod attitude relative to the body)");
    s.channel("gimbal.yaw", -30, 30, 0, "Yaw yoke about Y, deg");
    s.channel("gimbal.roll", -90, 90, 0, "Pod about Z, deg");
    s.channel("radiator.extension", 0, 1, 1, "Droplet radiators: 0 stowed, 1 deployed");
    standardSkins(s, "Io Guard", "#a88a34");
    s.node("body").set("note", "Body frame: origin at the gimbal centre, +Z thrust.");
    auto screen = [&](const char* id, int display, int w, int h, const char* task) {
        J sc = J::obj();
        sc.set("id", id); sc.set("display", display); sc.set("size", J::arr({w, h})); sc.set("task", task);
        s.screens.push(sc);
    };
    screen("cockpit.left", 0, 768, 480, "systems");     // the 512x320 layout drawn at 1.5x: crisper on the larger glass
    screen("cockpit.center", 1, 400, 318, "ship");       // the glass's shape (0.29 x 0.23 m)
    screen("cockpit.right", 2, 768, 480, "targeting");
    screen("cockpit.top", 3, 1024, 192, "status");
    for (int side = 0; side < 2; ++side) {
        const QString X = side == 0 ? "L" : "R";
        J& arm = s.node("arm_" + X, "body", pid("crescent_arm"));
        if (side) arm.set("mirror", "x");
        s.node("nacelle_" + X, "arm_" + X, pid("drive_nacelle")).set("socket", "nacelle");
        s.node("nozzle_" + X, "nacelle_" + X, pid("magnetic_nozzle")).set("socket", "nozzle");
        s.node("rcs_fore_" + X, "nacelle_" + X, pid("rcs_block")).set("socket", "rcs");
        s.node("tank_dorsal_" + X, "arm_" + X, pid("water_tank")).set("socket", "tank_dorsal");
        s.node("tank_ventral_" + X, "arm_" + X, pid("water_tank")).set("socket", "tank_ventral");
        s.node("coilgun_" + X, "arm_" + X, pid("coilgun")).set("socket", "coilgun");
        s.node("radiator_" + X, "arm_" + X, pid("droplet_emitter")).set("socket", "radiator");
        {
            J& n = s.node("radiator_struts_" + X, "radiator_" + X, pid("radiator_struts"));
            n.set("socket", "deploy");
            J j = joint("stretch", {1, 0, 0}, "radiator.extension");
            j.set("min", 0.01); j.set("max", 1); j.set("maxRate", 0.5);
            n.set("joint", j);
        }
        {
            J& n = s.node("radiator_collector_" + X, "radiator_" + X, pid("radiator_collector"));
            n.set("socket", "deploy");
            J j = joint("prismatic", {1, 0, 0}, "radiator.extension");
            j.set("scale", L); j.set("min", 0); j.set("max", L); j.set("maxRate", 2.25);
            n.set("joint", j);
        }
        s.node("yoke_post_" + X, "arm_" + X, pid("gimbal_yoke_post")).set("socket", "yoke");
    }
    s.node("sight_ring", "body", pid("sight_ring")).set("pos", v3(0, 0, float(kSightRingZ)));
    s.node("rcs_aft_L", "sight_ring", pid("rcs_block")).set("socket", "rcs_L");
    {
        J& n = s.node("rcs_aft_R", "sight_ring", pid("rcs_block"));
        n.set("socket", "rcs_R"); n.set("mirror", "x");
    }
    {
        J& n = s.node("gimbal_outer", "body", pid("gimbal_outer_ring"));
        J j = joint("revolute", {1, 0, 0}, "gimbal.pitch");
        j.set("maxRate", 300);
        n.set("joint", j);
    }
    {
        J& n = s.node("gimbal_yaw", "gimbal_outer", pid("gimbal_yaw_yoke"));
        J j = joint("revolute", {0, 1, 0}, "gimbal.yaw");
        j.set("maxRate", 300);
        n.set("joint", j);
    }
    {
        J& n = s.node("pod", "gimbal_yaw", pid("cockpit_pod"));
        J j = joint("revolute", {0, 0, 1}, "gimbal.roll");
        j.set("maxRate", 300);
        n.set("joint", j);
    }
    s.node("repeater_L", "pod", pid("plasma_repeater")).set("socket", "repeater_L");
    {
        J& n = s.node("repeater_R", "pod", pid("plasma_repeater"));
        n.set("socket", "repeater_R"); n.set("mirror", "x");
    }
    {
        J& n = s.node("interior", "pod", pid("cockpit_interior"));
        n.set("socket", "interior"); n.set("visible", "interior");
    }
    out.write(s);
}
