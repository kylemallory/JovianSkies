#include "core/Scenarios.h"

#include "core/Bodies.h"
#include "core/Constants.h"
#include "core/Qualify.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace sj::scenario {

namespace {

#if defined(__GNUC__) || defined(__clang__)
std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));   // checks the arguments (GCC, Clang)
#endif
std::string fmt(const char* f, ...) {
    char buf[512];
    va_list a;
    va_start(a, f);
    std::vsnprintf(buf, sizeof buf, f, a);
    va_end(a);
    return buf;
}

void ioOrbit(World& w, double alt = 300e3) {
    const double r = env::kRIo + alt;
    w.ship.reset({0, 0, r}, {std::sqrt(env::kMuIo / r), 0, 0}, Quat{});
}

// Skip the wait for a departure: coast with the autopilot flying, at time warp's long steps, until the burn is `lead`
// seconds off (or 12 h have passed). The scenario's clock and propellant start after this.
void fastForward(World& w, nav::Autopilot& ap, double lead) {
    const bool fast = w.coastFast;
    w.coastFast = true;
    const double t0 = w.time;
    while (w.time - t0 < 12 * 3600 && !ap.burning()) {
        const double ign = ap.nextBurnAt(w);
        if (ign >= 0 && ign - w.time < lead) break;
        Controls c;
        c.podTarget = w.ship.qPod;
        ap.control(w, c);
        w.step(10.0 / 240, c);   // the step 1000x warp takes while coasting
    }
    w.coastFast = fast;
}

bool inOrbit(const World::OrbitInfo& o, int body, double alt, double tol) {
    return o.body == body && std::fabs(o.periAlt - alt) < tol && std::fabs(o.apoAlt - alt) < tol;
}

// Io (300 km orbit) to a 100,000 km orbit around Jupiter. No window to wait for. Also checks the gates: the departure
// countdown holds steady while coasting to it, and the insertion gate, first shown after departure, is right to 40 min.
class IoToJupiter : public Scenario {
public:
    const char* id() const override { return "io-jupiter"; }
    const char* description() const override { return "Io 300 km orbit to a 100,000 km orbit around Jupiter (about 13 game-hours)."; }
    double maxSeconds() const override { return 20 * 3600; }
    bool setup(World& w, nav::Autopilot& ap, std::string& why) override {
        ioOrbit(w);
        ap.engage(w, kJupiter, 100000e3);
        if (ap.phase() != nav::Autopilot::Phase::Wait || !ap.plan().ok) { why = ap.status(); return false; }
        return true;
    }
    void observe(const World& w, const nav::Autopilot& ap) override {
        if (insertionActual_ < 0 && ap.phase() == nav::Autopilot::Phase::Arrive && ap.burning()) insertionActual_ = w.time;
        if (w.time < nextLook_) return;   // once a game-second
        nextLook_ = w.time + 1;
        const bool before = ap.phase() == nav::Autopilot::Phase::Wait || ap.phase() == nav::Autopilot::Phase::Depart;
        if (!before && insertionPlanned_ >= 0) return;   // nothing left to watch: skip the gate solve
        const nav::Gate g = ap.nextGate(w);
        if (!g.burnNow && g.name == "departure") {
            if (lastIgn_ > 0 && std::fabs(g.tIgnite - lastIgn_) > 30) ++jumps_;
            lastIgn_ = g.tIgnite;
        }
        if (insertionPlanned_ < 0 && (g.name == "orbit insertion" || g.name == "retro-burn into orbit")) insertionPlanned_ = g.tIgnite;
    }
    Result judge(const World& w, const nav::Autopilot& ap) const override {
        const World::OrbitInfo o = w.orbitAbout(w.ship.pos, w.ship.vel);
        const double used = startProp - w.ship.prop, tol = 0.02 * (env::kRJupiter + 100000e3) + 50e3;
        const double insErr = insertionActual_ >= 0 && insertionPlanned_ >= 0 ? (insertionActual_ - insertionPlanned_) / 60 : 1e9;
        Result r;
        r.pass = w.self.alive && ap.phase() == nav::Autopilot::Phase::Done && inOrbit(o, kJupiter, 100000e3, tol) && used < 4500 &&
                 std::fabs(insErr) < 40 && jumps_ <= 2;
        r.summary = fmt("%s after %.1f h using %.0f kg (limit 4500); orbit %.0f x %.0f km (want 100000 +- %.0f); insertion burn %.1f min "
                        "from its first gate (limit 40); departure countdown jumps %d (limit 2)",
                        ap.status().c_str(), (w.time - startTime) / 3600, used, o.periAlt / 1e3, o.apoAlt / 1e3, tol / 1e3, insErr, jumps_);
        return r;
    }
private:
    double insertionPlanned_ = -1, insertionActual_ = -1, lastIgn_ = -1, nextLook_ = 0;
    int jumps_ = 0;
};

