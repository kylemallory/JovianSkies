#pragma once
// The resupply boom (design note "Refuelling 2b"): a telescoping arm with a hinge at each end (swivel, bend) and a magnetic
// coupling that rolls on its neck. Every ship can carry one; two couplings within 1 m pull together and lock at 0.1 m.
//
// BoomSpec is the boom's chain of joints exactly as the ship file builds it (the assets layer copies each moving group's
// frame and joint), so the face computed here is where the mesh draws it. BoomState is one boom's pose and what it is doing.

#include "core/Math.h"

#include <array>
#include <vector>

namespace sj {

enum BoomCh { kBaseSwivel, kBaseBend, kExtension, kTipSwivel, kTipBend, kTipRoll, kBoomChannels };
using BoomPose = std::array<double, kBoomChannels>;   // channel values: degrees, and extension 0..1
const char* boomChannelName(int ch);                    // "boom.base_swivel" ...

struct Frame {   // a rigid placement: v maps to p + q.rotate(v)
    Vec3 p;
    Quat q;
    Frame operator*(const Frame& b) const { return {p + q.rotate(b.p), q * b.q}; }
    Vec3 map(const Vec3& v) const { return p + q.rotate(v); }
};

struct BoomLink {
    Frame base;                  // this link's frame in the previous one's, before its joint
    int type = 0;                // 0 fixed, 1 revolute (deg about axis through pivot), 2 prismatic (m along axis)
    Vec3 axis{0, 0, 1}, pivot;
    int channel = -1;            // BoomCh
    double scale = 1, offset = 0, min = -1e30, max = 1e30;   // joint value = channel * scale + offset, clamped
};

struct BoomSpec {
    Frame root;                  // the first link's parent, body frame
    std::vector<BoomLink> links;
    Frame face;                  // the coupling's face in the last link's frame (+Z out of the face)
    int port = -1;               // index into ShipSpec::ports: the port at the face
    BoomPose stowed{}, out{};    // poses: stowed, and out (a fighter's straight ahead, a supplier's presented)
    BoomPose lo{}, hi{};         // channel limits
    double extLength = 1;        // m the telescope adds from 0 to 1
    // A carriage (design note "The resupply boom stows inside the hull, on a carriage"): m it slides the boom out through
    // the hull before the boom may move, and back once it is stowed. 0: none, the boom is mounted on the hull. root is the
    // carriage fully out.
    double carriage = 0;
    bool present() const { return !links.empty(); }
};

Frame boomFace(const BoomSpec& b, const BoomPose& ch);   // the face, body frame
Vec3 boomMount(const BoomSpec& b);                       // where it pivots on the hull (its first moving joint), body frame
// How far its face reaches from the mount with the boom straight (tip joints at zero), the telescope at ext (0..1), m
double boomStraightReach(const BoomSpec& b, double ext);
BoomPose boomBlend(const BoomSpec& b, double f);          // stowed (0) to out (1)
// Moves ch (from where it is, so a swivel near straight never spins) to put the face at p facing along n (body frame).
// Returns how far short the face stays, m (out of reach, or a hinge at its limit).
double boomSolve(const BoomSpec& b, BoomPose& ch, const Vec3& p, const Vec3& n, int iters = 6, double aimWeight = 1.0);   // aimWeight: m worth a radian of aim
// Degrees to turn our coupling's roll so its petals meet theirs (they mate face to face, one turned 180 about Y; the petals
// repeat every 120 degrees): in (-60, 60].
double boomRollError(const Quat& mine, const Quat& theirs);

inline constexpr double kBoomRate = 40;         // kg/s of water between two pilots' booms (their ports name no rate; a tanker's 40)
inline constexpr double kCaptureRange = 1.0;    // m between faces: the magnets take hold
inline constexpr double kCaptureSpeed = 0.5;    // m/s: faster than this and they don't
inline constexpr double kPullSpeed = 0.25;      // m/s the magnets close the gap
inline constexpr double kSnapGap = 0.1;         // m: they snap and lock
inline constexpr double kPetalGap = 0.096;      // m: the petals first meet (the roll must be true by then)
inline constexpr double kRollTolerance = 1.0;   // deg: locked, the petals fit only this close
inline constexpr double kRecoverApart = 1.0;    // m apart...
inline constexpr double kRecoverTime = 3.0;     // ...for this long, and a free boom straightens back
inline constexpr double kCarriageSpeed = 0.4;   // m/s a carriage slides
inline constexpr const char* kCarriageChannel = "boom.carriage";
inline constexpr double kBoomTurnRate = 30;     // deg/s, free
inline constexpr double kBoomExtendRate = 0.25; // per s, free (0..1)
inline constexpr double kBoomFastFactor = 2;    // reaching for a coupling, the joints may move this much faster
inline constexpr double kMeetStep = 0.15;        // m: locked with another pilot, how far ahead of their face ours aims on the way to the meeting point
inline constexpr double kBoomRampTime = 0.5;    // s from still to full rate (and back): no joint starts or stops at once
inline constexpr double kBoomFaceSpeed = 1.5;   // m/s the coupling may move from any one joint (free; times kBoomFastFactor reaching):
                                                // a long pole's base turns slowly, the short tip joints quickly
inline constexpr double kCaptureCone = 25;      // deg off face to face: further off and the magnets don't take hold
inline constexpr double kLockAim = 2;           // deg: the couplings lock only this near face to face
inline constexpr double kPresentRange = 75;     // m: a supplier's boom comes out for a pilot this close who has it targeted
inline constexpr double kTrackRange = 5;        // m: within this the couplings turn to face each other (the alignment zone)
inline constexpr double kJoinSpeed = 0.5;       // m/s: locked, the joined couplings move onto the line between the mounts this fast...
inline constexpr double kJoinTurn = 10;         // ...turning at most this, deg/s
// Where a coupling in the alignment zone turns to face (myZ, otherZ: the two couplings' facings; line: unit, from ours to
// theirs). At the zone's edge, toward the other coupling; closing in, more and more along a shared axis halfway between
// the two facings, so each turns only half the difference and side-by-side couplings come face to face
Vec3 boomFacingGoal(const Vec3& line, const Vec3& myZ, const Vec3& otherZ, double dist);
inline constexpr double kAlignProgress = 2;    // deg/s a coupling must be coming round by to not count as stuck
inline constexpr double kTooCloseBehind = 1.5;  // m their coupling may be behind ours before it is TOO CLOSE
inline constexpr double kAlignTolerance = 8;    // deg: a coupling in the zone facing the other's this far off...
inline constexpr double kTurnInPlace = 0.15;    // aim weight (m per radian) turning to face: the coupling stays put, turning what it can
inline constexpr double kAlignTime = 1.5;       // ...for this long can't turn that far (time enough to swing): misaligned
inline constexpr double kTrackLimit = 60;       // deg it turns from its out pose to do so, at most

double boomAimError(const Quat& mine, const Quat& theirs);   // deg between our face's +Z and their face's -Z (0: face to face)
// A supplier's boom (tankers, the depot): stowed until a pilot wants it, then out. Within kTrackRange its coupling turns to
// point at the receiver's; once the magnets hold one, it moves halfway to it and turns to split the angle.
struct SupplierBoom {
    BoomPose ch{}, vel{};       // pose, and each joint's rate (per s)
    bool out = false;           // wanted out (coming out or out)
    bool presented = false;     // has reached its out pose: it can be coupled (stays so while it moves for one)
    bool reaching = false;      // moving for a coupling (pointing at it, or meeting it)
    bool held = false;          // a coupling is held on it (captured or locked)
};
// target: where its face should go and face (+Z), in its body frame; null: its out pose (or stowed).
// While it isn't held it turns in place (kTurnInPlace): facing a coupling, it doesn't swing the whole pole to do it.
void stepSupplierBoom(const BoomSpec& b, SupplierBoom& s, bool wantOut, const Frame* target, double dt);
double boomDeployed(const BoomSpec& b, const BoomPose& ch);   // 0 stowed .. 1 out
// Its carriage is fully out (or it has none): only then may the boom move from its stowed pose
inline bool boomCarriageOut(const BoomSpec& b, double carriage) { return b.carriage <= 0 || carriage >= 1; }

struct BoomState {
    enum class Phase { Free, Capture, Locked, Recover };
    BoomPose ch{}, vel{};        // pose, and each joint's rate (per s)
    double carriage = 0, carriageVel = 0;   // a carriage: 0 in, 1 out (and per s)
    bool extended = false;       // the pilot wants it out
    Phase phase = Phase::Free;
    double gap = 0;              // m the magnets hold the faces apart (Capture)
    double apart = 0;            // s more than kRecoverApart from the partner (Recover)
    double strain = 0;           // m the face falls short of the partner's (Locked: the line takes the rest)
    double rollErr = 0;          // deg
    double aimErr = 0;           // deg off face to face (the nearest supplier coupling, or the partner's)
    double ourPoint = 0, theirPoint = 0;   // deg each coupling's facing is off the line to the other's (in the alignment zone)
    double ourOff = 0, theirOff = 0;       // s each has been more than kAlignTolerance off
    bool ourMisaligned = false, theirMisaligned = false;   // can't turn to face the other (joint limits)
    int partner = -1, partnerPort = -1;
};

// The coupling we might mate with, in our body frame.
struct BoomPartner {
    bool valid = false;
    int id = -1, port = -1;
    Frame face;
    Vec3 relVel;                 // its face's velocity less ours, m/s
    bool tracking = false;       // its coupling is turned to point at ours (within kTrackRange)
    // Locked with another pilot's boom: where our face goes (our body frame, +Z toward theirs), on the line between the two
    // mounts. Both sides work it out from the same geometry, so the two faces meet there rather than chase each other.
    bool meet = false;
    Frame meetFace;
};
struct BoomEvents { bool captured = false, locked = false, lost = false; };

// One step: free booms move to their pose; within range and slow enough the magnets capture, pull the faces together while
// the roll turns true, and lock. Unlocking is the caller's (the link breaking or letting go): set phase Recover.
BoomEvents stepBoom(const BoomSpec& b, BoomState& s, const BoomPartner& partner, double dt);

} // namespace sj
