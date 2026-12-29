#include "core/Qualify.h"

#include "core/Constants.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <vector>

namespace sj::scenario {

namespace {

#if defined(__GNUC__) || defined(__clang__)
std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
#endif
std::string fmt(const char* f, ...) {
    char buf[512];
    va_list a;
    va_start(a, f);
    std::vsnprintf(buf, sizeof buf, f, a);
    va_end(a);
    return buf;
}

double angleDeg(const Vec3& a, const Vec3& b) { return std::acos(std::clamp(dot(normalized(a), normalized(b)), -1.0, 1.0)) / kDeg; }

Quat lookAlong(const Vec3& fwd, const Vec3& upHint) {
    const Vec3 Z = normalized(fwd);
    Vec3 X = cross(upHint, Z);
    if (norm(X) < 1e-6) X = cross(Vec3{1, 0, 0}, Z);
    X = normalized(X);
    return Quat::fromBasis(X, cross(Z, X), Z);
}

enum class Leg { Settle, Drive, Stop, Yaw, Pitch, Roll, RcsX, RcsY, Stop2, Aim, Weapons, Station, Done };

const char* legName(Leg l) {
    switch (l) {
    case Leg::Settle: return "settle";
    case Leg::Drive: return "main drive";
    case Leg::Stop: return "stop";
    case Leg::Yaw: return "yaw 90";
    case Leg::Pitch: return "pitch 90";
    case Leg::Roll: return "roll 180";
    case Leg::RcsX: return "RCS lateral";
    case Leg::RcsY: return "RCS vertical";
    case Leg::Stop2: return "stop again";
    case Leg::Aim: return "aim tracking";
    case Leg::Weapons: return "weapons";
    case Leg::Station: return "station arrival";
    case Leg::Done: return "done";
    }
    return "?";
}

constexpr double kDriveTime = 5, kRcsTime = 3, kAimTime = 6, kAimRange = 2000, kAimRate = 8 * kDeg;
constexpr double kRcsZone = 30;   // m: the station arrival's last stretch, on RCS alone

class Qualify : public Scenario {
public:
    explicit Qualify(std::string hull) : hull_(std::move(hull)) { id_ = hull_.empty() ? "qualify" : "qualify:" + hull_; }
    const char* id() const override { return id_.c_str(); }
    const char* description() const override {
        return "Qualification course: drive, stop, turns, RCS, aim tracking, weapons and a station arrival, about a minute";
    }
    double maxSeconds() const override { return 120; }

    bool setup(World& w, nav::Autopilot&, std::string& why) override {
        if (!hull_.empty()) {
            const ShipSpec* s = findShipSpec(hull_);
            if (!s) { why = "no ship \"" + hull_ + "\" (ship.hull lists them)"; return false; }
            w.hull = s;
            w.ship.setSpec(*s);
        }
        const double r = env::kRIo + 500e3;   // high enough that nothing here comes near the ground
        w.ship.reset({0, 0, r}, {std::sqrt(env::kMuIo / r), 0, 0}, Quat{});
        refPos_ = w.ship.pos;
        refVel_ = w.ship.vel;
        lastT_ = w.time;
        startLeg(w, Leg::Settle);
        return true;
    }

