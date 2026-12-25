#include "app/GameWindow.h"

#include "core/Constants.h"

#include <QCursor>
#include <QHostInfo>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QTimer>
#include <QWheelEvent>

#include <array>

using namespace sj;

namespace {
constexpr double kStep = 1.0 / 240.0;      // physics step
constexpr double kDustBox = 400.0;         // dust cube edge, m
constexpr int kDustCount = 1800;
constexpr double kMouseSens = 0.0022;      // rad per pixel
constexpr double kKeyAimRate = 70 * kDeg;  // rad/s
// Neck limits for free-look (pod frame). Pitch is positive looking down.
constexpr double kHeadYawMax = 110 * kDeg, kHeadPitchDown = 80 * kDeg, kHeadPitchUp = 65 * kDeg;
QString fmt1(double v) { return QString::number(v, 'f', 1); }
constexpr double kDetectRange = 30000, kAcquireRange = 8000;
} // namespace

GameWindow::GameWindow(const Options& opt) : opt_(opt), cockpit_(opt.cockpit), help_(opt.help) {
    setTitle("Jovian Skies");
    {   // Ship assets: embedded, or from disk with --assets (for iterating on parts in Blender)
        const QString root = opt.assets.isEmpty() ? QStringLiteral(":/assets") : opt.assets;
        lib_.load(root);
        for (const QString& e : lib_.errors()) qCritical("assets: %s", qPrintable(e));
        for (const QString& w : lib_.warnings()) qWarning("assets: %s", qPrintable(w));
        qInfo("assets: %d parts, %zu ships, %d materials from %s", lib_.partCount(), lib_.ships().size(),
              int(lib_.materials().size()), qPrintable(root));
    }
    if (opt.hangar) {
        hangar_ = true;
        cockpit_ = false;
        const auto ships = lib_.ships();
        for (size_t i = 0; i < ships.size(); ++i) if (ships[i]->def->id == opt.ship) hangarIdx_ = int(i);
        hangarSkin_ = std::max(0, opt.skin);
        if (const auto* m = hangarShip()) chaseDist_ = m->radius * 2.4;
        orbitYaw_ = opt.orbitYawDeg * kDeg;
    }
    QRandomGenerator rng(11);
    for (int i = 0; i < kDustCount; ++i)
        dust_.push_back({rng.generateDouble() * kDustBox, rng.generateDouble() * kDustBox, rng.generateDouble() * kDustBox});
    for (QChar ch : opt.hold.toUpper()) keys_.insert(ch.unicode());
    headYaw_ = opt.headYawDeg * kDeg;
    orbitYaw_ = opt.orbitYawDeg * kDeg;
    world_.targetStartRange = opt.targetRange;
    world_.localFaction = std::clamp(opt.faction, 0, kFactionCount - 1);
    world_.dronesEnabled = opt.drones;
    world_.dronesPassive = opt.passiveDrones;
    QString name = opt.name;
    if (name.isEmpty()) name = qEnvironmentVariable("USER", QHostInfo::localHostName());
    world_.localName = name.left(24).toStdString();
    world_.reset();
    if (opt.network) {
        net_ = std::make_unique<NetSession>(world_, QString::fromStdString(world_.localName), opt.autoJoin);
        net_->start();
        if (!opt.connect.isEmpty()) {
            const QStringList parts = opt.connect.split(':');
            const QHostInfo info = QHostInfo::fromName(parts[0]);
            QHostAddress addr;
            for (const QHostAddress& a : info.addresses()) if (a.protocol() == QAbstractSocket::IPv4Protocol) { addr = a; break; }
            if (!addr.isNull()) net_->join(addr, parts.size() > 1 ? quint16(parts[1].toUInt()) : quint16(47801));
            else toast("Could not resolve " + parts[0]);
        }
    }
}

GameWindow::~GameWindow() { makeCurrent(); }

void GameWindow::aimAt(const Vec3& dir) {
    const Vec3 Z = normalized(dir);
    Vec3 up = normalized(world_.ship.pos);
    if (std::fabs(dot(up, Z)) > 0.99) up = world_.ship.q.rotate({0, 1, 0});
    const Vec3 X = normalized(cross(up, Z));
    podTarget_ = Quat::fromBasis(X, cross(Z, X), Z);
}

// Pod-local rotations: yaw about +Y (positive turns left), pitch about +X (positive looks down), roll about +Z.
void GameWindow::rotateAim(double yaw, double pitch, double roll) {
    podTarget_ = (podTarget_ * Quat::fromAxisAngle({0, 1, 0}, yaw) * Quat::fromAxisAngle({1, 0, 0}, pitch) *
                  Quat::fromAxisAngle({0, 0, 1}, roll)).normalized();
}

Quat GameWindow::headQuat() const {
    if (headReturning_) return headReturn_;
    return Quat::fromAxisAngle({0, 1, 0}, headYaw_) * Quat::fromAxisAngle({1, 0, 0}, headPitch_);
}

// Turn the head within the neck limits; whatever exceeds them turns the pod (the gimbal keeps going).
void GameWindow::turnHead(double dyaw, double dpitch) {
    headReturning_ = false;
    const double y = headYaw_ + dyaw, p = headPitch_ + dpitch;
    headYaw_ = std::clamp(y, -kHeadYawMax, kHeadYawMax);
    headPitch_ = std::clamp(p, -kHeadPitchUp, kHeadPitchDown);
    const double overYaw = y - headYaw_, overPitch = p - headPitch_;
    if (overYaw != 0 || overPitch != 0) rotateAim(overYaw, overPitch, 0);
}

// Alt released: the view direction becomes the aim; the pod and body swing to it while the
// camera holds the view (the head offset unwinds as the pod catches up).
void GameWindow::endFreeLook() {
    if (headYaw_ == 0 && headPitch_ == 0) return;
    podTarget_ = (world_.ship.qPod * headQuat()).normalized();
    headYaw_ = headPitch_ = 0;
    headReturning_ = true;
    headReturn_ = world_.ship.qPod.conj() * podTarget_;
}

void GameWindow::setCaptured(bool on) {
    captured_ = on;
    setCursor(on ? Qt::BlankCursor : Qt::ArrowCursor);
    setMouseGrabEnabled(on);
    if (on) QCursor::setPos(screen(), mapToGlobal(QPoint(width() / 2, height() / 2)));
    if (!on) { mouseFire_ = false; if (keys_.contains(Qt::Key_Alt)) { keys_.remove(Qt::Key_Alt); endFreeLook(); } }
}

void GameWindow::initializeGL() {
    renderer_.init(&lib_);
    clock_.start();
}

void GameWindow::toast(const QString& text, double seconds) {
    toasts_.push_back({text, lastT_ + seconds});
    if (toasts_.size() > 5) toasts_.erase(toasts_.begin());
}

void GameWindow::say(VoiceLine line, bool urgent, const QString& text) {
    audio_.say(line, urgent);
    if (!text.isEmpty()) toast(text);
}

