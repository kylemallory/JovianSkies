#pragma once
// Close-quarters flight aids (design note "Refuelling 2b"): relative dampeners, proximity thrust shaping and the thrust
// limit, turned into what the ship's controls take (a world thrust or the pilot's own, an acceleration cap, RCS alone).
// Pure functions of their inputs, so the app calls them each frame and the tests can too.

#include "core/Math.h"

namespace sj {

struct AssistInput {
    Vec3 input;               // the pilot's thrust direction, world (zero: none)
    double held = 0;          // s the current input has been held
    bool dampen = false;      // relative dampeners on
    bool proximity = true;    // proximity thrust shaping on
    bool hasTarget = false;   // a target is locked: relVel and range mean something
    Vec3 relVel;              // our velocity less the target's, m/s
    double range = 1e18;      // m to the target
    double limit = 1;         // thrust limit, 0..1 of full
    double aMax = 10;         // the ship's full acceleration now, m/s^2
};

struct AssistOutput {
    bool world = false;       // command thrustWorld (else the pilot's own thrustCmd, if any)
    Vec3 thrustWorld;
    double maxAccel = 1e9;    // m/s^2
    bool rcsOnly = false;     // small enough for the RCS alone: the hull keeps its attitude
    bool damping = false;     // the dampeners are holding us to the target
    bool shaped = false;      // proximity shaping is limiting the thrust
};

inline constexpr double kProximityRange = 500;   // m: inside this, thrust is shaped
inline constexpr double kTapTime = 0.3;          // s: shorter is a tap (a fine nudge)
inline constexpr double kRampTime = 0.5;         // s: from a tap's strength to the cap
inline constexpr double kFineAccel = 0.1;        // m/s^2: a tap
inline constexpr double kCloseAccel = 2.0;       // m/s^2: the cap at the target, growing to full at kProximityRange
inline constexpr double kRcsFineAccel = 1.0;     // m/s^2: up to this the RCS jets carry it alone
inline constexpr double kDampDeadband = 0.02;    // m/s: still enough
inline constexpr double kDampTime = 1.5;         // s: the dampeners' time constant
inline constexpr double kDampMaxRange = 2500;    // m: beyond this the dampeners let go of the target

double proximityCap(double range, double aMax);  // the shaped cap for a long hold at this range
AssistOutput flightAssist(const AssistInput& in);

// Why the dampeners switch themselves off, or nullptr to stay on: the pilot died, the target they were holding to is
// gone (destroyed, or no longer targetable), or it is beyond kDampMaxRange. Switched on with no target, they wait
// for one (hadTarget false); they let go only of a target they held.
const char* dampenerCut(bool alive, bool hadTarget, bool hasTarget, double range);

} // namespace sj
