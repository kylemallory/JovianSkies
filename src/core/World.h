#pragma once
// The simulated world: an Io-centred, non-rotating frame.
// Gravity: Io point mass + Jupiter's tidal acceleration (Jupiter circles Io once per Io orbit).
// The other Galilean moons are not modelled yet.
//
// Multiplayer model: every client simulates its own ship. The host ("authority") referees:
// it owns health, kills, respawns and the practice drone, and records GameEvents that the
// network layer replicates.
//
// Damage is reported by BOTH sides: the shooter reports hits its projectiles land (its
// projectiles are "live"), and the victim independently hit-tests incoming projectiles against
// its own ship and reports damage taken. The host applies damage on the shooter's report and
// reconciles the two streams, logging unconfirmed claims and unclaimed damage per player.

#include "core/Ship.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace sj {

inline constexpr int kTargetId = -1;      // victim id for the practice drone
inline constexpr int kEnvironmentId = -2; // shooter id for impacts with Io
inline constexpr double kTargetHealth = 100, kShipHealth = 100;
inline constexpr double kBoltDamage = 4, kSlugDamage = 34;
inline constexpr double kRespawnDelay = 4, kShipRespawnDelay = 5;
inline constexpr double kImpactLife = 0.9;
inline constexpr double kReconcileWindow = 2.0;   // s to match shooter and victim reports
// Other players see us this far in the past (interpolation delay plus a typical LAN delay), so the
// victim side also tests incoming shots against where it was then.
inline constexpr double kShooterViewLag = 0.12;

enum class Weapon : unsigned char { Plasma = 0, Slug = 1, Impact = 2 };

struct Bolt {
    Vec3 pos, vel;
    double life;
    int owner;
    Weapon kind;
    bool live;           // our own projectile: registers hits we inflict
    bool nearMissed = false;
    Vec3 origin, originVel;   // muzzle position and shooter velocity at firing (for drawing)
    double age = 0;
    unsigned seq = 0;         // shot number, unique per owner
};

// A projectile as replicated over the network: everyone simulates the same shot exactly.
struct ShotEvent { int owner; unsigned seq; Weapon kind; double time; Vec3 origin, vel, originVel; };

// The practice target is an unpiloted Metis: pos is its pod (body origin), q its attitude.
struct Target {
    Vec3 pos, vel;
    Quat q;
    Vec3 w;
    double health = kTargetHealth;
    bool alive = true;
    double respawnIn = 0;
    double flash = 0;
};

struct PlayerStatus {
    double health = kShipHealth;
    bool alive = true;
    double respawnIn = 0;
    int kills = 0, deaths = 0;
};

// What other clients need to draw a ship and reproduce its shots.
struct ShipVisual {
    bool burning = false, firing = false, coilAligning = false;
    float throttle = 0, radExt = 1, exhaustVel = 50e3f, convergeRange = 1500;
    std::array<unsigned char, 20> rcs{};   // RCS nozzle levels, 0..255
};

struct RemoteShip {
    int id = 0;
    std::string name;
    Vec3 pos, vel;        // pod centre (body origin), world
    Quat q, qPod;
    ShipVisual vis;
    PlayerStatus st;
};

// A damage report. fromVictim distinguishes "I hit X" (shooter) from "X hit me" (victim).
// shot identifies the projectile (with shooter), so both sides' reports match exactly.
struct HitReport { int shooter, victim; Weapon kind; Vec3 point, dir; bool fromVictim = false; unsigned shot = 0; };

enum class EventType : unsigned char { Hit = 0, Kill = 1 };
struct GameEvent { unsigned id; EventType type; int shooter, victim; Weapon kind; Vec3 point, dir; };

// Per-player damage-report integrity, kept by the host.
struct Integrity { int claims = 0, confirmed = 0, unconfirmed = 0, victimReports = 0, unclaimed = 0; };

