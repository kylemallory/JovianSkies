#include "core/FlightAssist.h"

#include <algorithm>
#include <cmath>

namespace sj {

double proximityCap(double range, double aMax) {
    const double f = std::clamp(range / kProximityRange, 0.0, 1.0);
    return std::min(aMax, kCloseAccel + (aMax - kCloseAccel) * f * f);   // gentle close in, full at the edge
}

AssistOutput flightAssist(const AssistInput& in) {
    AssistOutput out;
    const double cap = std::max(0.02, std::clamp(in.limit, 0.0, 1.0) * in.aMax);
    const bool near = in.proximity && in.hasTarget && in.range < kProximityRange;
    const double nearCap = near ? std::min(cap, proximityCap(in.range, in.aMax)) : cap;
    const double inLen = norm(in.input);
    const bool input = inLen > 1e-6;
    const Vec3 u = input ? in.input / inLen : Vec3{};
    // The pilot's push: a tap is a nudge; a hold ramps up to the cap (shaped near the target)
    double push = cap;
    if (near && input) {
        const double t = std::max(0.0, in.held - kTapTime);
        push = in.held < kTapTime ? std::min(kFineAccel, nearCap) : kFineAccel + (nearCap - kFineAccel) * std::min(1.0, t / kRampTime);
        push = std::min(push, nearCap);
        out.shaped = push < cap - 1e-9;
    }
    if (in.dampen && in.hasTarget) {
        const Vec3 v = in.relVel;
        Vec3 a{};
        if (input) {   // thrust along the input; drift across it is still damped
            const Vec3 across = v - u * dot(v, u);
            Vec3 damp = across * (-1.0 / kDampTime);
            if (norm(damp) > push) damp = damp * (push / norm(damp));
            a = u * push + damp;
        } else if (norm(v) > kDampDeadband) {
            a = v * (-1.0 / kDampTime);
            const double m = std::max(norm(a), 0.05);   // a slow drift still gets a real push to stop it
            a = normalized(a) * std::min(m, nearCap);
        }
        out.damping = true;
        if (norm(a) < 1e-9) return out;   // still: nothing to do
        out.world = true;
        out.thrustWorld = a;
        out.maxAccel = norm(a);
        out.rcsOnly = out.maxAccel <= kRcsFineAccel;
        return out;
    }
    out.maxAccel = input ? push : cap;
    out.rcsOnly = input && push <= kRcsFineAccel;
    return out;
}

const char* dampenerCut(bool alive, bool hadTarget, bool hasTarget, double range) {
    if (!alive) return "you died";
    if (hasTarget) return range > kDampMaxRange ? "target beyond 2.5 km" : nullptr;
    return hadTarget ? "target lost" : nullptr;
}

} // namespace sj
