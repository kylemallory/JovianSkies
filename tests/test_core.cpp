// Core physics and flight-computer tests. Plain asserts; returns non-zero on failure.

#include "core/Allocator.h"
#include "core/Constants.h"
#include "core/Ephemeris.h"
#include "core/World.h"

#include <cstdio>

using namespace sj;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)
#define CHECK_NEAR(a, b, tol) do { const double a_ = (a), b_ = (b); if (std::fabs(a_ - b_) > (tol)) { \
    std::printf("FAIL %s:%d: %s = %g, expected %g +- %g\n", __FILE__, __LINE__, #a, a_, b_, double(tol)); ++g_failures; } } while (0)

static Controls holdAttitude(const Ship& s) { Controls c; c.podTarget = s.qPod; return c; }

// A world without AI drones (most tests exercise one mechanism in isolation).
struct QuietWorld : World { QuietWorld() { dronesEnabled = false; reset(); } };

static void testQuaternions() {
    const Quat q = Quat::fromBasis({0, 0, -1}, {0, 1, 0}, {1, 0, 0});
    const Vec3 z = q.rotate({0, 0, 1});
    CHECK_NEAR(z.x, 1, 1e-12); CHECK_NEAR(z.z, 0, 1e-12);
    // Gimbal decomposition: Rx * Ry * Rz round-trip
    const Quat r = Quat::fromAxisAngle({1, 0, 0}, 0.7) * Quat::fromAxisAngle({0, 1, 0}, -0.3) * Quat::fromAxisAngle({0, 0, 1}, 1.1);
    const Vec3 e = eulerXYZ(r);
    CHECK_NEAR(e.x, 0.7, 1e-9); CHECK_NEAR(e.y, -0.3, 1e-9); CHECK_NEAR(e.z, 1.1, 1e-9);
}

static void testMassModel() {
    const MassProps full = metis::massProps(metis::kPropMax, 1.0);
    const MassProps dry = metis::massProps(0, 1.0);
    CHECK(full.mass > 21000 && full.mass < 23000);
    CHECK_NEAR(full.mass - dry.mass, metis::kPropMax, 1e-6);
    std::printf("  CoM offset from pod: full %.3f m, dry %.3f m\n", norm(full.com), norm(dry.com));
    CHECK(norm(full.com) < 0.3);              // pod sits near the centre of mass
    CHECK_NEAR(full.com.z, dry.com.z, 0.05);  // tanks straddle the CoM: draining does not move it
    CHECK(full.inertia.m[0][0] > 0 && full.inertia.m[1][1] > 0 && full.inertia.m[2][2] > 0);
    CHECK(metis::massProps(8000, 0.0).inertia.m[2][2] < full.inertia.m[2][2]);  // stowed radiators roll faster
}

static void testAllocatorPureTorque() {
    const MassProps mp = metis::massProps(metis::kPropMax, 1.0);
    std::vector<ActuatorColumn> cols;
    for (const Thruster& t : metis::rcsThrusters()) cols.push_back({t.force, cross(t.pos - mp.com, t.force), 0, t.fmax});
    const Vec3 tReq{3e5, 0, 0};
    const auto u = allocate(cols, {}, tReq, 1.0 / 2e5, 3.0 / 1e6, 60, {});
    Vec3 f{}, t{};
    for (size_t i = 0; i < cols.size(); ++i) { f += cols[i].force * u[i]; t += cols[i].torque * u[i]; }
    CHECK_NEAR(t.x, tReq.x, 3e3);
    CHECK(norm(f) < 5e3);   // a couple: almost no net force
}

static double orbitSpread(bool tides) {
    QuietWorld w;
    w.tides = tides;
    Vec3 p = w.ship.pos, v = w.ship.vel;
    const double r0 = norm(p);
    const double period = 2 * kPi * std::sqrt(r0 * r0 * r0 / env::kMuIo);
    double rMin = r0, rMax = r0;
    const double dt = 0.05;
    for (double t = 0; t < period; t += dt) {
        w.integratePoint(p, v, dt);
        w.time += dt;
        rMin = std::min(rMin, norm(p)); rMax = std::max(rMax, norm(p));
    }
    return rMax - rMin;
}

static void testOrbitStaysCircular() {
    const double ideal = orbitSpread(false), tidal = orbitSpread(true);
    std::printf("  orbit radial spread over one orbit: %.1f m (Io only), %.0f m (with Jupiter tide)\n", ideal, tidal);
    CHECK(ideal < 50);       // integrator keeps a circular orbit circular
    CHECK(tidal < 40000);    // the tide (~0.8%% of Io's pull here) perturbs it by kilometres, not more
}

static void testBodyAlignsAndBurns() {
    QuietWorld w;
    Controls c = holdAttitude(w.ship);
    c.thrustCmd = {0, 1, 0};   // "up" relative to the pod: body must pitch 90 degrees
    bool burned = false;
    double tAligned = -1;
    for (int i = 0; i < 240 * 4; ++i) {
        w.step(1.0 / 240, c);
        if (w.ship.tel.burning && tAligned < 0) tAligned = i / 240.0;
        burned |= w.ship.tel.burning;
    }
    CHECK(burned);
    CHECK(tAligned > 0.2 && tAligned < 2.5);
    CHECK(w.ship.tel.alignErrDeg < 5);
    // Thrusting up while looking forward loads the pilot head-to-seat: governor limits to 5 g.
    CHECK_NEAR(w.ship.tel.throttle * w.ship.maxAccel() / env::kG0, metis::kG.zPos, 0.05);
}

static void testRatesAreNulled() {
    QuietWorld w;
    w.ship.w = {0.6, -0.3, 0.4};
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < 240 * 4; ++i) w.step(1.0 / 240, c);
    CHECK(norm(w.ship.w) < 0.02);
}

