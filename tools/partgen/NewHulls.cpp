// SJ-3 Thebe, SJ-4 Adrastea, SJ-5 Himalia, SJ-6 Carme: new hulls on the same technology base
// (fusion drives with magnetic nozzles, water propellant, droplet/panel radiators, coilguns,
// plasma repeaters, deflector coils). Each reuses Metis and Amalthea parts where the technology
// is the same, and adds only the parts that make its silhouette and role.

#include "PartGen.h"

#include <cmath>

namespace {
constexpr float kPi = 3.14159265f;

J& place(Ship& s, const QString& id, const QString& parent, const QString& part, const QVector3D& pos,
         const QVector3D& rot = {}, const char* mirror = nullptr, float scale = 0) {
    J& n = s.node(id, parent, part);
    n.set("pos", v3(pos));
    if (!rot.isNull()) n.set("rot", v3(rot));
    if (scale > 0) n.set("scale", scale);
    if (mirror) n.set("mirror", mirror);
    return n;
}

J revolute(const QVector3D& axis, const QString& ch, double scale = 1, double offset = 0, double min = -1e9, double max = 1e9, double rate = 0) {
    J j = joint("revolute", axis, ch);
    if (scale != 1) j.set("scale", scale);
    if (offset != 0) j.set("offset", offset);
    if (min > -1e8) j.set("min", min);
    if (max < 1e8) j.set("max", max);
    if (rate > 0) j.set("maxRate", rate);
    return j;
}

// Metis droplet radiator (emitter + stretch struts + prismatic collector) on a node.
void dropletRadiator(Ship& s, const QString& id, const QString& parent, const QVector3D& pos, const QVector3D& rot, const char* mirror = nullptr) {
    place(s, id, parent, "cooling/droplet-emitter", pos, rot, mirror);
    J& st = s.node(id + "_struts", id, "cooling/radiator-struts");
    st.set("socket", "deploy");
    J j = joint("stretch", {1, 0, 0}, "radiator.extension"); j.set("min", 0.01); j.set("max", 1);
    st.set("joint", j);
    J& co = s.node(id + "_collector", id, "cooling/droplet-collector");
    co.set("socket", "deploy");
    J k = joint("prismatic", {1, 0, 0}, "radiator.extension"); k.set("scale", 4.5); k.set("min", 0); k.set("max", 4.5);
    co.set("joint", k);
}

// A Metis-style drive: nacelle plus magnetic nozzle, with the nacelle's inboard (-X) side facing `inboard`.
void metisDrive(Ship& s, const QString& id, const QString& parent, const QVector3D& pos, float rollDeg) {
    place(s, id, parent, "thruster/fusion", pos, {0, 0, rollDeg});
    s.node(id + "_nozzle", id, "thruster/magnetic-nozzle").set("socket", "nozzle");
}
} // namespace

