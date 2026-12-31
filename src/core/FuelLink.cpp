#include "core/FuelLink.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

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
            l.over = l.water = l.roundT = l.o2 = 0;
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
    if (l.hold && l.done) {   // locked and finished: the line still pulls; it flows again only when there's room again
        if (n.room > 1 && n.stock > 1) l.done = false;
        else if (n.roundsRoom > 0 && n.roundsStock > 0) l.done = false;
        else if (n.o2Room > 0.05 && n.o2Stock > 0.05) l.done = false;
        else return out;
    }
    out.water = std::clamp(std::min({t.rate * dt, n.room, n.stock}), 0.0, 1e30);
    l.water += out.water;
    if (n.roundsRoom > 0 && n.roundsStock > 0) {
        l.roundT += dt;
        if (l.roundT >= t.roundEvery) { l.roundT -= t.roundEvery; out.rounds = 1; ++l.rounds; }
    } else l.roundT = 0;
    out.o2 = std::clamp(std::min({t.o2Rate * dt, n.o2Room, n.o2Stock}), 0.0, 1e30);
    l.o2 += out.o2;
    const bool o2Done = n.o2Room - out.o2 <= 1e-9 || n.o2Stock - out.o2 <= 1e-9;
    const bool waterDone = n.room - out.water <= 1e-6, roundsDone = n.roundsRoom - out.rounds <= 0 || n.roundsStock - out.rounds <= 0;
    const bool dry = n.stock - out.water <= 1e-6;
    if ((waterDone || dry) && roundsDone && o2Done) {
        l.ended = waterDone ? FuelLink::End::Full : FuelLink::End::Empty;
        if (l.hold) { l.done = true; out.doneNow = true; }
        else l.state = FuelLink::State::Idle;
    }
    return out;
}

std::string parseSupplyRequest(const std::vector<std::string>& words, SupplyRequest& out) {
    SupplyRequest r;
    if (words.empty()) { out = r; return ""; }
    r.water = r.o2 = 0; r.rounds = 0;   // naming items asks for only those
    for (size_t i = 0; i < words.size(); ++i) {
        std::string w = words[i];
        for (char& ch : w) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        double amount = -1;
        if (i + 1 < words.size()) {   // an amount may follow
            char* end = nullptr;
            const double v = std::strtod(words[i + 1].c_str(), &end);
            if (end && *end == 0 && end != words[i + 1].c_str()) {
                if (!(v > 0)) return "amounts must be above zero: " + words[i + 1];
                amount = v;
                ++i;
            }
        }
        if (w == "water" || w == "propellant" || w == "prop") r.water = amount;
        else if (w == "oxygen" || w == "o2") r.o2 = amount;
        else if (w == "rounds" || w == "ammo" || w == "coil") r.rounds = amount < 0 ? -1 : int(amount + 0.5);
        else return "no such item: " + words[i - (amount >= 0 ? 1 : 0)] + " (water, oxygen, rounds)";
    }
    out = r;
    return "";
}

} // namespace sj
