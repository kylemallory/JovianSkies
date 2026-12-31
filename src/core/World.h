#pragma once
// The simulated world: an Io-centred, non-rotating frame.
// Gravity: Io point mass + Jupiter's tidal acceleration (Jupiter circles Io once per Io orbit).
// The other Galilean moons are not modelled yet.
//
// Multiplayer model: every client simulates its own ship. The host ("authority") referees:
// it owns health, kills and respawns, flies the AI drones, and records GameEvents that the
// network layer replicates. Drones are ordinary ships to everyone else: the host mirrors them
// into `remotes` and they travel in snapshots like players.
//
// Damage is reported by BOTH sides: the shooter reports hits its projectiles land (its
// projectiles are "live"), and the victim independently hit-tests incoming projectiles against
// its own ship and reports damage taken. The host applies damage on the shooter's report and
// reconciles the two streams between human players, logging unconfirmed claims and unclaimed damage.
//
// Factions: pilots of the same faction are allies (friendly fire does no damage). Drones are
// their own hostile faction.

#include "core/Bodies.h"
#include "core/Ephemeris.h"
#include "core/FuelLink.h"
#include "core/Ship.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace sj {

inline constexpr int kNoTarget = -999;
inline constexpr int kEnvironmentId = -2;   // shooter id for impacts with Io
inline constexpr int kJupiterId = -3;       // shooter id for falling into Jupiter's atmosphere
inline bool isEnvironment(int id) { return bodyOfShooter(id) >= 0; }   // any body (core/Bodies.h)
inline constexpr int kDroneIdBase = 1000;    // drone ids start here (assigned by the host)
inline bool isDroneId(int id) { return id >= kDroneIdBase; }
inline constexpr int kTankerIdBase = 900;    // drone tankers (host): 900..999
inline bool isTankerId(int id) { return id >= kTankerIdBase && id < kDroneIdBase; }

// Neutral: the drone tanker, for no faction. Nobody's hostile to it, it can't be hurt in 2a, and drones leave it alone.
inline constexpr int kFactionCount = 4, kDroneFaction = 4, kNeutralFaction = 5;
inline const char* factionName(int f) {
    static const char* names[] = {"Io", "Europa", "Ganymede", "Callisto", "Drones", "Neutral"};
    return f >= 0 && f <= kNeutralFaction ? names[f] : "?";
}

inline constexpr double kShipHealth = 100;
inline constexpr double kBoltDamage = 4, kSlugDamage = 34;
inline constexpr double kShipRespawnDelay = 5;
// Drone waves: 1, 2, 3 drones of level 1, then 1, 2, 3 of level 2, ... A wave starts kWaveDelay after
// the previous one is wiped out. Each wave holds a "drone zone": a free-falling point near the pilots.
// Drones arrive from kDroneSpawnDist out, loiter in the zone, and engage pilots who enter it (or come
// close, or shoot them). Pilots respawn at least kSpawnClear from the zone and every hostile.
inline constexpr double kWaveDelay = 6, kFirstWaveDelay = 3;
inline constexpr double kZoneOffset = 5000, kZoneRadius = 4000, kDefendRadius = 3500;
inline constexpr double kDroneSpawnDist = 12000, kSpawnClear = 10000, kSpawnProtect = 3, kAggroTime = 10;
inline int waveLevel(int wave) { return wave / 3 + 1; }
inline int waveSize(int wave) { return wave % 3 + 1; }
inline constexpr double kImpactLife = 0.9;
inline constexpr double kReconcileWindow = 2.0;   // s to match shooter and victim reports
// Other players see us this far in the past (interpolation delay plus a typical LAN delay), so the
// victim side also tests incoming shots against where it was then. Other players' projectiles are
// drawn with the same delay so they leave the (delayed) ship they came from.
inline constexpr double kShooterViewLag = 0.12;

enum class Weapon : unsigned char { Plasma = 0, Slug = 1, Impact = 2 };

struct Bolt {
    Vec3 pos, vel;
    double life;
    int owner;
    Weapon kind;
    bool live;           // simulated here as the shooter: registers hits it inflicts
    bool nearMissed = false;
    Vec3 origin, originVel;   // muzzle position and shooter velocity at firing (for drawing)
    double age = 0;
    unsigned seq = 0;         // shot number, unique per owner
};

