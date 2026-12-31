#pragma once
// What a resupply moves (design note "Resupply items"). The link, deals, the network and the bus carry amounts of each item
// by its index and know nothing of what it is. Where an item lives in a ship (tanks, pod, a weapon's magazines) is known
// only here, in supplyRoom/supplyHeld/supplyAdd/supplyTake. A new weapon's ammunition is a new row in the table and a case
// in each of those four.

#include <array>
#include <cstddef>
#include <string>

namespace sj {

class Ship;

enum class Item : int { Water, Oxygen, CoilgunRounds };
inline constexpr int kItemCount = 3;

struct ItemInfo {
    const char* id;       // its name in commands ("resupply request coilgun_rounds 10")
    const char* words;    // other names commands accept, space-separated
    const char* busKey;   // its field on the ship bus (with the unit: "water_kg")
    const char* label;    // on the HUD and in the dialog
    const char* abbrev;   // where room is short (a display's chip)
    const char* unit;     // "kg", or "" for counted items
    bool whole;           // moves one at a time (a round), not by mass
    double rate;          // per second over a line: kg/s, or items/s (water's is the supplier port's)
    double least;         // the smallest amount worth moving (a finished, held link opens again past it)
    double step;          // the dialog's -/+ step
    int decimals;         // shown to this many decimals
};
const ItemInfo& itemInfo(Item i);
inline const ItemInfo& itemInfo(int i) { return itemInfo(Item(i)); }

// An amount of each item. In a request or an offer, -1 means as much as fits (or all we have).
struct Items {
    std::array<double, kItemCount> v{};
    double& operator[](Item i) { return v[size_t(i)]; }
    double operator[](Item i) const { return v[size_t(i)]; }
    double& operator[](int i) { return v[size_t(i)]; }
    double operator[](int i) const { return v[size_t(i)]; }
    static Items filled(double x) { Items r; r.v.fill(x); return r; }
    static Items everything() { return filled(-1); }
    bool any() const { for (double x : v) if (x != 0) return true; return false; }
};
using SupplyRequest = Items;

// Where each item lives in a ship. Room: what it can take; held: what it has. Add and take return what moved (a round
// goes to the emptiest magazine and comes from the fullest).
double supplyRoom(const Ship& s, Item i);
double supplyHeld(const Ship& s, Item i);
double supplyAdd(Ship& s, Item i, double amount);
double supplyTake(Ship& s, Item i, double amount);
Items supplyRoom(const Ship& s);
Items supplyHeld(const Ship& s);

// "1200 kg WATER, 20 COILGUN ROUNDS" (-1: "ALL WATER"); nothing named: "NOTHING". Amounts of 1e17 and more (a tanker's
// oxygen: not counted) are left out.
inline constexpr double kUncounted = 1e17;
std::string describeItems(const Items& items);

} // namespace sj
