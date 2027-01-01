// Core physics and flight-computer tests. Plain asserts; returns non-zero on failure.

#include "core/Allocator.h"
#include "core/Conformance.h"
#include "core/Constants.h"
#include "core/Ephemeris.h"
#include "core/FlightAssist.h"
#include "core/FuelLink.h"
#include "core/LifeSupport.h"
#include "core/Navigation.h"
#include "core/Scenarios.h"
#include "core/TimeWarp.h"
#include "core/Terrain.h"
#include "core/World.h"

#include <chrono>

#include <cstdio>
#include <deque>
#include <functional>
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

// Thrust vectoring burns nothing, so it takes a torque it can supply before the nozzles do. Both used to carry the same
// small penalty, so the RCS kept a share of a burning drive's offset torque: Thebe's 5 s burn cost 138 kg against 108.
static void testAllocatorPrefersVectoring() {
    const MassProps mp = metis::massProps(metis::kPropMax, 1.0);
    std::vector<ActuatorColumn> cols;
    for (const Thruster& t : metis::rcsThrusters()) cols.push_back({t.force, cross(t.pos - mp.com, t.force), 0, t.fmax});
    const size_t nRcs = cols.size();
    const double tvc = 3.6e5;   // N m: a drive's vectoring range (1.56 MN x 0.23 m)
    cols.push_back({{}, {1, 0, 0}, -tvc, tvc});
    cols.push_back({{}, {0, 1, 0}, -tvc, tvc});
    const Vec3 tReq{2.2e5, 0, 0};   // 1.56 MN through a thrust line 0.14 m off the centre of mass
    std::vector<double> u;
    for (int step = 0; step < 240; ++step) u = allocate(cols, {}, tReq, 1.0 / 2e5, 3.0 / 1e6, 30, u);   // one second, warm-started as in flight
    double rcs = 0;
    for (size_t i = 0; i < nRcs; ++i) rcs += u[i];
    CHECK_NEAR(u[nRcs], tReq.x, 2e3);
    CHECK(rcs < 200);   // N, all nozzles together: next to nothing
    std::printf("  vectoring %.0f N m, RCS %.0f N total\n", u[nRcs], rcs);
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

// The pilot's oxygen and radiation dose: the belts' dose rate falls off outward from Io's orbit, and a minute in
// low Io orbit uses a minute's oxygen and adds a minute's (shielded) dose; a spawn refills and clears both.
static void testLifeSupport() {
    const double day = 86400, rj = env::kRJupiter;
    CHECK_NEAR(jovianDoseRate(5.9 * rj) * day, 36, 0.01);   // Io's orbit, unshielded
    CHECK_NEAR(jovianDoseRate(9.4 * rj) * day, 5.4, 0.001);  // Europa's
    CHECK(jovianDoseRate(4 * rj) > jovianDoseRate(5.9 * rj));
    CHECK(jovianDoseRate(15 * rj) > jovianDoseRate(26 * rj));
    CHECK(jovianDoseRate(60 * rj) == 0);
    QuietWorld w;
    CHECK_NEAR(w.ship.o2, kO2Reserve, 1e-12);
    CHECK(w.ship.dose == 0);
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < 240 * 60; ++i) w.step(1.0 / 240, c);
    CHECK_NEAR(w.ship.o2, kO2Reserve - 60 * kO2Use, 1e-9);
    const double rate = kPodShielding * jovianDoseRate(norm(w.ship.pos - w.bodyPos(kJupiter)));
    std::printf("  low Io orbit: %.1f mSv/h in the pod; %.3f mSv after a minute\n", rate * 3600e3, w.ship.dose * 1e3);
    CHECK_NEAR(w.ship.doseRate, rate, rate * 1e-3);
    CHECK_NEAR(w.ship.dose, 60 * rate, 60 * rate * 0.01);
    CHECK(rate * 3600 > 5e-3 && rate * 3600 < 30e-3);   // near Io: some mSv an hour behind the pod's shielding
    w.ship.reset(w.ship.pos, w.ship.vel, w.ship.q);
    CHECK_NEAR(w.ship.o2, kO2Reserve, 1e-12);
    CHECK(w.ship.dose == 0);
}

// Refuelling 2a: the link's countdown, the tether's pull, breakaway and the flow (design note "Refuelling 2a").
static void testFuelLink() {
    TetherSpec t;   // the 50 m hose
    const PortState sup{{0, 0, 0}, {0, 0, 0}};
    // Slack inside its length; past it, a pull towards the supplier that grows with stretch; damping never pushes apart.
    double ten = -1;
    CHECK(norm(tetherForce(t, sup, {{0, 0, 40}, {}}, &ten)) == 0 && ten == 0);
    const Vec3 f1 = tetherForce(t, sup, {{0, 0, 51}, {}}, &ten);
    CHECK_NEAR(f1.z, -t.stiffness, 1e-6);
    CHECK_NEAR(ten, t.stiffness, 1e-6);
    CHECK(tetherForce(t, sup, {{0, 0, 51}, {0, 0, 1}}).z < f1.z);         // opening: damping adds to the pull
    CHECK(tetherForce(t, sup, {{0, 0, 51}, {0, 0, -10}}).z == 0);         // closing fast: never a push

    // Linking: 3 s within reach and under 0.5 m/s; a fast pass restarts the count.
    FuelLink l;
    l.state = FuelLink::State::Linking;
    FuelNeeds needs;
    needs.room[Item::Water] = 1000; needs.stock[Item::Water] = 18000;
    needs.room[Item::CoilgunRounds] = 2; needs.stock[Item::CoilgunRounds] = 40;   // no oxygen wanted
    const double dt = 1.0 / 240;
    int linkedEvents = 0;
    for (int i = 0; i < 240 * 2; ++i) linkedEvents += stepFuelLink(l, t, sup, {{0, 0, 30}, {0, 0, 0.2}}, needs, dt).linkedNow;
    CHECK(l.state == FuelLink::State::Linking && l.count > 1.9);
    stepFuelLink(l, t, sup, {{0, 0, 30}, {0, 0, 0.8}}, needs, dt);       // too fast
    CHECK(l.count == 0);
    stepFuelLink(l, t, sup, {{0, 0, 60}, {}}, needs, dt);                 // out of reach
    CHECK(l.count == 0 && l.state == FuelLink::State::Linking);
    for (int i = 0; i < 240 * 3 + 2; ++i) linkedEvents += stepFuelLink(l, t, sup, {{0, 0, 30}, {}}, needs, dt).linkedNow;
    CHECK(l.state == FuelLink::State::Linked && linkedEvents == 1);

    // Flow: 25 kg/s until the receiver is full; a round every 4 s.
    double water = 0; int rounds = 0;
    FuelNeeds n = needs;
    for (int i = 0; i < 240 * 60 && l.state == FuelLink::State::Linked; ++i) {
        const FuelFlow f = stepFuelLink(l, t, sup, {{0, 0, 30}, {}}, n, dt);
        water += f.moved[Item::Water]; rounds += int(f.moved[Item::CoilgunRounds]);
        for (int k = 0; k < kItemCount; ++k) { n.room[k] -= f.moved[k]; n.stock[k] -= f.moved[k]; }
    }
    std::printf("  hose: %.0f kg and %d rounds, ended %d\n", water, rounds, int(l.ended));
    CHECK_NEAR(water, 1000, 1e-6);
    CHECK(rounds == 2);
    CHECK(l.state == FuelLink::State::Idle && l.ended == FuelLink::End::Full);
    CHECK_NEAR(n.stock[Item::Water], 17000, 1e-6);

    // Breakaway: past 3 m for half a second (a single late packet's worth doesn't), or past 6 m at once.
    FuelLink b; b.state = FuelLink::State::Linked;
    for (int i = 0; i < 24; ++i) stepFuelLink(b, t, sup, {{0, 0, 54}, {}}, needs, dt);   // 0.1 s over
    stepFuelLink(b, t, sup, {{0, 0, 51}, {}}, needs, dt);
    CHECK(b.state == FuelLink::State::Linked && b.over == 0);
    bool broke = false;
    for (int i = 0; i < 240 && !broke; ++i) broke = stepFuelLink(b, t, sup, {{0, 0, 54}, {}}, needs, dt).brokeNow;
    CHECK(broke && b.state == FuelLink::State::Broken && b.ended == FuelLink::End::Broke);
    FuelLink c; c.state = FuelLink::State::Linked;
    CHECK(stepFuelLink(c, t, sup, {{0, 0, 57}, {}}, needs, dt).brokeNow);

    // Two ships on the line: the receiver drifting off at 0.4 m/s is caught by the line, and the pull is shared, so the
    // pair's momentum is kept (no gravity, attitude held).
    Ship a, r;
    a.reset({0, 0, 0}, {0, 0, 0}, Quat{});
    r.reset({0, 0, 48}, {0, 0, 0.4}, Quat{});
    const auto none = [](const Vec3&) { return Vec3{}; };
    Controls ca = holdAttitude(a), cr = holdAttitude(r);
    FuelLink m; m.state = FuelLink::State::Linked;
    const double p0 = a.mp.mass * a.vel.z + r.mp.mass * r.vel.z;
    double maxStretch = 0;
    FuelNeeds lots; lots.room[Item::Water] = lots.stock[Item::Water] = 1e6;   // water only: the line stays up
    for (int i = 0; i < 240 * 20; ++i) {
        const PortState ps{a.pointWorld(a.mp.com), a.pointVel(a.mp.com)}, pr{r.pointWorld(r.mp.com), r.pointVel(r.mp.com)};
        const FuelFlow f = stepFuelLink(m, t, ps, pr, lots, dt);
        r.applyForce(f.force, r.mp.com);
        a.applyForce(-f.force, a.mp.com);
        a.step(dt, ca, none); r.step(dt, cr, none);
        maxStretch = std::max(maxStretch, m.stretch);
    }
    const double p1 = a.mp.mass * a.vel.z + r.mp.mass * r.vel.z;
    std::printf("  tethered pair: stretch peaked at %.2f m; closing at %.2f m/s after 20 s; momentum %.0f -> %.0f kg m/s\n",
                maxStretch, r.vel.z - a.vel.z, p0, p1);
    CHECK(m.state == FuelLink::State::Linked);
    CHECK(maxStretch > 0.05 && maxStretch < t.strain);
    CHECK(r.vel.z - a.vel.z < 0.4);
    CHECK_NEAR(p1, p0, 0.02 * p0);
}

// Refuelling from a drone tanker in the world: ask, the boom comes down, 3 s in tolerance, then water and a round flow
// until full. The tanker is neutral: not hostile, and shots don't hurt it.
// Test hulls for refuelling: the default hull with a drogue (a tanker) or a probe (a receiver).
static const ShipSpec& testTanker() {
    static ShipSpec tank = [] {
        ShipSpec t = defaultShipSpec();
        t.id = "test-tanker";
        t.cargoWater = 0.8 * t.propMax;
        Port d; d.id = "drogue"; d.type = Port::Type::FuelSupply; d.pos = {0, -3, -6}; d.dir = {0, 0, -1}; d.reach = 15; d.rate = 25;
        t.ports.push_back(d);
        return t;
    }();
    return tank;
}
static const ShipSpec& testReceiver() {
    static ShipSpec recv = [] {
        ShipSpec r = defaultShipSpec();
        r.id = "test-receiver";
        Port p; p.id = "probe"; p.type = Port::Type::Fuel; p.pos = {0, 1.5, 3}; p.dir = normalized(Vec3{0, 0.5, 0.87});
        r.ports.push_back(p);
        return r;
    }();
    return recv;
}

// A boom like the fighter's: swivel about the hull's normal, bend, a 3.4 m telescope on 1.4 m, a tip swivel and bend, the
// coupling's roll. root: the mount, its +Z out of the hull.
static BoomSpec testBoomChain(const Frame& root, double extLen) {
    BoomSpec b;
    b.root = root;
    auto link = [&](Vec3 at, int type, Vec3 axis, int ch, double scale) {
        BoomLink l; l.base = {at, Quat{}}; l.type = type; l.axis = axis; l.channel = ch; l.scale = scale; b.links.push_back(l); };
    link({0, 0, 0.2}, 1, {0, 0, 1}, kBaseSwivel, 1);
    link({0, 0, 0}, 1, {1, 0, 0}, kBaseBend, 1);   // bend 0: along the mount's +Z (out of the hull); +90 tips it over towards the mount's -Y
    link({0, 0, 1.4}, 2, {0, 0, 1}, kExtension, extLen);
    link({0, 0, 0}, 1, {0, 0, 1}, kTipSwivel, 1);
    link({0, 0, 0}, 1, {1, 0, 0}, kTipBend, 1);
    link({0, 0, 0.1}, 1, {0, 0, 1}, kTipRoll, 1);
    b.face = {{0, 0, 0.087}, Quat{}};
    b.extLength = extLen;
    b.lo = {-180, -105, 0, -180, -90, -60};
    b.hi = {180, 105, 1, 180, 90, 60};
    return b;
}
static const ShipSpec& testBoomReceiver() {
    static ShipSpec recv = [] {
        ShipSpec r = testReceiver();
        r.id = "test-boom-receiver";
        // The mount on the dorsal hull, +Z up: out is bent 90 (straight ahead along the hull's +Z), stowed -90 (back)
        r.boom = testBoomChain({{0, 1.2, 1}, Quat::fromBasis({1, 0, 0}, {0, 0, -1}, {0, 1, 0})}, 3.4);
        r.boom.stowed = {0, -90, 0, 0, 0, 0};
        r.boom.out = {0, 90, 0.8, 0, 0, 0};   // telescope travel left both ways
        r.boom.port = 0;
        return r;
    }();
    return recv;
}
static const ShipSpec& testBoomTanker() {
    static ShipSpec tank = [] {
        ShipSpec t = testTanker();
        t.id = "test-boom-tanker";
        // Hanging under the hull and presented lowered (bend 50) and extended
        t.boom = testBoomChain({{0, -1.5, -4}, Quat::fromBasis({-1, 0, 0}, {0, 0, -1}, {0, -1, 0})}, 14.9);
        t.boom.stowed = {0, 90, 0, 0, 0, 0};
        t.boom.out = {0, 50, 1, 0, 0, 0};
        t.boom.port = 0;
        t.ports[0].reach = 20;
        return t;
    }();
    return tank;
}

static const ShipSpec& testDepot() {
    static ShipSpec dep = [] {
        ShipSpec d = defaultShipSpec();
        d.id = "test-depot";
        d.station = true;
        d.cargoWater = d.propMax;
        Port h; h.id = "hose"; h.type = Port::Type::FuelSupply; h.pos = {0, -3, 0}; h.dir = {0, -1, 0}; h.reach = 50; h.rate = 40;
        d.ports.push_back(h);
        return d;
    }();
    return dep;
}

static void testTankerRefuel() {
    const ShipSpec& tank = testTanker();
    const ShipSpec& recv = testReceiver();
    QuietWorld w;
    w.ship.setSpec(recv);
    w.ship.reset(w.ship.pos, w.ship.vel, w.ship.q);
    CHECK(w.refuelToggle() == "no tanker or depot within 5 km");
    w.tankerHull = &tank;
    const Vec3 probe = w.ship.pointWorld(recv.ports[0].pos);
    const Vec3 com = Ship(tank).mp.com;
    const int id = w.addTanker(probe + Vec3{0, 0, 10} - tank.ports[0].pos + com, w.ship.vel, {0, 0, 1});
    CHECK(isTankerId(id) && !w.hostile(id));
    CHECK_NEAR(w.nearestSupplier().dist, 10, 0.01);
    w.receiveReport({kDroneIdBase, id, Weapon::Slug, w.remote(id)->pos, {0, 0, 1}, false});
    CHECK(w.remote(id)->st.health == kShipHealth);

    const double full = recv.propMax;
    w.ship.prop = full - 500;
    w.ship.ammo[0] = recv.coilguns.rounds - 1;
    const double tank0 = w.tankers[0].ship.prop;
    CHECK(w.refuelToggle() == "linking");
    Controls c = holdAttitude(w.ship);
    double linkedAt = -1;
    for (int i = 0; i < 240 * 45 && (w.fuel.active()); ++i) {
        w.step(1.0 / 240, c);
        if (linkedAt < 0 && w.fuel.state == FuelLink::State::Linked) linkedAt = w.time;
    }
    std::printf("  linked after %.1f s (no boom to come out: 3 s held); took %.0f kg and %d round; ended %d\n", linkedAt, w.fuel.moved[Item::Water], int(w.fuel.moved[Item::CoilgunRounds]),
                int(w.fuel.ended));
    CHECK(linkedAt > 2.9 && linkedAt < 3.5);
    CHECK(w.fuel.ended == FuelLink::End::Full && w.fuelEvents == 1);
    CHECK_NEAR(w.ship.prop, full, 1e-6);
    CHECK(tank0 - w.tankers[0].ship.prop > 499.9);   // what we took (plus its own attitude hold)
    CHECK(w.ship.ammo[0] == recv.coilguns.rounds && w.tankers[0].stock[Item::CoilgunRounds] == kTankerCoilgunRounds - 1);
    // Asking again starts a new link; asking once more releases it.
    CHECK(w.refuelToggle() == "linking");
    CHECK(w.refuelToggle() == "released" && w.fuel.ended == FuelLink::End::Released);
}

