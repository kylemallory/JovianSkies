#include "core/Conformance.h"
#include "core/FuelLink.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sj {

namespace {
// Exhaust velocity range the drives allow (Ship::step clamps to it), m/s
constexpr double kVeMin = 50e3, kVeMax = 300e3;
// Margins: a hull is judged on what its physics allow, plus these, so an honest pilot is never flagged
constexpr double kAccelMargin = 1.25;   // x the envelope
constexpr double kAccelSlack = 2.0;     // m/s^2: gravity model and rounding
constexpr double kTurnMargin = 1.5;     // x the hull's rate cap (the controller can overshoot it briefly)
constexpr double kTurnSlack = 0.15;     // rad/s
constexpr double kPodSlack = 3 * kDeg;  // turret limits, fixed cockpit alignment
constexpr double kJumpSlack = 3.0;      // m
constexpr double kMaxGap = 5.0;         // s: a longer silence starts the history afresh (the Δv budget carries on)
constexpr double kRateWindow = 2.0;     // s over which fire rate is judged

std::string fmt(const char* f, double a, double b) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}
} // namespace

const char* checkName(Check c) {
    switch (c) {
    case Check::Accel: return "acceleration";
    case Check::Jump: return "position jump";
    case Check::Turn: return "turn rate";
    case Check::Pod: return "cockpit or turret";
    case Check::DeltaV: return "delta-v";
    case Check::FireRate: return "fire rate";
    case Check::Ammo: return "ammunition";
    case Check::ShotSpeed: return "shot speed";
    case Check::ShotOrigin: return "shot origin";
    }
    return "?";
}

static double dryMass(const ShipSpec& s) {
    return massProps(s, 0, 0, std::vector<int>(s.coilguns.muzzles.size(), 0)).mass;
}

double Conformance::maxAccel(const ShipSpec& s) {
    // The most net force in any direction: drives (along +Z) at the lowest exhaust velocity, plus every jet that pushes
    // that way at full thrust. Sampled over a Fibonacci sphere; the 2% covers the gaps between samples.
    const double drive = s.thrust(kVeMin);
    double best = 0;
    const int n = 400;
    for (int i = 0; i < n; ++i) {
        const double z = 1 - 2 * (i + 0.5) / n, r = std::sqrt(1 - z * z), phi = i * 2.399963229728653;
        const Vec3 d{r * std::cos(phi), r * std::sin(phi), z};
        double f = drive * std::max(0.0, d.z);
        for (const Thruster& t : s.rcs) f += t.fmax * std::max(0.0, dot(d, t.force));
        best = std::max(best, f);
    }
    return 1.02 * best / dryMass(s);
}

double Conformance::maxDeltaV(const ShipSpec& s) {
    const double dry = dryMass(s);
    return kVeMax * std::log((dry + s.propMax) / dry);
}

void Conformance::newLife() {
    dvUsed_ = 0;
    slugs_ = 0;
    shots_.clear();
}

bool Conformance::due(Check c, double t) {
    double& last = lastFlag_[int(c)];
    if (t - last < kCheckGap) return false;
    last = t;
    return true;
}

void Conformance::refuelled(const ShipSpec& s, double waterKg) {
    if (s.propMax > 0 && waterKg > 0) dvUsed_ = std::max(0.0, dvUsed_ - maxDeltaV(s) * waterKg / s.propMax);
}

void Conformance::tethered(double t, double forceN) {
    const TetherSpec line;
    tetherN_ = std::clamp(forceN, 0.0, 2 * line.breakStretch * line.stiffness);
    tetherUntil_ = t + 0.5;
}

