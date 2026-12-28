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
    bool fits = true;                   // within the delta-v we may spend (planTransfer's dvAvailable)
    double dv() const { return dvDepart + dvArrive; }
};
// How a trip trades time for propellant, and what must be left on arrival.
enum class TripMode { Timely, Balanced, Efficient };
struct TripPrefs {
    TripMode mode = TripMode::Balanced;
    double reserve = 0.15;     // fraction of a full tank left on arrival
};
double timeValue(TripMode m);  // m/s of delta-v a trip may spend to arrive an hour sooner (Efficient: 0)
const char* tripModeName(TripMode m);   // "timely", "balanced", "efficient"
// Delta-v we can spend and still keep the reserve, m/s
double usableDeltaV(const Ship& s, double reserve);

// Searches departure times over one synodic period from tNow and a range of flight times, for the least delta-v plus
// the time it takes (wait and flight) at the mode's value. Only trips within dvAvailable are taken; if none is, the
// cheapest is returned with fits = false. When the ship isn't inside a moon's sphere of influence (from == kJupiter),
// the departure is now, from the ship's own position and velocity.
Transfer planTransfer(const World& w, int to, double tNow, double parkAlt, double arriveAlt, const TripPrefs& prefs = {},
                      double dvAvailable = INFINITY);

// Ballistic flight from (p, v) at game time t0 for `duration` s, with every body's gravity. Returns up
// to maxPoints positions (world frame, at their own times), stopping early at an impact (hitBody >= 0).
struct Prediction { std::vector<Vec3> points, vels; std::vector<double> times; int hitBody = -1; double closestTarget = 1e30; double closestTime = 0;
                    Vec3 endVel; };   // velocity at each point, and at the last
Prediction predict(const World& w, Vec3 p, Vec3 v, double t0, double duration, int maxPoints, int targetBody = -1, int skipBody = -1);

// The next action, as a gate: COAST until ignition, then BURN until cut-off. Everything is computed from the
// ship's current state, so thrusting moves it.
struct Gate {
    bool burnNow = false;          // BURN (count down to cut-off) rather than COAST (count down to ignition)
    std::string name;              // "departure", "periapsis trim", "capture", ...
    double tIgnite = 0, tCutoff = 0;   // game time, s
    Vec3 pos;                      // world position at ignition, on our predicted path (where to fly through)
    Vec3 vel;                      // our predicted velocity there (the ring faces along it)
    double radius = 0;             // m: the stretch of path half the burn covers - inside it, the burn is about where it's best
    Vec3 dir;                      // thrust direction, world (unit)
    double dv = 0;                 // m/s
    bool burning = false;          // under way now
};

// Leaving a moon: the velocity (moon frame) at r for a hyperbola whose outgoing asymptote is vInf, turning the same way
// as hRef (our orbit's angular momentum). The hyperbola bends, so this is not along vInf: from a parking orbit the
// cheapest point is where it's purely sideways (the periapsis). ok=false if there's no such hyperbola.
struct EscapeSolution { bool ok = false; Vec3 v; };
EscapeSolution escapeVelocity(double mu, const Vec3& r, const Vec3& vInf, const Vec3& hRef);

// A burn's before and after, for showing the pilot what a burn does: the path we're on, and the path once it's done,
// both relative to the body that matters at the burn (the moon whose sphere of influence holds it, else Jupiter).
struct OrbitSummary {
    bool bound = false, impact = false;   // impact: periapsis below the surface
    double periAlt = 0, apoAlt = 0;       // m above the surface (bound orbits; periAlt also for escapes)
    double vInf = 0;                      // m/s, escaping
};
OrbitSummary orbitSummary(int body, const Vec3& r, const Vec3& v);   // two-body, r and v relative to the body
struct BurnPreview {
    bool ok = false;
    int body = -1;                        // the frame
    std::vector<Vec3> before, after;      // m, relative to the body at each point's time
    size_t toBurn = 0;                    // before[0..toBurn) is the stretch still to fly before the burn
    int hitsFirst = -1;                   // our path strikes this body before the burn (no after: the burn can't happen)
    Vec3 ship;                            // where we are now (body frame)
    Vec3 burnAt, burnDir;                 // where the burn is centred (body frame), and its direction (unit)
    double tBurn = 0, dv = 0;
    OrbitSummary orbitBefore, orbitAfter;
    int target = -1;
    double closestBefore = 1e30, closestAfter = 1e30;   // m: closest approach to the target's centre within the path
};
// From the next gate. The burn is treated as an impulse at its midpoint (or now, for the rest of one under way).
BurnPreview previewBurn(const World& w, const Gate& g, int target);

