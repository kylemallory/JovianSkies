#pragma once
// Navigation between Jupiter's moons: a Lambert solver about Jupiter, a transfer planner that searches
// departure windows, ballistic trajectory prediction with the full gravity model, and an autopilot that
// flies a transfer through the ordinary flight controls (it never moves the ship directly).

#include "core/Math.h"
#include "core/Ship.h"

#include <string>
#include <vector>

namespace sj {

class World;

namespace nav {

// Two-body transfer from r1 to r2 in time tof (s) about a body of gravitational parameter mu.
// prograde: the transfer turns the way the moons orbit (counterclockwise seen from +Y).
struct Lambert { bool ok = false; Vec3 v1, v2; };
Lambert lambert(const Vec3& r1, const Vec3& r2, double tof, double mu, bool prograde = true);

// A planned transfer between two bodies (from a parking orbit at parkAlt around `from`, to an orbit at
// arriveAlt around `to`). Delta-v uses patched conics: the burns at periapsis of the escape and capture
// hyperbolas.
struct Transfer {
    bool ok = false;
    int from = -1, to = -1;
    double tDepart = 0, tof = 0;        // game time of the departure burn, and flight time, s
    double vInfDepart = 0, vInfArrive = 0;
    double dvDepart = 0, dvArrive = 0;  // m/s
    bool aimFixed = false;              // aim at a fixed point (a Jupiter orbit) rather than a moon's centre
    Vec3 aimJov;                        // that point, relative to Jupiter
    double dv() const { return dvDepart + dvArrive; }
};
// Searches departure times over one synodic period from tNow and a range of flight times. When the
// ship isn't inside a moon's sphere of influence (from == kJupiter), the departure is now, from the
// ship's own position and velocity.
Transfer planTransfer(const World& w, int to, double tNow, double parkAlt, double arriveAlt);

// Ballistic flight from (p, v) at game time t0 for `duration` s, with every body's gravity. Returns up
// to maxPoints positions (world frame, at their own times), stopping early at an impact (hitBody >= 0).
struct Prediction { std::vector<Vec3> points; std::vector<double> times; int hitBody = -1; double closestTarget = 1e30; double closestTime = 0; };
Prediction predict(const World& w, Vec3 p, Vec3 v, double t0, double duration, int maxPoints, int targetBody = -1, int skipBody = -1);

// A planned burn: where and when it happens, which way, how much, and how long it takes at full thrust.
struct Gate {
    std::string name;              // "departure", "periapsis trim", "capture", ...
    double tIgnite = 0, tCutoff = 0;   // game time, s
    Vec3 pos;                      // world position at ignition (where to "fly through")
    Vec3 dir;                      // thrust direction, world (unit)
    double dv = 0;                 // m/s
    bool burning = false;          // under way now
};

// The autopilot: wait for the window, burn onto the transfer (correcting on the way), then approach
// the target and settle into a circular orbit. Solo testing aid; works at any time warp.
class Autopilot {
public:
    enum class Phase { Off, Wait, Depart, Coast, Arrive, Done, Failed };
    // Plans a transfer, or flies the one given (e.g. the plan already on the HUD)
    void engage(const World& w, int target, double altitude, const Transfer* plan = nullptr);
    void disengage() { phase_ = Phase::Off; status_ = "off"; }
    // Fills c (thrust only; the pod attitude is left to the pilot). Returns false when not flying.
    // Also usable as a flight director: run it on a scratch Controls and show cue() to the pilot.
    bool control(const World& w, Controls& c);
    Vec3 cue() const { return cue_; }            // world direction to thrust now (zero: coast)
    // Game time of the next planned burn: the departure window, then the capture as we near the target
    // (-1 while coasting with nothing planned). The capture estimate: sphere of influence over v_inf.
    double nextBurnAt(const World& w) const;
    // The burns still to come, in order (the current one first while burning): the nav computer's plan,
    // shown as gates on the HUD. Estimates beyond the next burn are refined as the flight goes on.
    std::vector<Gate> gates(const World& w) const;
    Phase phase() const { return phase_; }
    bool active() const { return phase_ == Phase::Wait || phase_ == Phase::Depart || phase_ == Phase::Coast || phase_ == Phase::Arrive; }
    bool burning() const { return burning_; }
    double toGain() const { return toGain_; }   // m/s still to gain on the current leg
    int target() const { return target_; }
    double altitude() const { return alt_; }
    const Transfer& plan() const { return plan_; }
    double arrivalTime() const { return tArrive_; }
    const std::string& status() const { return status_; }
    static const char* phaseName(Phase p);

private:
    bool controlImpl(const World& w, Controls& c);
    bool transferControl(const World& w, Controls& c);
    Vec3 aimAt(const World& w) const;   // where the transfer aims, relative to Jupiter at arrival
    double departWait(const World& w) const;   // s until the parking orbit brings us to the efficient departure point
    bool arriveControl(const World& w, Controls& c);
    Phase phase_ = Phase::Off;
    int target_ = -1;
    double alt_ = 300e3;
    Transfer plan_;
    double tArrive_ = 0;
    bool burning_ = false;
    double nextSolve_ = -1;
    Vec3 vg0_, v0_, gBall_;      // at the last Lambert solve: velocity to gain, our velocity, coasting acceleration
    double tSolved_ = 0;
    Vec3 aimOff_;                // aim-point shift that makes the two-body solution right in the full model
    double nextAim_ = -1;
    double toGain_ = 0;
    Vec3 cue_;
    Vec3 holdDir_;               // burn direction held steady while burning
    Vec3 orientDir_;             // turning onto the next gate before its ignition
    double nextOrient_ = -1;
    bool holding_ = false;
    bool shot_ = false;          // the departure velocity has been found
    bool descentDone_ = false;
    enum : int { kManNone, kManRetro, kManDescent, kManTrim, kManCirc };
    int man_ = kManNone;         // the arrival manoeuvre now burning   // arrival: the descent burn is done (no re-trims out in the tide)
    double nextShoot_ = -1;
    std::string status_ = "off";
};

} // namespace nav
} // namespace sj