    bool pilot(const World& w, Controls& c) override {
        const Ship& s = w.ship;
        c = Controls{};
        c.podTarget = aimHold_;
        c.radiatorsDeployed = true;
        const Vec3 v = s.vel - refVel_;
        switch (leg_) {
        case Leg::Settle:
        case Leg::Done:
            break;
        case Leg::Drive:
            followHull(s, c);
            world(c, dir_, 1e9, false);
            break;
        case Leg::Stop:
        case Leg::Stop2: {
            followHull(s, c);
            const double sp = norm(v);
            if (sp > 0.02) world(c, v * (-1.0 / sp), std::max(0.2, 2 * sp), true);
            break;
        }
        case Leg::Yaw:
        case Leg::Pitch:
            world(c, dir_, 0, false);   // turn the hull onto the direction, no thrust
            c.podTarget = lookAlong(dir_, s.q.rotate({0, 1, 0}));
            break;
        case Leg::Roll:
            c.podTarget = goal_;
            break;
        case Leg::RcsX:
        case Leg::RcsY:
            followHull(s, c);
            world(c, dir_, 30, true);
            c.bodyRateMax = 1e-4;   // the hull holds still, so only the RCS can push sideways
            break;
        case Leg::Aim:
            c.podTarget = lookAlong(aimPoint(w) - s.bodyOrigin(), aimUp_);   // 'up' fixed at the leg's start: no roll in the target
            break;
        case Leg::Weapons:
            c.fire = !s.spec->repeaters.muzzles.empty() && w.time - t0_ < 2.0;
            c.coilTrigger = w.time - t0_ > 2.2 && !s.spec->coilguns.muzzles.empty() ? 1 : 0;
            break;
        case Leg::Station: {
            // The trigger is a press count: the weapons leg's one press stays counted (back to 0 would be a second press,
            // and the hull would swing back onto the aim for another shot)
            c.coilTrigger = s.spec->coilguns.muzzles.empty() ? 0 : 1;
            followHull(s, c);
            const Vec3 err = target_ - (s.pos - refPos_);
            const double d = norm(err);
            // Drive in, then the last kRcsZone metres on RCS with the hull held still: a big hull can't flip for every
            // small correction (a 46 m corvette takes ~4 s), and chasing them with the drive becomes a limit cycle. The
            // profile is continuous: the drive phase plans to reach the zone at a speed the RCS can brake from.
            const double rA = rcsAccel(s);
            const double vZone = std::sqrt(2 * 0.6 * rA * kRcsZone);
            // Braking needs the hull turned round first, and it coasts meanwhile: plan for half a turn at its rate limit
            // (times 1.5 for the spin-up), so v*tTurn + (v^2 - vZone^2) / 2a = the distance to the zone
            const double a = 0.6 * stationA_, tTurn = 1.5 * 3.14159265358979 / std::max(s.spec->bodyRateMax, 1e-3);
            const double vDrive = -a * tTurn + std::sqrt(a * a * tTurn * tTurn + vZone * vZone + 2 * a * std::max(0.0, d - kRcsZone));
            const double vWant = d > kRcsZone ? std::min(stationA_ * 6, vDrive) : std::sqrt(2 * 0.6 * rA * d);
            const Vec3 dv = (d > 1e-3 ? err * (vWant / d) : Vec3{}) - v;
            const double n = norm(dv);
            if (d > kRcsZone) {
                if (n > 0.02) world(c, dv * (1.0 / n), std::min(stationA_, 1.5 * n), true);
            } else {
                c.bodyRateMax = 1e-4;   // the hull holds still: only the RCS pushes
                if (n > 0.02) world(c, dv * (1.0 / n), std::min(rA / 0.6 * 0.9, 1.5 * n), true);
            }
            break;
        }
        }
        return true;
    }