// The autopilot: wait for the window, burn onto the transfer (correcting on the way), then approach
// the target and settle into a circular orbit. Solo testing aid; works at any time warp.
class Autopilot {
public:
    enum class Phase { Off, Wait, Depart, Coast, Arrive, Done, Failed };
    // Plans a transfer, or flies the one given (e.g. the plan already on the HUD)
    void engage(const World& w, int target, double altitude, const Transfer* plan = nullptr);
    void disengage() { phase_ = Phase::Off; status_ = "off"; }
    // Advisory (a flight director for a human pilot): the ship's thrust is the pilot's, so a burn the pilot
    // doesn't make is abandoned and re-planned rather than waited for
    void setAdvisory(bool a) { advisory_ = a; }
    // Fills c: the thrust, and the pod locked to the drive axis (the pilot looks where the thrust goes, and the pod
    // doesn't fight the body's swings). Returns false when not flying.
    // Also usable as a flight director (setAdvisory): run it on a scratch Controls and show cue(); the pod is left alone.
    bool control(const World& w, Controls& c);
    Vec3 cue() const { return cue_; }            // world direction to thrust now (zero: coast)
    // Game time of the next planned burn: the departure window, then the capture as we near the target
    // (-1 while coasting with nothing planned). The capture estimate: sphere of influence over v_inf.
    double nextBurnAt(const World& w) const;
    // The burns still to come, in order (the current one first while burning): the nav computer's plan,
    // shown as gates on the HUD. Estimates beyond the next burn are refined as the flight goes on.
    std::vector<Gate> gates(const World& w) const;   // the next gate (one element), or none
    Gate nextGate(const World& w) const;
    double tripDvRemaining(const World& w) const;      // the next burn plus estimates of those after it, m/s
    Phase phase() const { return phase_; }
    bool active() const { return phase_ == Phase::Wait || phase_ == Phase::Depart || phase_ == Phase::Coast || phase_ == Phase::Arrive; }
    bool burning() const { return burning_; }
    double toGain() const { return toGain_; }   // m/s still to gain on the current leg
    int target() const { return target_; }
    double altitude() const { return alt_; }
    const Transfer& plan() const { return plan_; }
    void setPrefs(const TripPrefs& p) { prefs_ = p; }   // for the next engage
    const TripPrefs& prefs() const { return prefs_; }
    double arrivalTime() const { return tArrive_; }
    const std::string& status() const { return status_; }
    static const char* phaseName(Phase p);

private:
    bool steer(const World& w, Controls& c);
    bool controlImpl(const World& w, Controls& c);
    bool transferControl(const World& w, Controls& c);
    Vec3 aimAt(const World& w) const;   // where the transfer aims, relative to Jupiter at arrival
    double departWait(const World& w) const;   // s until the parking orbit brings us to the efficient departure point
    // The cheapest departure point along our predicted path (sampled over the next orbit, or two hours if we're
    // not in one): each sample priced as its departure burn plus the arrival burn that follows.
    struct DepartPick { bool ok = false; double tCentre = 0, dv = 0, dvArrive = 0, tof = 0; Vec3 pos, vel, dir; };
    void pickDeparture(const World& w);
    DepartPick pick_;
    double nextPick_ = -1;
    double nextRefine_ = -1;     // the departure burn re-solved from its ignition point (full gravity), in its last 2 minutes
    double idleBurn_ = 0;        // s "burning" with no thrust (flight director: the pilot didn't burn)
    double lastControl_ = -1;
    bool advisory_ = false;
    bool repickFree_ = true;     // the next pick may move freely (our path changed); else it holds while near-best
    bool arriveControl(const World& w, Controls& c);
    Phase phase_ = Phase::Off;
    int target_ = -1;
    double alt_ = 300e3;
    Transfer plan_;
    TripPrefs prefs_;
    double tArrive_ = 0;
    bool burning_ = false;
    double nextSolve_ = -1;
    Vec3 vg0_, v0_, gBall_;      // at the last Lambert solve: velocity to gain, our velocity, coasting acceleration
    double tSolved_ = 0;
    Vec3 aimB_;                  // arriving at a moon: aim this far beside it (the B-plane offset), so we pass at the orbit's height, prograde
    Vec3 aimOff_;                // aim-point shift that makes the two-body solution right in the full model
    double nextAim_ = -1;
    double toGain_ = 0;
    Vec3 cue_;
    Vec3 holdDir_;               // (unused: superseded by frozen burns)
    bool frozen_ = false;        // a burn under way, fixed at ignition
    Vec3 frozenDir_;
    double frozenDv_ = 0, frozenApplied_ = 0;
    double cooldown_ = -1;       // after a burn, the next one waits at least a minute (shown as a COAST gate)
    Vec3 pendingDir_;            // that next burn, while it waits
    double pendingDv_ = 0;
    // What the burn is called ("departure", "capture", ...): set by the stage asking for thrust, kept for a burn
    // under way and for one waiting out the cooldown, so every gate has a name
    const char* burnName_ = "burn";
    const char* frozenName_ = "burn";
    const char* pendingName_ = "burn";
    Vec3 orientDir_;             // turning onto the next gate before its ignition
    double nextOrient_ = -1;
    bool holding_ = false;
    bool shot_ = false;          // the departure velocity has been found
    bool fallback_ = false;      // already escaping and the full solution won't converge: steering by two-body
    bool descentDone_ = false;
    enum : int { kManNone, kManRetro, kManDescent, kManTrim, kManCirc };
    int man_ = kManNone;         // the arrival manoeuvre now burning   // arrival: the descent burn is done (no re-trims out in the tide)
    double nextShoot_ = -1;
    std::string status_ = "off";
};

} // namespace nav
} // namespace sj
