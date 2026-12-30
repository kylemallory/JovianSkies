#pragma once
// Refuelling link (roadmap 2a; design note "Refuelling 2a", 2026-12-29): a boom or hose from a supplier's fuel port to a
// receiver's fuel point.
//
// Linking: the receiver asks (its refuel key), and the link forms once the two ports are within reach and their relative
// speed is under the tolerance, held for linkHold seconds. Drifting out of tolerance restarts the count.
// Linked: the line is slack up to its length; past it, it pulls both ports together like a damped spring. It breaks away
// (safely: the valve closes) when stretched past breakStretch for breakHold seconds, so a late network packet can't
// snap it, or at once past twice that. Water flows at the supplier's rate, and coilgun rounds one per roundEvery seconds.

#include "core/Math.h"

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
    double rate = 25;            // kg/s of water
    double roundEvery = 4;       // s per coilgun round
};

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
    double water = 0;        // kg moved over this link
    int rounds = 0;          // coilgun rounds moved
    double roundT = 0;       // s towards the next round

    bool active() const { return state == State::Linking || state == State::Linked; }
};

// What the two ships can give and take this step.
struct FuelNeeds {
    double room = 0;         // kg the receiver's tanks can take
    double stock = 0;        // kg the supplier can give
    int roundsRoom = 0;      // rounds the receiver's magazines can take
    int roundsStock = 0;     // rounds the supplier can give
};
struct FuelFlow {
    double water = 0;        // kg moved this step
    int rounds = 0;          // rounds moved this step
    Vec3 force;              // on the receiver's port, world, N (the supplier's gets -force)
    bool linkedNow = false, brokeNow = false;   // events this step
};

// Advances the link by dt from the two ports' states. Out of reach before linking just restarts the count.
FuelFlow stepFuelLink(FuelLink& l, const TetherSpec& t, const PortState& supplier, const PortState& receiver,
                      const FuelNeeds& n, double dt);

} // namespace sj
