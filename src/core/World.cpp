#include "core/World.h"

#include "core/Constants.h"
#include "core/LifeSupport.h"
#include "core/Ephemeris.h"
#include "core/ShipDesign.h"
#include "core/Terrain.h"

namespace sj {

namespace {
// What a supplier may still give: water above what it keeps to fly.
double cargoLeft(const Ship& s) { return std::max(0.0, s.prop - (s.spec->propMax - s.spec->cargoWater)); }
}

World::World() { reset(); }

void World::reset() {
    time = 0;
    bolts.clear();
    debris.clear();
    impacts.clear();
    explosions.clear();
    tracers.clear();
    outReports.clear();
    outShots.clear();
    seenShots_.clear();
    newShots_.clear();
    events.clear();
    claims_.clear();
    nextEventId = 1;
    remotes.clear();
    drones.clear();
    tankers.clear();
    fuel = FuelLink{};
    boom = BoomState{};
    if (ship.spec) boom.ch = ship.spec->boom.stowed;
    wave = -1;
    droneLevel = 1;
    dronesDestroyed = 0;
    waveSpawnIn = kFirstWaveDelay;
    zoneActive = false;
    focusId = kNoTarget;
    if (epochJD == 0) epochJD = ephem::kGameEpoch;
    shipBurn_ = 0;
    atmosphere = {};
    updateSun();
    self = PlayerStatus{};
    // Ship: 300 km circular polar orbit, starting over Io's north pole, heading +Z.
    const double r = env::kRIo + 300e3;
    const double v = std::sqrt(env::kMuIo / r);
    ship.reset({0, r, 0}, {0, 0, v}, Quat{});
    shotsFired = slugsFired = hits = nearMisses = 0;
    ++spawns;
    self.spawnedAt = time;
    if (spectator) { self.alive = false; self.respawnIn = 1e9; }
}

double World::rand01() {
    rng_ = rng_ * 1664525u + 1013904223u;
    return (rng_ >> 8) / double(1 << 24);
}

Vec3 World::randDir() {
    const double u = rand01() * 2 - 1, t = rand01() * 2 * kPi, s = std::sqrt(1 - u * u);
    return {s * std::cos(t), u, s * std::sin(t)};
}

RemoteShip* World::remote(int id) {
    for (RemoteShip& r : remotes) if (r.id == id) return &r;
    return nullptr;
}
const RemoteShip* World::remote(int id) const {
    for (const RemoteShip& r : remotes) if (r.id == id) return &r;
    return nullptr;
}
Drone* World::drone(int id) {
    for (Drone& d : drones) if (d.id == id) return &d;
    return nullptr;
}

std::string World::nameOf(int id) const {
    if (id == localId) return localName;
    if (const int b = bodyOfShooter(id); b >= 0) return kBodyInfo[b].name;
    const RemoteShip* r = remote(id);
    if (r) return r->name;
    return isDroneId(id) ? "a drone" : "player " + std::to_string(id);
}

namespace {
int fuelProbe(const ShipSpec& s) {
    for (size_t k = 0; k < s.ports.size(); ++k) if (s.ports[k].type == Port::Type::Fuel) return int(k);
    return -1;
}
}

int World::factionOf(int id) const {
    if (id == localId) return localFaction;
    if (const RemoteShip* r = remote(id)) return r->faction;
    if (isDroneId(id)) return kDroneFaction;
    return -1;
}

bool World::hostile(int id) const {
    const RemoteShip* r = remote(id);
    return r && r->st.alive && r->faction != localFaction && r->faction != kNeutralFaction;
}
Vec3 World::focusPos() const { const RemoteShip* r = remote(focusId); return r ? r->pos : ship.bodyOrigin(); }
Vec3 World::focusVel() const { const RemoteShip* r = remote(focusId); return r ? r->vel : ship.vel; }
bool World::focusAlive() const { return hostile(focusId); }
bool World::targetable(int id) const {
    const RemoteShip* r = remote(id);
    return r && r->st.alive && id != localId;
}
bool World::focusNeutral() const { const RemoteShip* r = remote(focusId); return r && r->st.alive && r->faction == kNeutralFaction; }
bool World::focusFriendly() const { const RemoteShip* r = remote(focusId); return r && r->st.alive && r->faction == localFaction; }

bool World::isKind(int id, TargetKind k) const {
    if (!targetable(id)) return false;
    const int f = remote(id)->faction;
    switch (k) {
    case TargetKind::All: return true;
    case TargetKind::Hostile: return hostile(id);
    case TargetKind::Friendly: return f == localFaction;
    case TargetKind::Neutral: return f == kNeutralFaction;
    }
    return false;
}

std::vector<int> World::targetsByRange(TargetKind k) const {
    const Vec3 pod = ship.bodyOrigin();
    std::vector<std::pair<double, int>> l;
    for (const RemoteShip& r : remotes) if (isKind(r.id, k)) l.push_back({norm(r.pos - pod), r.id});
    std::sort(l.begin(), l.end());
    std::vector<int> ids;
    for (const auto& e : l) ids.push_back(e.second);
    return ids;
}

int World::targetStep(TargetKind k, int current, int dir) const {
    const std::vector<int> l = targetsByRange(k);
    if (l.empty()) return kNoTarget;
    const auto it = std::find(l.begin(), l.end(), current);
    if (it == l.end()) return dir >= 0 ? l.front() : l.back();   // from nothing (or another kind): the nearest, or going back, the farthest
    const int n = int(l.size()), i = int(it - l.begin());
    return l[size_t(((i + (dir >= 0 ? 1 : -1)) % n + n) % n)];
}

int World::targetNearest(TargetKind k) const {
    const std::vector<int> l = targetsByRange(k);
    return l.empty() ? kNoTarget : l.front();
}

int World::targetAlongSight(TargetKind k, const Vec3& from, const Vec3& dir) const {
    int best = kNoTarget;
    double bestCos = -2;
    const Vec3 d = normalized(dir);
    for (const RemoteShip& r : remotes) {
        if (!isKind(r.id, k)) continue;
        const double c = dot(normalized(r.pos - from), d);
        if (c > bestCos) { bestCos = c; best = r.id; }
    }
    return best;
}

World::Rendezvous World::rendezvous() const {
    Rendezvous z;
    const RemoteShip* r = remote(focusId);
    if (!r || !targetable(focusId)) return z;
    z.valid = true;
    const Vec3 rp = r->pos - ship.pos, rv = r->vel - ship.vel;   // the target as it moves from us
    z.range = norm(rp);
    z.closing = -dot(rv, rp) / std::max(z.range, 1e-6);
    z.relSpeed = norm(rv);
    const double v2 = dot(rv, rv);
    z.cpaTime = v2 > 1e-12 ? std::max(0.0, -dot(rp, rv) / v2) : 0;
    z.cpaDist = norm(rp + rv * z.cpaTime);
    SupplierView v;
    if ((r->faction == kNeutralFaction || !r->drone) && supplierView(focusId, v)) {
        const int probe = fuelProbe(*ship.spec);
        const Vec3 at = probe >= 0 ? ship.pointWorld(portBody(probe)) : ship.pos;
        const Vec3 atV = probe >= 0 ? ship.pointVel(portBody(probe)) : ship.vel;
        for (size_t k = 0; k < v.spec->ports.size(); ++k) {
            if (v.spec->ports[k].type != Port::Type::FuelSupply && !(v.player && int(k) == v.spec->boom.port)) continue;   // a pilot: its boom
            const double d = norm(v.portPos(int(k)) - at);
            if (z.port < 0 || d < z.probeDist) {
                z.supplier = true; z.port = int(k); z.boom = v.boom;
                z.drogue = v.portPos(int(k)); z.drogueVel = v.portVel(int(k));
                z.probeDist = d; z.probeRel = norm(z.drogueVel - atV);
            }
        }
    }
    return z;
}

ShipVisual World::visualOf(const Ship& s, bool alive, double convergeRange) {
    ShipVisual v;
    v.burning = s.tel.burning;
    v.firing = s.tel.firing && alive;
    v.coilAligning = s.tel.coilAligning;
    v.throttle = float(s.tel.throttle);
    v.radExt = float(s.radExt);
    v.exhaustVel = float(s.exhaustVel);
    v.convergeRange = float(convergeRange);
    for (size_t i = 0; i < v.rcs.size() && i < s.tel.rcsLevel.size(); ++i)
        v.rcs[i] = static_cast<unsigned char>(std::clamp(s.tel.rcsLevel[i], 0.0, 1.0) * 255);
    return v;
}
ShipVisual World::localVisual(double convergeRange) const {
    ShipVisual v = visualOf(ship, self.alive, convergeRange);
    v.wantsResupply = wantsResupply();
    if (ship.spec && ship.spec->boom.present()) {
        v.boomOn = true;
        for (int k = 0; k < kBoomChannels; ++k) v.boomCh[size_t(k)] = float(boom.ch[size_t(k)]);
        v.boomPhase = static_cast<unsigned char>(boom.phase);
        v.boomPartner = boom.partner;
        if (giveTo != kNoTarget) {
            const SupplyRequest g = giveLeft();
            v.giveTo = giveTo; v.giveWater = float(g.water); v.giveO2 = float(g.o2); v.giveRounds = g.rounds;
        }
    }
    return v;
}

// ---------------- Ship-to-ship exchange ----------------

bool World::isPilot(int id) const {
    const RemoteShip* r = remote(id);
    return r && !r->drone;
}

int World::exchangePartner() const {
    if (boom.partner >= 0) return boom.partner;
    return targetable(focusId) ? focusId : kNoTarget;
}

SupplyRequest World::giveLeft() const {
    SupplyRequest g{0, 0, 0};
    if (giveTo == kNoTarget || !self.alive) return g;
    int rounds = 0;
    for (int a : ship.ammo) rounds += a;
    // -1: everything we have (the giver sets the amount: no reserve is kept)
    g.water = std::max(0.0, giveDeal.water < 0 ? ship.prop : std::min(ship.prop, giveDeal.water - givenWater));
    g.o2 = std::max(0.0, giveDeal.o2 < 0 ? ship.o2 : std::min(ship.o2, giveDeal.o2 - givenO2));
    g.rounds = std::max(0, giveDeal.rounds < 0 ? rounds : std::min(rounds, giveDeal.rounds - givenRounds));
    return g;
}

SupplyRequest World::shortOf() const {
    SupplyRequest s{0, 0, 0};
    if (!self.alive || !ship.spec) return s;
    s.water = std::max(0.0, ship.spec->propMax - ship.prop);
    s.o2 = std::max(0.0, kO2Reserve - ship.o2);
    for (int a : ship.ammo) s.rounds += std::max(0, ship.spec->coilguns.rounds - a);
    return s;
}

SupplyRequest World::holding() const {
    SupplyRequest h{0, 0, 0};
    if (!self.alive) return h;
    h.water = std::max(0.0, ship.prop);
    h.o2 = std::max(0.0, ship.o2);
    for (int a : ship.ammo) h.rounds += std::max(0, a);
    return h;
}

std::string World::resupplyGive(const SupplyRequest& items) {
    if (!self.alive) return "";
    const int to = exchangePartner();
    if (to == kNoTarget) return "no one to give to (target a ship or couple with one)";
    if (!isPilot(to)) return "tankers and the depot don't take";
    DealMsg m{DealMsg::Kind::Offer, localId, to, items};
    dealOut = {true, m, time + 60};
    dealOutbox.push_back(m); dealNotices.push_back(m);
    return "offered";
}

std::string World::resupplyAnswer(bool yes) {
    if (!dealIn.valid) return "nothing to answer";
    const DealMsg in = dealIn.msg;
    dealIn.valid = false;
    DealMsg m{yes ? DealMsg::Kind::Ack : DealMsg::Kind::Nak, localId, in.from, in.items};
    dealOutbox.push_back(m); dealNotices.push_back(m);
    if (!yes) return "refused";
    if (in.kind == DealMsg::Kind::Offer) fuelWant = in.items;   // they give: we take what they offered
    else { giveDeal = in.items; giveTo = in.from; givenWater = givenO2 = 0; givenRounds = 0; }   // they asked: we give it
    fuel.done = false;
    return "accepted";
}

void World::receiveDeal(const DealMsg& m) {
    if (m.to != localId) return;
    dealNotices.push_back(m);
    switch (m.kind) {
    case DealMsg::Kind::Offer:
    case DealMsg::Kind::Ask: dealIn = {true, m, time + 60}; break;
    case DealMsg::Kind::Cancel: if (dealIn.valid && dealIn.msg.from == m.from) dealIn.valid = false; break;
    case DealMsg::Kind::Nak: if (dealOut.valid && dealOut.msg.to == m.from) dealOut.valid = false; break;
    case DealMsg::Kind::Ack:
        if (!dealOut.valid || dealOut.msg.to != m.from) break;
        if (dealOut.msg.kind == DealMsg::Kind::Offer) { giveDeal = dealOut.msg.items; giveTo = m.from; givenWater = givenO2 = 0; givenRounds = 0; }
        else fuelWant = dealOut.msg.items;   // our ask, granted: we take it
        fuel.done = false;
        dealOut.valid = false;
        break;
    }
}

void World::receiveDebit(const Debit& d) {
    if (d.giver != localId || !self.alive) return;
    ship.prop = std::max(0.0, ship.prop - d.water);
    ship.o2 = std::max(0.0, ship.o2 - d.o2);
    for (int k = 0; k < d.rounds; ++k) {   // from the fullest magazine
        auto hi = std::max_element(ship.ammo.begin(), ship.ammo.end());
        if (hi == ship.ammo.end() || *hi <= 0) break;
        --*hi;
    }
    givenWater += d.water; givenO2 += d.o2; givenRounds += d.rounds;
    givePull = d.force; givePullUntil = time + 0.25;
}

Vec3 World::actionCentre(bool includeSelf, Vec3* vel, bool humansOnly) const {
    Vec3 p{}, v{};
    int n = 0;
    for (const RemoteShip& r : remotes) if (r.st.alive && !(humansOnly && r.drone)) { p += r.pos; v += r.vel; ++n; }
    if (includeSelf && self.alive) { p += ship.pos; v += ship.vel; ++n; }
    if (n == 0) { if (vel) *vel = ship.vel; return ship.pos; }
    if (vel) *vel = v / n;
    return p / n;
}

std::vector<Vec3> World::humanPositions() const {
    std::vector<Vec3> h;
    if (!spectator) h.push_back(ship.bodyOrigin());   // us, alive or about to respawn
    for (const RemoteShip& r : remotes) if (!r.drone && r.st.alive) h.push_back(r.pos);
    return h;
}

void World::startWave() {
    ++wave;
    const int L = waveLevel(wave), n = waveSize(wave);
    if (L > droneLevel) ++levelUps;
    droneLevel = L;
    ++waveUps;
    // The zone: kZoneOffset from the pilots' centre, at their altitude, keeping the previous zone's
    // velocity (the frame the pilots have been fighting in). Of 24 directions, it takes the one where
    // the pilots' combined propellant to get there is least: each must turn its drift into an approach
    // (|u - s*dir|) and then stop (s). It is bound to no single pilot.
    Vec3 cv;
    const Vec3 c = actionCentre(true, &cv, true);
    const Vec3 up = normalized(c, {0, 1, 0});
    const Vec3 frameVel = zoneActive ? zoneVel : cv;
    struct Pilot { Vec3 p, u; };
    std::vector<Pilot> pilots;
    if (!spectator) pilots.push_back({ship.bodyOrigin(), ship.vel - frameVel});
    for (const RemoteShip& r : remotes) if (!r.drone && r.st.alive) pilots.push_back({r.pos, r.vel - frameVel});
    const Vec3 e1 = normalized(cross(up, Vec3{0, 0, 1}), normalized(cross(up, Vec3{1, 0, 0}))), e2 = cross(up, e1);
    const double phase = rand01() * 2 * kPi;
    Vec3 d = e1;
    double bestCost = 1e18;
    for (int k = 0; k < 24; ++k) {
        const double a = phase + k * 2 * kPi / 24;
        const Vec3 dir = e1 * std::cos(a) + e2 * std::sin(a);
        const Vec3 z = c + dir * kZoneOffset;
        double cost = 0;
        for (const Pilot& pl : pilots) {
            const Vec3 to = normalized(z - pl.p, dir);
            const double s = std::max(20.0, norm(pl.u));   // approach at least as fast as we already drift
            cost += norm(pl.u - to * s) + s;
        }
        if (cost < bestCost - 1e-6) { bestCost = cost; d = dir; }
    }
    zonePos = c + d * kZoneOffset;
    if (norm(zonePos) < env::kRIo + 150e3) zonePos = normalized(zonePos, {0, 1, 0}) * (env::kRIo + 300e3);
    zoneVel = frameVel;
    zoneActive = true;
    // Drones arrive from beyond the zone, at least kSpawnClear from every pilot.
    const std::vector<Vec3> humans = humanPositions();
    for (int k = 0; k < n; ++k) {
        Vec3 pos;
        double bestClear = -1;
        for (int i = 0; i < 48; ++i) {
            const Vec3 p = zonePos + normalized(d * 1.4 + randDir() * 0.8, d) * (kDroneSpawnDist - kZoneOffset + 2000 * rand01());
            if (norm(p) < env::kRIo + 100e3) continue;
            double clear = 1e18;
            for (const Vec3& h : humans) clear = std::min(clear, norm(p - h));
            if (clear > bestClear) { bestClear = clear; pos = p; }
            if (clear >= kSpawnClear + 1000) break;
        }
        if (bestClear < 0) pos = normalized(zonePos, {0, 1, 0}) * (norm(zonePos) + 10000);
        addDrone(pos, zoneVel + randDir() * 3.0, normalized(zonePos - pos));
    }
    // The tanker: an empty one leaves, and a fresh one takes station beyond the zone on the pilots' side.
    for (size_t i = 0; i < tankers.size();) {
        Tanker& t = tankers[i];
        if (t.depot || cargoLeft(t.ship) > 1 || t.rounds > 0 || (fuel.active() && fuel.supplier == t.id)) { ++i; continue; }
        if (RemoteShip* r = remote(t.id)) remotes.erase(remotes.begin() + (r - remotes.data()));
        tankers.erase(tankers.begin() + long(i));
    }
    Vec3 st, sv;
    bool haveTanker = false, haveDepot = false;
    for (const Tanker& t : tankers) (t.depot ? haveDepot : haveTanker) = true;
    if (tankersEnabled && tankerHull && !haveTanker && tankerStation(st, sv)) addTanker(st, sv, normalized(zonePos - st));
    // The depot, once: near where pilots come back, a little to one side of the tanker's line so the two don't stack
    if (tankersEnabled && depotHull && !haveDepot && tankerStation(st, sv)) {
        const Vec3 out = normalized(st - zonePos), up = normalized(zonePos, {0, 1, 0});
        const Vec3 at = zonePos + out * kDepotOut + normalized(cross(out, up), {1, 0, 0}) * 3000;
        addTanker(at, zoneVel, out, true);
    }
}

int World::addDrone(const Vec3& pos, const Vec3& vel, const Vec3& lookDir) {
    const Vec3 look = normalized(lookDir, {0, 0, 1});
    Vec3 u = normalized(pos, {0, 1, 0});
    if (std::fabs(dot(u, look)) > 0.99) u = {1, 0, 0};
    const Vec3 X = normalized(cross(u, look));
    const int L = std::max(1, droneLevel);
    Drone dr{nextDroneId_++, L, Ship{}, DroneAI{}};
    dr.ship.reset(pos, vel, Quat::fromBasis(X, cross(look, X), look));
    RemoteShip rs;
    rs.id = dr.id;
    rs.name = "DRONE L" + std::to_string(L);
    rs.faction = kDroneFaction;
    rs.drone = true;
    rs.pos = dr.ship.bodyOrigin(); rs.vel = dr.ship.vel; rs.q = dr.ship.q; rs.qPod = dr.ship.qPod;
    remotes.push_back(rs);
    drones.push_back(dr);
    return dr.id;
}

int World::addTanker(const Vec3& pos, const Vec3& vel, const Vec3& lookDir, bool depot) {
    const ShipSpec* hull = depot ? depotHull : tankerHull;
    if (!hull || nextTankerId_ >= kDroneIdBase) return -1;
    const Vec3 look = normalized(lookDir, {0, 0, 1});
    Vec3 u = normalized(pos, {0, 1, 0});
    if (std::fabs(dot(u, look)) > 0.99) u = {1, 0, 0};
    const Vec3 X = normalized(cross(u, look));
    Tanker t{nextTankerId_++, Ship(*hull), kTankerRounds, {}};
    t.ship.reset(pos, vel, Quat::fromBasis(X, cross(look, X), look));
    if (depot) { t.depot = true; t.rounds = kDepotRounds; }
    if (hull->boom.present()) t.boom.ch = hull->boom.stowed;
    RemoteShip rs;
    rs.id = t.id;
    rs.name = depot ? "DEPOT" : "TANKER";
    rs.faction = kNeutralFaction;
    rs.drone = true;   // flown by the host, mirrored like a drone; neutral, so nobody fights it
    rs.spec = hull;
    rs.pos = t.ship.bodyOrigin(); rs.vel = t.ship.vel; rs.q = t.ship.q; rs.qPod = t.ship.qPod;
    remotes.push_back(rs);
    tankers.push_back(t);
    return t.id;
}


int World::addTankerAtCoupling(double d, bool depot, double rollDeg, double tiltDeg) {
    if (!hasBoom()) return -1;
    const ShipSpec* hull = depot ? depotHull : tankerHull;
    if (!hull || !hull->boom.present()) return -1;
    const Frame out = boomFace(ship.spec->boom, ship.spec->boom.out);
    const Vec3 myFace = ship.pointWorld(out.p), fwd = ship.q.rotate(out.q.rotate({0, 0, 1}));
    const Quat want = ship.q * out.q * Quat::fromAxisAngle({1, 0, 0}, tiltDeg * kDeg) * Quat::fromAxisAngle({0, 1, 0}, kPi) * Quat::fromAxisAngle({0, 0, 1}, rollDeg * kDeg);
    const int id = addTanker(myFace + fwd * 30.0, ship.vel, fwd, depot);
    if (id < 0) return -1;
    for (Tanker& t : tankers) {
        if (t.id != id) continue;
        t.boom.out = t.boom.presented = true;
        t.boom.ch = hull->boom.out;
        const Frame tf = boomFace(hull->boom, hull->boom.out);
        t.ship.q = t.ship.qPod = want * tf.q.conj();
        t.ship.pos = t.ship.pos + (myFace + fwd * d) - t.ship.pointWorld(tf.p);
        t.ship.vel = ship.vel;
        t.ship.w = {};
    }
    return id;
}

Vec3 World::SupplierView::portBody(int k) const {
    if (spec->boom.present() && k == spec->boom.port) return boomFace(spec->boom, ch).p;
    return spec->ports[size_t(k)].pos;
}
Vec3 World::SupplierView::portPos(int k) const { return origin + q.rotate(portBody(k)); }
Vec3 World::SupplierView::portVel(int k) const { return ship ? ship->pointVel(portBody(k)) : vel; }   // a mirror's spin is unknown (and slow)
Quat World::SupplierView::portQ(int k) const {
    if (spec->boom.present() && k == spec->boom.port) return q * boomFace(spec->boom, ch).q;
    const Vec3 d = spec->ports[size_t(k)].dir, x = std::fabs(d.y) < 0.9 ? normalized(cross({0, 1, 0}, d)) : Vec3{1, 0, 0};
    return q * Quat::fromBasis(x, cross(d, x), d);
}

Vec3 World::portBody(int k) const {
    const ShipSpec& s = *ship.spec;
    if (s.boom.present() && k == s.boom.port) return boomFace(s.boom, boom.ch).p;
    return s.ports[size_t(k)].pos;
}

double Tanker::deployed() const {
    if (!ship.spec->boom.present()) return boom.out ? 1.0 : 0.0;
    return boom.presented ? 1.0 : std::min(0.99, boomDeployed(ship.spec->boom, boom.ch));
}

bool World::wantsResupply() const {
    if (!self.alive) return false;
    if (hasBoom()) return boom.extended || boom.phase == BoomState::Phase::Capture || boom.phase == BoomState::Phase::Locked;
    return fuel.active();   // a probe: asking for a line, or on one
}

bool World::supplierWanted(const Tanker& t, bool linked) const {
    // Coupled, or a pilot (all pilots are friends or neutrals to a supplier) inside kPresentRange who has it targeted and
    // wants resupply: their boom out, or with a probe a line asked for. Stowing ours tells it we're done.
    if (linked || (hasBoom() && boom.partner == t.id && boom.phase != BoomState::Phase::Recover)) return true;
    const BoomSpec& b = t.ship.spec->boom;
    const Vec3 at = t.ship.pointWorld(b.present() ? boomFace(b, b.out).p : Vec3{});
    if (focusId == t.id && wantsResupply() && norm(ship.bodyOrigin() - at) < kPresentRange) return true;
    for (const RemoteShip& r : remotes)
        if (!r.drone && r.st.alive && r.focus == t.id && r.vis.wantsResupply && norm(r.pos - at) < kPresentRange) return true;
    return false;
}

namespace {
Frame frameFacing(const Vec3& p, const Vec3& z) {
    const Vec3 x = std::fabs(z.y) < 0.9 ? normalized(cross({0, 1, 0}, z)) : normalized(cross({1, 0, 0}, z));
    return Frame{p, Quat::fromBasis(x, cross(z, x), z)};
}
}

bool World::supplierTarget(Tanker& t, bool linked, Frame& target, double dt) {
    const BoomSpec& b = t.ship.spec->boom;
    if (!b.present() || !t.boom.presented) { t.boom.held = false; return false; }
    const Frame bodyW{t.ship.bodyOrigin(), t.ship.q};
    const Frame theirOut = bodyW * boomFace(b, b.out), theirNow = bodyW * boomFace(b, t.boom.ch);
    // The receiving couplings about: held on ours (captured or locked), or wanting resupply from us (targeting us, boom out)
    struct Rc { const ShipSpec* spec; Frame body; BoomPose now; bool coupled, wants, locked = false; };
    std::vector<Rc> rcs;
    auto receiving = [](const ShipSpec& rs) { return rs.boom.present() && rs.boom.port >= 0 && rs.ports[size_t(rs.boom.port)].type == Port::Type::Fuel; };
    if (hasBoom() && self.alive)
        rcs.push_back({ship.spec, Frame{ship.bodyOrigin(), ship.q}, boom.ch,
                       boom.partner == t.id && (boom.phase == BoomState::Phase::Capture || boom.phase == BoomState::Phase::Locked),
                       focusId == t.id && wantsResupply(), boom.partner == t.id && boom.phase == BoomState::Phase::Locked});
    for (const RemoteShip& r : remotes) {
        if (r.drone || !r.st.alive || !r.spec || !r.vis.boomOn || !receiving(*r.spec)) continue;
        Rc c{r.spec, Frame{r.pos, r.q}, {}, false, r.focus == t.id && r.vis.wantsResupply};
        for (int k = 0; k < kBoomChannels; ++k) c.now[size_t(k)] = r.vis.boomCh[size_t(k)];
        // a guest's capture isn't sent (it is brief): its link to us is
        c.coupled = c.locked = linked && norm((c.body * boomFace(r.spec->boom, c.now)).p - theirNow.p) < kCaptureRange * 1.5;
        rcs.push_back(c);
    }
    const Rc* held = nullptr;
    const Rc* near = nullptr;
    double best = kTrackRange;
    for (const Rc& c : rcs) {
        if (c.coupled) { held = &c; break; }
        const double d = norm((c.body * boomFace(c.spec->boom, c.now)).p - theirOut.p);
        if (c.wants && d < best) { best = d; near = &c; }
    }
    auto toBody = [&](const Frame& w) { return Frame{t.ship.q.conj().rotate(w.p - bodyW.p), t.ship.q.conj() * w.q}; };
    if (held) {
        // Held: the couplings meet on the straight line between the two booms' mounts, as far from the receiver's mount as its
        // coupling rests (its boom straight along the line), facing along it. Ours reaches for this face wherever it gets to,
        // so what one boom can't reach (a joint at its limit) the other makes up.
        t.boom.held = true;
        if (!held->locked) { target = toBody(theirNow); return true; }   // captured: it holds still while the magnets pull in
        const BoomSpec& rb = held->spec->boom;
        const Vec3 tm = bodyW.map(boomMount(b)), rm = held->body.map(boomMount(rb));
        const double span = norm(rm - tm);
        const Vec3 dir = normalized(rm - tm, theirNow.q.rotate({0, 0, 1}));
        const double ours = std::min(boomStraightReach(rb, held->now[kExtension]), span * 0.5);   // ours straight along it
        // Where the receiver's boom can get to toward that (its joints have limits): the joint goes there, not past it
        BoomPose rp = held->now;
        const Quat rq = held->body.q.conj();
        boomSolve(rb, rp, rq.rotate(rm - dir * ours - held->body.p), rq.rotate(dir * -1.0), 8);
        const Frame reach = held->body * boomFace(rb, rp);
        const Vec3 goalP = reach.p, goalZ = reach.q.rotate({0, 0, -1});
        // ...slowly (both booms carry the joint together; neither may drag the other): at most kJoinSpeed and kJoinTurn
        const Vec3 nowZ = theirNow.q.rotate({0, 0, 1});
        Vec3 dp = goalP - theirNow.p;
        if (norm(dp) > kJoinSpeed * dt) dp = normalized(dp, {}) * (kJoinSpeed * dt);
        Vec3 z = goalZ;
        const double ang = std::acos(std::clamp(dot(nowZ, goalZ), -1.0, 1.0));
        if (ang > kJoinTurn * kDeg * dt) z = Quat::fromAxisAngle(normalized(cross(nowZ, goalZ), {1, 0, 0}), kJoinTurn * kDeg * dt).rotate(nowZ);
        target = toBody(frameFacing(theirNow.p + dp, z));
        return true;
    }
    t.boom.held = false;
    if (!near) return false;
    // Pointing at the receiver's coupling, from its out place, turned at most kTrackLimit from its out pose
    const Frame atF = near->body * boomFace(near->spec->boom, near->now);
    const Vec3 at = atF.p;
    const Vec3 z0 = theirOut.q.rotate({0, 0, 1});
    const double gap = norm(at - theirNow.p);
    Vec3 z = boomFacingGoal(normalized(at - theirNow.p, z0), theirNow.q.rotate({0, 0, 1}), atF.q.rotate({0, 0, 1}), gap);
    const double ang = std::acos(std::clamp(dot(z, z0), -1.0, 1.0));
    if (ang > kTrackLimit * kDeg) {   // as far as it may turn toward it
        const Vec3 axis = normalized(cross(z0, z), {1, 0, 0});
        z = Quat::fromAxisAngle(axis, kTrackLimit * kDeg).rotate(z0);
    }
    target = toBody(frameFacing(theirOut.p, z));
    return true;
}

bool World::supplierView(int id, SupplierView& v) const {
    for (const Tanker& t : tankers)
        if (t.id == id) {
            v = SupplierView{};
            v.spec = t.ship.spec; v.origin = t.ship.bodyOrigin(); v.vel = t.ship.vel; v.q = t.ship.q; v.ship = &t.ship;
            v.boom = t.deployed(); v.cargo = cargoLeft(t.ship); v.rounds = t.rounds;
            if (v.spec->boom.present()) v.ch = t.boom.ch;
            return true;
        }
    const RemoteShip* r = remote(id);
    if (!r || !r->spec) return false;
    if (!r->drone) {   // another pilot: the one boom, giving what it has agreed to give us
        if (!r->st.alive || !r->spec->boom.present() || !r->vis.boomOn) return false;
        v = SupplierView{};
        const double ahead = r->at >= 0 ? std::max(0.0, time - r->at) : 0.0;
        v.spec = r->spec; v.origin = r->pos + r->vel * ahead; v.vel = r->vel; v.q = r->q; v.age = ahead;
        v.player = true; v.out = r->vis.wantsResupply; v.phase = r->vis.boomPhase; v.partnerOf = r->vis.boomPartner;
        for (int k = 0; k < kBoomChannels; ++k) v.ch[size_t(k)] = r->vis.boomCh[size_t(k)];
        v.boom = v.out ? std::max(0.0, std::min(1.0, boomDeployed(v.spec->boom, v.ch))) : 0.0;
        const bool toUs = r->vis.giveTo == localId;
        v.giving = toUs;
        v.cargo = toUs ? r->vis.giveWater : 0; v.rounds = toUs ? r->vis.giveRounds : 0; v.o2 = toUs ? r->vis.giveO2 : 0;
        return true;
    }
    if (authority) return false;   // the host knows its tankers; a guest goes by the mirrors
    if (r->faction != kNeutralFaction) return false;
    v = SupplierView{};
    // Carried on to now: a mirror is placed once a frame, but the line steps at 240 Hz (in orbit, 16 ms is ~28 m)
    const double ahead = r->at >= 0 ? std::max(0.0, time - r->at) : 0.0;
    v.spec = r->spec; v.origin = r->pos + r->vel * ahead; v.vel = r->vel; v.q = r->q; v.age = ahead;
    v.boom = r->vis.boom; v.cargo = r->cargo; v.rounds = r->rounds;
    if (v.spec->boom.present()) {
        if (r->vis.boomOn) for (int k = 0; k < kBoomChannels; ++k) v.ch[size_t(k)] = r->vis.boomCh[size_t(k)];
        else v.ch = boomBlend(v.spec->boom, v.boom);
    }
    return true;
}

World::Supplier World::nearestSupplier() const {
    Supplier best;
    const int probe = fuelProbe(*ship.spec);
    if (!self.alive || probe < 0) return best;
    const Vec3 at = ship.pointWorld(portBody(probe));
    std::vector<int> ids;
    for (const Tanker& t : tankers) ids.push_back(t.id);
    if (!authority) for (const RemoteShip& r : remotes) if (r.drone && r.faction == kNeutralFaction) ids.push_back(r.id);
    for (int id : ids) {
        SupplierView v;
        if (!supplierView(id, v)) continue;
        for (size_t k = 0; k < v.spec->ports.size(); ++k) {
            if (v.spec->ports[k].type != Port::Type::FuelSupply) continue;
            const double d = norm(v.portPos(int(k)) - at);
            if (d < best.dist) best = {id, int(k), d, v.cargo, v.rounds};
        }
    }
    return best;
}

bool World::fuelEnds(Vec3& drogue, Vec3& probe, Vec3* relVel) const {
    if (!fuel.active() || !self.alive) return false;
    SupplierView v;
    if (!supplierView(fuel.supplier, v) || fuel.supplierPort >= int(v.spec->ports.size()) || fuel.receiverPort >= int(ship.spec->ports.size()))
        return false;
    const Vec3 pp = portBody(fuel.receiverPort);
    drogue = v.portPos(fuel.supplierPort);
    probe = ship.pointWorld(pp);
    if (relVel) *relVel = ship.pointVel(pp) - v.portVel(fuel.supplierPort);
    return true;
}

void World::remoteFuel(int receiver, int supplier, int supplierPort, const Vec3& forceOnReceiver, double water, int rounds, double o2) {
    // Another pilot gave it: the host itself (debit at once), or a guest (relayed: its own client keeps its books)
    if (isPilot(supplier) || supplier == localId) {
        Debit d{supplier, receiver, std::max(0.0, water), std::max(0.0, o2), std::max(0, rounds), forceOnReceiver * -1.0};
        if (supplier == localId) { receiveDebit(d); return; }
        for (Debit& e : debitOutbox)
            if (e.giver == supplier && e.taker == receiver) { e.water += d.water; e.o2 += d.o2; e.rounds += d.rounds; e.force = d.force; return; }
        debitOutbox.push_back(d);
        return;
    }
    for (Tanker& t : tankers) {
        if (t.id != supplier || supplierPort < 0 || supplierPort >= int(t.ship.spec->ports.size())) continue;
        t.ship.prop -= std::clamp(water, 0.0, cargoLeft(t.ship));
        t.rounds = std::max(0, t.rounds - std::max(0, rounds));
        // The pull, at most what the line can carry before it snaps (a report can't shove the tanker about)
        const TetherSpec line;
        const double cap = 2 * line.breakStretch * line.stiffness;
        Vec3 f = forceOnReceiver * -1.0;
        if (norm(f) > cap) f = normalized(f) * cap;
        for (RemotePull& p : remotePulls)
            if (p.receiver == receiver) { p = {receiver, supplier, supplierPort, f, time + 0.25}; return; }
        remotePulls.push_back({receiver, supplier, supplierPort, f, time + 0.25});
        return;
    }
}

std::string World::refuelToggle() {
    if (hasBoom()) return boom.extended || boom.phase == BoomState::Phase::Locked ? resupplyRetract() : resupplyExtend();
    if (fuel.active()) return resupplyRelease();
    return resupplyRequest(SupplyRequest{});
}

std::string World::resupplyRelease() {
    if (!fuel.active()) return "no line to let go";
    fuel.state = FuelLink::State::Idle; fuel.ended = FuelLink::End::Released;
    if (boom.phase == BoomState::Phase::Locked) { boom.phase = BoomState::Phase::Recover; boom.apart = 0; }
    return "released";
}

bool World::couplingTooClose() const {
    if (!hasBoom() || !self.alive || !boom.extended || boom.phase == BoomState::Phase::Capture || boom.phase == BoomState::Phase::Locked) return false;
    const BoomPartner pt = boomPartner();
    if (!pt.valid) return false;
    const Frame me = boomFace(ship.spec->boom, boom.ch);
    const Vec3 rel = me.q.conj().rotate(pt.face.p - me.p);   // +Z ahead of our face
    // Well behind ours, or in at the cockpit: inside that the couplings still turn face to face and mate
    const Vec3 theirs = pt.face.p - ship.spec->eye;   // from the pilot's seat
    const double ourReach = norm(me.p - ship.spec->eye);
    return norm(rel) < 15 && (rel.z < -kTooCloseBehind || norm(theirs) < 0.6 * ourReach);
}

BoomPartner World::boomPartner() const {
    BoomPartner pt;
    if (!hasBoom()) return pt;
    const BoomSpec& bs = ship.spec->boom;
    // The nearest presented supplier coupling (our partner while captured or locked), in our body frame
    const Vec3 myFaceW = ship.pointWorld(boomFace(bs, boom.ch).p);
    std::vector<int> ids;
    for (const Tanker& t : tankers) ids.push_back(t.id);
    for (const RemoteShip& r : remotes)
        if ((!authority && r.drone && r.faction == kNeutralFaction) || (!r.drone && r.vis.boomOn)) ids.push_back(r.id);
    double best = 1e18;
    for (int id : ids) {
        SupplierView v;
        if (!supplierView(id, v) || !v.spec->boom.present() || !v.presented()) continue;
        const int k = v.spec->boom.port;
        if (boom.partner >= 0 && (id != boom.partner || k != boom.partnerPort)) continue;
        const Vec3 pw = v.portPos(k);
        const double d = norm(pw - myFaceW);
        if (d >= best) continue;
        best = d;
        pt.valid = true; pt.id = id; pt.port = k;
        pt.face.p = ship.q.conj().rotate(pw - ship.bodyOrigin());
        pt.face.q = ship.q.conj() * v.portQ(k);
        pt.relVel = v.portVel(k) - ship.pointVel(boomFace(bs, boom.ch).p);
        // Their coupling turned to point at ours (they do this within kTrackRange for a pilot who wants resupply)
        const Frame theirOut = Frame{v.origin, v.q} * boomFace(v.spec->boom, v.spec->boom.out);
        pt.tracking = focusId == id && wantsResupply() && norm(myFaceW - theirOut.p) < kTrackRange;
        // Locked with another pilot: both faces go to the same point on the line between the mounts. Each side's share is
        // half, unless one boom can't reach that far straight; then it reaches what it can and the other the rest.
        pt.meet = false;
        if (v.player && boom.phase == BoomState::Phase::Locked && id == boom.partner) {
            const Vec3 ourMount = ship.pointWorld(boomMount(bs)), theirMount = v.origin + v.q.rotate(boomMount(v.spec->boom));
            const double span = norm(theirMount - ourMount);
            if (span > 0.05) {
                const double rA = boomStraightReach(bs, bs.hi[kExtension]), rB = boomStraightReach(v.spec->boom, v.spec->boom.hi[kExtension]);
                const double ours = span >= rA + rB ? rA : std::clamp(span / 2, span - rB, rA);
                const Vec3 dir = (theirMount - ourMount) / span;
                const Frame w = frameFacing(ourMount + dir * ours, dir);
                pt.meet = true;
                pt.meetFace = Frame{ship.q.conj().rotate(w.p - ship.bodyOrigin()), ship.q.conj() * w.q};
            }
        }
    }
    return pt;
}

void World::stepBoom(double dt) {
    if (!hasBoom()) return;
    if (!self.alive) { boom = BoomState{}; boom.ch = ship.spec->boom.stowed; return; }
    const BoomSpec& bs = ship.spec->boom;
    // A locked boom whose link ended (broke, let go, lost): it holds where it is until the ships part
    if (boom.phase == BoomState::Phase::Locked && !fuel.active()) { boom.phase = BoomState::Phase::Recover; boom.apart = 0; }
    const BoomPartner pt = boomPartner();
    const BoomEvents ev = sj::stepBoom(bs, boom, pt, dt);
    if (ev.captured) ++boomCaptures;
    if (ev.locked) {   // the couplings lock: the link forms, held until let go or broken
        SupplierView v;
        supplierView(pt.id, v);
        fuel = FuelLink{};
        fuel.supplier = pt.id; fuel.receiver = localId;
        fuel.supplierPort = pt.port; fuel.receiverPort = bs.port;
        fuel.state = FuelLink::State::Linked;
        fuel.hold = true;
        fuelLine = TetherSpec{};
        fuelLine.length = 0;          // locked face to face: the booms' hinges take up the motion, the spring only what they can't
        fuelLine.breakStretch = 0.4;  // m the faces may be pulled apart before the magnets let go (held 0.5 s; 0.8 at once)
        fuelLine.strain = 0.15;
        const double theirs = v.spec ? v.spec->ports[size_t(pt.port)].rate : 0, ours = ship.spec->ports[size_t(bs.port)].rate;
        fuelLine.rate = std::max(theirs, ours) > 0 ? std::max(theirs, ours) : kBoomRate;
        ++fuelEvents;
    }
}

std::string World::resupplyExtend() {
    if (!self.alive) return "";
    if (!hasBoom()) return fuel.active() ? "already out" : resupplyRequest(fuelWant);
    if (boom.extended) return "already out";
    boom.extended = true;
    return "extending";
}

std::string World::resupplyRetract() {
    if (fuel.active()) { fuel.state = FuelLink::State::Idle; fuel.ended = FuelLink::End::Released; }
    if (!hasBoom()) return fuel.ended == FuelLink::End::Released && fuel.supplier >= 0 ? "released" : "no line to let go";
    const bool wasOut = boom.extended || boom.phase != BoomState::Phase::Free;
    const bool locked = boom.phase == BoomState::Phase::Locked;
    boom.extended = false;
    boom.phase = BoomState::Phase::Free;
    boom.partner = boom.partnerPort = -1;
    // Stowed: whatever was agreed is over (the next coupling, a tanker's or a pilot's, starts from everything)
    fuelWant = SupplyRequest{};
    giveDeal = SupplyRequest{0, 0, 0}; giveTo = kNoTarget;
    return locked ? "released" : wasOut ? "retracting" : "already stowed";
}

std::string World::resupplyRequest(const SupplyRequest& want) {
    if (self.alive && hasBoom() && isPilot(exchangePartner())) {   // another pilot: ask them (they ack or nak); the boom goes out
        const int to = exchangePartner();
        DealMsg m{DealMsg::Kind::Ask, localId, to, want};
        dealOut = {true, m, time + 60};
        dealOutbox.push_back(m); dealNotices.push_back(m);
        if (!boom.extended && boom.phase == BoomState::Phase::Free) boom.extended = true;
        return "asked";
    }
    if (fuel.active()) {   // a new request on the same line: amounts count from what has moved so far
        fuelWant = want;
        if (want.water >= 0) fuelWant.water += fuel.water;
        if (want.o2 >= 0) fuelWant.o2 += fuel.o2;
        if (want.rounds >= 0) fuelWant.rounds += fuel.rounds;
        fuel.done = false;   // a held link opens again for it
        return "updated";
    }
    if (!self.alive) return "";
    if (hasBoom()) {   // a boom moves what's asked once it locks
        fuelWant = want;
        if (!boom.extended) { boom.extended = true; return "extending"; }
        return "requested";
    }
    const int probe = fuelProbe(*ship.spec);
    if (probe < 0) return "this ship has no fuel probe";
    const Supplier s = nearestSupplier();
    if (s.id == kNoTarget || s.dist > 5000) return "no tanker or depot within 5 km";
    SupplierView v;
    if (!supplierView(s.id, v)) return "no tanker or depot within 5 km";
    const Port& sp = v.spec->ports[size_t(s.port)];
    fuel = FuelLink{};
    fuel.supplier = s.id; fuel.receiver = localId;
    fuel.supplierPort = s.port; fuel.receiverPort = probe;
    fuel.state = FuelLink::State::Linking;
    fuelLine = TetherSpec{};
    fuelLine.length = sp.reach;
    fuelLine.rate = sp.rate;
    fuelWant = want;
    return "linking";
}

void World::stepFuel(double dt) {
    fuelForce = {};
    // Offers and asks lapse after a minute unanswered; a giver's pull lasts until the taker's next report
    if (dealIn.valid && time > dealIn.expires) dealIn.valid = false;
    if (dealOut.valid && time > dealOut.expires) dealOut.valid = false;
    if (self.alive && time < givePullUntil && hasBoom()) ship.applyForce(givePull, portBody(ship.spec->boom.port));
    if (!fuel.active()) return;
    const ShipSpec& me = *ship.spec;
    SupplierView v;
    // Lost: gone, or no word of it for a second (a network stall: not the pilot's doing, so not a break)
    if (!self.alive || !supplierView(fuel.supplier, v) || v.age > 1.0 || fuel.receiverPort >= int(me.ports.size()) || fuel.supplierPort >= int(v.spec->ports.size())) {
        fuel.state = FuelLink::State::Idle; fuel.ended = FuelLink::End::Lost; return;
    }
    if (v.boom < 0.99 && fuel.state == FuelLink::State::Linking) { fuel.count = 0; return; }   // the boom isn't down yet
    // Another pilot's boom must agree it is locked with ours (each client decides its own lock). Each side locks when its
    // own magnets have drawn the faces in, which can be a second or more apart, and a guest hears of the other's lock late:
    // while their boom is still capturing ours we wait up to 5 s. Anything else (let go, locked elsewhere) is lost in 0.5 s.
    if (v.player && fuel.hold) {
        const bool coming = v.phase == 1 && v.partnerOf == localId;
        if (v.phase == 2 && v.partnerOf == localId) fuelMismatch = 0;
        else {
            if (fuelMismatch == 0) fuelMismatchStretch = fuel.stretch;   // how hard we were pulled apart when they came away
            fuelMismatch += dt;
        }
        if (fuelMismatch > (coming ? 5.0 : 0.5)) {
            // Their boom free or coming away: they let go (released), unless the couplings were being pulled apart (past half
            // the break stretch) when they came away: then their side broke first, and so did ours. Anything else (locked elsewhere, or never
            // agreed): lost.
            fuel.state = FuelLink::State::Idle; fuelMismatch = 0;
            const bool away = v.phase == 0 || v.phase == 3;
            fuel.ended = away && fuelMismatchStretch > 0.5 * fuelLine.breakStretch ? FuelLink::End::Broke : away ? FuelLink::End::Released : FuelLink::End::Lost;
            if (boom.phase == BoomState::Phase::Locked) { boom.phase = BoomState::Phase::Recover; boom.apart = 0; }
            return;
        }
    }
    const Port& rp = me.ports[size_t(fuel.receiverPort)];
    // A guest links against its mirror of the supplier (moving slowly and smoothly, so the mirror's lag barely shows)
    const Vec3 rpos = portBody(fuel.receiverPort);
    const PortState a{v.portPos(fuel.supplierPort), v.portVel(fuel.supplierPort)}, b{ship.pointWorld(rpos), ship.pointVel(rpos)};
    FuelNeeds n;
    n.room = std::max(0.0, me.propMax - ship.prop);
    n.stock = v.cargo;
    for (int a2 : ship.ammo) n.roundsRoom += std::max(0, me.coilguns.rounds - a2);
    n.roundsStock = v.rounds;
    n.o2Room = std::max(0.0, kO2Reserve - ship.o2);
    n.o2Stock = v.o2;
    // Only what was asked for (the link's totals reset when it forms, so the caps count from there)
    if (fuelWant.water >= 0) n.room = std::min(n.room, std::max(0.0, fuelWant.water - (fuel.state == FuelLink::State::Linked ? fuel.water : 0)));
    if (fuelWant.o2 >= 0) n.o2Room = std::min(n.o2Room, std::max(0.0, fuelWant.o2 - (fuel.state == FuelLink::State::Linked ? fuel.o2 : 0)));
    if (fuelWant.rounds >= 0) n.roundsRoom = std::min(n.roundsRoom, std::max(0, fuelWant.rounds - (fuel.state == FuelLink::State::Linked ? fuel.rounds : 0)));
    const FuelFlow f = stepFuelLink(fuel, fuelLine, a, b, n, dt);
    if (f.linkedNow) ++fuelEvents;
    // Coupled to a pilot who hasn't agreed to give: waiting for a deal, not finished (nothing to take isn't "full")
    if (!v.giving) fuel.done = false;
    else if (f.doneNow) ++fuelDoneEvents;
    ship.applyForce(f.force, rpos);
    fuelForce = f.force;
    ship.prop += f.water;
    ship.o2 = std::min(kO2Reserve, ship.o2 + f.o2);
    int moved = 0;
    for (int k = 0; k < f.rounds && !ship.ammo.empty(); ++k) {
        auto low = std::min_element(ship.ammo.begin(), ship.ammo.end());
        if (*low >= me.coilguns.rounds) break;
        ++*low;
        ++moved;
    }
    // The supplier's side: the host's own tanker directly; a guest's mirror until the host's next word on its stock
    Tanker* tk = nullptr;
    for (Tanker& t : tankers) if (t.id == fuel.supplier) tk = &t;
    if (tk) {
        tk->ship.applyForce(f.force * -1.0, v.portBody(fuel.supplierPort));
        tk->ship.prop -= f.water;
        tk->rounds -= moved;
    } else if (v.player) {   // another pilot: its own client is debited, through the host
        if (authority) remoteFuel(localId, fuel.supplier, fuel.supplierPort, f.force, f.water, moved, f.o2);
        // (a guest reports its totals to the host, which relays the debit)
    } else if (RemoteShip* r = remote(fuel.supplier)) {
        r->cargo = std::max(0.0, r->cargo - f.water);
        r->rounds = std::max(0, r->rounds - moved);
    }
}

bool World::tankerStation(Vec3& pos, Vec3& vel) const {
    if (!zoneActive) return false;
    const std::vector<Vec3> humans = humanPositions();
    Vec3 c{};
    for (const Vec3& h : humans) c += h;
    const Vec3 up = normalized(zonePos, {0, 1, 0});
    Vec3 dir = humans.empty() ? up : normalized(c / double(humans.size()) - zonePos, up);
    dir = normalized(dir - up * (0.5 * dot(dir, up)), dir);   // flatter: keep it out of Io and off the orbit's high side
    pos = zonePos + dir * (kZoneRadius + kTankerStandoff);
    if (norm(pos) < env::kRIo + 150e3) pos = normalized(pos, up) * (env::kRIo + 150e3);
    vel = zoneVel;
    return true;
}

Controls World::tankerControls(const Tanker& t, bool hold) const {
    Controls c;
    const Ship& s = t.ship;
    c.podTarget = s.qPod;
    c.rcsAssist = false;   // turns onto its drives rather than translating on RCS (10x the propellant per m/s)
    Vec3 st, sv;
    if (hold || !tankerStation(st, sv)) return c;   // a pilot near (or no fight to trail): hold attitude and coast
    // Close on the station at up to 40 m/s, braking at ~0.5 m/s^2. Within 1 km it only matches the zone's drift, and ignores
    // differences under 2 m/s: every trim comes out of the water it carries. Slow and careful (2 m/s^2 at most).
    const Vec3 rel = st - s.pos;
    const double d = norm(rel);
    const double approach = d > 1000 ? std::min({40.0, std::sqrt(2 * 0.5 * (d - 800)), 0.05 * d}) : 0.0;
    const Vec3 vDes = sv + (d > 1 ? rel / d * approach : Vec3{});
    Vec3 dv = vDes - s.vel;
    const Vec3 up = normalized(s.pos);
    const double alt = norm(s.pos) - env::kRIo, vrad = dot(s.vel, up);
    if (alt + std::min(0.0, vrad) * 60.0 < 100e3) {   // Io first, as the drones do
        const double down = dot(dv, up);
        if (down < 0) dv -= up * down;
        dv += up * std::max(0.0, 30.0 - vrad);
    }
    if (norm(dv) > (d > 1000 ? 1.0 : 2.0)) {
        c.useWorldThrust = true;
        c.thrustWorld = dv;
        c.maxAccel = std::clamp(norm(dv) * 0.5, 0.3, 2.0);
    }
    return c;
}

void World::stepTankers(double dt) {
    remotePulls.erase(std::remove_if(remotePulls.begin(), remotePulls.end(), [this](const RemotePull& p) { return p.until <= time; }),
                      remotePulls.end());
    const std::vector<Vec3> humans = humanPositions();
    for (size_t i = 0; i < tankers.size();) {
        Tanker& t = tankers[i];
        RemoteShip* r = remote(t.id);
        if (!r) { tankers.erase(tankers.begin() + long(i)); continue; }
        double nearest = 1e18;
        for (const Vec3& h : humans) nearest = std::min(nearest, norm(h - t.ship.bodyOrigin()));
        bool linked = fuel.active() && fuel.supplier == t.id;
        for (const RemotePull& p : remotePulls)
            if (p.supplier == t.id && p.until > time && p.port < int(t.ship.spec->ports.size())) {
                linked = true;
                t.ship.applyForce(p.force, t.ship.spec->boom.present() && p.port == t.ship.spec->boom.port
                                               ? boomFace(t.ship.spec->boom, t.boom.ch).p : t.ship.spec->ports[size_t(p.port)].pos);
            }
        Controls c;
        if (t.depot) {   // free fall
            c.podTarget = t.ship.qPod;
            t.ship.coast(dt, c, [this](const Vec3& p) { return gravity(p); });
        } else {
            const bool hold = nearest < kTankerHoldRange || linked;
            c = tankerControls(t, hold);
            // Holding for a pilot: one attitude, kept (targeting the attitude it has each step let any slow roll run on)
            if (hold && !t.holding) t.hold = t.ship.qPod;
            t.holding = hold;
            if (hold) c.podTarget = t.hold;
            t.ship.step(dt, c, [this](const Vec3& p) { return gravity(p); });
        }
        // The boom (after the tanker has moved, so it and the pilots are at the same time): out while a pilot close by wants
        // it (or is coupled), pointing at their coupling, then meeting it
        {
            const bool want = supplierWanted(t, linked);
            Frame target;
            const bool reach = supplierTarget(t, linked, target, dt);
            if (t.ship.spec->boom.present()) stepSupplierBoom(t.ship.spec->boom, t.boom, want, reach ? &target : nullptr, dt);
            else { t.boom.out = want; t.boom.presented = want; }
        }
        r->pos = t.ship.bodyOrigin();
        r->vel = t.ship.vel;
        r->q = t.ship.q;
        r->qPod = t.ship.qPod;
        r->vis = visualOf(t.ship, true, c.convergeRange);
        r->vis.boom = float(t.deployed());
        if (t.ship.spec->boom.present()) {
            r->vis.boomOn = true;
            for (int k = 0; k < kBoomChannels; ++k) r->vis.boomCh[k] = float(t.boom.ch[size_t(k)]);
        }
        r->cargo = cargoLeft(t.ship);
        r->rounds = t.rounds;
        const bool burnedUp = applyAtmosphere(t.ship, t.burn, dt).burn >= 1;
        if (insideBody(t.ship.pos) >= 0 || burnedUp) {   // gone: no wreck, no credit
            explode(r->pos, r->vel);
            remotes.erase(remotes.begin() + (r - remotes.data()));
            tankers.erase(tankers.begin() + long(i));
            continue;
        }
        ++i;
    }
}

void World::spawnLocal() {
    ++lives;
    shipBurn_ = 0;
    atmosphere = {};
    // Respawn outside the fight: at least kSpawnClear from the drone zone and every hostile, as close
    // to our allies as that allows.
    std::vector<Vec3> avoid;
    Vec3 hostileC{}, hostileV{};
    int nHostile = 0;
    for (const RemoteShip& r : remotes)
        if (r.st.alive && r.faction != localFaction && r.faction != kNeutralFaction) { avoid.push_back(r.pos); hostileC += r.pos; hostileV += r.vel; ++nHostile; }
    if (zoneActive) avoid.push_back(zonePos);
    Vec3 allyC{}, allyV{};
    int nAllies = 0;
    for (const RemoteShip& r : remotes)
        if (r.st.alive && !r.drone && r.faction == localFaction) { allyC += r.pos; allyV += r.vel; ++nAllies; }
    const double rOrbit = env::kRIo + 300e3;
    Vec3 threat, threatV;   // where the fight is
    bool haveThreat = true;
    if (zoneActive) { threat = zonePos; threatV = zoneVel; }
    else if (nHostile) { threat = hostileC / nHostile; threatV = hostileV / nHostile; }
    else haveThreat = false;
    Vec3 anchor, vel;
    if (nAllies) { anchor = allyC / nAllies; vel = allyV / nAllies; }
    else if (haveThreat) {
        const Vec3 up = normalized(threat, {0, 1, 0});
        anchor = threat + normalized(cross(up, randDir()), {1, 0, 0}) * (kSpawnClear + 2000);
        vel = threatV;
    } else { anchor = {0, rOrbit, 0}; vel = {0, 0, std::sqrt(env::kMuIo / rOrbit)}; }
    auto clearance = [&](const Vec3& p) { double m = 1e18; for (const Vec3& a : avoid) m = std::min(m, norm(p - a)); return m; };
    auto nearestShip = [&](const Vec3& p) { double m = 1e18; for (const RemoteShip& r : remotes) if (r.st.alive) m = std::min(m, norm(p - r.pos)); return m; };
    const double kAllyGap = 1000, kMinGap = 500;   // next to our allies, not on top of them
    Vec3 pos = anchor;
    double bestScore = -1e18;
    for (int i = 0; i < 64; ++i) {
        Vec3 p;
        if (i == 0) p = anchor;
        else if (i % 2 == 1 || !haveThreat) p = anchor + randDir() * (nAllies ? kAllyGap * (0.8 + 0.6 * rand01()) + 1500 * rand01() * (i > 32) : 500 + 3000 * rand01());
        else {   // a ring around the fight, leaning toward the anchor
            const Vec3 toA = normalized(anchor - threat, {1, 0, 0});
            p = threat + normalized(toA + randDir() * 0.7, toA) * (kSpawnClear + 1000 + 2000 * rand01());
        }
        if (norm(p) < env::kRIo + 100e3) continue;
        if (nearestShip(p) < kMinGap) continue;
        const double cl = clearance(p);
        const double want = nAllies ? kAllyGap : 0.0;
        const double score = cl >= kSpawnClear ? 1e9 - std::fabs(norm(p - anchor) - want) : cl;   // any clear spot first, then nearest the wanted spot
        if (score > bestScore) { bestScore = score; pos = p; }
    }
    if (bestScore == -1e18) { pos = {0, rOrbit, 0}; vel = {0, 0, std::sqrt(env::kMuIo / rOrbit)}; }
    else if (nAllies || haveThreat) vel += randDir() * 2.0;
    const Vec3 look = haveThreat ? normalized(threat - pos) : normalized(vel);
    Vec3 up = normalized(pos);
    if (std::fabs(dot(up, look)) > 0.99) up = {1, 0, 0};
    const Vec3 X = normalized(cross(up, look));
    if (hull && hull != ship.spec) ship.setSpec(*hull);
    ship.reset(pos, vel, Quat::fromBasis(X, cross(look, X), look));
    boom = BoomState{};
    boom.ch = ship.spec->boom.stowed;
    self.health = kShipHealth;
    self.alive = true;
    self.respawnIn = 0;
    self.spawnedAt = time;
    ++spawns;
}

void World::eject() {
    if (!self.alive) return;
    report({localId, localId, Weapon::Impact, ship.bodyOrigin(), normalized(ship.vel), true});
    if (!authority) { self.alive = false; explode(ship.bodyOrigin(), ship.vel); }   // the host confirms
}

void World::explode(const Vec3& pos, const Vec3& vel) {
    explosions.push_back({pos, vel, 0.0});
    for (int k = 0; k < 90; ++k) {
        const double life = 2 + 4 * rand01();
        debris.push_back({pos, vel + randDir() * (15 + 90 * rand01()), life, life});
    }
}

Vec3 World::bodyPosAt(int b, double t) const {
    const double d = (epochJD - ephem::kMoonEpochJD) + t / 86400.0;
    return ephem::eclipticToWorld(ephem::moonJovicentric(b, d) - ephem::moonJovicentric(kIo, d));
}

Vec3 World::bodyVelAt(int b, double t) const {   // circular orbits: omega x r, relative to Io
    const double days = (epochJD - ephem::kMoonEpochJD) + t / 86400.0;
    auto vel = [days](int m) {
        if (m == kJupiter) return Vec3{};
        const double w = kBodyInfo[m].rateDegDay * kDeg / 86400.0;
        const Vec3 r = ephem::eclipticToWorld(ephem::moonJovicentric(m, days));
        return Vec3{-r.z, 0, r.x} * -w;   // +Y-axis rotation, counterclockwise seen from +Y
    };
    return vel(b) - vel(kIo);
}

double World::bodyRotation(int b) const {
    if (b == kJupiter) return ephem::jupiterRotation(jd());
    return ephem::moonLongitude(b, moonDays()) + kPi;
}

Vec3 World::toBodyFrame(int b, const Vec3& d) const {   // undo the body's spin about +Y
    const double a = -bodyRotation(b), c = std::cos(a), s = std::sin(a);
    return {c * d.x + s * d.z, d.y, -s * d.x + c * d.z};
}

double World::groundRadius(int b, const Vec3& p) const {
    const Vec3 off = p - bodyPos(b);
    return kBodyInfo[b].radius + terrain::height(b, toBodyFrame(b, normalized(off)), terrainSeed);
}

int World::insideBody(const Vec3& p) const {
    if (insideJupiter(p)) return kJupiter;
    for (int b : {kIo, kEuropa, kGanymede, kCallisto}) {
        const double r = norm(p - bodyPos(b));
        if (r > kBodyInfo[b].radius + terrain::maxRelief(b)) continue;   // well above any terrain: no need to look
        if (r < groundRadius(b, p)) return b;
    }
    return -1;
}

double World::heightAboveGround(const Vec3& p) const {
    const int b = dominantBody(p);
    if (b == kJupiter) {
        const Vec3 d = p - jupiterPos();
        const double f = (d.x * d.x + d.z * d.z) / (env::kRJupiter * env::kRJupiter) + d.y * d.y / (env::kRJupiterPolar * env::kRJupiterPolar);
        return norm(d) * (1 - 1 / std::sqrt(f));
    }
    return norm(p - bodyPos(b)) - groundRadius(b, p);
}

int World::dominantBody(const Vec3& p) const {
    for (int b : {kIo, kEuropa, kGanymede, kCallisto})
        if (norm(p - bodyPos(b)) < soiRadius(b)) return b;
    return kJupiter;
}

World::OrbitInfo World::orbitAbout(const Vec3& p, const Vec3& v) const {
    OrbitInfo o;
    o.body = dominantBody(p);
    const Vec3 r = p - bodyPos(o.body), u = v - bodyVel(o.body);
    const double mu = kBodyInfo[o.body].mu, R = kBodyInfo[o.body].radius;
    const double rn = norm(r), vn = norm(u);
    o.altitude = rn - R;
    o.speed = vn;
    const double eps = vn * vn / 2 - mu / rn;
    o.ecc = norm(cross(u, cross(r, u)) / mu - r / rn);
    o.escaping = eps >= 0;
    if (!o.escaping) {
        const double a = -mu / (2 * eps);
        o.periAlt = a * (1 - o.ecc) - R;
        o.apoAlt = a * (1 + o.ecc) - R;
    } else {
        const double h = norm(cross(r, u));
        o.periAlt = h * h / (mu * (1 + o.ecc)) - R;
        o.apoAlt = INFINITY;
    }
    return o;
}

namespace {
// Jupiter's upper atmosphere: exponential from the 1-bar level (H2 at ~165 K), rotating with the planet.
constexpr double kAtmRho0 = 0.16, kAtmScaleH = 27e3, kAtmTop = 1500e3;
constexpr double kShipCdA = 45;          // drag coefficient x frontal area, m^2 (Metis, roughly broadside)
constexpr double kHeatArea = 30, kHeatFraction = 0.02;   // share of the oncoming kinetic-energy flux absorbed
constexpr double kBurnThrough = 2e9;     // J beyond a full heat sink before the hull fails
}

Atmosphere World::applyAtmosphere(Ship& s, double& burn, double dt) const {
    Atmosphere a;
    const Vec3 d = s.pos - jupiterPos();
    const double re = env::kRJupiter, rp = env::kRJupiterPolar;
    const double f = (d.x * d.x + d.z * d.z) / (re * re) + d.y * d.y / (rp * rp);
    const double dist = norm(d);
    a.altitude = dist - dist / std::sqrt(f);   // above the oblate 1-bar surface, along the radius
    a.burn = burn / kBurnThrough;
    if (a.altitude > kAtmTop) return a;
    a.inside = true;
    a.density = kAtmRho0 * std::exp(-a.altitude / kAtmScaleH);
    const double w = 2 * kPi / env::kJupiterDay;   // the atmosphere co-rotates (12.6 km/s at the equator)
    const Vec3 air = bodyVel(kJupiter) + Vec3{w * d.z, 0, -w * d.x};
    const Vec3 vr = s.vel - air;
    a.speed = norm(vr);
    const double q = 0.5 * a.density * a.speed * a.speed;        // dynamic pressure
    const Vec3 acc = a.speed > 0 ? vr * (-q * kShipCdA / (s.mp.mass * a.speed)) : Vec3{};
    s.vel += acc * dt;
    a.dragG = norm(acc) / env::kG0;
    a.heatW = kHeatFraction * q * a.speed * kHeatArea;
    const double heat = s.heat + a.heatW * dt;
    if (heat > s.spec->heatMax) { burn += heat - s.spec->heatMax; s.heat = s.spec->heatMax; }
    else s.heat = heat;
    a.burn = burn / kBurnThrough;
    return a;
}

bool World::insideJupiter(const Vec3& p) const {
    const Vec3 d = p - jupiterPos();
    const double a = env::kRJupiter, c = env::kRJupiterPolar;
    return (d.x * d.x + d.z * d.z) / (a * a) + d.y * d.y / (c * c) < 1.0;
}

void World::updateSun() {
    const double t = jd();
    sunDir = normalized(-ephem::eclipticToWorld(ephem::jupiterHeliocentric(t) + ephem::moonJovicentric(kIo, moonDays())));
}

Vec3 World::gravity(const Vec3& p) const { return gravityAt(p, time); }

Vec3 World::gravityAt(const Vec3& p, double t, int skip) const {
    // Io-centred, non-rotating frame: every body pulls on p, and the frame itself accelerates with Io
    // (Io's own acceleration toward the others is subtracted). Exact for the bodies' positions.
    const double r = norm(p);
    Vec3 g = skip == kIo ? Vec3{} : p * (-env::kMuIo / (r * r * r));
    if (!tides) return g;
    for (int b : {kJupiter, kEuropa, kGanymede, kCallisto}) {
        if (b == skip) continue;   // (the frame's own acceleration toward it goes too: we only want its pull on us)
        const Vec3 rb = bodyPosAt(b, t), d = rb - p;
        const double dn = norm(d), rn = norm(rb), mu = kBodyInfo[b].mu;
        g += d * (mu / (dn * dn * dn)) - rb * (mu / (rn * rn * rn));
    }
    return g;
}



Vec3 World::relativeVelocity(RefFrame f) const {
    switch (f) {
    case RefFrame::Target: return ship.vel - focusVel();
    case RefFrame::CircularOrbit: {   // a circular orbit about the dominant body, through our position
        const int b = dominantBody(ship.pos);
        const Vec3 r = ship.pos - bodyPos(b), u = ship.vel - bodyVel(b);
        const Vec3 h = cross(r, u);
        const Vec3 along = normalized(cross(h, r));
        return u - along * std::sqrt(kBodyInfo[b].mu / norm(r));
    }
    case RefFrame::IoCentered: break;   // the dominant body's frame (Io near Io)
    case RefFrame::NavBody: if (navBody >= 0 && navBody < kBodyCount) return ship.vel - bodyVel(navBody); break;
    }
    return ship.vel - bodyVel(dominantBody(ship.pos));
}

void World::integratePoint(Vec3& p, Vec3& v, double dt) const {
    v += gravity(p) * (0.5 * dt);
    p += v * dt;
    v += gravity(p) * (0.5 * dt);
}

// Plasmoids expand as they fly: a near miss within this radius of the hull still counts.
double World::plasmaBloom(double age) { return std::min(2.5, 0.3 + 0.5 * defaultShipSpec().repeaters.boltSpeed * age / 1000.0); }

// How long a projectile lives: its weapon's figure, from the shooter's hull (every player knows every hull's spec).
double World::shotLife(Weapon kind, const ShipSpec& sp) {
    return kind == Weapon::Slug ? sp.coilguns.slugLife : sp.repeaters.boltLife;
}

// Damage per hit. Slugs scale with their kinetic energy against the Metis's 2 kg at 8 km/s (kSlugDamage); a weapons
// liberty, tunable (design notes). Plasma bolts are the same part on every hull.
double World::hitDamage(Weapon kind, const ShipSpec& sp) {
    if (kind == Weapon::Plasma) return kBoltDamage;
    if (kind != Weapon::Slug) return 1e9;
    const CoilgunSpec& g = sp.coilguns;
    const double ke = 0.5 * g.slugMass * g.slugSpeed * g.slugSpeed, ref = 0.5 * 2.0 * 8000.0 * 8000.0;
    return ke > 0 ? kSlugDamage * ke / ref : kSlugDamage;
}

const ShipSpec& World::specOf(int id) const {
    if (id == localId) return *ship.spec;
    if (const RemoteShip* r = remote(id)) return *r->spec;
    for (const Drone& d : drones) if (d.id == id) return *d.ship.spec;
    return defaultShipSpec();
}

// Segment against a ship's hull (its core sphere, the pod, counts as solid), sampled every 0.2 m inside
// its bounding sphere. `inflate` grows the hull by that radius (plasma bloom).
bool World::hitsShip(const Vec3& p0, const Vec3& p1, const Vec3& centre, const Quat& q, const ShipSpec& sp, double inflate, Vec3& hit) const {
    const double kBound = sp.boundRadius + inflate;
    const Vec3 seg = p1 - p0;
    const double len2 = std::max(norm2(seg), 1e-9);
    const double tc = std::clamp(dot(centre - p0, seg) / len2, 0.0, 1.0);
    const double miss = norm(p0 + seg * tc - centre);
    if (miss > kBound) return false;
    const double len = std::sqrt(len2);
    const double half = std::sqrt(kBound * kBound - miss * miss) / len;
    const double t0 = std::max(0.0, tc - half), t1 = std::min(1.0, tc + half);
    const Quat qi = q.conj();
    for (double t = t0; t <= t1; t += 0.2 / len) {
        const Vec3 p = p0 + seg * t;
        const Vec3 local = qi.rotate(p - centre);
        bool in = norm(local) < sp.coreRadius + inflate || sp.inHull(local, 1.0);
        if (!in && inflate > 0) {
            const Vec3 offs[6] = {{inflate, 0, 0}, {-inflate, 0, 0}, {0, inflate, 0}, {0, -inflate, 0}, {0, 0, inflate}, {0, 0, -inflate}};
            for (const Vec3& o : offs) if (sp.inHull(local + o, 1.0)) { in = true; break; }
        }
        if (in) { hit = p; return true; }
    }
    return false;
}

bool World::pastPose(double t, Vec3& pos, Quat& q) const {
    if (poseHistory_.empty() || t < poseHistory_.front().t) return false;
    for (size_t i = poseHistory_.size(); i-- > 0;)
        if (poseHistory_[i].t <= t) { pos = poseHistory_[i].pos; q = poseHistory_[i].q; return true; }
    return false;
}

void World::addRemoteShot(const ShotEvent& e) {
    if (e.owner == localId) return;
    if (authority && drone(e.owner)) return;   // our own drones' shots are already simulated here
    auto& seen = seenShots_[e.owner];
    for (unsigned s : seen) if (s == e.seq) return;   // duplicate (shots are sent twice)
    seen.push_back(e.seq);
    if (seen.size() > 128) seen.erase(seen.begin(), seen.begin() + 64);
    const double life0 = shotLife(e.kind, specOf(e.owner));
    const double age = std::max(0.0, time - e.time);
    if (age >= life0) return;
    Bolt b{e.origin + e.vel * age, e.vel, life0 - age, e.owner, e.kind, false, false, e.origin, e.originVel, age, e.seq};
    bolts.push_back(b);
}

void World::addEvent(EventType t, const HitReport& h) {
    events.push_back({nextEventId++, t, h.shooter, h.victim, h.kind, h.point, h.dir});
    if (events.size() > 64) events.erase(events.begin(), events.begin() + (events.size() - 64));
}

void World::creditKill(int shooter) {
    if (shooter == localId) ++self.kills;
    else if (RemoteShip* r = remote(shooter)) ++r->st.kills;
}

void World::report(const HitReport& h) {
    if (authority) receiveReport(h); else outReports.push_back(h);
}

// Host: match shooter claims with victim reports. Damage applies on the shooter's claim
// (immediate feedback); discrepancies are counted and logged for review. Only hits between two
// human pilots can be cross-checked (drones and the environment have no second witness).
void World::receiveReport(const HitReport& h) {
    const bool checkable = !isEnvironment(h.shooter) && h.kind != Weapon::Impact && !isDroneId(h.shooter) && !isDroneId(h.victim);
    if (!h.fromVictim) {
        applyHit(h);
        if (!checkable) return;
        ++integrity[h.shooter].claims;
        for (Claim& c : claims_)
            if (!c.matched && c.h.fromVictim && c.h.shooter == h.shooter && c.h.victim == h.victim && c.h.kind == h.kind && c.h.shot == h.shot) {
                c.matched = true; ++integrity[h.shooter].confirmed; return;
            }
        claims_.push_back({h, time, false});
    } else {
        // Damage from a drone is applied by the host's own simulation of the drone's shot.
        if (isDroneId(h.shooter)) return;
        if (!checkable) { applyHit(h); return; }
        ++integrity[h.victim].victimReports;
        for (Claim& c : claims_)
            if (!c.matched && !c.h.fromVictim && c.h.shooter == h.shooter && c.h.victim == h.victim && c.h.kind == h.kind && c.h.shot == h.shot) {
                c.matched = true; ++integrity[h.shooter].confirmed; return;
            }
        claims_.push_back({h, time, false});
    }
}

void World::expireClaims() {
    for (size_t i = 0; i < claims_.size();) {
        Claim& c = claims_[i];
        if (c.matched || time - c.t > kReconcileWindow) {
            if (!c.matched) {
                const char* w = c.h.kind == Weapon::Plasma ? "plasma" : "coilgun";
                if (c.h.fromVictim) {
                    ++integrity[c.h.victim].unclaimed;
                    integrityLog.push_back("UNCLAIMED: " + nameOf(c.h.victim) + " reports " + w + " damage from " +
                                           nameOf(c.h.shooter) + ", who did not claim it");
                } else {
                    ++integrity[c.h.shooter].unconfirmed;
                    integrityLog.push_back("UNCONFIRMED: " + nameOf(c.h.shooter) + " claims a " + w + " hit on " +
                                           nameOf(c.h.victim) + ", who did not report it");
                }
            }
            claims_[i] = claims_.back();
            claims_.pop_back();
        } else {
            ++i;
        }
    }
    if (integrityLog.size() > 200) integrityLog.erase(integrityLog.begin(), integrityLog.begin() + 100);
}

void World::applyHit(const HitReport& h) {
    // Friendly fire does no damage (ejecting and crashing still count).
    if (h.kind != Weapon::Impact && h.shooter != h.victim && factionOf(h.shooter) == factionOf(h.victim)) return;
    if (factionOf(h.victim) == kNeutralFaction) return;   // the drone tanker can't be hurt yet (damage is milestone 3)
    const double dmg = hitDamage(h.kind, specOf(h.shooter));
    if (h.victim == localId) {
        if (!self.alive) return;
        addEvent(EventType::Hit, h);
        self.health -= dmg;
        if (self.health <= 0) {
            self.health = 0;
            self.alive = false;
            self.respawnIn = kShipRespawnDelay;
            ++self.deaths;
            if (h.shooter != h.victim) creditKill(h.shooter);   // no credit for ejecting
            explode(ship.bodyOrigin(), ship.vel);
            addEvent(EventType::Kill, h);
        }
    } else if (RemoteShip* r = remote(h.victim)) {
        if (!r->st.alive) return;
        if (r->drone && !isEnvironment(h.shooter) && h.shooter != h.victim)
            if (Drone* d = drone(r->id)) { d->ai.aggroId = h.shooter; d->ai.aggroUntil = time + kAggroTime; }
        addEvent(EventType::Hit, h);
        r->st.health -= dmg;
        if (r->st.health <= 0) {
            r->st.health = 0;
            r->st.alive = false;
            r->st.respawnIn = kShipRespawnDelay;
            ++r->st.deaths;
            if (h.shooter != h.victim) creditKill(h.shooter);
            if (r->drone && !isEnvironment(h.shooter) && h.shooter != h.victim) ++dronesDestroyed;   // crashes don't count
            explode(r->pos, r->vel);
            addEvent(EventType::Kill, h);
        }
    }
}

// --- Drone pilots ------------------------------------------------------------------------------
// Transit: fly to the wave's zone. Loiter: hold station in it, looking toward the nearest pilot.
// Engage: a pilot entered the zone, came within kDefendRadius, or shot us. Then hold a preferred range,
// aim with lead (plus an aim error that shrinks 20% per level), fire in bursts, coilgun from level 2.
// Defence: jink across the line of sight when hit; break off when badly damaged.
// Always: pull up when the orbit is heading into Io.
Controls World::droneControls(Drone& d, const RemoteShip& me, double dt) {
    DroneAI& ai = d.ai;
    const Ship& s = d.ship;
    const int L = d.level;
    Controls c;
    c.podTarget = s.qPod;
    c.radiatorsDeployed = true;
    c.exhaustVelocity = 50e3;
    const Vec3 pos = s.bodyOrigin();

    // Who can we fight?
    auto info = [&](int id, Vec3& p, Vec3& v) {
        if (id == localId) {
            if (!self.alive || localFaction == me.faction || time - self.spawnedAt < kSpawnProtect) return false;
            p = ship.bodyOrigin(); v = ship.vel; return true;
        }
        const RemoteShip* r = remote(id);
        if (!r || !r->st.alive || r->drone || r->faction == me.faction || time - r->st.spawnedAt < kSpawnProtect) return false;
        p = r->pos; v = r->vel; return true;
    };
    auto qualifies = [&](int id) {
        Vec3 p, v;
        if (!info(id, p, v)) return false;
        if (id == ai.aggroId && time < ai.aggroUntil) return true;
        return (zoneActive && norm(p - zonePos) < kZoneRadius) || norm(p - pos) < kDefendRadius;
    };
    ai.retarget -= dt;
    if (ai.retarget <= 0 || !qualifies(ai.target)) {
        ai.retarget = 2.0;
        ai.target = kNoTarget;
        if (time < ai.aggroUntil && qualifies(ai.aggroId)) ai.target = ai.aggroId;
        else {
            double best = 1e18;
            Vec3 p, v;
            if (qualifies(localId) && info(localId, p, v)) { best = norm(p - pos); ai.target = localId; }
            for (const RemoteShip& r : remotes)
                if (qualifies(r.id) && info(r.id, p, v) && norm(p - pos) < best) { best = norm(p - pos); ai.target = r.id; }
        }
    }

    // Defence triggers
    const bool hitNow = me.st.health < ai.lastHealth - 0.01;
    ai.lastHealth = me.st.health;
    if (me.st.health < 35 && !ai.retreated) { ai.retreated = true; ai.retreat = 6.0; }
    ai.evade = std::max(0.0, ai.evade - dt);
    ai.retreat = std::max(0.0, ai.retreat - dt);

    Vec3 refVel, uDes, look;
    const double accelCap = std::min(2.0 + L, 7.0) * env::kG0;
    Vec3 tPos, tVel;
    if (ai.target != kNoTarget && info(ai.target, tPos, tVel)) {
        ai.mode = DroneMode::Engage;
        const Vec3 p = tPos - pos;
        const double dist = norm(p);
        const Vec3 dhat = p / std::max(dist, 1e-6);
        if (hitNow) { ai.evade = 1.2 + 1.8 * rand01(); ai.jink = normalized(cross(dhat, randDir()), {1, 0, 0}) * (25.0 + 12.0 * L); }
        const double range = std::clamp(2200.0 - 300.0 * (L - 1), 900.0, 2200.0);
        const bool sniped0 = ai.target == ai.aggroId && time < ai.aggroUntil && dist > 7000;   // charge a sniper
        double vr = std::clamp((dist - range) * 0.05, -60.0, 80.0 + 20.0 * L + (sniped0 ? 100.0 : 0.0));   // + closes
        if (ai.retreat > 0) vr = -70;
        refVel = tVel;
        uDes = dhat * vr;
        // Aim: lead for the plasma bolt, plus a slowly wandering aim error.
        const Vec3 rv = tVel - s.vel;
        const double vb = s.spec->repeaters.boltSpeed;
        double t = dist / vb;
        {
            const double a = dot(rv, rv) - vb * vb, b = 2 * dot(p, rv), cc = dot(p, p);
            const double disc = b * b - 4 * a * cc;
            if (disc >= 0 && std::fabs(a) > 1e-9) {
                const double r1 = (-b - std::sqrt(disc)) / (2 * a), r2 = (-b + std::sqrt(disc)) / (2 * a);
                const double tt = (r1 > 0 && (r2 <= 0 || r1 < r2)) ? r1 : r2;
                if (tt > 0) t = tt;
            }
        }
        const Vec3 lead = normalized(p + rv * t);
        // Aim error as a miss distance at the target (a Metis is ~10 m across): up to 55 m at level 1,
        // 20% less each level, never under 4 m.
        const double errRad = std::max(4.0, 55.0 * std::pow(0.8, L - 1)) / std::max(dist, 100.0);
        ai.noiseT -= dt;
        if (ai.noiseT <= 0) { ai.noiseT = 0.4 + 0.4 * rand01(); ai.noiseGoal = normalized(cross(lead, randDir()), {1, 0, 0}) * (errRad * rand01()); }
        ai.noise = ai.noise + (ai.noiseGoal - ai.noise) * std::min(1.0, dt * 3.0);
        look = normalized(lead + ai.noise);
        c.convergeRange = std::clamp(dist, 200.0, 20000.0);
        // Fire in bursts when the guns are near the lead and the target is in range.
        const double angErr = std::acos(std::clamp(dot(s.podForward(), lead), -1.0, 1.0));
        // Fire range: 7 km normally; out to 15 km at someone sniping us.
        const bool sniped = ai.target == ai.aggroId && time < ai.aggroUntil;
        const double fireRange = sniped ? 15000.0 : 7000.0;
        const bool solution = dist < fireRange && angErr * dist < 25.0 + 30.0 / L && s.heat < 0.8 * s.spec->heatMax && ai.retreat <= 0;
        if (ai.pause > 0) ai.pause -= dt;
        else if (solution) {
            c.fire = true;
            ai.burst += dt;
            if (ai.burst > 1.0 + 0.4 * L) { ai.burst = 0; ai.pause = std::max(0.3, 1.3 - 0.2 * L); }
        }
        ai.coilCD -= dt;
        // Coilgun (level 2+): out to 5 km, 3 km further per level up to 15 km, when the aim is steady.
        if (L >= 2 && dist < std::min(15000.0, 5000.0 + 3000.0 * (L - 2)) && angErr * dist < 12.0 && ai.coilCD <= 0 && ai.evade <= 0 && ai.retreat <= 0 && s.ammo[0] + s.ammo[1] > 0) {
            ++ai.coilTrigger;
            ai.coilCD = 8.0 / L + 2.0 * rand01();
        }
    } else {
        // No one to fight: go to the zone and wait there, watching the nearest pilot.
        if (hitNow) { ai.evade = 1.5; ai.jink = normalized(cross(s.vel, randDir()), {1, 0, 0}) * 30.0; }
        const Vec3 zp = zoneActive ? zonePos : pos, zv = zoneActive ? zoneVel : s.vel;
        const Vec3 toZ = zp - pos;
        const double dz = norm(toZ);
        refVel = zv;
        if (dz > 1500) {
            ai.mode = DroneMode::Transit;
            uDes = toZ / dz * std::clamp(dz * 0.06, 40.0, 200.0 + 25.0 * L);
            look = toZ / dz;
        } else {
            ai.mode = DroneMode::Loiter;
            uDes = toZ * 0.01;
            look = s.podForward();
        }
        double best = 25000;
        Vec3 p, v;
        auto watch = [&](int id) { if (info(id, p, v) && norm(p - pos) < best) { best = norm(p - pos); look = normalized(p - pos); } };
        if (ai.mode == DroneMode::Loiter || dz < 6000) {
            watch(localId);
            for (const RemoteShip& r : remotes) watch(r.id);
        }
    }
    if (ai.evade > 0) uDes += ai.jink;

    // Thrust toward the wanted velocity, with a pull-up if the orbit is heading into Io.
    Vec3 dv = uDes - (s.vel - refVel);
    const Vec3 up = normalized(pos);
    const double alt = norm(pos) - env::kRIo, vrad = dot(s.vel, up);
    // Io comes first: if the path dips below 100 km within a minute, drop any downward command and climb.
    if (alt + std::min(0.0, vrad) * 60.0 < 100e3) {
        const double down = dot(dv, up);
        if (down < 0) dv -= up * down;
        dv += up * std::max(0.0, 30.0 - vrad);
    }
    if (norm(dv) > 1.5) {
        c.useWorldThrust = true;
        c.thrustWorld = dv;
        c.maxAccel = std::clamp(norm(dv) * 0.8, 1.0, accelCap);
    }
    Vec3 u = up;
    if (std::fabs(dot(u, look)) > 0.99) u = s.q.rotate({0, 1, 0});
    const Vec3 X = normalized(cross(u, look));
    c.podTarget = Quat::fromBasis(X, cross(look, X), look);
    c.coilTrigger = ai.coilTrigger;
    return c;
}

void World::stepDrones(double dt) {
    for (size_t i = 0; i < drones.size();) {
        Drone& d = drones[i];
        RemoteShip* r = remote(d.id);
        if (!r || !r->st.alive) {   // destroyed (explosion started by applyHit); the wreck's entry
            drones.erase(drones.begin() + long(i));   // lingers in remotes so names and guests catch up
            continue;
        }
        Controls c;
        if (dronesPassive) { c.podTarget = d.ship.qPod; }
        else c = droneControls(d, *r, dt);
        d.ship.step(dt, c, [this](const Vec3& p) { return gravity(p); });
        for (const Shot& s : d.ship.shots) newShots_.push_back({s, Weapon::Plasma, d.id, d.ship.vel});
        for (const Shot& s : d.ship.slugs) newShots_.push_back({s, Weapon::Slug, d.id, d.ship.vel});
        r->pos = d.ship.bodyOrigin();
        r->vel = d.ship.vel;
        r->q = d.ship.q;
        r->qPod = d.ship.qPod;
        r->vis = visualOf(d.ship, true, c.convergeRange);
        const bool burnedUp = applyAtmosphere(d.ship, d.burn, dt).burn >= 1;
        if (const int body = insideBody(d.ship.pos); (body >= 0 && body != kIo) || burnedUp)
            applyHit({burnedUp ? kJupiterId : bodyShooterId(body), d.id, Weapon::Impact, r->pos, normalized(r->vel), false});
        else if (norm(d.ship.pos) < env::kRIo || d.ship.tel.dry)   // crashed, or out of propellant: scuttled
            applyHit({kEnvironmentId, d.id, Weapon::Impact, r->pos, normalized(r->vel), false});
        ++i;
    }
    // Destroyed drones' entries are dropped 2 s after death.
    for (size_t k = 0; k < remotes.size();) {
        RemoteShip& r = remotes[k];
        if (r.drone && !r.st.alive && (r.st.respawnIn -= dt) <= kShipRespawnDelay - 2.0) remotes.erase(remotes.begin() + long(k));
        else ++k;
    }
    // Next wave once this one is wiped out.
    if (!dronesEnabled || !drones.empty()) return;
    if (spectator && humanPositions().empty()) return;   // nobody to fight
    waveSpawnIn -= dt;
    if (waveSpawnIn <= 0) { startWave(); waveSpawnIn = kWaveDelay; }
}

void World::step(double dt, const Controls& c, const Vec3&) {
    // --- Our fuel line: its pull acts on both ships this step ---------------------------------------
    stepBoom(dt);
    stepFuel(dt);
    // --- Own ship --------------------------------------------------------------------------------
    newShots_.clear();
    if (self.alive) {
        if (coastFast && ship.settled(c)) ship.coast(dt, c, [this](const Vec3& p) { return gravity(p); });
        else ship.step(dt, c, [this](const Vec3& p) { return gravity(p); });
        stepLifeSupport(ship, dt, norm(ship.pos - bodyPos(kJupiter)));
        // New shots leave the muzzle at the end of this step: they join the projectile list after it
        // has been advanced (otherwise they would start one step, ~7 m at orbital speed, ahead of the gun).
        for (const Shot& s : ship.shots) { newShots_.push_back({s, Weapon::Plasma, localId, ship.vel}); ++shotsFired; }
        for (const Shot& s : ship.slugs) { newShots_.push_back({s, Weapon::Slug, localId, ship.vel}); ++slugsFired; }
        atmosphere = applyAtmosphere(ship, shipBurn_, dt);
        const int body = insideBody(ship.pos);
        const int crash = body >= 0 ? bodyShooterId(body) : atmosphere.burn >= 1 ? kJupiterId : 0;
        if (crash) {   // hit a moon, burned up in Jupiter's atmosphere, or reached its cloud tops
            report({crash, localId, Weapon::Impact, ship.pos, normalized(ship.vel), true});
            if (!authority) { self.alive = false; explode(ship.bodyOrigin(), {}); }   // the host confirms
        }
    } else if (authority && !spectator) {
        self.respawnIn -= dt;
        if (self.respawnIn <= 0) spawnLocal();
    }

    // --- Host: drones, respawn timers, report reconciliation --------------------------------------
    if (authority) {
        stepDrones(dt);
        stepTankers(dt);
        for (RemoteShip& r : remotes)
            if (!r.drone && !r.st.alive) {
                r.st.respawnIn -= dt;
                if (r.st.respawnIn <= 0) { r.st.alive = true; r.st.health = kShipHealth; r.st.spawnedAt = time; }
            }
        expireClaims();
    }

    if (zoneActive) integratePoint(zonePos, zoneVel, dt);

    // Trails age before this step's finished projectiles add new ones.
    for (size_t i = 0; i < tracers.size();) {
        Tracer& t = tracers[i];
        t.age += dt;
        t.head += t.originVel * dt;   // stays put in the shooter's frame while it fades
        if (t.age > (t.kind == Weapon::Slug ? kSlugTrailLife : kPlasmaTrailLife) + kShooterViewLag) { tracers[i] = tracers.back(); tracers.pop_back(); } else ++i;
    }

    // --- Projectiles -----------------------------------------------------------------------------
    const Vec3 myPos = ship.bodyOrigin();
    if (self.alive) {
        // The clock can jump back (a scenario or a new game restarts it): samples from the old timeline would sit
        // "in the future", never age out, and pile up 240 a second until trimming them stalls the frame.
        if (!poseHistory_.empty() && poseHistory_.back().t > time) poseHistory_.clear();
        poseHistory_.push_back({time, myPos, ship.q});
        size_t old = 0;
        while (old < poseHistory_.size() && poseHistory_[old].t < time - 1.0) ++old;
        if (old) poseHistory_.erase(poseHistory_.begin(), poseHistory_.begin() + old);
    } else {
        poseHistory_.clear();
    }
    Vec3 lagPos; Quat lagQ;
    const bool haveLag = pastPose(time - kShooterViewLag, lagPos, lagQ);
    for (size_t i = 0; i < bolts.size();) {
        Bolt& b = bolts[i];
        const Vec3 p0 = b.pos;
        b.pos += b.vel * dt;
        b.life -= dt;
        b.age += dt;
        const Vec3 seg = b.pos - p0;
        const double inflate = b.kind == Weapon::Plasma ? plasmaBloom(b.age) : 0.0;
        const int shooterFaction = factionOf(b.owner);
        Vec3 hit;
        if (b.live) {
            // Hits this projectile inflicts (we are its shooter, or the host flying its drone).
            HitReport h{b.owner, 0, b.kind, {}, {}, false, b.seq};
            bool any = false;
            Vec3 vv;
            if (b.owner != localId && self.alive && localFaction != shooterFaction && hitsShip(p0, b.pos, myPos, ship.q, *ship.spec, inflate, hit)) {
                h.victim = localId; vv = ship.vel; any = true;
            } else {
                for (const RemoteShip& r : remotes)
                    if (r.st.alive && r.id != b.owner && r.faction != shooterFaction && r.faction != kNeutralFaction && hitsShip(p0, b.pos, r.pos, r.q, *r.spec, inflate, hit)) {
                        h.victim = r.id; vv = r.vel; any = true; break;
                    }
            }
            if (!any && b.owner == localId) {
                // Our shot reaching an ally: absorbed by its shield, no damage (and a "check fire" call).
                for (const RemoteShip& r : remotes)
                    if (r.st.alive && r.faction == localFaction && hitsShip(p0, b.pos, r.pos, r.q, *r.spec, inflate, hit)) {
                        impacts.push_back({hit, r.vel, normalized(b.vel - r.vel), 0.0, b.kind});
                        ++friendlyHits;
                        b.life = 0;
                        break;
                    }
            }
            if (any) {
                h.point = hit;
                h.dir = normalized(b.vel - vv);
                impacts.push_back({hit, vv, h.dir, 0.0, b.kind});   // the shooter sees it at once
                if (b.owner == localId) ++hits;
                b.life = 0;
                report(h);
            }
        } else if (b.owner != localId && self.alive && shooterFaction != localFaction) {
            // Damage we take from someone else's projectile (reported independently).
            // Test where we are and where the shooter was seeing us (it hit what it saw).
            bool hitMe = hitsShip(p0, b.pos, myPos, ship.q, *ship.spec, inflate, hit);
            if (!hitMe && haveLag) {
                const Vec3 shift = myPos - lagPos;   // carry the past pose along to the present
                hitMe = hitsShip(p0, b.pos, lagPos, lagQ, *ship.spec, inflate, hit);
                if (hitMe) hit += shift;
            }
            if (hitMe) {
                report({b.owner, localId, b.kind, hit, normalized(b.vel - ship.vel), true, b.seq});
                b.life = 0;
            } else if (!b.nearMissed) {
                const double t = std::clamp(dot(myPos - p0, seg) / std::max(norm2(seg), 1e-9), 0.0, 1.0);
                if (norm(p0 + seg * t - myPos) < 60.0) { b.nearMissed = true; ++nearMisses; }
            }
        }
        if (b.life <= 0) {
            const double trail = b.kind == Weapon::Slug ? kSlugTrailLife : kPlasmaTrailLife;
            if (b.age < trail + kShooterViewLag) tracers.push_back({b.origin, b.originVel, b.pos, b.age, b.kind, b.owner, b.age});
            bolts[i] = bolts.back(); bolts.pop_back();
        } else ++i;
    }

    // --- New shots (fired at the end of this step, at time + dt): ours and our drones' ---------------
    for (const PendingShot& n : newShots_) {
        const unsigned seq = nextShotSeq++;
        bolts.push_back({n.s.pos, n.s.vel, shotLife(n.kind, specOf(n.owner)), n.owner, n.kind, true, false,
                         n.s.pos, n.originVel, 0.0, seq});
        outShots.push_back({n.owner, seq, n.kind, time + dt, n.s.pos, n.s.vel, n.originVel});
        if (outShots.size() > 512) outShots.erase(outShots.begin(), outShots.begin() + 256);
    }
    newShots_.clear();

    // --- Effects -----------------------------------------------------------------------------------
    for (size_t i = 0; i < impacts.size();) {
        Impact& im = impacts[i];
        im.pos += im.vel * dt;
        im.age += dt;
        if (im.age > kImpactLife) { impacts[i] = impacts.back(); impacts.pop_back(); } else ++i;
    }
    for (size_t i = 0; i < explosions.size();) {
        Explosion& e = explosions[i];
        e.pos += e.vel * dt;
        e.age += dt;
        if (e.age > 2.5) { explosions[i] = explosions.back(); explosions.pop_back(); } else ++i;
    }
    for (size_t i = 0; i < debris.size();) {
        Debris& d = debris[i];
        d.pos += d.vel * dt;
        d.life -= dt;
        if (d.life <= 0) { debris[i] = debris.back(); debris.pop_back(); } else ++i;
    }
    time += dt;
    updateSun();
}

} // namespace sj