// Resupply requests: the words parse (items, amounts, errors); a line asked for 200 kg of water carries just that and no
// rounds; the pod's oxygen tops up; changing the request on the line counts from what has already moved.
static void testResupplyRequest() {
    SupplyRequest r;
    const auto W = Item::Water, O = Item::Oxygen, R = Item::CoilgunRounds;
    CHECK(parseSupplyRequest({}, r).empty() && r[W] < 0 && r[O] < 0 && r[R] < 0);
    CHECK(parseSupplyRequest({"water", "2000", "coilgun_rounds"}, r).empty() && r[W] == 2000 && r[R] == -1 && r[O] == 0);
    CHECK(parseSupplyRequest({"O2"}, r).empty() && r[O] == -1 && r[W] == 0 && r[R] == 0);
    CHECK(parseSupplyRequest({"coilgun", "3.4"}, r).empty() && r[R] == 3 && r[W] == 0);   // counted: whole rounds
    CHECK(parseSupplyRequest({"rounds"}, r).find("no such item") == 0);   // which weapon's? (named, so a new one can't be mistaken)
    CHECK(parseSupplyRequest({"beer"}, r).find("no such item") == 0);
    CHECK(parseSupplyRequest({"water", "-5"}, r).find("amounts") == 0);

    const ShipSpec& tank = testTanker();
    const ShipSpec& recv = testReceiver();
    QuietWorld w;
    w.ship.setSpec(recv);
    w.ship.reset(w.ship.pos, w.ship.vel, w.ship.q);
    w.tankerHull = &tank;
    const Vec3 probe = w.ship.pointWorld(recv.ports[0].pos);
    w.addTanker(probe + Vec3{0, 0, 10} - tank.ports[0].pos + Ship(tank).mp.com, w.ship.vel, {0, 0, 1});
    w.ship.prop = recv.propMax - 1000;
    w.ship.ammo[0] = recv.coilguns.rounds - 2;
    w.ship.o2 = kO2Reserve - 0.5;
    SupplyRequest want;
    CHECK(parseSupplyRequest({"water", "200", "oxygen"}, want).empty());
    const double prop0 = w.ship.prop;
    CHECK(w.resupplyRequest(want) == "linking");
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < 240 * 40 && w.fuel.active(); ++i) w.step(1.0 / 240, c);
    std::printf("  asked 200 kg and oxygen: took %.1f kg, %d rounds, %.3f kg oxygen; ended %d\n", w.fuel.moved[Item::Water], int(w.fuel.moved[Item::CoilgunRounds]), w.fuel.moved[Item::Oxygen], int(w.fuel.ended));
    CHECK_NEAR(w.ship.prop - prop0, 200, 0.5);
    CHECK(int(w.fuel.moved[Item::CoilgunRounds]) == 0 && w.ship.ammo[0] == recv.coilguns.rounds - 2);
    CHECK_NEAR(w.ship.o2, kO2Reserve, 1e-6);
    CHECK(w.fuel.ended == FuelLink::End::Full);
    // On a new line, everything; after some water, ask for 100 kg more: 100 kg on top of what has moved
    CHECK(w.resupplyRequest(Items::everything()) == "linking");
    double moved = 0;
    for (int i = 0; i < 240 * 30 && w.fuel.active(); ++i) {
        w.step(1.0 / 240, c);
        if (w.fuel.state == FuelLink::State::Linked && w.fuel.moved[Item::Water] > 50) { moved = w.fuel.moved[Item::Water]; break; }
    }
    CHECK(moved > 50);
    SupplyRequest more;
    CHECK(parseSupplyRequest({"water", "100"}, more).empty());
    CHECK(w.resupplyRequest(more) == "updated");
    for (int i = 0; i < 240 * 30 && w.fuel.active(); ++i) w.step(1.0 / 240, c);
    std::printf("  then 100 kg more after %.1f kg: %.1f kg in all\n", moved, w.fuel.moved[Item::Water]);
    CHECK_NEAR(w.fuel.moved[Item::Water], moved + 100, 0.5);
    CHECK(w.resupplyRelease() == "no line to let go");
}

// The boom end to end: extended, it points ahead; a tanker's presented coupling 0.6 m from ours, turned 40 degrees in roll,
// is captured, pulled in with the roll matched to a petal, and locked; it fills what was asked and stays locked; dragged
// apart it breaks away safely; held more than 1 m apart for 3 s it straightens back out.
static void testBoomCapture() {
    const ShipSpec& recv = testBoomReceiver();
    const ShipSpec& tank = testBoomTanker();
    QuietWorld w;
    w.ship.setSpec(recv);
    w.ship.reset(w.ship.pos, w.ship.vel, w.ship.q);
    w.boom = BoomState{}; w.boom.ch = recv.boom.stowed;
    w.tankerHull = &tank;
    Controls c = holdAttitude(w.ship);
    CHECK(w.hasBoom() && w.resupplyExtend() == "extending" && w.resupplyExtend() == "already out");
    double outAt = -1;
    for (int i = 0; i < 240 * 20 && outAt < 0; ++i) { w.step(1.0 / 240, c); if (w.boom.ch == recv.boom.out) outAt = (i + 1) / 240.0; }
    std::printf("  boom out after %.2f s\n", outAt);
    CHECK(outAt > 0 && outAt < 9);
    const Frame out = boomFace(recv.boom, w.boom.ch);
    CHECK(norm(out.p - boomFace(recv.boom, recv.boom.out).p) < 1e-6 && out.q.rotate({0, 0, 1}).z > 0.999);
    // The tanker, placed so its coupling faces ours 0.6 m ahead (face to face, one turned 180 about Y, then 40 of roll)
    const Vec3 myFace = w.ship.pointWorld(out.p), fwd = w.ship.q.rotate(out.q.rotate({0, 0, 1}));
    const Quat wantFace = w.ship.q * out.q * Quat::fromAxisAngle({0, 1, 0}, kPi) * Quat::fromAxisAngle({0, 0, 1}, 40 * kDeg);
    const int id = w.addTanker(myFace + fwd * 20.0, w.ship.vel, fwd);
    CHECK(id >= 0);
    if (id < 0) return;
    Tanker& t = w.tankers[0];
    t.boom.out = t.boom.presented = true;
    t.boom.ch = tank.boom.out;
    w.focusId = id;   // targeted, inside 75 m: its boom stays out
    const Frame tf = boomFace(tank.boom, tank.boom.out);
    t.ship.q = wantFace * tf.q.conj();
    t.ship.qPod = t.ship.q;
    t.ship.pos = t.ship.pos + (myFace + fwd * 0.6) - t.ship.pointWorld(tf.p);
    t.ship.vel = w.ship.vel;
    t.ship.w = {};
    double capturedAt = -1, lockedAt = -1, rollAtCapture = 0;
    for (int i = 0; i < 240 * 10 && w.boom.phase != BoomState::Phase::Locked; ++i) {
        w.step(1.0 / 240, c);
        if (capturedAt < 0 && w.boom.phase == BoomState::Phase::Capture) { capturedAt = w.time; rollAtCapture = w.boom.rollErr; }
    }
    lockedAt = w.time;
    std::printf("  boom: captured %s with the roll %.1f deg off, locked after %.1f s more, roll %.2f deg off, link %d\n", capturedAt >= 0 ? "at once" : "never",
                rollAtCapture, lockedAt - capturedAt, w.boom.rollErr, int(w.fuel.state));
    CHECK(std::fabs(std::fabs(rollAtCapture) - 40) < 2);
    CHECK(capturedAt >= 0 && w.boom.phase == BoomState::Phase::Locked && std::fabs(w.boom.rollErr) < kRollTolerance);
    CHECK(w.fuel.state == FuelLink::State::Linked && w.fuel.hold && w.fuelEvents == 1);
    CHECK(lockedAt - capturedAt > 1.5 && lockedAt - capturedAt < 4);   // 0.5 m pulled in at 0.25 m/s
    // Full at the lock, so done at once; 300 kg burned while coupled flows again, and it stays locked
    const int done0 = w.fuelDoneEvents;
    w.ship.prop = recv.propMax - 300;
    for (int i = 0; i < 240 * 20 && w.fuelDoneEvents == done0; ++i) w.step(1.0 / 240, c);
    CHECK(w.fuelDoneEvents == done0 + 1 && w.fuel.state == FuelLink::State::Linked && w.boom.phase == BoomState::Phase::Locked);
    CHECK_NEAR(w.ship.prop, recv.propMax, 1e-3);
    // Drag the tanker away at 1 m/s: the booms follow until the hinges and telescope run out, then it breaks away
    for (int i = 0; i < 240 * 12 && w.fuel.active(); ++i) { t.ship.vel = w.ship.vel + fwd * 1.0; w.step(1.0 / 240, c); }
    std::printf("  dragged away: link %d (ended %d), boom phase %d, strain %.2f m\n", int(w.fuel.state), int(w.fuel.ended), int(w.boom.phase), w.boom.strain);
    CHECK(w.fuel.state == FuelLink::State::Broken && w.fuel.ended == FuelLink::End::Broke);
    w.step(1.0 / 240, c);
    CHECK(w.boom.phase == BoomState::Phase::Recover);
    for (int i = 0; i < 240 * 1; ++i) w.step(1.0 / 240, c);   // it slows to a stop (no joint stops at once)...
    const BoomPose held = w.boom.ch;
    for (int i = 0; i < 240 * 1; ++i) w.step(1.0 / 240, c);
    CHECK(w.boom.ch == held);   // ...and holds there until 3 s apart
    for (int i = 0; i < 240 * 12; ++i) w.step(1.0 / 240, c);
    std::printf("  then straightened: phase %d, bend %.1f, ext %.2f\n", int(w.boom.phase), w.boom.ch[kBaseBend], w.boom.ch[kExtension]);
    CHECK(w.boom.phase == BoomState::Phase::Free && std::fabs(w.boom.ch[kBaseBend] - 90) < 0.5 && std::fabs(w.boom.ch[kExtension] - 0.8) < 0.01);
    CHECK(w.resupplyRetract() == "retracting");
}

// A tanker whose presented coupling sits gap m ahead of our boom's (out), tilted tiltDeg about our coupling's X, rolled
// rollDeg, targeted. Returns its index, or -1.
static int stageBoomTanker(QuietWorld& w, const ShipSpec& recv, const ShipSpec& tank, double gap, double tiltDeg, double rollDeg) {
    w.ship.setSpec(recv);
    w.ship.reset(w.ship.pos, w.ship.vel, w.ship.q);
    w.boom = BoomState{}; w.boom.ch = recv.boom.out; w.boom.extended = true;
    w.tankerHull = &tank;
    const Frame out = boomFace(recv.boom, recv.boom.out);
    const Vec3 myFace = w.ship.pointWorld(out.p), fwd = w.ship.q.rotate(out.q.rotate({0, 0, 1}));
    const Quat wantFace = w.ship.q * out.q * Quat::fromAxisAngle({1, 0, 0}, tiltDeg * kDeg) * Quat::fromAxisAngle({0, 1, 0}, kPi)
                        * Quat::fromAxisAngle({0, 0, 1}, rollDeg * kDeg);
    const int id = w.addTanker(myFace + fwd * 20.0, w.ship.vel, fwd);
    if (id < 0) return -1;
    Tanker& t = w.tankers.back();
    t.boom.out = t.boom.presented = true;
    t.boom.ch = tank.boom.out;
    w.focusId = id;
    const Frame tf = boomFace(tank.boom, tank.boom.out);
    t.ship.q = t.ship.qPod = wantFace * tf.q.conj();
    t.ship.pos = t.ship.pos + (myFace + fwd * gap) - t.ship.pointWorld(tf.p);
    t.ship.vel = w.ship.vel;
    t.ship.w = {};
    return int(w.tankers.size()) - 1;
}

// The couplings must come face to face. The tanker's coupling turns (up to 60 degrees) to point at ours: 100 degrees off,
// it can't turn far enough and the magnets don't take hold; 30 off, it points at ours, the magnets take hold, both booms
// meet, and they lock square (within 2 degrees).
static void testBoomAlign() {
    const ShipSpec& tank = testBoomTanker();
    const ShipSpec& recv = testBoomReceiver();
    for (double tilt : {100.0, 30.0}) {
        QuietWorld w;
        const int i = stageBoomTanker(w, recv, tank, 0.6, tilt, 10);
        CHECK(i >= 0);
        if (i < 0) return;
        Controls c = holdAttitude(w.ship);
        double aimAtCapture = -1;
        const BoomPose tank0 = w.tankers[size_t(i)].boom.ch;
        BoomPose v0 = w.boom.vel, tv0 = w.tankers[size_t(i)].boom.vel;
        double worstAcc = 0;   // the most any joint's rate changed in a second, over its ramp limit (1: at the limit)
        auto ramp = [&](const BoomPose& a, const BoomPose& b) {
            for (int k = 0; k < kBoomChannels; ++k) {
                const double lim = (k == kExtension ? kBoomExtendRate : kBoomTurnRate) * kBoomFastFactor / kBoomRampTime;
                worstAcc = std::max(worstAcc, std::fabs(b[size_t(k)] - a[size_t(k)]) * 240 / lim);
            }
        };
        for (int k = 0; k < 240 * 10 && w.boom.phase != BoomState::Phase::Locked; ++k) {
            w.step(1.0 / 240, c);
            ramp(v0, w.boom.vel); ramp(tv0, w.tankers[size_t(i)].boom.vel);
            v0 = w.boom.vel; tv0 = w.tankers[size_t(i)].boom.vel;
            if (aimAtCapture < 0 && w.boom.phase == BoomState::Phase::Capture) aimAtCapture = w.boom.aimErr;
        }
        const Tanker& t = w.tankers[size_t(i)];
        double moved = 0;
        for (int k = 0; k < kBoomChannels; ++k) moved = std::max(moved, std::fabs(t.boom.ch[size_t(k)] - tank0[size_t(k)]));
        const Frame me = boomFace(recv.boom, w.boom.ch);
        const Quat theirs = t.ship.q * boomFace(tank.boom, t.boom.ch).q;
        const double aim = boomAimError(w.ship.q * me.q, theirs);
        std::printf("  tilted %.0f deg: phase %d, aim at capture %.1f, now %.2f deg, tanker boom moved %.1f, reaching %d; worst joint acceleration %.2f of its limit\n",
                    tilt, int(w.boom.phase), aimAtCapture, aim, moved, int(t.boom.reaching), worstAcc);
        CHECK(worstAcc <= 1.0001);   // no joint jumps: every one ramps its rate up and down
        const double drift = norm(boomFace(tank.boom, t.boom.ch).p - boomFace(tank.boom, tank.boom.out).p);
        std::printf("    in the alignment zone: ours %.1f deg off the line (misaligned %d), theirs %.1f (misaligned %d); their coupling %.2f m from its place\n",
                    w.boom.ourPoint, int(w.boom.ourMisaligned), w.boom.theirPoint, int(w.boom.theirMisaligned), drift);
        // 100 off: inside the magnets' range both turn face to face (not toward each other's edge), and they mate
        if (tilt > 90) CHECK(w.boom.phase == BoomState::Phase::Locked && aim < kLockAim);
        else {
            CHECK(t.boom.reaching && moved > 2);
            CHECK(aimAtCapture >= 0 && aimAtCapture < kCaptureCone);
            CHECK(w.boom.phase == BoomState::Phase::Locked && aim < kLockAim && w.fuel.hold);
            // Locked, the joined couplings move onto the straight line between the two mounts, as far as the joints let
            // them (here our base bend reaches its stop), without straining the lock; no swivel spins on the way
            {
                auto offLine = [&] {
                    const Tanker& tt = w.tankers[size_t(i)];
                    const Vec3 tm = Frame{tt.ship.bodyOrigin(), tt.ship.q}.map(boomMount(tank.boom)), rm = w.ship.pointWorld(boomMount(recv.boom));
                    const Vec3 j = w.ship.pointWorld(boomFace(recv.boom, w.boom.ch).p), d = normalized(rm - tm, {1, 0, 0});
                    return norm((j - tm) - d * dot(j - tm, d));
                };
                const double off0 = offLine();
                double maxStrain = 0, swivelTravel = 0, sw0 = w.boom.ch[kTipSwivel];
                for (int k = 0; k < 240 * 12; ++k) {
                    w.step(1.0 / 240, c);
                    maxStrain = std::max(maxStrain, w.boom.strain);
                    swivelTravel = std::max(swivelTravel, std::fabs(w.boom.ch[kTipSwivel] - sw0));
                }
                const double off = offLine();
                const bool atStop = std::fabs(w.boom.ch[kBaseBend] - recv.boom.hi[kBaseBend]) < 0.5;
                std::printf("  settled: the joint %.2f m off the line between the mounts (was %.2f; base bend at its stop %d), strain at most %.2f m, tip swivel moved %.1f deg\n",
                            off, off0, int(atStop), maxStrain, swivelTravel);
                CHECK(w.boom.phase == BoomState::Phase::Locked && maxStrain < 0.15 && swivelTravel < 20);
                CHECK(off < 0.3 || (atStop && off < off0 * 0.5));
            }
            // Locked, the tanker swings 60 degrees (forced, against its attitude hold): its boom keeps reaching with ours
            // and the lock holds
            Tanker& tk = w.tankers[size_t(i)];
            const BoomPose before = tk.boom.ch;
            for (int k = 0; k < 240 * 10; ++k) { tk.ship.w = tk.ship.q.rotate({6 * kDeg, 0, 0}); w.step(1.0 / 240, c); }
            double swung = 0;
            for (int k = 0; k < kBoomChannels; ++k) swung = std::max(swung, std::fabs(tk.boom.ch[size_t(k)] - before[size_t(k)]));
            std::printf("  locked, tanker swung 60 deg: its boom moved %.1f, reaching %d, strain %.2f m, link %d\n", swung, int(tk.boom.reaching),
                        w.boom.strain, int(w.fuel.state));
            CHECK(tk.boom.reaching && swung > 5 && w.fuel.state == FuelLink::State::Linked && w.boom.phase == BoomState::Phase::Locked);
        }
    }
}