    void observe(const World& w, const nav::Autopilot&) override {
        const Ship& s = w.ship;
        // The reference point falls freely beside the ship
        const double dt = w.time - lastT_;
        lastT_ = w.time;
        if (dt > 0) { refVel_ += w.gravity(refPos_) * dt; refPos_ += refVel_ * dt; }
        peakHeat_ = std::max(peakHeat_, s.heat / s.spec->heatMax);
        const Vec3 v = s.vel - refVel_;
        double t = w.time - t0_;
        auto turnedTo = [&](double errDeg) { return errDeg < 1.0 && norm(s.w) < 1.0 * kDeg; };
        switch (leg_) {
        case Leg::Settle:
            if (t >= 1.0) startLeg(w, Leg::Drive);
            break;
        case Leg::Drive:
            if (t >= kDriveTime) {
                const double dv = norm(v - v0_), used = prop0_ - s.prop, mMid = m0_ - used / 2;
                const double aExp = std::min(s.spec->thrust(s.exhaustVel) / mMid, s.spec->g.xPos * env::kG0);
                const double aGot = dv / kDriveTime, propExp = m0_ * (1 - std::exp(-dv / s.exhaustVel));
                const bool ok = aGot > 0.9 * aExp && aGot < 1.03 * aExp && used < 1.1 * propExp && used > 0.95 * propExp;
                record(ok, fmt("%.1f g average (expected %.1f), %.0f m/s in %.0f s, %.0f kg (rocket equation %.0f)", aGot / env::kG0, aExp / env::kG0, dv,
                               kDriveTime, used, propExp));
                startLeg(w, Leg::Stop);
            }
            break;
        case Leg::Stop:
        case Leg::Stop2: {
            const double sp = norm(v);
            if (sp < 0.2) {
                record(true, fmt("to %.2f m/s in %.1f s, %.0f kg", sp, t, prop0_ - s.prop));
                startLeg(w, leg_ == Leg::Stop ? Leg::Yaw : Leg::Aim);
            } else if (t > 30) {
                record(false, fmt("still %.1f m/s after 30 s", sp));
                startLeg(w, leg_ == Leg::Stop ? Leg::Yaw : Leg::Aim);
            }
            break;
        }
        case Leg::Yaw:
        case Leg::Pitch: {
            const Vec3 f = s.bodyForward();
            const double err = angleDeg(f, dir_);
            // overshoot: how far past the goal the nose swings, along the turn
            const double progress = std::atan2(dot(cross(f0_, f), axis_), dot(f0_, f)) / kDeg;
            overshoot_ = std::max(overshoot_, progress - 90);
            if (turnedTo(err)) {
                record(true, fmt("%.1f s, overshoot %.1f deg, error %.2f deg", t, overshoot_, err));
                startLeg(w, leg_ == Leg::Yaw ? Leg::Pitch : Leg::Roll);
            } else if (t > 20) {
                record(false, fmt("not settled after 20 s (error %.1f deg)", err));
                startLeg(w, leg_ == Leg::Yaw ? Leg::Pitch : Leg::Roll);
            }
            break;
        }
        case Leg::Roll: {
            if (s.spec->control == ControlStyle::Turret) {   // a turret looks; rolling the view isn't its job
                record(true, "not applicable to a turret");
                startLeg(w, Leg::RcsX);
                break;
            }
            const Vec3 a = s.qPod.rotate({0, 1, 0}), b = goal_.rotate({0, 1, 0});
            const double err = angleDeg(a, b);
            if (err < 1.0) { if (settledAt_ < 0) settledAt_ = t; } else settledAt_ = -1;
            if (settledAt_ >= 0 && t - settledAt_ >= 0.5) {   // held within a degree for half a second
                t = settledAt_;
                record(true, fmt("%.1f s (%s), error %.2f deg", t, s.spec->control == ControlStyle::Gimbal ? "the pod" : "the hull", err));
                startLeg(w, Leg::RcsX);
            } else if (t > 20) {
                record(false, fmt("not settled after 20 s (error %.1f deg)", err));
                startLeg(w, Leg::RcsX);
            }
            break;
        }
        case Leg::RcsX:
        case Leg::RcsY:
            if (t >= kRcsTime) {
                const Vec3 dv = v - v0_;
                const double along = dot(dv, dir_) / kRcsTime, cross = norm(dv - dir_ * dot(dv, dir_)) / kRcsTime;
                // upper bound: every nozzle with a component along the push, at full force (ignores the torque balance)
                double fMax = 0;
                for (const Thruster& th : s.spec->rcs) fMax += std::max(0.0, dot(s.q.rotate(th.force), dir_)) * th.fmax;
                const double bound = fMax / s.mp.mass;
                const bool ok = along > 0.05 && cross < 0.3 * along + 0.02 && (prop0_ - s.prop) < 0.2 * s.spec->propMax;
                record(ok, fmt("%.2f m/s^2 (%.0f%% of the nozzles' %.2f), off-axis %.2f, %.1f kg, drive %s", along, bound > 0 ? 100 * along / bound : 0.0,
                               bound, cross, prop0_ - s.prop, driveLit_ ? "LIT (should stay off)" : "off"));
                startLeg(w, leg_ == Leg::RcsX ? Leg::RcsY : Leg::Stop2);
            } else if (s.tel.burning) driveLit_ = true;
            break;
        case Leg::Aim: {
            const double err = angleDeg(s.podForward(), aimPoint(w) - s.bodyOrigin());
            if (lockAt_ < 0 && err < 1.0) lockAt_ = t;   // on target: tracking is scored from here
            if (lockAt_ >= 0) { aimSq_ += err * err; ++aimN_; aimMax_ = std::max(aimMax_, err); }
            if (t >= kAimTime) {
                const double rms = aimN_ ? std::sqrt(aimSq_ / aimN_) : 99;
                const char* by = s.spec->control == ControlStyle::Gimbal ? "pod" : s.spec->control == ControlStyle::Fixed ? "hull" : "turret";
                // Coilguns fire within their alignment tolerance, so a hull carrying them must track inside it
                const double tol = s.spec->coilguns.muzzles.empty() || s.spec->coilguns.onPod || s.spec->control == ControlStyle::Gimbal
                                       ? 1.0 : s.spec->coilguns.align / kDeg;
                record(lockAt_ >= 0 && lockAt_ < 4 && rms < tol,
                       fmt("%s on a target crossing at %.0f deg/s, %.0f km, from 24 deg off: on target in %.1f s, then RMS %.2f deg, worst %.2f deg (limit %.1f)",
                           by, kAimRate / kDeg, kAimRange / 1000, lockAt_, rms, aimMax_, tol));
                startLeg(w, Leg::Weapons);
            }
            break;
        }
        case Leg::Weapons: {
            if (s.tel.inhibit && c0fire(w)) inhibited_ = true;
            int ammo = 0;
            for (int a : s.ammo) ammo += a;
            if (coilAt_ < 0 && ammo < ammo0_) coilAt_ = t - 2.2;
            const bool rep = !s.spec->repeaters.muzzles.empty(), coil = !s.spec->coilguns.muzzles.empty();
            const bool doneCoil = !coil || coilAt_ >= 0 || t > 2.2 + s.spec->coilguns.timeout + 1;
            if (t >= 2.2 && doneCoil) {
                std::string txt;
                bool ok = true;
                if (rep) {
                    const double want = s.spec->repeaters.rate * 2.0;
                    const double got = double(w.shotsFired - shots0_);
                    const bool r = std::fabs(got - want) <= std::max(2.0, 0.1 * want);
                    ok = ok && r;
                    txt += fmt("repeaters %.0f bolts in 2 s (rate %.0f/s)%s", got, s.spec->repeaters.rate, inhibited_ ? ", held by the own-hull inhibit" : "");
                }
                if (coil) {
                    ok = ok && coilAt_ >= 0;
                    txt += (txt.empty() ? "" : "; ") + (coilAt_ >= 0 ? fmt("coilgun fired %.2f s after the trigger", coilAt_) : std::string("coilgun did not fire"));
                }
                if (!rep && !coil) txt = "none fitted";
                record(ok, txt + fmt("; heat now %.0f%%", 100 * s.heat / s.spec->heatMax));
                startLeg(w, Leg::Station);
            }
            break;
        }
        case Leg::Station: {
            const double d = norm(target_ - (s.pos - refPos_)), sp = norm(v);
            if (d < 2.0 && sp < 0.2) {
                record(true, fmt("%.0f m in %.1f s, ending %.1f m off at %.2f m/s, %.0f kg", norm(target_), t, d, sp, prop0_ - s.prop));
                startLeg(w, Leg::Done);
            } else if (t > 45) {
                record(false, fmt("%.0f m: still %.1f m off at %.2f m/s after 45 s", norm(target_), d, sp));
                startLeg(w, Leg::Done);
            }
            break;
        }
        case Leg::Done:
            break;
        }
    }