// A projectile as replicated over the network: everyone simulates the same shot exactly.
struct ShotEvent { int owner; unsigned seq; Weapon kind; double time; Vec3 origin, vel, originVel; };

struct PlayerStatus {
    double health = kShipHealth;
    bool alive = true;
    double respawnIn = 0;
    int kills = 0, deaths = 0;
    double spawnedAt = -100;   // host: drones leave freshly spawned pilots alone for kSpawnProtect
};

// What other clients need to draw a ship and reproduce its shots.
struct ShipVisual {
    bool burning = false, firing = false, coilAligning = false;
    float throttle = 0, radExt = 1, exhaustVel = 50e3f, convergeRange = 1500;
    std::array<unsigned char, 20> rcs{};   // RCS nozzle levels, 0..255
    float boom = 0;                        // a tanker's refuelling boom: 0 stowed, 1 lowered and extended
    bool boomOn = false;                   // a pilot's resupply boom, posed by boomCh (else a tanker's by boom)
    std::array<float, kBoomChannels> boomCh{};
    bool wantsResupply = false;            // its pilot has the boom out (or, with a probe, asked for a line): suppliers present theirs
    // A pilot's boom as its own client sees it (exchange: both sides agree on the lock) and what it has agreed to give
    unsigned char boomPhase = 0;           // BoomState::Phase: 0 free, 1 capture, 2 locked, 3 recover
    int boomPartner = -1;                  // who it is captured or locked with
    int giveTo = -1;                       // who it has agreed to give to (-1: nobody)
    float giveWater = 0, giveO2 = 0;       // kg it will still give them
    int giveRounds = 0;
};

struct RemoteShip {
    int id = 0;
    std::string name;
    Vec3 pos, vel;        // pod centre (body origin), world
    Quat q, qPod;
    ShipVisual vis;
    PlayerStatus st;
    int faction = 0;
    bool drone = false;
    const ShipSpec* spec = &defaultShipSpec();   // its hull, as agreed over the network (Net.cpp: id + fingerprint)
    std::string hullWarned;                      // a hull we lack that we've already told the player about
    double at = -1;                              // the game time pos refers to (a guest's mirrors; -1: now)
    double cargo = 0;                            // a supplier's water to give, kg, and rounds (tankers; from the host)
    int rounds = 0;
    int focus = kNoTarget;                       // a guest pilot's target, as it reports it (host: suppliers present their booms)
};

// AI pilot state for one drone (host only).
enum class DroneMode : unsigned char { Transit, Loiter, Engage };
struct DroneAI {
    DroneMode mode = DroneMode::Transit;
    int target = kNoTarget;
    int aggroId = kNoTarget;     // who last shot us (chased for kAggroTime)
    double aggroUntil = 0;
    double retarget = 0, burst = 0, pause = 0, evade = 0, retreat = 0, coilCD = 4, noiseT = 0;
    Vec3 jink, noise, noiseGoal;
    double lastHealth = kShipHealth;
    int coilTrigger = 0;
    bool retreated = false;
};
struct Drone { int id; int level; Ship ship; DroneAI ai; double burn = 0; };

// A drone tanker (host): a Carme that trails the fight and gives water and coilgun rounds (design note "Refuelling 2a").
inline constexpr int kTankerRounds = 40;            // coilgun rounds carried to give
inline constexpr double kTankerHoldRange = 1000;    // m: a pilot this close and it holds still with its boom down
inline constexpr double kTankerStandoff = 12500;    // m beyond the drone zone's edge, on the pilots' side (user: 10-15 km)
// The depot is kept in the same list: a station that never moves under its own power, its 50 m hose always ready.
inline constexpr int kDepotRounds = 200;
inline constexpr double kDepotOut = 11000;          // m from the first zone on the pilots' side (near where they respawn)
struct Tanker {
    int id; Ship ship; int rounds = kTankerRounds;
    SupplierBoom boom;          // stowed until a pilot inside kPresentRange targets it (or is coupled to it)
    double burn = 0; bool depot = false;
    Quat hold; bool holding = false;   // the attitude it holds still at for a pilot (taken when it starts holding)
    double deployed() const;    // 0 stowed .. 1 presented
};