struct Debris { Vec3 pos, vel; double life, maxLife; };
struct Impact { Vec3 pos, vel, dir; double age; Weapon kind; };
struct Explosion { Vec3 pos, vel; double age; };
// The fading glow a projectile leaves from its muzzle to where it ended up (outlives the bolt).
struct Tracer { Vec3 origin, originVel, head; double age; Weapon kind; };
inline constexpr double kPlasmaTrailLife = 0.3, kSlugTrailLife = 0.5;

enum class RefFrame { Target = 0, CircularOrbit = 1, IoCentered = 2 };

class World {
public:
    World();
    void reset();                              // fresh single-player world (keeps localId/authority)
    void step(double dt, const Controls& c, const Vec3& convergeHint = {});

    Vec3 jupiterPos() const;
    Vec3 gravity(const Vec3& p) const;
    double ioRotation() const;
    double jupiterRotation() const;
    Vec3 relativeVelocity(RefFrame f) const;   // RefFrame::Target uses the focused target
    void integratePoint(Vec3& p, Vec3& v, double dt) const;

    // Authority: take a report from any source (local or network).
    void receiveReport(const HitReport& h);
    // Another player's projectile (from the network): simulated exactly, advanced to the present.
    void addRemoteShot(const ShotEvent& e);
    static double plasmaBloom(double age);   // m: proximity radius of an expanding plasmoid
    void spawnTarget();
    // Scuttle the ship and respawn (counts as a death, no kill credit). The only way out when dry.
    void eject();
    // Place the local ship near the action (other players / the drone) and restore it.
    void spawnLocal();
    // Visual-only: an explosion with debris (also used for replicated deaths).
    void explode(const Vec3& pos, const Vec3& vel);

    RemoteShip* remote(int id);
    const RemoteShip* remote(int id) const;
    Vec3 focusPos() const;
    Vec3 focusVel() const;
    bool focusAlive() const;
    bool hostileAlive(int id) const;
    ShipVisual localVisual(double convergeRange) const;

    // State
    double time = 0;
    int localId = 0;
    bool authority = true;
    bool tides = true;
    double targetStartRange = 3000;
    std::string localName = "Pilot";
    Ship ship;
    PlayerStatus self;
    Target target;
    std::vector<RemoteShip> remotes;
    int focusId = kTargetId;                   // what "TARGET" means for HUD and velocity frame

    std::vector<Bolt> bolts;
    std::vector<Debris> debris;
    std::vector<Impact> impacts;
    std::vector<Explosion> explosions;
    std::vector<Tracer> tracers;
    std::vector<HitReport> outReports;         // guest: reports for the host (net layer drains)
    std::vector<ShotEvent> outShots;           // our projectiles fired since the net layer last drained
    unsigned nextShotSeq = 1;
    std::vector<GameEvent> events;             // replicated log (host appends; guests mirror)
    unsigned nextEventId = 1;
    std::map<int, Integrity> integrity;        // host: per-player report reconciliation
    std::vector<std::string> integrityLog;     // host: human-readable discrepancies (app drains)

    // Counters for sound / alerts
    int shotsFired = 0, slugsFired = 0, hits = 0, nearMisses = 0, spawns = 0;
    Vec3 sunDir;

private:
    struct Claim { HitReport h; double t; bool matched; };
    std::vector<Claim> claims_;
    std::map<int, std::vector<unsigned>> seenShots_;
    std::vector<std::pair<Shot, Weapon>> newShots;
    struct PoseSample { double t; Vec3 pos; Quat q; };
    std::vector<PoseSample> poseHistory_;   // our own recent poses (for lag-tolerant victim checks)
    bool pastPose(double t, Vec3& pos, Quat& q) const;
    unsigned rng_ = 12345;
    double rand01();
    Vec3 randDir();
    bool hitsShip(const Vec3& p0, const Vec3& p1, const Vec3& centre, const Quat& q, double inflate, Vec3& hit) const;
    void applyHit(const HitReport& h);
    void report(const HitReport& h);           // route a locally detected report
    void addEvent(EventType t, const HitReport& h);
    void creditKill(int shooter);
    void expireClaims();
    std::string nameOf(int id) const;
    Vec3 actionCentre(bool includeSelf, Vec3* vel) const;
};

} // namespace sj