static void testPodSnapIsCompensated() {
    QuietWorld w;
    const Quat q0 = w.ship.q;
    Controls c;
    c.podTarget = w.ship.qPod * Quat::fromAxisAngle({0, 1, 0}, 80 * kDeg);   // look 80 degrees left
    for (int i = 0; i < 240 * 3; ++i) w.step(1.0 / 240, c);
    CHECK(angleBetween(w.ship.qPod, c.podTarget) < 0.5 * kDeg);
    // No thrust command: the body should hold its thrust axis (it may roll about it).
    CHECK(dot(w.ship.q.rotate({0, 0, 1}), q0.rotate({0, 0, 1})) > std::cos(2 * kDeg));
}

static void testInhibit() {
    QuietWorld w;
    CHECK(!w.ship.checkInhibit(w.ship.q.rotate({0, 0, 1})));   // forward between the horns: clear
    CHECK(!w.ship.checkInhibit(w.ship.q.rotate({0, 0, -1})));  // straight back: clear through the sight ring
    const Vec3 backUp = normalized(w.ship.q.rotate({0, std::tan(25 * kDeg), -1}));
    CHECK(w.ship.checkInhibit(backUp));                         // 25 degrees off the rear axis: hits the ring
}

static void testFullThrustTowardAim() {
    QuietWorld w;
    Controls c = holdAttitude(w.ship);
    c.thrustCmd = {0, 0, 1};
    const Vec3 v0 = w.ship.vel;
    for (int i = 0; i < 240; ++i) w.step(1.0 / 240, c);
    CHECK_NEAR(w.ship.tel.throttle, 1.0, 1e-9);
    const double dv = norm(w.ship.vel - v0);
    CHECK(dv > 60 && dv < 80);   // ~7 g for one second (gravity is tiny over 1 s)
}

static void killDrone(World& w, int id) { for (int j = 0; j < 3; ++j) w.receiveReport({0, id, Weapon::Slug, {}, {0, 0, 1}, false}); }
static void run(World& w, double seconds, const Controls& c) { for (int i = 0; i < int(240 * seconds); ++i) w.step(1.0 / 240, c); }

