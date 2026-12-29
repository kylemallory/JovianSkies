#include "core/LifeSupport.h"
#include "core/Constants.h"
#include "core/Ship.h"

#include <algorithm>
#include <cmath>

namespace sj {

double jovianDoseRate(double r) {
    // Distance in Jupiter radii and dose rate in Sv/day, unshielded. Inside 2 RJ the belts are no gentler; past 50 RJ
    // the magnetosphere's trapped particles are gone (galactic cosmic rays, ~1 mSv a day, are below what's shown).
    struct P { double rj, svDay; };
    static const P t[] = {{1.0, 80}, {2.0, 80}, {4.0, 60}, {5.9, 36}, {9.4, 5.4}, {15.0, 0.08}, {26.0, 1e-4}, {50.0, 1e-6}};
    const double rj = r / env::kRJupiter;
    if (rj >= t[std::size(t) - 1].rj) return 0;
    const P* hi = std::find_if(std::begin(t), std::end(t), [&](const P& p) { return p.rj >= rj; });
    if (hi == std::begin(t)) return t[0].svDay / 86400;
    const P* lo = hi - 1;
    const double f = (rj - lo->rj) / (hi->rj - lo->rj);
    return std::exp(std::log(lo->svDay) + f * (std::log(hi->svDay) - std::log(lo->svDay))) / 86400;
}

void stepLifeSupport(Ship& s, double dt, double rJupiter) {
    s.o2 = std::max(0.0, s.o2 - kO2Use * dt);
    s.doseRate = kPodShielding * jovianDoseRate(rJupiter);
    s.dose += s.doseRate * dt;
}

} // namespace sj
