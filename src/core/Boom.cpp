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

Vec3 boomMount(const BoomSpec& b) {
    Frame f = b.root;
    for (const BoomLink& l : b.links) {
        f = f * l.base;
        if (l.type != 0 && l.channel >= 0) return f.map(l.type == 1 ? l.pivot : Vec3{});
    }
    return f.p;
}

double boomStraightReach(const BoomSpec& b, double ext) {
    BoomPose c{};
    c[kExtension] = ext;
    return norm(boomFace(b, c).p - boomMount(b));
}

Vec3 boomFacingGoal(const Vec3& line, const Vec3& myZ, const Vec3& otherZ, double dist) {
    const double f = std::clamp((dist - kCaptureRange) / (kTrackRange - kCaptureRange), 0.0, 1.0);
    const Vec3 axis = normalized(myZ - otherZ, line);   // ours along it, theirs against it
    return normalized(line * f + axis * (1 - f), line);
}

BoomPose boomBlend(const BoomSpec& b, double f) {
    BoomPose p;
    for (int k = 0; k < kBoomChannels; ++k) p[size_t(k)] = b.stowed[size_t(k)] + (b.out[size_t(k)] - b.stowed[size_t(k)]) * std::clamp(f, 0.0, 1.0);
    return p;
}

namespace {
constexpr double kSwivelCalm = 6;   // deg of bend within which a swivel is held back
constexpr int kN = 5;               // solved: both hinges and the telescope (the roll is matched separately)

void residual(const BoomSpec& b, const BoomPose& ch, const Vec3& p, const Vec3& n, double e[6], double aimWeight) {
    const Frame f = boomFace(b, ch);
    const Vec3 dp = p - f.p, dr = cross(f.q.rotate({0, 0, 1}), n) * aimWeight;
    e[0] = dp.x; e[1] = dp.y; e[2] = dp.z; e[3] = dr.x; e[4] = dr.y; e[5] = dr.z;
}
}

