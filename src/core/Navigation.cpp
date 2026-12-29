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

// Delta-v to move periapsis to rO, sideways (along-track): the angular momentum it needs, from where we are.
// (A gradient estimate goes to zero on a head-on approach - radial thrust can't move periapsis there - and it
// asked a frozen trim for 10 km/s.)
double trimDv(const Vec3& d, const Vec3& u, double mu, double rO) {
    const double r = norm(d), v2 = norm2(u);
    const double hWant = rO * std::sqrt(std::max(0.0, v2 - 2 * mu / r + 2 * mu / rO));
    return std::fabs(hWant - norm(cross(d, u))) / r;
}

// Differential corrector: the world-frame velocity at p (now) that reaches the target body's centre at
// tArrive in the full gravity model (the target's own pull left out). Newton iterations on the miss,
// with the Jacobian from finite differences. Returns false if it doesn't converge.
bool shoot(const World& w, const Vec3& p, Vec3& v, double tArrive, int target, const Vec3& aimJov, double t0 = -1) {
    // aimJov: the point to reach, relative to Jupiter at tArrive (a moon's centre, or a point on a Jupiter orbit).
    // t0: when the ship is at p (default now: a later time solves a burn ahead of its ignition)
    if (t0 < 0) t0 = w.time;
    const double tLeft = tArrive - t0;
    const int skip = target == kJupiter ? -1 : target;   // a moon's own pull is left out (we aim at its centre)
    auto end = [&](const Vec3& vv, int& hit) {
        const Prediction pr = predict(w, p, vv, t0, tLeft, 2, -1, skip);
        hit = pr.hitBody;
        return pr.points.back() - w.bodyPosAt(kJupiter, pr.times.back()) - aimJov;
    };
    for (int it = 0; it < 12; ++it) {
        int hit = -1;
        const Vec3 miss = end(v, hit);
        if (hit >= 0) {   // fell back or struck something: more speed away from whatever we're near
            const int b = w.dominantBody(p);
            const Vec3 rel = v - w.bodyVelAt(b, t0);
            v = w.bodyVelAt(b, t0) + rel * 1.1;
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

double timeValue(TripMode m) { return m == TripMode::Timely ? 60 : m == TripMode::Balanced ? 10 : 0; }
const char* tripModeName(TripMode m) { return m == TripMode::Timely ? "timely" : m == TripMode::Balanced ? "balanced" : "efficient"; }

double usableDeltaV(const Ship& s, double reserve) {
    const double spend = s.prop - std::clamp(reserve, 0.0, 1.0) * s.spec->propMax;
    if (spend <= 0) return 0;
    return s.exhaustVel * std::log(s.mp.mass / (s.mp.mass - spend));
}

Transfer planTransfer(const World& w, int to, double tNow, double parkAlt, double arriveAlt, const TripPrefs& prefs, double dvAvailable) {
    Transfer best;
    // Better: affordable first, then least delta-v plus the time it takes at the mode's value
    const double perSecond = timeValue(prefs.mode) / 3600;
    auto cost = [&](const Transfer& t) { return t.dv() + perSecond * (t.tDepart - tNow + t.tof); };
    auto better = [&](const Transfer& t, const Transfer& b) {
        if (!b.ok) return true;
        const bool ft = t.dv() <= dvAvailable, fb = b.dv() <= dvAvailable;
        if (ft != fb) return ft;
        return ft ? cost(t) < cost(b) : t.dv() < b.dv();
    };
    auto finish = [&](Transfer t) { if (t.ok) t.fits = t.dv() <= dvAvailable; return t; };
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
            if (better(t, best)) best = t;
        }
        return finish(best);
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
            if (evaluate(tNow, th * f, t) && better(t, best)) best = t;
        }
        return finish(best);
    }
    // Over one synodic period (plus a little), coarse then fine
    const double nA = 2 * kPi / (360.0 / A.rateDegDay * 86400), nB = 2 * kPi / (360.0 / B.rateDegDay * 86400);
    const double syn = 2 * kPi / std::fabs(nA - nB);
    const double t0 = tNow + 60, step = syn / 300;
    for (double tDep = t0; tDep < t0 + syn * 1.05; tDep += step)
        for (double f : fracs) {
            Transfer t;
            if (evaluate(tDep, th * f, t) && better(t, best)) best = t;
        }
    if (!best.ok) return best;
    const Transfer coarse = best;
    for (double tDep = std::max(t0, coarse.tDepart - step); tDep < coarse.tDepart + step; tDep += step / 20)
        for (double f = coarse.tof / th - 0.06; f < coarse.tof / th + 0.06; f += 0.01) {
            Transfer t;
            if (evaluate(tDep, th * f, t) && better(t, best)) best = t;
        }
    return finish(best);
}

// A frozen burn eases off as it ends: acceleration = kBurnGain (1/s) x the delta-v left, cut off at kBurnCutoff (m/s)
constexpr double kBurnGain = 0.8, kBurnCutoff = 0.3;

