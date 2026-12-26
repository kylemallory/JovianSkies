#include "core/Navigation.h"

#include "core/Bodies.h"
#include "core/Constants.h"
#include "core/World.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sj::nav {

namespace {

// Stumpff functions, with series near zero (the closed forms cancel badly there)
double stumpC(double z) {
    if (std::fabs(z) < 1e-3) return 0.5 - z / 24 + z * z / 720;
    if (z > 0) return (1 - std::cos(std::sqrt(z))) / z;
    return (std::cosh(std::sqrt(-z)) - 1) / -z;
}
double stumpS(double z) {
    if (std::fabs(z) < 1e-3) return 1.0 / 6 - z / 120 + z * z / 5040;
    if (z > 0) { const double s = std::sqrt(z); return (s - std::sin(s)) / (s * s * s); }
    const double s = std::sqrt(-z);
    return (std::sinh(s) - s) / (s * s * s);
}

double circularDv(double vInf, double mu, double r) { return std::sqrt(vInf * vInf + 2 * mu / r) - std::sqrt(mu / r); }

Vec3 jov(const World& w, int b, double t) { return w.bodyPosAt(b, t) - w.bodyPosAt(kJupiter, t); }
Vec3 jovV(const World& w, int b, double t) { return w.bodyVelAt(b, t) - w.bodyVelAt(kJupiter, t); }

// Differential corrector: the world-frame velocity at p (now) that reaches the target body's centre at
// tArrive in the full gravity model (the target's own pull left out). Newton iterations on the miss,
// with the Jacobian from finite differences. Returns false if it doesn't converge.
bool shoot(const World& w, const Vec3& p, Vec3& v, double tArrive, int target) {
    const double tLeft = tArrive - w.time;
    const Vec3 rt = w.bodyPosAt(target, tArrive);
    auto end = [&](const Vec3& vv, int& hit) {
        const Prediction pr = predict(w, p, vv, w.time, tLeft, 2, -1, target);
        hit = pr.hitBody;
        return pr.points.back() - (rt - w.bodyPosAt(kJupiter, tArrive) + w.bodyPosAt(kJupiter, pr.times.back()));
    };
    for (int it = 0; it < 12; ++it) {
        int hit = -1;
        const Vec3 miss = end(v, hit);
        if (hit >= 0) {   // fell back or struck something: more speed away from whatever we're near
            const int b = w.dominantBody(p);
            const Vec3 rel = v - w.bodyVel(b);
            v = w.bodyVel(b) + rel * 1.1;
            continue;
        }
        if (norm(miss) < 2e3) return true;
        const double d = 0.5;
        Vec3 col[3];
        for (int k = 0; k < 3; ++k) {
            Vec3 e{}; (k == 0 ? e.x : k == 1 ? e.y : e.z) = d;
            int h2 = -1;
            col[k] = (end(v + e, h2) - miss) / d;
            if (h2 >= 0) return false;
        }
        // Solve [col0 col1 col2] dv = -miss (Cramer's rule)
        const double det = dot(col[0], cross(col[1], col[2]));
        if (std::fabs(det) < 1e-30) return false;
        const Vec3 b = -miss;
        Vec3 dv{dot(b, cross(col[1], col[2])) / det, dot(col[0], cross(b, col[2])) / det, dot(col[0], cross(col[1], b)) / det};
        if (norm(dv) > 500) dv = normalized(dv) * 500.0;
        v += dv;
    }
    return false;
}

double hohmannTof(double r1, double r2) { const double a = (r1 + r2) / 2; return kPi * std::sqrt(a * a * a / kBodyInfo[kJupiter].mu); }

} // namespace