// Waves: 1, 2, 3 level-1 drones, then 1 level-2. Each arrives well clear of the pilots.
static void testDroneWaves() {
    World w;
    w.dronesPassive = true;
    w.reset();
    Controls c = holdAttitude(w.ship);
    CHECK(w.drones.empty());
    run(w, kFirstWaveDelay + 0.2, c);
    CHECK(w.wave == 0 && w.drones.size() == 1 && w.zoneActive);
    CHECK(std::fabs(norm(w.zonePos - w.ship.bodyOrigin()) - kZoneOffset) < 300);
    for (int expect : {2, 3, 1}) {
        for (const Drone& d : w.drones) CHECK(norm(d.ship.bodyOrigin() - w.ship.bodyOrigin()) >= kSpawnClear - 1);
        std::vector<int> ids;
        for (const Drone& d : w.drones) ids.push_back(d.id);
        // The next wave waits for every drone of this one.
        if (ids.size() > 1) { killDrone(w, ids[0]); run(w, kWaveDelay + 1, c); CHECK(w.drones.size() == ids.size() - 1); }
        for (int id : ids) if (w.remote(id) && w.remote(id)->st.alive) killDrone(w, id);
        run(w, kWaveDelay + 0.5, c);
        CHECK(int(w.drones.size()) == expect);
    }
    CHECK(w.wave == 3 && w.droneLevel == 2 && w.levelUps == 1);
    CHECK(w.dronesDestroyed == 6);
    CHECK(w.drones[0].level == 2);
}

// A drone crashing (or scuttling) is not a kill.
static void testDroneCrashNotCounted() {
    World w;
    w.dronesPassive = true;
    w.reset();
    w.startWave();
    w.receiveReport({kEnvironmentId, w.drones[0].id, Weapon::Impact, {}, {0, 0, 1}, false});
    CHECK(w.dronesDestroyed == 0);
    CHECK(w.self.kills == 0);
}

// Drones fly to their zone and wait; they attack once we enter it.
static void testDroneLoitersThenEngages() {
    World w;
    w.reset();
    Controls c = holdAttitude(w.ship);
    run(w, kFirstWaveDelay + 60, c);
    CHECK(w.drones.size() == 1);
    CHECK(w.self.health == kShipHealth);
    CHECK(!w.drones.empty() && w.drones[0].ai.mode == DroneMode::Loiter);
    CHECK(!w.drones.empty() && norm(w.drones[0].ship.bodyOrigin() - w.zonePos) < 2000);
    // Fly into the zone.
    w.ship.reset(w.zonePos + Vec3{0, 0, 2500}, w.zoneVel, w.ship.q);
    for (int i = 0; i < 240 * 40 && w.self.health >= kShipHealth; ++i) w.step(1.0 / 240, c);
    CHECK(w.self.health < kShipHealth);
    CHECK(!w.drones.empty() && w.drones[0].ai.mode == DroneMode::Engage);
}

// A drone on a path into Io pulls up.
static void testDroneAvoidsIo() {
    World w;
    w.reset();
    w.startWave();
    Drone& d = w.drones[0];
    const double r = env::kRIo + 60e3;
    const Vec3 pos{r, 0, 0};
    d.ship.reset(pos, Vec3{0, 0, std::sqrt(env::kMuIo / r)} + Vec3{-200, 0, 0}, d.ship.q);   // diving hard
    run(w, 90, holdAttitude(w.ship));
    const RemoteShip* rs = w.remote(d.id);
    CHECK(rs && rs->st.alive);
    if (rs) CHECK(norm(rs->pos) - env::kRIo > 20e3);
}

// A new wave's zone sits ahead of where the pilots are drifting in the old zone's frame.
static void testZoneAheadOfMotion() {
    World w;
    w.dronesPassive = true;
    w.reset();
    w.startWave();
    const Vec3 frame = w.zoneVel;
    const Vec3 up = normalized(w.ship.pos);
    Vec3 drift = normalized(cross(up, Vec3{1, 0, 0}), {0, 0, 1}) * 40.0;
    w.ship.vel = frame + drift;
    for (const Drone& d : w.drones) killDrone(w, d.id);
    run(w, kWaveDelay + 0.5, holdAttitude(w.ship));
    CHECK(w.wave == 1);
    CHECK(norm(w.ship.vel - w.zoneVel - drift) < 3.0);   // same frame as before: our drift relative to the zone is kept
    const Vec3 toZone = normalized(w.zonePos - w.ship.bodyOrigin());
    CHECK(dot(toZone, normalized(drift)) > 0.9);
}

