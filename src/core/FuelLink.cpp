#include "core/FuelLink.h"

#include <algorithm>

namespace sj {

Vec3 tetherForce(const TetherSpec& t, const PortState& s, const PortState& r, double* tension) {
    const Vec3 d = s.pos - r.pos;          // receiver towards supplier
    const double dist = norm(d);
    const double x = dist - t.length;
    if (x <= 0 || dist < 1e-9) { if (tension) *tension = 0; return {}; }
    const Vec3 u = d / dist;
    const double opening = dot(r.vel - s.vel, u * -1.0);   // m/s the ports separate along the line
    // A line can only pull: damping never pushes the ports apart.
    const double f = std::max(0.0, t.stiffness * x + t.damping * opening);
    if (tension) *tension = f;
    return u * f;
}

FuelFlow stepFuelLink(FuelLink& l, const TetherSpec& t, const PortState& s, const PortState& r, const FuelNeeds& n, double dt) {
    FuelFlow out;
    const double dist = norm(s.pos - r.pos);
    l.stretch = dist - t.length;
    l.tension = 0;
    if (l.state == FuelLink::State::Linking) {
        const bool inTol = dist <= t.length && norm(r.vel - s.vel) < t.speedTol;
        l.count = inTol ? l.count + dt : 0;
        if (l.count >= t.linkHold) {
            l.state = FuelLink::State::Linked;
            l.over = l.water = l.roundT = 0;
            l.rounds = 0;
            l.ended = FuelLink::End::None;
            out.linkedNow = true;
        }
        return out;
    }
    if (l.state != FuelLink::State::Linked) return out;

    out.force = tetherForce(t, s, r, &l.tension);
    l.over = l.stretch > t.breakStretch ? l.over + dt : 0;
    if (l.stretch > 2 * t.breakStretch || l.over >= t.breakHold) {
        l.state = FuelLink::State::Broken;
        l.ended = FuelLink::End::Broke;
        l.tension = 0;
        out.force = {};
        out.brokeNow = true;
        return out;
    }
    out.water = std::clamp(std::min({t.rate * dt, n.room, n.stock}), 0.0, 1e30);
    l.water += out.water;
    if (n.roundsRoom > 0 && n.roundsStock > 0) {
        l.roundT += dt;
        if (l.roundT >= t.roundEvery) { l.roundT -= t.roundEvery; out.rounds = 1; ++l.rounds; }
    } else l.roundT = 0;
    const bool waterDone = n.room - out.water <= 1e-6, roundsDone = n.roundsRoom - out.rounds <= 0 || n.roundsStock - out.rounds <= 0;
    const bool dry = n.stock - out.water <= 1e-6;
    if ((waterDone || dry) && roundsDone) {
        l.state = FuelLink::State::Idle;
        l.ended = waterDone ? FuelLink::End::Full : FuelLink::End::Empty;
    }
    return out;
}

} // namespace sj
