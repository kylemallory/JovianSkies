#pragma once
// Interference check: parts of an assembled ship that pass through each other, at rest or anywhere in their joints'
// travel (a gun through a gimbal cage, a folding radiator through the hull, a panel through a tank).
//
// Every pair of placed parts is tested except a part and the one it is mounted on (they are meant to touch). Pairs in
// different rigid groups are tested over a grid of channel values; pairs that move together, at rest only.
// Interior-only geometry (cockpit furnishings) is left out.
#include "assets/Assembly.h"
#include <vector>

namespace sj::asset {

struct Interference {
    QString a, b;         // node ids
    QString pose;         // the first pose where they meet, e.g. "turret.yaw -150, turret.pitch 25" ("at rest" if static)
    int poses = 0;        // how many sampled poses they meet in
    int of = 0;           // out of how many sampled
};

// samples: values per channel, from its min to its max (fewer when there are many channels)
std::vector<Interference> findInterference(const Library& lib, const ShipModel& m, int samples = 5);

}  // namespace sj::asset