// ---------------------------------------------------------------- SJ-3 Thebe
void buildThebe(Out& out) {
    {
        Part p;
        p.id = "thebe/fuselage";
        p.name = "Needle fuselage";
        p.category = "structure";
        p.description = "Faceted octagonal fuselage with the cockpit under a bubble canopy in the nose. Light structure, little armour: speed is the protection.";
        p.specs.set("mass_kg", 2600);
        // Tail, cockpit section and nose. The cockpit section is drawn from outside only: from the seat (eye at 0, 0.8, 2.5)
        // you see the cockpit tub and, through the canopy, out over the nose
        auto oct = [](std::vector<std::pair<float, float>> pr) { return gen::lathe(pr, 8, kPi / 8, 2 * kPi, true); };
        p.add("Hull", oct({{0, -4.2f}, {0.55f, -4.2f}, {0.75f, -3.6f}, {0.8f, 1.3f}}));
        p.add("Hull", oct({{0.8f, 1.3f}, {0.8f, 2.0f}, {0.72f, 3.9f}}), QMatrix4x4(), Vis::Exterior);
        p.add("Hull", oct({{0.72f, 3.9f}, {0.62f, 4.5f}, {0.32f, 6.6f}, {0, 7.4f}}));
        p.add("Hull", oct({{0, 1.3f}, {0.8f, 1.3f}}));   // the bulkhead behind the seat, both sides
        p.add("Armor", gen::box(0.3f, 0.22f, 4.4f), T(0, 0.8f, -1.6f));
        p.add("Armor", gen::box(0.22f, 0.18f, 3.0f), T(0, -0.82f, -1.5f));
        for (float sx : {-1.f, 1.f}) p.add("Accent", gen::box(0.04f, 0.03f, 1.4f), T(sx * 0.46f, 0.5f, 5.0f) * rotY(sx * 4.f));
        MeshData canopy;
        canopy.append(gen::sphere(1.0f, 24, 8, 0, 2 * kPi, 0, kPi / 2), QMatrix4x4());
        QMatrix4x4 cm = T(0, 0.55f, 2.6f); cm.scale(0.5f, 0.45f, 1.3f);
        p.add("Glass", canopy, cm, Vis::Exterior);
        QMatrix4x4 fm = T(0, 0.55f, 2.6f); fm.scale(0.51f, 0.46f, 1.31f);
        p.add("Frame", gen::torus(1.0f, 0.04f, 6, 32), fm * rotX(90));        // canopy sill
        p.add("Frame", gen::torus(1.0f, 0.025f, 6, 16, kPi), T(0, 0.55f, 3.3f) * QMatrix4x4(0.47f, 0, 0, 0, 0, 0.4f, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1));   // windscreen bow
        // The cockpit tub, seen only from the seat
        for (float sx : {-1.f, 1.f}) p.add("Wall", gen::box(0.04f, 0.95f, 2.5f), T(sx * 0.47f, 0.08f, 2.6f), Vis::Interior);
        p.add("Wall", gen::box(0.98f, 0.04f, 2.5f), T(0, -0.4f, 2.6f), Vis::Interior);
        p.add("Wall", gen::box(0.98f, 1.0f, 0.04f), T(0, 0.1f, 1.36f), Vis::Interior);
        p.add("Frame", gen::box(0.9f, 0.95f, 0.5f), T(0, 0.1f, 3.72f) * rotX(-12), Vis::Interior);   // instrument coaming
        p.socket("drive", "drive.core", {0, 0, -4.2f});
        p.socket("tank_L", "tank.water", {1.18f, -0.1f, -0.4f});
        p.socket("tank_R", "tank.water", {-1.18f, -0.1f, -0.4f});
        p.socket("repeater_L", "weapon.repeater", {0.34f, -0.66f, 3.7f});
        p.socket("repeater_R", "weapon.repeater", {-0.34f, -0.66f, 3.7f});
        p.socket("coilgun", "weapon.coilgun", {0, -1.05f, 0.6f});
        p.socket("fin_L", "radiator.fin", {0.72f, 0.1f, -2.4f});
        p.socket("fin_R", "radiator.fin", {-0.72f, 0.1f, -2.4f});
        out.write(p);
    }
    {
        Part p;
        p.id = "thebe/drive-core";
        p.name = "Oversized drive core";
        p.category = "drive";
        p.attach = "drive.core";
        p.description = "One drive with the jet power of Metis's two, in a single nacelle at the tail, behind a tungsten shadow disc.";
        p.specs.set("mass_kg", 3400); p.specs.set("jet_power_W", 39e9);
        p.add("Hull", gen::cylinderZ(0.95f, 0.95f, 3.0f, 28, false), T(0, 0, -1.6f));
        p.add("Tungsten", gen::cylinderZ(1.25f, 1.25f, 0.14f, 28, true), T(0, 0, -0.1f));
        p.add("Foil", gen::torus(1.05f, 0.3f, 14, 36), T(0, 0, -1.3f));
        for (float z : {-2.3f, -2.75f}) p.add("Dark", gen::torus(0.96f, 0.04f, 6, 28), T(0, 0, z));
        p.add("Armor", gen::cylinderZ(0.7f, 0.95f, 0.3f, 28, true), T(0, 0, -3.15f));
        p.socket("nozzle", "nozzle.magnetic", {0, 0, -3.4f});
        out.write(p);
    }
    {
        Part p;
        p.id = "cooling/radiator-fin";
        p.name = "Folding radiator fin";
        p.category = "thermal";
        p.attach = "radiator.fin";
        p.description = "Panel radiator on a root hinge. Folds down along the fuselage for combat; opens flat to dump heat.";
        p.specs.set("mass_kg", 140); p.specs.set("rejection_W", 6e6);
        p.add("Radiator", gen::box(2.6f, 0.05f, 2.0f), T(1.4f, 0, 0) * rotY(-8));
        p.add("Pipe", gen::box(2.7f, 0.07f, 0.06f), T(1.4f, 0, 0.95f) * rotY(-8));
        p.add("Pipe", gen::box(2.7f, 0.07f, 0.06f), T(1.4f, 0, -0.95f) * rotY(-8));
        p.add("Dark", gen::cylinderZ(0.09f, 0.09f, 2.1f, 12, true), T(0.05f, 0, 0));
        out.write(p);
    }

    Ship s;
    s.id = "thebe";
    s.name = "SJ-3 Thebe";
    s.cls = "Interceptor";
    s.description = "A needle built around one oversized drive. Fast to accelerate and hard to hit head-on, but lightly armoured and short on propellant. "
                    "Chin repeaters, one ventral coilgun, fins that fold away for combat.";
    s.specs.set("length_m", 15); s.specs.set("mass_dry_kg", 8500); s.specs.set("propellant_kg", 3700);
    s.channel("radiator.extension", 0, 1, 1, "Fins: 0 folded down, 1 open");
    s.channel("nozzle.pitch", -6, 6, 0, "Nozzle gimbal about X, deg");
    s.channel("nozzle.yaw", -6, 6, 0, "Nozzle gimbal about Y, deg");
    standardSkins(s, "Europa Lancers", "#c4c9d0");
    s.node("fuselage", {}, "thebe/fuselage").set("note", "Ship frame: +Z toward the nose.");
    s.node("drive", "fuselage", "thebe/drive-core").set("socket", "drive");
    {
        J& g = s.node("nozzle_gimbal", "drive");
        g.set("socket", "nozzle");
        g.set("joint", revolute({1, 0, 0}, "nozzle.pitch", 1, 0, -6, 6, 15));
        J& n = s.node("nozzle", "nozzle_gimbal", "thruster/magnetic-nozzle");
        n.set("scale", 1.35);
        n.set("joint", revolute({0, 1, 0}, "nozzle.yaw", 1, 0, -6, 6, 15));
    }
    for (int side = 0; side < 2; ++side) {
        const QString X = side ? "R" : "L";
        const char* mir = side ? "x" : nullptr;
        J& t = s.node("tank_" + X, "fuselage", "fuel/water-tank"); t.set("socket", "tank_" + X);
        J& r = s.node("repeater_" + X, "fuselage", "weapons/plasma-repeater"); r.set("socket", "repeater_" + X); if (mir) r.set("mirror", mir);
        J& f = s.node("fin_" + X, "fuselage", "cooling/radiator-fin"); f.set("socket", "fin_" + X); if (mir) f.set("mirror", mir);
        f.set("joint", revolute({0, 0, 1}, "radiator.extension", 75, -75, -75, 0, 60));
        place(s, "rcs_fore_" + X, "fuselage", "rcs/reaction-pod", {side ? -0.78f : 0.78f, 0, 3.3f}, {}, mir);
        place(s, "rcs_aft_" + X, "fuselage", "rcs/reaction-pod", {side ? -0.9f : 0.9f, -0.05f, -3.7f}, {}, mir);
    }
    s.node("coilgun", "fuselage", "weapons/coil-gun").set("socket", "coilgun");
    place(s, "coil", "fuselage", "shields/deflector-coil", {0, 0.1f, 3.0f}, {}, nullptr, 0.55f);
    out.write(s);
}