// Jupiter's atmosphere acting on a ship this step (telemetry for the HUD and the ship bus).
struct Atmosphere {
    bool inside = false;      // within the modelled atmosphere (below ~1,500 km)
    double altitude = 0;      // above the 1-bar cloud tops, m
    double density = 0;       // kg/m^3
    double speed = 0;         // relative to the rotating atmosphere, m/s
    double heatW = 0;         // entry heating into the heat sink
    double dragG = 0;         // deceleration, in g
    double burn = 0;          // 0..1: hull burned through once the heat sink is full (1 = destroyed)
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
struct Tracer { Vec3 origin, originVel, head; double age; Weapon kind; int owner; double deathAge; };
inline constexpr double kPlasmaTrailLife = 0.3, kSlugTrailLife = 0.5;

enum class RefFrame { Target = 0, CircularOrbit = 1, IoCentered = 2, NavBody = 3 };   // IoCentered: the dominant body

class World {
public:
    World();
    void reset();                              // fresh single-player world (keeps localId/authority/faction)
    void step(double dt, const Controls& c, const Vec3& convergeHint = {});

    // Sun, Jupiter and Io follow the ephemeris (core/Ephemeris.h) from epochJD + time.
    double jd() const { return epochJD + time / 86400.0; }
    double moonDays() const { return (epochJD - ephem::kMoonEpochJD) + time / 86400.0; }   // precise (see Ephemeris.h)
    Vec3 jupiterPos() const { return bodyPos(kJupiter); }   // Jupiter's centre, Io-centred world frame
    bool insideJupiter(const Vec3& p) const;   // below Jupiter's 1-bar cloud tops (an oblate spheroid, axis +Y)
    // Jupiter and the Galilean moons (core/Bodies.h), in the Io-centred world frame, now.
    Vec3 bodyPos(int b) const { return bodyPosAt(b, time); }
    Vec3 bodyVel(int b) const { return bodyVelAt(b, time); }
    Vec3 bodyPosAt(int b, double t) const;     // at game time t, s (for prediction and planning)
    Vec3 bodyVelAt(int b, double t) const;
    double bodyRotation(int b) const;          // spin about +Y; moons are tidally locked (longitude 0 faces Jupiter)
    int insideBody(const Vec3& p) const;       // the body p is inside (below its terrain), or -1
    Vec3 toBodyFrame(int b, const Vec3& worldDir) const;   // a direction in the moon's rotating, body-fixed frame
    double groundRadius(int b, const Vec3& p) const;       // distance from the body's centre to its ground below p, m
    double heightAboveGround(const Vec3& p) const;         // above the dominant body's terrain (Jupiter: its cloud tops)
    bool coastFast = false;                    // time warp: settled, coasting ships skip the thruster solver (Ship::coast)
    int navBody = -1;                          // navigation target (core/Bodies.h): the NavBody reference frame
    uint32_t terrainSeed = 0x10C0FFEEu;        // procedural terrain (core/Terrain.h); the host sends it to guests
    int dominantBody(const Vec3& p) const;     // the moon whose sphere of influence holds p, else Jupiter
    struct OrbitInfo { int body = kIo; double altitude = 0, speed = 0, periAlt = 0, apoAlt = 0, ecc = 0; bool escaping = false; };
    OrbitInfo orbitAbout(const Vec3& p, const Vec3& v) const;   // two-body orbit about the dominant body
    Vec3 gravity(const Vec3& p) const;
    Vec3 gravityAt(const Vec3& p, double t, int skipBody = -1) const;   // in Io's frame at game time t (optionally without one body's pull)
    double ioRotation() const { return bodyRotation(kIo); }
    double jupiterRotation() const { return bodyRotation(kJupiter); }
    Vec3 relativeVelocity(RefFrame f) const;   // RefFrame::Target uses the focused target
    void integratePoint(Vec3& p, Vec3& v, double dt) const;

