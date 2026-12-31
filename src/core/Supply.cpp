#include "core/Supply.h"

#include "core/LifeSupport.h"
#include "core/Ship.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sj {

namespace {
const ItemInfo kItems[kItemCount] = {
    {"water", "propellant prop", "water_kg", "WATER", "WATER", "kg", false, 25, 1, 100, 0},
    {"oxygen", "o2", "oxygen_kg", "OXYGEN", "O2", "kg", false, 0.05, 0.05, 0.1, 2},       // a pod's 2.5 kg reserve in under a minute
    {"coilgun_rounds", "coilgun", "coilgun_rounds", "COILGUN ROUNDS", "COIL", "", true, 0.25, 1, 10, 0},   // one every 4 s
};
}

const ItemInfo& itemInfo(Item i) { return kItems[std::clamp(int(i), 0, kItemCount - 1)]; }

double supplyRoom(const Ship& s, Item i) {
    if (!s.spec) return 0;
    switch (i) {
    case Item::Water: return std::max(0.0, s.spec->propMax - s.prop);
    case Item::Oxygen: return std::max(0.0, kO2Reserve - s.o2);
    case Item::CoilgunRounds: { int n = 0; for (int a : s.ammo) n += std::max(0, s.spec->coilguns.rounds - a); return n; }
    }
    return 0;
}

double supplyHeld(const Ship& s, Item i) {
    switch (i) {
    case Item::Water: return std::max(0.0, s.prop);
    case Item::Oxygen: return std::max(0.0, s.o2);
    case Item::CoilgunRounds: { int n = 0; for (int a : s.ammo) n += std::max(0, a); return n; }
    }
    return 0;
}

double supplyAdd(Ship& s, Item i, double amount) {
    if (!(amount > 0) || !s.spec) return 0;
    switch (i) {
    case Item::Water: s.prop += amount; return amount;
    case Item::Oxygen: { const double m = std::min(amount, std::max(0.0, kO2Reserve - s.o2)); s.o2 += m; return m; }
    case Item::CoilgunRounds: {
        int moved = 0;
        for (int k = 0; k < int(std::lround(amount)) && !s.ammo.empty(); ++k) {
            auto low = std::min_element(s.ammo.begin(), s.ammo.end());
            if (*low >= s.spec->coilguns.rounds) break;
            ++*low; ++moved;
        }
        return moved;
    }
    }
    return 0;
}

double supplyTake(Ship& s, Item i, double amount) {
    if (!(amount > 0)) return 0;
    switch (i) {
    case Item::Water: { const double m = std::min(amount, std::max(0.0, s.prop)); s.prop -= m; return m; }
    case Item::Oxygen: { const double m = std::min(amount, std::max(0.0, s.o2)); s.o2 -= m; return m; }
    case Item::CoilgunRounds: {
        int moved = 0;
        for (int k = 0; k < int(std::lround(amount)); ++k) {
            auto hi = std::max_element(s.ammo.begin(), s.ammo.end());
            if (hi == s.ammo.end() || *hi <= 0) break;
            --*hi; ++moved;
        }
        return moved;
    }
    }
    return 0;
}

Items supplyRoom(const Ship& s) { Items r; for (int i = 0; i < kItemCount; ++i) r[i] = supplyRoom(s, Item(i)); return r; }
Items supplyHeld(const Ship& s) { Items r; for (int i = 0; i < kItemCount; ++i) r[i] = supplyHeld(s, Item(i)); return r; }

std::string describeItems(const Items& items) {
    std::string out;
    for (int i = 0; i < kItemCount; ++i) {
        const double a = items[i];
        if (a == 0 || a >= kUncounted) continue;
        const ItemInfo& f = itemInfo(i);
        char buf[96];
        if (a < 0) std::snprintf(buf, sizeof buf, "ALL %s", f.label);
        else if (f.unit[0]) std::snprintf(buf, sizeof buf, "%.*f %s %s", a < 10 && !f.whole ? f.decimals : 0, a, f.unit, f.label);
        else std::snprintf(buf, sizeof buf, "%.0f %s", a, f.label);
        if (!out.empty()) out += ", ";
        out += buf;
    }
    return out.empty() ? "NOTHING" : out;
}

} // namespace sj
