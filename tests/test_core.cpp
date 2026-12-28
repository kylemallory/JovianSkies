// Core physics and flight-computer tests. Plain asserts; returns non-zero on failure.

#include "core/Allocator.h"
#include "core/Constants.h"
#include "core/Ephemeris.h"
#include "core/Navigation.h"
#include "core/Terrain.h"
#include "core/World.h"

#include <chrono>

#include <cstdio>
#include <vector>
#include <string>
#include <algorithm>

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

// Jupiter's atmosphere: high up nothing; skimming heats the ship and slows it; diving in burns it up
// over a few seconds (a window to climb out), well before the cloud tops. Never a kill.
static void testJupiterAtmosphere() {
    QuietWorld w;
    const Vec3 j = w.jupiterPos();
    CHECK(w.insideJupiter(j + Vec3{env::kRJupiter * 0.99, 0, 0}));
    CHECK(!w.insideJupiter(j + Vec3{0, env::kRJupiterPolar * 1.01, 0}));   // oblate: the pole is lower
    CHECK(w.insideJupiter(j + Vec3{0, env::kRJupiterPolar * 0.99, 0}));
    const Vec3 out = normalized(-j);                    // the equator side facing Io
    const double wJ = 2 * kPi / env::kJupiterDay;
    auto airAt = [&](const Vec3& p) { const Vec3 d = p - j; return w.bodyVel(kJupiter) + Vec3{wJ * d.z, 0, -wJ * d.x}; };
    // 2,000 km up: no atmosphere
    {
        Ship s = w.ship; s.pos = j + out * (env::kRJupiter + 2000e3); s.vel = airAt(s.pos) + Vec3{0, 0, 30000}; s.heat = 0;
        double burn = 0;
        CHECK(!w.applyAtmosphere(s, burn, 0.1).inside && s.heat == 0);
    }
    // Skimming at 250 km, 40 km/s through the air: noticeable heating and drag, survivable for a while
    {
        Ship s = w.ship; s.pos = j + out * (env::kRJupiter + 250e3); s.heat = 0;
        const Vec3 along = normalized(cross(Vec3{0, 1, 0}, out));
        s.vel = airAt(s.pos) + along * 40000;
        double burn = 0;
        const Vec3 v0 = s.vel;
        const Atmosphere a = w.applyAtmosphere(s, burn, 1.0);
        CHECK(a.inside && a.heatW > 1e6 && a.heatW < 5e9);
        CHECK(a.dragG > 0.01 && norm(s.vel - airAt(s.pos)) < norm(v0 - airAt(s.pos)));
        CHECK(burn == 0);
    }
    // Diving straight in at 55 km/s from 600 km: destroyed by burning, not by reaching the cloud tops,
    // and not instantly
    w.ship.reset(j + out * (env::kRJupiter + 600e3), airAt(j + out * (env::kRJupiter + 600e3)) - out * 55000, Quat{});
    const int kills = w.self.kills;
    double firstHeat = -1, diedAt = -1, minAlt = 1e12;
    for (int i = 0; i < 240 * 30 && w.self.alive; ++i) {
        w.step(1.0 / 240, holdAttitude(w.ship));
        if (firstHeat < 0 && w.atmosphere.heatW > 1e6) firstHeat = w.time;
        minAlt = std::min(minAlt, w.atmosphere.altitude);
        if (!w.self.alive) diedAt = w.time;
    }
    CHECK(!w.self.alive && diedAt > firstHeat + 1.0);   // at least a second between serious heating and death
    CHECK(minAlt > 0);                                   // burned up above the cloud tops
    bool jupiter = false;
    for (const GameEvent& e : w.events) jupiter |= e.type == EventType::Kill && e.shooter == kJupiterId && e.victim == w.localId;
    CHECK(jupiter && w.self.kills == kills);
    std::printf("  Jupiter dive at 55 km/s: serious heating %.1f s before burning up; lowest %.0f km above the cloud tops\n",
                diedAt - firstHeat, minAlt / 1000);
}