    // Authority: take a report from any source (local or network).
    void receiveReport(const HitReport& h);
    // Another player's projectile (from the network): simulated exactly, advanced to the present.
    void addRemoteShot(const ShotEvent& e);
    static double plasmaBloom(double age);   // m: proximity radius of an expanding plasmoid
    // Scuttle the ship and respawn (counts as a death, no kill credit). The only way out when dry.
    void eject();
    // Place the local ship near the action and restore it.
    void spawnLocal();
    unsigned lives = 0;   // spawnLocal calls: sent with our state, so the host knows a respawn moved us (Conformance)
    // Host: place the next wave's zone and launch its drones.
    void startWave();
    // Host: one drone of the current level at pos, moving at vel, nose toward look. Returns its id. (Waves use it;
    // so does staging a fight for screenshots and tests.)
    int addDrone(const Vec3& pos, const Vec3& vel, const Vec3& look);
    // Host: a drone tanker of hull tankerHull at pos (nose toward look). Returns its id, or -1 without a hull.
    int addTanker(const Vec3& pos, const Vec3& vel, const Vec3& look, bool depot = false);
    // Testing and staging: a tanker (or depot) placed so its presented coupling faces our boom's, out, d metres ahead of it,
    // turned rollDeg off a petal match, moving with us. Needs a boom. Returns its id, or -1.
    int addTankerAtCoupling(double d, bool depot, double rollDeg, double tiltDeg = 0);   // tilt: about our coupling's X
    // Refuelling (receiver side, our ship): the refuel key. Asks for a link to the nearest supplier, or ends ours.
    // Returns what happened, for a toast: "linking", "released", or why it can't ("no supplier in range", ...).
    std::string refuelToggle();
    // Resupply ("resupply" command): ask the nearest supplier for a line carrying what's asked (on a line already: change
    // the request, counting from now), and let it go. Return "linking", "updated", "released", or why not.
    std::string resupplyRequest(const SupplyRequest& want);
    std::string resupplyRelease();
    // The resupply boom (design note "Refuelling 2b"), on hulls that carry one: extend it (straight ahead), retract it (let
    // go and stow). Hulls with a fixed probe ask for a line instead. Return "extending", "retracting", "linking", ...
    bool hasBoom() const { return ship.spec && ship.spec->boom.present(); }   // one kind of boom: it gives and takes
    std::string resupplyExtend();
    std::string resupplyRetract();
    BoomState boom;                            // our boom
    int fuelDoneEvents = 0;                    // a locked boom finished what was asked (it stays locked)
    int boomCaptures = 0;                      // the magnets took hold
    Vec3 portBody(int k) const;                // our port k, body frame (a boom's moves with it)
    BoomPartner boomPartner() const;           // the supplier coupling our boom would mate with (or is mated with)
    // Their coupling is behind ours (between our coupling and our ship), not mated: it fouls the boom or the cockpit. Critical.
    bool couplingTooClose() const;
    struct Supplier { int id = kNoTarget; int port = -1; double dist = 1e18; double stock = 0; int rounds = 0; };
    Supplier nearestSupplier() const;   // the nearest fuel supply port (tankers and the depot; later players' Carmes)
    // A supplier as we see it: the host flies it (tankers), a guest mirrors it (a neutral remote with a supply port)
    struct SupplierView {
        const ShipSpec* spec = nullptr;
        Vec3 origin, vel; Quat q;        // body origin, velocity, attitude (world)
        const Ship* ship = nullptr;      // the host's own simulation of it (gives port velocities with its spin)
        double boom = 0, cargo = 0;      // boom deployed 0..1; water to give, kg
        double age = 0;                  // s since a guest's mirror was last placed (carried on its velocity since)
        int rounds = 0;
        double o2 = 1e18;                // oxygen it can give, kg (tankers: untracked)
        bool player = false;             // another pilot (its boom is out when it says so, not when fully deployed)
        bool out = false;                // a pilot's boom is out
        int phase = 0, partnerOf = -1;   // a pilot's boom phase and partner, as it reports them
        bool giving = true;              // it gives to us: a pilot only once a deal is agreed (tankers always)
        BoomPose ch{};                   // its boom's pose (from boom, 0..1)
        Vec3 portBody(int k) const;      // port k, its body frame
        Vec3 portPos(int k) const;
        Vec3 portVel(int k) const;
        Quat portQ(int k) const;         // the port's frame, world (+Z out of the face)
        bool presented() const { return player ? out : boom >= 0.99; }
    };
    bool supplierView(int id, SupplierView& v) const;
    // Host: whether a supplier's boom is wanted out (a pilot inside kPresentRange has it targeted with their boom out, or
    // is coupled).
    bool supplierWanted(const Tanker& t, bool linked) const;
    bool wantsResupply() const;   // ours: the boom out (or a line asked for with a probe)
    // Host: where a supplier's boom face should go (its body frame, +Z its facing): pointing at a wanting receiver's coupling
    // within kTrackRange, or meeting a held one halfway. False: hold the out pose. linked: a guest is on its line.
    bool supplierTarget(Tanker& t, bool linked, Frame& target, double dt);
    // Host: a guest's fuel link, as its pilot reports it: the line's pull on that pilot (the supplier takes the
    // opposite until the next report) and what moved since the last one, taken from the supplier's stock
    void remoteFuel(int receiver, int supplier, int supplierPort, const Vec3& forceOnReceiver, double water, int rounds, double o2 = 0);
    // Our fuel link's two ends, world (the supplier's drogue and our probe), while it is linking or linked.
    bool fuelEnds(Vec3& drogue, Vec3& probe, Vec3* relVel = nullptr) const;   // relVel: the probe's velocity relative to the drogue
    bool tankerStation(Vec3& pos, Vec3& vel) const;   // where the drone tanker keeps station now (false: no zone to trail)
    // Visual-only: an explosion with debris (also used for replicated deaths).
    void explode(const Vec3& pos, const Vec3& vel);

