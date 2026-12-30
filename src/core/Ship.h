#pragma once
// Rigid-body ship with the look-and-thrust flight computer.
//
// The pilot aims the gimballed pod; thrust commands are given relative to the pod.
// The flight computer slews the thrust body (RCS torque, plus drive TVC when burning)
// so the main drives point along the commanded direction, and fires them once aligned.
// Pod gimbal motor torques react against the body and are compensated by the RCS.

#include "core/Math.h"
#include "core/ShipDesign.h"
#include "core/ShipSpec.h"

#include <functional>
#include <string>
#include <vector>

namespace sj {

struct Controls {
    Quat podTarget;              // desired pod attitude, world
    Vec3 thrustCmd;              // pod frame, components in [-1, 1] (W/S = +-Z, A/D = +-X, R/F = +-Y)
    bool useWorldThrust = false; // velocity assists command a world direction instead
    Vec3 thrustWorld;
    double maxAccel = 1e9;       // m/s^2 cap requested by assists
    double bodyRateMax = 0;      // rad/s cap on the body's turn rate (0: the ship's full rate); RCS spent turning scales with it
    bool rcsAssist = true;       // translate with RCS while the body swings onto the thrust (10x the propellant per m/s; the autopilot turns it off)
    bool rcsOnly = false;        // fine moves: the RCS translates along the command (up to maxAccel) and the hull doesn't swing onto it
    bool fire = false;
    double convergeRange = 1500;  // m: repeaters toe in so both bolts cross the aim line here
    int coilTrigger = 0;          // increments once per coilgun trigger press
    bool gimbalLocked = false;    // pod held centred: the body itself points at the aim (coilguns on the aim)
    bool radiatorsDeployed = true;
    double exhaustVelocity = 50e3;
};

struct Telemetry {
    std::vector<double> rcsLevel;   // 0..1 per RCS nozzle
    double alignErrDeg = 0;
    bool hasCmd = false, burning = false, aligning = false;
    bool rcsTranslating = false;    // RCS pushing along the command while the body swings (rcsAssist)
    bool rcsOnly = false;           // a fine move: the RCS alone carries the command, the hull holds its attitude
    double throttle = 0;            // main drive, after the g-governor
    std::string govAxis;
    Vec3 thrustCmdWorld;
    Vec3 accel;                     // world, from thrust only
    bool inhibit = false, firing = false;
    double waste = 0, reject = 0;
    double mainThrust = 0, rcsThrust = 0;
    bool coilAligning = false;      // body swinging onto the aim for a coilgun shot
    bool gimbalLocked = false;
    bool dry = false;               // out of propellant: no RCS, no drives
    Vec3 stick;                     // the commanded turn of the pilot's frame (pod or hull) over its top rate, -1..1, smoothed
                                    // (x pitch, positive nose down; y yaw, positive left; z roll, positive right): the stick
};

struct Shot { Vec3 pos, vel; };

class Ship {
public:
    using GravityFn = std::function<Vec3(const Vec3&)>;

    Ship() : Ship(defaultShipSpec()) {}
    explicit Ship(const ShipSpec& spec);
    void setSpec(const ShipSpec& spec);   // a different hull: full tanks and magazines
    void reset(const Vec3& pos, const Vec3& vel, const Quat& att);
    // Moves the ship (centre of mass, world) and sets its velocity, keeping attitude, rates, tanks, heat and ammunition.
    // For the host's teleport; not physics.
    void teleport(const Vec3& pos, const Vec3& vel);
    void step(double dt, const Controls& c, const GravityFn& gravity);
    // A settled ship coasting (no thrust, attitude held, gimbal still): translation under gravity only,
    // skipping the thruster allocation. Lets time warp run at full speed; physics is the same while the
    // ship is genuinely coasting (the attitude hold would fire nothing).
    void coast(double dt, const Controls& c, const GravityFn& gravity);
    bool settled(const Controls& c) const;   // coast() is equivalent to step() for these controls

    Vec3 bodyOrigin() const { return pos - q.rotate(mp.com); }   // pod centre, world
    Vec3 podForward() const { return qPod.rotate({0, 0, 1}); }
    Vec3 bodyForward() const { return q.rotate({0, 0, 1}); }
    double maxAccel() const { return spec->thrust(exhaustVel) / mp.mass; }
    Quat thrustFrame() const;   // the frame a pilot's thrustCmd is in: the pod's (a turret cockpit: the hull's)
    double deltaV() const { return exhaustVel * std::log(mp.mass / (mp.mass - prop)); }
    bool checkInhibit(const Vec3& fwdWorld) const;
    // A point in the body frame (ports, sockets: relative to the pod centre at rest) in the world, and its velocity there.
    Vec3 pointWorld(const Vec3& body) const { return bodyOrigin() + q.rotate(body); }
    Vec3 pointVel(const Vec3& body) const { return vel + q.rotate(cross(w, body - mp.com)); }
    // An outside force (a fuel line's pull), world N, acting at a body-frame point. Applied by the next step() and then
    // cleared; settled() is false while one is set, so time warp doesn't coast past it.
    void applyForce(const Vec3& forceWorld, const Vec3& atBody);

    const ShipSpec* spec;   // what this ship is (never null)

    // State
    Vec3 pos, vel;        // CoM, world
    Quat q;               // body -> world
    Vec3 w;               // body angular velocity, body frame
    Quat qPod;            // pod -> world
    Vec3 wPod;            // pod angular velocity, world frame
    double prop = 0, heat = 0, radExt = 1, exhaustVel = 50e3;
    MassProps mp;
    Telemetry tel;
    std::vector<Shot> shots;   // repeater bolts fired during the last step
    std::vector<Shot> slugs;   // coilgun slugs fired during the last step
    std::vector<int> ammo;     // rounds per coilgun, in the spec's order (Metis: [0] = left gun, +X)
    double coilCooldown = 0;   // capacitor recharge, s
    double o2 = 0;             // pilot oxygen left, kg (LifeSupport.h)
    double dose = 0, doseRate = 0;   // pilot radiation dose received since spawn, Sv; the rate now, Sv/s
    int coilDry = 0;           // trigger pulls with no ammunition (event counter)

private:
    std::vector<double> alloc_;
    Vec3 extF_, extTau_;           // outside force (world, N) and its torque about the CoM (body, N m), for the next step
    double fireCD_ = 0;
    int nextMuzzle_ = 0;
    int inhibitTick_ = 0;
    int coilSeen_ = 0, nextCoil_ = 0;
    bool coilPending_ = false;
    Quat lastQT_;                  // last step's attitude target (aim-rate feed-forward)
    bool haveLastQT_ = false;
    double coilPendingT_ = 0;
};

} // namespace sj
