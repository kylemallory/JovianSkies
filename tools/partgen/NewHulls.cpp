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
    place(s, id, parent, "metis/droplet_emitter", pos, rot, mirror);
    J& st = s.node(id + "_struts", id, "metis/radiator_struts");
    st.set("socket", "deploy");
    J j = joint("stretch", {1, 0, 0}, "radiator.extension"); j.set("min", 0.01); j.set("max", 1);
    st.set("joint", j);
    J& co = s.node(id + "_collector", id, "metis/radiator_collector");
    co.set("socket", "deploy");
    J k = joint("prismatic", {1, 0, 0}, "radiator.extension"); k.set("scale", 4.5); k.set("min", 0); k.set("max", 4.5);
    co.set("joint", k);
}

// A Metis-style drive: nacelle plus magnetic nozzle, with the nacelle's inboard (-X) side facing `inboard`.
void metisDrive(Ship& s, const QString& id, const QString& parent, const QVector3D& pos, float rollDeg) {
    place(s, id, parent, "metis/drive_nacelle", pos, {0, 0, rollDeg});
    s.node(id + "_nozzle", id, "metis/magnetic_nozzle").set("socket", "nozzle");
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
        p.add("Hull", gen::lathe({{0, -4.2f}, {0.55f, -4.2f}, {0.75f, -3.6f}, {0.8f, 2.0f}, {0.62f, 4.5f}, {0.32f, 6.6f}, {0, 7.4f}}, 8, kPi / 8, 2 * kPi, true));
        p.add("Armor", gen::box(0.3f, 0.22f, 6.0f), T(0, 0.8f, -0.8f));
        p.add("Armor", gen::box(0.22f, 0.18f, 3.0f), T(0, -0.82f, -1.5f));
        for (float sx : {-1.f, 1.f}) p.add("Accent", gen::box(0.04f, 0.03f, 1.6f), T(sx * 0.5f, 0.62f, 2.6f) * rotY(sx * 3.f));
        MeshData canopy;
        canopy.append(gen::sphere(1.0f, 24, 8, 0, 2 * kPi, 0, kPi / 2), QMatrix4x4());
        QMatrix4x4 cm = T(0, 0.5f, 4.3f); cm.scale(0.42f, 0.34f, 1.15f);
        p.add("Glass", canopy, cm, Vis::Exterior);
        QMatrix4x4 fm = T(0, 0.5f, 4.3f); fm.scale(0.43f, 0.35f, 1.16f);
        p.add("Dark", gen::torus(1.0f, 0.03f, 6, 32, kPi), fm * rotY(90));   // centre rib
        p.add("Dark", gen::torus(1.0f, 0.04f, 6, 32), fm * rotX(90));        // canopy sill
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
        p.id = "thebe/drive_core";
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
        p.id = "thebe/radiator_fin";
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
    s.node("drive", "fuselage", "thebe/drive_core").set("socket", "drive");
    {
        J& g = s.node("nozzle_gimbal", "drive");
        g.set("socket", "nozzle");
        g.set("joint", revolute({1, 0, 0}, "nozzle.pitch", 1, 0, -6, 6, 15));
        J& n = s.node("nozzle", "nozzle_gimbal", "metis/magnetic_nozzle");
        n.set("scale", 1.35);
        n.set("joint", revolute({0, 1, 0}, "nozzle.yaw", 1, 0, -6, 6, 15));
    }
    for (int side = 0; side < 2; ++side) {
        const QString X = side ? "R" : "L";
        const char* mir = side ? "x" : nullptr;
        J& t = s.node("tank_" + X, "fuselage", "metis/water_tank"); t.set("socket", "tank_" + X);
        J& r = s.node("repeater_" + X, "fuselage", "metis/plasma_repeater"); r.set("socket", "repeater_" + X); if (mir) r.set("mirror", mir);
        J& f = s.node("fin_" + X, "fuselage", "thebe/radiator_fin"); f.set("socket", "fin_" + X); if (mir) f.set("mirror", mir);
        f.set("joint", revolute({0, 0, 1}, "radiator.extension", 75, -75, -75, 0, 60));
        place(s, "rcs_fore_" + X, "fuselage", "metis/rcs_block", {side ? -0.78f : 0.78f, 0, 3.3f}, {}, mir);
        place(s, "rcs_aft_" + X, "fuselage", "metis/rcs_block", {side ? -0.9f : 0.9f, -0.05f, -3.7f}, {}, mir);
    }
    s.node("coilgun", "fuselage", "metis/coilgun").set("socket", "coilgun");
    place(s, "coil", "fuselage", "amalthea/deflector_coil", {0, 0.1f, 3.0f}, {}, nullptr, 0.55f);
    out.write(s);
}