    bool finished(const World& w, const nav::Autopilot&) const override { return leg_ == Leg::Done || !w.self.alive; }

    Result judge(const World& w, const nav::Autopilot&) const override {
        Result r;
        int passed = 0;
        for (const Line& l : lines_) {
            if (l.ok) ++passed;
            r.lines.push_back(fmt("%-16s %s  %s", l.leg, l.ok ? "PASS" : "FAIL", l.text.c_str()));
        }
        const bool heatOk = peakHeat_ < 1.0;
        r.lines.push_back(fmt("%-16s %s  peak %.0f%% of the heat sink", "thermal", heatOk ? "PASS" : "FAIL", 100 * peakHeat_));
        if (heatOk) ++passed;
        const int total = int(lines_.size()) + 1;
        const bool complete = leg_ == Leg::Done;
        r.pass = complete && passed == total;
        r.summary = fmt("%s: %d/%d legs passed%s, %.0f s, %.0f kg of propellant", w.ship.spec->name.c_str(), passed, total,
                        complete ? "" : fmt(" (stopped at %s)", legName(leg_)).c_str(), w.time - startTime, startProp - w.ship.prop);
        return r;
    }

private:
    struct Line { const char* leg; bool ok; std::string text; };

    // A gimballed pod faces along the hull while it burns (forward, the way the drives push), as a pilot would look, instead of
    // holding the course's start direction while the hull swings round. Only the direction: the pod keeps its own 'up', since
    // chasing the hull's roll through a flip is more than the gimbal can slew. Other styles keep the hold: their aim steers the hull.
    static void followHull(const Ship& s, Controls& c) {
        if (s.spec->control == ControlStyle::Gimbal) c.podTarget = lookAlong(s.bodyForward(), s.qPod.rotate({0, 1, 0}));
    }