// ---------------------------------------------------------------- SJ-4 Adrastea
void buildAdrastea(Out& out) {
    const float R = 4.2f;
    // The turret sits on a ventral boom this far ahead of the ring, so the coilguns' sweep (about 3.4 m around the pod's
    // centre over +-90 deg of yaw) clears the collar, the spokes and the tanks
    const float kPodZ = 3.8f;
    {
        Part p;
        p.id = "adrastea/ring-hull";
        p.name = "Ring hull";
        p.category = "structure";
        p.description = "Armoured ring 8.4 m across, joined to a central collar by four spokes. Drives sit at the diagonals, tanks forward of the ring; "
                        "a ventral boom carries the turret bearing 3.8 m ahead.";
        p.specs.set("mass_kg", 5200);
        p.add("Hull", gen::torus(R, 0.55f, 8, 16));
        for (int k = 0; k < 8; ++k) {
            const float a = (k + 0.5f) * kPi / 4;
            p.add("Armor", gen::box(0.16f, 0.9f, 1.25f), T(std::cos(a) * (R + 0.6f), std::sin(a) * (R + 0.6f), 0) * rotZ(a * 180 / kPi) * rotY(90));
        }
        for (int k = 0; k < 4; ++k) {
            const float a = k * kPi / 2;
            const QVector3D p0(std::cos(a) * 1.55f, std::sin(a) * 1.55f, 0), p1(std::cos(a) * (R - 0.45f), std::sin(a) * (R - 0.45f), 0);
            p.add("Pipe", gen::box(0.26f, 0.26f, (p1 - p0).length()), orientZ((p0 + p1) / 2, p1 - p0));
            p.add("Accent", gen::box(0.05f, 0.05f, 0.4f), T(std::cos(a) * (R + 0.56f), std::sin(a) * (R + 0.56f), 0.5f));
        }
        p.add("Ring", gen::torus(1.5f, 0.13f, 10, 48));
        p.add("Dark", gen::torus(1.5f, 0.06f, 6, 48), T(0, 0, 0.14f));
        // Ventral boom from the collar to the turret bearing, which sits under the pod
        p.add("Armor", gen::box(0.42f, 0.3f, kPodZ + 0.2f), T(0, -1.75f, (kPodZ + 0.2f) / 2 - 0.2f));
        p.add("Dark", gen::cylinderZ(0.42f, 0.42f, 0.1f, 20, true), T(0, -1.55f, kPodZ) * rotX(90));   // bearing race
        out.write(p);
    }
    {
        Part p;
        p.id = "adrastea/turret-pod";
        p.name = "Turret pod";
        p.category = "cockpit";
        p.description = "Spherical crew pod that is also the main turret: two coilguns on its flanks and repeaters on its crown. "
                        "It slews on a yoke and pitches in it, so the ring hull never has to turn to shoot. The coilguns ride outboard of the pivot pins.";
        p.specs.set("mass_kg", 3100); p.specs.set("crew", 1);
        // The pilot's eye is at the centre. The shell is drawn from outside only; from the seat, an inner wall with the
        // window cut out of it: 90 deg across, 25 deg up and 22 deg down
        const float ph0 = kPi * 0.25f, phL = kPi * 0.5f, th0 = kPi * 0.36f, thL = kPi * 0.26f;
        // The three bands overlap by 0.015 rad (about 2 cm), so no seam between them lets light through
        const float ov = 0.015f;
        // The shell has the window cut out of it too: the glass is see-through from outside, and the cabin shows through
        p.add("Hull", gen::sphere(1.2f, 20, 5, 0, 2 * kPi, 0, th0 + ov), QMatrix4x4(), Vis::Exterior);
        p.add("Hull", gen::sphere(1.2f, 20, 7, 0, 2 * kPi, th0 + thL - ov, kPi - th0 - thL + ov), QMatrix4x4(), Vis::Exterior);
        p.add("Hull", gen::sphere(1.2f, 16, 3, ph0 + phL - ov, 2 * kPi - phL + 2 * ov, th0, thL), QMatrix4x4(), Vis::Exterior);
        p.add("Dark", inward(gen::sphere(1.16f, 20, 5, 0, 2 * kPi, 0, th0 + ov)), QMatrix4x4(), Vis::Interior);
        p.add("Dark", inward(gen::sphere(1.16f, 20, 6, 0, 2 * kPi, th0 + thL - ov, kPi - th0 - thL + ov)), QMatrix4x4(), Vis::Interior);
        p.add("Dark", inward(gen::sphere(1.16f, 16, 3, ph0 + phL - ov, 2 * kPi - phL + 2 * ov, th0, thL)), QMatrix4x4(), Vis::Interior);
        p.add("Glass", gen::sphere(1.205f, 16, 4, ph0, phL, th0, thL), QMatrix4x4(), Vis::Exterior);
        for (int k = 0; k <= 3; ++k) {   // window mullions: three panes, so no bar crosses the middle of the view
            const float ph = ph0 + phL * float(k) / 3;
            // an arc in the meridian plane at azimuth ph (+X carried to (-cos ph, 0, sin ph)), from the sill to the head
            p.add("Frame", gen::torus(1.19f, 0.025f, 6, 8, thL), rotY((kPi + ph) * 180 / kPi) * rotZ(90 - (th0 + thL) * 180 / kPi));
        }
        for (float th : {th0, th0 + thL}) {   // sill and head: horizontal arcs across the window (torus about Y at height cos th)
            const float r = 1.19f * std::sin(th);
            p.add("Frame", gen::torus(r, 0.025f, 6, 12, phL), T(0, 1.19f * std::cos(th), 0) * rotX(90) * rotZ(-(ph0 * 180 / kPi) + 180 - phL * 180 / kPi));
        }
        p.add("Armor", gen::torus(1.25f, 0.07f, 8, 40, 300 * kPi / 180), rotY(90) * rotZ(210));   // gapped across the window; clear of the inner wall (1.16)
        // Pivot pins through the yoke's bosses (x 1.38), carrying the coilguns outboard of them
        // The coilguns hang 0.57 m below the pins on drop brackets, so their barrels sit under the side panes' eye line
        for (float sx : {-1.f, 1.f}) {
            // exterior only: the pin's inner end sits at 1.145 m, just inside the 1.16 m inner wall, and showed as a fleck
            p.add("Pipe", gen::cylinderZ(0.12f, 0.12f, 0.55f, 12, true), T(sx * 1.42f, 0, 0) * rotY(90), Vis::Exterior);
            p.add("Armor", gen::box(0.16f, 0.72f, 0.3f), T(sx * 1.62f, -0.3f, 0.05f), Vis::Exterior);
        }
        p.socket("coilgun_L", "weapon.coilgun", {2.05f, -0.57f, 0.4f});
        p.socket("coilgun_R", "weapon.coilgun", {-2.05f, -0.57f, 0.4f});
        // Repeaters on the crown: the yoke is under the chin, and from the seat they are above the window (48 deg up)
        p.socket("repeater_L", "weapon.repeater", {0.42f, 1.1f, 0.1f});
        p.socket("repeater_R", "weapon.repeater", {-0.42f, 1.1f, 0.1f});
        out.write(p);
    }
    {
        Part p;
        p.id = "adrastea/yaw-ring";
        p.name = "Turret yaw yoke";
        p.category = "gimbal";
        p.description = "U-shaped yoke under the pod, slewing on the bearing at the end of the ventral boom; carries the pitch pins. "
                        "It passes below the pod so nothing crosses the pilot's view.";
        p.specs.set("mass_kg", 500);
        p.add("Ring", gen::torus(1.38f, 0.08f, 8, 32, kPi), rotZ(180));   // the lower half, trunnion to trunnion
        for (float sx : {-1.f, 1.f}) p.add("Dark", gen::cylinderZ(0.2f, 0.2f, 0.25f, 14, true), T(sx * 1.38f, 0, 0) * rotY(90));
        p.add("Dark", gen::cylinderZ(0.36f, 0.36f, 0.1f, 20, true), T(0, -1.47f, 0) * rotX(90));   // slewing ring on the bearing
        out.write(p);
    }

    Ship s;
    s.id = "adrastea";
    s.name = "SJ-4 Adrastea";
    s.cls = "Ring-hull gunship";
    s.description = "Four Metis drives around an armoured ring, with a turreted crew pod on a boom ahead of it carrying twin coilguns. "
                    "Slow to turn the hull, quick to turn the guns: it holds a line while lighter fighters work around it.";
    s.specs.set("diameter_m", 10); s.specs.set("mass_dry_kg", 21000); s.specs.set("propellant_kg", 7400);
    s.channel("turret.yaw", -90, 90, 0, "Turret about Y, deg");
    s.channel("turret.pitch", -20, 25, 0, "Turret pod about X, deg (positive = nose down)");
    s.channel("radiator.extension", 0, 1, 1, "Droplet radiators: 0 stowed, 1 deployed");
    standardSkins(s, "Ganymede Bastion", "#6e4c3c");
    s.node("ring", {}, "adrastea/ring-hull").set("note", "Ship frame: +Z forward; the ring lies across the thrust axis.");
    for (int k = 0; k < 4; ++k) {
        const float a = (45 + 90 * k) * kPi / 180;
        metisDrive(s, QString("drive_%1").arg(k + 1), "ring", {std::cos(a) * R, std::sin(a) * R, -1.0f}, 45.f + 90 * k);
        const float b = (90 * k) * kPi / 180;
        place(s, QString("tank_%1").arg(k + 1), "ring", "fuel/water-tank", {std::cos(b) * R, std::sin(b) * R, 1.75f});
    }
    for (int k = 0; k < 4; ++k) {
        const float a = (22.5f + 90 * k) * kPi / 180;
        place(s, QString("rcs_%1").arg(k + 1), "ring", "rcs/reaction-pod", {std::cos(a) * (R + 0.45f), std::sin(a) * (R + 0.45f), -0.2f}, {0, 0, 22.5f + 90 * k});
    }
    dropletRadiator(s, "radiator_top", "ring", {0, R + 0.62f, -0.6f}, {0, 0, 90});
    dropletRadiator(s, "radiator_bottom", "ring", {0, -R - 0.62f, -0.6f}, {0, 0, -90});
    {
        J& y = s.node("turret_yaw", "ring", "adrastea/yaw-ring");
        y.set("pos", v3(0, 0, kPodZ));
        y.set("joint", revolute({0, 1, 0}, "turret.yaw", 1, 0, -90, 90, 60));
        J& p = s.node("turret", "turret_yaw", "adrastea/turret-pod");
        p.set("joint", revolute({1, 0, 0}, "turret.pitch", 1, 0, -20, 25, 60));   // the coilguns clear the ring
        for (int side = 0; side < 2; ++side) {
            const QString X = side ? "R" : "L";
            J& c = s.node("coilgun_" + X, "turret", "weapons/coil-gun"); c.set("socket", "coilgun_" + X); if (side) c.set("mirror", "x");
            J& r = s.node("repeater_" + X, "turret", "weapons/plasma-repeater"); r.set("socket", "repeater_" + X); if (side) r.set("mirror", "x");
        }
    }
    out.write(s);
}