    static double shotLife(Weapon kind, const ShipSpec& shooter);
    static double hitDamage(Weapon kind, const ShipSpec& shooter);
    const ShipSpec& specOf(int id) const;   // the hull of any pilot or drone (the default if unknown)
    RemoteShip* remote(int id);
    const RemoteShip* remote(int id) const;
    int factionOf(int id) const;
    bool hostile(int id) const;                // alive and of another faction than ours
    Vec3 focusPos() const;
    Vec3 focusVel() const;
    bool focusAlive() const;                   // the focus is a live hostile (a fight)
    bool targetable(int id) const;             // any live ship but ours: hostiles, friends, and neutrals (tankers, the depot)
    bool focusValid() const { return targetable(focusId); }
    bool focusNeutral() const;                 // the focus is a live neutral: a rendezvous, not a fight
    bool focusFriendly() const;                // the focus is a live ship of our faction
    // Choosing a target (the target.* commands). Kinds filter; All takes every targetable ship.
    enum class TargetKind { All, Hostile, Friendly, Neutral };
    bool isKind(int id, TargetKind k) const;
    std::vector<int> targetsByRange(TargetKind k) const;            // nearest first, from our pod
    int targetStep(TargetKind k, int current, int dir) const;       // next (+1) or previous (-1) by range, wrapping; kNoTarget if none
    int targetNearest(TargetKind k) const;
    int targetAlongSight(TargetKind k, const Vec3& from, const Vec3& dir) const;   // the least angle off the line, at any range
    // Flying to the focus: closure, the straight-line closest approach (good for the minutes of a rendezvous, before the
    // orbits pull the two apart), and for a supplier its nearest fuel supply port (the drogue) against our probe
    struct Rendezvous {
        bool valid = false;
        double range = 0, closing = 0, relSpeed = 0;   // m, m/s (+ closing), m/s
        double cpaTime = 0, cpaDist = 0;               // s from now (0 when opening), m
        bool supplier = false; int port = -1; double boom = 0;   // boom deployed 0..1 (the drogue is where it will be at 1)
        Vec3 drogue, drogueVel;                        // world: the port and its velocity
        double probeDist = 0, probeRel = 0;            // m from our probe to it, m/s between them
    };
    Rendezvous rendezvous() const;
    ShipVisual localVisual(double convergeRange) const;
    static ShipVisual visualOf(const Ship& s, bool alive, double convergeRange);