Lambert lambert(const Vec3& r1, const Vec3& r2, double tof, double mu, bool prograde) {
    // Universal-variable formulation (Curtis, Algorithm 5.2), solved by bisection on z: robust for
    // every zero-revolution transfer.
    Lambert out;
    const double n1 = norm(r1), n2 = norm(r2);
    if (tof <= 0 || n1 <= 0 || n2 <= 0) return out;
    const double cosT = std::clamp(dot(r1, r2) / (n1 * n2), -1.0, 1.0);
    double theta = std::acos(cosT);
    const double cy = cross(r1, r2).y;
    if ((prograde && cy < 0) || (!prograde && cy >= 0)) theta = 2 * kPi - theta;
    if (std::fabs(std::sin(theta)) < 1e-4) return out;   // 0 or 180 degrees: the transfer plane is undefined
    const double A = std::sin(theta) * std::sqrt(n1 * n2 / (1 - std::cos(theta)));
    auto y = [&](double z) { return n1 + n2 + A * (z * stumpS(z) - 1) / std::sqrt(stumpC(z)); };
    auto F = [&](double z) {
        const double yz = y(z);
        if (yz < 0) return -1e30;
        return std::pow(yz / stumpC(z), 1.5) * stumpS(z) + A * std::sqrt(yz) - std::sqrt(mu) * tof;
    };
    double lo = -4 * kPi * kPi * 4, hi = 4 * kPi * kPi - 1e-9;
    // y(z) must be positive at the lower bound
    for (int i = 0; i < 200 && y(lo) < 0; ++i) lo = lo * 0.5 + hi * 0.5 * 0.02;
    if (F(lo) > 0 || F(hi) < 0) return out;
    for (int i = 0; i < 200; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (F(mid) < 0) lo = mid; else hi = mid;
        if (hi - lo < 1e-12) break;
    }
    const double z = 0.5 * (lo + hi), yz = y(z);
    const double f = 1 - yz / n1, g = A * std::sqrt(yz / mu), gd = 1 - yz / n2;
    if (std::fabs(g) < 1e-12) return out;
    out.v1 = (r2 - r1 * f) / g;
    out.v2 = (r2 * gd - r1) / g;
    out.ok = std::isfinite(out.v1.x) && std::isfinite(out.v2.x);
    return out;
}

Transfer planTransfer(const World& w, int to, double tNow, double parkAlt, double arriveAlt) {
    Transfer best;
    const int from = w.dominantBody(w.ship.pos);
    best.from = from;
    best.to = to;
    if (to <= kJupiter || to >= kBodyCount || from == to) return best;
    const double muJ = kBodyInfo[kJupiter].mu;
    const BodyInfo &A = kBodyInfo[from], &B = kBodyInfo[to];
    const double rArr = B.radius + arriveAlt;
    auto evaluate = [&](double tDep, double tof, Transfer& t) {
        Vec3 r1, v0;
        if (from == kJupiter) { r1 = w.ship.pos - w.bodyPos(kJupiter); v0 = w.ship.vel - w.bodyVel(kJupiter); }
        else { r1 = jov(w, from, tDep); v0 = jovV(w, from, tDep); }
        const Lambert l = lambert(r1, jov(w, to, tDep + tof), tof, muJ);
        if (!l.ok) return false;
        t.ok = true;
        t.from = from; t.to = to;
        t.tDepart = tDep;
        t.tof = tof;
        t.vInfDepart = norm(l.v1 - v0);
        t.vInfArrive = norm(l.v2 - jovV(w, to, tDep + tof));
        t.dvDepart = from == kJupiter ? t.vInfDepart : circularDv(t.vInfDepart, A.mu, A.radius + parkAlt);
        t.dvArrive = circularDv(t.vInfArrive, B.mu, rArr);
        return true;
    };
    const double r1 = from == kJupiter ? norm(w.ship.pos - w.bodyPos(kJupiter)) : A.orbitRadius;
    const double th = hohmannTof(r1, B.orbitRadius);
    const double fracs[] = {0.6, 0.7, 0.8, 0.9, 0.97, 1.05, 1.15, 1.3};
    if (from == kJupiter) {
        for (double f : fracs) {
            Transfer t;
            if (evaluate(tNow, th * f, t) && (!best.ok || t.dv() < best.dv())) best = t;
        }
        return best;
    }
    // Over one synodic period (plus a little), coarse then fine
    const double nA = 2 * kPi / (360.0 / A.rateDegDay * 86400), nB = 2 * kPi / (360.0 / B.rateDegDay * 86400);
    const double syn = 2 * kPi / std::fabs(nA - nB);
    const double t0 = tNow + 60, step = syn / 300;
    for (double tDep = t0; tDep < t0 + syn * 1.05; tDep += step)
        for (double f : fracs) {
            Transfer t;
            if (evaluate(tDep, th * f, t) && (!best.ok || t.dv() < best.dv())) best = t;
        }
    if (!best.ok) return best;
    const Transfer coarse = best;
    for (double tDep = std::max(t0, coarse.tDepart - step); tDep < coarse.tDepart + step; tDep += step / 20)
        for (double f = coarse.tof / th - 0.06; f < coarse.tof / th + 0.06; f += 0.01) {
            Transfer t;
            if (evaluate(tDep, th * f, t) && t.dv() < best.dv()) best = t;
        }
    return best;
}