// The Galilean moons: orbits, velocities, gravity, spheres of influence, collisions.
static void testMoons() {
    QuietWorld w;
    for (int b : {kEuropa, kGanymede, kCallisto}) {
        const Vec3 rj = w.bodyPos(b) - w.jupiterPos();   // about Jupiter
        CHECK_NEAR(norm(rj), kBodyInfo[b].orbitRadius, 1.0);
        CHECK_NEAR(rj.y, 0.0, 1e-3);
        // Analytic velocity matches the change in position (central difference: Io's frame accelerates)
        w.time -= 5.0;
        const Vec3 p0 = w.bodyPos(b);
        w.time += 10.0;
        const Vec3 p1 = w.bodyPos(b);
        w.time -= 5.0;
        CHECK(norm((p1 - p0) / 10.0 - w.bodyVel(b)) < 0.002);
    }
    CHECK_NEAR(norm(w.bodyVel(kIo)), 0.0, 1e-9);
    // Europa's period: 3.551 days
    const double d0 = ephem::kGameEpoch - ephem::kMoonEpochJD;
    const double l0 = ephem::moonLongitude(kEuropa, d0), l1 = ephem::moonLongitude(kEuropa, d0 + 3.551181);
    CHECK_NEAR(std::remainder(l1 - l0, 2 * kPi), 0.0, 2e-3);
    // Near Europa, Europa dominates. Sampling equal heights on opposite sides cancels the frame's own
    // acceleration and the tide, leaving twice Europa's pull: 1.31 m/s^2 at the surface.
    const Vec3 e = w.bodyPos(kEuropa), up = normalized(e - w.jupiterPos());
    const double rs = kBodyInfo[kEuropa].radius + 1000;
    const Vec3 surface = e + up * rs;
    const double pull = dot(w.gravity(surface) - w.gravity(e - up * rs), -up) / 2;
    CHECK_NEAR(pull, kBodyInfo[kEuropa].mu / (rs * rs), 0.01);
    CHECK(w.dominantBody(surface) == kEuropa);
    CHECK(w.dominantBody({0, env::kRIo + 300e3, 0}) == kIo);
    CHECK(w.dominantBody((w.bodyPos(kIo) + w.bodyPos(kEuropa)) * 0.5) == kJupiter);   // between the moons
    // A circular orbit 100 km above Europa reads as such
    const double r = kBodyInfo[kEuropa].radius + 100e3, vc = std::sqrt(kBodyInfo[kEuropa].mu / r);
    const Vec3 side = normalized(cross(up, Vec3{0, 1, 0}));
    const World::OrbitInfo o = w.orbitAbout(e + up * r, w.bodyVel(kEuropa) + side * vc);
    CHECK(o.body == kEuropa && !o.escaping);
    CHECK_NEAR(o.altitude, 100e3, 1.0);
    CHECK_NEAR(o.periAlt, 100e3, 500.0);
    CHECK_NEAR(o.apoAlt, 100e3, 500.0);
    // Crashing into Europa ends the flight (shooter id -4), never a kill
    CHECK(w.insideBody(e + up * (kBodyInfo[kEuropa].radius - 10)) == kEuropa);
    w.ship.reset(e + up * (kBodyInfo[kEuropa].radius + 200), w.bodyVel(kEuropa) - up * 300, Quat{});
    for (int i = 0; i < 240 * 3 && w.self.alive; ++i) w.step(1.0 / 240, holdAttitude(w.ship));
    CHECK(!w.self.alive);
    bool europa = false;
    for (const GameEvent& ev : w.events) europa |= ev.type == EventType::Kill && ev.shooter == bodyShooterId(kEuropa);
    CHECK(europa);
    CHECK(isEnvironment(bodyShooterId(kCallisto)) && !isEnvironment(5));
    // The navigation-target reference frame: velocity relative to that body, wherever we are
    QuietWorld n;
    n.navBody = kEuropa;
    CHECK(norm(n.relativeVelocity(RefFrame::NavBody) - (n.ship.vel - n.bodyVel(kEuropa))) < 1e-9);
    n.navBody = -1;   // none set: the dominant body
    CHECK(norm(n.relativeVelocity(RefFrame::NavBody) - n.relativeVelocity(RefFrame::IoCentered)) < 1e-9);
}