Controls GameWindow::buildControls(double dt) {
    double yaw = 0, pitch = 0, roll = 0;
    if (keys_.contains(Qt::Key_Left)) yaw += kKeyAimRate * dt;
    if (keys_.contains(Qt::Key_Right)) yaw -= kKeyAimRate * dt;
    if (keys_.contains(Qt::Key_Up)) pitch -= kKeyAimRate * dt;
    if (keys_.contains(Qt::Key_Down)) pitch += kKeyAimRate * dt;
    if (keys_.contains(Qt::Key_Q)) roll -= kKeyAimRate * dt;
    if (keys_.contains(Qt::Key_E)) roll += kKeyAimRate * dt;
    if (yaw || pitch || roll) rotateAim(yaw, pitch, roll);

    Controls c;
    c.podTarget = podTarget_;
    Vec3 cmd{};
    if (keys_.contains(Qt::Key_W)) cmd.z += 1;
    if (keys_.contains(Qt::Key_S)) cmd.z -= 1;
    if (keys_.contains(Qt::Key_A)) cmd.x += 1;
    if (keys_.contains(Qt::Key_D)) cmd.x -= 1;
    if (keys_.contains(Qt::Key_R)) cmd.y += 1;
    if (keys_.contains(Qt::Key_F)) cmd.y -= 1;
    c.thrustCmd = cmd;
    if (keys_.contains(Qt::Key_B)) {
        // Velocity assist: thrust against the relative velocity, easing off as it approaches zero.
        const Vec3 v = world_.relativeVelocity(ref_);
        const double vm = norm(v);
        if (vm > 0.2) {
            c.useWorldThrust = true;
            c.thrustWorld = -v;
            c.maxAccel = std::max(0.3, vm / 1.5);
        }
    }
    c.fire = keys_.contains(Qt::Key_Space) || mouseFire_;
    c.coilTrigger = coilTrigger_;
    c.gimbalLocked = gimbalLocked_;
    {   // Fire control: converge the guns at the focused target's range when it is near the aim, else 1.5 km.
        const Ship& s = world_.ship;
        const Vec3 toT = world_.focusPos() - s.bodyOrigin();
        const double range = norm(toT);
        convergeRange_ = 1500;
        if (world_.focusAlive() && dot(toT / range, s.podForward()) > std::cos(5 * kDeg)) convergeRange_ = range;
        c.convergeRange = convergeRange_;
    }
    c.radiatorsDeployed = radDeploy_;
    c.exhaustVelocity = exhaustKms_ * 1000;
    return c;
}

CameraState GameWindow::camera() const {
    const Ship& s = world_.ship;
    CameraState cam;
    cam.aspect = float(width()) / std::max(1, height());
    const Vec3 pod = s.bodyOrigin();
    if (hangar_) {   // orbit the showcase ship (it sits at the ship's position, in the ship's frame)
        const Quat qc = s.q * Quat::fromAxisAngle({0, 1, 0}, orbitYaw_ + 2.4) * Quat::fromAxisAngle({1, 0, 0}, orbitPitch_ + 0.3);
        cam.pos = s.pos + qc.rotate({0, 0, -chaseDist_});
        const Vec3 fwd = normalized(s.pos - cam.pos);
        const Vec3 X = normalized(cross(qc.rotate({0, 1, 0}), fwd));
        cam.q = Quat::fromBasis(X, cross(fwd, X), fwd);
        cam.fovDeg = 45;
        if (hud_) cam.pos += X * (0.16 * chaseDist_);   // keep the ship clear of the info panel on the left
        return cam;
    }
    if (cockpit_) {
        const Quat head = headQuat();
        const Quat tilt = Quat::fromAxisAngle({1, 0, 0}, headTilt_.x) * Quat::fromAxisAngle({0, 1, 0}, headTilt_.y) *
                          Quat::fromAxisAngle({0, 0, 1}, headTilt_.z);
        cam.q = (s.qPod * head * tilt).normalized();
        cam.pos = pod + s.qPod.rotate(head.rotate(metis::kEye) + headOff_);
        if (s.tel.burning && world_.self.alive) {   // a little structure-borne shake under thrust
            const double a = 0.0025 * s.tel.throttle;
            auto* r = QRandomGenerator::global();
            cam.pos += Vec3{(r->generateDouble() - 0.5) * a, (r->generateDouble() - 0.5) * a, 0};
        }
        cam.fovDeg = float(fovCockpit_);
    } else {
        const Quat qc = s.qPod * Quat::fromAxisAngle({0, 1, 0}, orbitYaw_) * Quat::fromAxisAngle({1, 0, 0}, orbitPitch_);
        cam.pos = pod + qc.rotate({0, 0.22 * chaseDist_, -chaseDist_});
        const Vec3 fwd = normalized(pod + qc.rotate({0, 0, 4 * chaseDist_}) - cam.pos);
        const Vec3 up = qc.rotate({0, 1, 0});
        const Vec3 X = normalized(cross(up, fwd));
        cam.q = Quat::fromBasis(X, cross(fwd, X), fwd);
        cam.fovDeg = float(fovChase_);
    }
    return cam;
}