    // What the RCS can surely give along any body axis, m/s^2: 60% of the weakest axis's upper bound (every nozzle with
    // a component along it, at full force; the torque balance takes some of it)
    static double rcsAccel(const Ship& s) {
        double weakest = 1e9;
        for (const Vec3& ax : {Vec3{1, 0, 0}, Vec3{-1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, -1, 0}, Vec3{0, 0, 1}, Vec3{0, 0, -1}}) {
            double f = 0;
            for (const Thruster& th : s.spec->rcs) f += std::max(0.0, dot(th.force, ax)) * th.fmax;
            weakest = std::min(weakest, f);
        }
        return std::max(0.05, 0.6 * weakest / s.mp.mass);
    }

    static void world(Controls& c, const Vec3& dir, double maxAccel, bool rcs) {
        c.useWorldThrust = true;
        c.thrustWorld = dir;
        c.maxAccel = maxAccel;
        c.rcsAssist = rcs;
    }

    Vec3 aimPoint(const World& w) const {   // sweeps across the view: from 24 degrees one side to 24 the other
        const double phi = -24 * kDeg + kAimRate * (w.time - t0_);
        return refPos_ + (aimFwd_ * std::cos(phi) + aimSide_ * std::sin(phi)) * kAimRange;
    }

    void record(bool ok, std::string text) { lines_.push_back({legName(leg_), ok, std::move(text)}); }

    void startLeg(const World& w, Leg l) {
        const Ship& s = w.ship;
        leg_ = l;
        t0_ = w.time;
        prop0_ = s.prop;
        m0_ = s.mp.mass;
        v0_ = s.vel - refVel_;
        aimHold_ = s.qPod;
        f0_ = s.bodyForward();
        overshoot_ = -1e9;
        settledAt_ = -1;
        driveLit_ = false;
        switch (l) {
        case Leg::Settle: aimHold_ = s.q; break;   // look where the hull points
        case Leg::Drive: dir_ = s.bodyForward(); aimHold_ = s.q; break;
        case Leg::Yaw: axis_ = s.q.rotate({0, 1, 0}); dir_ = Quat::fromAxisAngle(axis_, 90 * kDeg).rotate(f0_); break;
        case Leg::Pitch: axis_ = s.q.rotate({-1, 0, 0}); dir_ = Quat::fromAxisAngle(axis_, 90 * kDeg).rotate(f0_); break;
        case Leg::Roll: goal_ = s.qPod * Quat::fromAxisAngle({0, 0, 1}, 180 * kDeg); break;
        case Leg::RcsX: dir_ = s.q.rotate({1, 0, 0}); break;
        case Leg::RcsY: dir_ = s.q.rotate({0, 1, 0}); break;
        case Leg::Aim:
            aimFwd_ = s.podForward();
            aimUp_ = s.qPod.rotate({0, 1, 0});
            aimSide_ = normalized(cross(aimUp_, aimFwd_));
            aimSq_ = 0; aimN_ = 0; aimMax_ = 0; lockAt_ = -1;
            break;
        case Leg::Weapons:
            aimHold_ = s.q;   // straight ahead along the hull: a clear line of fire
            shots0_ = w.shotsFired;
            inhibited_ = false;
            coilAt_ = -1;
            ammo0_ = 0;
            for (int a : s.ammo) ammo0_ += a;
            break;
        case Leg::Station: {
            // A point off the nose and to the side, as far as half this ship's thrust (up to 2 g) covers in about 10 s
            stationA_ = 0.5 * std::min(s.maxAccel(), 2 * env::kG0);
            target_ = normalized(s.bodyForward() + s.q.rotate({1, 0, 0})) * (stationA_ * 25);
            target_ += (s.pos - refPos_);
            break;
        }
        default: break;
        }
    }

    std::string hull_, id_;
    Leg leg_ = Leg::Settle;
    double t0_ = 0, prop0_ = 0, m0_ = 0, lastT_ = 0, peakHeat_ = 0, overshoot_ = 0;
    Vec3 refPos_, refVel_, v0_, dir_, axis_, f0_, aimFwd_, aimSide_, aimUp_, target_;
    Quat aimHold_, goal_;
    bool driveLit_ = false;
    double aimSq_ = 0, aimMax_ = 0, coilAt_ = -1, stationA_ = 1, lockAt_ = -1;
    int aimN_ = 0, ammo0_ = 0;
    long long shots0_ = 0;
    bool inhibited_ = false;
    double settledAt_ = -1;
    bool c0fire(const World& w) const { return !w.ship.spec->repeaters.muzzles.empty() && w.time - t0_ < 2.0; }
    std::vector<Line> lines_;
};

} // namespace

std::unique_ptr<Scenario> makeQualify(const std::string& hull) { return std::make_unique<Qualify>(hull); }

} // namespace sj::scenario