    // State
    double time = 0;
    int localId = 0;
    int localFaction = 0;
    bool authority = true;
    // A dedicated server: the host flies no ship of its own (never spawns, isn't sent, isn't a target); waves wait for a
    // pilot to join
    bool spectator = false;
    bool tides = true;
    double targetStartRange = 3000;            // first drone's distance ahead
    std::string localName = "Pilot";
    Ship ship;
    const ShipSpec* hull = nullptr;   // the hull to fly from the next spawn (nullptr: keep the current one)
    PlayerStatus self;
    std::vector<RemoteShip> remotes;           // other pilots and (mirrored) drones
    int focusId = kNoTarget;                   // what "TARGET" means for HUD and velocity frame

    // Refuelling (design note "Refuelling 2a")
    const ShipSpec* tankerHull = nullptr;      // the drone tanker's hull (the app sets the Carme); none: no tankers
    const ShipSpec* depotHull = nullptr;       // the fuel depot (the app sets "depot"); placed with the first wave
    std::vector<Tanker> tankers;               // host
    bool tankersEnabled = true;                // a tanker comes with each wave (if tankerHull is set)
    FuelLink fuel;                             // our ship's link, as receiver
    TetherSpec fuelLine;                       // its line (reach and rate from the supplier's port)
    SupplyRequest fuelWant;                    // what that link is asked to carry (caps on the link's totals)
    // Ship-to-ship exchange (design note "Ship-to-ship exchange"): resupply with another pilot, agreed first. An offer
    // (give) or an ask (request) goes to the partner, who acks or naks it; then the taker's side of the link flows as with a
    // tanker, and the giver's stock is debited by what the taker reports taking.
    struct DealMsg {
        enum class Kind : unsigned char { Offer = 0, Ask = 1, Ack = 2, Nak = 3, Cancel = 4 };
        Kind kind = Kind::Offer;
        int from = -1, to = -1;
        SupplyRequest items;             // Offer: what from gives; Ask: what from wants given (-1: everything)
    };
    struct PendingDeal { bool valid = false; DealMsg msg; double expires = 0; };
    PendingDeal dealIn, dealOut;               // an offer or ask waiting for our answer; ours, waiting for theirs
    std::vector<DealMsg> dealOutbox;           // to send to other pilots (the network relays them through the host)
    std::vector<DealMsg> dealNotices;          // every offer, ask and answer sent or received: for the log, toasts and the bus
    double fuelMismatchStretch = 0;            // m the couplings were apart when another pilot's boom stopped agreeing
    double fuelMismatch = 0;                   // s another pilot's boom hasn't said it is locked with ours (5 s while it is still capturing, else 0.5 s)
    SupplyRequest giveDeal{0, 0, 0};           // what we've agreed to give (0: nothing; -1: everything we have)
    int giveTo = kNoTarget;                    // to whom
    double givenWater = 0, givenO2 = 0;        // gone since the deal, as the taker reports it
    int givenRounds = 0;
    struct Debit { int giver = -1, taker = -1; double water = 0, o2 = 0; int rounds = 0; Vec3 force; };   // force: on the giver
    std::vector<Debit> debitOutbox;            // host: what a guest giver must take off its stock (merged by giver until sent)
    Vec3 givePull; double givePullUntil = 0;   // the line's pull on us as a giver (from the taker's reports)
    int exchangePartner() const;               // whom give and request go to: the coupled ship, else the target
    bool isPilot(int id) const;                // another player's ship (not a drone, a tanker or the depot)
    std::string resupplyGive(const SupplyRequest& items);   // offer the partner these; "offered", or why not
    std::string resupplyAnswer(bool yes);      // ack or nak what's waiting; "accepted", "refused", or "nothing to answer"
    void receiveDeal(const DealMsg& m);        // an offer, ask or answer from another pilot (or ours, echoed by a tanker)
    void receiveDebit(const Debit& d);         // the giver's side: what the taker took from us
    SupplyRequest giveLeft() const;            // what we will still give (never more than we have)
    SupplyRequest shortOf() const;             // what our tanks, pod and magazines can take (the resupply dialog's request)
    SupplyRequest holding() const;             // what we have to give: propellant, oxygen, rounds (the most an offer can be)
    int fuelEvents = 0;                        // counter: links made, for sound and the HUD (with fuel.ended for why one ended)
    Vec3 fuelForce;                            // the line's pull on us last step, N (a guest reports it to the host)
    struct RemotePull { int receiver, supplier, port; Vec3 force; double until; };   // force: on the supplier's port
    std::vector<RemotePull> remotePulls;       // host: guests' lines