std::vector<Violation> Conformance::state(const ShipSpec& spec, double t, const Vec3& pos, const Vec3& vel, const Quat& q,
                                          const Quat& qPod, bool alive, unsigned life) {
    std::vector<Violation> out;
    if (have_ && t <= t_) return out;   // late or duplicate
    // A new life (a spawn, or back from dead) or a new hull: start afresh. Spawns and ship changes move or refit the ship.
    const bool fresh = spec_ != &spec || (alive && !alive_) || life != life_;
    if (!have_ || fresh) {
        if (fresh) newLife();
        spec_ = &spec;
        have_ = true; alive_ = alive; life_ = life; t_ = t; pos_ = pos; vel_ = vel; q_ = q; qPod_ = qPod;
        return out;
    }
    const double dt = t - t_;
    const bool judge = alive && alive_ && dt <= kMaxGap;
    if (judge) {
        const double aMax = maxAccel(spec);
        // Recoil: a coilgun slug kicks the hull back (slug momentum / hull mass); allow one kick if one fired lately
        const double kick = t - lastCoil_ < 0.5 ? spec.coilguns.slugMass * spec.coilguns.slugSpeed / dryMass(spec) : 0.0;
        const Vec3 g = gravity_((pos + pos_) * 0.5, t_ + dt * 0.5);
        const Vec3 dv = vel - vel_ - g * dt;                    // what thrust (and recoil) did
        const double a = std::max(0.0, norm(dv) - kick) / dt;
        const double tether = t < tetherUntil_ ? tetherN_ / dryMass(spec) : 0.0;   // a fuel line's pull
        const double aLim = aMax * kAccelMargin + kAccelSlack + tether;
        if (a > aLim && due(Check::Accel, t))
            out.push_back({Check::Accel, a, aLim, fmt("acceleration %.0f m/s^2, limit %.0f", a, aLim)});
        dvUsed_ += std::max(0.0, norm(dv) - kick);
        const double dvLim = maxDeltaV(spec) * kAccelMargin + 50.0 + slugs_ * kick;
        if (dvUsed_ > dvLim && due(Check::DeltaV, t))
            out.push_back({Check::DeltaV, dvUsed_, dvLim, fmt("delta-v %.0f m/s this life, a full tank gives %.0f", dvUsed_, dvLim)});
        // Position against velocity: the trapezoid misses at most a quarter of aMax dt^2 (plus gravity's change)
        const Vec3 predicted = pos_ + (vel_ + vel) * (0.5 * dt);
        const double miss = norm(pos - predicted);
        const double missLim = 0.25 * (aLim + norm(g)) * dt * dt + kJumpSlack;
        if (miss > missLim && due(Check::Jump, t))
            out.push_back({Check::Jump, miss, missLim, fmt("moved %.0f m off its own velocity, limit %.0f", miss, missLim)});
        // Hull turn rate
        const double rate = angleBetween(q_, q) / dt;
        const double rateLim = spec.bodyRateMax * kTurnMargin + kTurnSlack;
        if (rate > rateLim && due(Check::Turn, t))
            out.push_back({Check::Turn, rate / kDeg, rateLim / kDeg, fmt("hull turning %.0f deg/s, limit %.0f", rate / kDeg, rateLim / kDeg)});
        // Cockpit: part of the hull (fixed), within the turret's limits (turret), or slewing no faster than the gimbal
        if (spec.control == ControlStyle::Fixed) {
            const double off = angleBetween(q, qPod);
            if (off > kPodSlack && due(Check::Pod, t))
                out.push_back({Check::Pod, off / kDeg, kPodSlack / kDeg, fmt("fixed cockpit %.1f deg off the hull, limit %.1f", off / kDeg, kPodSlack / kDeg)});
        } else if (spec.control == ControlStyle::Turret) {
            const Vec3 d = q.conj().rotate(qPod.rotate({0, 0, 1}));
            const double yaw = std::atan2(d.x, d.z), pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            const double over = std::max({spec.turretYawMin - yaw, yaw - spec.turretYawMax, spec.turretPitchMin - pitch, pitch - spec.turretPitchMax});
            if (over > kPodSlack && due(Check::Pod, t))
                out.push_back({Check::Pod, over / kDeg, kPodSlack / kDeg, fmt("turret %.1f deg past its limits, slack %.1f", over / kDeg, kPodSlack / kDeg)});
        }
        const double podRate = angleBetween(qPod_, qPod) / dt;   // world rate: the hull's turn plus the slew
        const double podLim = rateLim + spec.podRate * kTurnMargin + kTurnSlack;
        if (spec.control != ControlStyle::Fixed && podRate > podLim && due(Check::Pod, t))
            out.push_back({Check::Pod, podRate / kDeg, podLim / kDeg, fmt("cockpit or turret turning %.0f deg/s, limit %.0f", podRate / kDeg, podLim / kDeg)});
    }
    alive_ = alive; t_ = t; pos_ = pos; vel_ = vel; q_ = q; qPod_ = qPod;
    return out;
}

