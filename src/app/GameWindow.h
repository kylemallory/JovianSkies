#pragma once

#include <array>
// Main window: input, camera modes, fixed-step simulation loop, networking, rendering, HUD,
// sound and cockpit alerts.

#include "app/Audio.h"
#include "app/Console.h"
#include "app/Hud.h"
#include "app/Surfaces.h"
#include "app/BindCapture.h"
#include "app/ResupplyDialog.h"
#include "app/Menu.h"
#include "app/CommunityShips.h"
#include "app/Net.h"
#include "app/Renderer.h"
#include "app/Settings.h"
#include "assets/Assembly.h"
#include "bus/Bus.h"
#include "core/Bodies.h"
#include "core/Navigation.h"
#include "core/Scenarios.h"
#include "core/World.h"

#include <QElapsedTimer>
#include <QOpenGLWindow>
#include <QSet>

#include <memory>

struct Options {
    QString screenshot;      // render N frames at a fixed 60 Hz, save, quit (for testing)
    bool noInput = false;    // take no keyboard or mouse (a copy driven by the ship bus, e.g. a wingman for testing)
    bool headless = false;   // no window, no GPU, no sound: a timer runs the game; commands come from the terminal and the bus
    bool server = false;     // a dedicated host: flies no ship of its own (headless for now)
    int port = 0;            // first UDP port to try (0: 47801)
    bool announce = true;    // advertise the game on the LAN
    int frames = 120;
    int view = 0;   // 0: the saved setting (cockpit by default), 1: --cockpit, 2: --chase
    QString hold;            // keys held from the start, e.g. "W" (testing)
    bool help = false;
    double headYawDeg = 0;   // initial head turn (testing the Alt free-look; kept across spawns)
    double headPitchDeg = 0;   // initial head tilt, positive down
    double orbitYawDeg = 0;  // initial chase-camera orbit (testing)
    double targetRange = 3000;  // first target distance, m (testing)
    QString name;            // pilot name
    QString connect;         // host[:port] to join directly (e.g. over a VPN)
    bool network = true;
    bool autoJoin = true;
    int faction = -1;        // 0 Io, 1 Europa, 2 Ganymede, 3 Callisto; -1 = the saved one
    bool drones = true;
    bool passiveDrones = false;  // testing: drones do not fight
    QString assets;          // load ship assets from this directory instead of the embedded copy
    QStringList overlays;    // local asset folders laid over them (Library::load)
    bool hangar = false;     // hangar viewer instead of the game
    QString ship;            // hangar: ship id to show first
    int skin = 0;            // hangar: skin index to show first
    QString menu;            // testing: open the menu at this page ("main", "settings", "settings:2")
    int renderHeight = -1;   // testing: override the render resolution (-1 = use settings)
    int msaa = -1;           // testing: override anti-aliasing samples
    QString aim;             // testing: aim at "sun" or "jupiter" at start
    QString cmd;             // commands to run at startup (after config.cfg and autoexec.cfg)
    QString bus;             // ship bus socket path; empty = default; "off" = no bus
    bool hud = true;         // testing / screenshots: false hides the HUD
    QSize window;            // testing / screenshots: window size (else settings or 1600x900)
    double orbitPitchDeg = 0;
    double epochHours = 0;   // testing: start this many hours after the game epoch (lighting)
};

class QPainter;