void GameWindow::buildOverlays(RenderInput& in, double dt) {
    const Ship& s = world_.ship;
    const Vec3 cam = in.cam.pos;
    auto rel = [&](const Vec3& p) { const Vec3 r = p - cam; return std::array<float, 3>{float(r.x), float(r.y), float(r.z)}; };
    auto line = [&](const Vec3& a, const Vec3& b, float r, float g, float bl, float al) {
        const auto pa = rel(a), pb = rel(b);
        in.lines.push_back({pa[0], pa[1], pa[2], r, g, bl, al});
        in.lines.push_back({pb[0], pb[1], pb[2], r, g, bl, al});
    };

    // Dust: particles at rest in the reference frame, wrapped in a cube around the ship.
    const Vec3 vrel = world_.relativeVelocity(ref_);
    if (!paused_) dustShift_ += vrel * dt;
    const double vm = norm(vrel);
    const Vec3 vdir = vm > 1e-6 ? vrel / vm : Vec3{0, 0, 1};
    const double streak = std::clamp(vm * 0.06, 0.12, 30.0);
    auto wrap = [](double x) { return x - kDustBox * std::floor(x / kDustBox); };
    for (const Vec3& d : dust_) {
        const Vec3 local{wrap(d.x - dustShift_.x) - kDustBox / 2, wrap(d.y - dustShift_.y) - kDustBox / 2, wrap(d.z - dustShift_.z) - kDustBox / 2};
        const Vec3 head = s.pos + local;
        const double dist = norm(head - cam);
        const float fade = float(std::pow(std::max(0.0, 1.0 - dist / (kDustBox * 0.5)), 1.5));
        if (fade <= 0.01f) continue;
        line(head, head + vdir * streak, 0.75f, 0.8f, 0.9f, 0.55f * fade);
    }
    // Projectiles as streaks covering their motion this frame (always visible, at least a few pixels wide).
    const double fdt = std::max(frameDt_, 1.0 / 60);
    // Other pilots are drawn kShooterViewLag in the past (interpolation), so their projectiles are
    // drawn with the same delay: they leave the ship you see. (The host's own drones are not delayed.)
    auto viewLag = [this](int owner) {
        return owner == world_.localId || (world_.authority && isDroneId(owner)) ? 0.0 : kShooterViewLag;
    };
    for (const Bolt& bt : world_.bolts) {
        const double lag = viewLag(bt.owner);
        if (bt.age < lag) continue;
        Bolt b = bt;
        b.pos -= b.vel * lag;
        b.age -= lag;
        const Vec3 rv = b.vel - s.vel;
        const double speed = norm(rv);
        const Vec3 dir = speed > 1e-6 ? rv / speed : Vec3{0, 0, 1};
        const bool slug = b.kind == Weapon::Slug;
        const double len = std::clamp(speed * fdt, slug ? 25.0 : 40.0, slug ? 500.0 : 700.0);
        // Never draw the streak behind the muzzle it left (the firing point, carried along with the shooter).
        const Vec3 muzzleNow = b.origin + b.originVel * b.age;
        const Vec3 tailPt = norm(b.pos - muzzleNow) < len ? muzzleNow : b.pos - dir * len;
        const auto h = rel(b.pos), t = rel(tailPt);
        const float cr = slug ? 1.0f : 0.5f, cg = slug ? 0.72f : 0.82f, cb = slug ? 0.4f : 1.0f;
        in.beams.push_back({t[0], t[1], t[2], h[0], h[1], h[2], cr, cg, cb, 1.0f, slug ? 0.3f : 0.7f, slug ? 3.0f : 4.0f});
        // Ionised trail from the muzzle to the bolt, fading quickly: at 8 shots/s these overlap into a
        // continuous pulsing stream that visibly starts at the guns.
        const double trailLife = slug ? kSlugTrailLife : kPlasmaTrailLife;
        if (b.age < trailLife) {
            const double f = 1.0 - b.age / trailLife;
            const auto m = rel(muzzleNow);
            in.beams.push_back({m[0], m[1], m[2], h[0], h[1], h[2], cr, cg, cb, float(1.1 * std::pow(f, 1.2)), slug ? 0.1f : 0.14f, 3.0f, true});
        }
        // Muzzle flash
        const double flashLife = slug ? 0.09 : 0.05;
        if (b.age < flashLife) {
            const auto m = rel(muzzleNow);
            const double dist = norm(muzzleNow - cam);
            const float k = float(std::clamp(20.0 / std::max(1.0, dist), 0.05, 1.0));
            const float a = float(1.0 - b.age / flashLife);
            in.points.push_back({m[0], m[1], m[2], cr, cg, cb, a, std::max(3.0f, (slug ? 90.0f : 36.0f) * k)});
            in.points.push_back({m[0], m[1], m[2], 1.0f, 1.0f, 1.0f, a, std::max(2.0f, (slug ? 30.0f : 12.0f) * k)});
        }
    }
    // Trails of projectiles that have already hit something or expired
    for (const Tracer& tr : world_.tracers) {
        const bool slug = tr.kind == Weapon::Slug;
        const double age = tr.age - viewLag(tr.owner);
        if (age < 0) continue;
        const double f = 1.0 - age / (slug ? kSlugTrailLife : kPlasmaTrailLife);
        if (f <= 0) continue;
        const Vec3 muzzle = tr.origin + tr.originVel * age;
        Vec3 head = tr.head;
        if (age < tr.deathAge) {   // delayed view: the projectile has not reached its end point yet
            const Vec3 trueMuzzle = tr.origin + tr.originVel * tr.age;
            head = muzzle + (tr.head - trueMuzzle) * (age / tr.deathAge);
            const Vec3 d = normalized(tr.head - trueMuzzle);
            const auto hh = rel(head), tt = rel(head - d * std::min(norm(head - muzzle), slug ? 120.0 : 200.0));
            in.beams.push_back({tt[0], tt[1], tt[2], hh[0], hh[1], hh[2], slug ? 1.0f : 0.5f, slug ? 0.72f : 0.82f, slug ? 0.4f : 1.0f,
                                1.0f, slug ? 0.3f : 0.7f, slug ? 3.0f : 4.0f});
        }
        const auto m = rel(muzzle), h = rel(head);
        in.beams.push_back({m[0], m[1], m[2], h[0], h[1], h[2], slug ? 1.0f : 0.5f, slug ? 0.72f : 0.82f, slug ? 0.4f : 1.0f,
                            float(1.1 * std::pow(f, 1.2)), slug ? 0.1f : 0.14f, 3.0f, true});
    }
    // Explosion debris: hot fragments cooling from yellow-white to dull red
    for (const Debris& d : world_.debris) {
        const float f = float(d.life / d.maxLife);
        const auto p = rel(d.pos);
        in.points.push_back({p[0], p[1], p[2], 1.0f, 0.35f + 0.6f * f, 0.15f + 0.5f * f * f, f, 2.0f + 4.0f * f});
        line(d.pos, d.pos - normalized(d.vel - s.vel) * (2.0 + 6.0 * f), 1.0f, 0.5f * f + 0.2f, 0.15f, 0.6f * f);
    }
    // Chase view: velocity (green) and thrust (cyan) arrows from the pod
    if (!cockpit_ && world_.self.alive) {
        const Vec3 pod = s.bodyOrigin();
        if (vm > 0.05) line(pod, pod + vdir * std::clamp(vm * 0.15, 3.0, 30.0), 0.5f, 0.95f, 0.6f, 0.9f);
        if (s.tel.burning) line(pod, pod + normalized(s.tel.accel) * (3.0 + norm(s.tel.accel) / env::kG0 * 2.5), 0.55f, 0.9f, 1.0f, 0.95f);
        else if (s.tel.hasCmd) line(pod, pod + s.tel.thrustCmdWorld * 10.0, 0.55f, 0.9f, 1.0f, 0.4f);
    }
}

void GameWindow::updateHeadMotion(double dt) {
    if (dt <= 0) return;
    const Ship& s = world_.ship;
    const Quat qi = s.qPod.conj();
    const Vec3 aL = qi.rotate(s.tel.accel);      // thrust acceleration, pod frame (free fall: gravity is not felt)
    const Vec3 wL = qi.rotate(s.wPod);
    const Vec3 alpha = (wL - prevPodRate_) / dt;
    prevPodRate_ = wL;
    auto clampLen = [](Vec3 v, double m) { const double n = norm(v); return n > m ? v * (m / n) : v; };
    const Vec3 offTarget = clampLen(aL * (-0.01 / env::kG0), 0.07);
    Vec3 tiltTarget = alpha * -0.0015 + Vec3{-aL.z / env::kG0 * 0.004, 0, aL.x / env::kG0 * 0.008};
    const double lim = 4 * kDeg;
    tiltTarget = {std::clamp(tiltTarget.x, -lim, lim), std::clamp(tiltTarget.y, -lim, lim), std::clamp(tiltTarget.z, -lim, lim)};
    const double w0 = 14.0, zeta = 0.55;
    for (double t = 0; t < dt; t += 1.0 / 240) {
        const double h = std::min(1.0 / 240, dt - t);
        headOffVel_ += ((offTarget - headOff_) * (w0 * w0) - headOffVel_ * (2 * zeta * w0)) * h;
        headOff_ += headOffVel_ * h;
        headTiltVel_ += ((tiltTarget - headTilt_) * (w0 * w0) - headTiltVel_ * (2 * zeta * w0)) * h;
        headTilt_ += headTiltVel_ * h;
    }
}