// ---------------------------------------------------------------- SJ-5 Himalia
void buildHimalia(Out& out) {
    {
        Part p;
        p.id = "himalia/spinal-coilgun";
        p.name = "Spinal coilgun";
        p.category = "weapon";
        p.description = "A 20 m coilgun that is the ship's spine: 10 kg slugs at 14 km/s. Everything else is bolted to it, and the whole ship aims it.";
        p.specs.set("mass_kg", 9000); p.specs.set("length_m", 20); p.specs.set("slug_kg", 10); p.specs.set("muzzle_velocity_km_s", 14);
        p.add("Pipe", gen::cylinderZ(0.24f, 0.24f, 20.0f, 16, false), T(0, 0, 4.0f));
        for (int k = 0; k < 4; ++k) {
            const float a = k * kPi / 2;
            p.add("Armor", gen::box(0.14f, 0.14f, 18.0f), T(std::cos(a) * 0.36f, std::sin(a) * 0.36f, 4.5f));
        }
        for (float z = -5.0f; z <= 13.01f; z += 0.8f) p.add("Copper", gen::torus(0.44f, 0.07f, 6, 20), T(0, 0, z));
        p.add("Armor", gen::cylinderZ(0.46f, 0.38f, 0.8f, 16, true), T(0, 0, 14.3f));
        p.add("Dark", gen::cylinderZ(0.3f, 0.3f, 0.82f, 16, false), T(0, 0, 14.3f));
        p.add("Armor", gen::box(1.4f, 1.4f, 2.4f), T(0, 0, -6.6f));
        p.add("Accent", gen::box(0.05f, 0.05f, 2.0f), T(0, 0.72f, -6.6f));
        p.socket("cab", "cockpit.cab", {0, 1.3f, 3.0f});
        p.socket("capacitor_L", "power.capacitor.large", {1.05f, -0.1f, 0.5f});
        p.socket("capacitor_R", "power.capacitor.large", {-1.05f, -0.1f, 0.5f});
        p.socket("wing_L", "radiator.wing", {0.55f, 0.0f, -2.5f});
        p.socket("wing_R", "radiator.wing", {-0.55f, 0.0f, -2.5f});
        p.socket("muzzle", "muzzle", {0, 0, 14.7f});
        out.write(p);
    }
    {
        Part p;
        p.id = "himalia/cab";
        p.name = "Armoured cab";
        p.category = "cockpit";
        p.attach = "cockpit.cab";
        p.description = "Small hexagonal crew cab on a pylon above the barrel, with a framed glass nose. Eye at (0, 0.1, 0.3).";
        p.specs.set("mass_kg", 1700); p.specs.set("crew", 1);
        // The body is drawn from outside only; from the seat, its inner wall and the glazed nose
        p.add("Hull", gen::lathe({{0, -1.6f}, {0.75f, -1.6f}, {0.85f, -1.0f}, {0.85f, 0.8f}}, 6, 0, 2 * kPi, true), QMatrix4x4(), Vis::Exterior);
        // A flat hexagonal pane straight ahead and sloped panes around it: no window bar crosses the middle of the view
        const std::vector<std::pair<float, float>> nose{{0.85f, 0.8f}, {0.62f, 1.55f}};
        p.add("Glass", gen::lathe({{0.85f, 0.8f}, {0.62f, 1.55f}, {0, 1.55f}}, 6, 0, 2 * kPi, true), QMatrix4x4(), Vis::Exterior);
        p.add("Frame", latheFrame(nose, 6, 0, 0.04f));
        p.add("Dark", inward(gen::lathe({{0, -1.55f}, {0.7f, -1.55f}, {0.8f, -1.0f}, {0.8f, 0.8f}}, 6, 0, 2 * kPi, true)), QMatrix4x4(), Vis::Interior);
        p.add("Dark", gen::box(1.4f, 0.55f, 0.04f), T(0, -0.55f, 0.95f), Vis::Interior);   // knee panel over the lower glazing
        // The pylon, under the floor. Tall: the ship raises the cab 0.45 m off its socket and sets it 1.3 m to port, so
        // the barrel runs well clear of the gunsight. A brace leans from its foot back to the spine
        p.add("Armor", gen::box(0.5f, 1.35f, 2.0f), T(0, -0.82f, -0.2f), Vis::Exterior);
        p.add("Armor", gen::box(0.3f, 1.6f, 1.2f), T(-0.62f, -1.6f, -0.2f) * rotZ(-55), Vis::Exterior);
        p.socket("mast", "sensor.mast", {0, 0.85f, -0.6f});
        out.write(p);
    }
    {
        Part p;
        p.id = "himalia/capacitor-bank";
        p.name = "Heavy capacitor bank";
        p.category = "power";
        p.attach = "power.capacitor.large";
        p.description = "Pulse capacitors for the spinal coilgun: 1 GJ per shot.";
        p.specs.set("mass_kg", 2200); p.specs.set("energy_J", 1e9);
        p.add("Dark", gen::box(0.9f, 1.1f, 5.0f));
        p.add("Copper", gen::box(0.12f, 0.08f, 5.0f), T(0, 0.58f, 0));
        for (float z : {-1.8f, 0.f, 1.8f}) p.add("Armor", gen::box(0.95f, 1.15f, 0.12f), T(0, 0, z));
        out.write(p);
    }
    {
        Part p;
        p.id = "cooling/radiator-wing";
        p.name = "Radiator wing";
        p.category = "thermal";
        p.attach = "radiator.wing";
        p.description = "Large hinged panel radiator. The spinal gun dumps a lot of heat; the wings fold down along the barrel to cut the IR signature.";
        p.specs.set("mass_kg", 520); p.specs.set("rejection_W", 14e6);
        p.add("Radiator", gen::box(5.4f, 0.06f, 3.2f), T(2.95f, 0, 0));
        for (float z : {-1.55f, 1.55f}) p.add("Pipe", gen::box(5.6f, 0.08f, 0.08f), T(2.9f, 0, z));
        for (int k = 1; k < 5; ++k) p.add("Pipe", gen::box(0.05f, 0.08f, 3.2f), T(0.25f + k * 1.1f, 0, 0));
        p.add("Dark", gen::cylinderZ(0.11f, 0.11f, 3.3f, 12, true), T(0.1f, 0, 0));
        out.write(p);
    }

    Ship s;
    s.id = "himalia";
    s.name = "SJ-5 Himalia";
    s.cls = "Lancer (long-range coilgun)";
    s.description = "Built around a 20 m spinal coilgun with three Metis drives at the breech. One heavy shot every few seconds out to 40 km; "
                    "poor at turning, so it needs escorts close in.";
    s.specs.set("length_m", 22); s.specs.set("mass_dry_kg", 26000); s.specs.set("propellant_kg", 9000);
    s.channel("radiator.extension", 0, 1, 1, "Radiator wings: 0 folded, 1 open");
    standardSkins(s, "Ganymede Longarm", "#5c6a4c");
    s.node("spine", {}, "himalia/spinal-coilgun").set("note", "Ship frame: +Z toward the muzzle.");
    s.node("cab", "spine", "himalia/cab").set("socket", "cab");
    s.node("mast", "cab", "sensors/mast").set("socket", "mast");
    place(s, "coil", "spine", "shields/deflector-coil", {0, 0.75f, 3.0f}, {}, nullptr, 0.8f);
    for (int k = 0; k < 3; ++k) {
        const float ad = 90 + 120 * k, a = ad * kPi / 180;
        metisDrive(s, QString("drive_%1").arg(k + 1), "spine", {std::cos(a) * 1.75f, std::sin(a) * 1.75f, -8.6f}, ad);
        const float bd = 30 + 120 * k, b = bd * kPi / 180;
        place(s, QString("tank_%1").arg(k + 1), "spine", "fuel/water-tank", {std::cos(b) * 1.25f, std::sin(b) * 1.25f, -3.6f});
    }
    for (int side = 0; side < 2; ++side) {
        const QString X = side ? "R" : "L";
        const char* mir = side ? "x" : nullptr;
        J& c = s.node("capacitor_" + X, "spine", "himalia/capacitor-bank"); c.set("socket", "capacitor_" + X);
        J& w = s.node("wing_" + X, "spine", "cooling/radiator-wing"); w.set("socket", "wing_" + X); if (mir) w.set("mirror", mir);
        w.set("joint", revolute({0, 0, 1}, "radiator.extension", 80, -80, -80, 0, 30));
        place(s, "rcs_fore_" + X, "spine", "rcs/reaction-pod", {side ? -0.5f : 0.5f, 0, 12.6f}, {}, mir);
        place(s, "rcs_aft_" + X, "spine", "rcs/reaction-pod", {side ? -0.84f : 0.84f, 0, -6.6f}, {}, mir);
    }
    out.write(s);
}

