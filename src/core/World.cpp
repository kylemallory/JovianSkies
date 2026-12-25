#include "core/World.h"

#include "core/Constants.h"

namespace sj {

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
    events.clear();
    claims_.clear();
    nextEventId = 1;
    remotes.clear();
    focusId = kTargetId;
    sunDir = normalized({-0.694, 0.568, 0.442});
    self = PlayerStatus{};
    // Ship: 300 km circular polar orbit, starting over Io's north pole, heading +Z.
    const double r = env::kRIo + 300e3;
    const double v = std::sqrt(env::kMuIo / r);
    ship.reset({0, r, 0}, {0, 0, v}, Quat{});
    // Target: ahead on a slightly different orbit (2 m/s radial) so it drifts.
    const double a = targetStartRange / r;
    target.pos = {0, r * std::cos(a), r * std::sin(a)};
    target.vel = Vec3{0, -v * std::sin(a), v * std::cos(a)} + normalized(target.pos) * 2.0;
    target.q = Quat::fromAxisAngle({0, 1, 0}, 2.6) * Quat::fromAxisAngle({1, 0, 0}, 1.1);
    target.w = {0.01, 0.03, -0.015};
    target.health = kTargetHealth;
    target.alive = true;
    target.flash = 0;
    shotsFired = slugsFired = hits = nearMisses = 0;
    ++spawns;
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

std::string World::nameOf(int id) const {
    if (id == localId) return localName;
    if (id == kTargetId) return "drone";
    if (id == kEnvironmentId) return "Io";
    const RemoteShip* r = remote(id);
    return r ? r->name : "player " + std::to_string(id);
}

bool World::hostileAlive(int id) const {
    if (id == kTargetId) return target.alive;
    const RemoteShip* r = remote(id);
    return r && r->st.alive;
}
Vec3 World::focusPos() const { const RemoteShip* r = remote(focusId); return r ? r->pos : target.pos; }
Vec3 World::focusVel() const { const RemoteShip* r = remote(focusId); return r ? r->vel : target.vel; }
bool World::focusAlive() const { return hostileAlive(focusId); }

ShipVisual World::localVisual(double convergeRange) const {
    ShipVisual v;
    v.burning = ship.tel.burning;
    v.firing = ship.tel.firing && self.alive;
    v.coilAligning = ship.tel.coilAligning;
    v.throttle = float(ship.tel.throttle);
    v.radExt = float(ship.radExt);
    v.exhaustVel = float(ship.exhaustVel);
    v.convergeRange = float(convergeRange);
    for (size_t i = 0; i < v.rcs.size() && i < ship.tel.rcsLevel.size(); ++i)
        v.rcs[i] = static_cast<unsigned char>(std::clamp(ship.tel.rcsLevel[i], 0.0, 1.0) * 255);
    return v;
}

Vec3 World::actionCentre(bool includeSelf, Vec3* vel) const {
    Vec3 p{}, v{};
    int n = 0;
    for (const RemoteShip& r : remotes) if (r.st.alive) { p += r.pos; v += r.vel; ++n; }
    if (includeSelf && self.alive) { p += ship.pos; v += ship.vel; ++n; }
    if (n == 0) { if (vel) *vel = ship.vel; return ship.pos; }
    if (vel) *vel = v / n;
    return p / n;
}

void World::spawnTarget() {
    Vec3 cv;
    const Vec3 c = actionCentre(true, &cv);
    Vec3 p = c + randDir() * 3000.0;
    for (int i = 0; i < 32 && norm(p) < env::kRIo + 60e3; ++i) p = c + randDir() * (2500 + 2500 * rand01());
    if (norm(p) < env::kRIo + 60e3) p = normalized(p, {0, 1, 0}) * (env::kRIo + 300e3);   // never inside Io
    target.pos = p;
    target.vel = cv + randDir() * (5 + 30 * rand01());
    target.q = Quat::fromAxisAngle(randDir(), rand01() * 2 * kPi);
    target.w = randDir() * (0.01 + 0.04 * rand01());
    target.health = kTargetHealth;
    target.alive = true;
    target.flash = 0;
}

void World::spawnLocal() {
    // "Dropped into the outskirts of the battle": 3-4.5 km from the other players.
    bool others = false;
    for (const RemoteShip& r : remotes) others |= r.st.alive;
    Vec3 pos, vel;
    if (others) {
        Vec3 cv;
        const Vec3 c = actionCentre(false, &cv);
        pos = c + randDir() * 3500.0;
        for (int i = 0; i < 32 && norm(pos) < env::kRIo + 100e3; ++i) pos = c + randDir() * (3000 + 1500 * rand01());
        if (norm(pos) < env::kRIo + 100e3) {   // degenerate centre: fall back to a safe orbit
            pos = normalized(pos, {0, 1, 0}) * (env::kRIo + 300e3);
            vel = normalized(cross(pos, Vec3{1, 0, 0}), {0, 0, 1}) * std::sqrt(env::kMuIo / norm(pos));
        } else {
            vel = cv + randDir() * 3.0;
        }
    } else {
        const double r = env::kRIo + 300e3;
        pos = {0, r, 0};
        vel = {0, 0, std::sqrt(env::kMuIo / r)};
    }
    const Vec3 look = others ? normalized(actionCentre(false, nullptr) - pos) : normalized(vel);
    Vec3 up = normalized(pos);
    if (std::fabs(dot(up, look)) > 0.99) up = {1, 0, 0};
    const Vec3 X = normalized(cross(up, look));
    ship.reset(pos, vel, Quat::fromBasis(X, cross(look, X), look));
    self.health = kShipHealth;
    self.alive = true;
    self.respawnIn = 0;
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

Vec3 World::jupiterPos() const {
    const double ph = kPi / 2 + 2 * kPi * time / env::kIoPeriod;
    return {env::kIoOrbitRadius * std::cos(ph), 0, env::kIoOrbitRadius * std::sin(ph)};
}

Vec3 World::gravity(const Vec3& p) const {
    const double r = norm(p);
    Vec3 g = p * (-env::kMuIo / (r * r * r));
    if (!tides) return g;
    const Vec3 rJ = jupiterPos();
    const Vec3 d = rJ - p;
    const double dn = norm(d), rn = norm(rJ);
    g += d * (env::kMuJupiter / (dn * dn * dn)) - rJ * (env::kMuJupiter / (rn * rn * rn));   // tidal term
    return g;
}

double World::ioRotation() const { return 2 * kPi * time / env::kIoPeriod; }
double World::jupiterRotation() const { return 2 * kPi * time / env::kJupiterDay; }

Vec3 World::relativeVelocity(RefFrame f) const {
    switch (f) {
    case RefFrame::Target: return ship.vel - focusVel();
    case RefFrame::CircularOrbit: {
        const Vec3 r = ship.pos;
        const Vec3 h = cross(r, ship.vel);
        const Vec3 along = normalized(cross(h, r));
        return ship.vel - along * std::sqrt(env::kMuIo / norm(r));
    }
    case RefFrame::IoCentered: break;
    }
    return ship.vel;
}

void World::integratePoint(Vec3& p, Vec3& v, double dt) const {
    v += gravity(p) * (0.5 * dt);
    p += v * dt;
    v += gravity(p) * (0.5 * dt);
}

// Plasmoids expand as they fly: a near miss within this radius of the hull still counts.
double World::plasmaBloom(double age) { return std::min(2.5, 0.3 + 0.5 * metis::kBoltSpeed * age / 1000.0); }

// Segment against a Metis hull (pod and gimbal rings count as solid), sampled every 0.2 m inside
// its bounding sphere. `inflate` grows the hull by that radius (plasma bloom).
bool World::hitsShip(const Vec3& p0, const Vec3& p1, const Vec3& centre, const Quat& q, double inflate, Vec3& hit) const {
    const double kBound = 10.5 + inflate;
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
        bool in = norm(local) < metis::kRingOuter + 0.1 + inflate || metis::pointInHull(local, 1.0);
        if (!in && inflate > 0) {
            const Vec3 offs[6] = {{inflate, 0, 0}, {-inflate, 0, 0}, {0, inflate, 0}, {0, -inflate, 0}, {0, 0, inflate}, {0, 0, -inflate}};
            for (const Vec3& o : offs) if (metis::pointInHull(local + o, 1.0)) { in = true; break; }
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
    auto& seen = seenShots_[e.owner];
    for (unsigned s : seen) if (s == e.seq) return;   // duplicate (shots are sent twice)
    seen.push_back(e.seq);
    if (seen.size() > 128) seen.erase(seen.begin(), seen.begin() + 64);
    const double life0 = e.kind == Weapon::Slug ? metis::kSlugLife : metis::kBoltLife;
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
// (immediate feedback); discrepancies are counted and logged for review.
void World::receiveReport(const HitReport& h) {
    const bool checkable = h.victim != kTargetId && h.shooter != kEnvironmentId && h.kind != Weapon::Impact;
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
    const double dmg = h.kind == Weapon::Plasma ? kBoltDamage : h.kind == Weapon::Slug ? kSlugDamage : 1e9;
    if (h.victim == kTargetId) {
        if (!target.alive) return;
        addEvent(EventType::Hit, h);
        target.flash = 0.35;
        target.health -= dmg;
        if (target.health <= 0) {
            target.alive = false;
            target.respawnIn = kRespawnDelay;
            if (h.shooter != h.victim) creditKill(h.shooter);   // no credit for ejecting
            explode(target.pos, target.vel);
            addEvent(EventType::Kill, h);
        }
    } else if (h.victim == localId) {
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
        addEvent(EventType::Hit, h);
        r->st.health -= dmg;
        if (r->st.health <= 0) {
            r->st.health = 0;
            r->st.alive = false;
            r->st.respawnIn = kShipRespawnDelay;
            ++r->st.deaths;
            if (h.shooter != h.victim) creditKill(h.shooter);   // no credit for ejecting
            explode(r->pos, r->vel);
            addEvent(EventType::Kill, h);
        }
    }
}

void World::step(double dt, const Controls& c, const Vec3&) {
    // --- Own ship --------------------------------------------------------------------------------
    if (self.alive) {
        ship.step(dt, c, [this](const Vec3& p) { return gravity(p); });
        // New shots leave the muzzle at the end of this step: they join the projectile list after it
        // has been advanced (otherwise they would start one step, ~7 m at orbital speed, ahead of the gun).
        newShots.clear();
        for (const Shot& s : ship.shots) { newShots.push_back({s, Weapon::Plasma}); ++shotsFired; }
        for (const Shot& s : ship.slugs) { newShots.push_back({s, Weapon::Slug}); ++slugsFired; }
        if (norm(ship.pos) < env::kRIo) {   // hit Io
            report({kEnvironmentId, localId, Weapon::Impact, ship.pos, normalized(ship.vel), true});
            if (!authority) { self.alive = false; explode(ship.bodyOrigin(), {}); }   // the host confirms
        }
    } else if (authority) {
        self.respawnIn -= dt;
        if (self.respawnIn <= 0) spawnLocal();
    }

    // --- Host: drone and respawn timers ----------------------------------------------------------
    if (authority) {
        integratePoint(target.pos, target.vel, dt);
        target.q = (Quat::fromRotationVector(target.w * dt) * target.q).normalized();
        if (!target.alive) {
            target.respawnIn -= dt;
            if (target.respawnIn <= 0) spawnTarget();
        }
        for (RemoteShip& r : remotes)
            if (!r.st.alive) {
                r.st.respawnIn -= dt;
                if (r.st.respawnIn <= 0) { r.st.alive = true; r.st.health = kShipHealth; }
            }
        expireClaims();
    }
    target.flash = std::max(0.0, target.flash - dt);

    // Trails age before this step's finished projectiles add new ones.
    for (size_t i = 0; i < tracers.size();) {
        Tracer& t = tracers[i];
        t.age += dt;
        t.head += t.originVel * dt;   // stays put in the shooter's frame while it fades
        if (t.age > (t.kind == Weapon::Slug ? kSlugTrailLife : kPlasmaTrailLife)) { tracers[i] = tracers.back(); tracers.pop_back(); } else ++i;
    }

    // --- Projectiles -----------------------------------------------------------------------------
    const Vec3 myPos = ship.bodyOrigin();
    if (self.alive) {
        poseHistory_.push_back({time, myPos, ship.q});
        while (!poseHistory_.empty() && poseHistory_.front().t < time - 1.0) poseHistory_.erase(poseHistory_.begin());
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
        Vec3 hit;
        if (b.live) {
            // Hits we inflict
            HitReport h{localId, 0, b.kind, {}, {}, false, b.seq};
            bool any = false;
            if (target.alive && hitsShip(p0, b.pos, target.pos, target.q, inflate, hit)) { h.victim = kTargetId; any = true; }
            else for (const RemoteShip& r : remotes)
                if (r.st.alive && hitsShip(p0, b.pos, r.pos, r.q, inflate, hit)) { h.victim = r.id; any = true; break; }
            if (any) {
                const Vec3 vv = h.victim == kTargetId ? target.vel : remote(h.victim)->vel;
                h.point = hit;
                h.dir = normalized(b.vel - vv);
                impacts.push_back({hit, vv, h.dir, 0.0, b.kind});   // the shooter sees it at once
                ++hits;
                b.life = 0;
                report(h);
            }
        } else if (b.owner != localId && self.alive) {
            // Damage we take, from another player's projectile (reported independently)
            // Test where we are and where the shooter was seeing us (it hit what it saw).
            bool hitMe = hitsShip(p0, b.pos, myPos, ship.q, inflate, hit);
            if (!hitMe && haveLag) {
                const Vec3 shift = myPos - lagPos;   // carry the past pose along to the present
                hitMe = hitsShip(p0, b.pos, lagPos, lagQ, inflate, hit);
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
            if (b.age < trail) tracers.push_back({b.origin, b.originVel, b.pos, b.age, b.kind});
            bolts[i] = bolts.back(); bolts.pop_back();
        } else ++i;
    }

    // --- Our new shots (fired at the end of this step, at time + dt) -----------------------------------
    for (const auto& [s, kind] : newShots) {
        const unsigned seq = nextShotSeq++;
        bolts.push_back({s.pos, s.vel, kind == Weapon::Slug ? metis::kSlugLife : metis::kBoltLife, localId, kind, true, false,
                         s.pos, ship.vel, 0.0, seq});
        outShots.push_back({localId, seq, kind, time + dt, s.pos, s.vel, ship.vel});
        if (outShots.size() > 256) outShots.erase(outShots.begin(), outShots.begin() + 128);
    }
    newShots.clear();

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
}

} // namespace sj