Prediction predict(const World& w, Vec3 p, Vec3 v, double t0, double duration, int maxPoints, int targetBody, int skipBody) {
    Prediction out;
    const double every = duration / std::max(1, maxPoints - 1);
    double t = t0, nextOut = t0;
    Vec3 a = w.gravityAt(p, t, skipBody);
    for (int guard = 0; guard < 400000 && t < t0 + duration; ++guard) {
        if (t >= nextOut) { out.points.push_back(p); out.vels.push_back(v); out.times.push_back(t); nextOut += every; }
        // Step from the shortest dynamical time scale among the bodies near us
        double tau = 1e9;
        for (int b = 0; b < kBodyCount; ++b) {
            const double d = norm(p - w.bodyPosAt(b, t));
            if (b == skipBody) continue;
            if (d < kBodyInfo[b].radius) { out.hitBody = b; out.endVel = v; return out; }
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
    out.vels.push_back(v);
    out.times.push_back(t);
    out.endVel = v;
    return out;
}

std::vector<Gate> Autopilot::gates(const World& w) const {
    const Gate g = nextGate(w);
    if (g.dv <= 0 && !g.burnNow) return {};
    return {g};
}

Gate Autopilot::nextGate(const World& w) const {
    // The one next action, from the same decisions the guidance flies: BURN now (the velocity still to gain), or
    // COAST to the next burn (where our predicted path reaches it, which way, how much, how long).
    Gate g;
    if (!active()) return g;
    const Ship& s = w.ship;
    const double aMax = std::max(0.5, std::min(40.0, s.maxAccel() * 0.95));
    auto duration = [&](double dv) { return dv / aMax + 2.0; };
    auto finish = [&](const char* name, double tCentre, double dv, const Vec3& dir, bool centred) {
        g.name = name; g.dv = dv; g.dir = norm(dir) > 0 ? normalized(dir) : Vec3{};
        const double d = duration(dv);
        g.tIgnite = centred ? tCentre - d / 2 : tCentre;
        g.tCutoff = g.tIgnite + d;
        g.vel = s.vel; g.pos = s.pos;
        if (g.tIgnite > w.time + 1) {   // where our current path takes us by ignition
            const Prediction pr = predict(w, s.pos, s.vel, w.time, g.tIgnite - w.time, 2);
            g.pos = pr.points.back();
            g.vel = pr.endVel;
        }
    };
    if (!frozen_ && w.time < cooldown_ && pendingDv_ > 1 && norm(pendingDir_) > 0.5) {   // the next burn, after a minute's notice
        g.name = pendingName_; g.dv = pendingDv_; g.dir = pendingDir_; g.pos = s.pos; g.vel = s.vel;
        g.tIgnite = cooldown_; g.tCutoff = cooldown_ + duration(pendingDv_);
        return g;
    }
    if (frozen_ || (burning_ && norm(cue_) > 0)) {   // BURN: hold this direction until the delta-v is reached
        g.burnNow = true; g.burning = true;
        g.name = frozen_ ? frozenName_ : burnName_; g.dv = toGain_; g.dir = cue_; g.pos = s.pos; g.vel = s.vel;
        // Time to cut-off under the throttle law the burn flies (acceleration 0.8 x the delta-v left, capped by the drives;
        // cut-off at 0.3 m/s): full thrust down to where the law takes over, then its exponential tail. (The coast
        // estimate's 2 s turning pad left this countdown stuck at 0:02.)
        const double rA = aMax / kBurnGain, left = std::max(toGain_, kBurnCutoff);
        const double tail = std::log(std::min(left, rA) / kBurnCutoff) / kBurnGain;
        g.tIgnite = w.time; g.tCutoff = w.time + std::max(0.0, left - rA) / aMax + tail;
        return g;
    }
    const double muJ = kBodyInfo[kJupiter].mu;
    if (phase_ == Phase::Wait || phase_ == Phase::Depart) {
        if (pick_.ok) finish("departure", pick_.tCentre, pick_.dv, pick_.dir, true);
        return g;
    }
    if (phase_ == Phase::Coast) {
        // a correction due now, else the capture at the far end
        if (toGain_ > 5) { finish("course correction", w.time, toGain_, cue_, false); return g; }
        const Vec3 r = s.pos - w.bodyPos(kJupiter), v = s.vel - w.bodyVel(kJupiter);
        const Lambert l = lambert(r, aimAt(w), std::max(60.0, tArrive_ - w.time), muJ);
        if (!l.ok) return g;
        const Vec3 vT = target_ == kJupiter ? normalized(cross(Vec3{0, 1, 0}, aimAt(w))) * std::sqrt(muJ / norm(aimAt(w))) : jovV(w, target_, tArrive_);
        const double dv = target_ == kJupiter ? norm(l.v2 - vT) : circularDv(norm(l.v2 - vT), kBodyInfo[target_].mu, kBodyInfo[target_].radius + alt_);
        (void)v;
        finish(target_ == kJupiter ? "orbit insertion" : "capture", tArrive_, dv, vT - l.v2, true);
        return g;
    }
    if (phase_ != Phase::Arrive) return g;
    // Arriving: the trim on entering the quiet zone if periapsis is off, else the retro-burn at periapsis
    const BodyInfo& B = kBodyInfo[target_];
    const Vec3 d = s.pos - w.bodyPos(target_), u = s.vel - w.bodyVel(target_);
    const double mu = B.mu, r = norm(d), rO = B.radius + alt_;
    const Vec3 h = cross(d, u), ev = cross(u, h) / mu - d / r;
    const double e = norm(ev), p = norm2(h) / mu, rp = p / (1 + e);
    const double a = 1 / (2 / r - norm2(u) / mu);
    const double tNext = nextBurnAt(w);
    const double rQ = 0.5 * soiRadius(target_);   // the quiet zone (infinite for Jupiter: no tide to wait out)
    if (std::fabs(rp - rO) > 0.025 * rO && (r <= rQ || rp < rQ)) {   // a trim: due now in the quiet zone, else on entering it
        const Vec3 hh = norm(h) > 1 ? h / norm(h) : normalized(cross(jov(w, target_, w.time), jovV(w, target_, w.time)));
        const Vec3 alongT = normalized(cross(hh, d));   // sideways: more angular momentum raises periapsis
        finish("periapsis trim", tNext, trimDv(d, u, mu, rO), rp < rO ? alongT : -alongT, false);
        return g;
    }
    if (e > 0.02) {
        double tPeri = w.time;
        if (a > 0) {
            const double E = std::atan2(dot(d, u) / std::sqrt(mu * a), 1 - r / a), M = E - e * std::sin(E);
            tPeri += (M < 0 ? -M : 2 * kPi - M) / std::sqrt(mu / (a * a * a));
        } else if (dot(d, u) < 0) {
            const double F = std::asinh(dot(d, u) / (e * std::sqrt(-mu * a))), M = e * std::sinh(F) - F;
            tPeri -= M / std::sqrt(mu / (-a * a * a));
        }
        const double aOrb = a > 0 ? a : (rp + rp) / 2;
        const double vPeri = std::sqrt(mu * (2 / rp - 1 / aOrb)), vCirc = std::sqrt(mu / rp);
        const Vec3 eh = normalized(ev), along = normalized(cross(normalized(h), eh));
        finish("retro-burn into orbit", tPeri, std::fabs(vPeri - vCirc), -along, true);
    }
    return g;
}

double Autopilot::tripDvRemaining(const World& w) const {
    const Gate g = nextGate(w);
    double total = g.dv;
    if ((phase_ == Phase::Wait || phase_ == Phase::Depart) && pick_.ok) total = (g.burnNow ? g.dv : pick_.dv) + pick_.dvArrive;
    else if ((phase_ == Phase::Depart && burning_) || (phase_ == Phase::Coast && g.name != "capture" && g.name != "orbit insertion")) total += plan_.dvArrive;
    return total;
}

void Autopilot::pickDeparture(const World& w) {
    const Ship& s = w.ship;
    const double muJ = kBodyInfo[kJupiter].mu;
    const int m = plan_.from;
    const bool toJupiter = target_ == kJupiter;
    const double rT = toJupiter ? norm(plan_.aimJov) : kBodyInfo[target_].orbitRadius;
    auto rot175 = [](const Vec3& r) {
        const Vec3 u1 = normalized(Vec3{r.x, 0, r.z});
        const double a = 175 * kDeg;
        return Vec3{u1.x * std::cos(a) + u1.z * std::sin(a), 0, -u1.x * std::sin(a) + u1.z * std::cos(a)};
    };
    // How far ahead to look: one parking orbit (or two hours when we're not in one); a window still far off
    // (a moon transfer days away) is priced from the plan until it comes near
    double span = 7200, period = 0;
    if (m != kJupiter) {
        const Vec3 d = s.pos - w.bodyPos(m), u = s.vel - w.bodyVel(m);
        const double eps = norm2(u) / 2 - kBodyInfo[m].mu / norm(d);
        if (eps < 0) { const double a = -kBodyInfo[m].mu / (2 * eps); period = 2 * kPi * std::sqrt(a * a * a / kBodyInfo[m].mu); span = period * 1.05; }
    }
    const double tStart = std::max(w.time, plan_.tDepart - (period > 0 ? period * 0.5 : 0));
    if (tStart - w.time > 3 * 3600) {   // far window: from the plan
        pick_.ok = plan_.ok;
        pick_.tCentre = plan_.tDepart;
        pick_.dv = plan_.dvDepart;
        pick_.dvArrive = plan_.dvArrive;
        pick_.tof = plan_.tof;
        const Prediction pr = predict(w, s.pos, s.vel, w.time, plan_.tDepart - w.time, 2);
        pick_.pos = pr.points.back();
        pick_.vel = pr.endVel;
        const Vec3 r1 = m == kJupiter ? pick_.pos - w.bodyPosAt(kJupiter, plan_.tDepart) : jov(w, m, plan_.tDepart);
        const Lambert l = lambert(r1, toJupiter ? rot175(r1) * rT : jov(w, target_, plan_.tDepart + plan_.tof), plan_.tof, muJ);
        if (!l.ok) pick_.dir = {};
        else if (m == kJupiter) pick_.dir = normalized(l.v1 - (pick_.vel - w.bodyVelAt(kJupiter, plan_.tDepart)));
        else if (period > 0) {
            // The plan's time is only good to the orbit: take the cheapest point onto the escape hyperbola within one
            // parking orbit around it (where the burn is sideways), as the near-window search will
            const Vec3 vinf = l.v1 - jovV(w, m, plan_.tDepart);
            const double tA = std::max(w.time, plan_.tDepart - period / 2);
            const Prediction toA = predict(w, s.pos, s.vel, w.time, tA - w.time + 1e-3, 2);
            const Prediction orb = predict(w, toA.points.back(), toA.endVel, tA, period, 97);
            double bestDv = 1e30;
            for (size_t k = 0; k < orb.points.size(); ++k) {
                const double tk = orb.times[k];
                const Vec3 rel = orb.points[k] - w.bodyPosAt(m, tk), u = orb.vels[k] - w.bodyVelAt(m, tk);
                const EscapeSolution es = escapeVelocity(kBodyInfo[m].mu, rel, vinf, cross(rel, u));
                if (!es.ok || norm(es.v - u) >= bestDv) continue;
                bestDv = norm(es.v - u);
                pick_.tCentre = tk; pick_.pos = orb.points[k]; pick_.vel = orb.vels[k]; pick_.dir = normalized(es.v - u);
            }
            if (bestDv < 1e29) { pick_.dv = bestDv; pick_.tof = plan_.tof - (pick_.tCentre - plan_.tDepart); }
            else pick_.dir = {};
        } else {   // not in a parking orbit: onto the escape hyperbola from where we'll be
            const Vec3 rel = pick_.pos - w.bodyPosAt(m, plan_.tDepart), u = pick_.vel - w.bodyVelAt(m, plan_.tDepart);
            const EscapeSolution es = escapeVelocity(kBodyInfo[m].mu, rel, l.v1 - jovV(w, m, plan_.tDepart), cross(rel, u));
            pick_.dir = normalized(es.ok ? es.v - u : l.v1 - jovV(w, m, plan_.tDepart));
        }
        nextPick_ = w.time + std::min(600.0, (tStart - w.time) / 10);
        return;
    }
    const double tofFracs[] = {0.8, 0.9, 1.0, 1.1, 1.25};
    DepartPick best;
    double bestCost = 1e30;
    // Coarse along the whole span, then fine around the best (so the countdown doesn't step between samples)
    const int n = 72;
    const Prediction coarse = predict(w, s.pos, s.vel, w.time, (tStart - w.time) + span, n + 1);
    struct Cand { double t, cost, dv, dv2, tof; Vec3 pos, vel, dir; };
    std::vector<Cand> cands;
    // The earliest point within ~10 m/s (0.3%) of the cheapest: where waiting barely saves anything, burn now;
    // where it saves a lot, that point holds still as we coast (the true minimum of a flat valley wanders)
    auto choose = [&] {
        const double tol = std::max(10.0, 0.003 * bestCost);
        // Hold the point already chosen while it's still near-best and our path hasn't changed
        if (!repickFree_ && pick_.ok) {
            const Cand* keep = nullptr;
            for (const Cand& c : cands)
                if (std::fabs(c.t - pick_.tCentre) < 60 && c.cost <= bestCost + tol && (!keep || std::fabs(c.t - pick_.tCentre) < std::fabs(keep->t - pick_.tCentre))) keep = &c;
            if (keep) {
                best.ok = true; best.tCentre = pick_.tCentre; best.dv = keep->dv; best.dvArrive = keep->dv2; best.tof = keep->tof;
                best.pos = keep->pos; best.vel = keep->vel; best.dir = keep->dir;
                return;
            }
        }
        for (const Cand& c : cands)
            if (c.cost <= bestCost + tol && (!best.ok || c.t < best.tCentre)) {
                best.ok = true; best.tCentre = c.t; best.dv = c.dv; best.dvArrive = c.dv2; best.tof = c.tof;
                best.pos = c.pos; best.vel = c.vel; best.dir = c.dir;
            }
    };
    auto scan = [&](const Prediction& pr) {
    for (size_t k = 0; k < pr.points.size(); ++k) {
        const double tk = pr.times[k];
        if (tk < tStart - 1) continue;
        const Vec3 pk = pr.points[k], vk = pr.vels[k];
        const Vec3 r1 = m == kJupiter ? pk - w.bodyPosAt(kJupiter, tk) : jov(w, m, tk);
        const double th = hohmannTof(norm(r1), rT);
        for (double f : tofFracs) {
            const double tof = th * f;
            const Vec3 aim = toJupiter ? rot175(r1) * rT : jov(w, target_, tk + tof);
            const Lambert l = lambert(r1, aim, tof, muJ);
            if (!l.ok) continue;
            Vec3 burn;
            if (m == kJupiter) burn = l.v1 - (vk - w.bodyVelAt(kJupiter, tk));
            else {   // patched conic: onto the escape hyperbola from here whose asymptote is v_inf
                const Vec3 vinf = l.v1 - jovV(w, m, tk);
                const Vec3 rel = pk - w.bodyPosAt(m, tk), u = vk - w.bodyVelAt(m, tk);
                const EscapeSolution es = escapeVelocity(kBodyInfo[m].mu, rel, vinf, cross(rel, u));
                burn = es.ok ? es.v - u : normalized(vinf) * std::sqrt(norm2(vinf) + 2 * kBodyInfo[m].mu / norm(rel)) - u;
            }
            const Vec3 vArr = toJupiter ? normalized(cross(Vec3{0, 1, 0}, aim)) * std::sqrt(muJ / rT) : jovV(w, target_, tk + tof);
            const double dv2 = toJupiter ? norm(l.v2 - vArr) : circularDv(norm(l.v2 - vArr), kBodyInfo[target_].mu, kBodyInfo[target_].radius + alt_);
            const double cost = norm(burn) + dv2 + timeValue(prefs_.mode) / 3600 * (tk - w.time + tof);   // the mode's trade, as planned
            cands.push_back({tk, cost, norm(burn), dv2, tof, pk, vk, normalized(burn)});
            if (cost < bestCost) bestCost = cost;
        }
    }
    };
    scan(coarse);
    choose();
    if (best.ok) {
        const double step = ((tStart - w.time) + span) / n;
        const double t0 = std::max(w.time, best.tCentre - step);
        const Prediction near0 = predict(w, s.pos, s.vel, w.time, t0 - w.time + 1e-3, 2);
        const Prediction fine = predict(w, near0.points.back(), near0.endVel, t0, 2 * step, 41);
        cands.clear();
        best = {};
        scan(fine);
        scan(coarse);
        choose();
    }
    pick_ = best;
    repickFree_ = false;
    // Look again sooner as the burn nears (and at once if the path changes: control() resets this on thrust)
    nextPick_ = w.time + std::clamp((best.tCentre - w.time) / 20, 2.0, 120.0);
}

double Autopilot::departWait(const World& w) const {
    // Time until our parking orbit carries us to where the departure burn is efficient: our velocity about the
    // moon lined up with the escape direction (v_inf), less half the burn. Found by stepping our actual orbit
    // (two-body, one period): on an eccentric orbit the angular rate varies, so a rate-based guess drifts.
    if (plan_.from == kJupiter || burning_) return 0;
    const int m = plan_.from;
    const double mu = kBodyInfo[m].mu;
    const Vec3 r1 = jov(w, m, w.time), vm = jovV(w, m, w.time);
    const Lambert l = lambert(r1, aimAt(w), std::max(60.0, tArrive_ - w.time), kBodyInfo[kJupiter].mu);
    if (!l.ok) return 0;
    Vec3 d = w.ship.pos - w.bodyPos(m), u = w.ship.vel - w.bodyVel(m);
    const Vec3 hh = normalized(cross(d, u));
    Vec3 want = l.v1 - vm;
    want = want - hh * dot(want, hh);                 // into our orbit's plane
    if (norm(want) < 1e-6) return 0;
    const Vec3 wh = normalized(want);
    const double eps = norm2(u) / 2 - mu / norm(d);
    if (eps >= 0) return 0;                           // not in a parking orbit
    const double a = -mu / (2 * eps), period = 2 * kPi * std::sqrt(a * a * a / mu);
    auto side = [&](const Vec3& vel) { return dot(cross(normalized(vel), wh), hh); };   // + while still to turn
    const int n = 720;
    const double dt = period / n;
    double tAlign = -1, prev = side(u);
    for (int k = 1; k <= n && tAlign < 0; ++k) {   // velocity Verlet about the moon
        const Vec3 acc0 = d * (-mu / std::pow(norm(d), 3));
        u += acc0 * (dt / 2);
        d += u * dt;
        u += d * (-mu / std::pow(norm(d), 3)) * (dt / 2);
        const double cur = side(u);
        if (prev > 0 && cur <= 0 && dot(u, wh) > 0) tAlign = (k - cur / (cur - prev)) * dt;   // crossed onto the direction
        prev = cur;
    }
    if (tAlign < 0) return 0;
    const double halfBurn = 0.5 * plan_.dvDepart / std::max(1.0, std::min(40.0, w.ship.maxAccel() * 0.95));
    double t = tAlign - halfBurn;
    if (t < 0) t += period;
    return t;
}

Vec3 Autopilot::aimAt(const World& w) const {
    // A Jupiter orbit: any point on it will do, so until the departure is done the aim follows us, 175 degrees on
    // from where we are (a fixed point slides toward 180 degrees as Io carries us round, and Lambert's solutions
    // there demand km/s more). Frozen once we coast.
    if (plan_.aimFixed && target_ == kJupiter && (phase_ == Phase::Wait || phase_ == Phase::Depart)) {
        const Vec3 rj = w.ship.pos - w.bodyPos(kJupiter);
        const Vec3 u1 = normalized(Vec3{rj.x, 0, rj.z});
        const double a175 = 175 * kDeg;
        return Vec3{u1.x * std::cos(a175) + u1.z * std::sin(a175), 0, -u1.x * std::sin(a175) + u1.z * std::cos(a175)} * norm(plan_.aimJov);
    }
    return plan_.aimFixed ? plan_.aimJov : jov(w, target_, tArrive_) + aimB_;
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
    fallback_ = false;
    pick_ = {};
    nextPick_ = -1;
    nextRefine_ = -1;
    repickFree_ = true;
    frozen_ = false;
    frozenDv_ = frozenApplied_ = 0;
    cooldown_ = -1;
    idleBurn_ = 0;
    lastControl_ = -1;
    descentDone_ = false;
    nextShoot_ = -1;
    nextSolve_ = -1;
    nextAim_ = -1;
    aimOff_ = {};
    aimB_ = {};
    // Game-time timers and leftovers from an earlier trip: a new trip can start with the clock earlier (a scenario, a new
    // game), and a turn scheduled "2 s from now" on the old clock held off turning onto every burn until the last seconds
    nextOrient_ = -1;
    orientDir_ = {};
    pendingDv_ = 0;
    toGain_ = 0;
    cue_ = {};
    man_ = kManNone;
    burnName_ = frozenName_ = pendingName_ = "burn";
    if (target < kJupiter || target >= kBodyCount) { phase_ = Phase::Failed; status_ = "no such body"; return; }
    if (w.dominantBody(w.ship.pos) == target) { phase_ = Phase::Arrive; status_ = "arriving"; return; }
    plan_ = given && given->ok && given->to == target && given->tDepart + given->tof > w.time ? *given
                                                                                            : planTransfer(w, target, w.time, std::max(0.0, w.orbitAbout(w.ship.pos, w.ship.vel).altitude), altitude,
                                                                                                           prefs_, usableDeltaV(w.ship, prefs_.reserve));
    if (!plan_.ok) { phase_ = Phase::Failed; status_ = "no transfer found"; return; }
    // Refuse a trip we can't finish with the reserve left (checked against our tank now, whoever planned it)
    const double usable = usableDeltaV(w.ship, prefs_.reserve);
    if (plan_.dv() > usable) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "not enough propellant: the trip needs %.1f km/s, %.1f km/s is usable keeping a %.0f%% reserve",
                      plan_.dv() / 1000, usable / 1000, prefs_.reserve * 100);
        phase_ = Phase::Failed; status_ = buf; return;
    }
    tArrive_ = plan_.tDepart + plan_.tof;
    phase_ = Phase::Wait;
    status_ = phaseName(phase_);
}

