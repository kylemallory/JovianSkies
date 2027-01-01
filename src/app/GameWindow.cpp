#include "app/GameWindow.h"
#include "core/FlightAssist.h"

#include "assets/ShipPackage.h"
#include "assets/ShipSpecBuild.h"
#include "core/Constants.h"
#include "core/LifeSupport.h"
#include "core/Ephemeris.h"
#include "core/TimeWarp.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCursor>
#include <QHostInfo>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QRandomGenerator>
#include <QCoreApplication>
#include <QTimer>
#include <QSocketNotifier>
#include <QTextStream>
#include <cstdio>
#include <QWheelEvent>

#include <array>

using namespace sj;

namespace {
// What an exchange carries, for toasts and the log: "300 kg WATER, ALL COILGUN ROUNDS" (-1: all of it; 0: none), or "EVERYTHING"
QString exchangeItems(const sj::SupplyRequest& q) {
    bool all = true;
    for (double a : q.v) all = all && a < 0;
    return all ? QString("EVERYTHING") : QString::fromStdString(sj::describeItems(q));
}
// Whether a request names amounts (not everything of everything)
bool limitedRequest(const sj::SupplyRequest& q) { for (double a : q.v) if (a >= 0) return true; return false; }
}

namespace {
constexpr double kStep = 1.0 / 240.0;      // physics step
constexpr double kDustBox = 400.0;         // dust cube edge, m
constexpr int kDustCount = 650;            // sparse: enough to show relative motion, not a snowstorm
constexpr double kMouseSens = 0.0022;      // rad per pixel
constexpr double kKeyAimRate = 70 * kDeg;  // rad/s
// Neck limits for free-look (pod frame). Pitch is positive looking down.
constexpr double kHeadYawMax = 110 * kDeg, kHeadPitchDown = 80 * kDeg, kHeadPitchUp = 65 * kDeg;
QString fmt1(double v) { return QString::number(v, 'f', 1); }
constexpr double kDetectRange = 30000, kAcquireRange = 8000;

// Held modifiers as the bind system's Mod bits (the keypad flag isn't one: KP_n are keys of their own)
int modsOf(Qt::KeyboardModifiers m) {
    return (m & Qt::ControlModifier ? cmd::ModCtrl : 0) | (m & Qt::AltModifier ? cmd::ModAlt : 0) | (m & Qt::ShiftModifier ? cmd::ModShift : 0)
           | (m & Qt::MetaModifier ? cmd::ModMeta : 0);
}
// Qt names the symbol a shifted key types (Shift+1 is "!"): back to the key itself (a US layout), so Shift+1 is SHIFT+1 and
// a key's release matches its press whichever way Shift went meanwhile. + stays itself: it's a key of its own (zoom)
int unshifted(int k) {
    switch (k) {
    case Qt::Key_Exclam: return Qt::Key_1; case Qt::Key_At: return Qt::Key_2; case Qt::Key_NumberSign: return Qt::Key_3;
    case Qt::Key_Dollar: return Qt::Key_4; case Qt::Key_Percent: return Qt::Key_5; case Qt::Key_AsciiCircum: return Qt::Key_6;
    case Qt::Key_Ampersand: return Qt::Key_7; case Qt::Key_Asterisk: return Qt::Key_8; case Qt::Key_ParenLeft: return Qt::Key_9;
    case Qt::Key_ParenRight: return Qt::Key_0; case Qt::Key_Underscore: return Qt::Key_Minus; case Qt::Key_BraceLeft: return Qt::Key_BracketLeft;
    case Qt::Key_BraceRight: return Qt::Key_BracketRight; case Qt::Key_Bar: return Qt::Key_Backslash; case Qt::Key_Colon: return Qt::Key_Semicolon;
    case Qt::Key_QuoteDbl: return Qt::Key_Apostrophe; case Qt::Key_Less: return Qt::Key_Comma; case Qt::Key_Greater: return Qt::Key_Period;
    case Qt::Key_Question: return Qt::Key_Slash;
    default: return k;
    }
}
// A number-pad key's own code (KP_0..KP_9 with NumLock on, KP_PLUS, KP_MINUS, KP_PERIOD), or 0 for any other key
int keypadCode(const QKeyEvent* e) {
    if (!(e->modifiers() & Qt::KeypadModifier)) return 0;
    const int k = e->key();
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return cmd::kKeypad + (k - Qt::Key_0);
    if (k == Qt::Key_Plus) return cmd::kKeypadPlus;
    if (k == Qt::Key_Minus) return cmd::kKeypadMinus;
    if (k == Qt::Key_Period || k == Qt::Key_Comma || k == Qt::Key_Delete) return cmd::kKeypadPeriod;   // a comma in some locales
    return 0;
}
// A key event's bind name: a number-pad key as KP_..., else the key (unshifted)
QString keyNameOf(const QKeyEvent* e) {
    if (const int kp = keypadCode(e)) return cmd::keyName(kp);
    return cmd::keyName(unshifted(e->key()));
}
} // namespace

void GameWindow::startBindCapture(const QString& what, const QString& command, std::function<void(const QString&)> confirm, bool keysTab) {
    if (console_.isOpen()) toggleConsole();
    cmd_.releaseAllActions();   // nothing stays held under the prompt
    bindCapture_.start(what, std::move(confirm), [this, command, keysTab](const QString& key) {
        // What the caught key does now, what it takes over from, and what else runs when it's pressed
        auto isMouse = [](const QString& k) { const QString b = cmd::keyBase(k); return b.startsWith("MOUSE") || b.startsWith("MWHEEL"); };
        QStringList notes, dropped;
        if (keysTab && !isMouse(key))
            for (const QString& k : cmd_.keysFor(command)) if (!isMouse(k) && cmd::comboName(cmd::keyBase(k), cmd::keyMods(k)) != key) dropped << cmd::prettyKey(k);
        const QString was = cmd_.bindingFor(key);
        if (!command.isEmpty() && was == command) notes << "Already bound to this.";
        else if (!was.isEmpty()) notes << "Now: " + was + "   (this replaces it)";
        if (!dropped.isEmpty()) notes << QString("Replaces %1 for this (one keyboard key per action here).").arg(dropped.join(", "));
        else if (was.isEmpty() && cmd::keyMods(key) && !cmd_.bindingFor(cmd::keyBase(key)).isEmpty())
            notes << QString("%1 alone stays: %2").arg(cmd::prettyKey(cmd::keyBase(key)), cmd_.bindingFor(cmd::keyBase(key)));
        for (const char* m : {"CTRL", "ALT", "SHIFT", "META"})
            if ((cmd::keyMods(key) & cmd::modOfKey(m)) && !cmd_.bindingFor(m).isEmpty())
                notes << QString("%1 is bound too (%2): it runs as you hold it.").arg(cmd::prettyKey(m), cmd_.bindingFor(m));
        return notes.join('\n');
    });
    afterBindCapture();
}

void GameWindow::afterBindCapture() {
    if (bindCapture_.caught() && captured_) { setCaptured(false); bindRecapture_ = true; }   // a pointer for the buttons
    if (!bindCapture_.active() && bindRecapture_) {
        bindRecapture_ = false;
        if (!menu_.isOpen() && !console_.isOpen() && !hangar_) setCaptured(true);
    }
}

void GameWindow::openResupplyDialog() {
    const int id = world_.exchangePartner();
    const RemoteShip* r = world_.remote(id);
    const bool pilot = world_.isPilot(id);
    QString who = r ? QString::fromStdString(r->name) : QString();
    if (who.isEmpty() && world_.hasBoom() && world_.boom.partner >= 0) who = "supplier";
    resupplyDialog_.compose(who, pilot, world_.shortOf(), world_.holding(), [this](const QString& c) { cmd_.print(cmd_.execute(c)); });
    afterResupplyDialog();
}

void GameWindow::afterResupplyDialog() {
    if (resupplyDialog_.active() && captured_) { setCaptured(false); dialogRecapture_ = true; }   // a pointer for its buttons
    if (!resupplyDialog_.active() && dialogRecapture_) {
        dialogRecapture_ = false;
        if (!menu_.isOpen() && !console_.isOpen() && !hangar_ && !bindCapture_.active()) setCaptured(true);
    }
}