void GameWindow::updateAudio(double) {
    const Ship& s = world_.ship;
    const bool alive = world_.self.alive;
    audio_.setDrive(alive && s.tel.burning ? float(0.35 + 0.65 * s.tel.throttle) : 0.0f, float(1.25 - 0.5 * (s.exhaustVel - 50e3) / 250e3));
    // RCS hiss: valve-fast on/off, loudness proportional to total RCS thrust (4 jets at full = 1).
    double rcs = 0;
    for (double lv : s.tel.rcsLevel) rcs += lv;
    audio_.setRcs(alive && rcs > 0.04 ? float(std::clamp(rcs / 4.0, 0.12, 1.0)) : 0.0f);
    audio_.setServo(alive ? float(std::min(1.0, norm(s.wPod) / metis::kPodRate)) : 0.0f);
    const int newShots = world_.shotsFired - seenShots_;
    for (int i = 0; i < std::min(newShots, 3); ++i) audio_.shot();
    if (world_.slugsFired > seenSlugs_) {
        audio_.coilgun();
        headOffVel_ += Vec3{0, 0.05, -0.9};   // recoil jolts the pilot back (pod frame)
        headTiltVel_ += Vec3{-0.25, 0, 0};
    }
    seenShots_ = world_.shotsFired;
    seenSlugs_ = world_.slugsFired;
}

// Focus: the hostile nearest the aim (within 15 degrees); otherwise keep the current one while it lives,
// else the nearest hostile.
void GameWindow::cycleTarget() {
    // Live hostiles, nearest first; T steps to the next one and locks it.
    const Vec3 pod = world_.ship.bodyOrigin();
    std::vector<std::pair<double, int>> list;
    for (const RemoteShip& r : world_.remotes) if (world_.hostile(r.id)) list.push_back({norm(r.pos - pod), r.id});
    if (list.empty()) return;
    std::sort(list.begin(), list.end());
    size_t next = 0;
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].second == world_.focusId && focusLocked_) { next = (i + 1) % list.size(); break; }
    world_.focusId = list[next].second;
    focusLocked_ = true;
    const RemoteShip* r = world_.remote(world_.focusId);
    toast(QString("Target: %1").arg(r ? QString::fromStdString(r->name) : QString("?")), 2.0);
}

void GameWindow::updateFocus() {
    if (focusLocked_ && world_.focusAlive()) return;
    focusLocked_ = false;
    const Ship& s = world_.ship;
    const Vec3 pod = s.bodyOrigin(), F = s.podForward();
    std::vector<std::pair<int, Vec3>> hostiles;
    for (const RemoteShip& r : world_.remotes) if (world_.hostile(r.id)) hostiles.push_back({r.id, r.pos});
    int best = -999;
    double bestCos = std::cos(15 * kDeg);
    for (auto& [id, p] : hostiles) {
        const double c = dot(normalized(p - pod), F);
        if (c > bestCos) { bestCos = c; best = id; }
    }
    if (best != -999) { world_.focusId = best; return; }
    if (world_.focusAlive()) return;
    double bestD = 1e18;
    for (auto& [id, p] : hostiles) { const double d = norm(p - pod); if (d < bestD) { bestD = d; best = id; } }
    if (best != -999) world_.focusId = best;
}

void GameWindow::processEvents() {
    auto nameOf = [this](int id) -> QString {
        if (id == world_.localId) return "You";
        if (id == kEnvironmentId) return "Io";
        const RemoteShip* r = world_.remote(id);
        return r ? QString::fromStdString(r->name) : isDroneId(id) ? QString("a drone") : QString("pilot %1").arg(id);
    };
    for (const GameEvent& e : world_.events) {
        if (e.id <= seenEvent_) continue;
        seenEvent_ = e.id;
        if (e.type == EventType::Hit && e.victim == world_.localId && e.kind != Weapon::Impact) {
            // Taking a hit: shake and a loud structure-borne impact, distinct per weapon.
            const bool slug = e.kind == Weapon::Slug;
            trauma_ = std::min(1.0, trauma_ + (slug ? 0.9 : 0.3));
            audio_.impact(slug);
            if (e.shooter != kEnvironmentId && e.shooter != world_.localId) hitBy_[e.shooter] = world_.time;
            headOffVel_ += Vec3{0, 0, slug ? -1.2 : -0.25};
        }
        if (e.type == EventType::Hit) {
            // Shockwaves for hits we did not fire ourselves (our own appear immediately on impact).
            if (e.shooter != world_.localId && e.kind != Weapon::Impact) {
                Vec3 vv = world_.ship.vel;
                if (e.victim == world_.localId) vv = world_.ship.vel;
                else if (const RemoteShip* r = world_.remote(e.victim)) vv = r->vel;
                world_.impacts.push_back({e.point, vv, e.dir, 0.0, e.kind});
            }
        } else {
            if (e.shooter == world_.localId && e.victim != world_.localId) say(VoiceLine::TargetDestroyed, false);
            if (e.victim == world_.localId) say(VoiceLine::ShipDestroyed, true);
            QString msg;
            if (e.shooter == kEnvironmentId) msg = QString("%1 crashed into Io").arg(nameOf(e.victim));
            else if (e.shooter == e.victim) msg = e.victim == world_.localId ? QString("You ejected") : QString("%1 ejected").arg(nameOf(e.victim));
            else msg = QString("%1 destroyed %2").arg(nameOf(e.shooter), nameOf(e.victim));
            toast(msg);
            qInfo("event: %s", qPrintable(msg));
        }
    }
}

