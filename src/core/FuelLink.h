#pragma once
// Refuelling link (roadmap 2a; design note "Refuelling 2a", 2026-12-29): a boom or hose from a supplier's fuel port to a
// receiver's fuel point.
//
// Linking: the receiver asks (its refuel key), and the link forms once the two ports are within reach and their relative
// speed is under the tolerance, held for linkHold seconds. Drifting out of tolerance restarts the count.
// Linked: the line is slack up to its length; past it, it pulls both ports together like a damped spring. It breaks away
// (safely: the valve closes) when stretched past breakStretch for breakHold seconds, so a late network packet can't
// snap it, or at once past twice that. Each item (Supply.h) flows at its rate: by mass, or one at a time.
// What moves is everything the receiver can take, or only what it asked for (SupplyRequest, the "resupply request" command).

#include "core/Math.h"
#include "core/Supply.h"

#include <string>
#include <vector>

namespace sj {

struct TetherSpec {
    double length = 50;          // m: slack up to here (boom ~15, hose 50)
    double speedTol = 0.5;       // m/s: relative port speed to link
    double linkHold = 3;         // s in tolerance before it links
    double stiffness = 40e3;     // N/m past its length
    double damping = 25e3;       // N/(m/s), only while stretching or recoiling taut
    double breakStretch = 3;     // m past its length: breaks if held this long...
    double breakHold = 0.5;      // ...s (twice the stretch breaks at once)
    double strain = 1.5;         // m past its length: the "line strained" warning
    Items rate = defaultRates(); // per second of each item (water's is set from the supplier's port)
    static Items defaultRates() { Items r; for (int i = 0; i < kItemCount; ++i) r[i] = itemInfo(i).rate; return r; }
};

// Words after "resupply request": items (by id or another name, Supply.h), each optionally followed by an amount ("water
// 2000 coilgun_rounds"). Naming any item asks for only the named ones; naming none asks for everything (-1 each). Amounts
// count over the link. Returns an error, or "" when it parsed.
std::string parseSupplyRequest(const std::vector<std::string>& words, SupplyRequest& out);

struct PortState { Vec3 pos, vel; };   // a port's world position and velocity

// The pull on the receiver's port (the supplier's gets the opposite); zero while slack. Tension, N, if asked.
Vec3 tetherForce(const TetherSpec& t, const PortState& supplier, const PortState& receiver, double* tension = nullptr);

struct FuelLink {
    enum class State { Idle, Linking, Linked, Broken };
    enum class End { None, Full, Empty, Released, Broke, Lost };   // why the last link ended

    int supplier = -1, receiver = -1;   // world ids
    int supplierPort = 0, receiverPort = 0;   // indices into each ShipSpec's ports
    State state = State::Idle;
    End ended = End::None;
    double count = 0;        // s held in tolerance (Linking)
    double over = 0;         // s stretched past breakStretch (Linked)
    double stretch = 0;      // m past its length, now (negative: slack)
    double tension = 0;      // N, now
    Items moved;             // of each item over this link
    Items part;              // towards the next whole item (rounds move one at a time)
    unsigned had = 0;        // bit per item: the supplier had some to give on this link (out of it with room left: "empty")
    bool hold = false;       // a boom's lock: stays linked when the request is filled (until let go or broken)
    bool done = false;       // held, and nothing more to move

    bool active() const { return state == State::Linking || state == State::Linked; }
};

// What the two ships can give and take this step, of each item.
struct FuelNeeds {
    Items room;              // the receiver can take (capped by what it asked for)
    Items stock;             // the supplier can give (tankers' oxygen: untracked, 1e18; another pilot: what it offered)
};
struct FuelFlow {
    Items moved;             // this step
    Vec3 force;              // on the receiver's port, world, N (the supplier's gets -force)
    bool linkedNow = false, brokeNow = false;   // events this step
    bool doneNow = false;    // a held link finished what was asked
};

// Advances the link by dt from the two ports' states. Out of reach before linking just restarts the count.
FuelFlow stepFuelLink(FuelLink& l, const TetherSpec& t, const PortState& supplier, const PortState& receiver,
                      const FuelNeeds& n, double dt);

} // namespace sj