GameWindow::GameWindow(const Options& opt) : opt_(opt), cockpit_(opt.view != 2), help_(opt.help) {
    setTitle("Jovian Skies");
    settingsWritable_ = opt.screenshot.isEmpty();
    hud_ = opt.hud;
    orbitPitch_ = opt.orbitPitchDeg * kDeg;
    menu_.setBuilder([this](const QString& id) { return buildMenu(id); });
    menu_.onCaptureKey = [this](const Menu::Item& row) {   // a Keys-tab row: press to bind, then confirm
        const auto set = row.setKey;
        startBindCapture(row.bindCommand.isEmpty() ? row.label : QString("%1   (%2)").arg(row.label, row.bindCommand), row.bindCommand,
                         [set](const QString& key) { if (set) set(key); }, true);
    };
    cmd_.onCaptureBind = [this](const QString& command) {   // "bind <command>" in the console
        startBindCapture(command, command, [this, command](const QString& key) {
            const QString was = cmd_.bindingFor(key);
            cmd_.bind(key, command);
            toast(was.isEmpty() || was == command ? QString("%1: %2").arg(sj::cmd::prettyKey(key), command)
                                                  : QString("%1: %2 (it was: %3)").arg(sj::cmd::prettyKey(key), command, was), 4.0);
            saveSettings();
        });
    };
    cmd_.addListener([this](const QString& t) { console_.print(t); });
    {   // Ship assets: embedded, or from disk with --assets (for iterating on parts in Blender)
        const QString root = opt.assets.isEmpty() ? QStringLiteral(":/assets") : opt.assets;
        lib_.load(root, opt.overlays);
        for (const QString& o : opt.overlays) qInfo("assets: local folder %s", qPrintable(o));
        for (const QString& e : lib_.errors()) qCritical("assets: %s", qPrintable(e));
        for (const QString& w : lib_.warnings()) qWarning("assets: %s", qPrintable(w));
        qInfo("assets: %d parts, %zu ships, %d materials from %s", lib_.partCount(), lib_.ships().size(),
              int(lib_.materials().size()), qPrintable(root));
        // Flight models from the ship files (core/ShipSpec): every hull that builds is registered; the Metis is the default
        for (const sj::asset::ShipModel* m : lib_.ships()) {
            sj::ShipSpec spec;
            QStringList problems;
            const bool ok = sj::asset::buildShipSpec(lib_, *m, spec, problems);
            for (const QString& p : problems) {
                if (ok) qInfo("ship spec: %s", qPrintable(p));
                else qWarning("ship spec: %s", qPrintable(p));
            }
            if (ok) sj::registerShipSpec(std::move(spec));
        }
        world_.tankerHull = sj::findShipSpec("carme");   // the drone tanker (refuelling 2a)
        world_.depotHull = sj::findShipSpec("depot");    // the fuel depot, its stand-in station
        world_.ship.setSpec(sj::defaultShipSpec());   // the world was made before the specs were known
        world_.ship.reset(world_.ship.pos, world_.ship.vel, world_.ship.q);
        qInfo("ship: %s, %.0f kg full, flight model from %s", world_.ship.spec->name.c_str(), world_.ship.mp.mass,
              sj::findShipSpec(world_.ship.spec->id) ? "its ship file" : "code (ShipDesign.h)");
    }
    // Displays: the built-in HUD layouts and the flown ship's screens (the player's config replays over them)
    surfaces_.reset(flownDef());
    screensFor_ = world_.ship.spec;
    registerCommands();
    setupBus();
    if (opt.hangar) {
        savedView_ = {chaseDist_, orbitYaw_, orbitPitch_, cockpit_};
        hangar_ = true;
        cockpit_ = false;
        const auto ships = lib_.ships();
        for (size_t i = 0; i < ships.size(); ++i) if (ships[i]->def->id == opt.ship) hangarIdx_ = int(i);
        hangarSkin_ = std::max(0, opt.skin);
        if (const auto* m = hangarShip()) chaseDist_ = m->radius * 2.4;
        orbitYaw_ = opt.orbitYawDeg * kDeg;
    }
    if (!opt.menu.isEmpty()) {
        menu_.open("main");
        const QStringList m = opt.menu.split(':');
        if (m[0] == "settings") { menu_.open("settings"); menu_.setTab(m.value(1).toInt()); }
    }
    QRandomGenerator rng(11);
    for (int i = 0; i < kDustCount; ++i)
        dust_.push_back({rng.generateDouble() * kDustBox, rng.generateDouble() * kDustBox, rng.generateDouble() * kDustBox});
    headYaw_ = startHeadYaw_ = opt.headYawDeg * kDeg;
    headPitch_ = startHeadPitch_ = opt.headPitchDeg * kDeg;
    orbitYaw_ = opt.orbitYawDeg * kDeg;
    world_.targetStartRange = opt.targetRange;
    world_.dronesEnabled = opt.drones;
    world_.dronesPassive = opt.passiveDrones;
    world_.localName = qEnvironmentVariable("USER", QHostInfo::localHostName()).left(24).toStdString();
    // The saved configuration (config.cfg, autoexec.cfg); command-line options win.
    loadConfig();
    if (opt.view) cockpit_ = opt.view == 1;   // a command-line view beats the saved one
    startBus();
    if (!opt.name.isEmpty()) world_.localName = opt.name.left(24).toStdString();
    if (opt.faction >= 0) world_.localFaction = std::clamp(opt.faction, 0, kFactionCount - 1);
    if (opt.renderHeight >= 0) settings_.renderHeight = opt.renderHeight;
    if (opt.msaa >= 0) settings_.msaa = opt.msaa;
    applySettings();
    for (QChar ch : opt.hold.toUpper()) cmd_.keyEvent(ch == ' ' ? QStringLiteral("SPACE") : QString(ch), true);   // testing
    if (opt.epochHours != 0) world_.epochJD = sj::ephem::kGameEpoch + opt.epochHours / 24.0;
    world_.spectator = opt.server;
    world_.reset();
    if (opt.aim == "sun") aimAt(world_.sunDir);
    else if (opt.aim == "jupiter") aimAt(normalized(world_.jupiterPos() - world_.ship.pos));
    else if (opt.aim == "antisun") aimAt(normalized(-world_.sunDir + normalized(world_.ship.pos) * -0.6));   // sun behind, Io ahead-below
    if (!opt.aim.isEmpty()) world_.ship.qPod = podTarget_;   // start already looking there
    if (opt.network) {
        net_ = std::make_unique<NetSession>(world_, QString::fromStdString(world_.localName), opt.autoJoin);
        community_ = std::make_unique<CommunityShips>(opt.assets.isEmpty() ? QStringLiteral(":/assets") : opt.assets);
        wireCommunityShips();
        net_->onTeleported = [this] {   // a plan made from the old place is no use
            if (autopilot_.active()) { autopilot_.disengage(); logAutopilot("teleported"); }
            podTarget_ = world_.ship.qPod;   // staged turned (a coupling test): aim where we now point
        };
        net_->firstPort = quint16(opt.port);
        net_->announceOnLan = opt.announce;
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
    if (!opt.cmd.isEmpty())   // once the window exists (so window and quit commands behave normally)
        QTimer::singleShot(0, this, [this] {
            const QString out = cmd_.execute(opt_.cmd);
            if (!out.isEmpty()) { console_.print(out); qInfo("--cmd: %s", qPrintable(out)); }
        });
}

GameWindow::~GameWindow() {
    saveSettings();
    makeCurrent();
}

void GameWindow::start() {
    if (settingsWritable_ && settings_.fullscreen) {
        showFullScreen();
    } else {
        if (opt_.window.isValid()) resize(opt_.window);
        else resize(settingsWritable_ ? settings_.windowW : 1600, settingsWritable_ ? settings_.windowH : 900);
        // A screenshot run must not take the keyboard or the mouse: someone working in another window would steer the
        // capture, and lose their keys to it. The window shows, but takes no focus and lets input pass through
        if (opt_.noInput) setFlags(flags() | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
        show();
    }
}

void GameWindow::startHeadless() {
    clock_.start();
    auto* t = new QTimer(this);
    t->setTimerType(Qt::PreciseTimer);
    connect(t, &QTimer::timeout, this, [this] { tickUnseen(); });
    t->start(8);   // ms: 125 frames a second, so the network's 30-60 Hz sends keep their pace
#ifdef Q_OS_UNIX
    auto* n = new QSocketNotifier(0, QSocketNotifier::Read, this);   // commands typed into the terminal
    connect(n, &QSocketNotifier::activated, this, [this] { readConsoleLine(); });
#endif
    qInfo("headless: %s; type commands here (help lists them, quit stops)", opt_.server ? "dedicated server, no ship of our own" : "pilot");
}

void GameWindow::tickUnseen() {
    const double now = clock_.elapsed() / 1000.0;
    const double dt = std::clamp(now - lastT_, 0.0, 0.1);
    lastT_ = now;
    frameDt_ = dt;
    simulate(now, dt);
    if (!simFrozen()) {
        updateFocus();
        processEvents();
        updateAlerts(dt);
    }
    wasAlive_ = world_.self.alive;
    ++frame_;
}

void GameWindow::readConsoleLine() {
    QTextStream in(stdin);
    const QString line = in.readLine();
    if (line.isNull()) {   // end of input (stdin closed, or not a terminal): stop listening, keep running
        if (auto* n = findChild<QSocketNotifier*>()) n->setEnabled(false);
        return;
    }
    if (line.trimmed().isEmpty()) return;
    const QString out = cmd_.execute(line);
    if (!out.isEmpty()) { std::fputs(qPrintable(out + "\n"), stdout); std::fflush(stdout); }
}

void GameWindow::savePendingShot() {   // the "screenshot" command
    if (pendingShot_.isEmpty()) return;
    const qreal dpr = devicePixelRatio();
    const int fw = int(width() * dpr), fh = int(height() * dpr);
    QImage img(fw, fh, QImage::Format_RGBA8888);
    auto* f = context()->functions();
    f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    f->glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, img.bits());
    const bool ok = img.flipped(Qt::Vertical).save(pendingShot_);
    cmd_.print(ok ? "saved " + pendingShot_ : "error: cannot write " + pendingShot_);
    qInfo("screenshot %s: %s", qPrintable(pendingShot_), ok ? "saved" : "failed");
    pendingShot_.clear();
}

void GameWindow::resizeGL(int w, int h) {
    // Remember a hand-resized window (saved on exit).
    if (visibility() == QWindow::Windowed && !settings_.fullscreen && w > 0 && h > 0) {
        settings_.windowW = w;
        settings_.windowH = h;
    }
}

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
    if (opt_.noInput) on = false;   // never grab the mouse in a screenshot run or a bus-driven copy (see start())
    captured_ = on;
    setCursor(on ? Qt::BlankCursor : Qt::ArrowCursor);
    setMouseGrabEnabled(on);
    if (on) QCursor::setPos(screen(), mapToGlobal(QPoint(width() / 2, height() / 2)));
    if (!on) { cmd_.execute("-fire"); if (cmd_.actionDown("freelook")) cmd_.execute("-freelook"); }
}

void GameWindow::initializeGL() {
    renderer_.init(&lib_);
    clock_.start();
    // The simulation mustn't stop when the drawing does. A hidden or covered window can be held to a frame a second by the
    // desktop; each frame steps at most 0.1 s, so our clock fell behind and we sent a position a second, and other pilots
    // saw us drift and snap back about 1.4 m once a second. When no frame has come for 50 ms, step without one.
    if (opt_.screenshot.isEmpty()) {
        auto* t = new QTimer(this);
        t->setTimerType(Qt::PreciseTimer);
        connect(t, &QTimer::timeout, this, [this] {
            if (clock_.elapsed() / 1000.0 - lastT_ > 0.05) {
                if (unseenSteps_++ == 0) qInfo("window not being drawn: the simulation goes on without frames");
                tickUnseen();
            }
        });
        t->start(8);
    }
}

