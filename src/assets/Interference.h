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

// The pilot's view of the sky: rays from the eye (ship frame, every joint at rest) round the horizon, through everything
// drawn from the seat except glass. Yaw is degrees from dead ahead, positive to the left; pitch, degrees up.
struct CockpitView {
    std::vector<bool> clear;   // one per degree, yaw -180 .. 179
    int forward = 0;           // clear degrees of the forward half (yaw -90 .. 90): the headline figure, out of 180
    int left = 0, right = 0;   // the furthest clear yaw each side, counting from dead ahead through any open sky
};
// Rays from a fixed eye through the seat's view (as above), for maps of the view
class CockpitRays {
public:
    CockpitRays(const Library& lib, const ShipModel& m, const QVector3D& eye);
    bool blocked(const QVector3D& dir) const;
    static QVector3D dir(double yawDeg, double pitchDeg);   // yaw from dead ahead, positive to the left; pitch up
private:
    QVector3D eye_;
    std::vector<QVector3D> tris_;
};
CockpitView cockpitView(const Library& lib, const ShipModel& m, const QVector3D& eye, double pitchDeg = 0);

}  // namespace sj::asset
