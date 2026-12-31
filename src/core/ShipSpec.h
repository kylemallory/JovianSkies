#pragma once
// ShipSpec: everything a ship needs to fly and fight, so the simulation names no hull (design note
// "Every ship flies from its definition", 2026-12-28). Built from a ship file by the assets layer;
// the SJ-2 Metis also has one built in code (metisSpec(), core/ShipDesign.h).
// Body frame: origin at the cockpit (pod or gimbal) centre, +Z thrust, +Y dorsal, +X left. SI units.

#include "core/Boom.h"
#include "core/Math.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sj {

struct Thruster {
    Vec3 pos;      // nozzle position, body frame (m)
    Vec3 force;    // unit force direction on the ship (opposite the exhaust)
    double fmax;   // N
};

struct MassProps {
    double mass = 0;        // total, kg
    Vec3 com;               // body frame, m
    Mat3 inertia;           // the rigid body only (a gimballed pod is decoupled), about CoM
    Mat3 invInertia;
    double podInertia = 0;  // gimballed pod, scalar (sphere), kg m^2
    double jacket = 0;      // propellant held in the pod jacket, kg
};

// Pilot g-limits by axis, pod frame: x = eyeballs-in/out, z = head-up/down, y = sideways
struct GLimits { double xPos = 9, xNeg = 4, zPos = 5, zNeg = 2.5, y = 3; };

// One element of the mass model. The list order is the summation order.
struct MassElement {
    enum class Kind { Fixed, Tank, Pod };
    Kind kind = Kind::Fixed;
    double mass = 0;          // kg (a tank's own structure is a Fixed element; a Tank element is its contents)
    Vec3 pos;                 // body frame, m
    Vec3 self;                // principal moments about its own centre (body axes), kg m^2
    bool decoupled = false;   // carried on the gimbal: adds mass, not body inertia
    Vec3 deploy;              // moves by deploy * radiator extension (droplet collectors, fold-out panels)
    int ammoMount = -1;       // coilgun index: adds slug mass x rounds left
    double tankR = 0, tankL = 0;   // Tank: a cylinder along Z holding an equal share of the main propellant
};

struct RepeaterSpec {        // plasmoid repeaters, alternating muzzles
    std::vector<Vec3> muzzles;    // pod frame (gimbal) or body frame (fixed)
    double rate = 0;              // shots/s
    double boltSpeed = 0, boltLife = 0, waste = 0;   // m/s, s, W while firing
};

struct CoilgunSpec {         // body-fixed coilguns: the body swings onto the aim to fire
    std::vector<Vec3> muzzles;    // body frame
    int rounds = 0;               // per gun
    double slugMass = 0, slugSpeed = 0, slugLife = 0;   // kg, m/s, s
    double heat = 0, cooldown = 0;                      // J per shot, s
    double align = 0, timeout = 0;                      // rad, s
    bool onPod = false;           // mounted on the turret (turret style): muzzles in the pod frame, no body swing to fire
};

struct Port {                // docking collars and refuelling points (roadmap item 2)
    enum class Type { Dock, Fuel, FuelSupply };   // Fuel: a receiver's probe; FuelSupply: a boom's drogue or a hose
    std::string id;
    Type type = Type::Dock;
    Vec3 pos, dir;                // body frame, with moving parts deployed (a boom lowered): the port face and its outward normal
    double reach = 0;             // FuelSupply: the line's length, m
    double rate = 0;              // FuelSupply: kg/s of water
};

enum class ControlStyle { Gimbal, Fixed, Turret };

struct ShipSpec {
    std::string id, name;
    ControlStyle control = ControlStyle::Gimbal;

    // Mass
    std::vector<MassElement> mass;
    double propMax = 0;           // kg of water in all tanks
    double cargoWater = 0;        // kg of that it can give away as a tanker (the rest it keeps to fly)
    bool station = false;         // a depot or station ("control": "station"): never flown, no drives; not a hull to pick
    double jacketMax = 0;         // kg of it held around the pod (radiation shielding), drained last
    double podMass = 0, podRadius = 0;   // gimballed pod for its inertia (kg, m); Pod elements also carry the jacket

    // Propulsion
    std::vector<Vec3> drives;     // main drive nozzles, body frame; each pushes +Z
    double jetPower = 0;          // W, all drives together (a liberty: see the design notes)
    double tvcLever = 0, rollLever = 0;   // N m of thrust-vector torque per N of thrust (pitch/yaw, roll)
    std::vector<Thruster> rcs;
    double rcsExhaust = 0;        // m/s

    // Thermal
    double heatMax = 0, wasteIdle = 0, wasteDrive = 0, radCapacity = 0, bodyReject = 0;   // J, W

    // Weapons
    RepeaterSpec repeaters;
    CoilgunSpec coilguns;

    // Flight computer
    double podRate = 0, podAccel = 0;     // gimbal or turret slew, rad/s and rad/s^2
    double bodyRateMax = 0;               // rad/s
    double alignTolerance = 0;            // rad: drives light once the body is this close to the thrust
    double turretYawMin = 0, turretYawMax = 0, turretPitchMin = 0, turretPitchMax = 0;   // turret style: rad, relative to the hull
    GLimits g;
    Vec3 eye;                             // pilot's eye, pod frame

    // Hull: what a shot or another ship can touch
    double boundRadius = 0;               // m: nothing of the ship lies outside this sphere about the origin
    double coreRadius = 0;                // m: everything inside this sphere is solid (the pod)
    std::function<bool(const Vec3& pBody, double radExt)> inHull;
    std::vector<double> hullKey;          // the numbers inHull is made from, so the fingerprint covers the hull

    std::vector<Port> ports;
    BoomSpec boom;                // the resupply boom, if it has one (its face is ports[boom.port], wherever the boom puts it)

    uint64_t fingerprint = 0;             // specFingerprint, set when registered
    bool foreign = false;                 // a community hull another player brought (registerForeignSpec); not fingerprinted

    double thrust(double exhaustVel) const { return 2 * jetPower / exhaustVel; }   // all drives, N
};

// A hash of every figure the engine flies the ship by, identical on every platform: players and the host compare it to
// agree on a hull (design note "Every player and the host agree on ship specs"). FNV-1a 64 over a canonical text form.
// It detects differences; it is not a signature, and a determined cheat can forge it.
uint64_t specFingerprint(const ShipSpec& s);

// Mass, centre of mass and inertia for a load state. ammo has one entry per coilgun.
MassProps massProps(const ShipSpec& s, double prop, double radExt, const std::vector<int>& ammo);

// The hulls this process knows, built from ship files by the client (assets/ShipSpecBuild) and registered at start.
// Specs live for the whole process, so pointers to them stay valid.
// Our own hulls are known by id; community hulls (roadmap item 1, phase 5c) by id and fingerprint, so a modified copy of a
// hull (same id) can fly beside the original.
const ShipSpec& registerShipSpec(ShipSpec spec);    // one of ours: replaces our own with the same id
const ShipSpec& registerForeignSpec(ShipSpec spec); // a community hull: kept beside any with the same id; one per fingerprint
const ShipSpec* findShipSpec(const std::string& id);                 // ours
const ShipSpec* findShipSpec(const std::string& id, uint64_t fp);    // ours or a community hull, matching both
std::vector<const ShipSpec*> shipSpecs();          // ours, in registration order
const ShipSpec& defaultShipSpec();                  // the registered "metis", else the code-built Metis (core tests)

} // namespace sj
