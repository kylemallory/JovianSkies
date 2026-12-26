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
bool shoot(const World& w, const Vec3& p, Vec3& v, double tArrive, int target, const Vec3& aimJov) {
    // aimJov: the point to reach, relative to Jupiter at tArrive (a moon's centre, or a point on a Jupiter orbit)
    const double tLeft = tArrive - w.time;
    const int skip = target == kJupiter ? -1 : target;   // a moon's own pull is left out (we aim at its centre)
    auto end = [&](const Vec3& vv, int& hit) {
        const Prediction pr = predict(w, p, vv, w.time, tLeft, 2, -1, skip);
        hit = pr.hitBody;
        return pr.points.back() - w.bodyPosAt(kJupiter, pr.times.back()) - aimJov;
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
    if (to < kJupiter || to >= kBodyCount || from == to) return best;
    if (to == kJupiter) {
        // Down to an orbit around Jupiter: a near-Hohmann descent to a point 175 degrees on (the transfer
        // plane is undefined at exactly 180), departing now - Jupiter is the centre, so there's no window.
        const double muJ0 = kBodyInfo[kJupiter].mu, rT = kBodyInfo[kJupiter].radius + arriveAlt;
        const Vec3 r1 = from == kJupiter ? w.ship.pos - w.bodyPos(kJupiter) : jov(w, from, tNow + 60);
        const Vec3 v0 = from == kJupiter ? w.ship.vel - w.bodyVel(kJupiter) : jovV(w, from, tNow + 60);
        const Vec3 u1 = normalized(Vec3{r1.x, 0, r1.z});
        const double a175 = 175 * kDeg;
        const Vec3 aim = Vec3{u1.x * std::cos(a175) + u1.z * std::sin(a175), 0, -u1.x * std::sin(a175) + u1.z * std::cos(a175)} * rT;
        const double th = hohmannTof(norm(r1), rT);
        for (double f : {0.85, 0.9, 0.95, 1.0, 1.05}) {
            const Lambert l = lambert(r1, aim, th * f, muJ0);
            if (!l.ok) continue;
            Transfer t;
            t.ok = true; t.from = from; t.to = to;
            t.tDepart = tNow + 60; t.tof = th * f;
            t.aimJov = aim; t.aimFixed = true;
            t.vInfDepart = norm(l.v1 - v0);
            const Vec3 vCirc = normalized(cross(Vec3{0, 1, 0}, aim)) * std::sqrt(muJ0 / rT);
            t.vInfArrive = norm(l.v2 - vCirc);
            t.dvDepart = from == kJupiter ? t.vInfDepart : circularDv(t.vInfDepart, kBodyInfo[from].mu, kBodyInfo[from].radius + parkAlt);
            t.dvArrive = t.vInfArrive;
            if (!best.ok || t.dv() < best.dv()) best = t;
        }
        return best;
    }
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

std::vector<Gate> Autopilot::gates(const World& w) const {
    std::vector<Gate> out;
    if (!active()) return out;
    const Ship& s = w.ship;
    const double aMax = std::min(40.0, s.maxAccel() * 0.95);   // the autopilot's burns: main drive, capped at 40 m/s^2
    auto duration = [&](double dv) { return dv / std::max(aMax, 0.5) + 2.0; };   // plus the gentle finish
    auto gate = [&](const char* name, double tCentre, double dv, const Vec3& pos, const Vec3& dir, bool centred) {
        Gate g;
        g.name = name; g.dv = dv; g.pos = pos; g.dir = norm(dir) > 0 ? normalized(dir) : Vec3{};
        const double d = duration(dv);
        g.tIgnite = centred ? tCentre - d / 2 : tCentre;
        g.tCutoff = g.tIgnite + d;
        out.push_back(g);
    };
    // Under way now
    if (burning_ && norm(cue_) > 0) {
        Gate g;
        g.name = status_; g.dv = toGain_; g.pos = s.pos; g.dir = cue_; g.burning = true;
        g.tIgnite = w.time; g.tCutoff = w.time + duration(toGain_);
        out.push_back(g);
    }
    const double muJ = kBodyInfo[kJupiter].mu;
    if (phase_ == Phase::Wait || phase_ == Phase::Depart || phase_ == Phase::Coast) {
        // The transfer: departure (if still to come), then the capture at the far end
        const Vec3 r1 = plan_.from == kJupiter ? s.pos - w.bodyPos(kJupiter) : jov(w, plan_.from, plan_.tDepart);
        const Lambert l = lambert(r1, aimAt(w), plan_.tof, muJ);
        if (phase_ != Phase::Coast && !burning_ && l.ok) {
            const Vec3 vFrom = plan_.from == kJupiter ? s.vel - w.bodyVel(kJupiter) : jovV(w, plan_.from, plan_.tDepart);
            const Vec3 where = plan_.from == kJupiter ? s.pos : w.bodyPosAt(plan_.from, plan_.tDepart);
            const double tIgn = phase_ == Phase::Depart ? w.time + departWait(w) : std::max(w.time, plan_.tDepart);
            gate("departure", tIgn, plan_.dvDepart, where, l.v1 - vFrom, false);
        }
        if (l.ok) {
            const Vec3 vTarget = target_ == kJupiter ? normalized(cross(Vec3{0, 1, 0}, aimAt(w))) * std::sqrt(muJ / norm(aimAt(w)))
                                                     : jovV(w, target_, tArrive_);
            const Vec3 where = aimAt(w) + w.bodyPosAt(kJupiter, tArrive_);
            gate(target_ == kJupiter ? "orbit insertion" : "capture", tArrive_, plan_.dvArrive, where, vTarget - l.v2, true);
        }
        return out;
    }
    if (phase_ != Phase::Arrive) return out;
    // Arriving: a periapsis trim if periapsis is off (on entering the quiet zone), then the retro-burn at periapsis
    const BodyInfo& B = kBodyInfo[target_];
    const Vec3 bp = w.bodyPos(target_), d = s.pos - bp, u = s.vel - w.bodyVel(target_);
    const double mu = B.mu, r = norm(d), rO = B.radius + alt_;
    const Vec3 h = cross(d, u), ev = cross(u, h) / mu - d / r;
    const double e = norm(ev), p = norm2(h) / mu, rp = p / (1 + e);
    const double a = 1 / (2 / r - norm2(u) / mu);
    const double tNext = nextBurnAt(w);
    if (!burning_ && std::fabs(rp - rO) > 0.025 * rO && tNext > w.time + 1) {
        // the trim: its direction is (roughly) radial, along periapsis's gradient; shown as such
        const double dvTrim = std::fabs(std::sqrt(mu * (2 / r - 2 / (rp + std::max(r, rp)))) - std::sqrt(mu * (2 / r - 2 / (rO + std::max(r, rO)))));
        gate("periapsis trim", tNext, dvTrim, s.pos + s.vel * (tNext - w.time), rp > rO ? -d / r : d / r, false);
    }
    // The retro-burn at periapsis (after the trim, periapsis sits at rO)
    const double rPeri = std::fabs(rp - rO) > 0.025 * rO ? rO : rp;
    const double aAfter = a > 0 ? (rPeri + a * (1 + e)) / 2 : a;
    const double vPeri = std::sqrt(mu * (2 / rPeri - 1 / aAfter)), vCirc = std::sqrt(mu / rPeri);
    if (e > 0.02 && (!burning_ || man_ != kManCirc)) {
        double tPeri = w.time;
        if (a > 0) {
            const double E = std::atan2(dot(d, u) / std::sqrt(mu * a), 1 - r / a), M = E - e * std::sin(E);
            tPeri += (M < 0 ? -M : 2 * kPi - M) / std::sqrt(mu / (a * a * a));
        } else if (dot(d, u) < 0) {
            const double F = std::asinh(dot(d, u) / (e * std::sqrt(-mu * a))), M = e * std::sinh(F) - F;
            tPeri -= M / std::sqrt(mu / (-a * a * a));
        }
        const Vec3 eh = normalized(ev), along = normalized(cross(normalized(h), eh));
        gate("retro-burn into orbit", tPeri, std::fabs(vPeri - vCirc), bp + eh * rPeri, -along, true);
    }
    return out;
}

double Autopilot::departWait(const World& w) const {
    // Time until our parking orbit carries us to where the departure burn is efficient: our velocity about
    // the moon lined up with the escape direction (v_inf), less half the burn.
    if (plan_.from == kJupiter || burning_) return 0;
    const int m = plan_.from;
    const Vec3 r1 = jov(w, m, w.time), vm = jovV(w, m, w.time);
    const Lambert l = lambert(r1, aimAt(w), std::max(60.0, tArrive_ - w.time), kBodyInfo[kJupiter].mu);
    if (!l.ok) return 0;
    const Vec3 d = w.ship.pos - w.bodyPos(m), u = w.ship.vel - w.bodyVel(m);
    const Vec3 hh = normalized(cross(d, u));
    Vec3 want = l.v1 - vm;
    want = want - hh * dot(want, hh);                 // into our orbit's plane
    if (norm(want) < 1e-6) return 0;
    const Vec3 uh = normalized(u), wh = normalized(want);
    double ang = std::atan2(dot(cross(uh, wh), hh), dot(uh, wh));   // how far our velocity must still turn
    if (ang < 0) ang += 2 * kPi;
    const double n = norm(cross(d, u)) / norm2(d);   // our angular rate about the moon
    const double halfBurn = 0.5 * plan_.dvDepart / std::max(1.0, std::min(40.0, w.ship.maxAccel() * 0.95));
    double t = ang / n - halfBurn;
    if (t < 0) t += 2 * kPi / n;
    return t;
}

Vec3 Autopilot::aimAt(const World& w) const {
    return plan_.aimFixed ? plan_.aimJov : jov(w, target_, tArrive_);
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
    descentDone_ = false;
    nextShoot_ = -1;
    nextSolve_ = -1;
    nextAim_ = -1;
    aimOff_ = {};
    if (target < kJupiter || target >= kBodyCount) { phase_ = Phase::Failed; status_ = "no such body"; return; }
    if (w.dominantBody(w.ship.pos) == target) { phase_ = Phase::Arrive; status_ = "arriving"; return; }
    plan_ = given && given->ok && given->to == target && given->tDepart + given->tof > w.time ? *given
                                                                                            : planTransfer(w, target, w.time, std::max(0.0, w.orbitAbout(w.ship.pos, w.ship.vel).altitude), altitude);
    if (!plan_.ok) { phase_ = Phase::Failed; status_ = "no transfer found"; return; }
    tArrive_ = plan_.tDepart + plan_.tof;
    phase_ = Phase::Wait;
    status_ = phaseName(phase_);
}

bool Autopilot::control(const World& w, Controls& c) {
    bool r = controlImpl(w, c);
    // Turn onto the next burn ahead of its ignition (no thrust yet): the burn then starts on time
    if (r && !c.useWorldThrust && w.time >= nextOrient_) {
        nextOrient_ = w.time + 2.0;
        const std::vector<Gate> g = gates(w);
        orientDir_ = {};
        if (!g.empty() && !g[0].burning && g[0].tIgnite - w.time < 90 && norm(g[0].dir) > 0) orientDir_ = g[0].dir;
    }
    if (r && !c.useWorldThrust && norm(orientDir_) > 0) {
        c.useWorldThrust = true;
        c.thrustWorld = orientDir_;
        c.maxAccel = 0;   // align only
        cue_ = {};
        return r;
    }
    // Hold the burn direction steady: chasing small swings in the guidance (which grow as the remaining
    // delta-v shrinks) slews the whole ship back and forth on RCS. Re-point only past 15 degrees; with
    // little left to gain, finish rather than swing round.
    if (r && c.useWorldThrust && norm(c.thrustWorld) > 0) {
        const Vec3 want = normalized(c.thrustWorld);
        if (!holding_ || (dot(want, holdDir_) < std::cos(15 * kDeg) && toGain_ > 5)) { holdDir_ = want; holding_ = true; }
        const double along = dot(c.thrustWorld, holdDir_);
        if (along <= 0.3 * norm(c.thrustWorld)) { c.useWorldThrust = false; c.thrustWorld = {}; }
        else { c.thrustWorld = holdDir_ * along; c.maxAccel = std::min(c.maxAccel, std::max(0.2, along * 0.5)); }
    } else {
        holding_ = false;
    }
    cue_ = r && c.useWorldThrust && norm(c.thrustWorld) > 0 ? normalized(c.thrustWorld) : Vec3{};
    if (!r || !c.useWorldThrust) toGain_ = phase_ == Phase::Wait ? plan_.dvDepart : burning_ ? toGain_ : 0;
    return r;
}

double Autopilot::nextBurnAt(const World& w) const {
    switch (phase_) {
    case Phase::Wait: return plan_.tDepart;
    case Phase::Depart: return w.time + (shot_ || burning_ ? 0.0 : departWait(w));
    case Phase::Arrive: {   // burning now, or the next periapsis (where the retro-burn happens)
        if (burning_) return w.time;
        const Vec3 d = w.ship.pos - w.bodyPos(target_), u = w.ship.vel - w.bodyVel(target_);
        const double mu = kBodyInfo[target_].mu, r = norm(d), rv = dot(d, u);
        const double a = 1 / (2 / r - norm2(u) / mu);
        const double e = norm(cross(u, cross(d, u)) / mu - d / r);
        if (e < 0.02) return w.time;
        if (a > 0) {
            const double E = std::atan2(rv / std::sqrt(mu * a), 1 - r / a), M = E - e * std::sin(E);
            const double n = std::sqrt(mu / (a * a * a));
            double tPeri = (M < 0 ? -M : 2 * kPi - M) / n;
            // A periapsis trim comes first if periapsis is off: it fires as we descend into the quiet zone
            // (half the sphere of influence), where Jupiter's tide no longer swings it about
            const double rO = kBodyInfo[target_].radius + alt_, rQ = 0.5 * soiRadius(target_);
            const Vec3 h = cross(d, u);
            const double rp = norm2(h) / mu / (1 + e);
            if (std::fabs(rp - rO) > 0.025 * rO && r > rQ && a * (1 - e) < rQ) {
                const double cosE = std::clamp((1 - rQ / a) / e, -1.0, 1.0);
                const double Eq = -std::acos(cosE), Mq = Eq - e * std::sin(Eq);   // inbound: E in (-pi, 0)
                double dt = (Mq - M) / n;
                if (dt < 0) dt += 2 * kPi / n;
                if (dt < tPeri) tPeri = dt;
            }
            return w.time + tPeri;
        }
        if (rv >= 0) return w.time;   // past periapsis on an escape path: brake now
        const double F = std::asinh(rv / (e * std::sqrt(-mu * a))), M = e * std::sinh(F) - F;
        return w.time - M / std::sqrt(mu / (-a * a * a));
    }
    case Phase::Coast: return tArrive_ - soiRadius(target_) / std::max(plan_.vInfArrive, 300.0);
    default: return -1;
    }
}

bool Autopilot::controlImpl(const World& w, Controls& c) {
    if (!active()) return false;
    if (!w.self.alive) { phase_ = Phase::Failed; status_ = "ship lost"; return false; }
    c.radiatorsDeployed = true;   // long burns need to shed their heat
    c.rcsAssist = false;          // planned burns on the main drive alone: RCS costs 10x the propellant per m/s
    c.bodyRateMax = 0.3;          // turn onto burns unhurried (a half turn in ~10 s): turning propellant scales with the rate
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
    // Hand over to the arrival logic: inside a moon's sphere of influence; for Jupiter, once clear of the
    // departure moon (from there it is periapsis, coast, circularise like any arrival)
    const bool clearOfDeparture = plan_.from == kJupiter || norm(s.pos - w.bodyPos(plan_.from)) > 3 * soiRadius(plan_.from);
    if ((target_ != kJupiter && w.dominantBody(s.pos) == target_) || (target_ == kJupiter && clearOfDeparture && phase_ == Phase::Coast) ||
        tLeft < 0.04 * plan_.tof) {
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
    const Vec3 rt = aimAt(w);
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
            const double wait = departWait(w);
            nextShoot_ = w.time + std::max(30.0, wait > 120 ? wait - 60 : 30.0);   // look again as the right point comes round
            const Vec3 out = dom != kJupiter ? normalized(s.pos - w.bodyPos(dom)) : Vec3{};
            if (!shoot(w, s.pos, vw, tArrive_, target_, aimAt(w))) { status_ = "departure: looking for a solution"; return true; }
            // Don't start a burn that points into the moon below, or from a poor point in the parking orbit
            // (the required delta-v swings with our position in it): wait for the orbit to bring us round
            if (dom != kJupiter && (dot(normalized(vw - s.vel), out) < -0.25 || norm(vw - s.vel) > 1.3 * plan_.dvDepart + 50)) {
                status_ = "departure: waiting for the right point in orbit";
                return true;
            }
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
            if (!shoot(w, s.pos, vw, tArrive_, target_, aimAt(w))) return false;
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
    // Real manoeuvres: (1) move periapsis to the orbit's radius, burning along the direction that
    // changes it fastest per m/s; (2) coast down to periapsis; (3) circularise there.
    const Ship& s = w.ship;
    const BodyInfo& B = kBodyInfo[target_];
    const Vec3 d = s.pos - w.bodyPos(target_), u = s.vel - w.bodyVel(target_);
    const double r = norm(d), rO = B.radius + alt_, mu = B.mu;
    auto periR = [mu](const Vec3& rr, const Vec3& vv) {   // two-body periapsis radius
        const Vec3 h = cross(rr, vv);
        const double p = norm2(h) / mu;
        const double e = norm(cross(vv, h) / mu - rr / norm(rr));
        return p / (1 + e);
    };
    const double rp = periR(d, u);
    const Vec3 dh = d / r;
    const double vr = dot(u, dh);
    char buf[96];
    // Which manoeuvre is burning: one can't inherit another's burn (a trim on the way down must not
    // read as an unfinished descent burn and turn into one)
    const bool bDescent = burning_ && man_ == kManDescent, bTrim = burning_ && man_ == kManTrim;
    Vec3 want{};
    double dvNeed = 0;
    // At periapsis (or just past it, climbing out), not merely close to the orbit's radius
    // At (or just past) a periapsis that is where we want the orbit. (A circular orbit is "at periapsis"
    // everywhere, so the periapsis must also be near the target height, or the guidance flips between
    // circularising here and descending, swinging the whole ship round on RCS each time.)
    const bool periOnTarget = std::fabs(rp - rO) < 0.1 * rO;
    const bool nearPeri = (periOnTarget && r < 1.05 * rp && vr > -0.05 * norm(u)) || (vr >= 0 && r < 2.0 * rO && rp < 1.5 * rO);
    // Leaving on an escape path (or an orbit reaching out of the sphere of influence): retro-burn into
    // a circular orbit right here first, then lower it
    const double eps = norm2(u) / 2 - mu / r;
    const double ecc = norm(cross(u, cross(d, u)) / mu - dh);
    const bool escaping = eps >= 0 || (-mu / (2 * eps)) * (1 + ecc) > 0.8 * soiRadius(target_);   // apoapsis out where Jupiter would take us
    // Capture point: climbing out, or (bound but reaching out where Jupiter takes it) at apoapsis, which on
    // a near-circular orbit is anywhere
    const bool atApoNow = eps < 0 && (ecc < 0.05 || r > 0.97 * (-mu / (2 * eps)) * (1 + ecc));
    if ((escaping && (vr >= 0 || atApoNow) && !nearPeri && (!descentDone_ || eps >= 0)) || (burning_ && man_ == kManRetro)) {
        // Capture burn: kill the outward speed and make this point apoapsis, with periapsis at the orbit's
        // radius (a bound orbit that is merely bound can still reach out where Jupiter takes it)
        Vec3 along = u - dh * vr;
        along = norm(along) > 1 ? normalized(along) : normalized(cross(Vec3{0, 1, 0}, dh));
        const Vec3 err = along * std::sqrt(2 * mu * rO / (r * (r + rO))) - u;
        toGain_ = norm(err);
        burning_ = toGain_ > (burning_ && man_ == kManRetro ? 0.5 : 2.0);
        if (burning_) { man_ = kManRetro; descentDone_ = true; }
        std::snprintf(buf, sizeof buf, "arriving: capture burn (periapsis to %.0f km)", alt_ / 1000);
        status_ = burning_ ? buf : "arriving: coasting to periapsis";
        if (burning_) {
            c.useWorldThrust = true;
            c.thrustWorld = err;
            c.maxAccel = std::clamp(toGain_ * 0.5, 0.2, 40.0);
        }
        return true;
    }
    // (1a) Bound: a Hohmann descent. Near apoapsis (at once for a near-circular orbit), set our speed so
    // this point is apoapsis and periapsis sits at the orbit's radius.
    // Out near the edge of the sphere of influence Jupiter's tide swings periapsis by more than the trim
    // threshold within minutes, so after the descent burn don't chase it until we're well inside.
    const bool tideQuiet = r < 0.5 * soiRadius(target_);
    if (!escaping && !nearPeri && (!descentDone_ || tideQuiet || bDescent) && std::fabs(rp - rO) > (bDescent ? 0.01 : 0.025) * rO) {
        const double a = -mu / (2 * eps), apo = a * (1 + ecc);
        const bool atApo = ecc < 0.05 || r > 0.97 * apo;
        // Not at apoapsis: well inside, trim on the way (below); out in the tide, wait for apoapsis
        if (!atApo && !bDescent && !tideQuiet) { status_ = "arriving: coasting to apoapsis for the descent burn"; toGain_ = 0; return true; }
        if (!atApo && !bDescent) goto trim;
        Vec3 along = u - dh * vr;
        along = norm(along) > 1 ? normalized(along) : normalized(cross(Vec3{0, 1, 0}, dh));
        const Vec3 err = along * std::sqrt(2 * mu * rO / (r * (r + rO))) - u;
        toGain_ = norm(err);
        burning_ = bDescent ? toGain_ > 0.5 : toGain_ > 2.0;
        if (burning_) { descentDone_ = true; man_ = kManDescent; }   // once started, out here it's one burn (however it ends)
        std::snprintf(buf, sizeof buf, "arriving: descent burn (periapsis to %.0f km)", alt_ / 1000);
        status_ = burning_ ? buf : "arriving: coasting to periapsis";
        if (burning_) {
            c.useWorldThrust = true;
            c.thrustWorld = err;
            c.maxAccel = std::clamp(toGain_ * 0.5, 0.2, 40.0);
        }
        return true;
    }
trim:
    // Out in the tide only a genuinely hyperbolic approach gets trimmed; a bound orbit's periapsis is
    // swung back and forth by Jupiter and left alone until we're well inside
    if (!nearPeri && (eps >= 0 || tideQuiet || bTrim) && std::fabs(rp - rO) > (bTrim ? 0.01 : 0.025) * rO) {
        // (1b) Incoming on a hyperbola: trim periapsis along the direction that moves it fastest per m/s
        Vec3 g{};
        const double dv = 0.5;
        for (int k = 0; k < 3; ++k) {
            Vec3 e{}; (k == 0 ? e.x : k == 1 ? e.y : e.z) = dv;
            (k == 0 ? g.x : k == 1 ? g.y : g.z) = (periR(d, u + e) - periR(d, u - e)) / (2 * dv);
        }
        const double gn = norm(g);
        if (gn < 1e-9) return true;
        dvNeed = std::fabs(rp - rO) / gn;
        want = g / gn * (rp < rO ? 1.0 : -1.0);
        burning_ = bTrim ? dvNeed > 0.3 : dvNeed > 2.0; if (burning_) man_ = kManTrim;
        std::snprintf(buf, sizeof buf, "arriving: setting periapsis to %.0f km", alt_ / 1000);
        status_ = burning_ ? buf : "arriving: coasting to periapsis";
        toGain_ = dvNeed;
        if (burning_) {
            c.useWorldThrust = true;
            c.thrustWorld = want;
            c.maxAccel = std::clamp(dvNeed * 0.2, 0.2, 5.0);   // gently: the direction changes as we burn
        }
        return true;
    }
    if (!nearPeri) { burning_ = false; status_ = "arriving: coasting to periapsis"; toGain_ = 0; return true; }
    // (3) Circularise: circular speed along our motion, with a gentle pull toward the orbit's radius
    Vec3 along = u - dh * vr;
    along = norm(along) > 1 ? normalized(along) : normalized(cross(Vec3{0, 1, 0}, dh));
    // Circular at this height (no radial push toward the target height: a radial velocity is itself
    // eccentricity). If this height is off, the descent/trim logic above makes a Hohmann adjustment.
    const Vec3 uWant = along * std::sqrt(mu / r);
    const Vec3 err = uWant - u;
    const double e = norm(err);
    // Done when the orbit itself is right (periapsis and apoapsis both near the radius), not merely our
    // current height and speed
    const double ra = ecc < 1 ? (-mu / (2 * eps)) * (1 + ecc) : 1e30;
    if (std::fabs(rp - rO) < 0.02 * rO && std::fabs(ra - rO) < 0.02 * rO && e < 3) {
        phase_ = Phase::Done;
        burning_ = false;
        toGain_ = 0;
        std::snprintf(buf, sizeof buf, "in orbit %.0f km above %s", alt_ / 1000, B.name);
        status_ = buf;
        return false;
    }
    burning_ = e > (burning_ && man_ == kManCirc ? 0.5 : 2.0); if (burning_) man_ = kManCirc;
    toGain_ = e;
    status_ = burning_ ? "arriving: retro-burn to circularise" : "arriving: settling";
    if (burning_) {
        c.useWorldThrust = true;
        c.thrustWorld = err;
        c.maxAccel = std::clamp(e * 0.5, 0.2, 40.0);
    }
    return true;
}

} // namespace sj::nav