// Terrain: deterministic, continuous, bounded, distinct per moon and seed; collisions follow it.
static void testTerrain() {
    const Vec3 d = normalized(Vec3{0.3, 0.5, -0.8});
    for (int b : {kIo, kEuropa, kGanymede, kCallisto}) {
        const double h = terrain::height(b, d, 42);
        CHECK(h == terrain::height(b, d, 42));                                  // deterministic
        CHECK(h != terrain::height(b, d, 43));                                  // the seed matters
        const Vec3 d2 = normalized(d + Vec3{1e-7, 0, 0});                       // ~0.2 m away
        CHECK(std::fabs(terrain::height(b, d2, 42) - h) < 5.0);                 // continuous
    }
    CHECK(terrain::height(kJupiter, d, 42) == 0);
    // Relief: within bounds; Callisto far rougher than Europa
    auto spread = [](int b) {
        double lo = 1e9, hi = -1e9, sum2 = 0;
        int n = 0;
        for (int i = 0; i < 4000; ++i) {
            const double z = -1 + 2 * ((i * 0.618034) - std::floor(i * 0.618034)), ph = i * 2.39996;
            const double rr = std::sqrt(1 - z * z);
            const double h = terrain::height(b, {rr * std::cos(ph), z, rr * std::sin(ph)}, 7);
            lo = std::min(lo, h); hi = std::max(hi, h); sum2 += h * h; ++n;
        }
        CHECK(lo > -terrain::maxRelief(b) && hi < terrain::maxRelief(b));
        return std::sqrt(sum2 / n);
    };
    const double sIo = spread(kIo), sEu = spread(kEuropa), sGa = spread(kGanymede), sCa = spread(kCallisto);
    CHECK(sEu < sGa && sEu < sCa && sEu < sIo);
    std::printf("  terrain RMS relief: Io %.0f m, Europa %.0f m, Ganymede %.0f m, Callisto %.0f m\n", sIo, sEu, sGa, sCa);
    // Collisions follow the ground, which turns with the moon
    QuietWorld w;
    const Vec3 c = w.bodyPos(kCallisto), up = normalized(c - w.jupiterPos());
    const double g = w.groundRadius(kCallisto, c + up * 3e6);
    CHECK(w.insideBody(c + up * (g - 1)) == kCallisto && w.insideBody(c + up * (g + 1)) == -1);
    CHECK_NEAR(w.heightAboveGround(c + up * (g + 250)), 250, 1e-3);
    w.time += 3600;   // an hour later Callisto has turned: the same world direction sees other ground
    CHECK(std::fabs(w.groundRadius(kCallisto, w.bodyPos(kCallisto) + up * 3e6) - g) > 1e-6);
    // Speed: patches need ~1,000 heights each
    const auto t0 = std::chrono::steady_clock::now();
    double acc = 0;
    for (int i = 0; i < 20000; ++i) acc += terrain::height(kCallisto, normalized(Vec3{std::sin(i * 0.1), std::cos(i * 0.37), 0.5}), 1);
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 20000;
    std::printf("  terrain height: %.1f us per sample (Callisto, the most expensive)%s\n", us, acc == 12345 ? "!" : "");
}