bool Autopilot::control(const World& w, Controls& c) {
    const bool flying = steer(w, c);
    if (flying && !advisory_) c.podTarget = w.ship.q;   // gimbal locked: the pod faces along the drive axis
    return flying;
}

bool Autopilot::steer(const World& w, Controls& c) {
    // Our path just changed under thrust we didn't command (the pilot flying): find the departure point again.
    // And as a flight director: a "burn" with the drive silent for 20 s means the pilot didn't make it - start over.
    const double dtc = lastControl_ < 0 ? 0 : std::clamp(w.time - lastControl_, 0.0, 10.0);
    lastControl_ = w.time;
    if (w.ship.tel.burning && !burning_ && !frozen_) { nextPick_ = -1; repickFree_ = true; }
    if (advisory_ && (burning_ || frozen_) && !w.ship.tel.burning) idleBurn_ += dtc; else idleBurn_ = 0;
    if (idleBurn_ > 20) { burning_ = false; frozen_ = false; shot_ = false; fallback_ = false; nextPick_ = -1; repickFree_ = true; idleBurn_ = 0; }
    const bool r = controlImpl(w, c);
    const bool wants = r && c.useWorldThrust && c.maxAccel > 0 && norm(c.thrustWorld) > 0;   // the guidance asks for a burn
    // Frozen burns: at ignition the burn is fixed (direction and delta-v, solved from where we are); during it
    // nothing is re-planned - hold the direction, count the delta-v delivered along it (from the ship's own thrust
    // acceleration), cut off when it's met. Then the guidance looks afresh; leftover error becomes the next burn.
    if (frozen_) {
        frozenApplied_ += std::max(0.0, dot(w.ship.tel.accel, frozenDir_)) * dtc;
        const double remaining = frozenDv_ - frozenApplied_;
        if (remaining > kBurnCutoff && r) {
            c.useWorldThrust = true;
            c.thrustWorld = frozenDir_;
            c.maxAccel = std::clamp(remaining * kBurnGain, 0.2, 40.0);
            toGain_ = remaining;
            cue_ = frozenDir_;
            burning_ = true;
            return r;
        }
        frozen_ = false;   // cut-off
        burning_ = false;
        shot_ = false;
        nextSolve_ = -1;
        nextPick_ = -1;
        repickFree_ = true;
        cooldown_ = w.time + 60;  // the next burn comes with at least a minute's notice (time to turn onto it)
        if (phase_ == Phase::Depart) {   // the departure is flown: coast; corrections come once clear of the moon
            // (staying in Depart re-priced a whole new "departure" from the escape orbit: 500 m/s more, for nothing)
            fallback_ = false;
            plan_.aimJov = aimAt(w);
            phase_ = Phase::Coast;
            status_ = phaseName(phase_);
            nextAim_ = -1;
        }
        c.useWorldThrust = false;
        c.thrustWorld = {};
    } else if (r && c.useWorldThrust && c.maxAccel > 0 && norm(c.thrustWorld) > 0) {
        if (w.time < cooldown_) {   // just after a burn: show the next one as a COAST gate (direction, delta-v), light it at cooldown's end
            pendingDir_ = normalized(c.thrustWorld);
            pendingDv_ = toGain_;
            pendingName_ = burnName_;
            c.useWorldThrust = false; c.thrustWorld = {}; burning_ = false;
        }
        else if (toGain_ > 1.0) {   // ignition: freeze this burn
            pendingDv_ = 0;
            frozen_ = true;
            frozenDir_ = normalized(c.thrustWorld);
            frozenDv_ = toGain_;
            frozenName_ = burnName_;
            frozenApplied_ = 0;
            c.thrustWorld = frozenDir_;
            c.maxAccel = std::clamp(frozenDv_ * kBurnGain, 0.2, 40.0);
            cue_ = frozenDir_;
            burning_ = true;
            return r;
        }
    }
    if (w.time < cooldown_ && !wants) pendingDv_ = 0;   // nothing waiting after all
    // Turn onto the next burn ahead of its ignition (no thrust yet): the burn then starts on time
    if (r && !c.useWorldThrust && w.time >= nextOrient_) {
        nextOrient_ = w.time + 2.0;
        orientDir_ = {};
        // Building the gate predicts our path out to its ignition (84 h ahead while waiting for a window): only do
        // it when a burn is near. Calling it every 2 s of game time held 1000x warp down to ~100x.
        const double tb = nextBurnAt(w);
        if (tb >= 0 && tb - w.time < 300 || w.time < cooldown_) {
            const std::vector<Gate> g = gates(w);
            // From 90 s out (where warp drops to 1x): lined up before the gate's last minute, when it calls OFF COURSE
            if (!g.empty() && !g[0].burnNow && g[0].tIgnite - w.time < 90 && norm(g[0].dir) > 0) orientDir_ = g[0].dir;
        }
    }
    if (r && !c.useWorldThrust && norm(orientDir_) > 0) {
        c.useWorldThrust = true;
        c.thrustWorld = orientDir_;
        c.maxAccel = 0;   // align only
        cue_ = {};
        return r;
    }
    cue_ = {};
    if (!r || !c.useWorldThrust) toGain_ = phase_ == Phase::Wait ? plan_.dvDepart : burning_ ? toGain_ : 0;
    return r;
}