std::vector<Violation> Conformance::shot(const ShipSpec& spec, const ShotEvent& e) {
    std::vector<Violation> out;
    if (std::find(seen_.begin(), seen_.end(), e.seq) != seen_.end()) return out;   // shots are sent twice
    seen_.push_back(e.seq);
    while (seen_.size() > 256) seen_.pop_front();
    if (e.kind != Weapon::Plasma && e.kind != Weapon::Slug) return out;
    const bool slug = e.kind == Weapon::Slug;
    const double t = e.time;
    // Speed against the gun's, relative to the ship that fired it
    const double speed = norm(e.vel - e.originVel), want = slug ? spec.coilguns.slugSpeed : spec.repeaters.boltSpeed;
    const bool armed = slug ? !spec.coilguns.muzzles.empty() : !spec.repeaters.muzzles.empty();
    if (!armed) {
        if (due(Check::FireRate, t)) out.push_back({Check::FireRate, 1, 0, std::string("fired a ") + (slug ? "coilgun" : "repeater") + " this hull doesn't carry"});
        return out;
    }
    if (std::fabs(speed - want) > 0.05 * want + 5.0 && due(Check::ShotSpeed, t))
        out.push_back({Check::ShotSpeed, speed, want, fmt("shot at %.0f m/s, the gun fires at %.0f", speed, want)});
    // Origin: within the hull's reach of where the ship was (extrapolated from its last state)
    if (have_) {
        const double dt = t - t_;
        if (std::fabs(dt) < 1.0) {
            const Vec3 at = pos_ + vel_ * dt;
            const double off = norm(e.origin - at), lim = spec.boundRadius + 0.5 * maxAccel(spec) * kAccelMargin * dt * dt + 10.0;
            if (off > lim && due(Check::ShotOrigin, t))
                out.push_back({Check::ShotOrigin, off, lim, fmt("shot from %.0f m away from the ship, limit %.0f", off, lim)});
        }
    }
    // Fire rate over the last kRateWindow seconds
    shots_.push_back({t, e.kind});
    while (!shots_.empty() && shots_.front().first < t - kRateWindow) shots_.pop_front();
    int n = 0;
    for (const auto& s : shots_) n += s.second == e.kind;
    const double lim = slug ? kRateWindow / std::max(spec.coilguns.cooldown, 0.05) * kAccelMargin + 1
                            : kRateWindow * spec.repeaters.rate * kAccelMargin + 2;
    if (n > lim && due(Check::FireRate, t))
        out.push_back({Check::FireRate, double(n), lim, fmt(slug ? "%.0f coilgun shots in 2 s, limit %.0f" : "%.0f repeater shots in 2 s, limit %.0f", n, lim)});
    if (slug) {
        lastCoil_ = t;
        const int rounds = spec.coilguns.rounds * int(spec.coilguns.muzzles.size());
        if (++slugs_ > rounds && due(Check::Ammo, t))
            out.push_back({Check::Ammo, double(slugs_), double(rounds), fmt("%.0f coilgun rounds this life, the hull carries %.0f", slugs_, rounds)});
    }
    return out;
}

} // namespace sj