// Holding still for a pilot, a tanker keeps one attitude: a slow roll it had is stopped and taken back out.
static void testTankerHoldsAttitude() {
    const ShipSpec& tank = testBoomTanker();
    QuietWorld w;
    w.tankerHull = &tank;
    Controls c = holdAttitude(w.ship);
    const int id = w.addTanker(w.ship.pos + w.ship.q.rotate({0, 0, 200}), w.ship.vel, {0, 0, 1});
    CHECK(id >= 0);
    if (id < 0) return;
    w.step(1.0 / 240, c);   // starts holding
    const Quat q0 = w.tankers[0].ship.q;
    w.tankers[0].ship.w = w.tankers[0].ship.q.rotate({0, 0, 0.5 * kDeg});   // a slow roll, 0.5 deg/s
    for (int i = 0; i < 240 * 30; ++i) w.step(1.0 / 240, c);
    const Tanker& t = w.tankers[0];
    const double off = 2 * std::acos(std::clamp(std::fabs((q0.conj() * t.ship.q).w), 0.0, 1.0)) / kDeg;
    std::printf("  after 30 s: %.3f deg off its held attitude, turning %.4f deg/s\n", off, norm(t.ship.w) / kDeg);
    CHECK(off < 0.5 && norm(t.ship.w) / kDeg < 0.02);
}