double Autopilot::nextBurnAt(const World& w) const {
    switch (phase_) {
    case Phase::Wait: return pick_.ok ? pick_.tCentre : plan_.tDepart;
    case Phase::Depart: return burning_ || !pick_.ok ? w.time : pick_.tCentre - (pick_.dv / std::max(0.5, std::min(40.0, w.ship.maxAccel() * 0.95)) + 2) / 2;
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
            if (std::fabs(rp - rO) > 0.025 * rO && r <= rQ) return w.time;   // in the quiet zone already: the trim is due now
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
    const Ship& s = w.ship;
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
    // Phases follow the ship's actual state, not just our own burns (a pilot may have flown the departure):
    // clear of the departure moon, we're on the transfer - re-time the arrival from where we actually are
    if ((phase_ == Phase::Wait || phase_ == Phase::Depart) && !burning_ && !frozen_ && plan_.from != kJupiter &&
        norm(s.pos - w.bodyPos(plan_.from)) > 3 * soiRadius(plan_.from)) {
        const double muJ0 = kBodyInfo[kJupiter].mu;
        const Vec3 rj = s.pos - w.bodyPos(kJupiter), vj = s.vel - w.bodyVel(kJupiter);
        const double th = hohmannTof(norm(rj), target_ == kJupiter ? norm(plan_.aimJov) : kBodyInfo[target_].orbitRadius);
        double best = 1e30;
        for (double f = 0.3; f <= 1.6; f += 0.05) {
            const double tA = w.time + th * f;
            const Vec3 aim = plan_.aimFixed ? aimAt(w) : jov(w, target_, tA);
            const Lambert l = lambert(rj, aim, th * f, muJ0);
            if (l.ok && norm(l.v1 - vj) < best) { best = norm(l.v1 - vj); tArrive_ = tA; if (plan_.aimFixed) plan_.aimJov = aim; }
        }
        phase_ = Phase::Coast;
        status_ = phaseName(phase_);
        nextSolve_ = -1;
        nextAim_ = -1;
    }
    if (phase_ == Phase::Wait) {
        burning_ = false;
        if (w.time >= nextPick_) pickDeparture(w);
        // the departure point is near enough to look for along our path
        if (pick_.ok && pick_.tCentre - w.time < 3 * 3600) { phase_ = Phase::Depart; status_ = phaseName(phase_); nextSolve_ = -1; nextPick_ = -1; }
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
            const Vec3 rt = aimAt(w);
            const Lambert l = lambert(r, rt + aimOff_, tLeft, muJ);
            if (!l.ok) break;
            if (target_ != kJupiter) {
                // Pass beside the moon, not through it: the impact parameter whose hyperbola has periapsis at the
                // orbit's radius, on the side that makes the orbit prograde (the moon's own sense about Jupiter)
                const BodyInfo& T = kBodyInfo[target_];
                const Vec3 vInf = l.v2 - jovV(w, target_, tArrive_);
                const double vi2 = std::max(1e4, norm2(vInf)), rp = T.radius + alt_;
                const Vec3 n = normalized(cross(jov(w, target_, tArrive_), jovV(w, target_, tArrive_)));
                const Vec3 side = cross(normalized(vInf), n);
                const Vec3 aimB = norm(side) > 0.1 ? normalized(side) * (rp * std::sqrt(1 + 2 * T.mu / (rp * vi2))) : Vec3{};
                if (norm(aimB - aimB_) > 1e3) { aimB_ = aimB; continue; }   // re-solve to the new point
            }
            const Prediction pr = predict(w, s.pos, l.v1 + w.bodyVel(kJupiter), w.time, tLeft, 2, -1, target_);
            if (pr.hitBody >= 0) break;
            const Vec3 miss = pr.points.back() - w.bodyPosAt(kJupiter, pr.times.back()) - aimAt(w);
            aimOff_ -= miss;
            if (norm(miss) < 5e3) break;
        }
        nextAim_ = w.time + 900.0;
        nextSolve_ = -1;
    }
    // Not while departing: the departure steers by its own picked point and full-model solution. A failed two-body
    // solve here (near-180-degree geometry) returned early and the departure burn never lit.
    if (w.time >= nextSolve_ && phase_ != Phase::Depart) {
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
        if (!burning_ && !fallback_) {
            // Coast to the cheapest departure point on our path, then light half the burn early
            if (w.time >= nextPick_) { pickDeparture(w); nextRefine_ = -1; }
            const double a = std::max(0.5, std::min(40.0, s.maxAccel() * 0.95));
            double tIgn = pick_.tCentre - (pick_.dv / a + 2) / 2;
            // In the last stretch before ignition, solve the burn now from where we'll be at ignition, in the full gravity
            // model, exactly as ignition will: the gate (and the turn onto it) then points where the burn goes. The picked
            // direction comes from a two-body hyperbola and was 3-5 degrees off, so the ship swung at the last moment.
            if (pick_.ok && tIgn - w.time < 120 && tIgn > w.time + 1 && w.time >= nextRefine_) {
                nextRefine_ = w.time + 10;
                const Prediction toIgn = predict(w, s.pos, s.vel, w.time, tIgn - w.time, 2);
                if (toIgn.hitBody < 0) {
                    const Vec3 vI = toIgn.endVel;
                    Vec3 vw = vI + pick_.dir * pick_.dv;
                    const double tArr = pick_.tCentre + pick_.tof;
                    const double keep = tArrive_;
                    tArrive_ = tArr;   // (the aim point depends on it)
                    const Vec3 aim = aimAt(w);
                    tArrive_ = keep;
                    if (shoot(w, toIgn.points.back(), vw, tArr, target_, aim, tIgn)) {
                        pick_.dir = normalized(vw - vI);
                        pick_.dv = norm(vw - vI);
                        tIgn = pick_.tCentre - (pick_.dv / a + 2) / 2;
                    }
                }
            }
            if (!pick_.ok || w.time < tIgn) { status_ = "coasting to the departure burn"; toGain_ = 0; return true; }
            // Ignition: solve the burn from where we actually are, in the full gravity model
            tArrive_ = pick_.tCentre + pick_.tof;
            plan_.tof = tArrive_ - w.time;
            nextSolve_ = -1;
            Vec3 vw = s.vel + pick_.dir * pick_.dv;
            nextShoot_ = w.time + 5;
            if (shoot(w, s.pos, vw, tArrive_, target_, aimAt(w))) {
                fallback_ = false;
                vg0_ = vw - s.vel;
                v0_ = v;
                tSolved_ = w.time;
                const Vec3 aJ = (w.bodyVelAt(kJupiter, w.time + 1) - w.bodyVelAt(kJupiter, w.time - 1)) * 0.5;
                gBall_ = w.gravity(s.pos) - aJ;
                burning_ = true;
                shot_ = true;
                status_ = "departure burn";
                burnName_ = "departure";
            } else {
                fallback_ = true;   // steer by the two-body solution (below), retrying the full one every 5 s
                const Lambert l = lambert(r, aimAt(w), tArrive_ - w.time, muJ);
                if (l.ok) { vg0_ = l.v1 - v; v0_ = v; tSolved_ = w.time; gBall_ = {}; }
            }
        } else if (fallback_ && w.time >= nextShoot_) {
            nextShoot_ = w.time + 5;
            Vec3 vw = s.vel + (vg0_ - (v - v0_ - gBall_ * (w.time - tSolved_)));
            if (shoot(w, s.pos, vw, tArrive_, target_, aimAt(w))) {
                fallback_ = false;
                vg0_ = vw - s.vel; v0_ = v; tSolved_ = w.time;
                const Vec3 aJ = (w.bodyVelAt(kJupiter, w.time + 1) - w.bodyVelAt(kJupiter, w.time - 1)) * 0.5;
                gBall_ = w.gravity(s.pos) - aJ;
                burning_ = true; shot_ = true; status_ = "departure burn"; burnName_ = "departure";
            }
        }
    steerFallback:
        if (!shot_ && fallback_) {
            const Vec3 vgL = vg0_ - (v - v0_ - gBall_ * (w.time - tSolved_));
            toGain_ = norm(vgL);
            burning_ = toGain_ > 1.0;
            status_ = "departure: correcting course (two-body)";
            burnName_ = "departure";
            if (burning_) { c.useWorldThrust = true; c.thrustWorld = vgL; c.maxAccel = std::clamp(toGain_ * 0.8, 0.2, 40.0); }
            else { fallback_ = false; plan_.aimJov = aimAt(w); phase_ = Phase::Coast; status_ = phaseName(phase_); nextSolve_ = -1; nextAim_ = -1; }
            return true;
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
        if (!burning_) { plan_.aimJov = aimAt(w); phase_ = Phase::Coast; status_ = phaseName(phase_); nextSolve_ = -1; nextAim_ = -1; return true; }
        c.useWorldThrust = true;
        c.thrustWorld = vgS;
        c.maxAccel = std::clamp(needS * 0.8, 0.2, 40.0);
        return true;
    }
    if (false) {
        burning_ = need > 1.0;
        if (!burning_) { plan_.aimJov = aimAt(w); phase_ = Phase::Coast; status_ = phaseName(phase_); nextSolve_ = -1; nextAim_ = -1; return true; }
        status_ = "departure burn";
    } else {
        if (!burning_ && need > 5.0) { burning_ = true; nextSolve_ = -1; }
        else if (burning_ && need < 0.5) { burning_ = false; nextSolve_ = -1; nextAim_ = w.time + 900; }
        status_ = burning_ ? "course correction" : "coasting";
        burnName_ = "course correction";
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
        burnName_ = target_ == kJupiter ? "orbit insertion" : "capture";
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
        burnName_ = "descent";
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
        dvNeed = std::min(std::fabs(rp - rO) / gn, trimDv(d, u, mu, rO));
        want = g / gn * (rp < rO ? 1.0 : -1.0);
        burning_ = bTrim ? dvNeed > 0.3 : dvNeed > 2.0; if (burning_) man_ = kManTrim;
        burnName_ = "periapsis trim";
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
    // (no speed test: at Jupiter's 27 km/s a 2% orbit is still ~100 m/s from exactly circular)
    if (std::fabs(rp - rO) < 0.02 * rO && std::fabs(ra - rO) < 0.02 * rO) {
        phase_ = Phase::Done;
        burning_ = false;
        toGain_ = 0;
        std::snprintf(buf, sizeof buf, "in orbit %.0f km above %s", alt_ / 1000, B.name);
        status_ = buf;
        return false;
    }
    burning_ = e > (burning_ && man_ == kManCirc ? 0.5 : 2.0); if (burning_) man_ = kManCirc;
    burnName_ = "retro-burn into orbit";   // (what the gate called it on the way down)
    toGain_ = e;
    status_ = burning_ ? "arriving: retro-burn to circularise" : "arriving: settling";
    if (burning_) {
        c.useWorldThrust = true;
        c.thrustWorld = err;
        c.maxAccel = std::clamp(e * 0.5, 0.2, 40.0);
    }
    return true;
}


// ---------------- Escape hyperbola ----------------

EscapeSolution escapeVelocity(double mu, const Vec3& r, const Vec3& vInf, const Vec3& hRef) {
    EscapeSolution out;
    const double rn = norm(r), vi = norm(vInf);
    if (rn <= 0 || vi < 1e-6) return out;
    const Vec3 rh = r / rn, sh = vInf / vi;
    Vec3 n = cross(rh, sh);
    if (norm(n) < 1e-9) return out;   // the asymptote straight through us: no hyperbola from here
    n = n / norm(n);
    double delta = std::acos(std::clamp(dot(rh, sh), -1.0, 1.0));   // from r to the asymptote, turning about n
    if (dot(n, hRef) < 0) { n = -n; delta = 2 * kPi - delta; }      // keep turning the way we orbit
    // Conic: r = a(e^2-1) / (1 + e cos nu), with the asymptote at nu_inf = acos(-1/e) and nu = nu_inf - delta
    const double a = mu / (vi * vi);
    auto g = [&](double e, bool& valid) {
        const double nu = std::acos(-1 / e) - delta;
        const double den = 1 + e * std::cos(nu);
        valid = den > 1e-12 && std::fabs(nu) < std::acos(-1 / e);
        return den * rn - a * (e * e - 1);
    };
    const Vec3 t = cross(n, rh);
    double bestBurn = 1e30;
    // Scan e for roots (there can be two), refine by bisection, keep the one that needs the least sideways turning
    double ePrev = 1 + 1e-7; bool vPrev; double gPrev = g(ePrev, vPrev);
    for (int i = 1; i <= 400; ++i) {
        const double e = 1 + 1e-7 * std::pow(1e11, i / 400.0);   // 1 + 1e-7 ... 1 + 1e4
        bool vNow; const double gNow = g(e, vNow);
        if (vPrev && vNow && (gPrev < 0) != (gNow < 0)) {
            double lo = ePrev, hi = e, glo = gPrev;
            for (int k = 0; k < 60; ++k) {
                const double mid = 0.5 * (lo + hi); bool vm; const double gm = g(mid, vm);
                if ((gm < 0) == (glo < 0)) { lo = mid; glo = gm; } else hi = mid;
            }
            const double ee = 0.5 * (lo + hi), nu = std::acos(-1 / ee) - delta, p = a * (ee * ee - 1);
            const double k = std::sqrt(mu / p);
            const Vec3 v = rh * (k * ee * std::sin(nu)) + t * (k * (1 + ee * std::cos(nu)));
            const double cost = std::fabs(ee * std::sin(nu));   // radial share: least is the cheapest from a circular orbit
            if (cost < bestBurn) { bestBurn = cost; out.ok = true; out.v = v; }
        }
        ePrev = e; gPrev = gNow; vPrev = vNow;
    }
    return out;
}

// ---------------- Burn preview ----------------

OrbitSummary orbitSummary(int body, const Vec3& r, const Vec3& v) {
    const double mu = kBodyInfo[body].mu, R = kBodyInfo[body].radius;
    const double rn = norm(r), v2 = norm2(v);
    const double eps = v2 / 2 - mu / rn;
    const Vec3 h = cross(r, v);
    const double e = std::sqrt(std::max(0.0, 1 + 2 * eps * norm2(h) / (mu * mu)));
    OrbitSummary o;
    const double p = norm2(h) / mu;   // semi-latus rectum
    const double rp = p / (1 + e);
    o.periAlt = rp - R;
    o.impact = rp < R;
    if (eps < 0) {
        o.bound = true;
        const double a = -mu / (2 * eps);
        o.apoAlt = a * (1 + e) - R;
    } else {
        o.vInf = std::sqrt(2 * eps);
    }
    return o;
}

BurnPreview previewBurn(const World& w, const Gate& g, int target) {
    BurnPreview bp;
    if (norm(g.dir) < 0.5 || g.dv <= 0) return bp;
    const Ship& s = w.ship;
    // Impulse at the burn's midpoint; for a burn under way, the rest of it now
    const double tm = g.burning || g.burnNow ? w.time : (g.tIgnite + g.tCutoff) / 2;
    Vec3 pm = s.pos, vm = s.vel;
    if (tm > w.time + 1) {
        const Prediction toBurn = predict(w, s.pos, s.vel, w.time, tm - w.time, 2);
        if (toBurn.points.empty()) return bp;
        // Striking a body first (an arrival aimed close, before the corrections): the prediction stops there and its
        // last point is where we are now, not the burn. Say so and show the path to the impact.
        if (toBurn.hitBody >= 0) bp.hitsFirst = toBurn.hitBody;
        pm = toBurn.points.back();
        vm = toBurn.endVel;
    }
    // The frame: the moon whose sphere of influence holds the burn, else Jupiter (for an impact first: the body we're
    // near now, if that's the one we strike, else Jupiter)
    int b = kJupiter;
    if (bp.hitsFirst >= 0) {
        if (w.dominantBody(s.pos) == bp.hitsFirst) b = bp.hitsFirst;
    } else {
        for (int m = kIo; m < kBodyCount; ++m)
            if (norm(pm - w.bodyPosAt(m, tm)) < soiRadius(m)) b = m;
    }
    bp.body = b;
    bp.tBurn = tm;
    bp.dv = g.dv;
    bp.target = target;
    const Vec3 vAfter = vm + g.dir * g.dv;
    bp.orbitBefore = orbitSummary(b, pm - w.bodyPosAt(b, tm), vm - w.bodyVelAt(b, tm));
    bp.orbitAfter = orbitSummary(b, pm - w.bodyPosAt(b, tm), vAfter - w.bodyVelAt(b, tm));
    auto period = [&](const OrbitSummary& o) {
        const double R = kBodyInfo[b].radius, a = (o.periAlt + o.apoAlt) / 2 + R;
        return 2 * kPi * std::sqrt(a * a * a / kBodyInfo[b].mu);
    };
    // How much path to show: one orbit if bound (the burn point is on it, give or take the tide), else long enough to see
    // where it goes - an escape runs up to 3 days, enough to reach any moon's neighbour
    const double toBurn = tm - w.time;
    // (unbound: past the burn by an hour, so the stretch still to fly reaches it, up to 4 days)
    const double spanBefore = bp.orbitBefore.bound && bp.hitsFirst < 0 ? std::min(period(bp.orbitBefore) * 1.02, 12 * 3600.0)
                                                                       : std::clamp(toBurn + 3600, 3600.0, 96 * 3600.0);
    const double spanAfter = bp.orbitAfter.bound ? std::min(period(bp.orbitAfter) * 1.02, 12 * 3600.0) : 72 * 3600.0;
    auto rel = [&](const Prediction& pr, std::vector<Vec3>& out, double& closest) {
        out.reserve(pr.points.size());
        for (size_t i = 0; i < pr.points.size(); ++i) {
            out.push_back(pr.points[i] - w.bodyPosAt(b, pr.times[i]));
            if (target >= 0) closest = std::min(closest, norm(pr.points[i] - w.bodyPosAt(target, pr.times[i])));
        }
    };
    const Prediction before = predict(w, s.pos, s.vel, w.time, spanBefore, 240, target);
    if (before.points.size() < 2) return bp;
    rel(before, bp.before, bp.closestBefore);
    if (bp.hitsFirst >= 0) {   // no burn to preview: where we are and where it ends
        bp.orbitBefore = bp.orbitAfter = orbitSummary(b, s.pos - w.bodyPos(b), s.vel - w.bodyVel(b));
        bp.ship = s.pos - w.bodyPos(b);
        bp.burnAt = bp.before.back();
        bp.burnDir = g.dir;
        bp.toBurn = bp.before.size();
        bp.ok = true;
        return bp;
    }
    const Prediction after = predict(w, pm, vAfter, tm, spanAfter, 240, target);
    if (after.points.size() < 2) return bp;
    rel(after, bp.after, bp.closestAfter);
    while (bp.toBurn < before.times.size() && before.times[bp.toBurn] <= tm) ++bp.toBurn;
    bp.ship = s.pos - w.bodyPos(b);
    bp.burnAt = pm - w.bodyPosAt(b, tm);
    bp.burnDir = g.dir;
    bp.ok = true;
    return bp;
}

} // namespace sj::nav
