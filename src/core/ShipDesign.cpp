#include "core/ShipDesign.h"

namespace sj::metis {

namespace {
double smooth(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); }

struct Part { double m; Vec3 p; Vec3 self; bool decoupled; };

bool inCylZ(const Vec3& p, double cx, double cy, double r, double z0, double z1) {
    const double dx = p.x - cx, dy = p.y - cy;
    return p.z >= z0 && p.z <= z1 && dx * dx + dy * dy <= r * r;
}
} // namespace

double crescentWidth(double d) {
    return d <= 80 ? 1.1 + 1.1 * smooth(d / 80) : 2.2 - 1.75 * smooth((d - 80) / 45);
}

double crescentOuter(double theta) { return kRin + crescentWidth(std::fabs(theta + 90)); }

bool inArms(double th) { return th >= kArcStartDeg && th <= kArcEndDeg && std::fabs(th + 90) >= kArcGapDeg; }

const std::vector<Thruster>& rcsThrusters() {
    static const std::vector<Thruster> list = [] {
        std::vector<Thruster> t;
        for (const Vec3& s : kRcsStations) {
            const double sx = s.x > 0 ? 1.0 : -1.0;
            const Vec3 exhausts[5] = {{0, 1, 0}, {0, -1, 0}, {sx, 0, 0}, {0, 0, 1}, {0, 0, -1}};
            for (const Vec3& e : exhausts) t.push_back({s + e * 0.2, -e, kRcsThrust});
        }
        return t;
    }();
    return list;
}

MassProps massPropsAt(double prop, double radExt, double tz, int ammoL = kCoilAmmo, int ammoR = kCoilAmmo);

double tankZ() {
    static const double z = massPropsAt(0, 1.0, 0.0).com.z;
    return z;
}

MassProps massProps(double prop, double radExt, int ammoL, int ammoR) { return massPropsAt(prop, radExt, tankZ(), ammoL, ammoR); }

MassProps massPropsAt(double prop, double radExt, double tz, int ammoL, int ammoR) {
    const double jacket = std::min(prop, kJacketMax);
    const double mains = std::max(0.0, prop - kJacketMax);
    std::vector<Part> parts;
    auto cylSelf = [](double m, double r, double L) {
        const double t = m * (3 * r * r + L * L) / 12.0;
        return Vec3{t, t, 0.5 * m * r * r};
    };
    // Decoupled by the gimbal (contribute mass, not body inertia)
    parts.push_back({1900 + 1100 + jacket, {0, 0, 0}, {}, true});
    // Crescent structure, spread along the arc by local width
    double ws = 0;
    std::vector<std::pair<double, double>> arc;
    for (double th = -210; th <= 30; th += 15) {
        if (!inArms(th)) continue;
        const double w = crescentWidth(std::fabs(th + 90)); arc.push_back({th, w}); ws += w;
    }
    for (auto [th, w] : arc) {
        const double r = kRin + w / 2;
        parts.push_back({1900 * w / ws, {r * std::cos(th * kDeg), 0, r * std::sin(th * kDeg)}, {}, false});
    }
    // Sight ring (axis Z) with avionics bays on its top and bottom
    const double ringM = 300, rr = kSightRingR * kSightRingR;
    parts.push_back({ringM, {0, 0, kSightRingZ}, {0.5 * ringM * rr, 0.5 * ringM * rr, ringM * rr}, false});
    for (double sy : {-1.0, 1.0}) parts.push_back({300, {0, sy * (kSightRingR + 0.2), kSightRingZ}, {}, false});
    for (double sx : {-1.0, 1.0}) {
        parts.push_back({1900, {sx * kNacelleX, 0, 1.0}, cylSelf(1900, 0.7, 4.4), false});      // nacelle + reactor
        parts.push_back({650, {sx * kNacelleX, 0, -3.2}, {}, false});                          // magnetic nozzle
        parts.push_back({750 + kSlugMass * (sx > 0 ? ammoL : ammoR), {sx * 4.85, -0.15, 0.9}, cylSelf(750, 0.1, 5.6), false});   // coilgun + caps + ammo
        parts.push_back({250, {sx * kRadEmitterX, kRadEmitterY, 0}, {}, false});               // droplet emitter
        parts.push_back({150, {sx * (kRadEmitterX + kRadLength * radExt), kRadEmitterY, 0}, {}, false}); // collector
        parts.push_back({350, {sx * 2.45, 0, 1.85}, {}, false});                               // horn sensors + forward avionics
        for (double sy : {-1.0, 1.0})
            parts.push_back({mains / 4, {sx * 2.95, sy * 0.55, tz}, cylSelf(mains / 4, 0.45, 3.2), false});
    }

    MassProps mp;
    for (const Part& p : parts) { mp.mass += p.m; mp.com += p.p * p.m; }
    mp.com = mp.com / mp.mass;
    Mat3 I;
    for (const Part& p : parts) {
        if (p.decoupled) continue;
        const Vec3 d = p.p - mp.com;
        const double dd = dot(d, d);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                I.m[i][j] += p.m * ((i == j ? dd : 0.0) - d[i] * d[j]);
        I.m[0][0] += p.self.x; I.m[1][1] += p.self.y; I.m[2][2] += p.self.z;
    }
    mp.inertia = I;
    mp.invInertia = I.inverse();
    mp.podInertia = 0.4 * (3000 + jacket) * kPodR * kPodR;
    mp.jacket = jacket;
    return mp;
}

