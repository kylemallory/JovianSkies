#pragma once
// Conformance: the host checks each guest's reported flight against their hull (roadmap item 1, phase 5a; design note
// "Ship agreement, phase 5"). Clients fly their own ships, so the host judges only what it can observe: the state stream
// (time, position, velocity, attitudes) and the shots. Every bound is physical, with margins for rounding and jitter;
// heat isn't observable, so it isn't checked. Qt-free, so a headless server can use it.
#include "core/ShipSpec.h"
#include "core/World.h"
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace sj {

enum class Check : unsigned char { Accel, Jump, Turn, Pod, DeltaV, FireRate, Ammo, ShotSpeed, ShotOrigin };
const char* checkName(Check c);   // short, for logs and notices: "acceleration", "position jump", ...

struct Violation {
    Check check;
    double value = 0, limit = 0;   // in the check's own unit (m/s^2, m, deg/s, m/s, shots)
    std::string detail;            // plain text: "acceleration 412 m/s^2, limit 118"
};

// One pilot's history and the checks over it. Feed it every state and shot the host receives, in arrival order.
class Conformance {
public:
    using Gravity = std::function<Vec3(const Vec3& pos, double t)>;
    explicit Conformance(Gravity g) : gravity_(std::move(g)) {}

    // A state sample: the guest's own game time t (host-synchronised), body origin, velocity and attitudes, alive flag,
    // and its life number (counts spawns: a spawn moves the ship anywhere, alive or not). Returns the violations this
    // sample shows (each check at most once per kCheckGap seconds).
    std::vector<Violation> state(const ShipSpec& spec, double t, const Vec3& pos, const Vec3& vel, const Quat& q,
                                 const Quat& qPod, bool alive, unsigned life = 0);
    // A shot the guest reports (duplicates by seq are ignored).
    std::vector<Violation> shot(const ShipSpec& spec, const ShotEvent& e);

    // Envelope figures, exposed for tests and the log
    // Refuelling (design note "Refuelling 2a"): water taken earns back its share of a tank's delta-v, and while a fuel
    // line pulls (force, N, as the pilot reports it; capped at what the line carries) its pull is allowed for 0.5 s
    void refuelled(const ShipSpec& s, double waterKg);
    void tethered(double t, double forceN);
    static double maxAccel(const ShipSpec& s);    // m/s^2: the most thrust in any one direction (drives at the lowest exhaust velocity, RCS), dry
    static double maxDeltaV(const ShipSpec& s);   // m/s: a full tank at the highest exhaust velocity (rocket equation)

    static constexpr double kCheckGap = 2.0;   // s between repeats of one check (a single fault isn't a burst of strikes)

private:
    void newLife();
    bool due(Check c, double t);

    Gravity gravity_;
    const ShipSpec* spec_ = nullptr;
    bool have_ = false, alive_ = false;
    unsigned life_ = 0;
    double t_ = 0, dvUsed_ = 0, lastCoil_ = -1e9;
    double tetherN_ = 0, tetherUntil_ = -1e9;
    Vec3 pos_, vel_;
    Quat q_, qPod_;
    std::deque<std::pair<double, Weapon>> shots_;   // recent shot times by weapon (fire rate)
    std::deque<unsigned> seen_;                     // recent shot seqs (shots arrive twice)
    int slugs_ = 0;                                 // coilgun rounds fired this life
    double lastFlag_[9] = {-1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9};
};

} // namespace sj
