#pragma once
// Flight scenarios: autopilot trips with a start, an end and a verdict.
//
// The same scenario runs two ways:
//   - in the game, on screen (`jovian-skies --scenario <id>` or the `scenario.run` command), at the game's own steps
//     and time warp, so a person can watch it;
//   - headless (runHeadless), at a fixed 240 Hz, for machines without a display (sj_core_tests flight tier).
// Each scenario places the ship and engages the autopilot; the runner steps the world with the autopilot flying (it locks
// the pod to the drive axis), calls observe() after each step, and stops at finished() or maxSeconds(); judge() gives the
// verdict and the numbers.

#include "core/Navigation.h"
#include "core/World.h"

#include <memory>
#include <string>
#include <vector>

namespace sj::scenario {

struct Result {
    bool pass = false;
    std::string summary;              // one line: what happened, with the numbers behind the verdict
    std::vector<std::string> lines;   // optional detail (a report card), logged after the summary
};

class Scenario {
public:
    virtual ~Scenario() = default;
    virtual const char* id() const = 0;
    virtual const char* description() const = 0;
    virtual double maxSeconds() const = 0;   // game time before it counts as a failure
    // Place the ship (the world is fresh, with drones off) and engage the autopilot. False, with why, if it can't start.
    virtual bool setup(World& w, nav::Autopilot& ap, std::string& why) = 0;
    virtual void observe(const World&, const nav::Autopilot&) {}   // after every step
    // A scenario that flies the ship itself (the qualification course) fills the controls and returns true; otherwise
    // the autopilot flies.
    virtual bool pilot(const World&, Controls&) { return false; }
    virtual bool finished(const World& w, const nav::Autopilot& ap) const { return !w.self.alive || !ap.active(); }
    virtual Result judge(const World& w, const nav::Autopilot& ap) const = 0;

    double startTime = 0, startProp = 0;   // set by the runner after setup
};

std::vector<std::string> ids();
// Null if there's no such scenario. "qualify:<hull>" flies the qualification course in that hull ("qualify": the current one).
std::unique_ptr<Scenario> make(const std::string& id);

// The fresh world a scenario starts from: no drones.
void freshWorld(World& w);

// Runs a scenario at a fixed 240 Hz with no display. `progress` (optional) is called about every 10 game-minutes.
Result runHeadless(Scenario& s, World& w, void (*progress)(const World&, const nav::Autopilot&) = nullptr);

} // namespace sj::scenario
