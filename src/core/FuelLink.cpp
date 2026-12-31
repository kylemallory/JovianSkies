#include "core/FuelLink.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>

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
            l.over = 0;
            l.moved = l.part = Items{};
            l.had = 0;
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
        bool more = false;
        for (int i = 0; i < kItemCount; ++i) more = more || (n.room[i] >= itemInfo(i).least && n.stock[i] >= itemInfo(i).least);
        if (!more) return out;
        l.done = false;
    }
    bool done = true, empty = false;
    for (int i = 0; i < kItemCount; ++i) {
        const ItemInfo& f = itemInfo(i);
        const double room = std::max(0.0, n.room[i]), stock = std::max(0.0, n.stock[i]);
        if (stock > 0) l.had |= 1u << i;
        double m = 0;
        if (f.whole) {
            if (room >= 1 && stock >= 1) {
                l.part[i] += t.rate[i] * dt;
                if (l.part[i] >= 1) { l.part[i] -= 1; m = 1; }
            } else l.part[i] = 0;
        } else m = std::clamp(std::min({t.rate[i] * dt, room, stock}), 0.0, 1e30);
        out.moved[i] = m;
        l.moved[i] += m;
        const double eps = f.whole ? 0.5 : 1e-9;
        const bool full = room - m <= eps, dry = stock - m <= eps;
        if (!full && !dry) done = false;
        if (!full && dry && (l.had >> i & 1u)) empty = true;   // ran out of it with room left
    }
    if (done) {
        l.ended = empty ? FuelLink::End::Empty : FuelLink::End::Full;
        if (l.hold) { l.done = true; out.doneNow = true; }
        else l.state = FuelLink::State::Idle;
    }
    return out;
}

std::string parseSupplyRequest(const std::vector<std::string>& words, SupplyRequest& out) {
    SupplyRequest r = Items::everything();
    if (words.empty()) { out = r; return ""; }
    r = Items{};   // naming items asks for only those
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
        int item = -1;
        std::string names;
        for (int k = 0; k < kItemCount && item < 0; ++k) {
            const ItemInfo& f = itemInfo(k);
            std::istringstream others(f.words);
            std::string o;
            if (w == f.id) item = k;
            while (item < 0 && others >> o) if (w == o) item = k;
        }
        for (int k = 0; k < kItemCount; ++k) names += std::string(k ? ", " : "") + itemInfo(k).id;
        if (item < 0) return "no such item: " + words[i - (amount >= 0 ? 1 : 0)] + " (" + names + ")";
        r[item] = amount < 0 ? -1 : itemInfo(item).whole ? std::round(amount) : amount;
    }
    out = r;
    return "";
}

} // namespace sj