// In the alignment zone our coupling turns to face theirs; one placed where ours can't turn (behind it, off to the side)
// is flagged misaligned after kAlignTime, and one it can face isn't.
// Kyle's case: couplings side by side, about 1 m apart and 1 m across, turned 119 degrees from face to face. Both turn
// toward a shared axis and come face to face (each only half the way), with no MISALIGNED alert
// Ship-to-ship exchange: two pilots, each world mirroring the other (a host and a guest, as over the LAN)
static void mirrorPilot(World& to, const World& from) {
    RemoteShip* r = to.remote(from.localId);
    if (!r) { to.remotes.emplace_back(); r = &to.remotes.back(); r->id = from.localId; r->name = "pilot"; }
    r->spec = from.ship.spec; r->pos = from.ship.bodyOrigin(); r->vel = from.ship.vel; r->q = from.ship.q; r->qPod = from.ship.qPod;
    r->vis = from.localVisual(1500); r->st.alive = true; r->drone = false; r->faction = from.localFaction; r->at = -1;
}
// Their couplings face each other gap metres apart, both booms out
static void stagePilots(QuietWorld& a, QuietWorld& b, const ShipSpec& spec, double gap) {
    for (QuietWorld* w : {&a, &b}) {
        w->ship.setSpec(spec); w->ship.reset(w->ship.pos, w->ship.vel, w->ship.q);
        w->boom = BoomState{}; w->boom.ch = spec.boom.out; w->boom.extended = true;
    }
    a.localId = 1; b.localId = 2; b.authority = false;
    const Frame out = boomFace(spec.boom, spec.boom.out);
    const Vec3 face = a.ship.pointWorld(out.p), fwd = a.ship.q.rotate(out.q.rotate({0, 0, 1}));
    const Quat want = a.ship.q * out.q * Quat::fromAxisAngle({0, 1, 0}, kPi);
    b.ship.pos = a.ship.pos; b.ship.vel = a.ship.vel;
    b.ship.q = b.ship.qPod = want * out.q.conj();
    b.ship.pos = b.ship.pos + (face + fwd * gap) - b.ship.pointWorld(out.p);
    b.ship.w = {};
    a.focusId = 2; b.focusId = 1;
    mirrorPilot(a, b); mirrorPilot(b, a);
}
static void stepPilots(QuietWorld& a, QuietWorld& b, double secs, const std::function<bool()>& until = {}) {
    for (int k = 0; k < int(secs * 240) && !(until && until()); ++k) {
        a.step(1.0 / 240, holdAttitude(a.ship)); b.step(1.0 / 240, holdAttitude(b.ship));
        for (const World::DealMsg& m : a.dealOutbox) b.receiveDeal(m);
        for (const World::DealMsg& m : b.dealOutbox) a.receiveDeal(m);
        a.dealOutbox.clear(); b.dealOutbox.clear();
        for (const World::Debit& d : a.debitOutbox) b.receiveDebit(d);   // the host relays what its pilot took
        a.debitOutbox.clear();
        mirrorPilot(a, b); mirrorPilot(b, a);
    }
}
// Over a network each pilot sees the other's boom a moment late. Just after the lock both booms swing to their meeting
// point, and the partner's face as reported lags its real one: that mustn't read as the couplings being pulled apart.
// Ships that really drift beyond both booms' reach still break the link.
static void testShipExchangeLag() {
    const double kTiltDeg = std::getenv("SJ_TILT") ? std::atof(std::getenv("SJ_TILT")) : 20;
    const ShipSpec& spec = testBoomReceiver();
    QuietWorld a, b;
    stagePilots(a, b, spec, 0.5);
    {   // b rolled 55 degrees about the coupling axis (the live test captured that far off): the couplings turn to match
        const Frame out = boomFace(spec.boom, spec.boom.out);
        const Vec3 face = a.ship.pointWorld(out.p), axis = a.ship.q.rotate(out.q.rotate({0, 0, 1}));
        // and tilted off the line between the mounts (as ships come together in practice): the faces join away from where
        // the booms meet, and both must travel there together
        const Vec3 side = normalized(cross(axis, std::fabs(axis.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
        const Quat turn = Quat::fromAxisAngle(side, kTiltDeg * kDeg) * Quat::fromAxisAngle(axis, 55 * kDeg);
        b.ship.pos = face + turn.rotate(b.ship.pos - face);
        b.ship.q = b.ship.qPod = (turn * b.ship.q).normalized();
        mirrorPilot(a, b); mirrorPilot(b, a);
    }
    std::deque<ShipVisual> lagA, lagB;   // what each published, 0.6 s ago (longer than the half second a lock waits for the other)
    const size_t lag = 144;
    auto step = [&](double secs, const std::function<bool()>& until) {
        for (int k = 0; k < int(secs * 240) && !(until && until()); ++k) {
            a.step(1.0 / 240, holdAttitude(a.ship)); b.step(1.0 / 240, holdAttitude(b.ship));
            mirrorPilot(a, b); mirrorPilot(b, a);
            lagA.push_back(a.localVisual(1500)); lagB.push_back(b.localVisual(1500));
            if (lagA.size() > lag) { lagA.pop_front(); lagB.pop_front(); }
            a.remote(2)->vis = lagB.front(); b.remote(1)->vis = lagA.front();   // the boom pose and phase, late
        }
    };
    step(15, [&] { return a.fuel.state == FuelLink::State::Linked && b.fuel.state == FuelLink::State::Linked; });
    CHECK(a.fuel.state == FuelLink::State::Linked && b.fuel.state == FuelLink::State::Linked);
    double worst = 0;
    for (int k = 0; k < 20; ++k) {   // 10 s
        step(0.5, [&] { worst = std::max(worst, std::max(a.fuel.stretch, b.fuel.stretch)); return false; });
        if (std::getenv("SJ_TEST_VERBOSE")) {
            const BoomPartner pa = a.boomPartner();
            std::printf("    t+%.1f s: stretch %.3f m, face %.3f m from the meeting point\n", 0.5 * (k + 1), a.fuel.stretch,
                        pa.meet ? norm(a.ship.pointWorld(boomFace(spec.boom, a.boom.ch).p) - a.ship.pointWorld(pa.meetFace.p)) : -1.0);
        }
    }
    std::printf("  late by 0.6 s: links %d/%d after 10 s locked, worst stretch %.2f m\n", int(a.fuel.state), int(b.fuel.state), worst);
    CHECK(a.fuel.state == FuelLink::State::Linked && b.fuel.state == FuelLink::State::Linked);
    {   // and they got there: both faces at the meeting point between the mounts
        const BoomPartner pa = a.boomPartner();
        const double off = pa.meet ? norm(a.ship.pointWorld(boomFace(spec.boom, a.boom.ch).p) - a.ship.pointWorld(pa.meetFace.p)) : 1e9;
        std::printf("  face %.3f m from the meeting point\n", off);
        CHECK(off < 0.05);
    }
    // Pulled apart at 8 m/s (more than the line can stop within the booms' reach): the link breaks
    b.ship.vel = b.ship.vel + normalized(b.ship.pos - a.ship.pos) * 8.0;
    for (int sec = 0; sec < 30 && a.fuel.state == FuelLink::State::Linked; ++sec) {
        step(1, [&] { return a.fuel.state != FuelLink::State::Linked; });
        if (std::getenv("SJ_TEST_VERBOSE"))
            std::printf("    t+%d s: mounts %.2f m apart, stretch a %.2f b %.2f, phases %d/%d, tension %.0f N\n", sec + 1,
                        norm(b.ship.pos - a.ship.pos), a.fuel.stretch, b.fuel.stretch, int(a.boom.phase), int(b.boom.phase), a.fuel.tension);
    }
    std::printf("  drifting apart: link %d, ended %d, mounts %.1f m apart\n", int(a.fuel.state), int(a.fuel.ended), norm(b.ship.pos - a.ship.pos));
    CHECK(a.fuel.state != FuelLink::State::Linked && a.fuel.ended == FuelLink::End::Broke);
}

// A dedicated server's world flies no ship of its own: it never spawns, the waves wait for a pilot, and then come to them
static void testSpectatorHost() {
    World w;
    w.spectator = true;
    w.reset();
    CHECK(!w.self.alive);
    const Controls none;
    for (int i = 0; i < 240 * 10; ++i) w.step(1.0 / 240, none);
    std::printf("  spectator alone: alive %d, wave %d, drones %zu\n", int(w.self.alive), w.wave, w.drones.size());
    CHECK(!w.self.alive && w.wave < 1 && w.drones.empty());
    RemoteShip pilot;   // a guest, 2,000 km round Io from where the host's unused ship sits
    pilot.id = 3; pilot.name = "Guest"; pilot.faction = 1; pilot.st.alive = true;
    const double r = env::kRIo + 300e3;
    pilot.pos = Vec3{r, 0, 0}; pilot.vel = Vec3{0, 0, std::sqrt(env::kMuIo / r)};
    w.remotes.push_back(pilot);
    for (int i = 0; i < 240 * 10 && w.drones.empty(); ++i) w.step(1.0 / 240, none);   // until the wave starts (the pilot stands still)
    const double zoneOff = norm(w.zonePos - w.remotes.front().pos);
    std::printf("  with a pilot: alive %d, wave %d, drones %zu, zone %.0f km from the pilot\n", int(w.self.alive), w.wave,
                w.drones.size(), zoneOff / 1000);
    CHECK(!w.self.alive && w.wave >= 0 && !w.drones.empty() && zoneOff < kZoneOffset * 1.2);
}

static void testShipExchange() {
    const ShipSpec& spec = testBoomReceiver();
    QuietWorld a, b;
    stagePilots(a, b, spec, 0.5);
    // Both booms meet: they capture and lock with each other, the same coupling as with a tanker
    stepPilots(a, b, 15, [&] { return a.fuel.state == FuelLink::State::Linked && b.fuel.state == FuelLink::State::Linked; });
    std::printf("  pilots: phases %d/%d, links %d/%d, partners %d/%d\n", int(a.boom.phase), int(b.boom.phase), int(a.fuel.state),
                int(b.fuel.state), a.boom.partner, b.boom.partner);
    CHECK(a.boom.phase == BoomState::Phase::Locked && b.boom.phase == BoomState::Phase::Locked);
    CHECK(a.boom.partner == 2 && b.boom.partner == 1);
    // Locked, nothing moves until they agree, and the link isn't "done" (nothing agreed isn't the same as finished)
    CHECK(a.fuelDoneEvents == 0 && b.fuelDoneEvents == 0 && !a.fuel.done && !b.fuel.done);
    a.ship.prop = spec.propMax - 1000;
    const double a0 = a.ship.prop, b0 = b.ship.prop;
    stepPilots(a, b, 2);
    CHECK(std::fabs(a.ship.prop - a0) < 1 && std::fabs(b.ship.prop - b0) < 1);   // (holding attitude burns a little)
    // b offers 300 kg of water; a accepts; a takes it and b is debited by what a took
    SupplyRequest w{300, 0, 0};
    CHECK(b.resupplyGive(w) == "offered");
    stepPilots(a, b, 0.1);
    CHECK(a.dealIn.valid && a.dealIn.msg.kind == World::DealMsg::Kind::Offer && a.dealIn.msg.from == 2);
    CHECK(a.resupplyAnswer(true) == "accepted");
    stepPilots(a, b, 0.05);   // the answer reaches b, and b's offer shows in what a sees
    stepPilots(a, b, 20, [&] { return a.fuel.done; });
    std::printf("  b gave 300 kg: a +%.1f kg, b -%.1f kg (done %d, still locked %d)\n", a.ship.prop - a0, b0 - b.ship.prop, int(a.fuel.done),
                int(a.boom.phase == BoomState::Phase::Locked && b.boom.phase == BoomState::Phase::Locked));
    CHECK(std::fabs(a.ship.prop - a0 - 300) < 2 && std::fabs(b0 - b.ship.prop - 300) < 2 && a.fuel.done);
    CHECK(a.boom.phase == BoomState::Phase::Locked && b.boom.phase == BoomState::Phase::Locked);
    // a asks b for rounds; b refuses: nothing moves
    const int bRounds0 = b.ship.ammo.empty() ? 0 : b.ship.ammo[0];
    for (int& m : a.ship.ammo) m = 0;
    SupplyRequest r{0, 0, 10};
    CHECK(a.resupplyRequest(r) == "asked");
    stepPilots(a, b, 0.1);
    CHECK(b.dealIn.valid && b.dealIn.msg.kind == World::DealMsg::Kind::Ask);
    CHECK(b.resupplyAnswer(false) == "refused");
    stepPilots(a, b, 6);
    CHECK(!a.dealOut.valid && (b.ship.ammo.empty() || b.ship.ammo[0] == bRounds0));
    int got = 0; for (int m : a.ship.ammo) got += m;
    CHECK(got == 0);
    // One pilot stows its boom: the other sees it let go (released, not lost)
    CHECK(b.resupplyRetract() == "released");
    stepPilots(a, b, 1.5);
    std::printf("  partner stowed: link %d, ended %d\n", int(a.fuel.state), int(a.fuel.ended));
    CHECK(!a.fuel.active() && a.fuel.ended == FuelLink::End::Released);
    {   // What the resupply dialog offers to ask for (what we're short of) and the most we could give (what we hold)
        QuietWorld e;
        e.ship.setSpec(spec); e.ship.reset(e.ship.pos, e.ship.vel, e.ship.q);
        e.ship.prop = spec.propMax - 750;
        e.ship.o2 = sj::kO2Reserve - 0.5;
        for (int& m : e.ship.ammo) m = std::max(0, spec.coilguns.rounds - 20);
        const SupplyRequest sh = e.shortOf(), ho = e.holding();
        int rounds = 0; for (int m : e.ship.ammo) rounds += m;
        std::printf("  short of %.0f kg water, %.2f kg oxygen, %d rounds; holding %.0f kg, %.2f kg, %d rounds\n", sh[Item::Water], sh[Item::Oxygen], int(sh[Item::CoilgunRounds]), ho[Item::Water], ho[Item::Oxygen], int(ho[Item::CoilgunRounds]));
        CHECK(std::fabs(sh[Item::Water] - 750) < 1e-6 && std::fabs(sh[Item::Oxygen] - 0.5) < 1e-9);
        CHECK(sh[Item::CoilgunRounds] == int(e.ship.ammo.size()) * std::min(20, spec.coilguns.rounds));
        CHECK(std::fabs(ho[Item::Water] - e.ship.prop) < 1e-9 && std::fabs(ho[Item::Oxygen] - e.ship.o2) < 1e-9 && ho[Item::CoilgunRounds] == rounds);
    }
    {   // Pulled apart, and their side breaks first (it heard of the strain sooner): ours reads broke too, not released
        QuietWorld c, d;
        stagePilots(c, d, spec, 0.5);
        stepPilots(c, d, 15, [&] { return c.fuel.state == FuelLink::State::Linked && d.fuel.state == FuelLink::State::Linked; });
        d.ship.vel = d.ship.vel + normalized(d.ship.pos - c.ship.pos) * 8.0;
        stepPilots(c, d, 20, [&] { return c.fuel.stretch > 0.3; });
        const double strained = c.fuel.stretch;
        d.fuel.state = FuelLink::State::Broken; d.fuel.ended = FuelLink::End::Broke;
        stepPilots(c, d, 1.0, [&] { return !c.fuel.active(); });
        std::printf("  partner broke at %.2f m: ours ended %d\n", strained, int(c.fuel.ended));
        CHECK(strained > 0.2 && !c.fuel.active() && c.fuel.ended == FuelLink::End::Broke);
    }
    // A tanker takes nothing
    QuietWorld c;
    CHECK(stageBoomTanker(c, spec, testBoomTanker(), 0.5, 0, 0) >= 0);
    CHECK(c.resupplyGive(w) == "tankers and the depot don't take");
}

static void testBoomSideBySide() {
    const ShipSpec& tank = testBoomTanker();
    const ShipSpec& recv = testBoomReceiver();
    QuietWorld w;
    const int i = stageBoomTanker(w, recv, tank, 0.6, 119, 0);
    CHECK(i >= 0);
    if (i < 0) return;
    Controls c = holdAttitude(w.ship);
    Tanker& t = w.tankers[size_t(i)];
    const Frame out = boomFace(recv.boom, recv.boom.out);
    t.ship.pos = t.ship.pos + w.ship.q.rotate(out.q.rotate({1, 0, 0})) * 0.9;
    double worst = 0; bool flagged = false;
    for (int k = 0; k < 240 * 10 && w.boom.phase == BoomState::Phase::Free; ++k) {
        t.ship.vel = w.ship.vel; w.step(1.0 / 240, c);
        if (k == 0) worst = w.boom.aimErr;
        flagged |= w.boom.ourMisaligned || w.boom.theirMisaligned;
    }
    std::printf("  side by side, 119 deg: faces %.1f deg apart at the start, %.1f now (phase %d, misaligned seen %d)\n", worst, w.boom.aimErr,
                int(w.boom.phase), int(flagged));
    CHECK(worst > 90 && (w.boom.aimErr < kCaptureCone || w.boom.phase != BoomState::Phase::Free) && !flagged);
}

static void testBoomMisaligned() {
    const ShipSpec& tank = testBoomTanker();
    const ShipSpec& recv = testBoomReceiver();
    QuietWorld w;
    const int i = stageBoomTanker(w, recv, tank, 3.0, 0, 0);
    CHECK(i >= 0);
    if (i < 0) return;
    Controls c = holdAttitude(w.ship);
    // 3 m ahead and 1.5 m to the side: ours turns to face it (about 27 degrees), so no alarm
    Tanker& t = w.tankers[size_t(i)];
    const Frame out = boomFace(recv.boom, recv.boom.out);
    const Vec3 side = w.ship.q.rotate(out.q.rotate({1, 0, 0}));
    t.ship.pos = t.ship.pos + side * 1.5;
    for (int k = 0; k < 240 * 4; ++k) { t.ship.vel = w.ship.vel; w.step(1.0 / 240, c); }
    std::printf("  1.5 m across at 3 m: ours %.1f deg off the line (misaligned %d)\n", w.boom.ourPoint, int(w.boom.ourMisaligned));
    CHECK(w.boom.ourPoint < 3 && !w.boom.ourMisaligned);
    // Now 4 m to the side and 2 m behind our coupling: ours can't turn that far
    t.ship.pos = t.ship.pos + side * 2.5 - w.ship.q.rotate(out.q.rotate({0, 0, 1})) * 5.0;
    double flaggedAt = -1;
    for (int k = 0; k < 240 * 10 && flaggedAt < 0; ++k) {
        t.ship.vel = w.ship.vel; w.step(1.0 / 240, c);
        if (w.boom.ourMisaligned) flaggedAt = k / 240.0;
    }
    // It turns as far as it can (about 80 to 23 degrees off), stops, and only then (kAlignTime later) is flagged
    std::printf("  flagged %.1f s after the move\n", flaggedAt);
    std::printf("  4 m across, 2 m behind: ours %.1f deg off the line (misaligned %d)\n", w.boom.ourPoint, int(w.boom.ourMisaligned));
    CHECK(w.boom.ourMisaligned);
}

// The boom's mount is where it pivots on the hull (not the body origin): with the tip straight, swinging the base keeps the
// face the same distance from it, and the telescope adds its length to the straight reach
// A boom on a carriage: out, the carriage slides fully out before the boom leaves its stowed pose, and no partner is taken
// meanwhile; in, the boom is stowed before the carriage moves back
static void testBoomCarriage() {
    BoomSpec b = testBoomChain({{0, 0, 0}, Quat{}}, 3.4);
    b.stowed = {0, 0, 0, 0, 0, 0};   // straight down the bay
    b.out = {30, 60, 0.6, 0, -20, 0};
    b.carriage = 1.86;
    BoomState s; s.ch = b.stowed; s.extended = true;
    BoomPartner pt; pt.valid = true; pt.id = 7; pt.port = 0;   // a coupling right at our face, still: it would capture at once
    pt.face = {boomFace(b, b.stowed).p + Vec3{0, 0, 0.3}, Quat::fromAxisAngle({0, 1, 0}, kPi)};
    auto offStowed = [&] { double d = 0; for (int k = 0; k < kBoomChannels; ++k) d = std::max(d, std::fabs(s.ch[size_t(k)] - b.stowed[size_t(k)])); return d; };
    const double dt = 1.0 / 240;
    double outAt = -1, t = 0;
    for (; t < 20 && outAt < 0; t += dt) {
        const BoomEvents ev = stepBoom(b, s, pt, dt);
        if (s.carriage < 1) { CHECK(offStowed() < 1e-9); CHECK(!ev.captured && s.phase == BoomState::Phase::Free); }
        if (s.carriage >= 1) outAt = t;
    }
    // 1.86 m at 0.4 m/s, with its ramps
    std::printf("  carriage out at %.2f s\n", outAt);
    CHECK(outAt > 1.86 / kCarriageSpeed && outAt < 1.86 / kCarriageSpeed + 2);
    pt.valid = false;
    for (int i = 0; i < 240 * 30; ++i) stepBoom(b, s, pt, dt);
    for (int k = 0; k < kBoomChannels; ++k) CHECK(std::fabs(s.ch[size_t(k)] - b.out[size_t(k)]) < 0.01);
    CHECK(s.carriage == 1);
    // In: the carriage holds until the boom is home
    s.extended = false;
    bool moved = false;
    for (int i = 0; i < 240 * 40; ++i) {
        stepBoom(b, s, pt, dt);
        if (s.carriage < 1) { moved = true; CHECK(offStowed() < 0.5); }
    }
    CHECK(moved && s.carriage == 0 && offStowed() < 0.01);
    // Without a carriage the boom moves at once
    b.carriage = 0;
    BoomState f; f.ch = b.stowed; f.extended = true;
    for (int i = 0; i < 24; ++i) stepBoom(b, f, pt, dt);
    for (int k = 0; k < kBoomChannels; ++k) f.ch[size_t(k)] -= b.stowed[size_t(k)];
    CHECK(std::fabs(f.ch[kBaseBend]) > 1e-3 || std::fabs(f.ch[kBaseSwivel]) > 1e-3);
}

static void testBoomMount() {
    const BoomSpec& b = testBoomReceiver().boom;
    const Vec3 m = boomMount(b);
    BoomPose a{}, c{};
    a[kBaseBend] = 90; c[kBaseBend] = 40; c[kBaseSwivel] = 30;
    const double da = norm(boomFace(b, a).p - m), dc = norm(boomFace(b, c).p - m);
    std::printf("  mount (%.2f %.2f %.2f); face %.3f and %.3f m from it; straight reach %.2f to %.2f m\n", m.x, m.y, m.z, da, dc,
                boomStraightReach(b, 0), boomStraightReach(b, 1));
    CHECK(std::fabs(da - dc) < 1e-6 && norm(m) > 0.1);
    CHECK(std::fabs(boomStraightReach(b, 1) - boomStraightReach(b, 0) - b.extLength) < 1e-6);
}

// Their coupling well behind ours (more than 1.5 m, toward our ship) or in at the cockpit is too close; just behind, ahead, or held, it isn't
static void testCouplingTooClose() {
    const ShipSpec& tank = testBoomTanker();
    const ShipSpec& recv = testBoomReceiver();
    {
        QuietWorld w;
        CHECK(stageBoomTanker(w, recv, tank, 3.0, 0, 0) >= 0);
        CHECK(!w.couplingTooClose());
    }
    {
        QuietWorld w;   // just behind ours, side by side: the couplings still turn face to face; not too close
        CHECK(stageBoomTanker(w, recv, tank, -0.3, 0, 0) >= 0);
        CHECK(!w.couplingTooClose());
    }
    {
        QuietWorld w;
        CHECK(stageBoomTanker(w, recv, tank, -2.5, 0, 0) >= 0);
        CHECK(w.couplingTooClose());
        w.boom.extended = false;   // stowed: no coupling out to foul
        CHECK(!w.couplingTooClose());
    }
}

// A supplier's boom comes out only for a pilot inside 75 m who has it targeted with their own boom out, and stows when
// that's no longer so (out of range, or our boom stowed: we're done).
static void testSupplierPresents() {
    const ShipSpec& tank = testBoomTanker();
    const ShipSpec& recv = testBoomReceiver();
    QuietWorld w;
    w.ship.setSpec(recv);
    w.ship.reset(w.ship.pos, w.ship.vel, w.ship.q);
    w.boom = BoomState{}; w.boom.ch = recv.boom.stowed;
    w.tankerHull = &tank;
    Controls c = holdAttitude(w.ship);
    const int id = w.addTanker(w.ship.pos + w.ship.q.rotate({0, 0, 50}), w.ship.vel, {0, 0, 1});
    CHECK(id >= 0);
    if (id < 0) return;
    for (int i = 0; i < 240 * 10; ++i) w.step(1.0 / 240, c);
    CHECK(!w.tankers[0].boom.out && w.tankers[0].deployed() < 0.01);   // near, but not targeted
    w.focusId = id;
    for (int i = 0; i < 240 * 10; ++i) w.step(1.0 / 240, c);
    CHECK(!w.tankers[0].boom.out);                                      // targeted, but our boom is stowed
    w.boom.extended = true;
    double at = -1;
    for (int i = 0; i < 240 * 20 && at < 0; ++i) { w.step(1.0 / 240, c); if (w.tankers[0].boom.presented) at = i / 240.0; }
    std::printf("  targeted at 50 m: presented after %.1f s\n", at);
    CHECK(at > 0 && w.tankers[0].deployed() == 1);
    Tanker& t = w.tankers[0];
    t.ship.teleport(w.ship.pos + w.ship.q.rotate({0, 0, 150}), w.ship.vel);   // targeted, but out of range
    for (int i = 0; i < 240 * 20; ++i) w.step(1.0 / 240, c);
    CHECK(!w.tankers[0].boom.out && w.tankers[0].deployed() < 0.01);
    // Back in range, out again; then stowing ours tells it we're done
    w.tankers[0].ship.teleport(w.ship.pos + w.ship.q.rotate({0, 0, 50}), w.ship.vel);
    for (int i = 0; i < 240 * 20; ++i) w.step(1.0 / 240, c);
    CHECK(w.tankers[0].boom.presented);
    w.boom.extended = false;
    for (int i = 0; i < 240 * 20; ++i) w.step(1.0 / 240, c);
    CHECK(!w.tankers[0].boom.out && w.tankers[0].deployed() < 0.01);
}

// Targeting a tanker: it can be locked (but isn't a fight), and the rendezvous gives the closure, the closest approach
// (checked against a brute-force search along the straight-line drift) and the drogue against our probe.
static void testRendezvous() {
    const ShipSpec& tank = testTanker();
    const ShipSpec& recv = testReceiver();
    QuietWorld w;
    w.ship.setSpec(recv);
    w.ship.reset(w.ship.pos, w.ship.vel, w.ship.q);
    w.tankerHull = &tank;
    const Vec3 drift{1.0, 0.5, -2.0};   // m/s, the tanker against us: coming in, a little off line
    const int id = w.addTanker(w.ship.pos + Vec3{30, 0, 400}, w.ship.vel + drift, {0, 0, 1});
    const int drone = w.addDrone(w.ship.pos + Vec3{0, 0, -3000}, w.ship.vel, {0, 0, 1});
    CHECK(w.targetable(id) && !w.hostile(id) && w.targetable(drone) && w.hostile(drone) && !w.targetable(kNoTarget));
    CHECK(!w.rendezvous().valid);
    w.focusId = id;
    CHECK(w.focusValid() && w.focusNeutral() && !w.focusAlive());
    const World::Rendezvous z = w.rendezvous();
    const RemoteShip* r = w.remote(id);
    const Vec3 rp = r->pos - w.ship.pos, rv = r->vel - w.ship.vel;
    double bestT = 0, bestD = 1e18;
    for (double t = 0; t < 1000; t += 0.01) if (norm(rp + rv * t) < bestD) { bestD = norm(rp + rv * t); bestT = t; }
    std::printf("  range %.1f m, closing %.2f m/s, rel %.2f m/s, closest %.1f m in %.1f s; drogue %.1f m from the probe\n", z.range, z.closing,
                z.relSpeed, z.cpaDist, z.cpaTime, z.probeDist);
    CHECK_NEAR(z.range, norm(rp), 1e-6);
    CHECK(z.closing > 1.5 && z.closing < 2.3);
    CHECK_NEAR(z.relSpeed, norm(drift), 1e-6);
    CHECK_NEAR(z.cpaTime, bestT, 0.02);
    CHECK_NEAR(z.cpaDist, bestD, 1e-3);
    CHECK(z.supplier && z.port == 0 && z.boom < 0.01);
    CHECK_NEAR(z.probeDist, w.nearestSupplier().dist, 1e-6);
    CHECK_NEAR(z.probeRel, norm(drift), 0.05);   // the tanker isn't spinning, nor are we
    // Opening: the closest approach is now
    w.focusId = drone;
    CHECK(w.focusAlive() && !w.focusNeutral());
    const World::Rendezvous zd = w.rendezvous();
    CHECK(zd.valid && !zd.supplier && zd.cpaTime == 0 && std::fabs(zd.closing) < 1e-9);
}

// Choosing targets: next and previous by range (wrapping, from nothing to the nearest or the farthest), filtered by kind;
// the nearest; and the one nearest the line of sight whatever its range.
static void testTargetSelection() {
    const ShipSpec& tank = testTanker();
    QuietWorld w;
    w.tankerHull = &tank;
    using K = World::TargetKind;
    CHECK(w.targetStep(K::All, kNoTarget, +1) == kNoTarget && w.targetNearest(K::Hostile) == kNoTarget);
    const Vec3 o = w.ship.bodyOrigin(), v = w.ship.vel;
    const Vec3 F = w.ship.podForward(), U = normalized(norm(cross(F, Vec3{0, 0, 1})) > 0.3 ? cross(F, Vec3{0, 0, 1}) : cross(F, Vec3{1, 0, 0}));
    const int nearD = w.addDrone(o + U * 800, v, F);                  // a hostile, 800 m off to the side
    const int farD = w.addDrone(o + F * 5000 + U * 100, v, F);        // a hostile, 5 km nearly dead ahead
    const int tanker = w.addTanker(o + F * 2000 + U * 1500, v, F);    // a neutral, 2.5 km
    RemoteShip mate;                                                  // a wingman, 300 m behind
    mate.id = 7; mate.name = "Mate"; mate.faction = w.localFaction; mate.st.alive = true; mate.pos = o - F * 300; mate.vel = v;
    w.remotes.push_back(mate);
    CHECK(w.isKind(7, K::Friendly) && !w.isKind(7, K::Hostile) && w.isKind(tanker, K::Neutral) && w.isKind(farD, K::Hostile));
    const std::vector<int> all = w.targetsByRange(K::All);
    CHECK((all == std::vector<int>{7, nearD, tanker, farD}));
    CHECK(w.targetStep(K::All, kNoTarget, +1) == 7 && w.targetStep(K::All, kNoTarget, -1) == farD);
    CHECK(w.targetStep(K::All, 7, +1) == nearD && w.targetStep(K::All, farD, +1) == 7 && w.targetStep(K::All, 7, -1) == farD);
    CHECK(w.targetStep(K::Hostile, nearD, +1) == farD && w.targetStep(K::Hostile, 7, +1) == nearD);   // from another kind: its nearest
    CHECK(w.targetStep(K::Neutral, tanker, +1) == tanker && w.targetStep(K::Friendly, kNoTarget, -1) == 7);
    CHECK(w.targetNearest(K::All) == 7 && w.targetNearest(K::Hostile) == nearD && w.targetNearest(K::Neutral) == tanker);
    CHECK(w.targetAlongSight(K::All, o, F) == farD);           // the far one, nearly on the line, beats the near ones off it
    CHECK(w.targetAlongSight(K::All, o, -F) == 7);             // behind us: the wingman
    CHECK(w.targetAlongSight(K::Neutral, o, F) == tanker && w.targetAlongSight(K::Friendly, o, F) == 7);
    w.focusId = 7;
    CHECK(w.focusValid() && w.focusFriendly() && !w.focusAlive() && !w.focusNeutral() && w.rendezvous().valid);
}

// Close-quarters aids as pure logic: the thrust limit, a tap's nudge, a hold ramping to the cap near a target (full far
// away), RCS alone for small requests, and the dampeners stopping drift, holding still, and damping sideways drift under thrust.
static void testFlightAssistLogic() {
    // The dampeners let go: on death, when the held target goes, or past 2.5 km; with no target yet they wait
    CHECK(dampenerCut(true, true, true, 2000) == nullptr);
    CHECK(dampenerCut(true, false, false, 1e18) == nullptr);
    CHECK(dampenerCut(false, true, true, 100) != nullptr);
    CHECK(dampenerCut(true, true, false, 1e18) != nullptr);
    CHECK(dampenerCut(true, true, true, 2600) != nullptr);
    CHECK(dampenerCut(true, false, true, 2600) != nullptr);   // a newly locked target already too far
    AssistInput in;
    in.aMax = 12;
    in.input = {0, 0, 1};
    CHECK_NEAR(flightAssist(in).maxAccel, 12, 1e-9);            // no target: the pilot's full thrust
    CHECK(!flightAssist(in).rcsOnly && !flightAssist(in).world);
    in.limit = 0.25;
    CHECK_NEAR(flightAssist(in).maxAccel, 3, 1e-9);             // the lever
    in.limit = 1;
    in.hasTarget = true; in.range = 40;
    in.held = 0.1;
    const AssistOutput tap = flightAssist(in);
    CHECK_NEAR(tap.maxAccel, kFineAccel, 1e-9);
    CHECK(tap.rcsOnly && tap.shaped);
    in.held = 0.3 + kRampTime;
    const AssistOutput hold = flightAssist(in);
    CHECK_NEAR(hold.maxAccel, proximityCap(40, 12), 1e-9);
    CHECK(hold.maxAccel > 1.9 && hold.maxAccel < 2.2 && !hold.rcsOnly);   // firm, but not the full drive at 40 m
    in.held = 0.3 + kRampTime / 2;
    CHECK(flightAssist(in).maxAccel > kFineAccel && flightAssist(in).maxAccel < hold.maxAccel);   // ramping
    in.range = 800;
    CHECK_NEAR(flightAssist(in).maxAccel, 12, 1e-9);            // outside 500 m: unshaped
    CHECK_NEAR(proximityCap(kProximityRange, 12), 12, 1e-9);
    in.proximity = false; in.range = 40;
    CHECK_NEAR(flightAssist(in).maxAccel, 12, 1e-9);            // shaping off
    // Dampeners: no input, drifting: push against the drift, gently (RCS alone)
    in = AssistInput{}; in.aMax = 12; in.hasTarget = true; in.range = 30; in.dampen = true;
    in.relVel = {0.6, 0, 0};
    AssistOutput d = flightAssist(in);
    CHECK(d.world && d.damping && d.rcsOnly && d.thrustWorld.x < 0 && std::fabs(d.thrustWorld.y) < 1e-12);
    CHECK_NEAR(d.maxAccel, 0.4, 1e-9);                          // 0.6 m/s over 1.5 s
    in.relVel = {0.01, 0, 0};
    d = flightAssist(in);
    CHECK(d.damping && !d.world);                               // still enough: nothing to do
    // Under thrust: along the input, and the sideways drift still damped
    in.relVel = {0.3, 0, 0}; in.input = {0, 0, 1}; in.held = 2;
    d = flightAssist(in);
    CHECK(d.world && d.thrustWorld.z > 1.9 && d.thrustWorld.x < -0.19 && d.thrustWorld.x > -0.21);
    in.hasTarget = false;
    CHECK(!flightAssist(in).damping && !flightAssist(in).world);   // no target, no dampening
}

// RCS alone: the ship translates along the command at the requested acceleration with the main drive cold and the hull
// holding its attitude; and the dampeners, closing the loop through the world, bring a drifting tanker to rest beside us.
static void testFineMovesAndDampeners() {
    {
        QuietWorld w;
        const Quat q0 = w.ship.q;
        const Vec3 v0 = w.ship.vel;
        Controls c = holdAttitude(w.ship);
        c.thrustCmd = {1, 0, 0};   // sideways: the full drive would have to swing 90 degrees
        c.rcsOnly = true;
        c.maxAccel = 0.5;
        bool burned = false;
        for (int i = 0; i < 480; ++i) { w.step(1.0 / 240, c); burned |= w.ship.tel.burning; }
        // The gravity both feel is the same, so compare with a coasting twin
        QuietWorld twin;
        Controls tc = holdAttitude(twin.ship);
        for (int i = 0; i < 480; ++i) twin.step(1.0 / 240, tc);
        const Vec3 dv = (w.ship.vel - v0) - (twin.ship.vel - v0);
        const Vec3 want = w.ship.thrustFrame().rotate(Vec3{1, 0, 0}) * 1.0;   // 0.5 m/s^2 for 2 s
        Quat dq = w.ship.q * q0.conj();
        if (dq.w < 0) dq = -dq;
        const double turned = 2 * std::acos(std::min(1.0, dq.w)) / kDeg;
        std::printf("  RCS alone: dv %.3f m/s (want 1.000), %.3f off line; hull turned %.2f deg; drive %s\n", norm(dv), norm(dv - want), turned,
                    burned ? "burned" : "cold");
        CHECK(!burned && turned < 2 && norm(dv - want) < 0.1);
    }
    {
        const ShipSpec& tank = testTanker();
        QuietWorld w;
        w.tankerHull = &tank;
        const int id = w.addTanker(w.ship.pos + w.ship.podForward() * 60, w.ship.vel + Vec3{0.8, -0.5, 0.3}, w.ship.podForward());
        CHECK(id >= 0);
        if (id < 0) return;
        w.focusId = id;
        double t = 0;
        for (int i = 0; i < 240 * 30; ++i) {
            const World::Rendezvous z = w.rendezvous();
            AssistInput in;
            in.dampen = true; in.hasTarget = true; in.relVel = -(w.remote(id)->vel - w.ship.vel); in.range = z.range; in.aMax = w.ship.maxAccel();
            const AssistOutput o = flightAssist(in);
            Controls c = holdAttitude(w.ship);
            c.useWorldThrust = o.world; c.thrustWorld = o.thrustWorld; c.maxAccel = o.maxAccel; c.rcsOnly = o.rcsOnly;
            w.step(1.0 / 240, c);
            t += 1.0 / 240;
            if (norm(w.remote(id)->vel - w.ship.vel) < 0.03 && t > 1) break;
        }
        const double rel = norm(w.remote(id)->vel - w.ship.vel);
        std::printf("  dampeners: %.3f m/s relative after %.1f s (from 1.00)\n", rel, t);
        CHECK(rel < 0.03 && t < 15);
    }
}

// Multiplayer refuelling: a guest links against its mirror of the host's tanker (carried on its velocity between frames)
// and takes from the stock the host last gave; the host takes a guest's report from its tanker and gives it the pull.
static void testGuestRefuel() {
    const ShipSpec& tank = testTanker();
    const ShipSpec& recv = testReceiver();
    QuietWorld g;   // the guest
    g.authority = false;
    g.ship.setSpec(recv);
    g.ship.reset(g.ship.pos, g.ship.vel, g.ship.q);
    g.ship.prop = recv.propMax - 300;
    RemoteShip r;
    r.id = 900; r.name = "TANKER"; r.drone = true; r.faction = kNeutralFaction; r.spec = &tank;
    r.q = g.ship.q; r.vel = g.ship.vel; r.vis.boom = 1; r.stock = Items{}; r.stock[Item::Water] = 200; r.stock[Item::Oxygen] = 1e18; r.st.alive = true;
    const Vec3 offset = Vec3{0, 0, 10} - tank.ports[0].pos;   // its drogue 10 m ahead of our probe
    r.pos = g.ship.pointWorld(recv.ports[0].pos) + offset;
    r.at = g.time;
    g.remotes.push_back(r);
    CHECK_NEAR(g.nearestSupplier().dist, 10, 0.01);
    CHECK(g.refuelToggle() == "linking");
    Controls c = holdAttitude(g.ship);
    double gap = 0;
    for (int i = 0; i < 240 * 30 && g.fuel.active(); ++i) {
        g.step(1.0 / 240, c);
        if (i % 4 == 3) {   // the net layer places the mirror once a frame (60 Hz): here, on the same free-fall path as us
            RemoteShip& m = g.remotes[0];
            m.pos = g.ship.pointWorld(recv.ports[0].pos) + offset;
            m.vel = g.ship.vel;
            m.at = g.time;
        }
        Vec3 d, p;
        if (g.fuelEnds(d, p)) gap = std::max(gap, std::fabs(norm(d - p) - 10));
    }
    std::printf("  guest: took %.0f kg of the host's 200; the mirror's drogue stayed within %.3f m of 10 m; ended %d\n", g.fuel.moved[Item::Water], gap, int(g.fuel.ended));
    CHECK_NEAR(g.fuel.moved[Item::Water], 200, 1e-6);
    CHECK(g.fuel.ended == FuelLink::End::Empty && g.remotes[0].stock[Item::Water] < 1e-6);
    CHECK(gap < 0.05);   // carried forward between frames, it doesn't jump with the orbit (~1.7 km/s)
    // A mirror with no word for over a second: the link is lost, not broken
    CHECK(g.refuelToggle() == "linking");
    g.remotes[0].stock[Item::Water] = 50;
    for (int i = 0; i < 240 * 2 && g.fuel.active(); ++i) g.step(1.0 / 240, c);
    CHECK(g.fuel.ended == FuelLink::End::Lost);

    // The host's books: a guest's report takes water and rounds from the tanker, and its pull moves the tanker
    QuietWorld h;
    h.tankerHull = &tank;
    const int id = h.addTanker(h.ship.pos + Vec3{0, 0, 100}, h.ship.vel, {0, 0, 1});
    const double p0 = h.tankers[0].ship.prop;
    const Vec3 v0 = h.tankers[0].ship.vel;
    Items took; took[Item::Water] = 120; took[Item::CoilgunRounds] = 2;
    h.remoteFuel(7, id, 0, Vec3{0, 0, 10e3}, took);   // the line pulls the guest +z, so the tanker -z
    CHECK_NEAR(p0 - h.tankers[0].ship.prop, 120, 1e-6);
    CHECK(h.tankers[0].stock[Item::CoilgunRounds] == kTankerCoilgunRounds - 2 && h.remote(id)->stock[Item::Water] == 0);   // mirrored at the next step
    for (int i = 0; i < 24; ++i) h.step(1.0 / 240, holdAttitude(h.ship));
    CHECK_NEAR(h.remote(id)->stock[Item::Water], h.tankers[0].ship.prop - (tank.propMax - tank.cargoWater), 1e-6);
    CHECK(dot(h.tankers[0].ship.vel - v0 - (h.ship.vel - v0), Vec3{0, 0, -1}) > 0);   // pulled toward the guest
    for (int i = 0; i < 240; ++i) h.step(1.0 / 240, holdAttitude(h.ship));
    CHECK(h.remotePulls.empty());   // a report's pull lapses without the next one
}

// The drone tanker comes with the first wave and keeps station 12.5 km beyond the zone's edge on the pilots' side; pushed
// off station, it flies back.
static void testTankerStation() {
    World w;
    w.dronesPassive = true;
    w.tankerHull = &testTanker();
    w.depotHull = &testDepot();
    w.reset();
    Controls c = holdAttitude(w.ship);
    for (int i = 0; i < 240 * 5 && w.tankers.empty(); ++i) w.step(1.0 / 240, c);
    CHECK(w.tankers.size() == 2);   // the tanker, and the depot once
    if (w.tankers.size() != 2 || w.tankers[0].depot || !w.tankers[1].depot) return;
    const Vec3 depot0 = w.tankers[1].ship.pos;
    CHECK(!w.tankers[1].boom.out && w.tankers[1].stock[Item::CoilgunRounds] == kDepotCoilgunRounds && !w.hostile(w.tankers[1].id));
    CHECK(std::fabs(norm(depot0 - w.zonePos) - std::hypot(kDepotOut, 3000.0)) < 200);
    const double d0 = norm(w.tankers[0].ship.pos - w.zonePos);
    CHECK_NEAR(d0, kZoneRadius + kTankerStandoff, 200);
    CHECK(dot(w.tankers[0].ship.pos - w.zonePos, w.ship.pos - w.zonePos) > 0);   // on our side of the zone
    // Push it 3 km off station (as if it had been holding for a pilot while the zone drifted): it comes back.
    w.tankers[0].ship.teleport(w.tankers[0].ship.pos + normalized(cross(w.zonePos, w.tankers[0].ship.pos - w.zonePos)) * 3000, w.tankers[0].ship.vel);
    const double fuel0 = w.tankers[0].ship.prop;
    for (int i = 0; i < 240 * 150; ++i) w.step(1.0 / 240, c);
    Vec3 st, sv;
    CHECK(w.tankerStation(st, sv));
    const double off = norm(w.tankers[0].ship.pos - st);
    std::printf("  tanker: %.0f m from the zone at spawn; 3 km off station, back to %.0f m off after 150 s, using %.0f kg\n", d0, off,
                fuel0 - w.tankers[0].ship.prop);
    CHECK(off < 1100);   // back in its 1 km box
    CHECK(w.tankers.size() == 2 && norm(w.tankers[1].ship.pos - depot0) > 100);   // the depot free-falls on its own path
    CHECK(fuel0 - w.tankers[0].ship.prop < 300);
    CHECK(!w.hostile(w.tankers[0].id));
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

// Control styles (ShipSpec::control) on the Metis's figures. Fixed: the cockpit is the hull, so aiming turns the hull.
// Turret: an aim inside the turret's limits moves only the turret; outside them the hull turns.
static ShipSpec styled(ControlStyle s) {
    ShipSpec sp = metis::spec();
    sp.id = s == ControlStyle::Fixed ? "test-fixed" : "test-turret";
    sp.control = s;
    sp.turretYawMin = -150 * kDeg; sp.turretYawMax = 150 * kDeg; sp.turretPitchMin = -20 * kDeg; sp.turretPitchMax = 25 * kDeg;
    return sp;
}

// The fingerprint is stable for the same figures and changes with any figure the engine flies by
static void testSpecFingerprint() {
    const ShipSpec& m = metis::spec();
    CHECK(m.fingerprint != 0 && m.fingerprint == specFingerprint(m));
    ShipSpec a = m;
    CHECK(specFingerprint(a) == m.fingerprint);
    a.jetPower *= 1.0000001;
    CHECK(specFingerprint(a) != m.fingerprint);
    ShipSpec b = m;
    b.rcs[7].fmax += 1;
    CHECK(specFingerprint(b) != m.fingerprint);
    ShipSpec c = m;
    c.hullKey.push_back(0.5);
    CHECK(specFingerprint(c) != m.fingerprint);
}

// Slug damage follows the shooter's slug energy; the Metis's gun is the reference
static void testHitDamageByHull() {
    const ShipSpec& m = metis::spec();
    CHECK(std::fabs(World::hitDamage(Weapon::Slug, m) - kSlugDamage) < 1e-9);
    ShipSpec big = m;
    big.coilguns.slugMass = 10; big.coilguns.slugSpeed = 14000;
    CHECK(World::hitDamage(Weapon::Slug, big) > 10 * kSlugDamage);
    CHECK(World::hitDamage(Weapon::Plasma, big) == kBoltDamage);
    big.coilguns.slugLife = 4;
    CHECK(World::shotLife(Weapon::Slug, big) == 4);
}

// The cockpit stick shows the flight computer's commanded turn in the pilot's frame: deflected toward a new aim while the
// cockpit swings, centred once it holds. Pod (gimbal) and fixed cockpit both; signs as the stick's joints take them.
static void testStickShowsCommandedTurn() {
    auto check = [](const ShipSpec* sp) {
        QuietWorld w;
        if (sp) w.ship.setSpec(*sp);
        Controls c;
        c.podTarget = w.ship.qPod * Quat::fromAxisAngle({0, 1, 0}, 60 * kDeg);   // look left
        for (int i = 0; i < 30; ++i) w.step(1.0 / 240, c);
        CHECK(w.ship.tel.stick.y > 0.2);                                           // twisted left
        CHECK(std::fabs(w.ship.tel.stick.x) < 0.1 && std::fabs(w.ship.tel.stick.z) < 0.1);
        for (int i = 0; i < 240 * 8; ++i) w.step(1.0 / 240, c);
        CHECK(norm(w.ship.tel.stick) < 0.05);                                      // there: centred
        c.podTarget = w.ship.qPod * Quat::fromAxisAngle({1, 0, 0}, 30 * kDeg);    // nose down
        for (int i = 0; i < 30; ++i) w.step(1.0 / 240, c);
        CHECK(w.ship.tel.stick.x > 0.2);                                           // pushed forward
    };
    check(nullptr);
    static const ShipSpec fixed = styled(ControlStyle::Fixed);
    check(&fixed);
}

static void testFixedStyleTurnsHull() {
    static const ShipSpec sp = styled(ControlStyle::Fixed);
    QuietWorld w;
    w.ship.setSpec(sp);
    Controls c;
    c.podTarget = w.ship.q * Quat::fromAxisAngle({0, 1, 0}, 40 * kDeg);
    for (int i = 0; i < 240 * 6; ++i) w.step(1.0 / 240, c);
    CHECK(angleBetween(w.ship.qPod, w.ship.q) < 1e-6);                                    // cockpit rigid with the hull
    CHECK(dot(w.ship.q.rotate({0, 0, 1}), c.podTarget.rotate({0, 0, 1})) > std::cos(2 * kDeg));   // hull nose on the aim
}

// A fixed hull swinging onto the pilot's aim stops on it: the rate loop gets the braking profile's deceleration as a
// feed-forward. It used to trail the falling rate target and arrive still turning (Thebe and Amalthea overshot a
// 39-degree swing by 2.6 degrees, failing the qualification course's aim leg).
// The host's teleport moves a ship and sets its velocity, and keeps everything else (it isn't a respawn).
static void testShipTeleport() {
    QuietWorld w;
    Controls c;
    c.thrustCmd = {0, 0, 1};
    c.podTarget = w.ship.q * Quat::fromAxisAngle({0, 1, 0}, 30 * kDeg);
    for (int i = 0; i < 240; ++i) w.step(1.0 / 240, c);   // burn and turn for a second
    const double prop = w.ship.prop, heat = w.ship.heat;
    const Quat q = w.ship.q;
    const Vec3 rate = w.ship.w;
    CHECK(prop < w.ship.spec->propMax);
    const Vec3 to = w.ship.pos + Vec3{5000, -2000, 300}, v{100, 1700, -20};
    w.ship.teleport(to, v);
    CHECK(norm(w.ship.pos - to) < 1e-9 && norm(w.ship.vel - v) < 1e-9);
    CHECK(w.ship.prop == prop && w.ship.heat == heat && norm(w.ship.w - rate) < 1e-12);
    CHECK(std::fabs(dot(w.ship.q.rotate({0, 0, 1}), q.rotate({0, 0, 1})) - 1) < 1e-12);
}

static void testFixedStyleStopsOnAim() {
    static const ShipSpec sp = styled(ControlStyle::Fixed);
    QuietWorld w;
    w.ship.setSpec(sp);
    Controls c;
    c.podTarget = w.ship.q * Quat::fromAxisAngle(normalized(Vec3{1, 1, 0}), 40 * kDeg);   // yaw and pitch together
    bool reached = false;
    double past = 0;
    for (int i = 0; i < 240 * 5; ++i) {
        w.step(1.0 / 240, c);
        const double err = std::acos(std::clamp(dot(w.ship.q.rotate({0, 0, 1}), c.podTarget.rotate({0, 0, 1})), -1.0, 1.0));
        if (err < 1 * kDeg) reached = true;
        else if (reached) past = std::max(past, err);
    }
    CHECK(reached);
    CHECK(past < 0.5 * kDeg);   // once within a degree, it stays within it
    std::printf("  worst after arriving %.2f deg\n", past / kDeg);
}

static void testTurretStyle() {
    static const ShipSpec sp = styled(ControlStyle::Turret);
    {   // inside the limits: the turret looks, the hull holds
        QuietWorld w;
        w.ship.setSpec(sp);
        const Quat q0 = w.ship.q;
        Controls c;
        c.podTarget = w.ship.q * Quat::fromAxisAngle({0, 1, 0}, 90 * kDeg);
        for (int i = 0; i < 240 * 3; ++i) w.step(1.0 / 240, c);
        CHECK(dot(w.ship.qPod.rotate({0, 0, 1}), c.podTarget.rotate({0, 0, 1})) > std::cos(1 * kDeg));
        CHECK(dot(w.ship.q.rotate({0, 0, 1}), q0.rotate({0, 0, 1})) > std::cos(2 * kDeg));
    }
    {   // pitched beyond the turret's 25 degrees: the hull turns toward the aim
        QuietWorld w;
        w.ship.setSpec(sp);
        const Quat q0 = w.ship.q;
        Controls c;
        c.podTarget = w.ship.q * Quat::fromAxisAngle({1, 0, 0}, -60 * kDeg);   // 60 degrees up
        for (int i = 0; i < 240 * 6; ++i) w.step(1.0 / 240, c);
        CHECK(dot(w.ship.q.rotate({0, 0, 1}), q0.rotate({0, 0, 1})) < std::cos(20 * kDeg));
        CHECK(dot(w.ship.qPod.rotate({0, 0, 1}), c.podTarget.rotate({0, 0, 1})) > std::cos(3 * kDeg));
    }
    {   // an aim sweeping across inside the limits (8 deg/s): the turret tracks it and the hull stays put. The aim-rate
        // feed-forward used to read the hold (a target made from the hull's own attitude) as an aim rate: that cancels the
        // damping, so a hull left turning by an earlier manoeuvre (here 2 deg/s) kept turning while the turret chased.
        QuietWorld w;
        w.ship.setSpec(sp);
        const Quat q0 = w.ship.q;
        w.ship.w = {0.3 * kDeg, 2 * kDeg, 0};
        double worstAim = 0, worstHull = 0;
        for (int i = 0; i < 240 * 6; ++i) {
            Controls c;
            c.podTarget = q0 * Quat::fromAxisAngle({0, 1, 0}, (-24 + 8.0 * i / 240) * kDeg);
            w.step(1.0 / 240, c);
            if (i > 240) worstAim = std::max(worstAim, std::acos(std::clamp(dot(w.ship.qPod.rotate({0, 0, 1}), c.podTarget.rotate({0, 0, 1})), -1.0, 1.0)));
            worstHull = std::max(worstHull, std::acos(std::clamp(dot(w.ship.q.rotate({0, 0, 1}), q0.rotate({0, 0, 1})), -1.0, 1.0)));
        }
        CHECK(worstAim < 1 * kDeg);
        CHECK(worstHull < 2 * kDeg);   // the leftover turn damps out
    }
}

// RCS translation goes where it's asked: a slide along the hull's +Y (the body held still) pushes along +Y, not off to the side.
// The request is more than the nozzles can give, and the solver's nearest answer to it used to carry a sideways part
// (the Metis: 0.95 m/s^2 off-axis on a 19 m/s^2 slide; the Adrastea's 22.5-degree blocks: 4.6 on 11).
static void testRcsSlideOnAxis() {
    QuietWorld w;
    const Vec3 dir = w.ship.q.rotate({0, 1, 0});
    const Vec3 v0 = w.ship.vel;
    Controls c = holdAttitude(w.ship);
    c.useWorldThrust = true;
    c.thrustWorld = dir;
    c.maxAccel = 30;
    c.rcsAssist = true;
    c.bodyRateMax = 1e-4;   // the hull holds, so only the RCS can push sideways (as the qualification course does)
    for (int i = 0; i < 240; ++i) w.step(1.0 / 240, c);
    const Vec3 dv = w.ship.vel - v0;
    const double along = dot(dv, dir), off = norm(dv - dir * along);
    CHECK(along > 5);
    CHECK(off < 0.3);
    std::printf("  slide %.2f m/s along, %.2f off-axis in 1 s\n", along, off);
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

// addDrone places one hostile drone where asked (waves use it; so does staging a fight for screenshots).
static void testAddDrone() {
    World w;
    w.dronesPassive = true;
    w.reset();
    const Vec3 at = w.ship.bodyOrigin() + Vec3{0, 0, 3000};
    const int id = w.addDrone(at, w.ship.vel, w.ship.bodyOrigin() - at);
    CHECK(isDroneId(id) && w.drones.size() == 1 && w.drones[0].id == id);
    const RemoteShip* r = w.remote(id);
    CHECK(r && r->drone && r->faction == kDroneFaction);
    CHECK(r && norm(r->pos - at) < 5);
    CHECK(w.drones[0].level == w.droneLevel);
    CHECK(w.hostile(id));
    // nose toward the look direction
    CHECK(dot(w.drones[0].ship.q.rotate({0, 0, 1}), normalized(w.ship.bodyOrigin() - at)) > 0.99);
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
// A chosen hull takes over at the next spawn, with its own full tanks and magazines
static void testHullChangesAtSpawn() {
    static ShipSpec other = [] { ShipSpec s = metis::spec(); s.id = "test-other"; s.propMax = 5000; s.coilguns.muzzles.resize(1); return s; }();
    QuietWorld w;
    w.hull = &other;
    CHECK(w.ship.spec->id == "metis");   // no change until the next spawn
    w.eject();
    run(w, kShipRespawnDelay + 0.2, holdAttitude(w.ship));
    CHECK(w.self.alive && w.ship.spec == &other);
    CHECK(w.ship.prop == 5000 && w.ship.ammo.size() == 1);
}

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

// A hull with no coilgun (no magazines): the trigger neither fires nor reports the gun empty
static void testCoilTriggerWithoutCoilgun() {
    QuietWorld w;
    w.ship.ammo.clear();
    Controls c = holdAttitude(w.ship);
    for (int k = 1; k <= 3; ++k) {
        c.coilTrigger = k;
        for (int i = 0; i < 240; ++i) w.step(1.0 / 240, c);
    }
    CHECK(w.ship.coilDry == 0);
    CHECK(w.slugsFired == 0);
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
    // The flight itself is the io-jupiter scenario (flight tier)
}

// Time warp's coasting shortcut: a settled ship coasts exactly as the full step would move it.
// Waiting days for a window under 1000x warp, the autopilot runs every step: it must not re-predict the whole
// wait each time (it did, every 2 s of game time, and held 1000x down to ~100x).
static void testWaitingIsCheap() {
    World w; w.dronesEnabled = false; w.reset(); w.coastFast = true;
    nav::Autopilot ap;
    ap.setPrefs({nav::TripMode::Efficient, 0.15});   // waits days for the cheapest window
    ap.engage(w, kEuropa, 300e3);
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
    // The departure and arrivals are the europa-* scenarios (flight tier)
}

// While the autopilot flies, the pod is locked to the drive axis: the pilot looks where the thrust goes, and the pod
// doesn't fight the body's swings. As a flight director (advisory) it leaves the pod to the pilot.
static void testAutopilotLocksPodToDrive() {
    QuietWorld w;
    w.ship.reset({0, 0, env::kRIo + 300e3}, {std::sqrt(env::kMuIo / (env::kRIo + 300e3)), 0, 0}, Quat::fromAxisAngle({0, 1, 0}, 0.4));
    w.ship.qPod = Quat::fromAxisAngle({1, 0, 0}, 0.9);   // the pilot looking somewhere else
    nav::Autopilot ap;
    ap.engage(w, kEuropa, 300e3);
    Controls c;
    c.podTarget = w.ship.qPod;
    CHECK(ap.control(w, c));
    CHECK(angleBetween(c.podTarget, w.ship.q) < 1e-9);
    nav::Autopilot fd;
    fd.setAdvisory(true);
    fd.engage(w, kEuropa, 300e3);
    Controls d;
    d.podTarget = w.ship.qPod;
    fd.control(w, d);
    CHECK(angleBetween(d.podTarget, w.ship.qPod) < 1e-9);
}

// Trip modes trade time for delta-v, and the autopilot refuses a trip it can't finish with the reserve left
static void testTripModes() {
    QuietWorld w;
    nav::Transfer t[3];
    const nav::TripMode modes[] = {nav::TripMode::Efficient, nav::TripMode::Balanced, nav::TripMode::Timely};
    for (int i = 0; i < 3; ++i) t[i] = nav::planTransfer(w, kEuropa, w.time, 300e3, 300e3, {modes[i], 0.15});
    auto total = [&](const nav::Transfer& x) { return x.tDepart - w.time + x.tof; };
    for (int i = 0; i < 3; ++i) CHECK(t[i].ok && t[i].fits);
    CHECK(t[0].dv() <= t[1].dv() + 1e-6 && t[1].dv() <= t[2].dv() + 1e-6);
    CHECK(total(t[0]) >= total(t[1]) - 1 && total(t[1]) >= total(t[2]) - 1);
    CHECK(total(t[0]) > total(t[2]) + 3600);   // from the start orbit: Efficient waits days for a window
    // The reserve
    CHECK(nav::usableDeltaV(w.ship, 0) > nav::usableDeltaV(w.ship, 0.15));
    CHECK(std::fabs(nav::usableDeltaV(w.ship, 0) - w.ship.deltaV()) < 1e-6);
    w.ship.prop = 0.10 * metis::kPropMax;
    CHECK(nav::usableDeltaV(w.ship, 0.15) == 0);
    const nav::Transfer tight = nav::planTransfer(w, kEuropa, w.time, 300e3, 300e3, {}, 500);
    CHECK(tight.ok && !tight.fits);
    w.ship.prop = 0.25 * metis::kPropMax;   // ~1.7 km/s usable keeping 15%: short of the ~2.5 km/s trip
    nav::Autopilot ap;
    ap.engage(w, kEuropa, 300e3);
    CHECK(ap.phase() == nav::Autopilot::Phase::Failed);
    CHECK(ap.status().find("not enough propellant") == 0);
    ap.setPrefs({nav::TripMode::Balanced, 0.0});   // no reserve: ~3.8 km/s, enough
    ap.engage(w, kEuropa, 300e3);
    CHECK(ap.phase() != nav::Autopilot::Phase::Failed);
}

// The escape hyperbola: right energy, the asymptote where asked, and from a circular orbit at the right point, a purely
// sideways burn (periapsis) that's cheaper than pointing along v_inf
static void testEscapeVelocity() {
    const double mu = env::kMuIo, r = env::kRIo + 300e3;
    auto asymptote = [&](const Vec3& rr, const Vec3& v) {
        const Vec3 h = cross(rr, v), ev = cross(v, h) / mu - rr / norm(rr);
        const double e = norm(ev), nuInf = std::acos(-1 / e);
        const Vec3 eh = ev / e, q = cross(h / norm(h), eh);
        return eh * std::cos(nuInf) + q * std::sin(nuInf);
    };
    const Vec3 hRef{0, 1, 0};   // orbiting about +Y: z -> x
    for (double ang : {30.0, 90.0, 114.0, 160.0, 220.0, 300.0}) {
        const Vec3 vInf = Vec3{std::sin(ang * kDeg), 0, std::cos(ang * kDeg)} * 2000;   // ang from +Z, turning about +Y
        const Vec3 rr{0, 0, r};
        const nav::EscapeSolution sol = nav::escapeVelocity(mu, rr, vInf, hRef);
        CHECK(sol.ok);
        CHECK(std::fabs(norm2(sol.v) / 2 - mu / r - 2000.0 * 2000 / 2) < 1);           // energy
        CHECK(norm(asymptote(rr, sol.v) - vInf / 2000) < 1e-6);                         // outgoing asymptote
        CHECK(dot(cross(rr, sol.v), hRef) > 0);                                         // same turning sense
    }
    // At the periapsis point the burn is purely sideways
    const double e = 1 + r * 2000.0 * 2000 / mu, nuInf = std::acos(-1 / e);
    const Vec3 vInf = Vec3{std::sin(nuInf), 0, std::cos(nuInf)} * 2000;
    const nav::EscapeSolution sol = nav::escapeVelocity(mu, {0, 0, r}, vInf, hRef);
    CHECK(sol.ok && std::fabs(sol.v.z) < 1e-3 * norm(sol.v) && sol.v.x > 0);
    const Vec3 u{std::sqrt(mu / r), 0, 0};
    const double naive = norm(vInf / 2000 * norm(sol.v) - u);   // the old guess: post-burn velocity along v_inf
    CHECK(norm(sol.v - u) < naive - 250);   // 1426 vs 1712 m/s for v_inf 2 km/s from 300 km
}

// The burn preview: the two-body orbit summary, and a prograde burn in a circular Io orbit raising the far side
static void testBurnPreview() {
    {   // circular, 300 km
        const double r = env::kRIo + 300e3, v = std::sqrt(env::kMuIo / r);
        const nav::OrbitSummary o = nav::orbitSummary(kIo, {r, 0, 0}, {0, 0, v});
        CHECK(o.bound && !o.impact);
        CHECK(std::fabs(o.periAlt - 300e3) < 1 && std::fabs(o.apoAlt - 300e3) < 1);
        const nav::OrbitSummary esc = nav::orbitSummary(kIo, {r, 0, 0}, {0, 0, v * 1.5});   // above escape speed (1.414x)
        CHECK(!esc.bound && esc.vInf > 0);
        const nav::OrbitSummary dive = nav::orbitSummary(kIo, {r, 0, 0}, {0, 0, v * 0.5});
        CHECK(dive.bound && dive.impact);
    }
    QuietWorld w;
    const double r = env::kRIo + 300e3, v = std::sqrt(env::kMuIo / r);
    w.ship.reset({0, 0, r}, {v, 0, 0}, Quat{});
    nav::Gate g;
    g.burnNow = true;
    g.tIgnite = w.time;
    g.tCutoff = w.time + 10;
    g.dir = {1, 0, 0};   // prograde
    g.dv = 100;
    const nav::BurnPreview bp = nav::previewBurn(w, g, kEuropa);
    CHECK(bp.ok);
    CHECK(bp.body == kIo);
    CHECK(bp.before.size() > 10 && bp.after.size() > 10);
    CHECK(std::fabs(bp.orbitBefore.periAlt - 300e3) < 5e3 && std::fabs(bp.orbitBefore.apoAlt - 300e3) < 5e3);
    CHECK(std::fabs(bp.orbitAfter.periAlt - 300e3) < 5e3);   // the burn point stays the periapsis
    CHECK(bp.orbitAfter.apoAlt > 700e3);                     // ~100 m/s at 1.6 km/s raises the far side several hundred km
    // A burn later on: the preview is centred on its midpoint, along the path
    g.burnNow = false;
    g.tIgnite = w.time + 600;
    g.tCutoff = w.time + 620;
    const nav::BurnPreview later = nav::previewBurn(w, g, -1);
    CHECK(later.ok && std::fabs(later.tBurn - (w.time + 610)) < 1e-6);
    CHECK(std::fabs(norm(later.burnAt) - r) < 5e3);
    CHECK(norm(later.burnAt - bp.burnAt) > 100e3);   // ten minutes along the orbit
    // The stretch still to fly ends at the burn
    CHECK(later.toBurn > 1 && later.toBurn < later.before.size());
    CHECK(norm(later.before[later.toBurn - 1] - later.burnAt) < 50e3);
    CHECK(bp.toBurn <= 1);   // burning now: nothing left before it
    nav::Gate none;
    CHECK(!nav::previewBurn(w, none, -1).ok);
    // A path that strikes a body before the burn: said so, drawn to the impact, no made-up burn (it used to place the
    // burn where the ship was and draw nonsense)
    w.ship.reset({0, 0, r}, {0, 0, -1000}, Quat{});   // falling straight at Io
    g.tIgnite = w.time + 3600;
    g.tCutoff = w.time + 3620;
    const nav::BurnPreview hit = nav::previewBurn(w, g, -1);
    CHECK(hit.ok && hit.hitsFirst == kIo && hit.body == kIo);
    CHECK(hit.toBurn == hit.before.size() && hit.after.empty());
    CHECK(norm(hit.burnAt) < env::kRIo + 20e3);   // the path ends at the surface
    CHECK(later.hitsFirst < 0);
}

// Scenarios start from a fresh world with a full tank, and the departure skips its wait to just before the burn.
static void testScenarioSetups() {
    for (const std::string& id : scenario::ids()) {
        const auto sc = scenario::make(id);
        World w;
        scenario::freshWorld(w);
        nav::Autopilot ap;
        std::string why;
        CHECK(sc && sc->setup(w, ap, why));
        CHECK(w.dronesEnabled == false && w.drones.empty());
        if (id != "europa-departure") CHECK(w.ship.prop == metis::kPropMax);
        else {
            CHECK(w.ship.prop > metis::kPropMax - 5);   // the skipped coast: attitude jets at most
            CHECK(ap.nextBurnAt(w) - w.time < 300 && ap.nextBurnAt(w) - w.time > 200);
        }
    }
}

// The pose history (1 s of our own poses) survives the clock jumping back, as when one scenario follows another: the old
// timeline's samples used to never age out, piling up until trimming them froze the game.
static void testPoseHistoryClockJump() {
    World w;
    Controls c;
    w.time = 20000;
    run(w, 2, c);
    CHECK(w.poseHistorySize() <= 241);
    w.time = 100;   // a new scenario starts earlier
    run(w, 2, c);
    CHECK(w.poseHistorySize() <= 241);
}

// The qualification course: a gimballed pod faces along the hull through the drive and the stop (the hull swings 180 degrees
// to burn retrograde). It used to hold the course's start direction, so the pilot looked backwards through the stop.
static void testQualifyPodFollowsHull() {
    const auto sc = scenario::make("qualify");   // the world's hull: the code-built Metis here
    World w;
    scenario::freshWorld(w);
    nav::Autopilot ap;
    std::string why;
    CHECK(sc->setup(w, ap, why));
    const double t0 = w.time;
    double worst = 0, swung = 0;
    const Vec3 fwd0 = w.ship.bodyForward();
    while (w.time - t0 < 12) {   // settle 1 s, drive 5 s, the stop (flip and burn); the yaw leg after it leads with the pod
        Controls c;
        c.podTarget = w.ship.qPod;
        sc->pilot(w, c);
        w.step(1.0 / 240, c);
        sc->observe(w, ap);
        const Vec3 podFwd = w.ship.qPod.rotate({0, 0, 1});
        if (w.time - t0 > 1.5) worst = std::max(worst, std::acos(std::clamp(dot(podFwd, w.ship.bodyForward()), -1.0, 1.0)));
        swung = std::max(swung, std::acos(std::clamp(dot(fwd0, w.ship.bodyForward()), -1.0, 1.0)));
    }
    CHECK(swung > 150 * kDeg);    // the stop's flip happened in this window
    CHECK(worst < 15 * kDeg);     // the pod faced along it (slew lag only)
    std::printf("  pod-to-hull worst %.1f deg through the drive and stop (hull swung %.0f deg)\n", worst / kDeg, swung / kDeg);
}

// Community hulls (phase 5c) are known by id and fingerprint: a modified copy flies beside our own, which keeps its id
static void testForeignSpecs() {
    ShipSpec ours = metis::spec();
    ours.id = "test-kite";
    const ShipSpec& mine = registerShipSpec(ours);
    ShipSpec mod = ours;
    mod.g.xPos = 12;   // a modified copy
    const ShipSpec& theirs = registerForeignSpec(mod);
    CHECK(&theirs != &mine && theirs.foreign && !mine.foreign);
    CHECK(theirs.fingerprint != mine.fingerprint);
    CHECK(findShipSpec("test-kite") == &mine);                                   // by id: ours
    CHECK(findShipSpec("test-kite", theirs.fingerprint) == &theirs);
    CHECK(findShipSpec("test-kite", mine.fingerprint) == &mine);
    CHECK(&registerForeignSpec(mod) == &theirs);                                 // brought again: the same one
    CHECK(&registerForeignSpec(ours) == &mine);                                  // a copy of ours: ours
    bool listed = false;
    for (const ShipSpec* s : shipSpecs()) listed |= s == &theirs;
    CHECK(!listed);                                                              // not in our ship choice
}

// Conformance (phase 5a): an honest pilot is never flagged. Fly the whole qualification course (drive, flip and stop,
// turns, RCS, aim tracking, weapons, a station arrival) in each control style and feed the host's checker the state
// stream at the network's rate (30 a second) and every shot.
static void testConformanceHonest() {
    for (ControlStyle style : {ControlStyle::Gimbal, ControlStyle::Fixed, ControlStyle::Turret}) {
        static ShipSpec specs[3];
        specs[int(style)] = style == ControlStyle::Gimbal ? metis::spec() : styled(style);
        const ShipSpec& sp = specs[int(style)];
        const auto sc = scenario::make("qualify");
        World w;
        scenario::freshWorld(w);
        w.ship.setSpec(sp);
        nav::Autopilot ap;
        std::string why;
        CHECK(sc->setup(w, ap, why));
        Conformance cf([&w](const Vec3& p, double t) { return w.gravityAt(p, t); });
        std::vector<Violation> all;
        int steps = 0, shots = 0;
        const double t0 = w.time;
        while (!sc->finished(w, ap) && w.time - t0 < sc->maxSeconds()) {
            Controls c;
            c.podTarget = w.ship.qPod;
            sc->pilot(w, c);
            w.step(1.0 / 240, c);
            sc->observe(w, ap);
            for (const ShotEvent& e : w.outShots)
                if (e.owner == w.localId) { ++shots; for (const Violation& v : cf.shot(*w.ship.spec, e)) all.push_back(v); }
            w.outShots.clear();
            if (++steps % 8 == 0)
                for (const Violation& v : cf.state(*w.ship.spec, w.time, w.ship.bodyOrigin(), w.ship.vel, w.ship.q, w.ship.qPod, w.self.alive)) all.push_back(v);
        }
        for (const Violation& v : all) std::printf("  %s: flagged %s: %s\n", sp.id.c_str(), checkName(v.check), v.detail.c_str());
        CHECK(all.empty());
        CHECK(shots > 10);   // the weapons leg fired
        std::printf("  %s: %.0f s, %d shots, %zu flags\n", sp.id.c_str(), w.time - t0, shots, all.size());
    }
}

// Conformance: each kind of cheat is caught, and a respawn starts a new life (ammunition, delta-v)
static void testConformanceCheats() {
    const ShipSpec& sp = metis::spec();
    auto fresh = [&] { return Conformance([](const Vec3&, double) { return Vec3{}; }); };
    auto flags = [](const std::vector<Violation>& v, Check c) { for (const Violation& x : v) if (x.check == c) return true; return false; };
    const Quat q{};
    const double dt = 1.0 / 30, aMax = Conformance::maxAccel(sp);
    std::printf("  metis envelope: %.0f m/s^2, %.0f km/s\n", aMax, Conformance::maxDeltaV(sp) / 1000);
    {   // honest full burn at the envelope: no flag; twice the envelope: flagged
        Conformance cf = fresh();
        Vec3 p{}, v{};
        bool any = false;
        for (int i = 0; i < 60; ++i) { v += Vec3{0, 0, aMax} * dt; p += v * dt; any |= !cf.state(sp, i * dt, p, v, q, q, true).empty(); }
        CHECK(!any);
        bool fast = false;
        for (int i = 60; i < 120; ++i) { v += Vec3{0, 0, 2.5 * aMax} * dt; p += v * dt; fast |= flags(cf.state(sp, i * dt, p, v, q, q, true), Check::Accel); }
        CHECK(fast);
    }
    {   // refuelling: a fuel line's pull is allowed while reported, and water taken earns back delta-v
        Conformance cf = fresh();
        Vec3 p{}, v{};
        const double pull = 100e3 / Ship(sp).mp.mass;   // 100 kN from the line (it breaks past 120 kN held)
        cf.state(sp, 0, p, v, q, q, true);
        bool any = false, control = false;   // near the margin, plus the pull: allowed only while tethered
        Conformance un = fresh();
        un.state(sp, 0, p, v, q, q, true);
        for (int i = 1; i < 30; ++i) {
            cf.tethered(i * dt, 100e3);
            v += Vec3{0, 0, 1.24 * aMax + pull} * dt; p += v * dt;
            any |= flags(cf.state(sp, i * dt, p, v, q, q, true), Check::Accel);
            control |= flags(un.state(sp, i * dt, p, v, q, q, true), Check::Accel);
        }
        CHECK(!any && control);
        Conformance dv = fresh();   // burn 1.5 tanks' worth, refuelling a full tank halfway: no flag
        Vec3 p2{}, v2{};
        const double a = 0.9 * aMax, tBurn = 1.5 * Conformance::maxDeltaV(sp) / a;
        bool over = false;
        dv.state(sp, 0, p2, v2, q, q, true);
        for (int i = 1; i * dt < tBurn; ++i) {
            if (i == int(0.5 * tBurn / dt)) dv.refuelled(sp, sp.propMax);
            v2 += Vec3{0, 0, a} * dt; p2 += v2 * dt;
            over |= flags(dv.state(sp, i * dt, p2, v2, q, q, true), Check::DeltaV);
        }
        CHECK(!over);
    }
    {   // teleport with an honest velocity
        Conformance cf = fresh();
        cf.state(sp, 0, {}, {}, q, q, true);
        CHECK(flags(cf.state(sp, dt, {0, 500, 0}, {}, q, q, true), Check::Jump));
    }
    {   // spinning the hull far past its rate
        Conformance cf = fresh();
        cf.state(sp, 0, {}, {}, q, q, true);
        const Quat r = Quat::fromAxisAngle({0, 1, 0}, 30 * kDeg);   // 900 deg/s
        CHECK(flags(cf.state(sp, dt, {}, {}, r, r, true), Check::Turn));
    }
    {   // a respawn may jump anywhere
        Conformance cf = fresh();
        cf.state(sp, 0, {}, {}, q, q, true);
        cf.state(sp, dt, {}, {}, q, q, false);
        CHECK(cf.state(sp, 2 * dt, {9e5, 0, 0}, {0, 1700, 0}, q, q, true).empty());
    }
    {   // so may a spawn that never passed through death (joining a game), told by the life number
        Conformance cf = fresh();
        cf.state(sp, 0, {}, {}, q, q, true, 1);
        CHECK(cf.state(sp, dt, {9e5, 0, 0}, {0, 1700, 0}, Quat::fromAxisAngle({0, 1, 0}, 2.0), q, true, 2).empty());
        CHECK(!cf.state(sp, 2 * dt, {0, 0, 0}, {0, 1700, 0}, q, q, true, 2).empty());   // but not twice in one life
    }
    {   // shots: wrong speed, far from the ship, too fast, too many slugs
        Conformance cf = fresh();
        cf.state(sp, 0, {}, {}, q, q, true);
        const double vb = sp.repeaters.boltSpeed;
        CHECK(flags(cf.shot(sp, {1, 1, Weapon::Plasma, 0.01, {}, {0, 0, 2 * vb}, {}}), Check::ShotSpeed));
        CHECK(flags(cf.shot(sp, {1, 2, Weapon::Plasma, 0.01, {0, 3000, 0}, {0, 0, vb}, {}}), Check::ShotOrigin));
        bool rate = false;
        for (unsigned i = 0; i < 200; ++i) rate |= flags(cf.shot(sp, {1, 10 + i, Weapon::Plasma, 0.02 + i * 0.002, {}, {0, 0, vb}, {}}), Check::FireRate);
        CHECK(rate);
        Conformance honest = fresh();
        honest.state(sp, 0, {}, {}, q, q, true);
        bool any = false;   // the repeaters' own rate, for 10 s
        for (unsigned i = 0; i < unsigned(10 * sp.repeaters.rate); ++i) any |= !honest.shot(sp, {1, i, Weapon::Plasma, i / sp.repeaters.rate, {}, {0, 0, vb}, {}}).empty();
        CHECK(!any);
        CHECK(honest.shot(sp, {1, 5, Weapon::Plasma, 20.0, {}, {0, 0, 3 * vb}, {}}).empty());   // a repeat (same seq) is ignored
        Conformance ammo = fresh();
        const int rounds = sp.coilguns.rounds * int(sp.coilguns.muzzles.size());
        bool out = false;
        for (int i = 0; i <= rounds; ++i)
            out |= flags(ammo.shot(sp, {1, unsigned(i), Weapon::Slug, i * (sp.coilguns.cooldown + 0.1), {}, {0, 0, sp.coilguns.slugSpeed}, {}}), Check::Ammo);
        CHECK(out);
    }
}

// Every gate has a name: a burn under way keeps the name of the stage that lit it (it used to read just "burn")
static void testBurnNames() {
    const auto sc = scenario::make("europa-arrival");   // the capture burn lights within seconds
    World w;
    scenario::freshWorld(w);
    w.coastFast = true;
    nav::Autopilot ap;
    std::string why;
    CHECK(sc->setup(w, ap, why));
    const double t0 = w.time;
    nav::Gate g;
    for (int i = 0; !g.burnNow && w.time - t0 < 120; ++i) {
        Controls c;
        c.podTarget = w.ship.qPod;
        ap.control(w, c);
        w.step(1.0 / 240, c);
        if (i % 24 == 0) g = ap.nextGate(w);
    }
    CHECK(g.burnNow);
    CHECK(g.name == "capture");
}

// One autopilot, trip after trip (the game reuses it): a trip starting with the clock earlier than the last one ended still
// turns onto its burn ahead of time. The turn timer used to be left on the old clock, holding the turn to the last seconds.
static void testAutopilotReusedAfterClockJump() {
    nav::Autopilot ap;
    std::string why;
    {   // an earlier trip, late on the clock
        World w;
        scenario::freshWorld(w);
        w.time = 1e6;
        const auto sc = scenario::make("europa-departure");   // coasting to its burn: the turn timer is running
        CHECK(sc->setup(w, ap, why));
        for (int i = 0; i < 240 * 30; ++i) { Controls c; c.podTarget = w.ship.qPod; ap.control(w, c); w.step(1.0 / 240, c); }
    }
    World w;
    scenario::freshWorld(w);
    w.coastFast = true;
    const auto sc = scenario::make("europa-departure");
    CHECK(sc->setup(w, ap, why));
    const double t0 = w.time;
    double worst = 0, next = 0;
    bool burning = false;
    for (int i = 0; !burning && w.time - t0 < 3 * 3600; ++i) {
        Controls c;
        c.podTarget = w.ship.qPod;
        ap.control(w, c);
        w.step(1.0 / 240, c);
        if (w.time < next) continue;
        next = w.time + 1;
        const double tb = ap.nextBurnAt(w);
        if (tb < 0 || tb - w.time > 70) continue;
        const nav::Gate g = ap.nextGate(w);
        burning = g.burnNow;
        if (!burning && norm(g.dir) > 0.5 && g.tIgnite - w.time < 55)
            worst = std::max(worst, std::acos(std::clamp(dot(w.ship.bodyForward(), g.dir), -1.0, 1.0)) / kDeg);
    }
    CHECK(burning);
    std::printf("    worst lineup in the burn's last 55 s: %.1f deg\n", worst);
    CHECK(worst < 5);
}

// Time warp eases at a steady log-scale pace, and ahead of a burn its ceiling brings it down to 1x just in time with no
// lurch (it used to drop from 1000x to 1x in one frame)
static void testTimeWarpEasing() {
    const double dt = 1.0 / 60;
    double w = 1;
    int frames = 0;
    while (w < 999.9 && frames < 10000) { w = warpStep(w, 1000, dt); ++frames; }
    CHECK(std::fabs(frames * dt - 3 * kWarpDecadeSeconds) < 0.05);   // 1x -> 1000x: three decades
    CHECK(warpStep(999, 1000, 1.0) == 1000);                          // no overshoot
    CHECK(warpStep(10, 1, 100) == 1);
    // Easing down ahead of a burn's lead-in 1,000 game-seconds away, from 1000x
    double left = 1000, slowest = 1;
    w = std::min(1000.0, warpCeiling(left));   // (coming up, the ceiling already held it there)
    for (int i = 0; i < 100000 && left > 0; ++i) {
        const double ceiling = warpCeiling(left);
        const double next = std::min(warpStep(w, std::min(1000.0, ceiling), dt), ceiling);
        slowest = std::min(slowest, next / w);
        w = next;
        left -= w * dt;
    }
    CHECK(w < 1.1);                                                      // at 1x when the lead-in comes
    CHECK(slowest > std::exp(-std::log(10.0) / kWarpDecadeSeconds * dt) * 0.98);   // never faster than the steady pace
}

// A burn's countdown to cut-off runs down to 0:00 when it cuts off (it used to stick at 0:02, the coast estimate's
// turning pad), and tracks the real end through the burn's tail
static void testBurnCutoffCountdown() {
    const auto sc = scenario::make("europa-arrival");   // the capture burn lights within seconds
    World w;
    scenario::freshWorld(w);
    w.coastFast = true;
    nav::Autopilot ap;
    std::string why;
    CHECK(sc->setup(w, ap, why));
    std::vector<std::pair<double, double>> said;   // (time, predicted cut-off)
    double end = -1;
    for (int i = 0; i < 240 * 1200 && end < 0; ++i) {
        Controls c;
        c.podTarget = w.ship.qPod;
        ap.control(w, c);
        w.step(1.0 / 240, c);
        if (i % 24) continue;
        const nav::Gate g = ap.nextGate(w);
        if (g.burnNow && g.burning) said.push_back({w.time, g.tCutoff});
        else if (!said.empty()) end = w.time;
    }
    CHECK(end > 0 && said.size() > 20);
    double worstTail = 0;
    for (const auto& [t, cut] : said)
        if (end - t < 10) worstTail = std::max(worstTail, std::fabs(cut - end));
    std::printf("    capture burn %.0f s; predicted cut-off off by %.2f s at worst in its last 10 s\n", end - said.front().first, worstTail);
    CHECK(worstTail < 1.0);
}

// The generic mass model (ShipSpec) reproduces the Metis's own exactly, bit for bit, across load states: the Metis
// flies through ShipSpec with no change in behaviour
static void testShipSpecMatchesMetis() {
    const ShipSpec& sp = metis::spec();
    for (double prop : {0.0, 300.0, 600.0, 4321.5, metis::kPropMax})
        for (double radExt : {0.0, 0.37, 1.0})
            for (auto [l, r] : {std::pair{24, 24}, {0, 24}, {7, 0}}) {
                const MassProps a = metis::massProps(prop, radExt, l, r), b = massProps(sp, prop, radExt, {l, r});
                CHECK(a.mass == b.mass && a.podInertia == b.podInertia && a.jacket == b.jacket);
                for (int i = 0; i < 3; ++i) {
                    CHECK(a.com[i] == b.com[i]);
                    for (int j = 0; j < 3; ++j) CHECK(a.inertia.m[i][j] == b.inertia.m[i][j] && a.invInertia.m[i][j] == b.invInertia.m[i][j]);
                }
            }
    CHECK(sp.rcs.size() == metis::rcsThrusters().size() && sp.drives.size() == 2 && sp.coilguns.muzzles.size() == 2);
    CHECK(sp.inHull(Vec3{metis::kNacelleX, 0, 0}, 1.0) && !sp.inHull(Vec3{0, 5, 0}, 1.0));
}

// ---------------- Flight tier: the autopilot trips (core/Scenarios). With a display, run them in the game instead:
// jovian-skies --scenario all. These are the same trips at a fixed 240 Hz, for machines without one.
static void runScenario(const char* id) {
    const auto sc = scenario::make(id);
    CHECK(sc != nullptr);
    if (!sc) return;
    World w;
    const scenario::Result r = scenario::runHeadless(*sc, w, [](const World& w, const nav::Autopilot& ap) {
        std::printf("    t+%.1f h  %s: %s\n", w.time / 3600, nav::Autopilot::phaseName(ap.phase()), ap.status().c_str());
    });
    std::printf("  %s: %s — %s\n", id, r.pass ? "PASS" : "FAIL", r.summary.c_str());
    if (!r.pass) { std::printf("FAIL scenario %s\n", id); ++g_failures; }
}
static void scenarioEuropaDeparture() { runScenario("europa-departure"); }
static void scenarioEuropaArrival() { runScenario("europa-arrival"); }
static void scenarioEuropaHeadOn() { runScenario("europa-headon"); }
static void scenarioIoJupiter() { runScenario("io-jupiter"); }

// Tiers: fast runs after every build (keep it to seconds), commit before committing, flight (the autopilot trips) only
// when asked. `sj_core_tests [fast|commit|commit_only|flight|all] [name...]`; with no tier, fast + commit.
enum class Tier { Fast, Commit, Flight };

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // progress shows as it happens, even into a file
    struct Test { const char* name; void (*fn)(); Tier tier; };
    const Test tests[] = {
        {"testQuaternions", testQuaternions, Tier::Fast},
        {"testLifeSupport", testLifeSupport, Tier::Fast},
        {"testFuelLink", testFuelLink, Tier::Fast},
        {"testTankerRefuel", testTankerRefuel, Tier::Fast},
        {"testRendezvous", testRendezvous, Tier::Fast},
        {"testTargetSelection", testTargetSelection, Tier::Fast},
        {"testFlightAssistLogic", testFlightAssistLogic, Tier::Fast},
        {"testResupplyRequest", testResupplyRequest, Tier::Fast},
        {"testBoomCapture", testBoomCapture, Tier::Fast},
        {"testBoomAlign", testBoomAlign, Tier::Fast},
        {"testBoomMisaligned", testBoomMisaligned, Tier::Fast},
        {"testBoomSideBySide", testBoomSideBySide, Tier::Fast},
        {"testShipExchange", testShipExchange, Tier::Fast},
        {"testShipExchangeLag", testShipExchangeLag, Tier::Fast},
        {"testSpectatorHost", testSpectatorHost, Tier::Fast},
        {"testCouplingTooClose", testCouplingTooClose, Tier::Fast},
        {"testBoomMount", testBoomMount, Tier::Fast},
        {"testBoomCarriage", testBoomCarriage, Tier::Fast},
        {"testSupplierPresents", testSupplierPresents, Tier::Fast},
        {"testTankerHoldsAttitude", testTankerHoldsAttitude, Tier::Fast},
        {"testFineMovesAndDampeners", testFineMovesAndDampeners, Tier::Fast},
        {"testGuestRefuel", testGuestRefuel, Tier::Fast},
        {"testTankerStation", testTankerStation, Tier::Fast},
        {"testMoons", testMoons, Tier::Fast},
        {"testTerrain", testTerrain, Tier::Fast},
        {"testWaitingIsCheap", testWaitingIsCheap, Tier::Fast},
        {"testCoastShortcut", testCoastShortcut, Tier::Fast},
        {"testJupiterAndGates", testJupiterAndGates, Tier::Fast},
        {"testNavigation", testNavigation, Tier::Fast},
        {"testJupiterAtmosphere", testJupiterAtmosphere, Tier::Fast},
        {"testEphemeris", testEphemeris, Tier::Fast},
        {"testMassModel", testMassModel, Tier::Fast},
        {"testAllocatorPureTorque", testAllocatorPureTorque, Tier::Fast},
        {"testAllocatorPrefersVectoring", testAllocatorPrefersVectoring, Tier::Fast},
        {"testOrbitStaysCircular", testOrbitStaysCircular, Tier::Fast},
        {"testBodyAlignsAndBurns", testBodyAlignsAndBurns, Tier::Fast},
        {"testRatesAreNulled", testRatesAreNulled, Tier::Fast},
        {"testPodSnapIsCompensated", testPodSnapIsCompensated, Tier::Fast},
        {"testStickShowsCommandedTurn", testStickShowsCommandedTurn, Tier::Fast},
        {"testInhibit", testInhibit, Tier::Fast},
        {"testFullThrustTowardAim", testFullThrustTowardAim, Tier::Fast},
        {"testDroneWaves", testDroneWaves, Tier::Fast},
        {"testAddDrone", testAddDrone, Tier::Fast},
        {"testDroneCrashNotCounted", testDroneCrashNotCounted, Tier::Fast},
        {"testDroneLoitersThenEngages", testDroneLoitersThenEngages, Tier::Fast},
        {"testDroneAvoidsIo", testDroneAvoidsIo, Tier::Fast},
        {"testRespawnClearOfThreats", testRespawnClearOfThreats, Tier::Fast},
        {"testHullChangesAtSpawn", testHullChangesAtSpawn, Tier::Fast},
        {"testZoneAheadOfMotion", testZoneAheadOfMotion, Tier::Fast},
        {"testRespawnBesideAlly", testRespawnBesideAlly, Tier::Fast},
        {"testZoneCheapestForGroup", testZoneCheapestForGroup, Tier::Fast},
        {"testFactions", testFactions, Tier::Fast},
        {"testCoilgunRecoilAndAmmo", testCoilgunRecoilAndAmmo, Tier::Fast},
        {"testCoilTriggerWithoutCoilgun", testCoilTriggerWithoutCoilgun, Tier::Fast},
        {"testDualReportReconciliation", testDualReportReconciliation, Tier::Fast},
        {"testPlayerKillAndRespawn", testPlayerKillAndRespawn, Tier::Fast},
        {"testRemoteShotsHitVictimExactly", testRemoteShotsHitVictimExactly, Tier::Fast},
        {"testDryTankMeansNoRcs", testDryTankMeansNoRcs, Tier::Fast},
        {"testGimbalLockPointsBodyAtAim", testGimbalLockPointsBodyAtAim, Tier::Fast},
        {"testEjectRespawnsWithoutCredit", testEjectRespawnsWithoutCredit, Tier::Fast},
        {"testShotsLeaveTheMuzzle", testShotsLeaveTheMuzzle, Tier::Fast},
        {"testAutopilotLocksPodToDrive", testAutopilotLocksPodToDrive, Tier::Fast},
        {"testScenarioSetups", testScenarioSetups, Tier::Fast},
        {"testPoseHistoryClockJump", testPoseHistoryClockJump, Tier::Fast},
        {"testBurnNames", testBurnNames, Tier::Fast},
        {"testQualifyPodFollowsHull", testQualifyPodFollowsHull, Tier::Commit},
        {"testRcsSlideOnAxis", testRcsSlideOnAxis, Tier::Fast},
        {"testFixedStyleStopsOnAim", testFixedStyleStopsOnAim, Tier::Fast},
        {"testShipTeleport", testShipTeleport, Tier::Fast},
        {"testConformanceCheats", testConformanceCheats, Tier::Fast},
        {"testForeignSpecs", testForeignSpecs, Tier::Fast},
        {"testConformanceHonest", testConformanceHonest, Tier::Commit},
        {"testTimeWarpEasing", testTimeWarpEasing, Tier::Fast},
        {"testShipSpecMatchesMetis", testShipSpecMatchesMetis, Tier::Fast},
        {"testSpecFingerprint", testSpecFingerprint, Tier::Fast},
        {"testHitDamageByHull", testHitDamageByHull, Tier::Fast},
        {"testFixedStyleTurnsHull", testFixedStyleTurnsHull, Tier::Fast},
        {"testTurretStyle", testTurretStyle, Tier::Fast},
        {"testBurnCutoffCountdown", testBurnCutoffCountdown, Tier::Fast},
        {"testAutopilotReusedAfterClockJump", testAutopilotReusedAfterClockJump, Tier::Commit},
        {"testBurnPreview", testBurnPreview, Tier::Fast},
        {"testEscapeVelocity", testEscapeVelocity, Tier::Fast},
        {"testTripModes", testTripModes, Tier::Fast},
        {"europa-departure", scenarioEuropaDeparture, Tier::Flight},
        {"europa-arrival", scenarioEuropaArrival, Tier::Flight},
        {"europa-headon", scenarioEuropaHeadOn, Tier::Flight},
        {"io-jupiter", scenarioIoJupiter, Tier::Flight},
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
