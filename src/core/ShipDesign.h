#pragma once
// SJ-2 "Metis" design data: geometry, thrusters, mass model, hull occupancy.
// Single source of truth shared by physics and rendering.
// Body frame: origin at the pod (gimbal) centre, +Z thrust, +Y dorsal, +X left.

#include "core/Math.h"
#include "core/ShipSpec.h"

#include <array>
#include <vector>

namespace sj {

namespace metis {

// Geometry
inline constexpr double kRin = 2.6;       // crescent inner radius
inline constexpr double kPodR = 1.15;
inline constexpr double kRingOuter = 1.95;
inline constexpr double kRingMiddle = 1.68;
inline constexpr double kArcStartDeg = -215.0;  // crescent arc in the body XZ plane
inline constexpr double kArcEndDeg = 35.0;
inline constexpr double kHalfThickness = 0.37;
// Rear-centre sight ring: the arms stop short of the rear centre and join a ring whose
// opening lets the pilot see (and shoot) straight back past the drives.
inline constexpr double kArcGapDeg = 30.0;    // arms end this far either side of the rear
inline constexpr double kSightRingZ = -3.15, kSightRingR = 1.47, kSightRingTube = 0.22;
inline constexpr double kSightHoleR = kSightRingR - kSightRingTube;
inline constexpr double kNacelleX = 3.9;
inline constexpr double kRadEmitterX = 4.75, kRadEmitterY = 0.48, kRadLength = 4.5, kRadDepth = 3.4;

// Propulsion & propellant
inline constexpr double kPropMax = 8000;      // kg water
inline constexpr double kJacketMax = 600;     // kg of that held around the pod
inline constexpr double kJetPower = 39e9;     // W, both drives together (liberty)
inline constexpr double kRcsThrust = 80e3;    // N per nozzle
inline constexpr double kRcsExhaust = 5000;   // m/s
inline constexpr double kDriveTvcLever = 0.23;   // N m of TVC torque per N of thrust (pitch/yaw)
inline constexpr double kDriveRollLever = 0.17;

// Thermal
inline constexpr double kHeatMax = 4e9, kWasteIdle = 2e6, kWasteDrive = 15e6, kWasteRep = 6e6;
inline constexpr double kRadCapacity = 30e6, kBodyReject = 0.4e6;

// Weapons
inline constexpr double kRepRate = 8, kBoltSpeed = 20000, kBoltLife = 1.0;
// Coilguns (body-fixed, one per arm): slugs, recoil, heat, finite ammunition
inline constexpr double kSlugMass = 2.0, kSlugSpeed = 8000, kSlugLife = 3.0, kCoilHeat = 64e6, kCoilCooldown = 1.2;
inline constexpr int kCoilAmmo = 24;   // rounds per gun
inline constexpr double kCoilAlign = 0.7 * kDeg, kCoilTimeout = 4.0;
inline constexpr std::array<Vec3, 2> kCoilMuzzle{{{4.85, -0.15, 3.9}, {-4.85, -0.15, 3.9}}};

// Flight computer
inline constexpr double kPodRate = 300 * kDeg, kPodAccel = 1500 * kDeg;
inline constexpr double kBodyRateMax = 200 * kDeg;
inline constexpr double kAlignTolerance = 5 * kDeg;
inline constexpr GLimits kG{};

inline constexpr std::array<Vec3, 2> kDrivePos{{{kNacelleX, 0, -2.6}, {-kNacelleX, 0, -2.6}}};
inline constexpr std::array<Vec3, 2> kMuzzle{{{0.5, -1.02, 1.55}, {-0.5, -1.02, 1.55}}};   // pod frame
inline constexpr std::array<Vec3, 4> kRcsStations{{{kNacelleX, 0, 3.05}, {-kNacelleX, 0, 3.05}, {1.7, 0, -3.25}, {-1.7, 0, -3.25}}};
inline constexpr Vec3 kEye{0, 0, 0};   // pod frame: the pilot's eye sits at the cage centre

double crescentWidth(double dDeg);        // radial width at angular distance d from the rear
double crescentOuter(double thetaDeg);    // outer radius at arc angle theta
bool inArms(double thetaDeg);             // arc angle lies on one of the two arms
const std::vector<Thruster>& rcsThrusters();
double tankZ();                           // tanks are centred on the CoM of everything else
MassProps massProps(double prop, double radExt, int ammoL = kCoilAmmo, int ammoR = kCoilAmmo);
bool pointInHull(const Vec3& pBody, double radExt);
const ShipSpec& spec();                   // the Metis as a ShipSpec, built from the constants above

} // namespace metis
} // namespace sj