    // Drones (host)
    std::vector<Drone> drones;
    bool dronesEnabled = true;
    bool dronesPassive = false;                // testing: drones fly straight and never shoot
    int wave = -1;                             // current wave (0-based); -1 before the first
    int droneLevel = 1, dronesDestroyed = 0, levelUps = 0, waveUps = 0;
    double waveSpawnIn = kFirstWaveDelay;
    bool zoneActive = false;
    Vec3 zonePos, zoneVel;                     // the current wave's drone zone (free fall)

    std::vector<Bolt> bolts;
    std::vector<Debris> debris;
    std::vector<Impact> impacts;
    std::vector<Explosion> explosions;
    std::vector<Tracer> tracers;
    std::vector<HitReport> outReports;         // guest: reports for the host (net layer drains)
    std::vector<ShotEvent> outShots;           // shots we (and, on the host, our drones) fired
    unsigned nextShotSeq = 1;
    std::vector<GameEvent> events;             // replicated log (host appends; guests mirror)
    unsigned nextEventId = 1;
    std::map<int, Integrity> integrity;        // host: per-player report reconciliation
    std::vector<std::string> integrityLog;     // host: human-readable discrepancies (app drains)

    // Counters for sound / alerts
    int shotsFired = 0, slugsFired = 0, hits = 0, nearMisses = 0, spawns = 0, friendlyHits = 0;
    Vec3 sunDir;                               // unit vector from Io toward the Sun (updated every step)
    Atmosphere atmosphere;                     // Jupiter's atmosphere on our ship, last step
    // Drag and entry heating from Jupiter's atmosphere on one ship; burn accumulates hull burn-through.
    Atmosphere applyAtmosphere(Ship& s, double& burn, double dt) const;
    double epochJD = 0;                        // Julian date at time 0 (ephem::kGameEpoch by default)
    size_t poseHistorySize() const { return poseHistory_.size(); }   // for tests

private:
    void updateSun();
    double shipBurn_ = 0;
    struct Claim { HitReport h; double t; bool matched; };
    struct PendingShot { Shot s; Weapon kind; int owner; Vec3 originVel; };
    std::vector<Claim> claims_;
    std::map<int, std::vector<unsigned>> seenShots_;
    std::vector<PendingShot> newShots_;
    struct PoseSample { double t; Vec3 pos; Quat q; };
    std::vector<PoseSample> poseHistory_;   // our own recent poses (for lag-tolerant victim checks)
    int nextDroneId_ = kDroneIdBase;
    int nextTankerId_ = kTankerIdBase;
    bool pastPose(double t, Vec3& pos, Quat& q) const;
    unsigned rng_ = 12345;
    double rand01();
    Vec3 randDir();
    bool hitsShip(const Vec3& p0, const Vec3& p1, const Vec3& centre, const Quat& q, const ShipSpec& sp, double inflate, Vec3& hit) const;
    void applyHit(const HitReport& h);
    void report(const HitReport& h);           // route a locally detected report
    void addEvent(EventType t, const HitReport& h);
    void creditKill(int shooter);
    void expireClaims();
    std::string nameOf(int id) const;
    Vec3 actionCentre(bool includeSelf, Vec3* vel, bool humansOnly) const;
    std::vector<Vec3> humanPositions() const;
    void stepDrones(double dt);
    void stepTankers(double dt);
    Controls tankerControls(const Tanker& t, bool hold) const;
    void stepFuel(double dt);
    void stepBoom(double dt);                  // our link: before the ships step, so the pull acts this step
    Controls droneControls(Drone& d, const RemoteShip& self, double dt);
    Drone* drone(int id);
};

} // namespace sj