void GameWindow::notice(const QString& text) {
    const long t = long(world_.time);
    const QString stamp = QString("T+%1:%2:%3").arg(t / 3600, 2, 10, QChar('0')).arg(t / 60 % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'));
    if (!statusLog_.isEmpty() && statusLog_.front().endsWith("  " + text)) return;   // no repeats
    statusLog_.prepend(stamp + "  " + text);
    while (statusLog_.size() > 40) statusLog_.removeLast();
}

void GameWindow::toast(const QString& text, double seconds) {
    notice(text);
    if (opt_.headless) qInfo("toast: %s", qPrintable(text));   // no screen: the terminal is where it's seen
    busEvent(QJsonObject{{"type", "toast"}, {"text", text}});
    toasts_.push_back({text, lastT_ + seconds});
    if (toasts_.size() > 5) toasts_.erase(toasts_.begin());
}

void GameWindow::say(VoiceLine line, bool urgent, const QString& text) {
    busEvent(QJsonObject{{"type", "voice"}, {"line", int(line)}, {"urgent", urgent}});
    audio_.say(line, urgent);
    if (!text.isEmpty()) toast(text);
}

Controls GameWindow::buildControls(double dt) {
    double yaw = 0, pitch = 0, roll = 0;
    if (cmd_.actionDown("aim.left")) yaw += kKeyAimRate * dt;
    if (cmd_.actionDown("aim.right")) yaw -= kKeyAimRate * dt;
    if (cmd_.actionDown("aim.up")) pitch -= kKeyAimRate * dt;
    if (cmd_.actionDown("aim.down")) pitch += kKeyAimRate * dt;
    if (cmd_.actionDown("roll.left")) roll -= kKeyAimRate * dt;
    if (cmd_.actionDown("roll.right")) roll += kKeyAimRate * dt;
    if (yaw || pitch || roll) rotateAim(yaw, pitch, roll);

    Controls c;
    c.podTarget = podTarget_;
    Vec3 cmd{};
    if (cmd_.actionDown("thrust.forward")) cmd.z += 1;
    if (cmd_.actionDown("thrust.back")) cmd.z -= 1;
    if (cmd_.actionDown("thrust.left")) cmd.x += 1;
    if (cmd_.actionDown("thrust.right")) cmd.x -= 1;
    if (cmd_.actionDown("thrust.up")) cmd.y += 1;
    if (cmd_.actionDown("thrust.down")) cmd.y -= 1;
    c.thrustCmd = cmd;
    {   // Close-quarters aids: the thrust limit, proximity shaping and the dampeners (core/FlightAssist)
        const Ship& s = world_.ship;
        if (dampeners_) {   // they let go on death, when the target they hold goes, or past 2.5 km (core/FlightAssist)
            const bool has = world_.focusValid();
            const double range = has ? norm(world_.focusPos() - s.bodyOrigin()) : 1e18;
            if (const char* why = dampenerCut(world_.self.alive, dampTarget_ != kNoTarget, has, range)) {
                dampeners_ = false;
                dampTarget_ = kNoTarget;
                toast(QString("Dampeners off: ") + why, 3);
                qInfo("dampeners off: %s", why);
            } else if (has) dampTarget_ = world_.focusId;   // a newly locked target, in range, is held to
        }
        if (norm(cmd) > 1e-6 && norm(cmd - lastInput_) < 1e-6) inputHeld_ += dt; else inputHeld_ = 0;
        lastInput_ = cmd;
        AssistInput in;
        in.input = norm(cmd) > 1e-6 ? s.thrustFrame().rotate(normalized(cmd)) : Vec3{};
        in.held = inputHeld_;
        in.dampen = dampeners_ && !autopilot_.active();   // the autopilot flies its own burns (and any assist thrust would take the ship back from it)
        in.proximity = proximityAssist_;
        in.hasTarget = world_.focusValid();
        if (in.hasTarget) { in.relVel = s.vel - world_.focusVel(); in.range = std::max(0.0, norm(world_.focusPos() - s.bodyOrigin())); }
        in.limit = thrustLimit_;
        in.aMax = s.maxAccel();
        const AssistOutput o = flightAssist(in);
        if (o.world) { c.useWorldThrust = true; c.thrustWorld = o.thrustWorld; }
        c.maxAccel = o.maxAccel;
        c.rcsOnly = o.rcsOnly;
        assistDamping_ = o.damping && (o.world || norm(cmd) < 1e-6);
        assistShaped_ = o.shaped;
    }
    if (cmd_.actionDown("match")) {
        // Velocity assist: thrust against the relative velocity, easing off as it approaches zero.
        const Vec3 v = world_.relativeVelocity(ref_);
        const double vm = norm(v);
        if (vm > 0.2) {
            c.useWorldThrust = true;
            c.thrustWorld = -v;
            c.maxAccel = std::min(std::max(0.3, vm / 1.5), std::max(0.02, thrustLimit_ * world_.ship.maxAccel()));
            c.rcsOnly = c.maxAccel <= kRcsFineAccel;   // the last of it on the jets alone, without swinging the hull
        }
    }
    c.fire = cmd_.actionDown("fire");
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
        const Vec3 fwd = qc.rotate({0, 0, 1});
        const Vec3 X = normalized(cross(qc.rotate({0, 1, 0}), fwd));
        cam.q = Quat::fromBasis(X, cross(fwd, X), fwd);
        const Vec3 focus = hangarMoveShip_ ? s.pos : s.pos + s.q.rotate(hangarShipOff_) + hangarTurntable().rotate(hangarFocus_);
        cam.pos = focus + hangarEyeOffset(orbitYaw_, orbitPitch_);
        cam.fovDeg = 45;
        if (hangarOrtho_) cam.orthoHalf = float(chaseDist_ * std::tan(22.5 * kDeg));   // frames the look point as the 45-degree view does
        return cam;
    }
    if (cockpit_) {
        const Quat head = headQuat();
        const Quat tilt = Quat::fromAxisAngle({1, 0, 0}, headTilt_.x) * Quat::fromAxisAngle({0, 1, 0}, headTilt_.y) *
                          Quat::fromAxisAngle({0, 0, 1}, headTilt_.z);
        cam.q = (s.qPod * head * tilt).normalized();
        // The head turns about the eye, not the pod's origin: in a fixed cockpit the eye sits metres from it (Thebe 2.5 m),
        // and swinging it round the origin put the camera outside the hull. (A gimballed pod's eye is its origin.)
        cam.pos = pod + s.qPod.rotate(s.spec->eye + headOff_);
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
    // The fuel line, once linked: straight when taut, bowed when slack (its length is fixed), white going amber then red
    // as it strains. Drawn as a thin line with a faint glow (a lit tube would be better: later).
    if (sj::Vec3 dro, pro; world_.fuel.state == sj::FuelLink::State::Linked && !world_.fuel.hold && world_.fuelEnds(dro, pro)) {   // a boom's lock has no line
        const double L = world_.fuelLine.length, d = norm(pro - dro);
        const double strain = std::clamp(world_.fuel.stretch / world_.fuelLine.breakStretch, 0.0, 1.0);
        const float cr = 1.0f, cg = float(1.0 - 0.6 * strain), cb = float(std::max(0.0, 0.9 - 1.2 * strain));
        const sj::Vec3 ax = normalized(pro - dro, {0, 0, 1});
        sj::Vec3 side = cross(ax, world_.ship.q.rotate({1, 0, 0}));
        side = norm(side) > 1e-3 ? normalized(side) : sj::Vec3{0, 1, 0};
        // Slack shows as a gentle bow (a free-falling line has no sag to speak of): at most about an eighth of the gap
        const double bow = d < L ? std::min(0.3 * std::sqrt(L * L - d * d), 0.12 * d + 0.5) : 0.0;
        sj::Vec3 prev = dro;
        for (int k = 1; k <= 24; ++k) {
            const double u = k / 24.0;
            const sj::Vec3 p = dro + (pro - dro) * u - side * (bow * 4 * u * (1 - u));
            line(prev, p, cr, cg, cb, 0.95f);
            const auto a = rel(prev), b = rel(p);
            in.beams.push_back({a[0], a[1], a[2], b[0], b[1], b[2], cr, cg, cb, 0.25f, 0.05f, 1.5f});
            prev = p;
        }
    }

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
        line(head, head + vdir * streak, 0.75f, 0.8f, 0.9f, 0.27f * fade);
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
    audio_.setServo(alive ? float(std::min(1.0, norm(s.wPod) / s.spec->podRate)) : 0.0f);
    if (world_.ship.spec != screensFor_) {   // a new hull (ship.hull, or a respawn in one): its own cockpit screens
        surfaces_.setScreens(flownDef());
        screensFor_ = world_.ship.spec;
        screenTimer_ = 0;
    }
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

// Focus: a target the pilot locked (target.* commands) stays until it dies or is released. Otherwise the hostile nearest
// the aim (within 15 degrees); otherwise keep the current one while it lives, else the nearest hostile.
void GameWindow::updateResupplyScreen() {
    // Shown while our boom is out or coupled (or, with a probe, a line asked for); the screen gets its own task back after.
    // A direct swap, not display.assign: it isn't the player's layout, so it is never saved.
    const bool want = world_.self.alive && world_.wantsResupply() && !resupplyScreen_.isEmpty();
    auto find = [this](const QString& id) -> ScreenSurface* {
        for (ScreenSurface& sc : surfaces_.screens()) if (sc.def.id == id) return &sc;
        return nullptr;
    };
    if (!resupplyOn_.isEmpty() && (!want || resupplyOn_ != resupplyScreen_)) {
        if (ScreenSurface* sc = find(resupplyOn_); sc && sc->task == "resupply") sc->task = resupplySaved_;
        resupplyOn_.clear();
    }
    if (want && resupplyOn_.isEmpty())
        if (ScreenSurface* sc = find(resupplyScreen_); sc && sc->task != "resupply") { resupplySaved_ = sc->task; sc->task = "resupply"; resupplyOn_ = resupplyScreen_; }
    // The chase view has no screens to look at: the display goes on its HUD, middle right (empty by default)
    const bool wantHud = world_.self.alive && world_.wantsResupply();
    HudSurface* hs = nullptr;
    for (HudSurface& s : surfaces_.chaseHud()) if (s.id == "hud.mr") hs = &s;
    if (!hs) return;
    if (wantHud && !resupplyHudOn_ && hs->task != "resupply") { resupplyHudSaved_ = hs->task; hs->task = "resupply"; resupplyHudOn_ = true; }
    else if (!wantHud && resupplyHudOn_) { if (hs->task == "resupply") hs->task = resupplyHudSaved_; resupplyHudOn_ = false; }
}

void GameWindow::lockTarget(int id) {
    if (id == sj::kNoTarget) return;
    world_.focusId = id;
    focusLocked_ = true;
    // No toast: it sat over the readouts at every lock, all through a fight. The target box and its label show the change
}

void GameWindow::updateFocus() {
    if (focusLocked_ && world_.focusValid()) return;   // a locked tanker stays locked; only hostiles are picked unasked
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
        if (id == kJupiterId) return "Jupiter";
        const RemoteShip* r = world_.remote(id);
        return r ? QString::fromStdString(r->name) : isDroneId(id) ? QString("a drone") : QString("pilot %1").arg(id);
    };
    for (const GameEvent& e : world_.events) {
        if (e.id <= seenEvent_) continue;
        seenEvent_ = e.id;
        if (bus_) {
            const char* weapon = e.kind == Weapon::Plasma ? "plasma" : e.kind == Weapon::Slug ? "coilgun" : "impact";
            busEvent(QJsonObject{{"type", e.type == EventType::Hit ? "hit" : "kill"}, {"shooter", e.shooter}, {"victim", e.victim},
                                 {"shooter_name", nameOf(e.shooter)}, {"victim_name", nameOf(e.victim)}, {"weapon", weapon},
                                 {"you_shot", e.shooter == world_.localId}, {"you_were_hit", e.victim == world_.localId}});
        }
        if (e.type == EventType::Hit && e.victim == world_.localId && e.kind != Weapon::Impact) {
            // Taking a hit: shake and a loud structure-borne impact, distinct per weapon.
            const bool slug = e.kind == Weapon::Slug;
            trauma_ = std::min(1.0, trauma_ + (slug ? 0.9 : 0.3));
            audio_.impact(slug);
            if (!isEnvironment(e.shooter) && e.shooter != world_.localId) hitBy_[e.shooter] = world_.time;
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
            else if (e.shooter == kJupiterId) msg = QString("%1 burned up in Jupiter's atmosphere").arg(nameOf(e.victim));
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
        headYaw_ = startHeadYaw_;   // 0 unless a screenshot run turned the head (--head-yaw, --head-pitch)
        headPitch_ = startHeadPitch_;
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
    const double heat = s.heat / s.spec->heatMax;
    if (heat > 0.92 && !heatCritWarned_) { heatCritWarned_ = true; say(VoiceLine::HeatCritical, true, QString()); }   // voice only: the banner says it
    else if (heat > 0.75 && !heatWarned_) { heatWarned_ = true; say(VoiceLine::HeatWarning, false, QString()); }   // no toast: the banner says it
    if (heat < 0.85) heatCritWarned_ = false;
    if (heat < 0.65) heatWarned_ = false;
    // Propellant
    const double prop = s.prop / s.spec->propMax;
    if (prop < 0.05 && !propCritWarned_) {
        propCritWarned_ = true; say(VoiceLine::PropellantCritical, true, "PROPELLANT CRITICAL");
        qInfo("propellant critical: %.0f kg left (%.0f s since spawn)", s.prop, world_.time - me.spawnedAt);
    } else if (prop < 0.15 && !propLowWarned_) {
        propLowWarned_ = true; say(VoiceLine::PropellantLow, false, "Propellant low");
        qInfo("propellant low: %.0f kg left (%.0f s since spawn)", s.prop, world_.time - me.spawnedAt);
    }
    {   // The critical alarm repeats while a gauge is critical (the voice line is said once); alarm.silence quiets it until
        // that quantity gets worse again or a new one goes critical
        std::array<bool, kAlarms> crit;
        std::array<double, kAlarms> worse;
        criticalState(crit, worse);
        bool sound = false;
        for (int i = 0; i < kAlarms; ++i) {
            const double step = i == 2 ? 0.1 : 0.02;
            if (!crit[i]) alarmSilenced_[i] = false;
            else if (alarmSilenced_[i] && worse[i] > alarmSilencedAt_[i] + step) alarmSilenced_[i] = false;
            if (crit[i] && !alarmSilenced_[i]) sound = true;
        }
        alarmTimer_ -= dt;
        if (!sound) alarmTimer_ = 1.0;   // the first burst a second after it goes critical: clear of the voice line's own chime
        else if (alarmTimer_ <= 0) { audio_.alarm(); alarmTimer_ = 2.0; }
    }
    {   // Their coupling behind ours: fouling the boom or the cockpit. The critical alarm, every second, at once.
        const bool tooClose = world_.couplingTooClose();
        couplingAlarmTimer_ -= dt;
        if (!tooClose) couplingAlarmTimer_ = 0;
        else if (couplingAlarmTimer_ <= 0) { audio_.alarm(); couplingAlarmTimer_ = 1.0; }
        if (tooClose != couplingTooCloseLogged_) { couplingTooCloseLogged_ = tooClose; qInfo("resupply: %s", tooClose ? "TOO CLOSE: their coupling is behind ours" : "no longer too close"); }
    }
    if (s.tel.dry && !dryLogged_) { dryLogged_ = true; qInfo("NO PROPELLANT: tank dry %.0f s after spawn", world_.time - me.spawnedAt); }
    // Altitude: periapsis under 30 km while descending
    {   // about whichever body dominates here
        const World::OrbitInfo o = world_.orbitAbout(s.pos, s.vel);
        const Vec3 rel = s.pos - world_.bodyPos(o.body), relV = s.vel - world_.bodyVel(o.body);
        if (o.periAlt < 30e3 && dot(rel, relV) < 0 && !altitudeWarned_) { altitudeWarned_ = true; say(VoiceLine::AltitudeWarning, true, "ALTITUDE"); }
        if (o.periAlt > 50e3) altitudeWarned_ = false;
    }
    // Jupiter's atmosphere: heating, then burning through
    if (world_.atmosphere.heatW > 50e6 && !atmoWarned_) { atmoWarned_ = true; say(VoiceLine::HeatCritical, true, "Atmospheric entry: climb out"); }
    if (world_.atmosphere.heatW < 1e6) atmoWarned_ = false;
    // Incoming fire
    if (world_.nearMisses > seenNearMisses_ && incomingCooldown_ <= 0) { incomingCooldown_ = 6; say(VoiceLine::IncomingFire, false); }
    seenNearMisses_ = world_.nearMisses;
    // Refuelling: linked, and why a link ended (released by the pilot needs no call)
    {
        const sj::FuelLink& fl = world_.fuel;
        if (world_.fuelEvents > seenFuelEvents_) {
            seenFuelEvents_ = world_.fuelEvents;
            say(VoiceLine::FuelLinked, false, "Resupply line connected");
            qInfo("refuel: linked to %d (%.0f m line, %.0f kg/s)", fl.supplier, world_.fuelLine.length, world_.fuelLine.rate);
        }
        if (world_.boomCaptures > seenBoomCaptures_) {
            seenBoomCaptures_ = world_.boomCaptures;
            toast("Captured");
            qInfo("resupply: magnets captured supplier %d's coupling (roll %.1f deg off)", world_.boom.partner, world_.boom.rollErr);
        }
        if (world_.fuelDoneEvents > seenFuelDone_) {
            seenFuelDone_ = world_.fuelDoneEvents;
          if (!fuelDoneThisLink_) {   // once a link: topping off as the tank is drawn again would repeat it every few frames
            fuelDoneThisLink_ = true;
            const bool limited = limitedRequest(world_.fuelWant);
            if (limited || world_.isPilot(fl.supplier)) toast("Resupply complete");   // a pilot: what it offered is all there was
            else if (fl.ended == sj::FuelLink::End::Empty) toast("The tanker is empty");
            else say(VoiceLine::TanksFull, false, "Resupply complete");
            qInfo("resupply: done while coupled after %s; propellant %.0f kg", sj::describeItems(fl.moved).c_str(), s.prop);
          }
        }
        if (!fl.active()) fuelDoneThisLink_ = false;
        const bool linked = fl.state == sj::FuelLink::State::Linked;
        if (fuelWasLinked_ && !linked) {
            using E = sj::FuelLink::End;
            const bool limited = limitedRequest(world_.fuelWant);
            if (fl.hold && fl.ended == E::Broke) say(VoiceLine::FuelLineBroken, true, "RESUPPLY LINE BROKEN");
            else if (fl.hold) {}   // let go (or lost): the toast said so, or the panel does
            else if (fl.ended == E::Full && limited) toast("Resupply complete");
            else if (fl.ended == E::Full) say(VoiceLine::TanksFull, false, "Resupply complete");
            else if (fl.ended == E::Broke) say(VoiceLine::FuelLineBroken, true, "RESUPPLY LINE BROKEN");
            else if (fl.ended == E::Empty) toast("The tanker is empty");
            const char* why = fl.ended == E::Full ? "full" : fl.ended == E::Empty ? "supplier empty" : fl.ended == E::Broke ? "line broke"
                            : fl.ended == E::Released ? "released" : "lost";
            qInfo("refuel: ended (%s) after %s; propellant %.0f kg; couplings %.2f m apart, %.0f N", why,
                  sj::describeItems(fl.moved).c_str(), s.prop, fl.stretch, fl.tension);
            if (world_.given.any())
                qInfo("exchange: gave %d %s; propellant %.0f kg", world_.giveTo, sj::describeItems(world_.given).c_str(), s.prop);
        }
        fuelWasLinked_ = linked;
    }
    // Ship-to-ship exchange: offers, asks and answers, both ways (design note "Ship-to-ship exchange")
    for (const sj::World::DealMsg& m : world_.dealNotices) {
        using K = sj::World::DealMsg::Kind;
        const bool mine = m.from == world_.localId;
        const int other = mine ? m.to : m.from;
        const RemoteShip* r = world_.remote(other);
        const QString who = r ? QString::fromStdString(r->name) : QString("pilot %1").arg(other);
        const QString items = exchangeItems(m.items);
        const char* kind = m.kind == K::Offer ? "offer" : m.kind == K::Ask ? "ask" : m.kind == K::Ack ? "ack" : m.kind == K::Nak ? "nak" : "cancel";
        qInfo("exchange: %s %s %s: %s", mine ? "sent" : "got", kind, qPrintable(who), qPrintable(items));
        if (mine) {
            if (m.kind == K::Offer) toast("OFFERED " + who.toUpper() + ": " + items);
            else if (m.kind == K::Ask) toast("ASKED " + who.toUpper() + ": " + items);
        } else if (m.kind == K::Offer || m.kind == K::Ask) {
            toast((m.kind == K::Offer ? "OFFER " : "ASK ") + who.toUpper() + ": " + items + " — ACK [ENTER] / NAK [BKSP]", 6.0);
            audio_.warning();
            if (world_.dealIn.valid && !opt_.headless)
                resupplyDialog_.incoming(who, m.kind == K::Offer, world_.dealIn.msg.items, world_.dealIn.expires,
                                         [this](const QString& c) { cmd_.print(cmd_.execute(c)); });
            afterResupplyDialog();
        }
        else if (m.kind == K::Ack) toast(who.toUpper() + ": ACCEPTED");
        else if (m.kind == K::Nak) toast(who.toUpper() + ": REFUSED");
    }
    world_.dealNotices.clear();
    // What it was answering is gone (answered from the console, lapsed, or they took it back): so is the dialog
    if (resupplyDialog_.mode() == ResupplyDialog::Mode::Incoming && !world_.dealIn.valid) { resupplyDialog_.close(); afterResupplyDialog(); }
    if (resupplyDialog_.active() && !world_.self.alive) { resupplyDialog_.close(); afterResupplyDialog(); }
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
        busEvent(QJsonObject{{"type", "wave"}, {"wave", world_.wave + 1}, {"drones", n}, {"level", world_.droneLevel}});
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

namespace {
QString span(double s) {   // 54h 21m, 12m 04s, 36s
    s = std::max(0.0, s);
    const long t = long(s + 0.5);
    if (t >= 3600) return QString("%1h %2m").arg(t / 3600).arg(t / 60 % 60, 2, 10, QChar('0'));
    if (t >= 60) return QString("%1m %2s").arg(t / 60).arg(t % 60, 2, 10, QChar('0'));
    return QString("%1s").arg(t);
}
QString mps(double v) { return QString("%L1 m/s").arg(v, 0, 'f', 0); }
} // namespace

QString GameWindow::statusNowText(const sj::nav::Gate& g0) const {
    using P = sj::nav::Autopilot::Phase;
    const sj::nav::Autopilot& g = guide();
    const QString to = kBodyInfo[navTarget_].name;
    const int from = world_.dominantBody(world_.ship.pos);
    const bool ap = autopilot_.active();
    const QString who = ap ? QString("Autopilot to %1").arg(to) : QString("Flight director to %1").arg(to);
    const bool burning = g0.burning || g0.burnNow;
    const double ign = g0.tIgnite - world_.time, cut = g0.tCutoff - world_.time;
    const QString orbit = QString("%1 km orbit").arg(g.altitude() / 1000, 0, 'f', 0);
    QString kind = QString::fromStdString(g0.name);
    if (g.phase() == P::Depart || g.phase() == P::Wait) kind = "departure";
    else if (g.phase() == P::Arrive && kind == "burn") kind = navTarget_ == kJupiter ? "orbit insertion" : "capture";
    if (burning)
        return QString("%1: %2 burn, %3 to go, cut-off in %4%5").arg(who, kind, mps(g0.dv), span(cut),
                                                                     ap ? QString() : QString(" (hold W, stay in the gate)"));
    switch (g.phase()) {
    case P::Wait:
        return QString("%1: waiting for the window to leave %2 orbit; departure burn in %3 (%4)").arg(who, kBodyInfo[from].name, span(ign), mps(g0.dv));
    case P::Depart:
        return QString("%1: departure burn in %2 (%3)%4").arg(who, span(ign), mps(g0.dv), ign < 60 ? QString(", turning onto it") : QString());
    case P::Coast:
        return QString("%1: coasting, arrival in %2; %3 burn in %4 (%5)").arg(who, span(g.arrivalTime() - world_.time), kind, span(ign), mps(g0.dv));
    case P::Arrive:
        return QString("%1: arriving; %2 burn in %3 (%4) for a %5").arg(who, kind, span(ign), mps(g0.dv), orbit);
    default:
        return QString("%1: %2").arg(who, QString::fromStdString(g.status()));
    }
}

HudContext GameWindow::hudContext(const CameraState& cam) const {
    HudContext hc;
    hc.world = &world_;
    hc.shipModel = world_.ship.spec ? lib_.ship(QString::fromStdString(world_.ship.spec->id)) : nullptr;
    hc.viewProj = Renderer::shipProjection(cam.fovDeg, cam.aspect) * Renderer::viewRotation(cam.q);
    hc.camPos = cam.pos;
    hc.size = uiSize();   // drawn through a painter scaled by uiScale()
    hc.cockpit = cockpit_;
    hc.fov = cockpit_ ? fovCockpit_ : fovChase_;
    hc.chaseDist = chaseDist_;
    hc.ref = ref_;
    hc.help = help_;
    hc.captured = captured_ || !opt_.screenshot.isEmpty();
    hc.paused = paused_;
    hc.matching = cmd_.actionDown("match");
    hc.dampenOn = dampeners_;
    hc.damping = assistDamping_;
    hc.shaped = assistShaped_;
    hc.thrustLimit = thrustLimit_;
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
    hc.navTarget = navTarget_;
    hc.wallClock = clock_.elapsed() / 1000.0;
    for (const ScreenSurface& sc : surfaces_.screens())   // the radar on a cockpit screen: the HUD's copy stands down
    {
        if (sc.task == "radar.screen" && sc.power == Power::On) hc.radarOnScreen = true;
        if (sc.task == "status" && sc.power == Power::On) hc.stripOn = true;
    }
    // The marker captions: the first 15 s (with the controls hint), then a 2 s fade; screenshots show the steady state
    hc.readouts = hudReadouts_;
    hc.targetLabel = hudTargetLabel_;
    hc.markerLabels = markerLabels_ ? 1.0 : !opt_.screenshot.isEmpty() ? 0.0 : std::clamp((17.0 - hc.wallClock) / 2.0, 0.0, 1.0);
    hc.warp = effWarp_;
    hc.warpSet = warp_;
    hc.warpAim = warpAim_;
    hc.navPhase = navTarget_ >= 0 && warpSafe();
    if (navTarget_ >= 0) {
        const Ship& s = world_.ship;
        const sj::nav::Autopilot& g = guide();
        using P = sj::nav::Autopilot::Phase;
        auto hm = [](double sec) { sec = std::max(0.0, sec); const int m = int(sec / 60 + 0.5); return m >= 60 ? QString("%1 h %2 min").arg(m / 60).arg(m % 60, 2, 10, QChar('0')) : QString("%1 min").arg(m); };
        const Vec3 d = world_.bodyPos(navTarget_) - s.pos;
        const Vec3 vRel = s.vel - world_.bodyVel(navTarget_);
        hc.nav.push_back({"Target [J]", kBodyInfo[navTarget_].name});
        hc.nav.push_back({"Range", fmtDist(norm(d) - kBodyInfo[navTarget_].radius)});
        hc.nav.push_back({"Speed vs. target", QString("%1 m/s").arg(norm(vRel), 0, 'f', 0)});
        hc.nav.push_back({"Closing", QString("%1 m/s").arg(dot(vRel, d / norm(d)), 0, 'f', 0)});
        const bool trip = g.phase() == P::Wait || g.phase() == P::Depart || g.phase() == P::Coast || g.phase() == P::Arrive;
        if (trip) {
            const double burnAt = g.nextBurnAt(world_);
            const bool now = g.burning();
            (void)burnAt; (void)now;
            const std::vector<sj::nav::Gate>& gs = currentGates();
            (void)burnAt; (void)now;
            if (!gs.empty()) {
                const sj::nav::Gate& g0 = gs[0];
                HudContext::GateView gv{QString::fromStdString(g0.name), g0.pos, g0.vel, g0.dir, g0.radius, g0.tIgnite - world_.time, g0.tCutoff - world_.time, g0.dv, g0.burning || g0.burnNow, {}};
                hc.gates.push_back(gv);
                hc.burnPreview = [this] { return currentPreview(); };
                const double ign = g0.tIgnite - world_.time;
                const bool burning = g0.burning || g0.burnNow;
                // On or off course: the drive axis while the autopilot flies, your aim when you fly by hand
                const Vec3 looking = autopilot_.active() ? s.bodyForward() : s.podForward();
                hc.aimOffDeg = norm(g0.dir) > 0.5 ? std::acos(std::clamp(dot(looking, g0.dir), -1.0, 1.0)) / kDeg : 180;
                const double bodyOff = norm(g0.dir) > 0.5 ? std::acos(std::clamp(dot(s.bodyForward(), g0.dir), -1.0, 1.0)) / kDeg : 180;
                // OFF COURSE from a minute out when you fly; the autopilot turns on from 90 s, so for it the alarm waits
                // until 30 s: by then off course means something is wrong, not that it's still turning
                hc.gateArmed = burning || ign < (autopilot_.active() ? 30 : 60);
                hc.gateReady = hc.aimOffDeg < 3.0 && bodyOff < 3.0;
                if (autopilot_.active())
                    hc.navInstruction = burning ? QString("AUTOPILOT — BURN") : QString("AUTOPILOT — COAST");
                else if (burning)
                    hc.navInstruction = hc.aimOffDeg > 5 ? QString("BURN — aim into the gate, hold W") : QString("BURN — hold W until the delta-v reaches 0");
                else if (ign <= 0)
                    hc.navInstruction = QString("BURN NOW — aim into the gate, hold W");
                else
                    hc.navInstruction = hc.gateReady || ign > 60 ? QString("COAST") : QString("COAST — aim into the gate");
                hc.statusNow = statusNowText(g0);
                hc.nav.push_back({"Next", burning ? QString("BURN, cut-off in %1").arg(hm(g0.tCutoff - world_.time)) : QString("COAST, burn in %1").arg(hm(ign))});
                hc.nav.push_back({burning ? "Delta-v to go" : "Burn delta-v", QString("%1 m/s, %2 s").arg(g0.dv, 0, 'f', 0).arg(g0.tCutoff - std::max(g0.tIgnite, world_.time), 0, 'f', 0)});
            } else {
                hc.nav.push_back({"Next", "no burn planned"});
            }
            const double trip = g.tripDvRemaining(world_);
            hc.navUnaffordable = trip > s.deltaV();
            hc.nav.push_back({"Trip delta-v", QString("%1 of %2 km/s").arg(trip / 1000, 0, 'f', 1).arg(s.deltaV() / 1000, 0, 'f', 1)});
        } else if (g.phase() == P::Done) {
            hc.nav.push_back({"Status", QString::fromStdString(g.status())});
            hc.statusNow = QString("%1: %2").arg(autopilot_.phase() == P::Done ? "Autopilot" : "Navigation", QString::fromStdString(g.status()));
        }
        hc.nav.push_back({"Delta-v in tank", QString("%1 km/s").arg(s.deltaV() / 1000, 0, 'f', 1)});
        hc.nav.push_back({"Autopilot [U]", autopilot_.active() ? QString::fromStdString(autopilot_.status()) : QString("off")});
    }
    hc.statusLog = statusLog_;
    hc.ejectHold = ejectHold_ / 1.5;
    return hc;
}

// One frame of the game without drawing it: input to controls, the fixed-step simulation, the autopilot and director,
// the network and the ship bus. The window calls it from paintGL; a headless copy from a timer.
void GameWindow::simulate(double now, double dt) {
    const Controls c = buildControls(dt);
    // Pilot input takes the ship back from the autopilot
    if (autopilot_.active() && (norm(c.thrustCmd) > 0 || c.useWorldThrust)) {
        autopilot_.disengage();
        logAutopilot("disengaged by the pilot");
        say(VoiceLine::AutopilotOff, true, "AUTOPILOT OFF — you have control");
    }
    if (warp_ > 1 && (sharedGame() || !warpSafe() || !world_.self.alive)) { warp_ = 1; toast("Time warp off"); qInfo("time warp off (shared game, hostiles or ship lost)"); }
    if (!paused_ && !simFrozen()) {
        // Time warp applies only while coasting: turns and burns run at 1x, then the warp ramps back up to the
        // pilot's chosen rate (warp_). Above 100x the coast takes longer steps rather than more of them.
        const sj::nav::Autopilot& gd = guide();
        const double nextIgn = [&] { const auto& g = currentGates(); return g.empty() ? 1e30 : g[0].tIgnite - world_.time; }();
        (void)gd;
        const bool pilotThrust = norm(c.thrustCmd) > 0 || c.useWorldThrust;
        // Eased, not jumped (core/TimeWarp.h): toward the chosen rate, but never faster than it could still ease down to
        // 1x by the next burn's lead-in (the autopilot turns onto it from 90 s out; flying by hand, its last minute).
        // Your own thrust and a burn under way are 1x at once.
        if (pilotThrust || warp_ <= 1 || (autopilot_.active() && autopilot_.burning())) effWarp_ = warpAim_ = 1;
        else {
            const double lead = autopilot_.active() ? 90 : 60;
            const double ceiling = nextIgn < 1e29 ? sj::warpCeiling(nextIgn - lead) : 1e30;
            warpAim_ = std::min<double>(warp_, ceiling);
            effWarp_ = std::min(sj::warpStep(effWarp_, warpAim_, dt), ceiling);
        }
        const double stepDt = effWarp_ > 100 ? kStep * effWarp_ / 100 : kStep;
        accum_ += dt * effWarp_;
        if (net_) accum_ += net_->takeClockDebt();   // keeping to the host's clock (a guest)
        int n = 0;
        const QElapsedTimer budget = [] { QElapsedTimer t; t.start(); return t; }();
        while (accum_ >= kStep && n < 30000) {
            Controls cs = c;
            if (scenario_ && scenario_->pilot(world_, cs)) {}   // the qualification course flies the ship itself
            else if (autopilot_.active()) autopilot_.control(world_, cs);
            else if (!pilotThrust && navTarget_ >= 0) {
                // Flying by hand: in the gate's last minute, with your aim in it, the flight computer swings the
                // body onto it (no thrust) so the drives light the moment you press W
                const auto& gg = currentGates();
                if (!gg.empty() && !gg[0].burnNow && gg[0].tIgnite - world_.time < 60 && norm(gg[0].dir) > 0.5 &&
                    std::acos(std::clamp(dot(world_.ship.podForward(), gg[0].dir), -1.0, 1.0)) < 20 * kDeg) {
                    cs.useWorldThrust = true;
                    cs.thrustWorld = gg[0].dir;
                    cs.maxAccel = 0;
                    cs.rcsAssist = false;
                    cs.bodyRateMax = 0.3;
                }
            }
            world_.coastFast = effWarp_ > 1;
            const bool longStep = stepDt > kStep && world_.ship.settled(cs) && accum_ >= stepDt;
            const double h = longStep ? stepDt : kStep;   // never a long step through a turn or a burn
            world_.step(h, cs);
            if (scenario_) scenario_->observe(world_, autopilot_);
            accum_ -= h;
            ++n;
            if ((n & 255) == 0 && budget.elapsed() > 40) { accum_ = 0; break; }   // the machine can't keep up: run slower than asked
        }
        checkScenario();
        // While the autopilot flies, the pod is locked to the drive axis; your aim takes over from there when it lets go
        if (autopilot_.active() || apWasActive_) podTarget_ = world_.ship.qPod;
        apWasActive_ = autopilot_.active();
        if (autopilot_.active() && autopilot_.status() != lastApStatus_) {
            lastApStatus_ = autopilot_.status();
            notice(QString("Autopilot: %1").arg(QString::fromStdString(lastApStatus_)));
        }
        if (autopilot_.phase() != lastApPhase_) {
            lastApPhase_ = autopilot_.phase();
            logAutopilot("phase");
            if (!autopilot_.active() && autopilot_.phase() != sj::nav::Autopilot::Phase::Off) {
                toast(QString("Autopilot: %1").arg(QString::fromStdString(autopilot_.status())));
                if (warp_ > 1) { warp_ = 1; qInfo("time warp 1x (autopilot finished)"); }
            }
        }
    }
    // Off course: aim outside the gate while it matters (its last minute, or burning) - a voice alert, at most every 4 s
    {
        const auto& gg = currentGates();
        if (!gg.empty() && norm(gg[0].dir) > 0.5 && !autopilot_.active()) {
            const bool burningG = gg[0].burnNow || gg[0].burning;
            const double T = burningG ? std::max(0.0, gg[0].tCutoff - world_.time) : std::max(0.0, gg[0].tIgnite - world_.time);
            const double k = std::clamp(1.0 - T / 120.0, 0.0, 1.0), outer = 2.0 + 43.0 * k * k;
            const double off = std::acos(std::clamp(dot(world_.ship.podForward(), gg[0].dir), -1.0, 1.0)) / kDeg;
            const double nowS = clock_.elapsed() / 1000.0;
            if ((burningG || gg[0].tIgnite - world_.time < 60) && off > outer && nowS - offCourseSaid_ > 4) {
                offCourseSaid_ = nowS;
                say(VoiceLine::OffCourse, true, QString());
            }
        }
    }
    // Flight director: the autopilot's guidance, run as advice whenever a nav target is set
    if (navTarget_ >= 0 && !autopilot_.active()) {
        const double nowS = clock_.elapsed() / 1000.0;
        const bool stale = director_.target() != navTarget_ || director_.phase() == sj::nav::Autopilot::Phase::Off ||
                           director_.phase() == sj::nav::Autopilot::Phase::Failed;
        if (stale && nowS - planAt_ > 5) { planAt_ = nowS; director_.setAdvisory(true); director_.engage(world_, navTarget_, defaultOrbitAlt(navTarget_)); }
        Controls scratch;
        if (world_.self.alive) director_.control(world_, scratch);
    } else if (navTarget_ < 0 && director_.phase() != sj::nav::Autopilot::Phase::Off) {
        director_.disengage();
    }
    if (net_) {
        net_->update(clock_.elapsed() / 1000.0, convergeRange_);
        for (const NetSession::Notice& n : net_->takeNotices()) {
            qInfo("net: %s", qPrintable(n.text));
            toast(n.text);
            if (n.voice >= 0) audio_.say(VoiceLine(n.voice));
        }
    }
    if (bus_) bus_->tick(world_.time);
    // Testing: SJ_DEBUG_INTERP=1 logs where every other pilot is drawn, each frame (relative to our ship, metres)
    static const bool debugInterp = qEnvironmentVariableIsSet("SJ_DEBUG_INTERP");
    if (debugInterp)
        for (const RemoteShip& r : world_.remotes)
            if (!r.drone) {
                const Vec3 d = r.pos - world_.ship.pos;
                qInfo("interp t=%.4f id=%d rel=%.3f %.3f %.3f", world_.time, r.id, d.x, d.y, d.z);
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
    if (cmd_.actionDown("eject") && world_.self.alive) {
        ejectHold_ += dt;
        if (ejectHold_ >= 1.5) {
            qInfo("eject: %s (propellant %.0f kg, hull %.0f%%)",
                  world_.ship.tel.dry ? "NO PROPELLANT" : "pilot choice", world_.ship.prop, world_.self.health);
            world_.eject();
            ejectHold_ = 0;
            ejectFired_ = true;   // its release isn't a tap
            cmd_.execute("-eject");
        }
    } else {
        ejectHold_ = 0;
    }
}

void GameWindow::paintGL() {
    const bool fixed = !opt_.screenshot.isEmpty();
    const double now = fixed ? frame_ / 60.0 : clock_.elapsed() / 1000.0;
    const double dt = std::clamp(now - lastT_, 0.0, 0.1);
    lastT_ = now;
    frameDt_ = dt;
    if (dt > 0) fps_ = fps_ * 0.95 + 0.05 / dt;
    if (unseenSteps_ > 0) { qInfo("window drawn again after %ld steps without frames", unseenSteps_); unseenSteps_ = 0; }

    simulate(now, dt);

    if (hangar_ && world_.self.alive && !wasAlive_ && sharedGame()) {   // respawned while in the hangar
        exitHangar();
        toast("Respawned: back to your ship", 3.0);
    }
    if (hangar_) wasAlive_ = world_.self.alive;
    if (hangar_) {
        if (!simFrozen()) {   // in a shared game the battle goes on: keep the alerts coming
            updateFocus();
            processEvents();
            updateAlerts(dt);
        }
        updateAudio(dt);
        RenderInput in;
        in.world = &world_;
        in.dt = float(dt);
        in.cam = camera();
        in.hangar = true;
        in.plainBackground = hangarPlain_;
        in.shipStyle = hangarStyle_;
        // Shots hold the exposure (a steady aperture as the camera passes bright and dark parts) and fade between each other
        in.lockExposure = hangarShot_ >= 0 || hangarShotNext_ >= 0;
        if (hangarShotNext_ >= 0) in.fade = float(std::clamp(hangarFadeOut_ / kShotFadeOut, 0.0, 1.0));
        else if (hangarShot_ >= 0) in.fade = float(std::clamp(hangarShotT_ / kShotFadeIn, 0.0, 1.0));
        if (const auto* m = hangarShip()) {
            if (hangarSpin_) hangarAngle_ += 0.25 * dt;
            flyHangar(dt);
            if (hangarShotNext_ >= 0) {   // fading out to the next shot; it starts in the dark
                hangarFadeOut_ -= dt;
                if (hangarFadeOut_ <= 0) {
                    hangarShot_ = hangarShotNext_;
                    hangarShotNext_ = -1;
                    hangarShotLast_ = hangarShot_;
                    hangarShotT_ = 0;
                    if (size_t(hangarShot_) < m->def->shots.size()) setHangarCamera(m->def->shots[size_t(hangarShot_)].from);
                }
            }
            if (hangarShot_ >= 0 && size_t(hangarShot_) < m->def->shots.size()) {   // a shot: ease from its start to its end camera
                const auto& sh = m->def->shots[size_t(hangarShot_)];
                hangarShotT_ += dt;
                const double u = sh.seconds > 0 ? std::clamp(hangarShotT_ / sh.seconds, 0.0, 1.0) : 1.0;
                const double e = u * u * (3 - 2 * u);
                sj::asset::ShotCamera k;
                double dy = std::fmod(sh.to.yaw - sh.from.yaw + 540.0, 360.0) - 180.0;   // the short way round
                k.yaw = sh.from.yaw + dy * e;
                k.pitch = sh.from.pitch + (sh.to.pitch - sh.from.pitch) * e;
                k.dist = sh.from.dist * std::pow(sh.to.dist / sh.from.dist, e);   // even zoom: distance changes by ratio
                auto at = [&](const sj::asset::ShotCamera& c) { return shotTarget(c); };
                k.look = at(sh.from) + (at(sh.to) - at(sh.from)) * float(e);
                setHangarCamera(k);
            }
            if (hangarChannels_.size() != m->def->channels.size()) hangarChannels_ = m->defaults();
            if (hangarAnim_) {   // sweep every joint through its declared range; turned off, the joints hold where they are
                hangarAnimT_ += dt;
                for (size_t i = 0; i < m->def->channels.size(); ++i) {
                    const auto& c = m->def->channels[i];
                    hangarChannels_[i] = 0.5 * (c.min + c.max) + 0.5 * (c.max - c.min) * std::sin(hangarAnimT_ * 0.6 + double(i) * 1.7);
                }
            }
            ShipDraw sd;
            sd.model = m;
            sd.pos = world_.ship.pos + world_.ship.q.rotate(hangarShipOff_);
            sd.q = hangarTurntable();
            sd.channels = hangarChannels_;
            sd.skin = std::min(hangarSkin_, int(m->skins.size()) - 1);
            in.showcase.push_back(sd);
        }
        const qreal dpr = devicePixelRatio();
        renderer_.setQuality({settings_.shadows, settings_.glare, settings_.lensFlare, settings_.eyeAdaptation, settings_.terrainDetail});
        renderer_.render(in, int(width() * dpr), int(height() * dpr), defaultFramebufferObject(), settings_.renderHeight, settings_.msaa);
        if (hud_ || menu_.isOpen() || console_.isOpen() || bindCapture_.active()) {
            QPainter p(this);
            if (hud_ && !menu_.isOpen()) drawHangar(p);
            p.scale(uiScale(), uiScale());
            menu_.draw(p, uiSize());
            console_.draw(p, uiSize(), clock_.elapsed() / 1000.0);
            bindCapture_.draw(p, uiSize());
        }
        savePendingShot();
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
        nextFrame();
        return;
    }
    updateFocus();
    updateResupplyScreen();
    processEvents();
    updateAlerts(dt);
    updateAudio(dt);
    updateHeadMotion(dt);
    wasAlive_ = world_.self.alive;

    RenderInput in;
    in.world = &world_;
    in.dt = float(dt);
    in.cam = camera();
    if (const QStringList hc = heldControls_.split(' ', Qt::SkipEmptyParts); hc.size() == 4) {
        in.holdControls = true;
        in.heldControls = QVector4D(hc[0].toFloat(), hc[1].toFloat(), hc[2].toFloat(), hc[3].toFloat());
    }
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
    HudContext hc = hudContext(in.cam);   // not const: the screens' rects are added after the render

    screenTimer_ -= dt;
    if (cockpit_ && screenTimer_ <= 0) {   // refresh the cockpit displays at 10 Hz
        screenTimer_ = 0.1;
        // Testing: SJ_SCREEN_DUMP=<dir> also writes each screen's image to <dir>/<screen id>.png (the last refresh wins)
        static const QString dumpDir = qEnvironmentVariable("SJ_SCREEN_DUMP");
        if (!dumpDir.isEmpty())
            for (const ScreenSurface& sc : surfaces_.screens()) surfaces_.drawScreen(sc, hc).save(dumpDir + "/" + sc.def.id + ".png");
        for (const ScreenSurface& sc : surfaces_.screens()) {
            // Only a screen that's on runs its task; off shows its fixed card (uploaded once); hidden is dark glass
            const bool same = sc.shown && sc.shownPower == sc.power && !surfaces_.identify;
            if (sc.power == Power::Hidden && !surfaces_.identify) renderer_.powerOffScreen(sc.def.display);
            else if (sc.power == Power::On || surfaces_.identify || !same)
                renderer_.setScreen(sc.def.display, surfaces_.drawScreen(sc, hc), sc.def.transparent, float(sc.opacity), float(sc.brightness));
            sc.shown = !surfaces_.identify;
            sc.shownPower = sc.power;
        }
    }

    const qreal dpr = devicePixelRatio();
    renderer_.setQuality({settings_.shadows, settings_.glare, settings_.lensFlare, settings_.eyeAdaptation, settings_.terrainDetail});
        renderer_.render(in, int(width() * dpr), int(height() * dpr), defaultFramebufferObject(), settings_.renderHeight, settings_.msaa);
    if (hud_ || menu_.isOpen() || console_.isOpen() || bindCapture_.active() || resupplyDialog_.active()) {
        QPainter p(this);
        p.scale(uiScale(), uiScale());
        hc.screenRects.clear();   // the cockpit screens just drawn, in HUD pixels: the HUD keeps its labels off them
        for (const QRectF& r : renderer_.screenRects())
            hc.screenRects.push_back(QRectF(QPointF((r.left() + 1) / 2 * hc.size.width(), (1 - r.bottom()) / 2 * hc.size.height()),
                                            QPointF((r.right() + 1) / 2 * hc.size.width(), (1 - r.top()) / 2 * hc.size.height())));
        if (hud_) surfaces_.drawHud(p, hc);
        resupplyDialog_.draw(p, uiSize(), world_.time, world_.fuel.active() || world_.boom.phase == sj::BoomState::Phase::Locked);
        menu_.draw(p, uiSize());
        console_.draw(p, uiSize(), clock_.elapsed() / 1000.0);
        bindCapture_.draw(p, uiSize());
    }
    {   // A changed field of view pops up over the view and fades over a second: the vertical angle (what the setting
        // means) and the horizontal one it gives at this window's shape, so players can quote what they actually see
        const double fov = cockpit_ ? fovCockpit_ : fovChase_, now = clock_.elapsed() / 1000.0;
        if (fovSeen_ >= 0 && fov != fovSeen_ && cockpit_ == fovSeenCockpit_ && opt_.screenshot.isEmpty()) fovPopAt_ = now;
        fovSeen_ = fov;
        fovSeenCockpit_ = cockpit_;
        const double t = now - fovPopAt_;
        if (t < 1.0) {
            const double aspect = double(width()) / std::max(1, height());
            const double h = 2 * std::atan(std::tan(fov * kDeg / 2) * aspect) / kDeg;
            const QString text = QString("FOV %1° vertical · %2° horizontal").arg(fov, 0, 'f', 0).arg(h, 0, 'f', 0);
            QPainter p(this);
            p.scale(uiScale(), uiScale());
            const QSizeF ui = uiSize();
            QFont f("monospace");
            f.setStyleHint(QFont::Monospace);
            f.setPixelSize(30);
            f.setBold(true);
            p.setFont(f);
            const double a = 1 - t * t;   // eased: readable for most of the second
            const QRectF box(ui.width() / 2 - 330, ui.height() * 0.90 - 28, 660, 56);   // 10% up from the bottom, clear of the aim
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(6, 13, 18, int(190 * a)));
            p.drawRoundedRect(box, 6, 6);
            p.setPen(QColor(95, 216, 255, int(255 * a)));
            p.drawText(box, Qt::AlignCenter, text);
        }
    }
    savePendingShot();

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
    nextFrame();
}

// The next frame, at once. SJ_DEBUG_DRAW_HZ=<n> draws only n frames a second, as a desktop does with a hidden window, to
// check that the simulation and the network go on without frames (tickUnseen).
void GameWindow::nextFrame() {
    static const double hz = qEnvironmentVariableIsSet("SJ_DEBUG_DRAW_HZ") ? qEnvironmentVariable("SJ_DEBUG_DRAW_HZ").toDouble() : 0;
    if (hz > 0) QTimer::singleShot(int(1000 / hz), this, [this] { update(); });
    else update();
}

// Screenshot runs ignore the keyboard and mouse altogether, in case the window manager delivers some anyway
bool GameWindow::event(QEvent* e) {
    if (opt_.noInput) {
        switch (e->type()) {
        case QEvent::KeyPress: case QEvent::KeyRelease: case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick: case QEvent::MouseMove: case QEvent::Wheel: case QEvent::FocusOut:
            return true;
        default: break;
        }
    }
    return QOpenGLWindow::event(e);
}

void GameWindow::keyPressEvent(QKeyEvent* e) {
    const int k = e->key();
    if (bindCapture_.active()) {   // the press-to-bind prompt has the keyboard (Esc cancels it; ` is refused)
        if (!e->isAutoRepeat()) bindCapture_.keyPress(keyNameOf(e), modsOf(e->modifiers()));
        afterBindCapture();
        return;
    }
    // Fixed keys: backquote (console) and Escape (menu) can never be rebound, so nobody gets locked out.
    if (k == Qt::Key_QuoteLeft || k == Qt::Key_AsciiTilde) { if (!e->isAutoRepeat()) toggleConsole(); return; }
    if (console_.isOpen()) { console_.key(e); return; }   // typing repeats
    if (resupplyDialog_.active() && !menu_.isOpen()) {   // Enter, Esc, Tab and an amount being typed; the rest still fly the ship
        const QString name = keyNameOf(e);
        if ((!e->isAutoRepeat() || resupplyDialog_.editing()) && resupplyDialog_.keyPress(name)) {
            swallowRelease_.insert(name);
            afterResupplyDialog();
            return;
        }
    }
    if (e->isAutoRepeat()) return;
    if (menu_.isOpen()) {
        const bool used = menu_.key(k, e->modifiers() & Qt::ShiftModifier);
        if (!menu_.isOpen()) closeMenu();
        if (used || k == Qt::Key_Escape) return;
        // An overlay menu passes the other keys on: keep flying
    }
    if (k == Qt::Key_Escape) {
        if (resupplyDialog_.active()) { resupplyDialog_.close(); afterResupplyDialog(); return; }
        if (showNet_) showNet_ = false;
        else if (help_) help_ = false;
        else openMenu();
        return;
    }
    // Network panel: number keys join a listed game, L leaves.
    if (showNet_ && net_ && !hangar_) {
        if (k >= Qt::Key_1 && k <= Qt::Key_9) { cmd_.print(cmd_.execute(QString("net.join %1; ui.net 0").arg(k - Qt::Key_0))); return; }
        if (k == Qt::Key_L) { cmd_.print(cmd_.execute("net.leave")); return; }
    }
    // A number-pad key runs its KP_ bind; unbound, it acts as the plain key
    const int mods = modsOf(e->modifiers());
    if (const int kp = keypadCode(e); kp && cmd_.keyEvent(sj::cmd::keyName(kp), true, bindContext(), mods)) return;
    const QString name = sj::cmd::keyName(unshifted(k));
    if (!name.isEmpty()) cmd_.keyEvent(name, true, bindContext(), mods);
}

void GameWindow::keyReleaseEvent(QKeyEvent* e) {
    if (e->isAutoRepeat()) return;
    if (bindCapture_.active()) { bindCapture_.keyRelease(keyNameOf(e)); afterBindCapture(); return; }
    if (swallowRelease_.remove(keyNameOf(e))) return;
    const int k = e->key();
    if (const int kp = keypadCode(e); kp && cmd_.keyEvent(sj::cmd::keyName(kp), false, bindContext())) return;
    const QString name = sj::cmd::keyName(unshifted(k));
    if (!name.isEmpty()) cmd_.keyEvent(name, false, bindContext());
}

void GameWindow::mousePressEvent(QMouseEvent* e) {
    if (bindCapture_.active()) {
        bindCapture_.mousePress(e->position() / uiScale(), sj::cmd::mouseButtonName(int(e->button())), modsOf(e->modifiers()));
        afterBindCapture();
        return;
    }
    if (menu_.isOpen()) {
        menu_.mousePress(e->position() / uiScale(), int(e->button()));
        if (!menu_.isOpen()) closeMenu();
        return;
    }
    if (resupplyDialog_.active()) {   // the pointer is the dialog's while it's open
        resupplyDialog_.mousePress(e->position() / uiScale(), sj::cmd::mouseButtonName(int(e->button())));
        afterResupplyDialog();
        return;
    }
    if (hangar_) {
        orbiting_ = true;
        lastMouse_ = e->position();
        hangarLook_ = e->button() == Qt::RightButton;
        hangarPan_ = e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && (e->modifiers() & Qt::ShiftModifier));
        return;
    }
    if (e->button() == Qt::LeftButton && !captured_) { setCaptured(true); help_ = false; return; }
    if (e->button() == Qt::RightButton && !captured_) { orbiting_ = true; lastMouse_ = e->position(); return; }
    const QString b = sj::cmd::mouseButtonName(int(e->button()));
    if (!b.isEmpty()) cmd_.keyEvent(b, true, bindContext(), modsOf(e->modifiers()));   // captured: buttons are binds (fire, coilgun, target under the reticule)
}

void GameWindow::mouseReleaseEvent(QMouseEvent* e) {
    if (bindCapture_.active()) return;
    if (menu_.isOpen()) { menu_.mouseRelease(); return; }
    if (resupplyDialog_.active()) return;
    if (hangar_) { orbiting_ = false; return; }
    if (e->button() == Qt::RightButton) orbiting_ = false;
    const QString b = sj::cmd::mouseButtonName(int(e->button()));
    if (!b.isEmpty()) cmd_.keyEvent(b, false, bindContext());
}

void GameWindow::mouseMoveEvent(QMouseEvent* e) {
    if (menu_.isOpen()) { menu_.mouseMove(e->position() / uiScale()); return; }
    if (resupplyDialog_.active() && !captured_) { resupplyDialog_.mouseMove(e->position() / uiScale()); return; }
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
    const bool alt = cmd_.actionDown("freelook") || (e->modifiers() & Qt::AltModifier);
    const double scale = (cockpit_ ? fovCockpit_ : fovChase_) / 70.0 * settings_.mouseSens;   // finer aim when zoomed in
    if (settings_.invertY) d.setY(-d.y());
    if (hangar_ && !(e->buttons() & (Qt::LeftButton | Qt::RightButton | Qt::MiddleButton))) orbiting_ = false;   // a release we never saw
    if (!cockpit_ && (orbiting_ || (alt && captured_))) {
        hangarShot_ = hangarShotNext_ = -1;   // taking the camera ends a hangar shot where it stands
        if (hangar_ && hangarPan_) {   // slide the look point (and the eye with it) across the view
            const CameraState c = camera();
            const double k = 0.0015 * std::max(chaseDist_, 0.5);   // m per pixel
            const Vec3 move = c.q.rotate({1, 0, 0}) * (d.x() * k) + c.q.rotate({0, 1, 0}) * (d.y() * k);
            if (hangarMoveShip_) hangarShipOff_ -= world_.ship.q.conj().rotate(move);   // the ship follows the pointer
            else hangarFocus_ += hangarTurntable().conj().rotate(move);
            return;
        }
        const Vec3 eye = hangarEyeOffset(orbitYaw_, orbitPitch_);
        orbitYaw_ -= d.x() * 0.005;
        orbitPitch_ = std::clamp(orbitPitch_ + d.y() * 0.005, -1.55, 1.55);
        if (hangar_ && hangarLook_ && !hangarMoveShip_)   // turn the head: the eye stays put and the look point swings round it
            hangarFocus_ += hangarTurntable().conj().rotate(eye - hangarEyeOffset(orbitYaw_, orbitPitch_));
    } else if (captured_ && cockpit_ && alt) {
        turnHead(-d.x() * kMouseSens * scale, d.y() * kMouseSens * scale);
    } else if (captured_) {
        rotateAim(-d.x() * kMouseSens * scale, d.y() * kMouseSens * scale, 0);
    }
}

void GameWindow::criticalState(std::array<bool, kAlarms>& crit, std::array<double, kAlarms>& worse) const {
    const Ship& s = world_.ship;
    const double heat = s.heat / s.spec->heatMax, hull = world_.self.health / kShipHealth, o2 = s.o2 / kO2Reserve;
    const bool alive = world_.self.alive;
    crit = {alive && heat >= 0.9, alive && hull <= 0.3, alive && s.dose >= kDoseCritical, alive && o2 <= kO2Critical, alive && s.prop < 800};
    worse = {heat, -hull, s.dose, -o2, -s.prop / std::max(1.0, s.spec->propMax)};
}

QString GameWindow::silenceAlarms() {
    std::array<bool, kAlarms> crit;
    std::array<double, kAlarms> worse;
    criticalState(crit, worse);
    static const char* names[kAlarms] = {"heat", "hull", "radiation", "oxygen", "propellant"};
    QStringList quiet;
    for (int i = 0; i < kAlarms; ++i)
        if (crit[i]) { alarmSilenced_[i] = true; alarmSilencedAt_[i] = worse[i]; quiet << names[i]; }
    return quiet.isEmpty() ? QString("no alarms sounding") : "alarms silenced: " + quiet.join(", ") + " (they sound again if it gets worse)";
}

void GameWindow::wheelEvent(QWheelEvent* e) {
    if (bindCapture_.active()) {
        bindCapture_.wheel(e->angleDelta().x() / 120.0, e->angleDelta().y() / 120.0, modsOf(e->modifiers()));
        afterBindCapture();
        return;
    }
    const double steps = e->angleDelta().y() / 120.0;
    if (menu_.isOpen()) { menu_.wheel(steps); return; }
    if (resupplyDialog_.active() && resupplyDialog_.wheel(e->position() / uiScale(), steps)) return;
    // The wheels' notches are keys (MWHEELUP ... MWHEELRIGHT): a bound notch runs its bind. Fine-grained wheels and touchpads
    // send fractions of a notch, so they add up to whole ones. An unbound vertical wheel zooms, as it always has
    wheelAcc_ += QPointF(e->angleDelta().x(), e->angleDelta().y()) / 120.0;
    bool bound = false;
    auto notches = [&](double& acc, const char* plus, const char* minus) {
        while (std::fabs(acc) >= 1) {
            const QString k = acc > 0 ? plus : minus;
            acc -= acc > 0 ? 1 : -1;
            if (cmd_.keyEvent(k, true, bindContext(), modsOf(e->modifiers()))) { cmd_.keyEvent(k, false, bindContext()); bound = true; }
        }
    };
    double ax = wheelAcc_.x(), ay = wheelAcc_.y();
    notches(ay, "MWHEELUP", "MWHEELDOWN");
    const bool vBound = bound;
    notches(ax, "MWHEELLEFT", "MWHEELRIGHT");
    wheelAcc_ = QPointF(ax, ay);
    if (vBound || e->angleDelta().y() == 0) return;
    if (cockpit_ || (e->modifiers() & Qt::ControlModifier)) {
        double& f = cockpit_ ? fovCockpit_ : fovChase_;
        f = std::clamp(f - steps * 5, 20.0, 120.0);
    } else {
        hangarShot_ = hangarShotNext_ = -1;
        chaseDist_ = std::clamp(chaseDist_ * std::pow(0.88, steps), hangar_ ? 0.05 : 8.0, 400.0);
    }
}

void GameWindow::focusOutEvent(QFocusEvent*) {
    cmd_.releaseAllActions();   // nothing stays held while the window is in the background
    if (captured_) setCaptured(false);
    orbiting_ = false;
}

// ---------------- Hangar viewer ----------------

const asset::ShipModel* GameWindow::hangarShip() const {
    const auto ships = lib_.ships();
    if (ships.empty()) return nullptr;
    return ships[size_t(std::clamp(hangarIdx_, 0, int(ships.size()) - 1))];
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
    if (!d.shots.empty()) {
        const int n = int(d.shots.size());
        line(hangarShot_ >= 0 && hangarShot_ < n ? QString("Close-up: %1 (%2/%3)").arg(d.shots[size_t(hangarShot_)].name).arg(hangarShot_ + 1).arg(n)
                                                  : QString("Close-ups: %1  (PgDn or 1-%2)").arg(n).arg(std::min(n, 9)),
             text, 13, true);
    }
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
        if (y > panel.bottom() - 112) { line("…", dim, 12); break; }
        line(r.first.leftJustified(10, ' ') + r.second, text, 12, false, Qt::TextSingleLine);
    }
    f.setPixelSize(12); f.setBold(false); p.setFont(f); p.setPen(dim);
    p.drawText(QRect(x, panel.bottom() - 94, w, 90), Qt::TextWordWrap,
               QString("←/→ ship (%1/%2)   L skin   PgUp/PgDn close-ups   J joints %3   G joints to rest   Space spin   M moves: %4   WASD R/F move (Shift slow, Ctrl fast)   "
                       "%5   middle-drag pan   wheel zoom   P copy view   N note   V style   Home reset   Tab panel   Esc menu   ` console   "
                       "Keypad: 5 front  1 top  3 side  8/2 pitch  4/6 yaw  7/9 roll  +/- zoom  0 ortho  . backdrop")
                   .arg(hangarIdx_ + 1).arg(lib_.ships().size()).arg(hangarAnim_ ? "on" : "off").arg(hangarMoveShip_ ? "the ship" : "the camera")
                   .arg(hangarMoveShip_ ? "drag orbits the hangar's centre" : "drag orbit   right-drag look"));
}

// ---------------- Menu and settings ----------------

bool GameWindow::simFrozen() const {
    if (!menu_.isOpen() && !hangar_) return false;
    // Only pause when nobody else is in the game; a shared battle can't wait for us.
    return !net_ || (net_->role() == NetSession::Role::Host && net_->guestCount() == 0);
}

void GameWindow::openMenu() {
    if (menu_.isOpen()) return;
    setCaptured(false);
    cmd_.releaseAllActions();
    orbiting_ = false;
    help_ = false;
    // In a shared game the battle doesn't wait: the menu becomes a panel and the ship stays flyable.
    menu_.setOverlay(sharedGame() && !hangar_);
    menu_.open("main");
}

void GameWindow::closeMenu() {
    menu_.close();
    if (!hangar_ && world_.self.alive) setCaptured(true);
}

void GameWindow::enterHangar() {
    if (hangar_) return;
    cmd_.releaseAllActions();   // binds change context: nothing may stay held
    savedView_ = {chaseDist_, orbitYaw_, orbitPitch_, cockpit_};
    hangar_ = true;
    cockpit_ = false;
    orbitYaw_ = orbitPitch_ = 0;
    if (const auto* m = hangarShip()) chaseDist_ = m->radius * 2.4;
    qInfo("hangar: open");
}

void GameWindow::exitHangar() {
    if (!hangar_) return;
    cmd_.releaseAllActions();
    hangar_ = false;
    chaseDist_ = savedView_.chaseDist;
    orbitYaw_ = savedView_.orbitYaw;
    orbitPitch_ = savedView_.orbitPitch;
    cockpit_ = savedView_.cockpit;
    orbiting_ = false;
    qInfo("hangar: closed");
}

const sj::asset::ShipDef* GameWindow::flownDef() const {
    const sj::asset::ShipModel* m = lib_.ship(QString::fromStdString(world_.ship.spec->id));
    return m ? m->def : nullptr;
}

// Community ships (phase 5c): the host checks what guests bring and its player approves it; guests take packages only
// from their host. The packing, checking and caching are CommunityShips'; NetSession carries the bytes.
void GameWindow::wireCommunityShips() {
    community_->onInstalled = [this](const sj::ShipSpec* s, const sj::asset::Library* l, const sj::asset::ShipModel* m) {
        renderer_.addForeignShip(s, l, m);
        qInfo("ships: community hull %s (%s) installed", s->id.c_str(), s->name.c_str());
    };
    auto pack = [this](const QString& id, quint64 fp) -> QByteArray {   // one of our own hulls
        const sj::ShipSpec* s = sj::findShipSpec(id.toStdString(), fp);
        if (!s || s->foreign) return {};
        const QString key = id + "/" + QString::number(fp, 16);
        auto it = ownPackages_.find(key);
        if (it != ownPackages_.end()) return it->second;
        QByteArray out;
        QString why;
        if (!sj::asset::packShip(lib_, id, fp, out, why)) { qWarning("ships: can't pack %s: %s", qPrintable(id), qPrintable(why)); out.clear(); }
        return ownPackages_[key] = out;
    };
    net_->packageOf = pack;
    net_->wantPackage = [this](const QString& id, quint64 fp) {
        const CommunityShips::Entry* e = community_->find(id, fp);
        return !e || e->state != CommunityShips::State::Rejected;
    };
    net_->offered = [this](const QByteArray& pkg, const QString& from) -> QString {
        QString why;
        CommunityShips::Entry* e = community_->offer(pkg, from, settings_.shipApproval == "auto", why);
        if (!e) {
            qWarning("ships: %s's ship doesn't load: %s", qPrintable(from), qPrintable(why));
            net_->broadcastNotice(QString("%1's ship was refused: %2").arg(from, why));
            return "refused: " + why;
        }
        qInfo("ships: %s brought %s: %s", qPrintable(from), qPrintable(e->id), qPrintable(e->summary));
        if (e->state == CommunityShips::State::Rejected) {
            const QString r = e->problems.isEmpty() ? QString("rejected by the host") : "over budget: " + e->problems.join("; ");
            net_->broadcastNotice(QString("%1's %2 was refused, %3").arg(from, e->id, r));
            return "refused, " + r;
        }
        if (e->state == CommunityShips::State::Approved) {
            net_->hullApproved(e->id, e->fp);
            net_->broadcastNotice(QString("%1's %2 is approved").arg(from, QString::fromStdString(e->spec.name)));
            return "approved";
        }
        const QString ask = QString("%1 brought a ship: %2. net.approve %3 or net.reject %3").arg(from, e->summary).arg(e->n);
        console_.print(ask);
        toast(QString("%1 brought a ship (%2): net.approve %3 or net.reject %3 in the console").arg(from, e->id).arg(e->n), 10);
        return "waiting for the host to approve it";
    };
    net_->servePackage = [this, pack](const QString& id, quint64 fp) -> QByteArray {
        if (const CommunityShips::Entry* e = community_->find(id, fp)) return e->state == CommunityShips::State::Approved ? e->package : QByteArray();
        return pack(id, fp);
    };
    net_->fromCache = [this](const QString& id, quint64 fp) { return community_->fromCache(id, fp); };
    net_->install = [this](const QByteArray& pkg, QString& why) { return community_->install(pkg, why); };
}

void GameWindow::applySettings() {
    fovChase_ = settings_.fovChase;
    fovCockpit_ = settings_.fovCockpit;
    audio_.setMuted(settings_.muted);
    audio_.setVolumes(float(settings_.master), float(settings_.effects), float(settings_.voice));
    const auto sampleOf = [](const QString& v) { return v.size() == 2 && v[0] == 's' ? std::clamp(v[1].digitValue(), 0, Audio::kWeaponSamples) : 0; };
    audio_.setWeaponSounds(sampleOf(settings_.plasmaSound), sampleOf(settings_.coilSound));
    if (net_) net_->setPolicy(settings_.conformance == "ban" ? NetSession::Policy::Ban
                              : settings_.conformance == "remove" ? NetSession::Policy::Remove : NetSession::Policy::Notify);
    if (!isVisible()) return;   // start() applies the display mode
    if (opt_.window.isValid()) return;   // --window fixes the size: a console setting mustn't resize a screenshot run
    if (settings_.fullscreen) {
        if (visibility() != QWindow::FullScreen) showFullScreen();
    } else {
        if (visibility() == QWindow::FullScreen) showNormal();
        if (width() != settings_.windowW || height() != settings_.windowH) resize(settings_.windowW, settings_.windowH);
    }
}



bool GameWindow::warpSafe() const {
    for (const Drone& d : world_.drones) if (norm(d.ship.pos - world_.ship.pos) < 100e3) return false;
    for (const RemoteShip& r : world_.remotes) if (r.st.alive && r.id != world_.localId && norm(r.pos - world_.ship.pos) < 100e3) return false;
    return true;
}

QString GameWindow::startScenario(const QString& id) {
    scenario_ = sj::scenario::make(id.toStdString());
    if (!scenario_) return "error: no scenario " + id + " (scenario.list shows them)";
    autopilot_.disengage();
    sj::scenario::freshWorld(world_);
    std::string why;
    if (!scenario_->setup(world_, autopilot_, why)) {
        scenario_.reset();
        return "error: scenario " + id + " couldn't start: " + QString::fromStdString(why);
    }
    scenario_->startTime = world_.time;
    scenario_->startProp = world_.ship.prop;
    navTarget_ = autopilot_.target();
    world_.navBody = navTarget_;
    planAt_ = -1e9;
    podTarget_ = world_.ship.qPod;
    warp_ = 1000;
    lastApPhase_ = autopilot_.phase();
    statusLog_.clear();
    notice(QString("Scenario %1: %2").arg(id, scenario_->description()));
    qInfo("scenario %s: started. %s", qPrintable(id), scenario_->description());
    logAutopilot("engaged");
    toast(QString("Scenario %1").arg(id), 6);
    return QString("scenario %1 started: %2").arg(id, scenario_->description());
}

// After each frame's steps: is the running scenario over? Judge it, report, and start the next in the queue.
void GameWindow::checkScenario() {
    if (!scenario_) return;
    const bool timeUp = world_.time - scenario_->startTime >= scenario_->maxSeconds();
    if (!scenario_->finished(world_, autopilot_) && !timeUp) return;
    sj::scenario::Result r = scenario_->judge(world_, autopilot_);
    if (timeUp) { r.pass = false; r.summary = "ran out of time: " + r.summary; }
    const QString id = scenario_->id();
    ++scenarioRan_;
    if (!r.pass) ++scenarioFailed_;
    qInfo("scenario %s: %s — %s", qPrintable(id), r.pass ? "PASS" : "FAIL", r.summary.c_str());
    for (const std::string& l : r.lines) qInfo("scenario %s:   %s", qPrintable(id), l.c_str());
    notice(QString("Scenario %1: %2 — %3").arg(id, r.pass ? "PASS" : "FAIL", QString::fromStdString(r.summary)));
    toast(QString("Scenario %1: %2").arg(id, r.pass ? "PASS" : "FAIL"), 10);
    scenario_.reset();
    autopilot_.disengage();
    warp_ = 1;
    while (!scenarioQueue_.isEmpty()) {
        const QString next = scenarioQueue_.takeFirst();
        const QString m = startScenario(next);
        if (!m.startsWith("error")) return;
        qWarning("%s", qPrintable(m));
        ++scenarioRan_;
        ++scenarioFailed_;
    }
    qInfo("scenarios: %d run, %d failed", scenarioRan_, scenarioFailed_);
    notice(QString("Scenarios done: %1 run, %2 failed").arg(scenarioRan_).arg(scenarioFailed_));
    world_.dronesEnabled = opt_.drones;
    if (scenarioExit_) {
        const int rc = scenarioFailed_ ? 1 : 0;
        QTimer::singleShot(3000, this, [rc] { QCoreApplication::exit(rc); });   // a moment to read the verdict
    }
}

void GameWindow::logAutopilot(const char* what) {
    const World::OrbitInfo o = world_.orbitAbout(world_.ship.pos, world_.ship.vel);
    qInfo("autopilot %s: %s (target %s, %s); propellant %.0f kg; %s alt %.0f km; warp %dx", what,
          sj::nav::Autopilot::phaseName(autopilot_.phase()), autopilot_.target() >= 0 ? kBodyInfo[autopilot_.target()].name : "-",
          autopilot_.status().c_str(), world_.ship.prop, kBodyInfo[o.body].name, o.altitude / 1000, warp_);
}

const sj::nav::BurnPreview* GameWindow::currentPreview() const {
    const double now = clock_.elapsed() / 1000.0;
    const std::vector<sj::nav::Gate>& gs = currentGates();
    // Five times a second during a burn, so the new orbit can be watched taking shape; twice otherwise
    const bool burning = !gs.empty() && gs[0].burning;
    if (now - previewAt_ > (burning ? 0.2 : 0.5)) {
        preview_ = gs.empty() ? sj::nav::BurnPreview{} : sj::nav::previewBurn(world_, gs[0], navTarget_);
        previewAt_ = now;
    }
    return preview_.ok ? &preview_ : nullptr;
}

const std::vector<sj::nav::Gate>& GameWindow::currentGates() const {
    const sj::nav::Autopilot& g = guide();
    const double now = clock_.elapsed() / 1000.0;
    if (now - gatesAt_ > 0.25 || gatesFor_ != &g) {
        gates_ = g.active() ? g.gates(world_) : std::vector<sj::nav::Gate>{};
        gatesAt_ = now;
        gatesFor_ = &g;
    }
    return gates_;
}

Quat GameWindow::hangarTurntable() const { return world_.ship.q * hangarShipQ_ * Quat::fromAxisAngle({0, 1, 0}, hangarAngle_); }

// Pitches, yaws or rolls the showcase ship about its own axes (x left, y up, z forward): positive is nose up, nose right,
// and clockwise as the pilot sees it. The camera holds still, even when it looks at a point off the ship's centre.
void GameWindow::rotateHangarShip(int axis, double deg) {
    const Vec3 origin = world_.ship.pos + world_.ship.q.rotate(hangarShipOff_);
    const Vec3 focusW = origin + hangarTurntable().rotate(hangarFocus_);
    const Vec3 a = axis == 0 ? Vec3{-1, 0, 0} : axis == 1 ? Vec3{0, -1, 0} : Vec3{0, 0, 1};
    hangarShipQ_ = (hangarShipQ_ * Quat::fromAxisAngle({0, 1, 0}, hangarAngle_) * Quat::fromAxisAngle(a, deg * kDeg)).normalized();
    hangarAngle_ = 0;   // the turntable's turn is folded in
    if (!hangarMoveShip_) hangarFocus_ = hangarTurntable().conj().rotate(focusW - origin);
    hangarShot_ = hangarShotNext_ = -1;
}

// The preset views: the ship back at the centre, square to the hangar, seen from straight ahead, above, or its left side
void GameWindow::hangarPreset(const QString& which) {
    hangarShipQ_ = Quat{};
    hangarShipOff_ = Vec3{};
    hangarAnim_ = false;
    sj::asset::ShotCamera k;
    k.dist = hangarShip() ? hangarShip()->radius * 2.4 : 30;
    if (which == "top") { k.yaw = 180; k.pitch = 90; }
    else if (which == "left") { k.yaw = 90; k.pitch = 0; }   // nose to the right of the screen
    else { k.yaw = 0; k.pitch = 0; }
    hangarShot_ = hangarShotNext_ = -1;
    setHangarCamera(k);
}

Vec3 GameWindow::hangarEyeOffset(double yaw, double pitch) const {
    const Quat qc = world_.ship.q * Quat::fromAxisAngle({0, 1, 0}, yaw + 2.4) * Quat::fromAxisAngle({1, 0, 0}, pitch + 0.3);
    const Vec3 fwd = qc.rotate({0, 0, 1}), X = normalized(cross(qc.rotate({0, 1, 0}), fwd));
    Vec3 off = fwd * -chaseDist_;
    if (hud_) off += X * (0.16 * chaseDist_);   // keep the ship clear of the info panel on the left
    return off;
}

// Moves the hangar camera through the scene while the fly keys are held: the look point and the eye move together, along the
// camera's own axes, so W goes where the camera looks. Nothing stops it at the hull: looking from inside is allowed.
void GameWindow::flyHangar(double dt) {
    auto held = [&](const char* a) { return cmd_.actionDown(a) ? 1.0 : 0.0; };
    const double f = held("hangar.fly.forward") - held("hangar.fly.back"), r = held("hangar.fly.right") - held("hangar.fly.left"),
                 u = held("hangar.fly.up") - held("hangar.fly.down");
    if (f == 0 && r == 0 && u == 0) return;
    const double speed = cmd_.actionDown("hangar.fly.slow") ? 0.3 : cmd_.actionDown("hangar.fly.fast") ? 15.0 : 3.0;   // m/s
    const CameraState c = camera();
    const Vec3 move = (c.q.rotate({0, 0, 1}) * f + c.q.rotate({-1, 0, 0}) * r + c.q.rotate({0, 1, 0}) * u) * (speed * dt);
    if (hangarMoveShip_) hangarShipOff_ += world_.ship.q.conj().rotate(move);   // W pushes the ship away along the view
    else hangarFocus_ += hangarTurntable().conj().rotate(move);
    hangarShot_ = hangarShotNext_ = -1;   // taking the camera ends a shot where it stands
}

// Everything needed to see or rebuild the hangar view, as one line of JSON: the ship, where the camera is and looks, how
// the ship has been moved and turned, the joints, and a command line that puts the camera back.
QString GameWindow::hangarNote(const QString& text) const {
    const auto* m = hangarShip();
    QJsonObject o;
    o["note"] = text;
    o["time"] = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    o["ship"] = m ? m->def->id : QString();
    if (m && !m->skins.empty()) o["skin"] = m->skins[size_t(std::clamp(hangarSkin_, 0, int(m->skins.size()) - 1))].id;
    auto arr = [](Vec3 v) { return QJsonArray{std::round(v.x * 1000) / 1000, std::round(v.y * 1000) / 1000, std::round(v.z * 1000) / 1000}; };
    const double yaw = std::fmod((kPi - orbitYaw_ - 2.4) / kDeg + 720.0, 360.0), pitch = (orbitPitch_ + 0.3) / kDeg;
    const CameraState c = camera();
    const Vec3 origin = world_.ship.pos + world_.ship.q.rotate(hangarShipOff_);
    const Quat toShip = hangarTurntable().conj();
    QJsonObject cam;
    cam["yaw_deg"] = std::round(yaw * 10) / 10;
    cam["pitch_deg"] = std::round(pitch * 10) / 10;
    cam["dist_m"] = std::round(chaseDist_ * 1000) / 1000;
    cam["look_ship"] = arr(toShip.rotate((c.pos + c.q.rotate({0, 0, 1}) * chaseDist_) - origin));   // ship frame: x left, y up, z forward
    cam["eye_ship"] = arr(toShip.rotate(c.pos - origin));
    cam["forward_ship"] = arr(toShip.rotate(c.q.rotate({0, 0, 1})));
    cam["up_ship"] = arr(toShip.rotate(c.q.rotate({0, 1, 0})));
    cam["ortho"] = hangarOrtho_;
    o["camera"] = cam;
    QJsonObject sh;
    const Quat q = hangarShipQ_ * Quat::fromAxisAngle({0, 1, 0}, hangarAngle_);
    sh["offset_m"] = arr(hangarShipOff_);
    sh["turn_quat"] = QJsonArray{std::round(q.w * 1e4) / 1e4, std::round(q.x * 1e4) / 1e4, std::round(q.y * 1e4) / 1e4, std::round(q.z * 1e4) / 1e4};
    o["ship_pose"] = sh;
    if (m) {
        QJsonObject j;
        for (size_t i = 0; i < m->def->channels.size(); ++i)
            j[m->def->channels[i].name] = std::round((i < hangarChannels_.size() ? hangarChannels_[i] : m->def->channels[i].def) * 100) / 100;
        o["joints"] = j;
    }
    static const char* kStyles[] = {"shaded", "flat", "clay", "edges", "wireframe"};
    o["style"] = kStyles[std::clamp(hangarStyle_, 0, 4)];
    o["backdrop"] = hangarPlain_ ? "plain" : "sky";
    o["moves"] = hangarMoveShip_ ? "ship" : "camera";
    if (norm(hangarShipOff_) < 1e-6 && q.w > 0.99999 && !hangarMoveShip_) {   // the camera alone can be replayed
        const Vec3 f = hangarFocus_;
        o["replay"] = QString("hangar.open %1; hangar.camera %2 %3 %4 %5 %6 %7").arg(o["ship"].toString()).arg(yaw, 0, 'f', 1).arg(pitch, 0, 'f', 1)
                          .arg(chaseDist_, 0, 'f', 3).arg(f.x, 0, 'f', 3).arg(f.y, 0, 'f', 3).arg(f.z, 0, 'f', 3);
    }
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void GameWindow::setHangarCamera(const sj::asset::ShotCamera& k) {
    hangarSpin_ = false;
    hangarAngle_ = 0;
    // The hangar camera's orbit carries fixed offsets (2.4 rad of yaw and 0.3 of pitch: its opening three-quarter view)
    orbitYaw_ = kPi - k.yaw * kDeg - 2.4;
    orbitPitch_ = std::clamp(k.pitch, -90.0, 90.0) * kDeg - 0.3;
    chaseDist_ = std::clamp(k.dist, 0.05, 400.0);
    const QVector3D f = shotTarget(k);
    hangarFocus_ = Vec3{f.x(), f.y(), f.z()};
}

QVector3D GameWindow::shotTarget(const sj::asset::ShotCamera& k) const {
    const auto* m = hangarShip();
    if (!m) return k.look;
    if (k.eye) {
        const sj::ShipSpec* sp = sj::findShipSpec(m->def->id.toStdString());
        return sp ? QVector3D(float(sp->eye.x), float(sp->eye.y), float(sp->eye.z)) : QVector3D();
    }
    if (!k.node.isEmpty()) {   // the node's origin with every joint at rest
        std::vector<QMatrix4x4> g;
        m->pose(QMatrix4x4(), m->defaults(), g);
        for (const auto& n : m->nodes)
            if (n.id == k.node && size_t(n.group) < g.size()) return (g[size_t(n.group)] * n.inGroup).map(QVector3D());
    }
    return k.look;
}

QString GameWindow::startHangarShot(int index) {
    const auto* m = hangarShip();
    if (!m || m->def->shots.empty()) return QStringLiteral("error: this ship has no shots");
    const int n = int(m->def->shots.size());
    hangarShotNext_ = ((index % n) + n) % n;   // started by the frame loop once the current view has faded out
    hangarFadeOut_ = kShotFadeOut;
    hangarSpin_ = false;
    return QString();
}