// Jupiter as a destination, and the gates (planned burns): from Io's parking orbit down to a 100,000 km
// orbit around Jupiter, with the plan's gates making sense before and during the flight.
static void testJupiterAndGates() {
    QuietWorld w;
    w.coastFast = true;
    const double r = env::kRIo + 300e3;
    w.ship.reset({0, 0, r}, {std::sqrt(env::kMuIo / r), 0, 0}, Quat{});
    nav::Autopilot ap;
    ap.engage(w, kJupiter, 100000e3);
    CHECK(ap.phase() == nav::Autopilot::Phase::Wait && ap.plan().ok && ap.plan().aimFixed);
    CHECK(ap.plan().tDepart - w.time < 120);                      // Jupiter is the centre: no window to wait for
    CHECK(ap.plan().dv() > 6000 && ap.plan().dv() < 11000);      // ~3.2 km/s out of Io, ~5.2 km/s into orbit
    // One gate: the next action. Before departure it's the departure burn (COAST to it), with a burn time and a
    // direction; it holds still while we coast (no thrust), counting down
    Controls warm = holdAttitude(w.ship);
    ap.control(w, warm);   // (the guidance picks the departure point on its first look)
    const nav::Gate g0 = ap.nextGate(w);
    CHECK(g0.name == "departure" && !g0.burnNow && g0.tIgnite > w.time && g0.tCutoff - g0.tIgnite > 30 && norm(g0.dir) > 0.99);
    CHECK(ap.gates(w).size() == 1);
    double insertionPlanned = -1, insertionActual = -1, lastIgn = g0.tIgnite;
    int jumps = 0;
    int steps = 0;
    for (; steps < 240 * 20 * 3600 && w.self.alive && ap.active(); ++steps) {
        Controls c = holdAttitude(w.ship);
        ap.control(w, c);
        w.step(1.0 / 240, c);
        if (insertionActual < 0 && ap.phase() == nav::Autopilot::Phase::Arrive && ap.burning()) insertionActual = w.time;
        if (steps % 240 == 0) {   // once a second: the gate's ignition time shouldn't wander while we coast to it
            const nav::Gate g = ap.nextGate(w);
            if (!g.burnNow && g.name == "departure") { if (std::fabs(g.tIgnite - lastIgn) > 30) ++jumps; lastIgn = g.tIgnite; }
            if (insertionPlanned < 0 && (g.name == "orbit insertion" || g.name == "retro-burn into orbit")) insertionPlanned = g.tIgnite;
        }
    }
    const World::OrbitInfo o = w.orbitAbout(w.ship.pos, w.ship.vel);
    std::printf("  Io -> Jupiter: %s after %.1f h using %.0f kg; orbit %.0f x %.0f km; insertion burn %.1f min from the first plan's gate\n",
                ap.status().c_str(), steps / 240.0 / 3600, 8000 - w.ship.prop, o.periAlt / 1e3, o.apoAlt / 1e3, (insertionActual - insertionPlanned) / 60);
    CHECK(w.self.alive && ap.phase() == nav::Autopilot::Phase::Done && o.body == kJupiter);
    const double tol = 0.02 * (env::kRJupiter + 100000e3) + 50e3;   // "in orbit": both within 2% of the orbit's radius
    CHECK(std::fabs(o.periAlt - 100000e3) < tol && std::fabs(o.apoAlt - 100000e3) < tol);
    CHECK(8000 - w.ship.prop < 4500);
    CHECK(std::fabs(insertionActual - insertionPlanned) < 40 * 60);   // the insertion gate, first shown after departure, was right to within 40 min
    CHECK(jumps <= 2);                                                  // the departure countdown held steady
}

// Time warp's coasting shortcut: a settled ship coasts exactly as the full step would move it.
// Waiting days for a window under 1000x warp, the autopilot runs every step: it must not re-predict the whole
// wait each time (it did, every 2 s of game time, and held 1000x down to ~100x).
static void testWaitingIsCheap() {
    World w; w.dronesEnabled = false; w.reset(); w.coastFast = true;
    nav::Autopilot ap; ap.engage(w, kEuropa, 300e3);
    CHECK(ap.phase() == nav::Autopilot::Phase::Wait);
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 5000; ++i) {
        Controls c; c.podTarget = w.ship.qPod;
        ap.control(w, c);
        w.step(10.0 / 240, c);   // the long steps 1000x warp takes
    }
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 5000;
    CHECK(ap.phase() == nav::Autopilot::Phase::Wait);
    CHECK(us < 50);   // was ~360 us
    std::printf("  waiting for a window: %.1f us per step (autopilot + physics)\n", us);
}