bool pointInHull(const Vec3& p, double radExt) {
    // Crescent slab
    if (std::fabs(p.y) < kHalfThickness) {
        const double r = std::hypot(p.x, p.z);
        double th = std::atan2(p.z, p.x) / kDeg;
        if (th > kArcEndDeg) th -= 360;
        if (inArms(th) && r > kRin && r < crescentOuter(th)) return true;
    }
    {   // Sight ring torus and its avionics bays
        const double rho = std::hypot(p.x, p.y), dz = p.z - kSightRingZ;
        const double dr = rho - kSightRingR;
        if (dr * dr + dz * dz < kSightRingTube * kSightRingTube) return true;
        if (std::fabs(p.x) < 0.45 && std::fabs(dz) < 0.35 && std::fabs(p.y) > kSightRingR && std::fabs(p.y) < kSightRingR + 0.45) return true;
    }
    for (double sx : {-1.0, 1.0}) {
        if (inCylZ(p, sx * kNacelleX, 0, 0.8, -4.2, 2.95)) return true;                  // nacelle + nozzle cage
        if (inCylZ(p, sx * 4.85, -0.15, 0.2, -1.8, 3.85)) return true;                   // coilgun
        for (double sy : {-1.0, 1.0}) if (inCylZ(p, sx * 2.95, sy * 0.55, 0.45, tankZ() - 1.6, tankZ() + 1.6)) return true;  // tanks
        // yoke pivot posts
        if (std::fabs(p.y) < 0.2 && std::fabs(p.z) < 0.2 && sx * p.x > kRingOuter && sx * p.x < kRin + 0.1) return true;
        // radiator emitter, sheet and collector
        const double ax = sx * p.x;
        if (std::fabs(p.y - kRadEmitterY) < 0.12 && std::fabs(p.z) < 1.8 &&
            ax > kRadEmitterX - 0.12 && ax < kRadEmitterX + kRadLength * radExt + 0.1) return true;
    }
    return false;
}