// ---------------------------------------------------------------- SJ-4 Adrastea
void buildAdrastea(Out& out) {
    const float R = 4.2f;
    {
        Part p;
        p.id = "adrastea/ring_hull";
        p.name = "Ring hull";
        p.category = "structure";
        p.description = "Armoured ring 8.4 m across, joined to the turret collar by four spokes. Drives sit at the diagonals, tanks forward of the ring.";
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
        out.write(p);
    }
    {
        Part p;
        p.id = "adrastea/turret_pod";
        p.name = "Turret pod";
        p.category = "cockpit";
        p.description = "Spherical crew pod that is also the main turret: two coilguns on its flanks and repeaters under the chin. "
                        "It slews on a yaw ring and pitches inside it, so the ring hull never has to turn to shoot.";
        p.specs.set("mass_kg", 3100); p.specs.set("crew", 1);
        p.add("Hull", gen::sphere(1.2f, 20, 12));
        p.add("Armor", gen::torus(1.2f, 0.09f, 8, 40), rotY(90));
        p.add("Glass", gen::sphere(1.215f, 16, 3, kPi * 0.3f, kPi * 0.4f, kPi * 0.42f, kPi * 0.16f), QMatrix4x4(), Vis::Exterior);
        for (float sx : {-1.f, 1.f}) p.add("Pipe", gen::cylinderZ(0.16f, 0.16f, 0.6f, 12, true), T(sx * 1.25f, 0, 0) * rotY(90));
        p.socket("coilgun_L", "weapon.coilgun", {1.25f, 0.15f, -0.9f});
        p.socket("coilgun_R", "weapon.coilgun", {-1.25f, 0.15f, -0.9f});
        p.socket("repeater_L", "weapon.repeater", {0.42f, -1.1f, 0.1f});
        p.socket("repeater_R", "weapon.repeater", {-0.42f, -1.1f, 0.1f});
        out.write(p);
    }
    {
        Part p;
        p.id = "adrastea/yaw_ring";
        p.name = "Turret yaw ring";
        p.category = "gimbal";
        p.description = "Bearing ring in the hull collar; carries the pitch trunnions.";
        p.specs.set("mass_kg", 500);
        p.add("Ring", gen::torus(1.38f, 0.08f, 8, 48), rotX(90));
        for (float sx : {-1.f, 1.f}) p.add("Dark", gen::cylinderZ(0.2f, 0.2f, 0.25f, 14, true), T(sx * 1.38f, 0, 0) * rotY(90));
        out.write(p);
    }

    Ship s;
    s.id = "adrastea";
    s.name = "SJ-4 Adrastea";
    s.cls = "Ring-hull gunship";
    s.description = "Four Metis drives around an armoured ring, with a turreted crew pod at the centre carrying twin coilguns. "
                    "Slow to turn the hull, quick to turn the guns: it holds a line while lighter fighters work around it.";
    s.specs.set("diameter_m", 10); s.specs.set("mass_dry_kg", 21000); s.specs.set("propellant_kg", 7400);
    s.channel("turret.yaw", -150, 150, 0, "Turret about Y, deg");
    s.channel("turret.pitch", -20, 25, 0, "Turret pod about X, deg (positive = nose down)");
    s.channel("radiator.extension", 0, 1, 1, "Droplet radiators: 0 stowed, 1 deployed");
    standardSkins(s, "Ganymede Bastion", "#6e4c3c");
    s.node("ring", {}, "adrastea/ring_hull").set("note", "Ship frame: +Z forward; the ring lies across the thrust axis.");
    for (int k = 0; k < 4; ++k) {
        const float a = (45 + 90 * k) * kPi / 180;
        metisDrive(s, QString("drive_%1").arg(k + 1), "ring", {std::cos(a) * R, std::sin(a) * R, -1.0f}, 45.f + 90 * k);
        const float b = (90 * k) * kPi / 180;
        place(s, QString("tank_%1").arg(k + 1), "ring", "metis/water_tank", {std::cos(b) * R, std::sin(b) * R, 1.75f});
    }
    for (int k = 0; k < 4; ++k) {
        const float a = (22.5f + 90 * k) * kPi / 180;
        place(s, QString("rcs_%1").arg(k + 1), "ring", "metis/rcs_block", {std::cos(a) * (R + 0.45f), std::sin(a) * (R + 0.45f), -0.2f}, {0, 0, 22.5f + 90 * k});
    }
    dropletRadiator(s, "radiator_top", "ring", {0, R + 0.62f, -0.6f}, {0, 0, 90});
    dropletRadiator(s, "radiator_bottom", "ring", {0, -R - 0.62f, -0.6f}, {0, 0, -90});
    {
        J& y = s.node("turret_yaw", "ring", "adrastea/yaw_ring");
        y.set("joint", revolute({0, 1, 0}, "turret.yaw", 1, 0, -150, 150, 60));
        J& p = s.node("turret", "turret_yaw", "adrastea/turret_pod");
        p.set("joint", revolute({1, 0, 0}, "turret.pitch", 1, 0, -20, 25, 60));   // the coilguns clear the ring
        for (int side = 0; side < 2; ++side) {
            const QString X = side ? "R" : "L";
            J& c = s.node("coilgun_" + X, "turret", "metis/coilgun"); c.set("socket", "coilgun_" + X); if (side) c.set("mirror", "x");
            J& r = s.node("repeater_" + X, "turret", "metis/plasma_repeater"); r.set("socket", "repeater_" + X); if (side) r.set("mirror", "x");
        }
    }
    out.write(s);
}