// Io to Europa, departure only: skip ahead to 5 minutes before the departure burn, fly it and the corrections until
// clear of Io, then predict the coast: it must pass inside Europa's sphere of influence.
class EuropaDeparture : public Scenario {
public:
    const char* id() const override { return "europa-departure"; }
    const char* description() const override { return "Io to Europa: the departure burn and escape from Io (starts 5 minutes before the burn)."; }
    double maxSeconds() const override { return 6 * 3600; }
    bool setup(World& w, nav::Autopilot& ap, std::string& why) override {
        ioOrbit(w);
        plan_ = nav::planTransfer(w, kEuropa, w.time, 300e3, 300e3);
        if (!plan_.ok) { why = "no transfer to Europa found"; return false; }
        w.time = plan_.tDepart - 600;   // skip most of the wait
        ioOrbit(w);
        ap.engage(w, kEuropa, 300e3, &plan_);
        if (ap.phase() != nav::Autopilot::Phase::Wait) { why = ap.status(); return false; }
        fastForward(w, ap, 300);
        return true;
    }
    bool finished(const World& w, const nav::Autopilot& ap) const override {
        return Scenario::finished(w, ap) ||
               (ap.phase() == nav::Autopilot::Phase::Coast && !ap.burning() && norm(w.ship.pos) > 3.2 * soiRadius(kIo));
    }
    Result judge(const World& w, const nav::Autopilot& ap) const override {
        const nav::Prediction pr = nav::predict(w, w.ship.pos, w.ship.vel, w.time, ap.arrivalTime() - w.time + 3 * 3600, 400, kEuropa);
        const double used = startProp - w.ship.prop;
        Result r;
        r.pass = w.self.alive && ap.phase() == nav::Autopilot::Phase::Coast && (pr.hitBody < 0 || pr.hitBody == kEuropa) &&
                 pr.closestTarget < soiRadius(kEuropa) && used < 2500;
        r.summary = fmt("%s after %.0f min using %.0f kg (limit 2500); predicted closest approach to Europa %.0f km (must be inside "
                        "its sphere of influence, %.0f km)",
                        nav::Autopilot::phaseName(ap.phase()), (w.time - startTime) / 60, used, pr.closestTarget / 1000, soiRadius(kEuropa) / 1000);
        return r;
    }
private:
    nav::Transfer plan_;
};

