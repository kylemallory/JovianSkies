#pragma once
// Thruster allocation: find actuator commands u (box-bounded) whose combined
// force and torque best match a requested wrench. Bounded least squares solved
// by coordinate descent, warm-started from the previous solution.

#include "core/Math.h"

#include <vector>

namespace sj {

struct ActuatorColumn {
    Vec3 force;    // force per unit command (body frame)
    Vec3 torque;   // torque per unit command (body frame, about CoM)
    double lo, hi; // command bounds
};

// wf / wt scale the force and torque residuals (use ~1/typical magnitude); torque is usually weighted higher.
std::vector<double> allocate(const std::vector<ActuatorColumn>& cols, const Vec3& forceReq, const Vec3& torqueReq,
                             double wf, double wt, int sweeps, const std::vector<double>& warm);

} // namespace sj