// Respawning next to an ally: close, but never on top of it.
static void testRespawnBesideAlly() {
    QuietWorld w;
    RemoteShip a; a.id = 2; a.name = "wing"; a.faction = w.localFaction;
    a.pos = w.ship.pos + Vec3{0, 0, 30000}; a.vel = w.ship.vel;
    w.remotes.push_back(a);
    for (int k = 0; k < 5; ++k) {
        w.eject();
        run(w, kShipRespawnDelay + 0.2, holdAttitude(w.ship));
        const double d = norm(w.ship.bodyOrigin() - w.remote(2)->pos);
        CHECK(d >= 500 && d < 3000);
    }
}

// Two pilots, one drifting and one at rest in the zone frame: the zone goes where the drifting one
// is already heading (the one at rest pays the same either way).
static void testZoneCheapestForGroup() {
    World w;
    w.dronesPassive = true;
    w.reset();
    w.startWave();
    RemoteShip b; b.id = 2; b.name = "wing"; b.faction = w.localFaction;
    b.pos = w.ship.bodyOrigin() + Vec3{300, 0, 0}; b.vel = w.zoneVel;
    w.remotes.push_back(b);
    const Vec3 up = normalized(w.ship.pos);
    const Vec3 drift = normalized(cross(up, Vec3{1, 0, 0}), {0, 0, 1}) * 40.0;
    w.ship.vel = w.zoneVel + drift;
    for (const Drone& d : w.drones) killDrone(w, d.id);
    // Keep the wingman at rest relative to the zone while we wait.
    for (int i = 0; i < int(240 * (kWaveDelay + 0.5)); ++i) { w.step(1.0 / 240, holdAttitude(w.ship)); w.remote(2)->vel = w.zoneVel; }
    CHECK(w.wave == 1);
    const Vec3 c = (w.ship.bodyOrigin() + w.remote(2)->pos) * 0.5;
    CHECK(dot(normalized(w.zonePos - c), normalized(drift)) > 0.9);
}

// Respawns land clear of the zone and of hostiles.
static void testRespawnClearOfThreats() {
    QuietWorld w;
    w.zoneActive = true;
    w.zonePos = w.ship.pos + Vec3{0, 0, 3000};
    w.zoneVel = w.ship.vel;
    RemoteShip h; h.id = 1500; h.name = "drone"; h.faction = kDroneFaction; h.drone = true;
    h.pos = w.ship.pos + Vec3{2000, 0, 0}; h.vel = w.ship.vel;
    w.remotes.push_back(h);
    w.eject();
    run(w, kShipRespawnDelay + 0.2, holdAttitude(w.ship));
    CHECK(w.self.alive);
    const Vec3 p = w.ship.bodyOrigin();
    CHECK(norm(p - w.zonePos) >= kSpawnClear - 1);
    CHECK(norm(p - w.remote(1500)->pos) >= kSpawnClear - 1);
}

// Same faction: no damage, shots absorbed; other faction: damage.
static void testFactions() {
    QuietWorld w;
    RemoteShip r; r.id = 4; r.name = "wing"; r.faction = w.localFaction;
    r.pos = w.ship.pos + Vec3{0, 0, 400}; r.vel = w.ship.vel;
    w.remotes.push_back(r);
    w.receiveReport({0, 4, Weapon::Slug, r.pos, {0, 0, 1}, false});
    CHECK_NEAR(w.remote(4)->st.health, kShipHealth, 1e-9);
    CHECK(!w.hostile(4));
    w.remote(4)->faction = (w.localFaction + 1) % kFactionCount;
    w.receiveReport({0, 4, Weapon::Slug, r.pos, {0, 0, 1}, false});
    CHECK_NEAR(w.remote(4)->st.health, kShipHealth - kSlugDamage, 1e-9);
    CHECK(w.hostile(4));
}

