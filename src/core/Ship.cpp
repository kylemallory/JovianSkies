#include "core/Ship.h"
#include "core/LifeSupport.h"

#include "core/Allocator.h"
#include "core/Constants.h"

#include <algorithm>

namespace sj {

namespace {
constexpr double kAttGain = 5.0;   // rate-loop gain, 1/s
constexpr double kAttP = 3.0;      // attitude-to-rate gain near the target, 1/s
constexpr double kRcsTransAccel = 30.0;
} // namespace

Ship::Ship(const ShipSpec& sp) : spec(&sp) { setSpec(sp); }

Quat Ship::thrustFrame() const { return spec->control == ControlStyle::Turret ? q : qPod; }

void Ship::setSpec(const ShipSpec& sp) {
    spec = &sp;
    prop = sp.propMax;
    ammo.assign(sp.coilguns.muzzles.size(), sp.coilguns.rounds);
    mp = massProps(sp, prop, radExt, ammo);
    alloc_.clear();
    tel.rcsLevel.assign(sp.rcs.size(), 0.0);
}

void Ship::teleport(const Vec3& p, const Vec3& v) {
    pos = p;
    vel = v;
    haveLastQT_ = false;   // the aim-rate feed-forward mustn't read the jump as a turn
}

void Ship::reset(const Vec3& p, const Vec3& v, const Quat& att) {
    pos = p; vel = v; q = att; w = {}; qPod = att; wPod = {};
    prop = spec->propMax; heat = 0; radExt = 1;
    o2 = kO2Reserve; dose = 0; doseRate = 0;
    ammo.assign(spec->coilguns.muzzles.size(), spec->coilguns.rounds);
    coilCooldown = 0; coilPending_ = false;
    haveLastQT_ = false;
    mp = massProps(*spec, prop, radExt, ammo);
    alloc_.clear();
    tel = Telemetry{};
    tel.rcsLevel.assign(spec->rcs.size(), 0.0);
    fireCD_ = 0;
}

bool Ship::checkInhibit(const Vec3& F) const {
    const Quat qi = q.conj();
    std::vector<Vec3> origins;
    if (spec->control == ControlStyle::Gimbal) origins.push_back({0, 0, 0});   // the pilot's line of sight from the pod
    for (const Vec3& m : spec->repeaters.muzzles) origins.push_back(qPod.rotate(m));
    const double reach = 2 * spec->boundRadius;
    for (const Vec3& o : origins)
        for (double s = 0.3; s < reach; s += 0.1)
            if (spec->inHull(qi.rotate(o + F * s), radExt)) return true;
    return false;
}

void Ship::applyForce(const Vec3& f, const Vec3& at) {
    extF_ += f;
    extTau_ += cross(at - mp.com, q.conj().rotate(f));
}

bool Ship::settled(const Controls& c) const {
    // Small residual spin and gimbal error don't count: the attitude hold would only trim them, and
    // demanding exact zero kept warp on the slow full model (the jets limit-cycle against tiny torques).
    return norm(extF_) == 0 && norm(c.thrustCmd) < 1e-6 && !(c.useWorldThrust && norm(c.thrustWorld) > 1e-6) && !c.fire && c.coilTrigger == coilSeen_ &&
           !coilPending_ && norm(w) < 0.02 && angleBetween(qPod, c.gimbalLocked ? q : c.podTarget) < 0.02 &&
           std::fabs((c.radiatorsDeployed ? 1.0 : 0.0) - radExt) < 1e-9;
}

void Ship::coast(double dt, const Controls& c, const GravityFn& gravity) {
    const Vec3 aExt = extF_ / mp.mass;   // a fuel line's pull on a station, which only ever coasts (its torque is ignored)
    vel += (gravity(pos) + aExt) * (0.5 * dt);
    pos += vel * dt;
    vel += (gravity(pos) + aExt) * (0.5 * dt);
    extF_ = extTau_ = {};
    w = {};                                        // attitude held exactly
    qPod = c.gimbalLocked ? q : c.podTarget;       // the gimbal finishes its last fraction of a degree
    tel.mainThrust = tel.rcsThrust = 0;
    coilCooldown = std::max(0.0, coilCooldown - dt);
    shots.clear();
    slugs.clear();
    tel.burning = tel.hasCmd = tel.aligning = tel.firing = tel.rcsOnly = false;
    tel.throttle = 0;
    tel.accel = tel.thrustCmdWorld = tel.stick = {};
    std::fill(tel.rcsLevel.begin(), tel.rcsLevel.end(), 0.0);
}

void Ship::step(double dt, const Controls& c, const GravityFn& gravity) {
    exhaustVel = std::clamp(c.exhaustVelocity, 50e3, 300e3);
    radExt += std::clamp((c.radiatorsDeployed ? 1.0 : 0.0) - radExt, -0.6 * dt, 0.6 * dt);
    const ShipSpec& sp = *spec;
    mp = massProps(sp, prop, radExt, ammo);
    const auto& th = sp.rcs;
    const Quat qi = q.conj();
    // Coilgun trigger: latch a shot; the body swings onto the aim before it fires.
    coilCooldown = std::max(0.0, coilCooldown - dt);
    if (c.coilTrigger != coilSeen_) {
        coilSeen_ = c.coilTrigger;
        // A hull with no coilgun has no magazines: the trigger does nothing (all_of over none is true, which counted every
        // pull as "coilgun empty")
        if (ammo.empty()) {}
        else if (std::all_of(ammo.begin(), ammo.end(), [](int a) { return a == 0; })) ++coilDry;
        else if (!coilPending_) { coilPending_ = true; coilPendingT_ = 0; }
    }

    // --- Pod gimbal: rate- and acceleration-limited slew toward the aim --------------------
    Vec3 podAlpha{};
    // Control style (ShipSpec::control). Gimbal: the pod slews to the aim and the body swings the drives onto the thrust.
    // Fixed: the cockpit is the hull, so the aim steers the hull. Turret: the turret slews to the aim within its limits,
    // and the hull holds until the aim leaves them. Gimbal lock: the pod is held centred, so it follows the body.
    const bool fixedStyle = sp.control == ControlStyle::Fixed, turretStyle = sp.control == ControlStyle::Turret;
    bool aimInTurret = false;
    Quat podGoal = c.gimbalLocked || fixedStyle ? q : c.podTarget;
    if (turretStyle && !c.gimbalLocked) {
        const Vec3 d = qi.rotate(c.podTarget.rotate({0, 0, 1}));   // the aim, hull frame
        const double yaw = std::atan2(d.x, d.z), pitch = std::atan2(d.y, std::hypot(d.x, d.z));
        const double yc = std::clamp(yaw, sp.turretYawMin, sp.turretYawMax), pc = std::clamp(pitch, sp.turretPitchMin, sp.turretPitchMax);
        aimInTurret = yc == yaw && pc == pitch;
        podGoal = q * Quat::fromAxisAngle({0, 1, 0}, yc) * Quat::fromAxisAngle({1, 0, 0}, -pc);
    }
    Vec3 podRateCmd{};   // world, rad/s: what the gimbal motors are asked for (shown on the stick)
    {
        const double ang = angleBetween(qPod, podGoal);
        Vec3 wDes{};
        if (ang > 1e-7) {
            Quat dq = podGoal * qPod.conj();
            if (dq.w < 0) dq = -dq;
            wDes = normalized({dq.x, dq.y, dq.z}) * std::min({sp.podRate, std::sqrt(2 * sp.podAccel * ang), ang * 20.0});
        }
        podRateCmd = wDes;
        Vec3 dw = wDes - wPod;
        const double lim = sp.podAccel * dt, n = norm(dw);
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
    else if (norm(c.thrustCmd) > 1e-3) { cmdW = normalized((turretStyle ? q : qPod).rotate(c.thrustCmd)); hasCmd = true; }   // turret: hull-relative
    // A pending coilgun shot overrides thrust: the body must point at the aim (not for guns on a turret).
    const bool coilSwing = coilPending_ && !sp.coilguns.onPod;
    if (coilSwing) hasCmd = false;
    // Fine moves: the RCS alone carries the command, so the hull keeps its attitude and the main drive stays cold
    const bool rcsOnly = c.rcsOnly && hasCmd;
    const Vec3 rcsDir = cmdW;
    if (rcsOnly) hasCmd = false;
    const Vec3 T = coilSwing ? F : (hasCmd ? cmdW : Zb);
    // Choose the body roll so its pitch axis (X, the gimbal's outer axis) is perpendicular
    // to both the thrust and the view: the middle (yaw) gimbal then stays near zero.
    Vec3 X = cross(T, F);
    if (norm2(X) < 0.0025) X = Xb - T * dot(Xb, T);
    X = normalized(X, Xb);
    if (dot(X, Xb) < 0) X = -X;
    // Gimbal locked: the body points at the aim (full attitude, including roll); thrust commands
    // that are not along the aim are then carried out by RCS translation alone.
    const Quat qThrust = Quat::fromBasis(X, cross(T, X), T);
    Quat qT = c.gimbalLocked ? c.podTarget : qThrust;
    const bool assisted = c.useWorldThrust && hasCmd;   // the autopilot or an assist commands a world direction: turn onto it
    if (fixedStyle && !assisted) qT = c.podTarget;                       // the hull points where the pilot aims
    const bool turretHold = turretStyle && !assisted && !c.gimbalLocked && aimInTurret && !hasCmd;
    if (turretStyle && !assisted && !c.gimbalLocked) qT = turretHold ? q : c.podTarget;   // hold, or follow the aim

    // --- Main drive gate and g-governor ---------------------------------------------------------
    const double alignErr = std::acos(std::clamp(dot(Zb, T), -1.0, 1.0));
    const double aMax = maxAccel();
    bool burn = hasCmd && alignErr < sp.alignTolerance && prop > 0 && heat < sp.heatMax;
    double throttle = 0;
    std::string gov;
    if (burn) {
        // Load on the pilot, pod frame: +Z = eyeballs-in (+Gx), +Y = +Gz, X = Gy.
        const Vec3 aL = qPod.conj().rotate(Zb * (aMax / env::kG0));
        throttle = 1.0;
        auto lim = [&](double limit, double v, const char* name) {
            if (v > 1e-9 && limit / v < throttle) { throttle = limit / v; gov = name; }
        };
        lim(aL.z > 0 ? sp.g.xPos : sp.g.xNeg, std::fabs(aL.z), aL.z > 0 ? "+Gx" : "-Gx");
        lim(aL.y > 0 ? sp.g.zPos : sp.g.zNeg, std::fabs(aL.y), aL.y > 0 ? "+Gz" : "-Gz");
        lim(sp.g.y, std::fabs(aL.x), "Gy");
        if (c.maxAccel < aMax * throttle) { throttle = std::max(0.0, c.maxAccel / aMax); gov = "assist"; }
        if (throttle < 1e-4) burn = false;
    }
    const double mainF = burn ? sp.thrust(exhaustVel) * throttle : 0.0;
    Vec3 mainTorque{};
    const double perDrive = sp.drives.empty() ? 0.0 : mainF / double(sp.drives.size());
    for (const Vec3& dp : sp.drives) mainTorque += cross(dp - mp.com, Vec3{0, 0, perDrive});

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
    const double tvc = mainF * sp.tvcLever, tvcRoll = mainF * sp.rollLever;
    cols.push_back({{}, {1, 0, 0}, -tvc, tvc});
    cols.push_back({{}, {0, 1, 0}, -tvc, tvc});
    cols.push_back({{}, {0, 0, 1}, -tvcRoll, tvcRoll});
    cap += Vec3{tvc, tvc, tvcRoll};

    // --- Attitude controller: time-optimal rate profile + rate loop ------------------------------
    // The hull is chasing the pilot's aim (not a thrust direction, which is rebuilt from the hull's own attitude each step)
    const bool aimTarget = (fixedStyle || turretStyle) && !assisted && !c.gimbalLocked && !turretHold;
    Quat qe = qi * qT;
    if (qe.w < 0) qe = -qe;
    const Vec3 ev{qe.x, qe.y, qe.z};
    const double s = norm(ev), theta = 2 * std::atan2(s, qe.w);
    Vec3 wDes{}, aFF{};
    if (s > 1e-9) {
        const Vec3 ax = ev / s;
        const Vec3 alpha{cap.x / mp.inertia.m[0][0], cap.y / mp.inertia.m[1][1], cap.z / mp.inertia.m[2][2]};
        const double aEff = 0.6 / (std::fabs(ax.x) / alpha.x + std::fabs(ax.y) / alpha.y + std::fabs(ax.z) / alpha.z);
        const double rateMax = c.bodyRateMax > 0 ? std::min(c.bodyRateMax, sp.bodyRateMax) : sp.bodyRateMax;
        const double rBrake = std::sqrt(2 * aEff * theta), rNear = kAttP * theta;
        const double rDes = std::min({rateMax, rBrake, rNear});
        wDes = ax * rDes;
        // Braking feed-forward, while the hull chases the pilot's aim: the rate loop alone trails a falling rate target by
        // (deceleration / kAttGain), so a hull arrived still turning and overshot (quick-turning hulls most: Thebe and
        // Amalthea overshot a 39-degree swing onto a target by 2.6 degrees). Give it the profile's own deceleration as it
        // closes: aEff on the braking branch, kAttP times the closing rate near the target. Not for a thrust direction:
        // that target moves with the hull, and feeding forward made a heavy hull (Himalia) hunt round it.
        const double closing = dot(w, ax);
        if (aimTarget && closing > 0 && rDes < rateMax)
            aFF = ax * -(rDes == rNear ? kAttP * closing : aEff * std::min(1.0, closing / std::max(rBrake, 1e-9)));
    }
    // Hull-aimed ships (fixed, turret): lead a moving aim by its own turn rate, so the hull tracks a crossing target
    // rather than trailing it. Only when the target is the pilot's aim: a thrust-direction target is rebuilt from the
    // hull's own attitude each step, and leading it would feed the hull's motion back into itself. So would a turret
    // ship's hold (its target is the hull's own attitude), which made the hull wander while the turret tracked. Steps (a
    // new aim, a flick) aren't rates: anything faster than half the hull's turn rate is ignored.
    if (aimTarget && haveLastQT_ && dt > 0) {
        Quat dq = qT * lastQT_.conj();
        if (dq.w < 0) dq = -dq;
        const Vec3 dv{dq.x, dq.y, dq.z};
        const double dn = norm(dv);
        const Vec3 wAim = dn > 1e-12 ? dv * (2 * std::atan2(dn, dq.w) / dn / dt) : Vec3{};   // world, rad/s
        if (norm(wAim) < 0.5 * sp.bodyRateMax) wDes += qi.rotate(wAim);
    }
    lastQT_ = qT;
    haveLastQT_ = aimTarget;
    {   // The stick: the commanded turn of the pilot's frame over its top rate. A fixed cockpit turns with the hull (body
        // frame already); a pod or turret with its motors (world frame, into the pod's). Smoothed over ~0.12 s, a hand's lag.
        const double bodyMax = c.bodyRateMax > 0 ? std::min(c.bodyRateMax, sp.bodyRateMax) : sp.bodyRateMax;
        Vec3 raw = fixedStyle ? wDes * (1.0 / std::max(bodyMax, 1e-6)) : qPod.conj().rotate(podRateCmd) * (1.0 / std::max(sp.podRate, 1e-6));
        raw = {std::clamp(raw.x, -1.0, 1.0), std::clamp(raw.y, -1.0, 1.0), std::clamp(raw.z, -1.0, 1.0)};
        tel.stick += (raw - tel.stick) * std::min(1.0, dt / 0.12);
    }
    const Vec3 Iw = mp.inertia * w;
    const Vec3 tauCmd = mp.inertia * ((wDes - w) * kAttGain + aFF) + cross(w, Iw) - tauReact;

    // While the body swings, the RCS translates along the commanded direction as best it can.
    const bool aligning = hasCmd && !burn;
    Vec3 fReq{};
    if (aligning && c.rcsAssist) fReq = qi.rotate(T) * (std::min(c.maxAccel, kRcsTransAccel) * mp.mass);
    if (rcsOnly) fReq = qi.rotate(rcsDir) * (std::min(c.maxAccel, kRcsTransAccel) * mp.mass);
    tel.rcsTranslating = (aligning && c.rcsAssist && c.maxAccel > 0) || (rcsOnly && c.maxAccel > 0);

    alloc_ = allocate(cols, fReq, tauCmd - mainTorque, 1.0 / 2e5, 3.0 / 1e6, 30, alloc_);
    // A translation request is usually more than the nozzles can give, and the nearest force they can give to an
    // unreachable one may carry a large sideways part (Adrastea's lateral slide pushed 0.4 g off-axis). So ask again for a
    // little less than the push the first pass got along the direction: reachable, so the solver cancels the sideways part.
    if (norm2(fReq) > 0) {
        Vec3 f1{};
        for (size_t i = 0; i < th.size(); ++i) f1 += cols[i].force * alloc_[i];
        const Vec3 u = normalized(fReq);
        const double along = dot(f1, u);
        if (along > 0 && norm(f1 - u * along) > 0.05 * along) alloc_ = allocate(cols, u * (0.9 * along), tauCmd - mainTorque, 1.0 / 2e5, 3.0 / 1e6, 30, alloc_);
    }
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
    const Vec3 tauBody = tR + mainTorque + tauReact + extTau_;

    // --- Integrate: velocity Verlet for translation, Euler's equations for rotation -------------
    const Vec3 aThrust = q.rotate(fBody) / mp.mass, aExt = extF_ / mp.mass;
    vel += (gravity(pos) + aThrust + aExt) * (0.5 * dt);
    pos += vel * dt;
    vel += (gravity(pos) + aThrust + aExt) * (0.5 * dt);
    extF_ = extTau_ = {};
    const Vec3 wdot = mp.invInertia * (tauBody - cross(w, mp.inertia * w));
    w += wdot * dt;
    q = (q * Quat::fromRotationVector(w * dt)).normalized();
    if (fixedStyle) { qPod = q; wPod = q.rotate(w); }   // the cockpit is part of the hull
    if (turretStyle) {   // the turret's stops: a turning hull carries the turret round with it, never past them
        const Vec3 d = q.conj().rotate(qPod.rotate({0, 0, 1}));
        const double yaw = std::atan2(d.x, d.z), pitch = std::atan2(d.y, std::hypot(d.x, d.z));
        const double yc = std::clamp(yaw, sp.turretYawMin, sp.turretYawMax), pc = std::clamp(pitch, sp.turretPitchMin, sp.turretPitchMax);
        if (yc != yaw || pc != pitch) {
            qPod = q * Quat::fromAxisAngle({0, 1, 0}, yc) * Quat::fromAxisAngle({1, 0, 0}, -pc);
            wPod = q.rotate(w);
        }
    }

    // --- Propellant ------------------------------------------------------------------------------
    const double mdot = (mainF > 0 ? mainF / exhaustVel : 0.0) + rcsTotal / sp.rcsExhaust;
    prop = std::max(0.0, prop - mdot * dt);

    // --- Coilgun: fire once the body is on the aim --------------------------------------------
    slugs.clear();
    if (coilPending_) {
        coilPendingT_ += dt;
        const Vec3 Fp = podForward(), Zn = q.rotate({0, 0, 1});
        const CoilgunSpec& cg = sp.coilguns;
        if (coilCooldown <= 0 && (cg.onPod || dot(Zn, Fp) > std::cos(cg.align)) && !cg.muzzles.empty()) {
            const int n = int(cg.muzzles.size());
            int g = nextCoil_ % n;
            for (int k = 0; k < n && ammo[g] == 0; ++k) g = (g + 1) % n;   // the next gun with rounds left
            const Vec3 m = bodyOrigin() + (cg.onPod ? qPod : q).rotate(cg.muzzles[g]);
            const Vec3 aimPoint = bodyOrigin() + Fp * std::clamp(c.convergeRange, 200.0, 20000.0);
            const Vec3 dir = normalized(aimPoint - m);
            slugs.push_back({m, vel + dir * cg.slugSpeed});
            vel -= dir * (cg.slugMass * cg.slugSpeed / mp.mass);   // recoil: momentum conservation
            heat = std::min(sp.heatMax, heat + cg.heat);
            --ammo[g];
            nextCoil_ = (g + 1) % n;
            coilCooldown = cg.cooldown;
            coilPending_ = false;
        } else if (coilPendingT_ > cg.timeout) {
            coilPending_ = false;
        }
    }

    // --- Weapons: plasmoid repeaters on the pod, with own-hull inhibit ---------------------------
    shots.clear();
    const Vec3 Fnew = podForward();
    if (++inhibitTick_ >= 4) { inhibitTick_ = 0; tel.inhibit = checkInhibit(Fnew); }
    const RepeaterSpec& rp = sp.repeaters;
    tel.firing = c.fire && !tel.inhibit && !rp.muzzles.empty();
    fireCD_ -= dt;
    if (tel.firing) {
        if (fireCD_ <= 0) {
            fireCD_ += 1.0 / rp.rate;
            if (fireCD_ < 0) fireCD_ = 0;
            nextMuzzle_ %= int(rp.muzzles.size());
            const Vec3 m = bodyOrigin() + qPod.rotate(rp.muzzles[nextMuzzle_]);
            nextMuzzle_ = (nextMuzzle_ + 1) % int(rp.muzzles.size());
            const Vec3 aimPoint = bodyOrigin() + Fnew * std::clamp(c.convergeRange, 50.0, 20000.0);
            shots.push_back({m, vel + normalized(aimPoint - m) * rp.boltSpeed});
        }
    } else if (fireCD_ < 0) {
        fireCD_ = 0;
    }

    // --- Thermal ---------------------------------------------------------------------------------
    const double waste = sp.wasteIdle + (burn ? sp.wasteDrive * throttle : 0.0) + (tel.firing ? rp.waste : 0.0);
    const double reject = sp.radCapacity * radExt + sp.bodyReject;
    heat = std::clamp(heat + (waste - reject) * dt, 0.0, sp.heatMax);

    tel.alignErrDeg = alignErr / kDeg;
    tel.hasCmd = hasCmd || rcsOnly;
    tel.rcsOnly = rcsOnly;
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