void GameWindow::updateAlerts(double dt) {
    const Ship& s = world_.ship;
    const PlayerStatus& me = world_.self;
    hullDamageCooldown_ -= dt;
    incomingCooldown_ -= dt;
    if (world_.spawns != seenSpawns_) {   // fresh ship: re-aim, re-arm one-shot warnings
        seenSpawns_ = world_.spawns;
        podTarget_ = s.qPod;
        headYaw_ = headPitch_ = 0;
        headReturning_ = false;
        heatWarned_ = heatCritWarned_ = propLowWarned_ = propCritWarned_ = hullCritWarned_ = altitudeWarned_ = dryLogged_ = false;
        lastHealth_ = me.health;
        seenCoilDry_ = s.coilDry;
        detected_.clear();
    }
    if (!me.alive) return;
    // Damage
    if (me.health < lastHealth_ - 0.01) {
        if (me.health < 30 && !hullCritWarned_) { hullCritWarned_ = true; say(VoiceLine::HullCritical, true, "HULL CRITICAL"); }
        else if (hullDamageCooldown_ <= 0) { hullDamageCooldown_ = 4; say(VoiceLine::HullDamage, false); }
    }
    lastHealth_ = me.health;
    // Heat
    const double heat = s.heat / metis::kHeatMax;
    if (heat > 0.92 && !heatCritWarned_) { heatCritWarned_ = true; say(VoiceLine::HeatCritical, true, "HEAT CRITICAL"); }
    else if (heat > 0.75 && !heatWarned_) { heatWarned_ = true; say(VoiceLine::HeatWarning, false, "Heat warning"); }
    if (heat < 0.85) heatCritWarned_ = false;
    if (heat < 0.65) heatWarned_ = false;
    // Propellant
    const double prop = s.prop / metis::kPropMax;
    if (prop < 0.05 && !propCritWarned_) {
        propCritWarned_ = true; say(VoiceLine::PropellantCritical, true, "PROPELLANT CRITICAL");
        qInfo("propellant critical: %.0f kg left (%.0f s since spawn)", s.prop, world_.time - me.spawnedAt);
    } else if (prop < 0.15 && !propLowWarned_) {
        propLowWarned_ = true; say(VoiceLine::PropellantLow, false, "Propellant low");
        qInfo("propellant low: %.0f kg left (%.0f s since spawn)", s.prop, world_.time - me.spawnedAt);
    }
    if (s.tel.dry && !dryLogged_) { dryLogged_ = true; qInfo("NO PROPELLANT: tank dry %.0f s after spawn", world_.time - me.spawnedAt); }
    // Altitude: periapsis under 30 km while descending
    {
        const double r = norm(s.pos), v = norm(s.vel), mu = env::kMuIo;
        const double eps = v * v / 2 - mu / r;
        const double e = norm(cross(s.vel, cross(s.pos, s.vel)) / mu - s.pos / r);
        const double peri = eps < 0 ? -mu / (2 * eps) * (1 - e) - env::kRIo : 1e9;
        if (peri < 30e3 && dot(s.pos, s.vel) < 0 && !altitudeWarned_) { altitudeWarned_ = true; say(VoiceLine::AltitudeWarning, true, "ALTITUDE"); }
        if (peri > 50e3) altitudeWarned_ = false;
    }
    // Incoming fire
    if (world_.nearMisses > seenNearMisses_ && incomingCooldown_ <= 0) { incomingCooldown_ = 6; say(VoiceLine::IncomingFire, false); }
    seenNearMisses_ = world_.nearMisses;
    // Coilgun empty
    if (s.coilDry > seenCoilDry_) say(VoiceLine::CoilgunEmpty, false, "Coilgun empty");
    seenCoilDry_ = s.coilDry;
    // Friendly fire
    friendlyCooldown_ -= dt;
    if (world_.friendlyHits > seenFriendlyHits_ && friendlyCooldown_ <= 0) { friendlyCooldown_ = 5; say(VoiceLine::FriendlyFire, true, "CHECK FIRE — FRIENDLY"); }
    seenFriendlyHits_ = world_.friendlyHits;
    // Drone waves
    if (world_.waveUps > seenWaveUps_ && world_.wave >= 0) {
        seenWaveUps_ = world_.waveUps;
        const bool up = world_.levelUps > seenLevelUps_;
        seenLevelUps_ = world_.levelUps;
        say(up ? VoiceLine::DroneLevelUp : VoiceLine::DronesInbound, false, up ? "Drone threat increasing" : "Drones inbound");
        const int n = waveSize(world_.wave);
        toast(QString("Wave %1: %2 level-%3 drone%4 inbound to the zone %5 km away%6").arg(world_.wave + 1).arg(n).arg(world_.droneLevel)
                  .arg(n > 1 ? "s" : "").arg(fmt1(norm(world_.zonePos - s.bodyOrigin()) / 1000))
                  .arg(up ? " — sharper aim, harder thrust" : ""), 6.0);
        qInfo("drone wave %d: %d x L%d (%d destroyed so far)", world_.wave + 1, n, world_.droneLevel, world_.dronesDestroyed);
    }
    // Detection: a hostile newly alive within range
    const Vec3 pod = s.bodyOrigin();
    auto detect = [&](int id, bool alive, const Vec3& p) {
        const bool inRange = alive && norm(p - pod) < kDetectRange;
        bool& was = detected_[id];
        if (inRange && !was) say(VoiceLine::TargetDetected, false);
        was = inRange;
    };
    for (const RemoteShip& r : world_.remotes) detect(r.id, world_.hostile(r.id), r.pos);
    // Acquisition: aim held on the focused hostile within range
    if (world_.focusAlive()) {
        const Vec3 to = world_.focusPos() - pod;
        const double ang = std::acos(std::clamp(dot(normalized(to), s.podForward()), -1.0, 1.0));
        if (ang < 1.5 * kDeg && norm(to) < kAcquireRange) {
            onTargetTime_ += dt; offTargetTime_ = 0;
            if (onTargetTime_ > 0.25 && acquiredId_ != world_.focusId) { acquiredId_ = world_.focusId; say(VoiceLine::TargetAcquired, false); }
        } else if (ang > 5 * kDeg) {
            onTargetTime_ = 0; offTargetTime_ += dt;
            if (offTargetTime_ > 1.0) acquiredId_ = -999;
        }
    } else {
        acquiredId_ = -999;
    }
}