const ShipSpec& spec() {
    static const ShipSpec sp = [] {
        ShipSpec s;
        s.id = "metis";
        s.name = "SJ-2 Metis";
        s.control = ControlStyle::Gimbal;
        using K = MassElement::Kind;
        auto cylSelf = [](double m, double r, double L) {
            const double t = m * (3 * r * r + L * L) / 12.0;
            return Vec3{t, t, 0.5 * m * r * r};
        };
        auto add = [&](double m, Vec3 p, Vec3 self = {}) { MassElement e; e.mass = m; e.pos = p; e.self = self; s.mass.push_back(e); return &s.mass.back(); };
        // The same elements, in the same order, as massPropsAt (so the numbers match exactly)
        { MassElement e; e.kind = K::Pod; e.mass = 1900 + 1100; e.decoupled = true; s.mass.push_back(e); }   // pod, cage, inner gimbal
        double ws = 0;
        std::vector<std::pair<double, double>> arc;
        for (double th = -210; th <= 30; th += 15) {
            if (!inArms(th)) continue;
            const double w = crescentWidth(std::fabs(th + 90)); arc.push_back({th, w}); ws += w;
        }
        for (auto [th, w] : arc) {
            const double r = kRin + w / 2;
            add(1900 * w / ws, {r * std::cos(th * kDeg), 0, r * std::sin(th * kDeg)});
        }
        const double ringM = 300, rr = kSightRingR * kSightRingR;
        add(ringM, {0, 0, kSightRingZ}, {0.5 * ringM * rr, 0.5 * ringM * rr, ringM * rr});
        for (double sy : {-1.0, 1.0}) add(300, {0, sy * (kSightRingR + 0.2), kSightRingZ});
        const double tz = tankZ();
        for (double sx : {-1.0, 1.0}) {
            add(1900, {sx * kNacelleX, 0, 1.0}, cylSelf(1900, 0.7, 4.4));
            add(650, {sx * kNacelleX, 0, -3.2});
            add(750, {sx * 4.85, -0.15, 0.9}, cylSelf(750, 0.1, 5.6))->ammoMount = sx > 0 ? 0 : 1;
            add(250, {sx * kRadEmitterX, kRadEmitterY, 0});
            add(150, {sx * kRadEmitterX, kRadEmitterY, 0})->deploy = {sx * kRadLength, 0, 0};
            add(350, {sx * 2.45, 0, 1.85});
            for (double sy : {-1.0, 1.0}) {
                MassElement e; e.kind = K::Tank; e.pos = {sx * 2.95, sy * 0.55, tz}; e.tankR = 0.45; e.tankL = 3.2;
                s.mass.push_back(e);
            }
        }
        s.propMax = kPropMax;
        s.jacketMax = kJacketMax;
        s.podMass = 3000;
        s.podRadius = kPodR;

        s.drives.assign(kDrivePos.begin(), kDrivePos.end());
        s.jetPower = kJetPower;
        s.tvcLever = kDriveTvcLever;
        s.rollLever = kDriveRollLever;
        s.rcs = rcsThrusters();
        s.rcsExhaust = kRcsExhaust;

        s.heatMax = kHeatMax; s.wasteIdle = kWasteIdle; s.wasteDrive = kWasteDrive;
        s.radCapacity = kRadCapacity; s.bodyReject = kBodyReject;

        s.repeaters.muzzles.assign(kMuzzle.begin(), kMuzzle.end());
        s.repeaters.rate = kRepRate; s.repeaters.boltSpeed = kBoltSpeed; s.repeaters.boltLife = kBoltLife; s.repeaters.waste = kWasteRep;
        s.coilguns.muzzles.assign(kCoilMuzzle.begin(), kCoilMuzzle.end());
        s.coilguns.rounds = kCoilAmmo;
        s.coilguns.slugMass = kSlugMass; s.coilguns.slugSpeed = kSlugSpeed; s.coilguns.slugLife = kSlugLife;
        s.coilguns.heat = kCoilHeat; s.coilguns.cooldown = kCoilCooldown;
        s.coilguns.align = kCoilAlign; s.coilguns.timeout = kCoilTimeout;

        s.podRate = kPodRate; s.podAccel = kPodAccel;
        s.bodyRateMax = kBodyRateMax;
        s.alignTolerance = kAlignTolerance;
        s.g = kG;
        s.eye = kEye;

        s.boundRadius = 10.5;          // the crescent tips and deployed radiators
        s.coreRadius = kRingOuter + 0.1;
        s.inHull = [](const Vec3& p, double radExt) { return pointInHull(p, radExt); };
        s.fingerprint = specFingerprint(s);
        return s;
    }();
    return sp;
}

} // namespace sj::metis
