#pragma once
// Displays and the surfaces they are drawn on.
//
// A display task (Hud.h) draws one instrument from a snapshot of the game state into whatever area it is given. A surface
// is where that area lives:
//   - a HUD surface: a rectangle on the viewport, drawn over the view. Surfaces stack in push order and may overlap.
//     Each view has its own stack (a layout): the cockpit's, and the chase view's.
//   - a screen: a physical display in the cockpit (a ShipDef "screens" entry), moving with the ship.
// Each surface shows one task. The ship's file sets the screens' tasks; the HUD stacks start from built-in defaults
// (a 3x3 grid plus full-screen layers). The player's own commands (surface.push / pop, display.assign) are kept and
// written to config.cfg, so they replay over the defaults.

#include "app/Hud.h"
#include "assets/Assembly.h"

#include <QImage>
#include <QString>
#include <QStringList>
#include <vector>

class QPainter;

// A surface's power: on runs its task; off shows a fixed "OFFLINE" card (no task); hidden shows nothing (a cockpit
// screen goes dark). Off and hidden surfaces cost nothing per frame.
enum class Power { On, Off, Hidden };
const char* powerName(Power p);
bool parsePower(const QString& s, Power& p);

struct HudSurface {
    QString id, task;
    double x = 0, y = 0, w = 1, h = 1;   // centre and size in viewport fractions: (0,0) the centre, y up; full screen is 1 x 1
    QString align = "c";                 // where a task smaller than the surface sits: tl t tr l c r bl b br
    double scale = 1;                    // most a task's design size is scaled up (it always shrinks to fit)
    double opacity = 1;                  // of the finished image: 0 invisible, 1 solid
    double brightness = 1;               // multiplies the finished image's colour
    Power power = Power::On;
    double margin = 12;                  // logical px kept clear inside the edges
};

struct ScreenSurface {
    sj::asset::ScreenDef def;
    QString task;
    double opacity = 1, brightness = 1;   // how the finished image is laid onto the screen's material (start from the ship's)
    Power power = Power::On;
    mutable bool shown = false;           // the off card is already on the screen (drawn once, not every refresh)
    mutable Power shownPower = Power::On;
};

class Surfaces {
public:
    // Defaults: the built-in HUD layouts and this ship's screens (null: none). Drops the player's overrides.
    void reset(const sj::asset::ShipDef* ship);
    // Only the cockpit screens, from another ship (the flown hull changed); the HUD layouts and the player's overrides stay.
    void setScreens(const sj::asset::ShipDef* ship);
    // The player's overrides, as commands that replay them (appended to config.cfg).
    QString overrideText() const;
    void setRecording(bool on) { recording_ = on; }

    // Console commands. Each returns "" or a message; "error: ..." on failure.
    QString push(const QStringList& args);     // <id> <x,y> <w,h> [task=..] [align=..] [scale=..] [opacity=..] [margin=..] [layout=cockpit|chase]
    QString pop(const QStringList& args);      // <id> [layout=..]
    QString assign(const QStringList& args);   // <task|none> <surface> [surface...] [layout=..]
    QString set(const QStringList& args);      // <surface> [opacity=..] [brightness=..] [layout=..]
    QString power(const QStringList& args);    // <surface>... on|off|hidden|toggle [layout=..]
    QString list(bool cockpit) const;
    QString tasks() const;
    bool identify = false;                     // test pattern and name on every surface

    void drawHud(QPainter& p, const HudContext& c) const;   // c.size: the viewport (logical px)
    std::vector<ScreenSurface>& screens() { return screens_; }
    const std::vector<ScreenSurface>& screens() const { return screens_; }
    std::vector<HudSurface>& chaseHud() { return chase_; }   // the chase view's HUD layout (for a passing swap, never saved)
    QImage drawScreen(const ScreenSurface& s, const HudContext& c) const;

private:
    std::vector<HudSurface>& layout(const QString& name, bool cockpitDefault);
    std::vector<HudSurface> cockpit_, chase_;
    std::vector<ScreenSurface> screens_;
    QStringList overrides_;
    bool recording_ = true;
    mutable bool cockpitView_ = true;   // the view the last drawHud was for: the default layout for commands
};

// Multiplies an image's colour (premultiplied ARGB32), clamped so it stays valid.
void applyBrightness(QImage& img, double brightness);

// Draws a task into an area: scaled from its design size to fit, aligned, with a backdrop if it is a panel on the HUD.
void drawTaskIn(QPainter& p, const DisplayTask& t, const QRectF& area, const HudContext& c, const QString& align, double maxScale,
                bool hudBackdrop);
// stack: how many labels share this one's centre (it steps down past them); grid: draw the cross and grid (not for a repeat rectangle)
void drawTestPattern(QPainter& p, const QRectF& r, const QString& id, const QString& task, bool screen, int stack = 0, bool grid = true);