HudContext GameWindow::hudContext(const CameraState& cam) const {
    HudContext hc;
    hc.world = &world_;
    hc.viewProj = Renderer::shipProjection(cam.fovDeg, cam.aspect) * Renderer::viewRotation(cam.q);
    hc.camPos = cam.pos;
    hc.size = size();
    hc.cockpit = cockpit_;
    hc.fov = cockpit_ ? fovCockpit_ : fovChase_;
    hc.chaseDist = chaseDist_;
    hc.ref = ref_;
    hc.help = help_;
    hc.captured = captured_ || !opt_.screenshot.isEmpty();
    hc.paused = paused_;
    hc.matching = keys_.contains(Qt::Key_B);
    hc.muted = audio_.muted();
    hc.audio = audio_.available();
    hc.fps = fps_;
    for (const Toast& t : toasts_) hc.toasts << t.text;
    for (const auto& [id, t] : hitBy_)
        if (world_.time - t < 4.0) hc.attackers.push_back({id, world_.time - t});
    hc.showScores = showScores_;
    hc.showNet = showNet_;
    if (net_) {
        switch (net_->role()) {
        case NetSession::Role::Host:
            hc.netStatus = net_->guestCount() ? QString("HOSTING — %1 guest(s)").arg(net_->guestCount()) : QString("HOSTING (no guests yet)");
            break;
        case NetSession::Role::Joining: hc.netStatus = "JOINING ..."; break;
        case NetSession::Role::Guest: hc.netStatus = "GUEST of " + net_->hostName(); break;
        }
        hc.netStatus += QString("   UDP %1").arg(net_->port());
        int i = 1;
        for (const NetSession::Found& f : net_->found())
            hc.netGames << QString("[%1] %2  (%3 pilot%4)  %5:%6  build %7").arg(i++).arg(f.name).arg(f.players).arg(f.players == 1 ? "" : "s")
                               .arg(f.addr.toString()).arg(f.port).arg(f.build);
        const auto start = integrity_.size() > 6 ? integrity_.end() - 6 : integrity_.begin();
        for (auto it = start; it != integrity_.end(); ++it) hc.netLog << QString::fromStdString(*it);
        if (world_.authority)
            for (const auto& [id, in] : world_.integrity)
                hc.netLog << QString("%1: claims %2, confirmed %3, unconfirmed %4, unclaimed %5")
                                 .arg(id == world_.localId ? QString::fromStdString(world_.localName) : (world_.remote(id) ? QString::fromStdString(world_.remote(id)->name) : QString::number(id)))
                                 .arg(in.claims).arg(in.confirmed).arg(in.unconfirmed).arg(in.unclaimed);
    } else {
        hc.netStatus = "OFFLINE";
    }
    hc.coilCooldown = world_.ship.coilCooldown;
    hc.ejectHold = ejectHold_ / 1.5;
    return hc;
}

void GameWindow::paintGL() {
    const bool fixed = !opt_.screenshot.isEmpty();
    const double now = fixed ? frame_ / 60.0 : clock_.elapsed() / 1000.0;
    const double dt = std::clamp(now - lastT_, 0.0, 0.1);
    lastT_ = now;
    frameDt_ = dt;
    if (dt > 0) fps_ = fps_ * 0.95 + 0.05 / dt;

    const Controls c = buildControls(dt);
    if (!paused_ && !hangar_) {
        accum_ += dt;
        int n = 0;
        while (accum_ >= kStep && n < 60) { world_.step(kStep, c); accum_ -= kStep; ++n; }
    }
    if (net_) {
        net_->update(clock_.elapsed() / 1000.0, convergeRange_);
        for (const NetSession::Notice& n : net_->takeNotices()) {
            qInfo("net: %s", qPrintable(n.text));
            toast(n.text);
            if (n.voice >= 0) audio_.say(VoiceLine(n.voice));
        }
    }
    for (const std::string& l : world_.integrityLog) { qInfo("integrity: %s", l.c_str()); integrity_.push_back(l); }
    {   // Host: a per-minute summary, to judge the confirmation rate rather than just the misses.
        static double lastSummary = 0;
        if (world_.authority && !world_.integrity.empty() && now - lastSummary > 60) {
            lastSummary = now;
            for (const auto& [id, in] : world_.integrity) {
                const RemoteShip* r = world_.remote(id);
                const std::string name = id == world_.localId ? world_.localName : r ? r->name : std::to_string(id);
                qInfo("integrity summary: %s claims %d, confirmed %d (%.0f%%), unconfirmed %d, victim reports %d, unclaimed %d",
                      name.c_str(), in.claims, in.confirmed, in.claims ? 100.0 * in.confirmed / in.claims : 0.0,
                      in.unconfirmed, in.victimReports, in.unclaimed);
            }
        }
    }
    world_.integrityLog.clear();
    if (integrity_.size() > 50) integrity_.erase(integrity_.begin(), integrity_.begin() + 25);
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(), [now](const Toast& t) { return t.until < now; }), toasts_.end());

    if (headReturning_) {   // camera holds the view while the pod swings to it
        headReturn_ = world_.ship.qPod.conj() * podTarget_;
        if (angleBetween(world_.ship.qPod, podTarget_) < 0.3 * kDeg) headReturning_ = false;
    }
    // Eject: hold Backspace for 1.5 s (a deliberate action, so it cannot happen by accident).
    if (keys_.contains(Qt::Key_Backspace) && world_.self.alive) {
        ejectHold_ += dt;
        if (ejectHold_ >= 1.5) {
            qInfo("eject: %s (propellant %.0f kg, hull %.0f%%)",
                  world_.ship.tel.dry ? "NO PROPELLANT" : "pilot choice", world_.ship.prop, world_.self.health);
            world_.eject();
            ejectHold_ = 0;
            keys_.remove(Qt::Key_Backspace);
        }
    } else {
        ejectHold_ = 0;
    }
    if (hangar_) {
        RenderInput in;
        in.world = &world_;
        in.cam = camera();
        in.hangar = true;
        if (const auto* m = hangarShip()) {
            if (hangarSpin_) hangarAngle_ += 0.25 * dt;
            hangarChannels_ = m->defaults();
            if (hangarAnim_)   // sweep every joint through its declared range
                for (size_t i = 0; i < m->def->channels.size(); ++i) {
                    const auto& c = m->def->channels[i];
                    hangarChannels_[i] = 0.5 * (c.min + c.max) + 0.5 * (c.max - c.min) * std::sin(now * 0.6 + double(i) * 1.7);
                }
            ShipDraw sd;
            sd.model = m;
            sd.pos = world_.ship.pos;
            sd.q = world_.ship.q * Quat::fromAxisAngle({0, 1, 0}, hangarAngle_);
            sd.channels = hangarChannels_;
            sd.skin = std::min(hangarSkin_, int(m->skins.size()) - 1);
            in.showcase.push_back(sd);
        }
        const qreal dpr = devicePixelRatio();
        renderer_.render(in, int(width() * dpr), int(height() * dpr));
        if (hud_) { QPainter p(this); drawHangar(p); }
        ++frame_;
        if (fixed && frame_ >= opt_.frames) {
            const int fw = int(width() * dpr), fh = int(height() * dpr);
            QImage img(fw, fh, QImage::Format_RGBA8888);
            auto* f = context()->functions();
            f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
            f->glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, img.bits());
            img.flipped(Qt::Vertical).save(opt_.screenshot);
            QTimer::singleShot(0, this, [this] { close(); });
            return;
        }
        update();
        return;
    }
    updateFocus();
    processEvents();
    updateAlerts(dt);
    updateAudio(dt);
    updateHeadMotion(dt);

    RenderInput in;
    in.world = &world_;
    in.cam = camera();
    trauma_ = std::max(0.0, trauma_ - 1.6 * dt);
    if (trauma_ > 0) {   // damage shake: translation and a little rotation, scaled by trauma squared
        const double k = trauma_ * trauma_;
        auto* r = QRandomGenerator::global();
        auto jit = [r] { return r->generateDouble() * 2 - 1; };
        const double amp = cockpit_ ? 0.06 : 0.6;
        in.cam.pos += in.cam.q.rotate(Vec3{jit(), jit(), 0} * (amp * k));
        in.cam.q = (in.cam.q * Quat::fromAxisAngle({jit(), jit(), jit() * 0.5}, 2.5 * kDeg * k)).normalized();
    }
    in.cockpit = cockpit_ && world_.self.alive;
    buildOverlays(in, dt);
    const HudContext hc = hudContext(in.cam);

    screenTimer_ -= dt;
    if (cockpit_ && screenTimer_ <= 0) {   // refresh the cockpit displays at 10 Hz
        screenTimer_ = 0.1;
        const QSize ss(Renderer::kScreenW, Renderer::kScreenH);
        for (int i = 0; i < 3; ++i) {
            QImage img(ss, QImage::Format_RGBA8888);
            QPainter sp(&img);
            drawScreen(sp, i, ss, hc);
            sp.end();
            renderer_.setScreen(i, img);
        }
    }

    if (qEnvironmentVariableIsSet("SJ_DEBUG_INTERP") && !world_.remotes.empty()) {
        const RemoteShip& r = world_.remotes.front();
        const Vec3 d = r.pos - world_.ship.pos;   // relative position, metres
        qInfo("interp t=%.4f rel=%.3f %.3f %.3f", world_.time, d.x, d.y, d.z);
    }
    const qreal dpr = devicePixelRatio();
    renderer_.render(in, int(width() * dpr), int(height() * dpr));
    if (hud_) {
        QPainter p(this);
        drawHud(p, hc);
    }

    ++frame_;
    if (fixed && frame_ >= opt_.frames) {
        const int fw = int(width() * dpr), fh = int(height() * dpr);
        QImage img(fw, fh, QImage::Format_RGBA8888);
        auto* f = context()->functions();
        f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
        f->glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, img.bits());
        img.flipped(Qt::Vertical).save(opt_.screenshot);
        QTimer::singleShot(0, this, [this] { close(); });
        return;
    }
    update();
}