static void testCoilgunRecoilAndAmmo() {
    QuietWorld w;
    Controls c = holdAttitude(w.ship);
    // Aim 30 degrees off the body axis: the body must swing before the slug leaves.
    c.podTarget = w.ship.qPod * Quat::fromAxisAngle({0, 1, 0}, 30 * kDeg);
    for (int i = 0; i < 120; ++i) w.step(1.0 / 240, c);   // let the pod settle on the new aim
    c.coilTrigger = 1;
    const double m0 = w.ship.mp.mass;
    int stepsToFire = -1;
    Vec3 vBefore = w.ship.vel;
    for (int i = 0; i < 240 * 3 && stepsToFire < 0; ++i) {
        vBefore = w.ship.vel;
        w.step(1.0 / 240, c);
        if (w.slugsFired > 0) stepsToFire = i;
    }
    CHECK(stepsToFire > 20);                          // it waited for the body to align
    CHECK(w.ship.ammo[0] + w.ship.ammo[1] == 2 * metis::kCoilAmmo - 1);
    const Vec3 dv = w.ship.vel - vBefore;
    const double recoil = metis::kSlugMass * metis::kSlugSpeed / m0;   // ~0.73 m/s
    CHECK(norm(dv) > 0.6 * recoil && norm(dv) < 1.5 * recoil);
    CHECK(w.ship.heat > metis::kCoilHeat * 0.9);
}

static void testDualReportReconciliation() {
    QuietWorld w;   // host
    RemoteShip r;
    r.id = 7; r.name = "guest"; r.faction = 1;
    r.pos = w.ship.pos + Vec3{0, 0, 400}; r.vel = w.ship.vel;
    w.remotes.push_back(r);
    // Shooter claim with matching victim report: confirmed.
    w.receiveReport({0, 7, Weapon::Plasma, r.pos, {0, 0, 1}, false, 11});
    w.receiveReport({0, 7, Weapon::Plasma, r.pos, {0, 0, 1}, true, 11});
    // A claim the victim never reports, and damage nobody claims.
    w.receiveReport({0, 7, Weapon::Slug, r.pos, {0, 0, 1}, false, 12});
    w.receiveReport({7, 0, Weapon::Plasma, w.ship.pos, {0, 0, -1}, true, 3});
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < int(240 * (kReconcileWindow + 0.5)); ++i) w.step(1.0 / 240, c);
    CHECK(w.integrity[0].confirmed == 1);
    CHECK(w.integrity[0].unconfirmed == 1);
    CHECK(w.integrity[0].unclaimed == 1);   // local player (id 0) reported damage nobody claimed
    CHECK(w.integrityLog.size() == 2);
    // Damage applied on claims: 4 (plasma) + 34 (slug) to the guest; the unclaimed report applies too.
    CHECK_NEAR(w.remote(7)->st.health, kShipHealth - kBoltDamage - kSlugDamage, 1e-9);
}

static void testPlayerKillAndRespawn() {
    QuietWorld w;
    RemoteShip r;
    r.id = 3; r.name = "guest"; r.faction = 1;
    r.pos = w.ship.pos + Vec3{0, 0, 500}; r.vel = w.ship.vel;
    w.remotes.push_back(r);
    for (int i = 0; i < 3; ++i) w.receiveReport({0, 3, Weapon::Slug, r.pos, {0, 0, 1}, false});
    CHECK(!w.remote(3)->st.alive);
    CHECK(w.self.kills == 1);
    CHECK(!w.events.empty() && w.events.back().type == EventType::Kill);
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < int(240 * (kShipRespawnDelay + 0.2)); ++i) w.step(1.0 / 240, c);
    CHECK(w.remote(3)->st.alive);
}

static void testRemoteShotsHitVictimExactly() {
    // Guest's view: a remote shooter's replicated shot must register on our own ship.
    QuietWorld w;
    w.authority = false;
    w.localId = 5;
    RemoteShip r; r.id = 2; r.faction = 1; r.pos = w.ship.pos + Vec3{0, 0, 3000}; r.vel = w.ship.vel;
    w.remotes.push_back(r);
    const Vec3 dir = normalized(w.ship.bodyOrigin() - r.pos);
    w.addRemoteShot({2, 77, Weapon::Plasma, w.time, r.pos, r.vel + dir * metis::kBoltSpeed, r.vel});
    w.addRemoteShot({2, 77, Weapon::Plasma, w.time, r.pos, r.vel + dir * metis::kBoltSpeed, r.vel});   // duplicate ignored
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < 120; ++i) w.step(1.0 / 240, c);
    CHECK(w.outReports.size() == 1);
    CHECK(!w.outReports.empty() && w.outReports[0].fromVictim && w.outReports[0].shooter == 2 && w.outReports[0].shot == 77);
}