// ---------------------------------------------------------------- SJ-6 Carme
void buildCarme(Out& out) {
    {
        Part p;
        p.id = "carme/truss-frame";
        p.name = "Cargo truss";
        p.category = "structure";
        p.description = "14 m square truss carrying the tank cluster, with the crew pod forward and the drive outriggers aft.";
        p.specs.set("mass_kg", 2400);
        for (float sx : {-1.f, 1.f}) for (float sy : {-1.f, 1.f}) p.add("Pipe", gen::box(0.12f, 0.12f, 14.0f), T(sx * 0.7f, sy * 0.7f, 0));
        for (float z = -6.0f; z <= 6.01f; z += 2.0f) {
            for (float sy : {-1.f, 1.f}) p.add("Armor", gen::box(1.52f, 0.14f, 0.14f), T(0, sy * 0.7f, z));
            for (float sx : {-1.f, 1.f}) p.add("Armor", gen::box(0.14f, 1.52f, 0.14f), T(sx * 0.7f, 0, z));
        }
        for (float z = -5.0f; z <= 5.01f; z += 2.0f)
            for (float sx : {-1.f, 1.f}) p.add("Pipe", gen::box(0.06f, 0.06f, 2.36f), T(sx * 0.7f, 0, z) * rotX(sx * 36));
        p.add("Accent", gen::box(0.05f, 0.05f, 1.2f), T(0, 0.78f, -6.6f));
        out.write(p);
    }
    {
        Part p;
        p.id = "fuel/sphere-tank";
        p.name = "Spherical water tank";
        p.category = "tank";
        p.attach = "tank.water.sphere";
        p.description = "3 t spherical water tank on a strut to the truss (strut along -X). Declared with inline shapes.";
        p.specs.set("mass_kg", 180); p.specs.set("capacity_kg", 3000);
        {
            J& s = p.shape("sphere", "Gold");
            s.set("r", 1.15); s.set("segments", 28); s.set("rings", 16);
        }
        {
            J& s = p.shape("torus", "Dark");
            s.set("R", 1.16); s.set("r", 0.04); s.set("sides", 6); s.set("segments", 40);
        }
        {
            J& s = p.shape("torus", "Dark");
            s.set("R", 1.16); s.set("r", 0.03); s.set("sides", 6); s.set("segments", 40); s.set("rot", v3(0, 90, 0));
        }
        {
            J& s = p.shape("box", "Pipe");
            s.set("size", v3(1.0f, 0.18f, 0.18f)); s.set("pos", v3(-1.45f, 0, 0));
        }
        out.write(p);
    }
    {
        Part p;
        p.id = "carme/outrigger";
        p.name = "Drive outrigger";
        p.category = "structure";
        p.description = "Beam from the truss to a drive nacelle (+X version).";
        p.specs.set("mass_kg", 300);
        p.add("Armor", gen::box(2.3f, 0.45f, 0.8f), T(1.15f, 0, 0));
        p.add("Pipe", gen::box(2.3f, 0.08f, 0.08f), T(1.15f, 0.3f, 0.3f));
        p.socket("nacelle", "drive.nacelle", {2.9f, 0, -0.3f});
        out.write(p);
    }
    {
        Part b;
        b.id = "carme/boom-base";
        b.name = "Refuelling boom (outer tube)";
        b.category = "utility";
        b.description = "Hinged ventral boom. Swings down and telescopes aft to pass water to a ship holding station behind and below.";
        b.specs.set("mass_kg", 400);
        b.add("Armor", gen::box(0.6f, 0.4f, 1.0f), T(0, 0, 0.3f));
        b.add("Dark", gen::cylinderZ(0.16f, 0.16f, 0.8f, 12, true), rotY(90));
        b.add("Pipe", gen::cylinderZ(0.16f, 0.16f, 6.0f, 12, false), T(0, 0, -3.0f));
        b.add("Copper", gen::torus(0.17f, 0.03f, 6, 16), T(0, 0, -5.9f));
        b.socket("extension", "boom.extension", {0, 0, -5.6f});
        out.write(b);
        Part e;
        e.id = "carme/boom-extension";
        e.name = "Refuelling boom (extension and drogue)";
        e.category = "utility";
        e.attach = "boom.extension";
        e.description = "Telescoping inner tube and the drogue. A 15 m line pays out from the drogue to the receiving ship's probe.";
        e.specs.set("mass_kg", 150);
        e.specs.set("port", "fuel-supply"); e.specs.set("reach_m", 15); e.specs.set("transfer_kg_s", 25);
        e.add("Pipe", gen::cylinderZ(0.11f, 0.11f, 7.0f, 12, false));   // stays inside the outer tube at full extension
        e.add("Dark", gen::cylinderZ(0.45f, 0.13f, 0.6f, 16, false), T(0, 0, -3.75f));
        e.add("Copper", gen::torus(0.45f, 0.05f, 8, 32), T(0, 0, -4.05f));
        e.add("Accent", gen::torus(0.46f, 0.02f, 6, 32), T(0, 0, -4.1f));
        e.socket("face", "fuel.drogue", {0, 0, -4.1f}, {0, 180, 0});   // the drogue's mouth, facing aft along the boom
        out.write(e);
    }

    Ship s;
    s.id = "carme";
    s.name = "SJ-6 Carme";
    s.cls = "Armed tanker and escort";
    s.description = "Six spherical tanks on a truss, a refuelling boom, two Metis drives on outriggers and a pair of laser turrets. "
                    "It carries 18 t of water to the line: the answer to fighters running dry.";
    s.specs.set("length_m", 21); s.specs.set("mass_dry_kg", 17000); s.specs.set("propellant_kg", 6000); s.specs.set("cargo_water_kg", 18000);
    s.channel("boom.deploy", 0, 1, 0, "Refuelling boom: 0 stowed along the truss, 1 lowered and extended");
    s.channel("turret.yaw", -150, 150, 0, "Laser turrets about their mount axis, deg");
    s.channel("radiator.extension", 0, 1, 1, "Radiator panels: 0 stowed, 1 extended");
    standardSkins(s, "Callisto Logistics", "#c58a2a");
    s.node("truss", {}, "carme/truss-frame").set("note", "Ship frame: +Z forward.");
    place(s, "pod", "truss", "amalthea/crew-pod", {0, 0, 7.0f});
    place(s, "coil", "truss", "shields/deflector-coil", {0, 0, 8.3f});
    for (int k = 0; k < 6; ++k) {
        const float ad = (k < 3 ? 90 : 30) + 120 * (k % 3), a = ad * kPi / 180;
        place(s, QString("tank_%1").arg(k + 1), "truss", "fuel/sphere-tank", {std::cos(a) * 2.0f, std::sin(a) * 2.0f, k < 3 ? 3.0f : -1.0f}, {0, 0, ad});
    }
    for (int side = 0; side < 2; ++side) {
        const QString X = side ? "R" : "L";
        const char* mir = side ? "x" : nullptr;
        J& o = place(s, "outrigger_" + X, "truss", "carme/outrigger", {side ? -0.7f : 0.7f, 0, -6.0f}, {}, mir);
        (void)o;
        s.node("drive_" + X, "outrigger_" + X, "thruster/fusion").set("socket", "nacelle");
        s.node("drive_" + X + "_nozzle", "drive_" + X, "thruster/magnetic-nozzle").set("socket", "nozzle");
        J& h = place(s, "radiator_" + X, "truss", "cooling/radiator-housing", {side ? -0.98f : 0.98f, 0, -3.0f}, {}, mir);
        (void)h;
        J& pnl = s.node("radiator_panel_" + X, "radiator_" + X, "cooling/radiator-panel");
        pnl.set("socket", "panel");
        J j = joint("stretch", {1, 0, 0}, "radiator.extension"); j.set("min", 0.02); j.set("max", 1);
        pnl.set("joint", j);
        place(s, "rcs_fore_" + X, "truss", "rcs/reaction-pod-heavy", {side ? -0.95f : 0.95f, 0, 5.6f}, {}, mir);
        place(s, "rcs_aft_" + X, "outrigger_" + X, "rcs/reaction-pod-heavy", {2.9f, 0, 2.3f});
    }
    {
        J& t = place(s, "turret_dorsal", "truss", "weapons/laser-turret", {0, 0.78f, 4.6f});
        t.set("joint", revolute({0, 1, 0}, "turret.yaw", 1, 0, -150, 150, 90));
        J& v = place(s, "turret_ventral", "truss", "weapons/laser-turret", {0, -0.78f, 4.6f}, {}, "y");
        v.set("joint", revolute({0, 1, 0}, "turret.yaw", -1, 0, -150, 150, 90));
    }
    {
        J& b = place(s, "boom", "truss", "carme/boom-base", {0, -0.95f, -4.6f});
        b.set("joint", revolute({1, 0, 0}, "boom.deploy", -35, 0, -35, 0, 10));
        J& e = s.node("boom_extension", "boom", "carme/boom-extension");
        e.set("socket", "extension");
        J j = joint("prismatic", {0, 0, -1}, "boom.deploy"); j.set("scale", 3.5); j.set("min", 0); j.set("max", 3.5); j.set("maxRate", 0.5);
        e.set("joint", j);
    }
    out.write(s);
}