static void testCoastShortcut() {
    QuietWorld a, b;
    for (World* w : {&a, &b}) w->ship.reset({0, 0, env::kRIo + 300e3}, {1676, 0, 20}, Quat{});
    for (int i = 0; i < 240 * 5; ++i) { a.step(1.0 / 240, holdAttitude(a.ship)); b.step(1.0 / 240, holdAttitude(b.ship)); }   // settle
    b.coastFast = true;
    CHECK(b.ship.settled(holdAttitude(b.ship)));
    for (int i = 0; i < 240 * 600; ++i) { a.step(1.0 / 240, holdAttitude(a.ship)); b.step(1.0 / 240, holdAttitude(b.ship)); }
    std::printf("  coasting shortcut vs full step after 10 min: %.3f m\n", norm(a.ship.pos - b.ship.pos));
    CHECK(norm(a.ship.pos - b.ship.pos) < 1.0);
    Controls thrust = holdAttitude(b.ship);
    thrust.thrustCmd = {0, 0, 1};
    CHECK(!b.ship.settled(thrust));   // any thrust: the full model
    // Without RCS assist, a burn that needs the body to swing round spends nothing until it's aligned
    {
        QuietWorld r;
        r.ship.reset({0, 0, env::kRIo + 300e3}, {1676, 0, 0}, Quat{});
        for (int i = 0; i < 240 * 3; ++i) r.step(1.0 / 240, holdAttitude(r.ship));
        Controls c = holdAttitude(r.ship);
        c.useWorldThrust = true;
        c.thrustWorld = -r.ship.q.rotate({0, 0, 1});   // straight behind: a half turn first
        c.rcsAssist = false;
        c.bodyRateMax = 0.3;   // the autopilot's unhurried turn
        const double p0 = r.ship.prop;
        double firstBurn = -1;
        for (int i = 0; i < 240 * 30 && firstBurn < 0; ++i) { r.step(1.0 / 240, c); if (r.ship.tel.burning) firstBurn = i / 240.0; }
        const double used = p0 - r.ship.prop;
        std::printf("  half turn before a main-drive burn: %.1f s, %.2f kg (attitude jets only)\n", firstBurn, used);
        CHECK(firstBurn > 0 && used < 5.0);
    }
}