Prediction predict(const World& w, Vec3 p, Vec3 v, double t0, double duration, int maxPoints, int targetBody, int skipBody) {
    Prediction out;
    const double every = duration / std::max(1, maxPoints - 1);
    double t = t0, nextOut = t0;
    Vec3 a = w.gravityAt(p, t, skipBody);
    for (int guard = 0; guard < 400000 && t < t0 + duration; ++guard) {
        if (t >= nextOut) { out.points.push_back(p); out.times.push_back(t); nextOut += every; }
        // Step from the shortest dynamical time scale among the bodies near us
        double tau = 1e9;
        for (int b = 0; b < kBodyCount; ++b) {
            const double d = norm(p - w.bodyPosAt(b, t));
            if (b == skipBody) continue;
            if (d < kBodyInfo[b].radius) { out.hitBody = b; return out; }
            tau = std::min(tau, std::sqrt(d * d * d / kBodyInfo[b].mu));
            if (b == targetBody && d < out.closestTarget) { out.closestTarget = d; out.closestTime = t; }
        }
        const double dt = std::min(std::clamp(tau * 0.01, 0.05, 600.0), t0 + duration - t + 1e-9);   // end exactly on time
        // Velocity Verlet (kick-drift-kick)
        v += a * (dt / 2);
        p += v * dt;
        t += dt;
        a = w.gravityAt(p, t, skipBody);
        v += a * (dt / 2);
    }
    out.points.push_back(p);
    out.times.push_back(t);
    return out;
}

const char* Autopilot::phaseName(Phase p) {
    switch (p) {
    case Phase::Off: return "off";
    case Phase::Wait: return "waiting for the window";
    case Phase::Depart: return "departure burn";
    case Phase::Coast: return "coasting";
    case Phase::Arrive: return "arriving";
    case Phase::Done: return "in orbit";
    case Phase::Failed: return "failed";
    }
    return "";
}

void Autopilot::engage(const World& w, int target, double altitude, const Transfer* given) {
    target_ = target;
    alt_ = altitude;
    burning_ = false;
    shot_ = false;
    nextShoot_ = -1;
    nextSolve_ = -1;
    nextAim_ = -1;
    aimOff_ = {};
    if (target <= kJupiter || target >= kBodyCount) { phase_ = Phase::Failed; status_ = "no such moon"; return; }
    if (w.dominantBody(w.ship.pos) == target) { phase_ = Phase::Arrive; status_ = "arriving"; return; }
    plan_ = given && given->ok && given->to == target && given->tDepart + given->tof > w.time ? *given
                                                                                            : planTransfer(w, target, w.time, std::max(0.0, w.orbitAbout(w.ship.pos, w.ship.vel).altitude), altitude);
    if (!plan_.ok) { phase_ = Phase::Failed; status_ = "no transfer found"; return; }
    tArrive_ = plan_.tDepart + plan_.tof;
    phase_ = Phase::Wait;
    status_ = phaseName(phase_);
}

bool Autopilot::control(const World& w, Controls& c) {
    if (!active()) return false;
    if (!w.self.alive) { phase_ = Phase::Failed; status_ = "ship lost"; return false; }
    c.radiatorsDeployed = true;   // long burns need to shed their heat
    c.thrustCmd = {};
    c.useWorldThrust = false;
    // Never fly into the ground: climb if we're low and descending
    const int b = w.dominantBody(w.ship.pos);
    const double hag = w.heightAboveGround(w.ship.pos);
    const Vec3 up = normalized(w.ship.pos - w.bodyPos(b));
    if (b != kJupiter && hag < 15e3 && dot(w.ship.vel - w.bodyVel(b), up) < 5) {
        c.useWorldThrust = true;
        c.thrustWorld = up;
        c.maxAccel = 30;
        burning_ = true;
        return true;
    }
    if (phase_ == Phase::Wait) {
        burning_ = false;
        if (w.time >= plan_.tDepart) { phase_ = Phase::Depart; status_ = phaseName(phase_); nextSolve_ = -1; }
        else return true;
    }
    if (phase_ == Phase::Depart || phase_ == Phase::Coast) return transferControl(w, c);
    return arriveControl(w, c);
}