void GameWindow::keyPressEvent(QKeyEvent* e) {
    if (e->isAutoRepeat()) return;
    const int k = e->key();
    if (hangar_) { hangarKey(k); return; }
    keys_.insert(k);
    // Network panel: number keys join a listed game, L leaves.
    if (showNet_ && net_) {
        if (k >= Qt::Key_1 && k <= Qt::Key_9) {
            const auto games = net_->found();
            const size_t i = size_t(k - Qt::Key_1);
            if (i < games.size()) { net_->join(games[i].addr, games[i].port); showNet_ = false; }
            return;
        }
        if (k == Qt::Key_L) { net_->leave(); return; }
    }
    switch (k) {
    case Qt::Key_Escape: if (captured_) setCaptured(false); else if (showNet_) showNet_ = false; break;
    case Qt::Key_Tab: cockpit_ = !cockpit_; break;
    case Qt::Key_F1: help_ = !help_; break;
    case Qt::Key_H: hud_ = !hud_; break;
    case Qt::Key_N: showNet_ = !showNet_; break;
    case Qt::Key_K: showScores_ = !showScores_; break;
    case Qt::Key_P: paused_ = !paused_; break;
    case Qt::Key_M: audio_.setMuted(!audio_.muted()); break;
    case Qt::Key_C: ++coilTrigger_; break;
    case Qt::Key_T: cycleTarget(); break;
    case Qt::Key_Z:
        gimbalLocked_ = !gimbalLocked_;
        if (gimbalLocked_) endFreeLook();
        toast(gimbalLocked_ ? "Gimbal locked forward: coilguns on your aim, the whole ship turns"
                            : "Gimbal free: the pod aims, the body follows your thrust", 3.0);
        qInfo("gimbal %s", gimbalLocked_ ? "locked forward" : "free");
        break;
    case Qt::Key_G:
        radDeploy_ = !radDeploy_;
        say(radDeploy_ ? VoiceLine::RadiatorsDeployed : VoiceLine::RadiatorsStowed);
        break;
    case Qt::Key_V: ref_ = RefFrame((int(ref_) + 1) % 3); break;
    case Qt::Key_F5: {  // practice restart (only when alone; in a shared game the host decides)
        bool humans = false;
        for (const RemoteShip& r : world_.remotes) humans |= !r.drone;
        if (!humans) { world_.reset(); toast("Restarted: drones back to level 1"); }
        break;
    }
    case Qt::Key_F2:
        world_.localFaction = (world_.localFaction + 1) % kFactionCount;
        focusLocked_ = false;
        toast(QString("Faction: %1 — same-faction pilots are allies (green)").arg(factionName(world_.localFaction)), 3.0);
        qInfo("faction %s", factionName(world_.localFaction));
        break;
    case Qt::Key_Home: orbitYaw_ = orbitPitch_ = 0; break;
    case Qt::Key_PageUp: exhaustKms_ = std::min(300.0, exhaustKms_ + 10); break;
    case Qt::Key_PageDown: exhaustKms_ = std::max(50.0, exhaustKms_ - 10); break;
    case Qt::Key_Plus: case Qt::Key_Equal: (cockpit_ ? fovCockpit_ : fovChase_) = std::max(20.0, (cockpit_ ? fovCockpit_ : fovChase_) - 5); break;
    case Qt::Key_Minus: (cockpit_ ? fovCockpit_ : fovChase_) = std::min(120.0, (cockpit_ ? fovCockpit_ : fovChase_) + 5); break;
    default: break;
    }
}

void GameWindow::keyReleaseEvent(QKeyEvent* e) {
    if (e->isAutoRepeat()) return;
    keys_.remove(e->key());
    if (e->key() == Qt::Key_Alt) endFreeLook();
}

void GameWindow::mousePressEvent(QMouseEvent* e) {
    if (hangar_) { orbiting_ = true; lastMouse_ = e->position(); return; }
    if (e->button() == Qt::LeftButton) {
        if (!captured_) { setCaptured(true); help_ = false; }
        else mouseFire_ = true;
    } else if (e->button() == Qt::RightButton) {
        if (captured_) ++coilTrigger_;   // coilgun
        else { orbiting_ = true; lastMouse_ = e->position(); }
    }
}

void GameWindow::mouseReleaseEvent(QMouseEvent* e) {
    if (hangar_) { orbiting_ = false; return; }
    if (e->button() == Qt::LeftButton) mouseFire_ = false;
    if (e->button() == Qt::RightButton) orbiting_ = false;
}

void GameWindow::mouseMoveEvent(QMouseEvent* e) {
    QPointF d;
    const QPoint centre = mapToGlobal(QPoint(width() / 2, height() / 2));
    if (captured_) {
        d = e->globalPosition() - QPointF(centre);
        if (std::fabs(d.x()) < 0.5 && std::fabs(d.y()) < 0.5) return;
        QCursor::setPos(screen(), centre);
    } else {
        d = e->position() - lastMouse_;
        lastMouse_ = e->position();
    }
    const bool alt = keys_.contains(Qt::Key_Alt) || (e->modifiers() & Qt::AltModifier);
    const double scale = (cockpit_ ? fovCockpit_ : fovChase_) / 70.0;   // finer aim when zoomed in
    if (!cockpit_ && (orbiting_ || (alt && captured_))) {
        orbitYaw_ -= d.x() * 0.005;
        orbitPitch_ = std::clamp(orbitPitch_ + d.y() * 0.005, -1.4, 1.4);
    } else if (captured_ && cockpit_ && alt) {
        turnHead(-d.x() * kMouseSens * scale, d.y() * kMouseSens * scale);
    } else if (captured_) {
        rotateAim(-d.x() * kMouseSens * scale, d.y() * kMouseSens * scale, 0);
    }
}