// Navigation: Lambert, the transfer planner, prediction, and the autopilot flying a departure and an arrival.
static void testNavigation() {
    const double muJ = kBodyInfo[kJupiter].mu;
    // Lambert: integrate the solution under two-body gravity and land on r2
    {
        const Vec3 r1{421.7e6, 0, 0}, r2{-300e6, 0, -560e6};
        const double tof = 1.1e5;
        const nav::Lambert l = nav::lambert(r1, r2, tof, muJ);
        CHECK(l.ok);
        Vec3 p = r1, v = l.v1;
        const int n = 200000;
        const double dt = tof / n;
        for (int i = 0; i < n; ++i) {   // RK2 midpoint is plenty at this step
            const Vec3 a1 = p * (-muJ / std::pow(norm(p), 3));
            const Vec3 pm = p + v * (dt / 2), vm = v + a1 * (dt / 2);
            p += vm * dt;
            v += pm * (-muJ / std::pow(norm(pm), 3)) * dt;
        }
        CHECK(norm(p - r2) < 2000);           // 2 km after 560,000 km
        CHECK(norm(v - l.v2) < 0.1);
        CHECK(cross(r1, l.v1).y > 0);         // prograde, like the moons
    }
    // Planner: Io to Europa costs about what Hohmann says (v_inf ~1.9 km/s each end) and departs within a synodic period
    QuietWorld w;
    w.ship.reset({0, 0, env::kRIo + 300e3}, {std::sqrt(env::kMuIo / (env::kRIo + 300e3)), 0, 0}, Quat{});
    const nav::Transfer t = nav::planTransfer(w, kEuropa, w.time, 300e3, 300e3);
    CHECK(t.ok && t.from == kIo && t.to == kEuropa);
    const double r1 = kBodyInfo[kIo].orbitRadius, r2 = kBodyInfo[kEuropa].orbitRadius;
    const double vInfH = std::sqrt(muJ / r1) * (std::sqrt(2 * r2 / (r1 + r2)) - 1);
    CHECK(t.vInfDepart < vInfH * 1.25 && t.vInfDepart > vInfH * 0.8);
    CHECK(t.tDepart >= w.time && t.tDepart < w.time + 3.6 * 86400);
    std::printf("  Io -> Europa: depart in %.1f h, flight %.1f h, v_inf %.0f / %.0f m/s, delta-v %.0f + %.0f m/s (Hohmann v_inf %.0f)\n",
                (t.tDepart - w.time) / 3600, t.tof / 3600, t.vInfDepart, t.vInfArrive, t.dvDepart, t.dvArrive, vInfH);
    // Prediction matches the simulation itself (a coasting ship), and finds impacts
    {
        const double r = env::kRIo + 300e3;
        QuietWorld c;
        c.ship.reset({0, 0, r}, {std::sqrt(env::kMuIo / r), 0, 30}, Quat{});
        const Vec3 p0 = c.ship.pos, v0 = c.ship.vel;
        const double t0 = c.time;
        Vec3 dvThrust{};
        for (int i = 0; i < 240 * 1200; ++i) { c.step(1.0 / 240, holdAttitude(c.ship)); dvThrust += c.ship.tel.accel / 240.0; }
        std::printf("  thrust dv during coast: %.3f m/s\n", norm(dvThrust));
        const nav::Prediction pr = nav::predict(c, p0, v0, t0, 1200, 2);
        CHECK(pr.hitBody < 0);
        std::printf("  prediction vs simulation after 20 min: %.1f m\n", norm(pr.points.back() - c.ship.pos));
        CHECK(norm(pr.points.back() - c.ship.pos) < 200);
        const nav::Prediction down = nav::predict(w, {0, 0, r}, {0, 0, -500}, w.time, 7000, 50);
        CHECK(down.hitBody == kIo);
    }
    // The autopilot flies the departure: afterwards the ballistic path passes inside Europa's sphere of influence
    {
        nav::Autopilot ap;
        w.time = t.tDepart - 600;   // skip most of the wait
        w.ship.reset({0, 0, env::kRIo + 300e3}, {std::sqrt(env::kMuIo / (env::kRIo + 300e3)), 0, 0}, Quat{});
        ap.engage(w, kEuropa, 300e3, &t);
        CHECK(ap.phase() == nav::Autopilot::Phase::Wait && ap.plan().tDepart - w.time < 3600);
        const double prop0 = w.ship.prop;
        int steps = 0;
        for (; steps < 240 * 4 * 3600 && w.self.alive && ap.phase() != nav::Autopilot::Phase::Coast; ++steps) {
            Controls c = holdAttitude(w.ship);
            ap.control(w, c);
            w.step(1.0 / 240, c);
        }
        CHECK(w.self.alive && ap.phase() == nav::Autopilot::Phase::Coast);
        {
            const nav::Prediction p2 = nav::predict(w, w.ship.pos, w.ship.vel, w.time, ap.arrivalTime() - w.time, 2, -1, kEuropa);
            std::printf("    burn end t+%.0f: |v rel Io| %.0f m/s at r %.0f km, togain %.1f; ballistic hit %d\n", steps / 240.0, norm(w.ship.vel), norm(w.ship.pos) / 1000, ap.toGain(), p2.hitBody);
        }
        // Corrections continue while Io's gravity drags on us: fly on until we've left its sphere of influence
        int out = 0;
        for (; steps < 240 * 6 * 3600 && w.self.alive && out < 240 * 300; ++steps) {
            Controls c = holdAttitude(w.ship);
            ap.control(w, c);
            w.step(1.0 / 240, c);
            if (norm(w.ship.pos) > 3.2 * soiRadius(kIo) && !ap.burning()) ++out;
        }
        const nav::Prediction pr = nav::predict(w, w.ship.pos, w.ship.vel, w.time, ap.arrivalTime() - w.time + 3 * 3600, 400, kEuropa);
        std::printf("    end: %s, r from Io %.0f km, hit %d, phase %s\n", ap.status().c_str(), norm(w.ship.pos) / 1000, pr.hitBody, nav::Autopilot::phaseName(ap.phase()));
        std::printf("  departure and escape flown in %.0f s using %.0f kg; predicted closest approach to Europa %.0f km (sphere of influence %.0f km)\n",
                    steps / 240.0, prop0 - w.ship.prop, pr.closestTarget / 1000, soiRadius(kEuropa) / 1000);
        CHECK(pr.hitBody < 0 || pr.hitBody == kEuropa);
        CHECK(pr.closestTarget < soiRadius(kEuropa));
        CHECK(prop0 - w.ship.prop < 2500);   // ~1.35 km/s of departure delta-v plus losses to Io's gravity
    }
    // Arrival: from 8,000 km out (inside the sphere of influence), drifting, the autopilot settles into a 300 km orbit around Europa
    {
        QuietWorld a;
        const Vec3 e = a.bodyPos(kEuropa), out = normalized(e - a.jupiterPos());
        a.ship.reset(e + normalized(out + Vec3{0, 0.2, 0.5}) * 8000e3, a.bodyVel(kEuropa) + Vec3{400, -100, 900}, Quat{});
        nav::Autopilot ap;
        ap.engage(a, kEuropa, 300e3);
        CHECK(ap.phase() == nav::Autopilot::Phase::Arrive);
        int steps = 0;
        for (; steps < 240 * 10 * 3600 && a.self.alive && ap.active(); ++steps) {
            Controls c = holdAttitude(a.ship);
            ap.control(a, c);
            a.step(1.0 / 240, c);
        }
        const World::OrbitInfo o = a.orbitAbout(a.ship.pos, a.ship.vel);
        std::printf("  arrival: %s after %.0f min using %.0f kg; orbit %.0f x %.0f km\n", ap.status().c_str(), steps / 240.0 / 60, 8000 - a.ship.prop, o.periAlt / 1000, o.apoAlt / 1000);
        CHECK(8000 - a.ship.prop < 1500);
        CHECK(a.self.alive && ap.phase() == nav::Autopilot::Phase::Done);
        CHECK(o.body == kEuropa && o.periAlt > 250e3 && o.apoAlt < 350e3);
    }
    // Head-on arrival: straight at Europa's centre at 1.85 km/s from the edge of its sphere of influence. Radial thrust
    // can't move periapsis there; the trim must go sideways and be sized sanely (it once froze a 10 km/s "trim" and
    // emptied the tank), and the autopilot still settles into orbit.
    {
        QuietWorld a;
        const Vec3 e = a.bodyPos(kEuropa), out = normalized(e - a.jupiterPos());
        const Vec3 side = normalized(cross(Vec3{0, 1, 0}, out));
        a.ship.reset(e + side * 9600e3, a.bodyVel(kEuropa) - side * 1850, Quat{});
        nav::Autopilot ap;
        ap.engage(a, kEuropa, 300e3);
        const nav::Gate g0 = ap.nextGate(a);
        CHECK(g0.dv > 100 && g0.dv < 1500);   // ~600 m/s sideways (10 km/s from the gradient estimate)
        int steps = 0;
        for (; steps < 240 * 10 * 3600 && a.self.alive && ap.active(); ++steps) {
            Controls c = holdAttitude(a.ship);
            ap.control(a, c);
            a.step(1.0 / 240, c);
        }
        const World::OrbitInfo o = a.orbitAbout(a.ship.pos, a.ship.vel);
        std::printf("  head-on arrival: first trim %.0f m/s; %s using %.0f kg; orbit %.0f x %.0f km\n", g0.dv, ap.status().c_str(), 8000 - a.ship.prop, o.periAlt / 1000, o.apoAlt / 1000);
        CHECK(a.self.alive && ap.phase() == nav::Autopilot::Phase::Done);
        CHECK(8000 - a.ship.prop < 2500);
        CHECK(o.body == kEuropa && o.periAlt > 250e3 && o.apoAlt < 350e3);
    }
}