class GameWindow : public QOpenGLWindow {
    Q_OBJECT
public:
    explicit GameWindow(const Options& opt);
    ~GameWindow() override;
    void start();   // show the window as the settings say (windowed size or fullscreen)
    void startHeadless();   // run without ever showing the window

protected:
    void initializeGL() override;
    void paintGL() override;
    void simulate(double now, double dt);   // one frame of the game, not drawn (paintGL, or the headless timer)
    void tickUnseen();
    void nextFrame();                       // ask for the next frame (SJ_DEBUG_DRAW_HZ slows it)
    long unseenSteps_ = 0;                  // steps taken without a frame (the window hidden): logged when it starts and ends                      // a step with nothing drawn: headless, or a window the desktop has stopped drawing
    void readConsoleLine();                 // headless: a command typed into the terminal
    void resizeGL(int w, int h) override;
    bool event(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;

private:
    void aimAt(const sj::Vec3& dir);
    void rotateAim(double yaw, double pitch, double roll);
    void turnHead(double dyaw, double dpitch);
    void endFreeLook();
    sj::Quat headQuat() const;
    void setCaptured(bool on);
    sj::Controls buildControls(double dt);
    CameraState camera() const;
    void buildOverlays(RenderInput& in, double dt);
    void updateAudio(double dt);
    void updateHeadMotion(double dt);
    void updateFocus();
    void lockTarget(int id);
    void updateResupplyScreen();   // the resupply display on ui.resupply_screen while resupplying, the screen's own task after
    QString resupplyScreen_ = "cockpit.right", resupplySaved_, resupplyOn_;
    void processEvents();
    void updateAlerts(double dt);
    void toast(const QString& text, double seconds = 4.0);
    void say(VoiceLine line, bool urgent = false, const QString& text = {});
    HudContext hudContext(const CameraState& cam) const;
    // The HUD, menus and console are laid out for 1080 lines and scaled up with the window (2x at 4K), times ui.hud_scale
    double uiScale() const { return std::max(1.0, height() / 1080.0) * settings_.hudScale; }
    QSize uiSize() const { const double s = uiScale(); return QSize(int(width() / s), int(height() / s)); }
    // Commands, console, menu and settings (GameCommands.cpp)
    void registerCommands();
    void loadConfig();
    QString configDir() const;
    void toggleConsole();
    void savePendingShot();
    // Ship bus (GameBus.cpp)
    void setupBus();
    void startBus();
    void busEvent(const QJsonObject& e);
    bool sharedGame() const;   // another human is in the game
    bool warpSafe() const;     // no hostile ship within 100 km
    static double defaultOrbitAlt(int body) { return body == sj::kJupiter ? 100000e3 : 300e3; }   // m, for the autopilot and director
    void logAutopilot(const char* what);
    bool hangarAllowed() const { return hangar_ || !sharedGame() || !world_.self.alive; }
    QString bindContext() const { return hangar_ ? QStringLiteral("hangar") : QString(); }
    Menu::Page buildMenu(const QString& id);
    void openMenu();
    void closeMenu();
    void applySettings();
    void saveSettings();
    bool simFrozen() const;   // menu or hangar open with nobody else in the game
    // Hangar viewer
    void enterHangar();
    void exitHangar();
    const sj::asset::ShipModel* hangarShip() const;
    void drawHangar(QPainter& p);

    Options opt_;
    sj::cmd::System cmd_;
    Console console_{cmd_};
    bool loadingConfig_ = false;
    bool wasAlive_ = true;           // last frame's alive state (respawn detection)
    QString pendingShot_;            // "screenshot" command: save the next frame here
    std::unique_ptr<sj::bus::Bus> bus_;
    QString busFlight_ = "solo";
    int busTcpPort_ = 0;
    Settings settings_;
    bool settingsWritable_ = true;   // false for --screenshot runs (deterministic, never saved)
    Menu menu_;
    BindCapture bindCapture_;      // press-to-bind (Keys tab, "bind <command>"): takes all input while open
    bool bindRecapture_ = false;   // the pointer was let go for its buttons: take it back when it closes
    // keysTab: a Keys-tab row, where a keyboard key replaces the action's other keyboard keys (the console's bind adds one)
    void startBindCapture(const QString& what, const QString& command, std::function<void(const QString&)> confirm, bool keysTab = false);
    void afterBindCapture();
    ResupplyDialog resupplyDialog_;   // ask, offer and answer with the mouse ("resupply" alone; an offer or ask arriving)
    bool dialogRecapture_ = false;    // the pointer was let go for it: take it back when it closes
    QSet<QString> swallowRelease_;    // keys whose press the dialog used: their release isn't a bind either
    void openResupplyDialog();        // compose: ask the partner for what we're short of
    void afterResupplyDialog();       // after any input to it: the pointer, given back when it closes
    sj::asset::Library lib_;
    Surfaces surfaces_;   // where each display task is drawn: HUD layouts and the ship's cockpit screens
    const sj::ShipSpec* screensFor_ = nullptr;   // the hull whose cockpit screens surfaces_ holds
    const sj::asset::ShipDef* flownDef() const;   // the flown hull's ship file (null if it has none)
    sj::World world_;
    Renderer renderer_;
    Audio audio_{!opt_.headless};
    std::unique_ptr<NetSession> net_;
    std::unique_ptr<CommunityShips> community_;   // community hulls passed through the host (phase 5c)
    std::map<QString, QByteArray> ownPackages_;   // host: our own local hulls, packed once for guests who ask
    void wireCommunityShips();
    sj::Quat podTarget_;
    bool captured_ = false, cockpit_ = false, help_ = true, hud_ = true, paused_ = false;
    bool markerLabels_ = false;   // ui.marker_labels: keep the AIM / DRIVES captions
    int hudReadouts_ = 1, hudTargetLabel_ = 1;   // hud.readouts, hud.target_label: 0 off, 1 lean, 2 full
    bool radDeploy_ = true, orbiting_ = false, showNet_ = false, showScores_ = false;
    double fovCockpit_ = 80, fovChase_ = 60, chaseDist_ = 26, orbitYaw_ = 0, orbitPitch_ = 0;
    double fovSeen_ = -1, fovPopAt_ = -100;   // the FOV popup: the value last drawn with, and when it last changed (wall clock, s)
    bool fovSeenCockpit_ = true;
    double exhaustKms_ = 50, convergeRange_ = 1500;
    // Close-quarters aids (design note "Refuelling 2b"): switches, the thrust limit lever (0.05..1), how long the current
    // thrust input has been held (a tap or a hold), and what the aids did last frame (for the HUD)
    bool dampeners_ = false, proximityAssist_ = true;
    double thrustLimit_ = 1, inputHeld_ = 0;
    sj::Vec3 lastInput_;
    int dampTarget_ = sj::kNoTarget; // what the dampeners hold to (sj::kNoTarget: none yet); they let go if it goes
    bool assistDamping_ = false, assistShaped_ = false;
    int coilTrigger_ = 0;
    QPointF wheelAcc_;           // wheel notches not yet whole (fine-grained wheels, touchpads), x the second wheel
    bool focusLocked_ = false;   // the pilot picked a target (target.*): keep it until it dies or is released
    bool gimbalLocked_ = false;  // Z: pod held forward, the whole ship points at the aim
    double ejectHold_ = 0;       // seconds Backspace has been held
    bool ejectFired_ = false;    // the hold ejected (its release is not a tap)
    double trauma_ = 0;          // damage shake, 0..1 (decays)
    // Head free-look (Alt) and head motion under acceleration
    double headYaw_ = 0, headPitch_ = 0;
    double startHeadYaw_ = 0, startHeadPitch_ = 0;   // from the command line; a spawn returns the head here
    bool headReturning_ = false;
    sj::Quat headReturn_;
    sj::Vec3 headOff_, headOffVel_, headTilt_, headTiltVel_, prevPodRate_;
    sj::RefFrame ref_ = sj::RefFrame::Target;
    QPointF lastMouse_;
    QElapsedTimer clock_;
    double lastT_ = 0, accum_ = 0, fps_ = 60, screenTimer_ = 0, frameDt_ = 1.0 / 60;
    int frame_ = 0;
    // Event / alert bookkeeping
    int seenShots_ = 0, seenSlugs_ = 0, seenNearMisses_ = 0, seenSpawns_ = -1, seenCoilDry_ = 0;
    int seenFuelEvents_ = 0;
    int seenBoomCaptures_ = 0, seenFuelDone_ = 0;            // fuel links made (World::fuelEvents)
    bool fuelWasLinked_ = false;        // our fuel link was up last frame: its end is called out once
    unsigned seenEvent_ = 0;
    double lastHealth_ = sj::kShipHealth, hullDamageCooldown_ = 0, incomingCooldown_ = 0;
    bool heatWarned_ = false, heatCritWarned_ = false, propLowWarned_ = false, propCritWarned_ = false;
    bool hullCritWarned_ = false, altitudeWarned_ = false, dryLogged_ = false, atmoWarned_ = false;
    // The critical alarm: heat, hull, dose, oxygen and propellant, at the SYSTEMS gauges' critical lines. Each quantity's
    // "worse" is a number that rises as it gets worse; a silenced quantity sounds again once it is 2% (dose: 0.1 Sv) worse
    static constexpr int kAlarms = 5;
    void criticalState(std::array<bool, kAlarms>& crit, std::array<double, kAlarms>& worse) const;
    QString silenceAlarms();
    std::array<bool, kAlarms> alarmSilenced_{};
    std::array<double, kAlarms> alarmSilencedAt_{};
    double alarmTimer_ = 1.0;
    bool fuelDoneThisLink_ = false;   // "resupply complete" said and logged for this link
    bool resupplyHudOn_ = false;      // the resupply display is on the chase HUD (hud.mr), over resupplyHudSaved_
    QString resupplyHudSaved_;
    double couplingAlarmTimer_ = 0;   // s to the next burst while their coupling is too close (behind ours)
    bool couplingTooCloseLogged_ = false;
    int acquiredId_ = -999, seenLevelUps_ = 0, seenWaveUps_ = 0, seenFriendlyHits_ = 0;
    std::map<int, double> hitBy_;   // attacker id -> game time of its last hit on us
    double friendlyCooldown_ = 0;
    double onTargetTime_ = 0, offTargetTime_ = 0;
    std::map<int, bool> detected_;
    void notice(const QString& text);
    QString statusNowText(const sj::nav::Gate& g) const;   // the status console's top line: what the ship is doing, in full   // the status console's log (toasts and autopilot events), stamped with game time
    QStringList statusLog_;             // newest first
    std::string lastApStatus_;
    struct Toast { QString text; double until; };
    std::vector<Toast> toasts_;
    std::vector<std::string> integrity_;
    std::vector<sj::Vec3> dust_;
    sj::Vec3 dustShift_;
    // Hangar viewer
    bool hangar_ = false, hangarAnim_ = false, hangarSpin_ = false;   // still by default: inspecting wants a ship that holds still
    bool hangarLook_ = false, hangarPan_ = false;   // the drag under way: look round in place (right button), pan (middle, or Shift+left)
    double hangarAnimT_ = 0;
    bool hangarMoveShip_ = false;   // the move keys move the ship, and drags orbit the hangar's centre (hangar.move)
    sj::Vec3 hangarShipOff_;        // the ship moved from the hangar's centre, in the hangar's frame (m)
    sj::Quat hangarShipQ_;          // the ship turned in the hangar (number pad), in the hangar's frame
    bool hangarOrtho_ = false, hangarPlain_ = false;
    int hangarStyle_ = 0;   // drawing style: 0 shaded, 1 flat, 2 clay, 3 clay with edges, 4 wireframe (hangar.style)
    QString hangarNote(const QString& text) const;   // the hangar's state as one JSON line (hangar.note)   // orthographic view; an off-white backdrop instead of the sky   // s of joint sweep played: it pauses where it is when the sweep is turned off
    int hangarIdx_ = 0, hangarSkin_ = 0;
    double hangarAngle_ = 0;
    sj::Vec3 hangarFocus_;   // what the hangar camera orbits, in the ship's frame (m; set by hangar.camera)
    int hangarShot_ = -1;    // the hangar shot playing or held (index into the ship's shots), -1 = free orbit
    double hangarShotT_ = 0; // s into it
    int hangarShotNext_ = -1;   // a shot asked for, started once the view has faded out
    int hangarShotLast_ = -1;
    QString heldControls_;      // cockpit.hold_controls: "pitch roll yaw throttle", or empty for as commanded   // the last shot played: next/prev step on from it even after the camera was taken back
    double hangarFadeOut_ = 0;  // s of fade-out left before it starts
    static constexpr double kShotFadeOut = 0.25, kShotFadeIn = 0.4;   // s
    // Places the hangar camera: yaw/pitch in degrees (0 = dead ahead, 90 = from the right), distance in m, about a point in
    // the ship's frame (eye: the pilot's eye)
    sj::Quat hangarTurntable() const;   // the showcase ship's frame (the ship's attitude turned on the turntable)
    sj::Vec3 hangarEyeOffset(double yaw, double pitch) const;   // the hangar camera from its look point, world frame (m)
    void flyHangar(double dt);
    void rotateHangarShip(int axis, double deg);   // axis 0 pitch, 1 yaw, 2 roll (the view's axes)
    void hangarPreset(const QString& which);       // front, top or left
    void setHangarCamera(const sj::asset::ShotCamera& k);
    QString startHangarShot(int index);
    QVector3D shotTarget(const sj::asset::ShotCamera& k) const;   // the point a shot camera looks at, ship frame
    struct SavedView { double chaseDist, orbitYaw, orbitPitch; bool cockpit; } savedView_{};
    std::vector<double> hangarChannels_;
    // Navigation (4.3) and the solo autopilot
    int warp_ = 1;                 // time compression: 1, 10, 25 or 100
    sj::nav::Autopilot autopilot_;
    // Flight test scenarios (core/Scenarios.h), flown on screen
    std::unique_ptr<sj::scenario::Scenario> scenario_;
    QStringList scenarioQueue_;
    bool apWasActive_ = false;
    bool scenarioExit_ = false;   // quit when the queue is done (exit code 1 if any failed)
    int scenarioRan_ = 0, scenarioFailed_ = 0;
    QString startScenario(const QString& id);
    void checkScenario();
    sj::nav::Autopilot director_;  // the same guidance, advisory: cues for flying it by hand
    double offCourseSaid_ = -1e9;  // wall clock of the last "off course" call
    double warpAim_ = 1;           // what effWarp_ is easing toward: warp_, or less ahead of a burn
    double effWarp_ = 1;           // the warp actually running: 1x through turns and burns, ramping back to warp_
    const sj::nav::Autopilot& guide() const { return autopilot_.active() ? autopilot_ : director_; }
    const std::vector<sj::nav::Gate>& currentGates() const;   // the guide's gates, refreshed four times a second
    mutable std::vector<sj::nav::Gate> gates_;
    mutable double gatesAt_ = -1e9;
    mutable const void* gatesFor_ = nullptr;
    const sj::nav::BurnPreview* currentPreview() const;   // the next gate's burn preview, refreshed twice a second (null: none)
    mutable sj::nav::BurnPreview preview_;
    mutable double previewAt_ = -1e9;
    sj::nav::Autopilot::Phase lastApPhase_ = sj::nav::Autopilot::Phase::Off;
    int navTarget_ = -1;           // body the navigation display plans for
    mutable sj::nav::Transfer plan_;   // refreshed while building the HUD
    mutable double planAt_ = -1e9; // wall-clock time of the last plan
};