void GameWindow::wheelEvent(QWheelEvent* e) {
    const double steps = e->angleDelta().y() / 120.0;
    if (cockpit_ || (e->modifiers() & Qt::ControlModifier)) {
        double& f = cockpit_ ? fovCockpit_ : fovChase_;
        f = std::clamp(f - steps * 5, 20.0, 120.0);
    } else {
        chaseDist_ = std::clamp(chaseDist_ * std::pow(0.88, steps), hangar_ ? 3.0 : 8.0, 400.0);
    }
}

void GameWindow::focusOutEvent(QFocusEvent*) {
    if (keys_.contains(Qt::Key_Alt)) endFreeLook();
    keys_.clear();
    if (captured_) setCaptured(false);
    mouseFire_ = false;
    orbiting_ = false;
}

// ---------------- Hangar viewer ----------------

const asset::ShipModel* GameWindow::hangarShip() const {
    const auto ships = lib_.ships();
    if (ships.empty()) return nullptr;
    return ships[size_t(std::clamp(hangarIdx_, 0, int(ships.size()) - 1))];
}

void GameWindow::hangarKey(int k) {
    const int n = int(lib_.ships().size());
    switch (k) {
    case Qt::Key_Right: case Qt::Key_BracketRight: case Qt::Key_D:
    case Qt::Key_Left: case Qt::Key_BracketLeft: case Qt::Key_A:
        if (n) {
            const bool next = k == Qt::Key_Right || k == Qt::Key_BracketRight || k == Qt::Key_D;
            hangarIdx_ = (hangarIdx_ + (next ? 1 : n - 1)) % n;
            hangarSkin_ = 0;
            if (const auto* m = hangarShip()) chaseDist_ = m->radius * 2.4;
        }
        break;
    case Qt::Key_S:
        if (const auto* m = hangarShip()) hangarSkin_ = (hangarSkin_ + 1) % int(m->skins.size());
        break;
    case Qt::Key_J: hangarAnim_ = !hangarAnim_; break;
    case Qt::Key_Space: hangarSpin_ = !hangarSpin_; break;
    case Qt::Key_Home: orbitYaw_ = orbitPitch_ = 0; hangarAngle_ = 0; break;
    case Qt::Key_H: hud_ = !hud_; break;
    case Qt::Key_Escape: case Qt::Key_Q: close(); break;
    default: break;
    }
}

void GameWindow::drawHangar(QPainter& p) {
    const asset::ShipModel* m = hangarShip();
    p.setRenderHint(QPainter::Antialiasing);
    const QColor text(220, 228, 235), dim(140, 152, 162), accent(233, 168, 76);
    QFont f = p.font();
    const int W = std::min(460, width() / 2 - 20);
    const QRect panel(16, 16, W, height() - 32);
    p.fillRect(panel, QColor(8, 11, 14, 200));
    int y = panel.top() + 12;
    const int x = panel.left() + 14, w = panel.width() - 28;
    auto line = [&](const QString& s, const QColor& c, int px, bool bold = false, int flags = Qt::TextWordWrap) {
        f.setPixelSize(px); f.setBold(bold); p.setFont(f); p.setPen(c);
        const QString t = flags & Qt::TextSingleLine ? p.fontMetrics().elidedText(s, Qt::ElideRight, w) : s;
        const QRect r = p.boundingRect(QRect(x, y, w, 2000), flags, t);
        p.drawText(QRect(x, y, w, r.height()), flags, t);
        y += r.height() + 4;
    };
    if (!m) {
        line("No ships loaded. See the log for asset errors.", accent, 16, true);
        return;
    }
    const asset::ShipDef& d = *m->def;
    line("HANGAR", dim, 12, true);
    line(d.name, text, 26, true);
    line(d.cls + (d.flyable ? "  ·  flyable" : "  ·  visual only (flight model not yet)"), accent, 14);
    y += 4;
    line(d.description, text, 13);
    y += 6;
    const int skin = std::min(hangarSkin_, int(m->skins.size()) - 1);
    line(QString("Skin: %1 (%2/%3)").arg(m->skins[size_t(skin)].name).arg(skin + 1).arg(m->skins.size()), text, 13, true);
    if (!m->skins[size_t(skin)].description.isEmpty()) line(m->skins[size_t(skin)].description, dim, 12);
    y += 6;
    line("Joints", dim, 12, true);
    for (size_t i = 0; i < d.channels.size(); ++i) {
        const double v = i < hangarChannels_.size() ? hangarChannels_[i] : d.channels[i].def;
        line(QString("%1  %2   %3").arg(d.channels[i].name, -20).arg(v, 6, 'f', 2).arg(d.channels[i].note), text, 12, false, Qt::TextSingleLine);
    }
    y += 6;
    // Parts, grouped by part type
    std::map<QString, int> counts;
    double mass = 0;
    for (const auto& n : m->nodes) {
        if (n.part.isEmpty()) continue;
        ++counts[n.part];
        if (const asset::PartDef* pd = lib_.part(n.part)) mass += pd->specs.value("mass_kg").toDouble();
    }
    line(QString("Parts: %1 placed, %2 kinds  ·  declared mass %3 t  ·  %4 triangles, %5 rigid groups")
             .arg(m->nodes.size()).arg(counts.size()).arg(mass / 1000, 0, 'f', 1).arg(m->triangles).arg(m->groups.size()),
         dim, 12, true);
    std::vector<std::pair<QString, QString>> rows;   // category, text
    for (const auto& [id, c] : counts) {
        const asset::PartDef* pd = lib_.part(id);
        rows.push_back({pd ? pd->category : QString(), QString("%1×  %2  (%3)").arg(c).arg(pd ? pd->name : id, id)});
    }
    std::sort(rows.begin(), rows.end());
    for (const auto& r : rows) {
        if (y > panel.bottom() - 60) { line("…", dim, 12); break; }
        line(r.first.leftJustified(10, ' ') + r.second, text, 12, false, Qt::TextSingleLine);
    }
    f.setPixelSize(12); f.setBold(false); p.setFont(f); p.setPen(dim);
    p.drawText(QRect(x, panel.bottom() - 40, w, 36), Qt::TextWordWrap,
               QString("←/→ ship (%1/%2)   S skin   J joints %3   Space spin   drag orbit   wheel zoom   H panel   Esc quit")
                   .arg(hangarIdx_ + 1).arg(lib_.ships().size()).arg(hangarAnim_ ? "on" : "off"));
}