double boomSolve(const BoomSpec& b, BoomPose& ch, const Vec3& p, const Vec3& n, int iters, double aimWeight) {
    // Damped least squares, in natural units (radians, metres) so the steps are balanced
    const double unit[kN] = {kDeg, kDeg, b.extLength, kDeg, kDeg};   // natural units per channel unit
    for (int it = 0; it < iters; ++it) {
        double e0[6];
        residual(b, ch, p, n, e0, aimWeight);
        double J[6][kN];
        for (int k = 0; k < kN; ++k) {
            BoomPose c = ch;
            double h = k == kExtension ? 0.002 : 0.2;   // channel units, stepping inward at a limit (a joint clamps there)
            if (ch[size_t(k)] + h > b.hi[size_t(k)]) h = -h;
            c[size_t(k)] += h;
            double e1[6];
            residual(b, c, p, n, e1, aimWeight);
            for (int r = 0; r < 6; ++r) J[r][k] = -(e1[r] - e0[r]) / (h * unit[k]);   // d(face)/d(param): the residual falls as the face moves
        }
        double A[kN][kN + 1] = {};
        for (int i = 0; i < kN; ++i) {
            for (int j = 0; j < kN; ++j) { double s = 0; for (int r = 0; r < 6; ++r) s += J[r][i] * J[r][j]; A[i][j] = s; }
            A[i][i] += 1e-3;
            // A swivel whose bend is near straight barely moves the face: held still there (the bend goes through zero
            // instead), or it spins round to no purpose
            if (i == kBaseSwivel || i == kTipSwivel) {
                const double near = std::max(0.0, 1 - std::fabs(ch[size_t(i + 1)]) / kSwivelCalm);
                A[i][i] += 0.1 * near * near;
            }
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

double boomAimError(const Quat& mine, const Quat& theirs) {
    return std::acos(std::clamp(-dot(mine.rotate({0, 0, 1}), theirs.rotate({0, 0, 1})), -1.0, 1.0)) / kDeg;
}

double boomDeployed(const BoomSpec& b, const BoomPose& ch) {
    double f = 1;
    for (int k = 0; k < kBoomChannels; ++k) {
        const double span = std::fabs(b.out[size_t(k)] - b.stowed[size_t(k)]);
        if (span > 1e-9) f = std::min(f, 1 - std::fabs(ch[size_t(k)] - b.out[size_t(k)]) / span);
    }
    return std::clamp(f, 0.0, 1.0);
}

namespace {
// Each joint toward its wanted value: up to its rate, gaining or losing at most rate / kBoomRampTime per second, and slowing in
// time to stop there or at its limit (a real boom can't start or stop at once; a sudden jerk would shear the pole). A joint's
// rate is also held to what moves the coupling kBoomFaceSpeed: its lever (metres of face travel per unit) sets it.
void moveToward(const BoomSpec& b, BoomPose& ch, BoomPose& vel, const BoomPose& want, double dt, double factor) {
    const Vec3 f0 = boomFace(b, ch).p;
    double rate[kBoomChannels], goal[kBoomChannels], slowest = 0;
    for (int k = 0; k < kBoomChannels; ++k) {
        const size_t i = size_t(k);
        rate[k] = (k == kExtension ? kBoomExtendRate : kBoomTurnRate) * factor;
        if (k != kTipRoll) {   // the roll turns the face about its own axis: no lever
            BoomPose c = ch;
            const double h = k == kExtension ? 0.002 : 0.2;
            c[i] += c[i] + h > b.hi[i] ? -h : h;
            const double lever = norm(boomFace(b, c).p - f0) / h;   // m per channel unit
            if (lever > 1e-6) rate[k] = std::min(rate[k], kBoomFaceSpeed * factor / lever);
        }
        goal[k] = std::clamp(want[i], b.lo[i], b.hi[i]);   // never aim past a limit: it stops there in time
        if (k != kTipRoll) slowest = std::max(slowest, std::fabs(goal[k] - ch[i]) / rate[k]);
    }
    for (int k = 0; k < kBoomChannels; ++k) {
        const size_t i = size_t(k);
        const double acc = rate[k] / kBoomRampTime;
        const double err = goal[k] - ch[i];
        // Coordinated: every joint (but the roll) paced to arrive with the slowest, so the coupling moves on a straight
        // path rather than one joint finishing first and the face swinging round a curve
        const double cruise = k != kTipRoll && slowest > 1e-9 ? std::max(std::fabs(err) / slowest, 0.05 * rate[k]) : rate[k];
        const double vWant = std::copysign(std::min({cruise, rate[k], std::sqrt(2 * acc * std::fabs(err)), std::fabs(err) / dt}), err);
        vel[i] += std::clamp(vWant - vel[i], -acc * dt, acc * dt);
        ch[i] += vel[i] * dt;
        if (ch[i] < b.lo[i] || ch[i] > b.hi[i]) { ch[i] = std::clamp(ch[i], b.lo[i], b.hi[i]); vel[i] = 0; }
    }
}
}

void stepSupplierBoom(const BoomSpec& b, SupplierBoom& s, bool wantOut, const Frame* target, double dt) {
    s.out = wantOut;
    if (!wantOut) s.presented = s.held = false;
    s.reaching = wantOut && s.presented && target;
    BoomPose want = wantOut ? b.out : b.stowed;
    if (s.reaching) {
        want = s.ch;
        boomSolve(b, want, target->p, target->q.rotate({0, 0, 1}), 6, s.held ? 1.0 : kTurnInPlace);
        want[kTipRoll] = s.ch[kTipRoll];   // the receiver turns its coupling to fit
    }
    moveToward(b, s.ch, s.vel, want, dt, s.reaching ? kBoomFastFactor : 1);
    if (wantOut && !s.presented) {
        bool there = true;
        for (int k = 0; k < kBoomChannels; ++k)
            there = there && std::fabs(s.ch[size_t(k)] - b.out[size_t(k)]) < (k == kExtension ? 0.005 : 0.5) && std::fabs(s.vel[size_t(k)]) < (k == kExtension ? 0.01 : 1);
        s.presented = there;
    }
}

namespace {
bool atPose(const BoomSpec& b, const BoomPose& ch, const BoomPose& vel, const BoomPose& want) {
    for (int k = 0; k < kBoomChannels; ++k) {
        const size_t i = size_t(k);
        if (std::fabs(ch[i] - std::clamp(want[i], b.lo[i], b.hi[i])) > (k == kExtension ? 0.005 : 0.5) || std::fabs(vel[i]) > (k == kExtension ? 0.01 : 1)) return false;
    }
    return true;
}
// The carriage toward want (0 in, 1 out) at kCarriageSpeed, ramping as the joints do and stopping at its ends
void slideCarriage(const BoomSpec& b, BoomState& s, double want, double dt) {
    const double rate = kCarriageSpeed / b.carriage, acc = rate / kBoomRampTime, err = want - s.carriage;
    const double vWant = std::copysign(std::min({rate, std::sqrt(2 * acc * std::fabs(err)), std::fabs(err) / dt}), err);
    s.carriageVel += std::clamp(vWant - s.carriageVel, -acc * dt, acc * dt);
    s.carriage += s.carriageVel * dt;
    if (std::fabs(want - s.carriage) < 1e-4 && std::fabs(s.carriageVel) < 0.01) { s.carriage = want; s.carriageVel = 0; }
    if (s.carriage <= 0 || s.carriage >= 1) { s.carriage = std::clamp(s.carriage, 0.0, 1.0); s.carriageVel = 0; }
}
}

BoomEvents stepBoom(const BoomSpec& b, BoomState& s, const BoomPartner& pt, double dt) {
    BoomEvents ev;
    if (b.carriage > 0 && s.phase == BoomState::Phase::Free) {
        // Out: the carriage first, the boom held stowed. In: the boom stows first, and only then does the carriage go back.
        const double want = s.extended || !atPose(b, s.ch, s.vel, b.stowed) ? 1.0 : 0.0;
        slideCarriage(b, s, want, dt);
        if (!boomCarriageOut(b, s.carriage)) {
            moveToward(b, s.ch, s.vel, b.stowed, dt, 1);
            s.ourOff = s.theirOff = s.ourPoint = s.theirPoint = 0;
            s.ourMisaligned = s.theirMisaligned = false;
            return ev;
        }
    }
    const Frame me = boomFace(b, s.ch);
    const double dist = pt.valid ? norm(pt.face.p - me.p) : 1e30;
    switch (s.phase) {
    case BoomState::Phase::Free:
        if (s.extended && pt.valid && dist < kTrackRange && dist > 0.05) {
            // The alignment zone: our coupling stays where it rests and turns to face theirs (theirs does the same)
            BoomPose want = s.ch;
            boomSolve(b, want, boomFace(b, b.out).p, boomFacingGoal((pt.face.p - me.p) / dist, me.q.rotate({0, 0, 1}), pt.face.q.rotate({0, 0, 1}), dist), 6, kTurnInPlace);
            want[kTipRoll] = s.ch[kTipRoll];
            moveToward(b, s.ch, s.vel, want, dt, 1);
        } else moveToward(b, s.ch, s.vel, s.extended ? b.out : b.stowed, dt, 1);
        if (pt.valid) s.aimErr = boomAimError(me.q, pt.face.q);
        // Each coupling's facing against the line to the other: off too long and it can't turn that far
        if (s.extended && pt.valid && dist < kTrackRange && dist > 0.05) {
            const Vec3 line = (pt.face.p - me.p) / dist, myZ = me.q.rotate({0, 0, 1}), theirZ = pt.face.q.rotate({0, 0, 1});
            const double ourWas = s.ourPoint, theirWas = s.theirPoint;
            s.ourPoint = std::acos(std::clamp(dot(myZ, boomFacingGoal(line, myZ, theirZ, dist)), -1.0, 1.0)) / kDeg;
            s.theirPoint = std::acos(std::clamp(dot(theirZ, boomFacingGoal(line * -1.0, theirZ, myZ, dist)), -1.0, 1.0)) / kDeg;
            // Off, and not still coming round: only that counts toward MISALIGNED
            const bool ourTurning = ourWas - s.ourPoint > kAlignProgress * dt, theirTurning = theirWas - s.theirPoint > kAlignProgress * dt;
            s.ourOff = s.ourPoint > kAlignTolerance && !ourTurning ? s.ourOff + dt : 0;
            s.theirOff = s.theirPoint > kAlignTolerance && !theirTurning ? s.theirOff + dt : 0;
        } else s.ourOff = s.theirOff = s.ourPoint = s.theirPoint = 0;
        s.ourMisaligned = s.ourOff > kAlignTime;
        s.theirMisaligned = s.theirOff > kAlignTime;
        if (s.extended && pt.valid && dist < kCaptureRange && norm(pt.relVel) < kCaptureSpeed && s.aimErr < kCaptureCone) {
            s.phase = BoomState::Phase::Capture;
            s.ourMisaligned = s.theirMisaligned = false; s.ourOff = s.theirOff = 0;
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
        // Ours goes face to face with theirs, the gap apart (theirs meanwhile comes halfway and turns to split the angle)
        const double gap = s.phase == BoomState::Phase::Locked ? 0.0 : s.gap;
        BoomPose want = s.ch;
        const Vec3 n = pt.face.q.rotate({0, 0, 1});
        if (pt.meet && s.phase == BoomState::Phase::Locked) {
            // Both faces travel to the meeting point together: ours aims at theirs as it is, a step on toward the meeting
            // point, and theirs does the same. Aiming straight there would race two booms along their own paths at their
            // own paces, and the faces (locked together) would be pulled apart on the way.
            const Vec3 toMeet = pt.meetFace.p - pt.face.p;
            const double far = norm(toMeet);
            const Vec3 goal = far > kMeetStep ? pt.face.p + toMeet * (kMeetStep / far) : pt.meetFace.p;
            boomSolve(b, want, goal, pt.meetFace.q.rotate({0, 0, 1}));
        }
        else boomSolve(b, want, pt.face.p + n * gap, n * -1.0);
        s.rollErr = boomRollError(boomFace(b, want).q, pt.face.q);
        want[kTipRoll] = std::clamp(want[kTipRoll] + s.rollErr, b.lo[kTipRoll], b.hi[kTipRoll]);
        moveToward(b, s.ch, s.vel, want, dt, kBoomFastFactor);
        const Frame f = boomFace(b, s.ch);
        const double d = norm(pt.face.p - f.p);
        s.rollErr = boomRollError(f.q, pt.face.q);
        s.aimErr = boomAimError(f.q, pt.face.q);
        if (s.phase == BoomState::Phase::Capture) {
            if (d > kCaptureRange * 1.5) { s.phase = BoomState::Phase::Recover; s.apart = 0; ev.lost = true; break; }   // pulled out of the magnets' hold
            if (s.gap <= kSnapGap && d < kSnapGap + 0.05 && std::fabs(s.rollErr) < kRollTolerance && s.aimErr < kLockAim) { s.phase = BoomState::Phase::Locked; s.gap = 0; ev.locked = true; }
        } else s.strain = d;
        break;
    }
    case BoomState::Phase::Recover:
        moveToward(b, s.ch, s.vel, s.ch, dt, 1);   // coming to a stop where it is (not all at once)
        s.apart = dist > kRecoverApart ? s.apart + dt : 0;
        if (s.apart >= kRecoverTime) { s.phase = BoomState::Phase::Free; s.partner = s.partnerPort = -1; }
        break;
    }
    return ev;
}

} // namespace sj