// Arrival at Europa from inside its sphere of influence: settle into a 300 km orbit.
class EuropaArrival : public Scenario {
public:
    EuropaArrival(bool headOn) : headOn_(headOn) {}
    const char* id() const override { return headOn_ ? "europa-headon" : "europa-arrival"; }
    const char* description() const override {
        return headOn_ ? "Straight at Europa's centre at 1.85 km/s from 9,600 km: trim sideways, then into a 300 km orbit."
                       : "Drifting 8,000 km from Europa: into a 300 km orbit.";
    }
    double maxSeconds() const override { return 10 * 3600; }
    bool setup(World& w, nav::Autopilot& ap, std::string& why) override {
        const Vec3 e = w.bodyPos(kEuropa), out = normalized(e - w.jupiterPos());
        if (headOn_) {
            // Radial thrust can't move periapsis here; the trim must go sideways and be sized sanely (it once froze a
            // 10 km/s "trim" and emptied the tank)
            const Vec3 side = normalized(cross(Vec3{0, 1, 0}, out));
            w.ship.reset(e + side * 9600e3, w.bodyVel(kEuropa) - side * 1850, Quat{});
        } else {
            w.ship.reset(e + normalized(out + Vec3{0, 0.2, 0.5}) * 8000e3, w.bodyVel(kEuropa) + Vec3{400, -100, 900}, Quat{});
        }
        ap.engage(w, kEuropa, 300e3);
        if (ap.phase() != nav::Autopilot::Phase::Arrive) { why = ap.status(); return false; }
        firstTrim_ = ap.nextGate(w).dv;
        return true;
    }
    // Each burn's last 25 s: the drive axis already on it (under the autopilot the gate calls OFF COURSE from 30 s out).
    // Not in the first 40 s: a burn due at once (the head-on trim) can't have been turned onto.
    void observe(const World& w, const nav::Autopilot& ap) override {
        if (w.time < nextLook_) return;
        if (nextLook_ < 0) firstLook_ = w.time;
        nextLook_ = w.time + 1;
        if (w.time - firstLook_ < 40) return;
        const double tb = ap.nextBurnAt(w);
        if (tb < 0 || tb - w.time > 70) return;   // the gate solve only near a burn
        const nav::Gate g = ap.nextGate(w);
        const double ign = g.tIgnite - w.time;
        if (g.burnNow || norm(g.dir) < 0.5 || ign > 25 || ign < 0) return;
        worstLineup_ = std::max(worstLineup_, std::acos(std::clamp(dot(w.ship.bodyForward(), g.dir), -1.0, 1.0)) / kDeg);
    }
    Result judge(const World& w, const nav::Autopilot& ap) const override {
        const World::OrbitInfo o = w.orbitAbout(w.ship.pos, w.ship.vel);
        const double used = startProp - w.ship.prop, limit = headOn_ ? 2500 : 1500;
        Result r;
        r.pass = w.self.alive && ap.phase() == nav::Autopilot::Phase::Done && o.body == kEuropa && o.periAlt > 250e3 && o.apoAlt < 350e3 &&
                 used < limit && (!headOn_ || (firstTrim_ > 100 && firstTrim_ < 1500)) && worstLineup_ < 5;
        r.summary = fmt("%s after %.0f min using %.0f kg (limit %.0f); orbit %.0f x %.0f km (want 250-350)%s; lined up %.1f deg off at worst in burns' last 25 s (want < 5)",
                        ap.status().c_str(), (w.time - startTime) / 60, used, limit, o.periAlt / 1000, o.apoAlt / 1000,
                        headOn_ ? fmt("; first trim %.0f m/s (want 100-1500)", firstTrim_).c_str() : "", worstLineup_);
        return r;
    }
private:
    bool headOn_;
    double firstTrim_ = 0;
    double nextLook_ = -1, firstLook_ = 0, worstLineup_ = 0;
};

} // namespace

std::vector<std::string> ids() { return {"europa-departure", "europa-arrival", "europa-headon", "io-jupiter", "qualify"}; }

std::unique_ptr<Scenario> make(const std::string& id) {
    if (id == "qualify") return makeQualify("");
    if (id.rfind("qualify:", 0) == 0) return makeQualify(id.substr(8));
    if (id == "io-jupiter") return std::make_unique<IoToJupiter>();
    if (id == "europa-departure") return std::make_unique<EuropaDeparture>();
    if (id == "europa-arrival") return std::make_unique<EuropaArrival>(false);
    if (id == "europa-headon") return std::make_unique<EuropaArrival>(true);
    return nullptr;
}

void freshWorld(World& w) {
    w.dronesEnabled = false;
    w.reset();
}

Result runHeadless(Scenario& s, World& w, void (*progress)(const World&, const nav::Autopilot&)) {
    freshWorld(w);
    w.coastFast = true;   // what time warp uses: settled, coasting ships skip the thruster solver (exact while coasting)
    nav::Autopilot ap;
    std::string why;
    if (!s.setup(w, ap, why)) return {false, "couldn't start: " + why, {}};
    s.startTime = w.time;
    s.startProp = w.ship.prop;
    double nextReport = w.time + 600;
    while (!s.finished(w, ap) && w.time - s.startTime < s.maxSeconds()) {
        Controls c;
        c.podTarget = w.ship.qPod;   // (the autopilot locks the pod to the drive axis)
        if (!s.pilot(w, c)) ap.control(w, c);
        w.step(1.0 / 240, c);
        s.observe(w, ap);
        if (progress && w.time >= nextReport) { progress(w, ap); nextReport = w.time + 600; }
    }
    Result r = s.judge(w, ap);
    if (w.time - s.startTime >= s.maxSeconds()) { r.pass = false; r.summary = "ran out of time: " + r.summary; }
    return r;
}

} // namespace sj::scenario
