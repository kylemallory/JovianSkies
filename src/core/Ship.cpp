#include "core/Ship.h"

#include "core/Allocator.h"
#include "core/Constants.h"

namespace sj {
using namespace metis;

namespace {
constexpr double kAttGain = 5.0;   // rate-loop gain, 1/s
constexpr double kAttP = 3.0;      // attitude-to-rate gain near the target, 1/s
constexpr double kRcsTransAccel = 30.0;
} // namespace

Ship::Ship() {
    mp = massProps(prop, radExt);
    tel.rcsLevel.assign(rcsThrusters().size(), 0.0);
}

void Ship::reset(const Vec3& p, const Vec3& v, const Quat& att) {
    pos = p; vel = v; q = att; w = {}; qPod = att; wPod = {};
    prop = kPropMax; heat = 0; radExt = 1;
    ammo[0] = ammo[1] = kCoilAmmo;
    coilCooldown = 0; coilPending_ = false;
    mp = massProps(prop, radExt);
    alloc_.clear();
    tel = Telemetry{};
    tel.rcsLevel.assign(rcsThrusters().size(), 0.0);
    fireCD_ = 0;
}

bool Ship::checkInhibit(const Vec3& F) const {
    const Quat qi = q.conj();
    const Vec3 origins[3] = {{0, 0, 0}, qPod.rotate(kMuzzle[0]), qPod.rotate(kMuzzle[1])};
    for (const Vec3& o : origins)
        for (double s = 0.3; s < 16.0; s += 0.1)
            if (pointInHull(qi.rotate(o + F * s), radExt)) return true;
    return false;
}

bool Ship::settled(const Controls& c) const {
    // Small residual spin and gimbal error don't count: the attitude hold would only trim them, and
    // demanding exact zero kept warp on the slow full model (the jets limit-cycle against tiny torques).
    return norm(c.thrustCmd) < 1e-6 && !(c.useWorldThrust && norm(c.thrustWorld) > 1e-6) && !c.fire && c.coilTrigger == coilSeen_ &&
           !coilPending_ && norm(w) < 0.02 && angleBetween(qPod, c.gimbalLocked ? q : c.podTarget) < 0.02 &&
           std::fabs((c.radiatorsDeployed ? 1.0 : 0.0) - radExt) < 1e-9;
}

void Ship::coast(double dt, const Controls& c, const GravityFn& gravity) {
    vel += gravity(pos) * (0.5 * dt);
    pos += vel * dt;
    vel += gravity(pos) * (0.5 * dt);
    w = {};                                        // attitude held exactly
    qPod = c.gimbalLocked ? q : c.podTarget;       // the gimbal finishes its last fraction of a degree
    tel.mainThrust = tel.rcsThrust = 0;
    coilCooldown = std::max(0.0, coilCooldown - dt);
    shots.clear();
    slugs.clear();
    tel.burning = tel.hasCmd = tel.aligning = tel.firing = false;
    tel.throttle = 0;
    tel.accel = tel.thrustCmdWorld = {};
    std::fill(tel.rcsLevel.begin(), tel.rcsLevel.end(), 0.0);
}

void Ship::step(double dt, const Controls& c, const GravityFn& gravity) {
    exhaustVel = std::clamp(c.exhaustVelocity, 50e3, 300e3);
    radExt += std::clamp((c.radiatorsDeployed ? 1.0 : 0.0) - radExt, -0.6 * dt, 0.6 * dt);
    mp = massProps(prop, radExt, ammo[0], ammo[1]);
    const auto& th = rcsThrusters();
    const Quat qi = q.conj();
    // Coilgun trigger: latch a shot; the body swings onto the aim before it fires.
    coilCooldown = std::max(0.0, coilCooldown - dt);
    if (c.coilTrigger != coilSeen_) {
        coilSeen_ = c.coilTrigger;
        if (ammo[0] + ammo[1] == 0) ++coilDry;
        else if (!coilPending_) { coilPending_ = true; coilPendingT_ = 0; }
    }

    // --- Pod gimbal: rate- and acceleration-limited slew toward the aim --------------------
    Vec3 podAlpha{};
    // Gimbal lock: the pod is held centred on the body, so it follows the body's attitude.
    const Quat podGoal = c.gimbalLocked ? q : c.podTarget;
    {
        const double ang = angleBetween(qPod, podGoal);
        Vec3 wDes{};
        if (ang > 1e-7) {
            Quat dq = podGoal * qPod.conj();
            if (dq.w < 0) dq = -dq;
            wDes = normalized({dq.x, dq.y, dq.z}) * std::min({kPodRate, std::sqrt(2 * kPodAccel * ang), ang * 20.0});
        }
        Vec3 dw = wDes - wPod;
        const double lim = kPodAccel * dt, n = norm(dw);
        if (n > lim) dw = dw * (lim / n);
        podAlpha = dw / dt;
        wPod += dw;
        qPod = (Quat::fromRotationVector(wPod * dt) * qPod).normalized();
    }
    // Motors accelerating the pod push back on the body.
    const Vec3 tauReact = qi.rotate(podAlpha * -mp.podInertia);

    // --- Thrust direction and body attitude target -------------------------------------------
    const Vec3 F = qPod.rotate({0, 0, 1});
    const Vec3 Zb = q.rotate({0, 0, 1}), Xb = q.rotate({1, 0, 0});
    Vec3 cmdW{};
    bool hasCmd = false;
    if (c.useWorldThrust && norm(c.thrustWorld) > 1e-6) { cmdW = normalized(c.thrustWorld); hasCmd = true; }
    else if (norm(c.thrustCmd) > 1e-3) { cmdW = normalized(qPod.rotate(c.thrustCmd)); hasCmd = true; }
    // A pending coilgun shot overrides thrust: the body must point at the aim.
    if (coilPending_) hasCmd = false;
    const Vec3 T = coilPending_ ? F : (hasCmd ? cmdW : Zb);
    // Choose the body roll so its pitch axis (X, the gimbal's outer axis) is perpendicular
    // to both the thrust and the view: the middle (yaw) gimbal then stays near zero.
    Vec3 X = cross(T, F);
    if (norm2(X) < 0.0025) X = Xb - T * dot(Xb, T);
    X = normalized(X, Xb);
    if (dot(X, Xb) < 0) X = -X;
    // Gimbal locked: the body points at the aim (full attitude, including roll); thrust commands
    // that are not along the aim are then carried out by RCS translation alone.
    const Quat qT = c.gimbalLocked ? c.podTarget : Quat::fromBasis(X, cross(T, X), T);

    // --- Main drive gate and g-governor ---------------------------------------------------------
    const double alignErr = std::acos(std::clamp(dot(Zb, T), -1.0, 1.0));
    const double aMax = maxAccel();
    bool burn = hasCmd && alignErr < kAlignTolerance && prop > 0 && heat < kHeatMax;
    double throttle = 0;
    std::string gov;
    if (burn) {
        // Load on the pilot, pod frame: +Z = eyeballs-in (+Gx), +Y = +Gz, X = Gy.
        const Vec3 aL = qPod.conj().rotate(Zb * (aMax / env::kG0));
        throttle = 1.0;
        auto lim = [&](double limit, double v, const char* name) {
            if (v > 1e-9 && limit / v < throttle) { throttle = limit / v; gov = name; }
        };
        lim(aL.z > 0 ? kG.xPos : kG.xNeg, std::fabs(aL.z), aL.z > 0 ? "+Gx" : "-Gx");
        lim(aL.y > 0 ? kG.zPos : kG.zNeg, std::fabs(aL.y), aL.y > 0 ? "+Gz" : "-Gz");
        lim(kG.y, std::fabs(aL.x), "Gy");
        if (c.maxAccel < aMax * throttle) { throttle = std::max(0.0, c.maxAccel / aMax); gov = "assist"; }
        if (throttle < 1e-4) burn = false;
    }
    const double mainF = burn ? 2 * kJetPower / exhaustVel * throttle : 0.0;
    Vec3 mainTorque{};
    for (const Vec3& dp : kDrivePos) mainTorque += cross(dp - mp.com, Vec3{0, 0, mainF / 2});

    // --- Actuators: RCS nozzles + drive TVC ------------------------------------------------------
    std::vector<ActuatorColumn> cols;
    cols.reserve(th.size() + 3);
    Vec3 cap{};
    const bool dry = prop <= 0;   // RCS and drives both burn water: an empty tank means no thrust at all
    for (const Thruster& t : th) {
        const Vec3 tq = cross(t.pos - mp.com, t.force);
        cols.push_back({t.force, tq, 0.0, dry ? 0.0 : t.fmax});
        cap += Vec3{std::fabs(tq.x), std::fabs(tq.y), std::fabs(tq.z)} * (0.5 * t.fmax);
    }
    const double tvc = mainF * kDriveTvcLever, tvcRoll = mainF * kDriveRollLever;
    cols.push_back({{}, {1, 0, 0}, -tvc, tvc});
    cols.push_back({{}, {0, 1, 0}, -tvc, tvc});
    cols.push_back({{}, {0, 0, 1}, -tvcRoll, tvcRoll});
    cap += Vec3{tvc, tvc, tvcRoll};

    // --- Attitude controller: time-optimal rate profile + rate loop ------------------------------
    Quat qe = qi * qT;
    if (qe.w < 0) qe = -qe;
    const Vec3 ev{qe.x, qe.y, qe.z};
    const double s = norm(ev), theta = 2 * std::atan2(s, qe.w);
    Vec3 wDes{};
    if (s > 1e-9) {
        const Vec3 ax = ev / s;
        const Vec3 alpha{cap.x / mp.inertia.m[0][0], cap.y / mp.inertia.m[1][1], cap.z / mp.inertia.m[2][2]};
        const double aEff = 0.6 / (std::fabs(ax.x) / alpha.x + std::fabs(ax.y) / alpha.y + std::fabs(ax.z) / alpha.z);
        const double rateMax = c.bodyRateMax > 0 ? std::min(c.bodyRateMax, kBodyRateMax) : kBodyRateMax;
        wDes = ax * std::min({rateMax, std::sqrt(2 * aEff * theta), kAttP * theta});
    }
    const Vec3 Iw = mp.inertia * w;
    const Vec3 tauCmd = mp.inertia * ((wDes - w) * kAttGain) + cross(w, Iw) - tauReact;

    // While the body swings, the RCS translates along the commanded direction as best it can.
    const bool aligning = hasCmd && !burn;
    Vec3 fReq{};
    if (aligning && c.rcsAssist) fReq = qi.rotate(T) * (std::min(c.maxAccel, kRcsTransAccel) * mp.mass);
    tel.rcsTranslating = aligning && c.rcsAssist && c.maxAccel > 0;

    alloc_ = allocate(cols, fReq, tauCmd - mainTorque, 1.0 / 2e5, 3.0 / 1e6, 30, alloc_);
    Vec3 fR{}, tR{};
    double rcsTotal = 0;
    for (size_t i = 0; i < th.size(); ++i) {
        fR += cols[i].force * alloc_[i];
        tR += cols[i].torque * alloc_[i];
        tel.rcsLevel[i] = alloc_[i] / th[i].fmax;
        rcsTotal += alloc_[i];
    }
    for (size_t i = th.size(); i < cols.size(); ++i) tR += cols[i].torque * alloc_[i];

    const Vec3 fBody = fR + Vec3{0, 0, mainF};
    const Vec3 tauBody = tR + mainTorque + tauReact;

    // --- Integrate: velocity Verlet for translation, Euler's equations for rotation -------------
    const Vec3 aThrust = q.rotate(fBody) / mp.mass;
    vel += (gravity(pos) + aThrust) * (0.5 * dt);
    pos += vel * dt;
    vel += (gravity(pos) + aThrust) * (0.5 * dt);
    const Vec3 wdot = mp.invInertia * (tauBody - cross(w, mp.inertia * w));
    w += wdot * dt;
    q = (q * Quat::fromRotationVector(w * dt)).normalized();

    // --- Propellant ------------------------------------------------------------------------------
    const double mdot = (mainF > 0 ? mainF / exhaustVel : 0.0) + rcsTotal / kRcsExhaust;
    prop = std::max(0.0, prop - mdot * dt);

    // --- Coilgun: fire once the body is on the aim --------------------------------------------
    slugs.clear();
    if (coilPending_) {
        coilPendingT_ += dt;
        const Vec3 Fp = podForward(), Zn = q.rotate({0, 0, 1});
        if (coilCooldown <= 0 && dot(Zn, Fp) > std::cos(kCoilAlign)) {
            int g = nextCoil_;
            if (ammo[g] == 0) g ^= 1;
            const Vec3 m = bodyOrigin() + q.rotate(kCoilMuzzle[g]);
            const Vec3 aimPoint = bodyOrigin() + Fp * std::clamp(c.convergeRange, 200.0, 20000.0);
            const Vec3 dir = normalized(aimPoint - m);
            slugs.push_back({m, vel + dir * kSlugSpeed});
            vel -= dir * (kSlugMass * kSlugSpeed / mp.mass);   // recoil: momentum conservation
            heat = std::min(kHeatMax, heat + kCoilHeat);
            --ammo[g];
            nextCoil_ = g ^ 1;
            coilCooldown = kCoilCooldown;
            coilPending_ = false;
        } else if (coilPendingT_ > kCoilTimeout) {
            coilPending_ = false;
        }
    }

    // --- Weapons: plasmoid repeaters on the pod, with own-hull inhibit ---------------------------
    shots.clear();
    const Vec3 Fnew = podForward();
    if (++inhibitTick_ >= 4) { inhibitTick_ = 0; tel.inhibit = checkInhibit(Fnew); }
    tel.firing = c.fire && !tel.inhibit;
    fireCD_ -= dt;
    if (tel.firing) {
        if (fireCD_ <= 0) {
            fireCD_ += 1.0 / kRepRate;
            if (fireCD_ < 0) fireCD_ = 0;
            const Vec3 m = bodyOrigin() + qPod.rotate(kMuzzle[nextMuzzle_]);
            nextMuzzle_ ^= 1;
            const Vec3 aimPoint = bodyOrigin() + Fnew * std::clamp(c.convergeRange, 50.0, 20000.0);
            shots.push_back({m, vel + normalized(aimPoint - m) * kBoltSpeed});
        }
    } else if (fireCD_ < 0) {
        fireCD_ = 0;
    }

    // --- Thermal ---------------------------------------------------------------------------------
    const double waste = kWasteIdle + (burn ? kWasteDrive * throttle : 0.0) + (tel.firing ? kWasteRep : 0.0);
    const double reject = kRadCapacity * radExt + kBodyReject;
    heat = std::clamp(heat + (waste - reject) * dt, 0.0, kHeatMax);

    tel.alignErrDeg = alignErr / kDeg;
    tel.hasCmd = hasCmd;
    tel.burning = burn;
    tel.aligning = aligning;
    tel.throttle = throttle;
    tel.govAxis = gov;
    tel.thrustCmdWorld = T;
    tel.accel = aThrust;
    tel.waste = waste;
    tel.reject = reject;
    tel.mainThrust = mainF;
    tel.rcsThrust = rcsTotal;
    tel.coilAligning = coilPending_;
    tel.gimbalLocked = c.gimbalLocked;
    tel.dry = dry;
}

} // namespace sj