bool Autopilot::transferControl(const World& w, Controls& c) {
    const Ship& s = w.ship;
    const double tLeft = tArrive_ - w.time;
    if (w.dominantBody(s.pos) == target_ || tLeft < 0.04 * plan_.tof) {
        phase_ = Phase::Arrive;
        status_ = phaseName(phase_);
        burning_ = false;
        return arriveControl(w, c);
    }
    // Velocity needed (about Jupiter) to reach where the target will be at arrival. Re-solved often
    // while burning, rarely while coasting; in between, gravity changes both alike.
    const double muJ = kBodyInfo[kJupiter].mu;
    const Vec3 r = s.pos - w.bodyPos(kJupiter), v = s.vel - w.bodyVel(kJupiter);
    // Leaving the departure moon: its pull is already in the plan (the aim point below was found by
    // flying the whole path through the full gravity model), so don't fight it with corrections.
    const int dep = plan_.from;
    const bool leaving = phase_ == Phase::Coast && dep != kJupiter && norm(s.pos - w.bodyPos(dep)) < 3 * soiRadius(dep);
    if (leaving) { burning_ = false; status_ = "coasting"; toGain_ = 0; return true; }
    // Fly the required velocity through the full gravity model (Io keeps tugging long after we leave
    // its sphere of influence; the other moons too) and move the aim point by the miss. Converged before
    // the departure burn, and again on every correction once clear of the departure moon.
    const Vec3 rt = jov(w, target_, tArrive_);
    if (w.time >= nextAim_ && phase_ == Phase::Coast) {
        for (int it = 0; it < 8; ++it) {
            const Lambert l = lambert(r, rt + aimOff_, tLeft, muJ);
            if (!l.ok) break;
            const Prediction pr = predict(w, s.pos, l.v1 + w.bodyVel(kJupiter), w.time, tLeft, 2, -1, target_);
            if (pr.hitBody >= 0) break;
            const Vec3 miss = pr.points.back() - w.bodyPosAt(kJupiter, pr.times.back()) - rt;
            aimOff_ -= miss;
            if (norm(miss) < 5e3) break;
        }
        nextAim_ = w.time + 900.0;
        nextSolve_ = -1;
    }
    if (w.time >= nextSolve_ && !(phase_ == Phase::Depart && shot_)) {   // (the departure burn steers by its own full-model solution)
        const Lambert l = lambert(r, rt + aimOff_, tLeft, muJ);
        if (!l.ok) { burning_ = false; return true; }
        vg0_ = l.v1 - v;
        v0_ = v;
        tSolved_ = w.time;
        // Our coasting acceleration relative to Jupiter (gravity in Io's frame, less Jupiter's own)
        const Vec3 aJ = (w.bodyVelAt(kJupiter, w.time + 1) - w.bodyVelAt(kJupiter, w.time - 1)) * 0.5;
        gBall_ = w.gravity(s.pos) - aJ;
        nextSolve_ = w.time + (burning_ || phase_ == Phase::Depart ? 0.25 : 30.0);
    }
    // Between solves, coasting changes the needed velocity and ours alike: only thrust shrinks the gap
    const Vec3 vg = vg0_ - (v - v0_ - gBall_ * (w.time - tSolved_));
    const double need = norm(vg);
    toGain_ = need;
    const int dom = w.dominantBody(s.pos);
    if (phase_ == Phase::Depart) {
        if (!burning_ && w.time >= nextShoot_) {
            // Patched-conic first guess (v_inf plus escape speed, along v_inf), refined in the full model
            Vec3 vw = vg0_ + v0_ + w.bodyVel(kJupiter);
            if (dom != kJupiter) {
                const Vec3 vinf = vw - w.bodyVel(dom);
                const double rr = norm(s.pos - w.bodyPos(dom));
                vw = w.bodyVel(dom) + normalized(vinf) * std::sqrt(norm2(vinf) + 2 * kBodyInfo[dom].mu / rr);
            }
            nextShoot_ = w.time + 60;
            const Vec3 out = dom != kJupiter ? normalized(s.pos - w.bodyPos(dom)) : Vec3{};
            if (!shoot(w, s.pos, vw, tArrive_, target_)) { status_ = "departure: looking for a solution"; return true; }
            // Don't start a burn that points into the moon below: wait for the orbit to bring us round
            if (dom != kJupiter && dot(normalized(vw - s.vel), out) < -0.25) { status_ = "departure: waiting for the right point in orbit"; return true; }
            vg0_ = vw - s.vel;
            v0_ = v;
            tSolved_ = w.time;
            const Vec3 aJ = (w.bodyVelAt(kJupiter, w.time + 1) - w.bodyVelAt(kJupiter, w.time - 1)) * 0.5;
            gBall_ = w.gravity(s.pos) - aJ;
            burning_ = true;
            shot_ = true;
            status_ = "departure burn";
        }
        if (!shot_) return true;
        // Steer to the shot velocity: between solutions it drifts under gravity as ours does. Re-solved
        // from where we are every few seconds (a long burn deep in a moon's well drifts off any single
        // solution), and once more before calling the burn done.
        auto reshoot = [&](const Vec3& vgNow) {
            Vec3 vw = s.vel + vgNow;
            if (!shoot(w, s.pos, vw, tArrive_, target_)) return false;
            vg0_ = vw - s.vel;
            v0_ = v;
            tSolved_ = w.time;
            const Vec3 aJ = (w.bodyVelAt(kJupiter, w.time + 1) - w.bodyVelAt(kJupiter, w.time - 1)) * 0.5;
            gBall_ = w.gravity(s.pos) - aJ;
            return true;
        };
        Vec3 vgS = vg0_ - (v - v0_ - gBall_ * (w.time - tSolved_));
        if (w.time >= nextShoot_ || norm(vgS) <= 1.0) {
            nextShoot_ = w.time + 5;
            if (reshoot(vgS)) vgS = vg0_;
        }
        const double needS = norm(vgS);
        toGain_ = needS;
        burning_ = needS > 1.0;
        if (!burning_) { phase_ = Phase::Coast; status_ = phaseName(phase_); nextSolve_ = -1; nextAim_ = -1; return true; }
        c.useWorldThrust = true;
        c.thrustWorld = vgS;
        c.maxAccel = std::clamp(needS * 0.8, 0.2, 40.0);
        return true;
    }
    if (false) {
        burning_ = need > 1.0;
        if (!burning_) { phase_ = Phase::Coast; status_ = phaseName(phase_); nextSolve_ = -1; nextAim_ = -1; return true; }
        status_ = "departure burn";
    } else {
        if (!burning_ && need > 5.0) { burning_ = true; nextSolve_ = -1; }
        else if (burning_ && need < 0.5) { burning_ = false; nextSolve_ = -1; nextAim_ = w.time + 900; }
        status_ = burning_ ? "course correction" : "coasting";
    }
    if (burning_) {
        c.useWorldThrust = true;
        c.thrustWorld = vg;
        c.maxAccel = std::clamp(need * 0.8, 0.2, 40.0);
    }
    return true;
}

