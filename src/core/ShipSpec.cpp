#include "core/ShipSpec.h"
#include "core/ShipDesign.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <string>

namespace sj {

MassProps massProps(const ShipSpec& s, double prop, double radExt, const std::vector<int>& ammo) {
    // The pod jacket fills first and drains last; the rest is shared equally by the tanks.
    const double jacket = std::min(prop, s.jacketMax);
    const double mains = std::max(0.0, prop - s.jacketMax);
    int tanks = 0;
    for (const MassElement& e : s.mass) tanks += e.kind == MassElement::Kind::Tank;
    const double perTank = tanks ? mains / tanks : 0.0;

    struct Item { double m; Vec3 p, self; bool decoupled; };
    std::vector<Item> items;
    items.reserve(s.mass.size());
    for (const MassElement& e : s.mass) {
        Item it{e.mass, e.pos + e.deploy * radExt, e.self, e.decoupled};
        if (e.kind == MassElement::Kind::Pod) it.m = e.mass + jacket;
        if (e.kind == MassElement::Kind::Tank) {
            it.m = perTank;
            const double t = perTank * (3 * e.tankR * e.tankR + e.tankL * e.tankL) / 12.0;
            it.self = {t, t, 0.5 * perTank * e.tankR * e.tankR};
        }
        if (e.ammoMount >= 0 && e.ammoMount < int(ammo.size())) it.m = e.mass + s.coilguns.slugMass * ammo[e.ammoMount];
        items.push_back(it);
    }

    MassProps mp;
    for (const Item& p : items) { mp.mass += p.m; mp.com += p.p * p.m; }
    mp.com = mp.com / mp.mass;
    Mat3 I;
    for (const Item& p : items) {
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
    mp.podInertia = 0.4 * (s.podMass + jacket) * s.podRadius * s.podRadius;
    mp.jacket = jacket;
    return mp;
}

namespace {
// Canonical text: numbers as %.17g (round-trips doubles exactly; the same on every IEEE platform), fields in a fixed order
struct Canon {
    std::string t;
    void n(double v) { char b[32]; std::snprintf(b, sizeof b, "%.17g;", v == 0 ? 0.0 : v); t += b; }   // -0 == 0
    void v(const Vec3& a) { n(a.x); n(a.y); n(a.z); }
    void s(const std::string& a) { t += a; t += '|'; }
};
}

uint64_t specFingerprint(const ShipSpec& sp) {
    Canon c;
    c.s("sj-shipspec-1");   // bump if the canonical form changes
    c.s(sp.id); c.s(sp.name); c.n(int(sp.control));
    c.n(double(sp.mass.size()));
    for (const MassElement& e : sp.mass) {
        c.n(int(e.kind)); c.n(e.mass); c.v(e.pos); c.v(e.self); c.n(e.decoupled); c.v(e.deploy); c.n(e.ammoMount); c.n(e.tankR); c.n(e.tankL);
    }
    c.n(sp.propMax); c.n(sp.jacketMax); c.n(sp.podMass); c.n(sp.podRadius);
    c.n(double(sp.drives.size())); for (const Vec3& d : sp.drives) c.v(d);
    c.n(sp.jetPower); c.n(sp.tvcLever); c.n(sp.rollLever);
    c.n(double(sp.rcs.size())); for (const Thruster& t : sp.rcs) { c.v(t.pos); c.v(t.force); c.n(t.fmax); }
    c.n(sp.rcsExhaust);
    c.n(sp.heatMax); c.n(sp.wasteIdle); c.n(sp.wasteDrive); c.n(sp.radCapacity); c.n(sp.bodyReject);
    const RepeaterSpec& r = sp.repeaters;
    c.n(double(r.muzzles.size())); for (const Vec3& m : r.muzzles) c.v(m);
    c.n(r.rate); c.n(r.boltSpeed); c.n(r.boltLife); c.n(r.waste);
    const CoilgunSpec& g = sp.coilguns;
    c.n(double(g.muzzles.size())); for (const Vec3& m : g.muzzles) c.v(m);
    c.n(g.rounds); c.n(g.slugMass); c.n(g.slugSpeed); c.n(g.slugLife); c.n(g.heat); c.n(g.cooldown); c.n(g.align); c.n(g.timeout); c.n(g.onPod);
    c.n(sp.podRate); c.n(sp.podAccel); c.n(sp.bodyRateMax); c.n(sp.alignTolerance);
    c.n(sp.turretYawMin); c.n(sp.turretYawMax); c.n(sp.turretPitchMin); c.n(sp.turretPitchMax);
    c.n(sp.g.xPos); c.n(sp.g.xNeg); c.n(sp.g.zPos); c.n(sp.g.zNeg); c.n(sp.g.y);
    c.v(sp.eye);
    c.n(sp.boundRadius); c.n(sp.coreRadius);
    c.n(double(sp.hullKey.size())); for (double h : sp.hullKey) c.n(h);
    c.n(double(sp.ports.size())); for (const Port& p : sp.ports) { c.s(p.id); c.n(int(p.type)); c.v(p.pos); c.v(p.dir); c.n(p.reach); c.n(p.rate); }
    c.n(sp.cargoWater); c.n(sp.station);
    uint64_t h = 1469598103934665603ull;   // FNV-1a 64
    for (unsigned char ch : c.t) { h ^= ch; h *= 1099511628211ull; }
    return h;
}

namespace {
std::deque<ShipSpec>& registry() { static std::deque<ShipSpec> r; return r; }   // a deque: references stay valid
}

const ShipSpec& registerShipSpec(ShipSpec spec) {
    spec.fingerprint = specFingerprint(spec);
    spec.foreign = false;
    for (ShipSpec& s : registry())
        if (!s.foreign && s.id == spec.id) { s = std::move(spec); return s; }
    registry().push_back(std::move(spec));
    return registry().back();
}

const ShipSpec& registerForeignSpec(ShipSpec spec) {
    spec.fingerprint = specFingerprint(spec);
    for (ShipSpec& s : registry())
        if (s.id == spec.id && s.fingerprint == spec.fingerprint) return s;   // already known (ours, or brought before)
    spec.foreign = true;
    registry().push_back(std::move(spec));
    return registry().back();
}

const ShipSpec* findShipSpec(const std::string& id) {
    for (const ShipSpec& s : registry()) if (!s.foreign && s.id == id) return &s;
    return nullptr;
}

const ShipSpec* findShipSpec(const std::string& id, uint64_t fp) {
    for (const ShipSpec& s : registry()) if (s.id == id && s.fingerprint == fp) return &s;
    return nullptr;
}

std::vector<const ShipSpec*> shipSpecs() {
    std::vector<const ShipSpec*> v;
    for (const ShipSpec& s : registry()) if (!s.foreign) v.push_back(&s);
    return v;
}

const ShipSpec& defaultShipSpec() {
    const ShipSpec* m = findShipSpec("metis");
    return m ? *m : metis::spec();
}

} // namespace sj
