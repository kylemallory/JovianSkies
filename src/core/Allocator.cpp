#include "core/Allocator.h"

namespace sj {

std::vector<double> allocate(const std::vector<ActuatorColumn>& cols, const Vec3& fReq, const Vec3& tReq,
                             double wf, double wt, int sweeps, const std::vector<double>& warm) {
    const size_t n = cols.size();
    std::vector<double> u(n, 0.0);
    if (warm.size() == n)
        for (size_t i = 0; i < n; ++i) u[i] = std::clamp(warm[i], cols[i].lo, cols[i].hi);
    else
        for (size_t i = 0; i < n; ++i) u[i] = std::clamp(0.0, cols[i].lo, cols[i].hi);

    Vec3 rf = -fReq, rt = -tReq;   // residuals: achieved - requested
    for (size_t i = 0; i < n; ++i) { rf += cols[i].force * u[i]; rt += cols[i].torque * u[i]; }

    const double wf2 = wf * wf, wt2 = wt * wt;
    std::vector<double> h(n);
    for (size_t i = 0; i < n; ++i) {
        const double hi = wf2 * norm2(cols[i].force) + wt2 * norm2(cols[i].torque);
        // Small ridge term: prefer less thrust among equal solutions. Only on columns that push (nozzles burn propellant);
        // a pure-torque column (thrust vectoring of the main drive) costs nothing, so it takes torque before the nozzles do.
        h[i] = norm2(cols[i].force) > 0 ? hi * 1.002 : hi;
    }
    for (int s = 0; s < sweeps; ++s) {
        for (size_t i = 0; i < n; ++i) {
            if (h[i] <= 0 || cols[i].hi <= cols[i].lo) continue;
            const double ridge = norm2(cols[i].force) > 0 ? h[i] - h[i] / 1.002 : 0.0;
            const double g = wf2 * dot(cols[i].force, rf) + wt2 * dot(cols[i].torque, rt) + ridge * u[i];
            const double nu = std::clamp(u[i] - g / h[i], cols[i].lo, cols[i].hi);
            const double d = nu - u[i];
            if (d != 0.0) { rf += cols[i].force * d; rt += cols[i].torque * d; u[i] = nu; }
        }
    }
    return u;
}

} // namespace sj