static void testDryTankMeansNoRcs() {
    QuietWorld w;
    w.ship.prop = 0;
    w.ship.w = {0.3, 0, 0};
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < 240 * 2; ++i) w.step(1.0 / 240, c);
    CHECK(w.ship.tel.dry);
    CHECK(norm(w.ship.w) > 0.25);   // nothing to stop the spin with
    CHECK(w.ship.tel.rcsThrust == 0);
}

static void testGimbalLockPointsBodyAtAim() {
    QuietWorld w;
    Controls c = holdAttitude(w.ship);
    c.gimbalLocked = true;
    c.podTarget = w.ship.q * Quat::fromAxisAngle({0, 1, 0}, 40 * kDeg);
    for (int i = 0; i < 240 * 4; ++i) w.step(1.0 / 240, c);
    const Vec3 aim = c.podTarget.rotate({0, 0, 1});
    CHECK(dot(w.ship.bodyForward(), aim) > std::cos(1 * kDeg));    // body on the aim
    CHECK(dot(w.ship.podForward(), aim) > std::cos(1 * kDeg));     // pod centred on the body
    CHECK(norm(eulerXYZ(w.ship.q.conj() * w.ship.qPod)) < 2 * kDeg);
}

static void testEjectRespawnsWithoutCredit() {
    QuietWorld w;
    w.eject();
    CHECK(!w.self.alive);
    CHECK(w.self.deaths == 1);
    CHECK(w.self.kills == 0);
    CHECK(w.integrity.empty() || w.integrity[0].victimReports == 0);   // not a damage report to reconcile
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < int(240 * (kShipRespawnDelay + 0.2)); ++i) w.step(1.0 / 240, c);
    CHECK(w.self.alive);
    CHECK_NEAR(w.ship.prop, metis::kPropMax, 1e-9);   // fresh ship, full tank
}

static void testShotsLeaveTheMuzzle() {
    // A bolt's drawn origin must stay on the muzzle as the ship flies on at orbital speed.
    QuietWorld w;
    Controls c = holdAttitude(w.ship);
    c.fire = true;
    for (int i = 0; i < 3; ++i) w.step(1.0 / 240, c);
    CHECK(!w.bolts.empty());
    for (const Bolt& b : w.bolts) {
        const Vec3 muzzleNow = b.origin + b.originVel * b.age;
        const Vec3 m0 = w.ship.bodyOrigin() + w.ship.qPod.rotate(metis::kMuzzle[0]);
        const Vec3 m1 = w.ship.bodyOrigin() + w.ship.qPod.rotate(metis::kMuzzle[1]);
        CHECK(std::min(norm(muzzleNow - m0), norm(muzzleNow - m1)) < 0.05);
    }
}