bool Autopilot::arriveControl(const World& w, Controls& c) {
    // Approach: fall toward the moon at a speed we can still brake from, killing sideways motion, then
    // pick up circular speed as we reach the orbit's radius.
    const Ship& s = w.ship;
    const BodyInfo& B = kBodyInfo[target_];
    const Vec3 d = s.pos - w.bodyPos(target_), u = s.vel - w.bodyVel(target_);
    const double r = norm(d), rO = B.radius + alt_;
    const Vec3 dh = d / r;
    Vec3 th = cross(Vec3{0, 1, 0}, dh);
    th = norm(th) > 0.1 ? normalized(th) : normalized(cross(Vec3{1, 0, 0}, dh));
    const double aBrake = 4.0;   // m/s^2 of braking margin
    const double off = r - rO;
    const double vr = -std::copysign(std::min(5000.0, std::sqrt(2 * aBrake * std::fabs(off))), off);
    auto smooth = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); };
    const double vc = std::sqrt(B.mu / r);
    const Vec3 uWant = dh * vr + th * (vc * smooth(4 * rO, 1.3 * rO, r));
    const Vec3 err = uWant - u;
    const double e = norm(err);
    if (std::fabs(off) < 0.02 * rO && e < 3) {
        phase_ = Phase::Done;
        burning_ = false;
        char buf[96];
        std::snprintf(buf, sizeof buf, "in orbit %.0f km above %s", alt_ / 1000, B.name);
        status_ = buf;
        return false;
    }
    burning_ = e > (burning_ ? 0.5 : 2.0);
    status_ = "arriving";
    if (burning_) {
        c.useWorldThrust = true;
        c.thrustWorld = err;
        c.maxAccel = std::clamp(e * 0.5, 0.2, 40.0);
    }
    return true;
}

} // namespace sj::nav
