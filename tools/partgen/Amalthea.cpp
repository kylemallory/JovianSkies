// SJ-1 Amalthea: the hard-science baseline concept, ported from docs/mockups/amalthea.html (three.js).
// three.js conversions: alongZ(CylinderGeometry(top, bottom)) = cylinderZ(bottom, top); an upright
// cylinder is cylinderZ * rotX(-90); LatheGeometry turned along Z = gen::lathe.

#include "PartGen.h"

#include <cmath>

namespace {
const char* kFam = "amalthea";
QString pid(const char* n) { return partId(QString(kFam) + "/" + n); }
constexpr float kPi = 3.14159265f;
MeshData upright(float top, float bottom, float h, int seg) {   // three.js CylinderGeometry, axis Y
    MeshData m;
    m.append(gen::cylinderZ(bottom, top, h, seg, true), rotX(-90));
    return m;
}
MeshData lathe8(std::vector<std::pair<float, float>> prof) { return gen::lathe(prof, 8, kPi / 8, 2 * kPi, true); }
} // namespace

void buildAmalthea(Out& out) {
    {   // Spine truss (root)
        Part p;
        p.id = pid("spine_truss");
        p.name = "Spine truss";
        p.category = "structure";
        p.description = "Box truss from the reactor to the crew pod. Everything hangs off it; the pod is as far from the reactor as the length allows.";
        p.specs.set("mass_kg", 1400);
        p.add("Dark", gen::box(0.36f, 0.36f, 10.2f), T(0, 0, -0.7f));
        for (float sx : {-1.f, 1.f}) for (float sy : {-1.f, 1.f}) p.add("Pipe", gen::box(0.09f, 0.09f, 10.4f), T(sx * 0.32f, sy * 0.32f, -0.6f));
        for (float z = -5.5f; z <= 4.01f; z += 1.3f) p.add("Pipe", gen::torus(0.45f, 0.03f, 4, 4), T(0, 0, z) * rotZ(45));
        p.socket("pod", "cockpit.pod", {0, 0, 3.9f});
        p.socket("coil", "deflector.coil", {0, 0, 5.2f});
        p.socket("tank_L", "tank.water.large", {1.0f, 0, 2.0f});
        p.socket("tank_R", "tank.water.large", {-1.0f, 0, 2.0f});
        p.socket("turret", "turret.light", {0, 0.55f, 1.2f});
        p.socket("mast", "sensor.mast", {0, 1.155f, 4.45f});
        p.socket("gun", "weapon.coilgun.spinal", {0, -1.38f, 2.9f});
        p.socket("capacitor", "power.capacitor", {0, -0.85f, -0.3f});
        p.socket("reactor", "power.reactor", {0, 0, -3.9f});
        p.socket("shield", "shield.shadow", {0, 0, -2.2f});
        p.socket("radiator_L", "radiator.housing", {0.97f, 0, -3.1f});
        p.socket("radiator_R", "radiator.housing", {-0.97f, 0, -3.1f});
        p.socket("nozzle", "nozzle.magnetic.large", {0, 0, -5.6f});
        p.socket("rcs_fore_L", "rcs.station", {1.2f, 0, 6.9f});
        p.socket("rcs_fore_R", "rcs.station", {-1.2f, 0, 6.9f});
        p.socket("rcs_aft_L", "rcs.station", {1.45f, 0, -5.75f});
        p.socket("rcs_aft_R", "rcs.station", {-1.45f, 0, -5.75f});
        out.write(p);
    }
    {   // Crew pod
        Part p;
        p.id = pid("crew_pod");
        p.name = "Crew pod";
        p.category = "cockpit";
        p.attach = "cockpit.pod";
        p.description = "Octagonal pressure pod with a glazed nose. The pilot sits at the back of the glazing (eye at 0, 0.25, 2.55). "
                        "A 1.5 t water jacket doubles as radiation shielding and drains last.";
        p.specs.set("mass_kg", 2200); p.specs.set("jacket_water_kg", 1500); p.specs.set("crew", 1);
        // The shell is drawn from outside only; from the seat the inner wall and the glazed nose are what you see
        p.add("Hull", lathe8({{0, 0}, {1.0f, 0}, {1.12f, 0.3f}, {1.15f, 2.5f}, {1.05f, 3.2f}}), QMatrix4x4(), Vis::Exterior);
        // A flat octagonal pane straight ahead (clear for 30 deg around the aim) and sloped panes around it; the
        // window bars run only along the slope's edges and the pane's rim, never across the middle of the view
        const std::vector<std::pair<float, float>> nose{{1.05f, 3.2f}, {0.75f, 3.85f}};
        p.add("Glass", lathe8({{1.05f, 3.2f}, {0.75f, 3.85f}, {0, 3.85f}}), QMatrix4x4(), Vis::Exterior);
        p.add("Frame", latheFrame(nose, 8, kPi / 8, 0.04f));
        // Dark paint inside: the sun comes in through the glazed nose and lit a pale wall near white
        p.add("Dark", inward(lathe8({{0, 0.05f}, {0.95f, 0.05f}, {1.07f, 0.32f}, {1.1f, 2.5f}, {1.0f, 3.2f}})), QMatrix4x4(), Vis::Interior);
        // A knee panel closing the lower glazing under the screens: Io's day side glared up through it. Its top edge is
        // hidden behind the screens' lower edge (about 27 deg below the eye), so the view ahead and the HUD radar are untouched
        p.add("Dark", gen::box(1.7f, 0.6f, 0.04f), T(0, -0.59f, 3.6f), Vis::Interior);    // behind the screens, just inside the glass
        p.add("Frame", gen::box(1.7f, 0.04f, 0.08f), T(0, -0.29f, 3.58f), Vis::Interior);   // its top rail
        // A footwell deck 1.05 m under the eye, from the seat to the knee panel, and frame bands round the wall: the floor
        // closes the last glare under the consoles, and the bands break up a long bare tube
        p.add("Dark", gen::box(1.5f, 0.04f, 1.7f), T(0, -0.8f, 2.75f), Vis::Interior);
        for (float z : {0.8f, 1.5f, 2.2f}) p.add("Frame", inward(lathe8({{1.085f, z}, {1.085f, z + 0.07f}})), QMatrix4x4(), Vis::Interior);
        // Cheek panels on the lower side faces, tops on the same line: Io showed past the panel's ends
        for (float sx : {-1.f, 1.f}) p.add("Dark", gen::box(0.5f, 0.6f, 0.04f), T(sx * 0.92f, -0.5f, 3.4f) * rotY(sx * 40) * rotZ(sx * 35), Vis::Interior);
        p.add("Armor", lathe8({{1.18f, 0.42f}, {1.27f, 0.6f}, {1.27f, 2.3f}, {1.18f, 2.46f}}));
        for (float z : {1.05f, 1.8f}) p.add("Dark", lathe8({{1.272f, z}, {1.272f, z + 0.04f}}));
        out.write(p);
    }
    {   // Deflector coil
        Part p;
        p.id = pid("deflector_coil");
        p.name = "Deflector coil";
        p.category = "shield";
        p.attach = "deflector.coil";
        p.description = "Superconducting magnetic deflector loop around the crew pod: turns charged particles in the Io torus.";
        p.specs.set("mass_kg", 300); p.specs.set("radius_m", 1.75);
        p.add("Copper", gen::torus(1.75f, 0.085f, 10, 56));
        p.add("Dark", gen::torus(1.75f, 0.1f, 6, 56));
        for (int k = 0; k < 4; ++k) {
            const float a = kPi / 4 + k * kPi / 2;
            p.add("Pipe", gen::box(0.5f, 0.06f, 0.08f), T(std::cos(a) * 1.5f, std::sin(a) * 1.5f, 0) * rotZ(a * 180 / kPi));
        }
        out.write(p);
    }
    {   // Propellant tank (+X; mirror for -X)
        Part p;
        p.id = pid("propellant_tank");
        p.name = "Main propellant tank";
        p.category = "tank";
        p.attach = "tank.water.large";
        p.description = "One of two main water tanks (3.25 t each). They drain before the pod jacket.";
        p.specs.set("mass_kg", 200); p.specs.set("capacity_kg", 3250);
        p.add("Gold", gen::cylinderZ(0.7f, 0.7f, 1.2f, 28, true));
        for (float z : {0.6f, -0.6f}) p.add("Gold", gen::sphere(0.7f, 28, 14), T(0, 0, z));
        for (float z : {-0.35f, 0.35f}) p.add("Dark", gen::torus(0.71f, 0.03f, 6, 28), T(0, 0, z));
        p.add("Pipe", gen::box(0.5f, 0.18f, 0.6f), T(-0.55f, 0, 0));
        out.write(p);
    }
    {   // Laser turret
        Part p;
        p.id = pid("laser_turret");
        p.name = "Laser turret";
        p.category = "weapon";
        p.attach = "turret.light";
        p.description = "Dorsal point-defence laser on a slewing base.";
        p.specs.set("mass_kg", 350); p.specs.set("power_W", 5e6);
        p.add("Armor", upright(0.34f, 0.4f, 0.26f, 16));
        p.add("Hull", gen::box(0.56f, 0.36f, 0.62f), T(0, 0.31f, 0));
        p.add("Lens", gen::cylinderZ(0.18f, 0.18f, 0.1f, 20, true), T(0, 0.33f, 0.33f));
        out.write(p);
    }
    {   // Sensor mast
        Part p;
        p.id = pid("sensor_mast");
        p.name = "Sensor mast";
        p.category = "sensor";
        p.attach = "sensor.mast";
        p.description = "Optical and lidar head on a short mast above the pod.";
        p.specs.set("mass_kg", 40);
        p.add("Pipe", upright(0.035f, 0.045f, 0.45f, 8), T(0, 0.225f, 0));
        p.add("Armor", gen::box(0.24f, 0.14f, 0.24f), T(0, 0.485f, 0));
        p.add("Lens", gen::cylinderZ(0.06f, 0.06f, 0.04f, 12, true), T(0, 0.485f, 0.13f));
        out.write(p);
    }
    {   // Keel coilgun
        Part p;
        p.id = pid("keel_coilgun");
        p.name = "Keel coilgun";
        p.category = "weapon";
        p.attach = "weapon.coilgun.spinal";
        p.description = "~11 m ventral coilgun on its keel beam. The whole ship aims it.";
        p.specs.set("mass_kg", 1600); p.specs.set("length_m", 11.4);
        p.add("Pipe", gen::cylinderZ(0.12f, 0.12f, 11.4f, 14, true));
        for (float z = -2.2f; z <= 8.21f; z += 0.55f) p.add("Copper", gen::torus(0.17f, 0.045f, 6, 16), T(0, 0, z - 2.9f));
        p.add("Armor", gen::cylinderZ(0.2f, 0.2f, 0.32f, 14, true), T(0, 0, 5.75f));
        p.add("Armor", gen::box(0.28f, 0.5f, 8.6f), T(0, 0.33f, -0.7f));
        p.socket("muzzle", "muzzle", {0, 0, 5.9f});
        out.write(p);
    }
    {   // Capacitor bank
        Part p;
        p.id = pid("capacitor_bank");
        p.name = "Capacitor bank";
        p.category = "power";
        p.attach = "power.capacitor";
        p.description = "Pulse capacitors for the coilgun.";
        p.specs.set("mass_kg", 600);
        p.add("Dark", gen::box(0.9f, 0.42f, 2.2f));
        out.write(p);
    }
    {   // Reactor
        Part p;
        p.id = pid("reactor");
        p.name = "Fusion reactor";
        p.category = "power";
        p.attach = "power.reactor";
        p.description = "Fusion reactor and drive core: 39 GW of jet power, >99.9% into the exhaust (a liberty).";
        p.specs.set("mass_kg", 4200); p.specs.set("jet_power_W", 39e9);
        p.add("Foil", gen::torus(1.05f, 0.42f, 18, 36));
        p.add("Hull", gen::cylinderZ(0.58f, 0.58f, 3.2f, 20, true));
        for (float z : {-1.0f, 1.0f}) p.add("Copper", gen::torus(0.6f, 0.06f, 6, 24), T(0, 0, z));
        out.write(p);
    }
    {   // Shadow shield
        Part p;
        p.id = pid("shadow_shield");
        p.name = "Shadow shield";
        p.category = "shield";
        p.attach = "shield.shadow";
        p.description = "Tungsten disc that shades the rest of the ship from the reactor's neutrons.";
        p.specs.set("mass_kg", 900);
        p.add("Tungsten", gen::cylinderZ(1.2f, 1.35f, 0.34f, 28, true));
        out.write(p);
    }
    {   // Radiator housing (+X) and sliding panel
        Part h;
        h.id = pid("radiator_housing");
        h.name = "Radiator housing";
        h.category = "thermal";
        h.attach = "radiator.housing";
        h.description = "Armoured housing the radiator panel retracts into.";
        h.specs.set("mass_kg", 180);
        h.add("Armor", gen::box(0.42f, 0.34f, 4.3f), T(-0.21f, 0, 0));
        h.add("Pipe", gen::cylinderZ(0.06f, 0.06f, 4.3f, 8, true), T(0.02f, 0.12f, 0));
        h.socket("panel", "radiator.panel", {0, 0, 0});
        out.write(h);
        Part p;
        p.id = pid("radiator_panel");
        p.name = "Radiator panel";
        p.category = "thermal";
        p.attach = "radiator.panel";
        p.description = "Retractable 1,500 K radiator (~9 MW per side). Modelled fully extended along +X.";
        p.specs.set("mass_kg", 320); p.specs.set("rejection_W", 9e6); p.specs.set("temperature_K", 1500);
        p.add("Radiator", gen::box(3.9f, 0.05f, 4.1f), T(1.95f, 0, 0));
        for (int k = 0; k < 7; ++k) p.add("Pipe", gen::box(3.9f, 0.075f, 0.05f), T(1.95f, 0, -1.8f + k * 0.6f));
        out.write(p);
    }
    {   // Magnetic nozzle (gimballed)
        Part p;
        p.id = pid("magnetic_nozzle");
        p.name = "Gimballed magnetic nozzle";
        p.category = "drive";
        p.attach = "nozzle.magnetic.large";
        p.description = "Single large magnetic nozzle; it gimbals to keep the thrust line through the centre of mass.";
        p.specs.set("mass_kg", 900);
        p.add("Copper", gen::torus(0.45f, 0.13f, 12, 32), T(0, 0, -0.3f));
        const float rings[5][2] = {{0.56f, -0.7f}, {0.74f, -1.1f}, {0.92f, -1.5f}, {1.1f, -1.9f}, {1.27f, -2.3f}};
        for (auto& r : rings) p.add("Copper", gen::torus(r[0], 0.06f, 8, 40), T(0, 0, r[1]));
        for (int k = 0; k < 6; ++k) {
            const float a = k * kPi / 3;
            const QVector3D p0(std::cos(a) * 0.5f, std::sin(a) * 0.5f, -0.3f), p1(std::cos(a) * 1.27f, std::sin(a) * 1.27f, -2.3f);
            p.add("Pipe", gen::box(0.06f, 0.06f, (p1 - p0).length()), orientZ((p0 + p1) / 2, p1 - p0));
        }
        out.write(p);
    }
    {   // RCS station (+X) and the aft outrigger arm
        Part p;
        p.id = pid("rcs_station");
        p.name = "RCS station";
        p.category = "rcs";
        p.attach = "rcs.station";
        p.description = "Five 100 kN nozzles: up, down, outboard, fore, aft.";
        p.specs.set("mass_kg", 60); p.specs.set("nozzles", 5); p.specs.set("thrust_N_each", 100e3);
        p.add("Armor", gen::box(0.3f, 0.3f, 0.3f));
        const QVector3D dirs[5] = {{0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        for (const QVector3D& v : dirs) p.add("Dark", gen::cylinderZ(0.012f, 0.065f, 0.13f, 10, false), orientZ(v * 0.2f, v));
        out.write(p);
        Part a;
        a.id = pid("rcs_outrigger");
        a.name = "RCS outrigger";
        a.category = "structure";
        a.attach = "rcs.station";
        a.description = "Arm from the spine out to an aft RCS station (origin at the station).";
        a.specs.set("mass_kg", 25);
        a.add("Pipe", gen::box(1.15f, 0.12f, 0.25f), T(-0.725f, 0, 0));
        out.write(a);
    }

    Ship s;
    s.id = "amalthea";
    s.name = "SJ-1 Amalthea";
    s.cls = "Hard-science fighter (concept)";
    s.flyable = false;
    s.description = "The baseline: a 16 m spine with the crew pod in the nose, the reactor and a single gimballed magnetic nozzle at the tail, "
                    "a ventral coilgun and a dorsal laser. Main thrust and rotation both load the pilot eyeballs-in.";
    s.specs.set("length_m", 16); s.specs.set("mass_dry_kg", 12000); s.specs.set("mass_wet_kg", 20000);
    s.specs.set("propellant_kg", 8000); s.specs.set("jet_power_W", 39e9);
    s.channel("radiator.extension", 0, 1, 1, "Radiator panels: 0 stowed, 1 extended");
    s.channel("nozzle.pitch", -8, 8, 0, "Nozzle gimbal about X, deg (keeps thrust through the CoM)");
    s.channel("turret.yaw", -120, 120, 0, "Laser turret about Y, deg");
    standardSkins(s, "Callisto Watch", "#4a5a6e");
    s.node("spine", {}, pid("spine_truss")).set("note", "Ship frame: +Z toward the nose.");
    s.node("pod", "spine", pid("crew_pod")).set("socket", "pod");
    s.node("coil", "spine", pid("deflector_coil")).set("socket", "coil");
    s.node("tank_L", "spine", pid("propellant_tank")).set("socket", "tank_L");
    { J& n = s.node("tank_R", "spine", pid("propellant_tank")); n.set("socket", "tank_R"); n.set("mirror", "x"); }
    {
        J& n = s.node("turret", "spine", pid("laser_turret"));
        n.set("socket", "turret");
        J j = joint("revolute", {0, 1, 0}, "turret.yaw"); j.set("maxRate", 90);
        n.set("joint", j);
    }
    s.node("mast", "spine", pid("sensor_mast")).set("socket", "mast");
    s.node("gun", "spine", pid("keel_coilgun")).set("socket", "gun");
    s.node("capacitor", "spine", pid("capacitor_bank")).set("socket", "capacitor");
    s.node("reactor", "spine", pid("reactor")).set("socket", "reactor");
    s.node("shield", "spine", pid("shadow_shield")).set("socket", "shield");
    for (int side = 0; side < 2; ++side) {
        const QString X = side ? "R" : "L";
        J& h = s.node("radiator_" + X, "spine", pid("radiator_housing"));
        h.set("socket", "radiator_" + X);
        if (side) h.set("mirror", "x");
        J& p = s.node("radiator_panel_" + X, "radiator_" + X, pid("radiator_panel"));
        p.set("socket", "panel");
        J j = joint("stretch", {1, 0, 0}, "radiator.extension"); j.set("min", 0.02); j.set("max", 1); j.set("maxRate", 0.4);
        p.set("joint", j);
        J& rf = s.node("rcs_fore_" + X, "spine", pid("rcs_station"));
        rf.set("socket", "rcs_fore_" + X);
        if (side) rf.set("mirror", "x");
        J& ra = s.node("rcs_aft_" + X, "spine", pid("rcs_station"));
        ra.set("socket", "rcs_aft_" + X);
        if (side) ra.set("mirror", "x");
        J& ro = s.node("rcs_outrigger_" + X, "spine", pid("rcs_outrigger"));
        ro.set("socket", "rcs_aft_" + X);
        if (side) ro.set("mirror", "x");
    }
    {
        J& n = s.node("nozzle", "spine", pid("magnetic_nozzle"));
        n.set("socket", "nozzle");
        J j = joint("revolute", {1, 0, 0}, "nozzle.pitch"); j.set("min", -8); j.set("max", 8); j.set("maxRate", 20); j.set("maxTorque", 2e5);
        n.set("joint", j);
    }
    out.write(s);
}