// ---------------------------------------------------------------- SJ-5 Himalia
void buildHimalia(Out& out) {
    {
        Part p;
        p.id = "himalia/spinal_coilgun";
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
        p.description = "Small hexagonal crew cab on a pylon above the barrel, with a narrow forward vision slit.";
        p.specs.set("mass_kg", 1700); p.specs.set("crew", 1);
        p.add("Hull", gen::lathe({{0, -1.6f}, {0.75f, -1.6f}, {0.85f, -1.0f}, {0.85f, 0.8f}, {0.6f, 1.6f}, {0, 1.9f}}, 6, 0, 2 * kPi, true));
        p.add("Glass", gen::box(0.9f, 0.12f, 0.5f), T(0, 0.5f, 1.25f) * rotX(32), Vis::Exterior);
        p.add("Armor", gen::box(0.5f, 0.9f, 2.0f), T(0, -0.6f, -0.2f));
        p.socket("mast", "sensor.mast", {0, 0.85f, -0.6f});
        out.write(p);
    }
    {
        Part p;
        p.id = "himalia/capacitor_bank";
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
        p.id = "himalia/radiator_wing";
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
    s.node("spine", {}, "himalia/spinal_coilgun").set("note", "Ship frame: +Z toward the muzzle.");
    s.node("cab", "spine", "himalia/cab").set("socket", "cab");
    s.node("mast", "cab", "amalthea/sensor_mast").set("socket", "mast");
    place(s, "coil", "spine", "amalthea/deflector_coil", {0, 0.75f, 3.0f}, {}, nullptr, 0.8f);
    for (int k = 0; k < 3; ++k) {
        const float ad = 90 + 120 * k, a = ad * kPi / 180;
        metisDrive(s, QString("drive_%1").arg(k + 1), "spine", {std::cos(a) * 1.75f, std::sin(a) * 1.75f, -8.6f}, ad);
        const float bd = 30 + 120 * k, b = bd * kPi / 180;
        place(s, QString("tank_%1").arg(k + 1), "spine", "metis/water_tank", {std::cos(b) * 1.25f, std::sin(b) * 1.25f, -3.6f});
    }
    for (int side = 0; side < 2; ++side) {
        const QString X = side ? "R" : "L";
        const char* mir = side ? "x" : nullptr;
        J& c = s.node("capacitor_" + X, "spine", "himalia/capacitor_bank"); c.set("socket", "capacitor_" + X);
        J& w = s.node("wing_" + X, "spine", "himalia/radiator_wing"); w.set("socket", "wing_" + X); if (mir) w.set("mirror", mir);
        w.set("joint", revolute({0, 0, 1}, "radiator.extension", 80, -80, -80, 0, 30));
        place(s, "rcs_fore_" + X, "spine", "metis/rcs_block", {side ? -0.5f : 0.5f, 0, 12.6f}, {}, mir);
        place(s, "rcs_aft_" + X, "spine", "metis/rcs_block", {side ? -0.84f : 0.84f, 0, -6.6f}, {}, mir);
    }
    out.write(s);
}

// ---------------------------------------------------------------- SJ-6 Carme
void buildCarme(Out& out) {
    {
        Part p;
        p.id = "carme/truss_frame";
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
        p.id = "carme/sphere_tank";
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
        b.id = "carme/boom_base";
        b.name = "Refuelling boom (outer tube)";
        b.category = "utility";
        b.description = "Hinged ventral boom. Swings down and telescopes aft to pass water to a ship holding station behind and below.";
        b.specs.set("mass_kg", 400); b.specs.set("transfer_kg_s", 25);
        b.add("Armor", gen::box(0.6f, 0.4f, 1.0f), T(0, 0, 0.3f));
        b.add("Dark", gen::cylinderZ(0.16f, 0.16f, 0.8f, 12, true), rotY(90));
        b.add("Pipe", gen::cylinderZ(0.16f, 0.16f, 6.0f, 12, false), T(0, 0, -3.0f));
        b.add("Copper", gen::torus(0.17f, 0.03f, 6, 16), T(0, 0, -5.9f));
        b.socket("extension", "boom.extension", {0, 0, -5.6f});
        out.write(b);
        Part e;
        e.id = "carme/boom_extension";
        e.name = "Refuelling boom (extension and drogue)";
        e.category = "utility";
        e.attach = "boom.extension";
        e.description = "Telescoping inner tube and the drogue the receiving ship docks its probe into.";
        e.specs.set("mass_kg", 150);
        e.add("Pipe", gen::cylinderZ(0.11f, 0.11f, 7.0f, 12, false));   // stays inside the outer tube at full extension
        e.add("Dark", gen::cylinderZ(0.45f, 0.13f, 0.6f, 16, false), T(0, 0, -3.75f));
        e.add("Copper", gen::torus(0.45f, 0.05f, 8, 32), T(0, 0, -4.05f));
        e.add("Accent", gen::torus(0.46f, 0.02f, 6, 32), T(0, 0, -4.1f));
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
    s.node("truss", {}, "carme/truss_frame").set("note", "Ship frame: +Z forward.");
    place(s, "pod", "truss", "amalthea/crew_pod", {0, 0, 7.0f});
    place(s, "coil", "truss", "amalthea/deflector_coil", {0, 0, 8.3f});
    for (int k = 0; k < 6; ++k) {
        const float ad = (k < 3 ? 90 : 30) + 120 * (k % 3), a = ad * kPi / 180;
        place(s, QString("tank_%1").arg(k + 1), "truss", "carme/sphere_tank", {std::cos(a) * 2.0f, std::sin(a) * 2.0f, k < 3 ? 3.0f : -1.0f}, {0, 0, ad});
    }
    for (int side = 0; side < 2; ++side) {
        const QString X = side ? "R" : "L";
        const char* mir = side ? "x" : nullptr;
        J& o = place(s, "outrigger_" + X, "truss", "carme/outrigger", {side ? -0.7f : 0.7f, 0, -6.0f}, {}, mir);
        (void)o;
        s.node("drive_" + X, "outrigger_" + X, "metis/drive_nacelle").set("socket", "nacelle");
        s.node("drive_" + X + "_nozzle", "drive_" + X, "metis/magnetic_nozzle").set("socket", "nozzle");
        J& h = place(s, "radiator_" + X, "truss", "amalthea/radiator_housing", {side ? -0.98f : 0.98f, 0, -3.0f}, {}, mir);
        (void)h;
        J& pnl = s.node("radiator_panel_" + X, "radiator_" + X, "amalthea/radiator_panel");
        pnl.set("socket", "panel");
        J j = joint("stretch", {1, 0, 0}, "radiator.extension"); j.set("min", 0.02); j.set("max", 1);
        pnl.set("joint", j);
        place(s, "rcs_fore_" + X, "truss", "amalthea/rcs_station", {side ? -0.95f : 0.95f, 0, 5.6f}, {}, mir);
        place(s, "rcs_aft_" + X, "outrigger_" + X, "amalthea/rcs_station", {2.9f, 0, 2.3f});
    }
    {
        J& t = place(s, "turret_dorsal", "truss", "amalthea/laser_turret", {0, 0.78f, 4.6f});
        t.set("joint", revolute({0, 1, 0}, "turret.yaw", 1, 0, -150, 150, 90));
        J& v = place(s, "turret_ventral", "truss", "amalthea/laser_turret", {0, -0.78f, 4.6f}, {}, "y");
        v.set("joint", revolute({0, 1, 0}, "turret.yaw", -1, 0, -150, 150, 90));
    }
    {
        J& b = place(s, "boom", "truss", "carme/boom_base", {0, -0.95f, -4.6f});
        b.set("joint", revolute({1, 0, 0}, "boom.deploy", -35, 0, -35, 0, 10));
        J& e = s.node("boom_extension", "boom", "carme/boom_extension");
        e.set("socket", "extension");
        J j = joint("prismatic", {0, 0, -1}, "boom.deploy"); j.set("scale", 3.5); j.set("min", 0); j.set("max", 3.5); j.set("maxRate", 0.5);
        e.set("joint", j);
    }
    out.write(s);
}
