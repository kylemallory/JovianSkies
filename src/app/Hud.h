#pragma once
// Screen-space HUD drawn with QPainter over the 3D view, plus the cockpit's physical displays.
// Cockpit: a lean HUD for essentials; secondary readouts live on the three cockpit screens.
// Chase view: the same markers plus full on-screen panels (there are no cockpit screens to look at).

#include "core/World.h"

#include <QMatrix4x4>
#include <QSize>
#include <QString>
#include <QStringList>

class QPainter;

struct HudContext {
    const sj::World* world = nullptr;
    QMatrix4x4 viewProj;      // ship pass, camera-relative metres
    sj::Vec3 camPos;
    QSize size;               // logical pixels
    bool cockpit = false;
    double fov = 60;
    double chaseDist = 26;
    sj::RefFrame ref = sj::RefFrame::Target;
    bool help = false;
    bool captured = false;
    bool paused = false;
    bool matching = false;    // B held: match velocity assist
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
    int warp = 1;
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
    QString navInstruction;        // what to do now: COAST / BURN / AUTOPILOT ...
    double aimOffDeg = 0;          // angle from our aim to the gate
    bool gateReady = false;        // aim inside the inner ring and the drives lined up
    bool gateArmed = false;        // last 60 s before ignition, or burning: stay inside the ring
    double wallClock = 0;          // s, for flashing
    bool navUnaffordable = false;  // the trip needs more delta-v than the tank holds
    struct Attacker { int id; double age; };   // who hit us recently (s ago)
    std::vector<Attacker> attackers;
};

void drawHud(QPainter& p, const HudContext& c);
// Cockpit display contents: 0 = SYSTEMS (left), 1 = SHIP vs AIM (centre), 2 = NAVIGATION (right).
void drawScreen(QPainter& p, int which, const QSize& size, const HudContext& c);
QString refFrameName(sj::RefFrame f, const sj::World* w = nullptr);   // with a world: body names
QString fmtDist(double m);   // "850 m", "42.170 km", "185.764 Mm" (whole metres under 1 km, km under 1 Mm)
