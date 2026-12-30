#include "core/Boom.h"

#include <algorithm>
#include <cmath>

namespace sj {

const char* boomChannelName(int ch) {
    static const char* n[kBoomChannels] = {"boom.base_swivel", "boom.base_bend", "boom.extension", "boom.tip_swivel", "boom.tip_bend", "boom.tip_roll"};
    return ch >= 0 && ch < kBoomChannels ? n[ch] : "";
}

Frame boomFace(const BoomSpec& b, const BoomPose& ch) {
    Frame f = b.root;
    for (const BoomLink& l : b.links) {
        f = f * l.base;
        if (l.type == 0 || l.channel < 0) continue;
        const double v = std::clamp(ch[size_t(l.channel)] * l.scale + l.offset, l.min, l.max);
        if (l.type == 1) {
            const Quat r = Quat::fromAxisAngle(l.axis, v * kDeg);
            f = f * Frame{l.pivot - r.rotate(l.pivot), r};
        } else f = f * Frame{normalized(l.axis) * v, Quat{}};
    }
    return f * b.face;
}

BoomPose boomBlend(const BoomSpec& b, double f) {
    BoomPose p;
    for (int k = 0; k < kBoomChannels; ++k) p[size_t(k)] = b.stowed[size_t(k)] + (b.out[size_t(k)] - b.stowed[size_t(k)]) * std::clamp(f, 0.0, 1.0);
    return p;
}

namespace {
constexpr int kN = 5;               // solved: both hinges and the telescope (the roll is matched separately)
constexpr double kAimWeight = 0.3;  // m of position worth a radian of the face's aim

void residual(const BoomSpec& b, const BoomPose& ch, const Vec3& p, const Vec3& n, double e[6]) {
    const Frame f = boomFace(b, ch);
    const Vec3 dp = p - f.p, dr = cross(f.q.rotate({0, 0, 1}), n) * kAimWeight;
    e[0] = dp.x; e[1] = dp.y; e[2] = dp.z; e[3] = dr.x; e[4] = dr.y; e[5] = dr.z;
}
}

double boomSolve(const BoomSpec& b, BoomPose& ch, const Vec3& p, const Vec3& n, int iters) {
    // Damped least squares, in natural units (radians, metres) so the steps are balanced
    const double unit[kN] = {kDeg, kDeg, b.extLength, kDeg, kDeg};   // natural units per channel unit
    for (int it = 0; it < iters; ++it) {
        double e0[6];
        residual(b, ch, p, n, e0);
        double J[6][kN];
        for (int k = 0; k < kN; ++k) {
            BoomPose c = ch;
            double h = k == kExtension ? 0.002 : 0.2;   // channel units, stepping inward at a limit (a joint clamps there)
            if (ch[size_t(k)] + h > b.hi[size_t(k)]) h = -h;
            c[size_t(k)] += h;
            double e1[6];
            residual(b, c, p, n, e1);
            for (int r = 0; r < 6; ++r) J[r][k] = -(e1[r] - e0[r]) / (h * unit[k]);   // d(face)/d(param): the residual falls as the face moves
        }
        double A[kN][kN + 1] = {};
        for (int i = 0; i < kN; ++i) {
            for (int j = 0; j < kN; ++j) { double s = 0; for (int r = 0; r < 6; ++r) s += J[r][i] * J[r][j]; A[i][j] = s; }
            A[i][i] += 1e-3;
            double s = 0; for (int r = 0; r < 6; ++r) s += J[r][i] * e0[r];
            A[i][kN] = s;
        }
        for (int i = 0; i < kN; ++i) {   // Gaussian elimination with partial pivoting
            int piv = i;
            for (int r = i + 1; r < kN; ++r) if (std::fabs(A[r][i]) > std::fabs(A[piv][i])) piv = r;
            for (int c = 0; c <= kN; ++c) std::swap(A[i][c], A[piv][c]);
            for (int r = 0; r < kN; ++r) {
                if (r == i || A[i][i] == 0) continue;
                const double f = A[r][i] / A[i][i];
                for (int c = i; c <= kN; ++c) A[r][c] -= f * A[i][c];
            }
        }
        for (int k = 0; k < kN; ++k) {
            double dx = A[k][k] != 0 ? A[k][kN] / A[k][k] / unit[k] : 0;   // back to channel units
            const double cap = k == kExtension ? 0.25 : 25;
            dx = std::clamp(dx, -cap, cap);
            ch[size_t(k)] = std::clamp(ch[size_t(k)] + dx, b.lo[size_t(k)], b.hi[size_t(k)]);
        }
    }
    return norm(p - boomFace(b, ch).p);
}

double boomRollError(const Quat& mine, const Quat& theirs) {
    const Vec3 v = mine.conj().rotate(theirs.rotate({1, 0, 0}));   // their X in our face's frame: mated, it is our -X
    double a = std::atan2(-v.y, -v.x) / kDeg;
    a = std::fmod(a, 120.0);
    if (a > 60) a -= 120;
    if (a <= -60) a += 120;
    return a;
}

namespace {
void moveToward(const BoomSpec& b, BoomPose& ch, const BoomPose& want, double dt, double factor) {
    for (int k = 0; k < kBoomChannels; ++k) {
        const double rate = (k == kExtension ? kBoomExtendRate : kBoomTurnRate) * factor * dt;
        ch[size_t(k)] = std::clamp(ch[size_t(k)] + std::clamp(want[size_t(k)] - ch[size_t(k)], -rate, rate), b.lo[size_t(k)], b.hi[size_t(k)]);
    }
}
}

BoomEvents stepBoom(const BoomSpec& b, BoomState& s, const BoomPartner& pt, double dt) {
    BoomEvents ev;
    const Frame me = boomFace(b, s.ch);
    const double dist = pt.valid ? norm(pt.face.p - me.p) : 1e30;
    switch (s.phase) {
    case BoomState::Phase::Free:
        moveToward(b, s.ch, s.extended ? b.out : b.stowed, dt, 1);
        if (s.extended && pt.valid && dist < kCaptureRange && norm(pt.relVel) < kCaptureSpeed) {
            s.phase = BoomState::Phase::Capture;
            s.gap = dist;
            s.partner = pt.id; s.partnerPort = pt.port;
            s.rollErr = boomRollError(me.q, pt.face.q);
            ev.captured = true;
        }
        break;
    case BoomState::Phase::Capture:
    case BoomState::Phase::Locked: {
        if (!pt.valid || pt.id != s.partner || pt.port != s.partnerPort) { s.phase = BoomState::Phase::Recover; s.apart = 0; ev.lost = true; break; }
        if (s.phase == BoomState::Phase::Capture) s.gap = std::max(0.0, s.gap - kPullSpeed * dt);
        const Vec3 n = pt.face.q.rotate({0, 0, 1});
        BoomPose want = s.ch;
        boomSolve(b, want, pt.face.p + n * (s.phase == BoomState::Phase::Locked ? 0.0 : s.gap), n * -1.0);
        s.rollErr = boomRollError(boomFace(b, want).q, pt.face.q);
        want[kTipRoll] = std::clamp(want[kTipRoll] + s.rollErr, b.lo[kTipRoll], b.hi[kTipRoll]);
        moveToward(b, s.ch, want, dt, kBoomFastFactor);
        const Frame f = boomFace(b, s.ch);
        const double d = norm(pt.face.p - f.p);
        s.rollErr = boomRollError(f.q, pt.face.q);
        if (s.phase == BoomState::Phase::Capture) {
            if (d > kCaptureRange * 1.5) { s.phase = BoomState::Phase::Recover; s.apart = 0; ev.lost = true; break; }   // pulled out of the magnets' hold
            if (s.gap <= kSnapGap && d < kSnapGap + 0.05 && std::fabs(s.rollErr) < kRollTolerance) { s.phase = BoomState::Phase::Locked; s.gap = 0; ev.locked = true; }
        } else s.strain = d;
        break;
    }
    case BoomState::Phase::Recover:
        s.apart = dist > kRecoverApart ? s.apart + dt : 0;
        if (s.apart >= kRecoverTime) { s.phase = BoomState::Phase::Free; s.partner = s.partnerPort = -1; }
        break;
    }
    return ev;
}

} // namespace sj