// Ephemeris: dates, Jupiter's orbit, Io's period, and the world geometry built on them.
static void testEphemeris() {
    CHECK_NEAR(ephem::julianDate(2000, 1, 1, 12), 2451545.0, 1e-9);
    CHECK_NEAR(ephem::julianDate(2026, 12, 25, 15), ephem::kGameEpoch, 1e-9);
    // Jupiter: 4.95-5.46 AU from the Sun; at the 2026-01-10 opposition it lies opposite the Sun from
    // Earth, at heliocentric longitude ~110 deg.
    const Vec3 j = ephem::jupiterHeliocentric(ephem::julianDate(2026, 1, 10, 0));
    CHECK(norm(j) > 4.9 * ephem::kAU && norm(j) < 5.5 * ephem::kAU);
    CHECK_NEAR(std::atan2(j.y, j.x) / kDeg, 110.0, 2.0);
    // Io's mean motion: one orbit per 1.769 days
    const double l0 = ephem::ioLongitude(ephem::kGameEpoch), l1 = ephem::ioLongitude(ephem::kGameEpoch + env::kIoPeriod / 86400.0);
    CHECK_NEAR(std::remainder(l1 - l0, 2 * kPi), 0.0, 1e-3);

    QuietWorld w;
    CHECK_NEAR(norm(w.sunDir), 1.0, 1e-12);
    CHECK_NEAR(norm(w.jupiterPos()), env::kIoOrbitRadius, 1.0);
    CHECK_NEAR(w.jupiterPos().y, 0.0, 1e-6);
    // At the epoch Jupiter is near half phase seen from Io (Sun-Io-Jupiter ~90 deg), so Io is sunlit.
    const double a0 = std::acos(dot(w.sunDir, normalized(w.jupiterPos()))) / kDeg;
    CHECK(a0 > 70 && a0 < 110);
    // Io is tidally locked: its longitude 0 (+X of its texture frame) always faces Jupiter.
    for (double t : {0.0, 20000.0, 90000.0}) {
        w.time = t;
        const double r = w.ioRotation();
        const Vec3 meridian{std::cos(r), 0, -std::sin(r)};   // +X rotated about +Y
        CHECK(dot(meridian, normalized(w.jupiterPos())) > 0.9999);
    }
    // Io passes through Jupiter's shadow once per orbit: the Sun lines up behind Jupiter.
    double minAngle = 180;
    for (double t = 0; t < env::kIoPeriod; t += 60) {
        w.time = t;
        const double jd = w.jd();
        const Vec3 sun = normalized(-ephem::eclipticToWorld(ephem::jupiterHeliocentric(jd) + ephem::ioJovicentric(jd)));
        minAngle = std::min(minAngle, std::acos(std::clamp(dot(sun, normalized(w.jupiterPos())), -1.0, 1.0)) / kDeg);
    }
    CHECK(minAngle < 4.0);   // Jupiter's disc is ~9.7 deg in radius from Io
    // Orbits run counterclockwise seen from +Y (ecliptic north).
    w.time = 0; const Vec3 p0 = -w.jupiterPos();
    w.time = 1000; const Vec3 p1 = -w.jupiterPos();
    CHECK(cross(p0, p1).y > 0);
}

// Falling into Jupiter ends the flight (it used to fall through the centre); it is not a kill.
static void testJupiterIsFatal() {
    QuietWorld w;
    const Vec3 j = w.jupiterPos();
    CHECK(w.insideJupiter(j + Vec3{env::kRJupiter * 0.99, 0, 0}));
    CHECK(!w.insideJupiter(j + Vec3{0, env::kRJupiterPolar * 1.01, 0}));   // oblate: the pole is lower
    CHECK(w.insideJupiter(j + Vec3{0, env::kRJupiterPolar * 0.99, 0}));
    CHECK(!w.insideJupiter({0, env::kRIo + 300e3, 0}));
    // Put the ship 50 km above the cloud tops, falling in at 55 km/s.
    const Vec3 out = normalized(-j);
    w.ship.reset(j + out * (env::kRJupiter + 50e3), w.ship.vel * 0 - out * 55000, Quat{});
    const int kills = w.self.kills;
    for (int i = 0; i < 240 * 3 && w.self.alive; ++i) w.step(1.0 / 240, holdAttitude(w.ship));
    CHECK(!w.self.alive);
    bool jupiter = false;
    for (const GameEvent& e : w.events) jupiter |= e.type == EventType::Kill && e.shooter == kJupiterId && e.victim == w.localId;
    CHECK(jupiter);
    CHECK(w.self.kills == kills);
}

int main() {
    testQuaternions();
    testJupiterIsFatal();
    testEphemeris();
    testMassModel();
    testAllocatorPureTorque();
    testOrbitStaysCircular();
    testBodyAlignsAndBurns();
    testRatesAreNulled();
    testPodSnapIsCompensated();
    testInhibit();
    testFullThrustTowardAim();
    testDroneWaves();
    testDroneCrashNotCounted();
    testDroneLoitersThenEngages();
    testDroneAvoidsIo();
    testRespawnClearOfThreats();
    testZoneAheadOfMotion();
    testRespawnBesideAlly();
    testZoneCheapestForGroup();
    testFactions();
    testCoilgunRecoilAndAmmo();
    testDualReportReconciliation();
    testPlayerKillAndRespawn();
    testRemoteShotsHitVictimExactly();
    testDryTankMeansNoRcs();
    testGimbalLockPointsBodyAtAim();
    testEjectRespawnsWithoutCredit();
    testShotsLeaveTheMuzzle();
    if (g_failures == 0) std::printf("All core tests passed.\n");
    return g_failures == 0 ? 0 : 1;
}
