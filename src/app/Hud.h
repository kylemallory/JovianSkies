#pragma once
// Screen-space HUD drawn with QPainter over the 3D view, plus the cockpit's physical displays.
// Cockpit: a lean HUD for essentials; secondary readouts live on the three cockpit screens.
// Chase view: the same markers plus full on-screen panels (there are no cockpit screens to look at).

#include "core/Navigation.h"
#include "core/World.h"

#include <QMatrix4x4>
#include <QRectF>
#include <vector>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>

#include <functional>

class QPainter;

namespace sj::asset { struct ShipModel; }

struct HudContext {
    const sj::asset::ShipModel* shipModel = nullptr;   // the flown hull's assembled model: its ship map (components) for SHIP
    const sj::World* world = nullptr;
    QMatrix4x4 viewProj;      // ship pass, camera-relative metres
    sj::Vec3 camPos;
    QSize size;               // logical pixels
    bool cockpit = false;
    bool stripOn = false;         // a cockpit screen shows the status strip: notices go to its log, not over the canopy
    bool radarOnScreen = false;   // a cockpit screen shows the radar (radar.screen): radar.dock draws nothing
    double fov = 60;
    double chaseDist = 26;
    sj::RefFrame ref = sj::RefFrame::Target;
    bool help = false;
    bool captured = false;
    bool paused = false;
    bool matching = false;    // B held: match velocity assist
    // Close-quarters aids (design note "Refuelling 2b"): the dampeners' switch and whether they're holding us now, proximity
    // shaping limiting the thrust, and the thrust limit lever (0..1)
    bool dampenOn = false, damping = false, shaped = false;
    double thrustLimit = 1;
    bool muted = false;
    bool audio = false;       // audio output available
    double fps = 0;
    QStringList toasts;       // short-lived notices (kills, joins, warnings)
    bool showScores = false, showNet = false;
    QString netStatus;        // e.g. "HOSTING — 2 guests"
    QStringList netGames;     // discovered games, numbered for joining
    QStringList netLog;       // damage-report integrity (host)
    double coilCooldown = 0;
    double ejectHold = 0;     // 0..1 while Backspace is held
    int navTarget = -1;       // body chosen for navigation (core/Bodies.h), or -1
    std::vector<std::pair<QString, QString>> nav;   // navigation panel rows (empty: hidden)
    double warp = 1;          // time warp running now
    int warpSet = 1;          // the rate chosen (time.warp)
    double warpAim = 1;       // what it's easing toward: the chosen rate, or less ahead of a burn
    bool navPhase = false;    // navigating with no hostiles near: the cockpit's navigation screen shows the trip
    sj::Vec3 cueDir;          // flight director: thrust this way now (zero: coast)
    double cueDv = 0;         // m/s to go on that burn
    bool hasIntercept = false;
    sj::Vec3 intercept;       // where the nav target will be at arrival (world frame, about Jupiter)
    double interceptIn = 0;   // s
    struct GateView {
        QString name; sj::Vec3 pos, vel, dir; double radius = 0, ignIn = 0, cutIn = 0, dv = 0; bool burning = false;
        QString behind;               // a body hiding it from here, or empty
    };
    std::vector<GateView> gates;   // the nav computer's planned burns, next first (times from now, s)
    // The next burn's before and after (null: no burn planned). Computed on demand, so only a shown surface pays for it.
    std::function<const sj::nav::BurnPreview*()> burnPreview;
    QString navInstruction;        // what to do now: COAST / BURN / AUTOPILOT ...
    double aimOffDeg = 0;          // angle from our aim to the gate
    bool gateReady = false;        // aim inside the inner ring and the drives lined up
    bool gateArmed = false;        // last 60 s before ignition, or burning: stay inside the ring
    double wallClock = 0;          // s, for flashing
    double markerLabels = 1;
    int readouts = 1, targetLabel = 1;   // hud.readouts, hud.target_label: 0 off, 1 lean, 2 full
    std::vector<QRectF> screenRects;   // the cockpit screens in view (logical px): HUD labels keep off them       // 0-1: opacity of the AIM and DRIVES captions (they teach the markers, then fade)
    bool navUnaffordable = false;  // the trip needs more delta-v than the tank holds
    QString statusNow;             // status console: what the ship is doing now (empty: the status line)
    QStringList statusLog;         // status console: recent notices, newest first
    struct Attacker { int id; double age; };   // who hit us recently (s ago)
    std::vector<Attacker> attackers;
};

// A display task: one instrument, drawn from the game state into whatever area it's given (a HUD surface or a cockpit
// screen; see Surfaces.h). It draws only from the context, so tasks could run on their own threads later.
struct DisplayTask {
    QString id, description;
    QSizeF design;        // layout size (logical px), scaled to fit; empty: a full-screen layer drawn in viewport coordinates
    bool panel = false;   // on the HUD, drawn over a translucent backdrop
    void (*draw)(QPainter& p, const QSizeF& area, const HudContext& c) = nullptr;
    bool bleed = false;   // on a cockpit screen, drawn to its edges (it draws its own frame): no bezel line or margin
};
const std::vector<DisplayTask>& displayTasks();
const DisplayTask* displayTask(const QString& id);
// Where the cockpit radar (radar.dock) goes, given the cockpit screens in view (logical px): the HUD keeps labels off it
QRectF radarDockRect(const QSizeF& area, const std::vector<QRectF>& screens);
QString refFrameName(sj::RefFrame f, const sj::World* w = nullptr);   // with a world: body names
QString fmtDist(double m);   // "850 m", "42.170 km", "185.764 Mm" (whole metres under 1 km, km under 1 Mm)