// Tiers: fast runs after every build (keep it to seconds), commit before committing, flight (the autopilot trips) only
// when asked. `sj_core_tests [fast|commit|commit_only|flight|all] [name...]`; with no tier, fast + commit.
enum class Tier { Fast, Commit, Flight };

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // progress shows as it happens, even into a file
    struct Test { const char* name; void (*fn)(); Tier tier; };
    const Test tests[] = {
        {"testQuaternions", testQuaternions, Tier::Fast},
        {"testMoons", testMoons, Tier::Fast},
        {"testTerrain", testTerrain, Tier::Fast},
        {"testWaitingIsCheap", testWaitingIsCheap, Tier::Fast},
        {"testCoastShortcut", testCoastShortcut, Tier::Fast},
        {"testJupiterAndGates", testJupiterAndGates, Tier::Flight},
        {"testNavigation", testNavigation, Tier::Flight},
        {"testJupiterAtmosphere", testJupiterAtmosphere, Tier::Fast},
        {"testEphemeris", testEphemeris, Tier::Fast},
        {"testMassModel", testMassModel, Tier::Fast},
        {"testAllocatorPureTorque", testAllocatorPureTorque, Tier::Fast},
        {"testOrbitStaysCircular", testOrbitStaysCircular, Tier::Fast},
        {"testBodyAlignsAndBurns", testBodyAlignsAndBurns, Tier::Fast},
        {"testRatesAreNulled", testRatesAreNulled, Tier::Fast},
        {"testPodSnapIsCompensated", testPodSnapIsCompensated, Tier::Fast},
        {"testInhibit", testInhibit, Tier::Fast},
        {"testFullThrustTowardAim", testFullThrustTowardAim, Tier::Fast},
        {"testDroneWaves", testDroneWaves, Tier::Fast},
        {"testDroneCrashNotCounted", testDroneCrashNotCounted, Tier::Fast},
        {"testDroneLoitersThenEngages", testDroneLoitersThenEngages, Tier::Fast},
        {"testDroneAvoidsIo", testDroneAvoidsIo, Tier::Fast},
        {"testRespawnClearOfThreats", testRespawnClearOfThreats, Tier::Fast},
        {"testZoneAheadOfMotion", testZoneAheadOfMotion, Tier::Fast},
        {"testRespawnBesideAlly", testRespawnBesideAlly, Tier::Fast},
        {"testZoneCheapestForGroup", testZoneCheapestForGroup, Tier::Fast},
        {"testFactions", testFactions, Tier::Fast},
        {"testCoilgunRecoilAndAmmo", testCoilgunRecoilAndAmmo, Tier::Fast},
        {"testDualReportReconciliation", testDualReportReconciliation, Tier::Fast},
        {"testPlayerKillAndRespawn", testPlayerKillAndRespawn, Tier::Fast},
        {"testRemoteShotsHitVictimExactly", testRemoteShotsHitVictimExactly, Tier::Fast},
        {"testDryTankMeansNoRcs", testDryTankMeansNoRcs, Tier::Fast},
        {"testGimbalLockPointsBodyAtAim", testGimbalLockPointsBodyAtAim, Tier::Fast},
        {"testEjectRespawnsWithoutCredit", testEjectRespawnsWithoutCredit, Tier::Fast},
        {"testShotsLeaveTheMuzzle", testShotsLeaveTheMuzzle, Tier::Fast},
    };
    std::string tier = argc > 1 ? argv[1] : "commit";
    std::vector<std::string> only(argv + std::min(argc, 2), argv + argc);
    auto wanted = [&](const Test& t) {
        if (!only.empty()) return std::find(only.begin(), only.end(), t.name) != only.end();
        if (tier == "all") return true;
        if (tier == "fast") return t.tier == Tier::Fast;
        if (tier == "flight") return t.tier == Tier::Flight;
        if (tier == "commit_only") return t.tier == Tier::Commit;
        return t.tier != Tier::Flight;   // commit: fast + commit
    };
    if (tier != "fast" && tier != "commit" && tier != "commit_only" && tier != "flight" && tier != "all") { only.insert(only.begin(), tier); tier = "all"; }
    int ran = 0;
    for (const Test& t : tests) {
        if (!wanted(t)) continue;
        std::printf("%s ...\n", t.name);
        std::fflush(stdout);   // a stuck test shows by name
        const auto t0 = std::chrono::steady_clock::now();
        t.fn();
        std::printf("%s %.2f s\n", t.name, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        ++ran;
    }
    if (ran == 0) {   // an empty tier is fine; a name that matches nothing is a typo
        std::printf(only.empty() ? "No core tests in this tier yet.\n" : "No tests matched.\n");
        return only.empty() ? 0 : 1;
    }
    if (g_failures == 0) std::printf("All %d core tests passed (%s).\n", ran, tier.c_str());
    return g_failures == 0 ? 0 : 1;
}
