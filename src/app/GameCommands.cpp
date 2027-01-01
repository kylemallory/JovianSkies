// GameWindow's console variables, commands, actions and default binds, plus the menus built on them.
// Everything a player can configure or do is reachable as a command (see src/cmd/Commands.h).

#include "app/GameWindow.h"

#include "core/FlightAssist.h"
#include "core/Bodies.h"
#include "core/Constants.h"

#include <QClipboard>
#include <QDir>
#include <QStandardPaths>
#include <cstdio>
#include <QGuiApplication>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTimer>
#include <QWheelEvent>
#include <QJsonObject>
#include <QRegularExpression>
#include <QScreen>

using namespace sj;
using sj::cmd::Option;
using sj::cmd::Type;

namespace {

const char* kDefaultBinds = R"(
bind W +thrust.forward; bind S +thrust.back; bind A +thrust.left; bind D +thrust.right; bind R +thrust.up; bind F +thrust.down
bind LEFT +aim.left; bind RIGHT +aim.right; bind UP +aim.up; bind DOWN +aim.down; bind Q +roll.left; bind E +roll.right
bind B +match; bind SPACE +fire; bind MOUSE1 +fire; bind C coilgun.fire; bind MOUSE2 coilgun.fire
bind ALT +freelook; bind BACKSPACE +eject; bind ENTER "resupply ack"
bind L "resupply toggle"; bind T target.next; bind MOUSE4 target.reticule; bind Z "toggle ship.gimbal_lock"; bind G "toggle ship.radiators"; bind V "cycle view.ref"
bind TAB "toggle view.cockpit"; bind F1 "toggle ui.help"; bind H "toggle ui.hud"; bind N "toggle ui.net"; bind K "toggle ui.scores"
bind P "toggle game.paused"; bind M "toggle audio.mute"; bind F2 "cycle player.faction"; bind F5 game.restart
bind F3 "display.cycle cockpit.left systems navigation"; bind F4 "display.cycle cockpit.right targeting navigation"
bind KP_7 "display.assign navigation cockpit.left"; bind KP_4 "display.assign targeting cockpit.left"; bind KP_1 "display.assign systems cockpit.left"
bind KP_8 "display.assign ship cockpit.center"; bind KP_5 "display.assign radar.screen cockpit.center"; bind KP_2 "display.assign armament cockpit.center"
bind KP_9 "display.assign navigation cockpit.right"; bind KP_6 "display.assign targeting cockpit.right"; bind KP_3 "display.assign armament cockpit.right"
bind . "cycle time.warp"; bind , "time.warp 1"; bind J "cycle nav.target"; bind U autopilot.toggle
bind HOME view.home; bind PGUP "inc ship.exhaust_kms 10"; bind PGDN "inc ship.exhaust_kms -10"
bind = "view.zoom -5"; bind + "view.zoom -5"; bind - "view.zoom 5"
bind X "toggle ship.dampeners"; bind MWHEELLEFT "inc ship.thrust_limit 5"; bind MWHEELRIGHT "inc ship.thrust_limit -5"
bind ] "inc ship.thrust_limit 10"; bind [ "inc ship.thrust_limit -10"
bind hangar:RIGHT hangar.next; bind hangar:] hangar.next; bind hangar:LEFT hangar.prev; bind hangar:[ hangar.prev
bind hangar:L hangar.skin.next; bind hangar:J "toggle hangar.animate"; bind hangar:SPACE "toggle hangar.spin"; bind hangar:G hangar.rest
bind hangar:W +hangar.fly.forward; bind hangar:S +hangar.fly.back; bind hangar:A +hangar.fly.left; bind hangar:D +hangar.fly.right
bind hangar:R +hangar.fly.up; bind hangar:F +hangar.fly.down; bind hangar:SHIFT +hangar.fly.slow; bind hangar:CTRL +hangar.fly.fast
bind hangar:KP_5 "hangar.view front"; bind hangar:KP_1 "hangar.view top"; bind hangar:KP_3 "hangar.view left"
bind hangar:KP_8 "hangar.rotate pitch 22.5"; bind hangar:KP_2 "hangar.rotate pitch -22.5"; bind hangar:KP_4 "hangar.rotate yaw -22.5"
bind hangar:KP_6 "hangar.rotate yaw 22.5"; bind hangar:KP_7 "hangar.rotate roll -22.5"; bind hangar:KP_9 "hangar.rotate roll 22.5"
bind hangar:KP_PLUS "hangar.zoom 1"; bind hangar:KP_MINUS "hangar.zoom -1"; bind hangar:KP_0 "toggle hangar.ortho"; bind hangar:KP_PERIOD "toggle hangar.plain"
bind hangar:V "cycle hangar.style"; bind hangar:N hangar.note
bind hangar:P hangar.camera.copy; bind hangar:M "toggle hangar.move"; bind hangar:TAB "toggle ui.hud"
bind hangar:HOME view.home; bind hangar:H "toggle ui.hud"; bind hangar:F1 "toggle ui.help"
bind hangar:PGDN "hangar.shot next"; bind hangar:PGUP "hangar.shot prev"; bind hangar:1 "hangar.shot 1"; bind hangar:2 "hangar.shot 2"; bind hangar:3 "hangar.shot 3"
bind hangar:4 "hangar.shot 4"; bind hangar:5 "hangar.shot 5"; bind hangar:6 "hangar.shot 6"; bind hangar:7 "hangar.shot 7"; bind hangar:8 "hangar.shot 8"; bind hangar:9 "hangar.shot 9"
)";

QString lc(const char* s) { return QString(s).toLower(); }

QString fmtHours(double s) {   // "3 h 20 min", "12 min"
    if (s < 0) s = 0;
    const int m = int(s / 60 + 0.5);
    return m >= 60 ? QString("%1 h %2 min").arg(m / 60).arg(m % 60) : QString("%1 min").arg(m);
}

} // namespace

QString GameWindow::configDir() const { return QFileInfo(Settings::path()).absolutePath(); }

void GameWindow::registerCommands() {
    auto changed = [this] { applySettings(); if (!loadingConfig_) saveSettings(); };
    auto nativeH = [this] { return int(height() * devicePixelRatio()); };
    auto& c = cmd_;
    const int A = sj::cmd::Archive;

    // ---------------- Video ----------------
    c.addChoice("video.preset", "Quality preset: render resolution, anti-aliasing, shadows, glare and lens flare together.",
                [] {
                    QVector<Option> o;
                    for (int p = 0; p < Settings::kPresets; ++p) o << Option{lc(Settings::presetName(p)), Settings::presetName(p)};
                    o << Option{"custom", "Custom"};
                    return o;
                },
                [this, nativeH] { const int p = settings_.preset(nativeH()); return p < 0 ? QString("custom") : lc(Settings::presetName(p)); },
                [this, nativeH, changed](const QString& v) {
                    for (int p = 0; p < Settings::kPresets; ++p) if (lc(Settings::presetName(p)) == v) settings_.applyPreset(p, nativeH());
                    changed();
                });
    c.addChoice("video.display", "Window, or borderless fullscreen at the desktop resolution.",
                [] { return QVector<Option>{{"window", "Window"}, {"fullscreen", "Fullscreen"}}; },
                [this] { return settings_.fullscreen ? QString("fullscreen") : QString("window"); },
                [this, changed](const QString& v) { settings_.fullscreen = v == "fullscreen"; changed(); }, A);
    {
        auto sizes = [this] {
            const QSize avail = screen() ? screen()->availableGeometry().size() : QSize(1920, 1080);
            QVector<Option> o;
            QSet<QString> seen;
            for (QSize s : {QSize(1280, 720), QSize(1366, 768), QSize(1600, 900), QSize(1920, 1080), QSize(2560, 1440), QSize(3840, 2160)})
                if (s.width() <= avail.width() && s.height() <= avail.height()) {
                    o << Option{QString("%1x%2").arg(s.width()).arg(s.height()), QString("%1 × %2").arg(s.width()).arg(s.height())};
                    seen.insert(o.back().value);
                }
            const QString cur = QString("%1x%2").arg(settings_.windowW).arg(settings_.windowH);
            if (!seen.contains(cur)) o << Option{cur, QString("%1 × %2").arg(settings_.windowW).arg(settings_.windowH)};
            return o;
        };
        auto& v = c.addChoice("video.window", "Window size, WxH (any size: video.window 1700x950). Ignored in fullscreen.", sizes,
                              [this] { return QString("%1x%2").arg(settings_.windowW).arg(settings_.windowH); },
                              [this, changed](const QString& v) {
                                  const QStringList wh = v.split('x');
                                  settings_.windowW = std::clamp(wh.value(0).toInt(), 640, 7680);
                                  settings_.windowH = std::clamp(wh.value(1).toInt(), 360, 4320);
                                  changed();
                              }, A);
        v.accept = [](const QString& t) { return QRegularExpression("^\\d{3,4}x\\d{3,4}$").match(t).hasMatch(); };
    }
    {
        auto heights = [this, nativeH] {
            const int w = int(width() * devicePixelRatio()), h = nativeH();
            QVector<Option> o;
            const QSize n = Renderer::renderSize(w, h, 0);
            o << Option{"native", QString("Native (%1 × %2)").arg(n.width()).arg(n.height())};
            QList<int> hs{2160, 1440, 1080, 900, 720, 540, 360};
            if (settings_.renderHeight > 0 && !hs.contains(settings_.renderHeight)) hs << settings_.renderHeight;
            for (int rh : hs)
                if (rh < h) { const QSize s = Renderer::renderSize(w, h, rh); o << Option{QString::number(rh), QString("%1p (%2 × %3)").arg(rh).arg(s.width()).arg(s.height())}; }
            return o;
        };
        auto& v = c.addChoice("video.render", "3D scene resolution as a height (the width follows the window). Lower is faster; the HUD stays sharp.",
                              heights, [this] { return settings_.renderHeight <= 0 ? QString("native") : QString::number(settings_.renderHeight); },
                              [this, changed](const QString& v) { settings_.renderHeight = v == "native" ? 0 : std::clamp(v.toInt(), 240, 4320); changed(); }, A);
        v.accept = [](const QString& t) { bool ok = false; const int n = t.toInt(&ok); return ok && n >= 240 && n <= 4320; };
    }
    c.addChoice("video.msaa", "Multisample anti-aliasing of the 3D scene.",
                [] { return QVector<Option>{{"0", "Off"}, {"2", "2×"}, {"4", "4×"}, {"8", "8×"}}; },
                [this] { return QString::number(settings_.msaa >= 8 ? 8 : settings_.msaa >= 4 ? 4 : settings_.msaa >= 2 ? 2 : 0); },
                [this, changed](const QString& v) { settings_.msaa = std::min(v.toInt(), std::max(0, renderer_.maxSamples())); changed(); }, A);
    c.addChoice("video.gpu", "Which graphics chip renders the game: auto prefers the discrete GPU (NVIDIA, AMD or Intel Arc) on hybrid laptops.",
                [] { return QVector<Option>{{"auto", "Automatic"}, {"discrete", "Discrete"}, {"integrated", "Integrated"}}; },
                [this] { return settings_.gpu; }, [this, changed](const QString& v) { settings_.gpu = v; changed(); }, A | sj::cmd::Restart);
    c.addBool("video.vsync", "Lock the frame rate to the display.", [this] { return settings_.vsync; },
              [this, changed](bool b) { settings_.vsync = b; changed(); }, A | sj::cmd::Restart);
    c.addNumber("video.fov_chase", "Chase view field of view, vertical. Also: + / - or Ctrl+wheel in flight.", Type::Float, 30, 110, 5,
                [this] { return fovChase_; }, [this, changed](double x) { fovChase_ = settings_.fovChase = x; changed(); }, A, "°");
    c.addNumber("video.fov_cockpit", "Cockpit field of view, vertical. Also: the mouse wheel in the cockpit.", Type::Float, 50, 120, 5,
                [this] { return fovCockpit_; }, [this, changed](double x) { fovCockpit_ = settings_.fovCockpit = x; changed(); }, A, "°");
    c.addChoice("video.shadows", "Sunlight shadows on ships, including the cockpit struts across the interior.",
                [] { return QVector<Option>{{"off", "Off"}, {"low", "Low"}, {"medium", "Medium"}, {"high", "High"}}; },
                [this] { const int s = settings_.shadows; return QString(s <= 0 ? "off" : s <= 1024 ? "low" : s <= 2048 ? "medium" : "high"); },
                [this, changed](const QString& v) { settings_.shadows = v == "off" ? 0 : v == "low" ? 1024 : v == "medium" ? 2048 : 4096; changed(); }, A);
    c.addBool("video.glare", "Bright light blooms over what is around it: the Sun, a sunlit limb.", [this] { return settings_.glare; },
              [this, changed](bool b) { settings_.glare = b; changed(); }, A);
    c.addBool("video.lens_flare", "Lens flare from the Sun.", [this] { return settings_.lensFlare; },
              [this, changed](bool b) { settings_.lensFlare = b; changed(); }, A);
    c.addChoice("video.terrain_detail", "How finely the ground of a moon is drawn up close. Higher costs more CPU and video memory.",
                [] { return QVector<Option>{{"off", "Off"}, {"low", "Low"}, {"medium", "Medium"}, {"high", "High"}}; },
                [this] { static const char* n[4] = {"off", "low", "medium", "high"}; return QString(n[std::clamp(settings_.terrainDetail, 0, 3)]); },
                [this, changed](const QString& v) { settings_.terrainDetail = v == "off" ? 0 : v == "low" ? 1 : v == "high" ? 3 : 2; changed(); }, A);
    c.addBool("video.eye_adaptation", "Your eyes adjust: bright views hide the stars, deep space brings the Milky Way out. Off: fixed exposure.",
              [this] { return settings_.eyeAdaptation; }, [this, changed](bool b) { settings_.eyeAdaptation = b; changed(); }, A);

    // ---------------- Audio ----------------
    c.addBool("audio.mute", "Silence everything. Also: M in flight.", [this] { return settings_.muted; },
              [this, changed](bool b) { settings_.muted = b; changed(); }, A);
    c.addNumber("audio.master", "Master volume.", Type::Float, 0, 1, 0.05, [this] { return settings_.master; },
                [this, changed](double x) { settings_.master = x; changed(); }, A, "%", 100);
    c.addNumber("audio.effects", "Drives, RCS, guns, hits.", Type::Float, 0, 1, 0.05, [this] { return settings_.effects; },
                [this, changed](double x) { settings_.effects = x; changed(); }, A, "%", 100);
    c.addNumber("audio.voice", "Cockpit callouts.", Type::Float, 0, 1, 0.05, [this] { return settings_.voice; },
                [this, changed](double x) { settings_.voice = x; changed(); }, A, "%", 100);
    const auto weaponSounds = [] {
        QVector<Option> o{Option{"synth", "Synthesised"}};
        for (int i = 1; i <= Audio::kWeaponSamples; ++i) o << Option{QString("s%1").arg(i), QString("Sample %1").arg(i)};
        return o;
    };
    c.addChoice("snd.plasma", "The plasma repeater's sound: a recorded sample (assets/sfx/weapons) or the synthesised one.", weaponSounds,
                [this] { return settings_.plasmaSound; }, [this, changed](const QString& v) { settings_.plasmaSound = v; changed(); }, A);
    c.addCommand("alarm.silence", "", "Silence the critical alarms sounding now. Each sounds again if its value gets worse, and a new one sounds "
                 "as usual. The gauges keep blinking. Not bound by default (bind <key> alarm.silence).",
                 [this](const QStringList&) { const QString r = silenceAlarms(); toast(r, 2.5); return r; });
    c.addCommand("snd.say", "<line>", "Play a voice callout with its chime (info, warning or critical), e.g. snd.say hull_critical. No argument lists them.",
                 [this](const QStringList& a) {
                     const QStringList names = Audio::lineNames();
                     if (a.isEmpty()) return names.join(' ');
                     const int i = names.indexOf(a[0]);
                     if (i < 0) return QString("error: no line \"%1\" (snd.say lists them)").arg(a[0]);
                     audio_.say(VoiceLine(i));
                     return QString();
                 });
    c.addChoice("snd.coilgun", "The coilgun's sound: a recorded sample (assets/sfx/weapons) or the synthesised one.", weaponSounds,
                [this] { return settings_.coilSound; }, [this, changed](const QString& v) { settings_.coilSound = v; changed(); }, A);

    // ---------------- Controls ----------------
    c.addNumber("controls.mouse_sensitivity", "How far the aim turns per mouse movement.", Type::Float, 0.25, 3.0, 0.05,
                [this] { return settings_.mouseSens; }, [this, changed](double x) { settings_.mouseSens = x; changed(); }, A, "×");
    c.addNumber("ui.hud_scale", "Size of the HUD, menus and console text, on top of the automatic sizing (it grows with the window: 2x on a 4K screen).",
                Type::Float, 0.5, 2.0, 0.1, [this] { return settings_.hudScale; }, [this, changed](double x) { settings_.hudScale = x; changed(); }, A, "×");
    c.addBool("controls.invert_y", "Mouse up looks down.", [this] { return settings_.invertY; },
              [this, changed](bool b) { settings_.invertY = b; changed(); }, A);

    // ---------------- Player ----------------
    c.addString("cockpit.hold_controls", "Hold the cockpit stick and throttle at \"pitch roll yaw throttle\" (-1..1, throttle 0..1), "
                "to check the hands at full deflection; empty: they move with what the flight computer commands.",
                [this] { return heldControls_; }, [this](const QString& v) { heldControls_ = v.trimmed(); });
    c.addString("ui.resupply_screen", "The cockpit screen that shows the resupply display while your boom is out (empty: none). "
                "It goes back to its own display after.", [this] { return resupplyScreen_; }, [this](const QString& v) { resupplyScreen_ = v.trimmed(); }, A);
    c.addString("player.name", "Your name, as other pilots see it.", [this] { return QString::fromStdString(world_.localName); },
                [this, changed](const QString& v) { world_.localName = v.trimmed().left(24).toStdString(); changed(); }, A | sj::cmd::Restart);
    c.addChoice("player.faction", "Your faction; same-faction pilots are allies (green).",
                [] { QVector<Option> o; for (int f = 0; f < kFactionCount; ++f) o << Option{lc(factionName(f)), factionName(f)}; return o; },
                [this] { return lc(factionName(world_.localFaction)); },
                [this, changed](const QString& v) {
                    for (int f = 0; f < kFactionCount; ++f) if (lc(factionName(f)) == v) world_.localFaction = f;
                    focusLocked_ = false;
                    if (!loadingConfig_) {
                        toast(QString("Faction: %1. Same-faction pilots are allies (green)").arg(factionName(world_.localFaction)), 3.0);
                        qInfo("faction %s", factionName(world_.localFaction));
                    }
                    changed();
                }, A);

    // The pilot's view, saved: this is a first-person game, so the cockpit is the default
    c.addBool("view.cockpit", "Cockpit view (off: chase view). Saved; the cockpit is the default.", [this] { return cockpit_; },
              [this](bool b) { cockpit_ = b; }, A);

    c.addBool("ui.marker_labels", "Keep the AIM and DRIVES labels beside the reticle. Off: they show for the first 15 s, then fade.",
              [this] { return markerLabels_; }, [this](bool b) { markerLabels_ = b; }, A);
    {
        const auto modes = [] { return QVector<Option>{{"off", "Off"}, {"lean", "Lean"}, {"full", "Full"}}; };
        const QStringList names{"off", "lean", "full"};
        c.addChoice("hud.readouts", "Cockpit numbers beside the reticle. Lean: speed and the coilgun, plus hull, propellant, heat and the drive "
                    "when they need attention (the strip and SYSTEMS show them all). Full: every line, always.",
                    modes, [this, names] { return names[hudReadouts_]; }, [this, names](const QString& v) { hudReadouts_ = std::max(0, int(names.indexOf(v))); }, A);
        c.addChoice("hud.target_label", "The words beside the target's box. Lean: name, range and closing speed. Full: also each weapon's lead time "
                    "and the target's hull.", modes, [this, names] { return names[hudTargetLabel_]; },
                    [this, names](const QString& v) { hudTargetLabel_ = std::max(0, int(names.indexOf(v))); }, A);
    }

    // ---------------- Interface, view, ship, game (not saved) ----------------
    c.addBool("ui.hud", "Show the HUD.", [this] { return hud_; }, [this](bool b) { hud_ = b; });
    c.addBool("ui.help", "Show the controls and HUD legend.", [this] { return help_; }, [this](bool b) { help_ = b; });
    c.addBool("ui.net", "Show the network panel (games on the LAN).", [this] { return showNet_; }, [this](bool b) { showNet_ = b; });
    c.addBool("ui.scores", "Show the scoreboard.", [this] { return showScores_; }, [this](bool b) { showScores_ = b; });
    c.addChoice("view.ref", "Velocity reference frame for the HUD markers, the dust and the match-velocity assist.",
                [this] {
                    QVector<Option> o{{"target", "Target"}, {"orbit", "Circular orbit"}, {"body", "Nearest body"}};
                    if (world_.navBody >= 0) o << Option{"nav", "Navigation target"};
                    return o;
                },
                [this] { return QString(ref_ == RefFrame::Target ? "target" : ref_ == RefFrame::CircularOrbit ? "orbit" : ref_ == RefFrame::NavBody ? "nav" : "body"); },
                [this](const QString& v) {
                    ref_ = v == "target" ? RefFrame::Target : v == "orbit" ? RefFrame::CircularOrbit : v == "nav" ? RefFrame::NavBody : RefFrame::IoCentered;
                    if (!loadingConfig_) toast("Velocity reference: " + refFrameName(ref_, &world_));
                });
    c.addBool("ship.radiators", "Droplet radiators deployed (stow them for combat).", [this] { return radDeploy_; }, [this](bool b) {
        if (b == radDeploy_) return;
        radDeploy_ = b;
        say(radDeploy_ ? VoiceLine::RadiatorsDeployed : VoiceLine::RadiatorsStowed);
    });
    c.addBool("ship.gimbal_lock", "Hold the pod forward: the whole ship points at the aim (coilgun runs).", [this] { return gimbalLocked_; },
              [this](bool b) {
                  if (b == gimbalLocked_) return;
                  gimbalLocked_ = b;
                  if (gimbalLocked_) endFreeLook();
                  toast(gimbalLocked_ ? "Gimbal locked forward: coilguns on your aim, the whole ship turns"
                                      : "Gimbal free: the pod aims, the body follows your thrust", 3.0);
                  qInfo("gimbal %s", gimbalLocked_ ? "locked forward" : "free");
              });
    c.addNumber("ship.exhaust_kms", "Drive exhaust velocity: low for thrust, high for economy.", Type::Float, 50, 300, 10,
                [this] { return exhaustKms_; }, [this](double x) { exhaustKms_ = x; }, 0, "km/s");
    c.addBool("ship.dampeners", "Relative dampeners: with a target locked, hold still against it when not thrusting; thrust moves you relative to it. "
              "They switch off if the target is lost or beyond 2.5 km, or you die.",
              [this] { return dampeners_; }, [this](bool b) {
                  if (b == dampeners_) return;
                  if (b) {   // not onto a target already too far, nor while dead
                      const bool has = world_.focusValid();
                      const double range = has ? norm(world_.focusPos() - world_.ship.bodyOrigin()) : 1e18;
                      if (const char* why = sj::dampenerCut(world_.self.alive, false, has, range)) {
                          toast(QString("Dampeners: ") + why, 2.5);
                          return;
                      }
                  }
                  dampeners_ = b;
                  dampTarget_ = b && world_.focusValid() ? world_.focusId : sj::kNoTarget;
                  toast(b ? (world_.focusValid() ? "Dampeners on: holding to " + QString::fromStdString(world_.remote(world_.focusId)->name)
                                                 : QString("Dampeners on: lock a target to hold to it"))
                          : QString("Dampeners off"), 2.5);
                  qInfo("dampeners %s", b ? "on" : "off");
              }).flags |= sj::cmd::Flight;
    c.addBool("ship.proximity_assist", "Near a locked target (500 m), taps on the thrusters are fine nudges and holds ramp up to a gentler cap.",
              [this] { return proximityAssist_; }, [this](bool b) { proximityAssist_ = b; }, sj::cmd::Archive).flags |= sj::cmd::Flight;
    c.addNumber("ship.thrust_limit", "Thrust limit for the main drive and the RCS translation.", Type::Float, 5, 100, 5,
                [this] { return thrustLimit_ * 100; }, [this](double x) { thrustLimit_ = std::clamp(x, 5.0, 100.0) / 100; }, 0, "%").flags |= sj::cmd::Flight;
    c.addBool("game.paused", "Pause the simulation (solo games).", [this] { return paused_; }, [this](bool b) { paused_ = b; });

    // ---------------- Hangar ----------------
    c.addChoice("hangar.ship", "The ship shown in the hangar.",
                [this] { QVector<Option> o; for (const auto* m : lib_.ships()) o << Option{m->def->id, m->def->name}; return o; },
                [this] { const auto* m = hangarShip(); return m ? m->def->id : QString(); },
                [this](const QString& v) {
                    const auto ships = lib_.ships();
                    for (size_t i = 0; i < ships.size(); ++i) if (ships[i]->def->id == v) hangarIdx_ = int(i);
                    hangarChannels_.clear();   // a new ship starts with its joints at rest
                    hangarSkin_ = 0;
                    if (const auto* m = hangarShip()) chaseDist_ = m->radius * 2.4;
                    hangarFocus_ = Vec3{};
                    hangarShot_ = hangarShotNext_ = hangarShotLast_ = -1;
                });
    c.addChoice("hangar.skin", "The hangar ship's skin.",
                [this] { QVector<Option> o; if (const auto* m = hangarShip()) for (const auto& s : m->skins) o << Option{s.id, s.name}; return o; },
                [this] { const auto* m = hangarShip(); return m && !m->skins.empty() ? m->skins[size_t(std::clamp(hangarSkin_, 0, int(m->skins.size()) - 1))].id : QString(); },
                [this](const QString& v) { if (const auto* m = hangarShip()) for (size_t i = 0; i < m->skins.size(); ++i) if (m->skins[i].id == v) hangarSkin_ = int(i); });
    c.addBool("hangar.animate", "Sweep every joint through its range.", [this] { return hangarAnim_; }, [this](bool b) { hangarAnim_ = b; });
    c.addBool("hangar.spin", "Turn the ship on its turntable.", [this] { return hangarSpin_; }, [this](bool b) { hangarSpin_ = b; });
    c.addCommand("hangar.camera", "<yaw> <pitch> <dist> [x y z | eye | node]",
                 "Place the hangar camera for a close look: yaw in degrees from dead ahead (90 = from the right, 180 = from "
                 "behind), pitch in degrees (positive = from above), distance in metres (0.3 up), looking at the point x y z in "
                 "the ship's frame (m; x left, y up, z forward; default its centre), the pilot's eye, or a node. Stops the turntable.",
                 [this](const QStringList& a) {
        if (a.size() < 3 || a.size() == 5) return QString("usage: hangar.camera <yaw> <pitch> <dist> [x y z | eye | node]");
        bool ok = true;
        auto num = [&](int i) { bool k = false; const double v = a[i].toDouble(&k); ok = ok && k; return v; };
        const double yaw = num(0), pitch = num(1), dist = num(2);
        Vec3 f = a.size() >= 6 ? Vec3{num(3), num(4), num(5)} : Vec3{};
        if (!ok) return QString("error: numbers expected");

        sj::asset::ShotCamera k;
        k.yaw = yaw; k.pitch = pitch; k.dist = dist;
        k.look = QVector3D(float(f.x), float(f.y), float(f.z));
        if (a.size() == 4) {   // eye (look into the cockpit) or a node id
            k.eye = a[3] == "eye";
            if (!k.eye) {
                const auto* m = hangarShip();
                bool found = false;
                if (m) for (const auto& n : m->nodes) found |= n.id == a[3];
                if (!found) return QString("error: no node \"%1\" (hangar.nodes lists them)").arg(a[3]);
                k.node = a[3];
            }
        }
        hangarShot_ = hangarShotNext_ = -1;
        setHangarCamera(k);
        return QString();
    });
    c.addCommand("hangar.shot", "<next|prev|n|id>",
                 "Play one of the hangar ship's close-up shots: next, prev, its number (from 1) or its id. With no argument, "
                 "replays the current one. Dragging or zooming the camera ends it.", [this](const QStringList& a) {
        const auto* m = hangarShip();
        if (!m || m->def->shots.empty()) return QString("error: this ship has no shots");
        const QString w = a.value(0);
        if (w.isEmpty()) return startHangarShot(std::max(hangarShot_ >= 0 ? hangarShot_ : hangarShotLast_, 0));
        // Repeated presses step on from the shot coming, else the one playing, else the last one played
        const int cur = hangarShotNext_ >= 0 ? hangarShotNext_ : hangarShot_ >= 0 ? hangarShot_ : hangarShotLast_;
        if (w == "next") return startHangarShot(cur + 1);
        if (w == "prev") return startHangarShot(cur < 0 ? -1 : cur - 1);
        bool num = false;
        const int n = w.toInt(&num);
        if (num) {
            if (n < 1 || n > int(m->def->shots.size())) return QString("error: shots are 1-%1").arg(m->def->shots.size());
            return startHangarShot(n - 1);
        }
        for (size_t i = 0; i < m->def->shots.size(); ++i) if (m->def->shots[i].id == w) return startHangarShot(int(i));
        return QString("error: no shot \"%1\"").arg(w);
    });
    c.addCommand("hangar.nodes", "", "List the hangar ship's nodes and where each sits at rest (ship frame, m), for shots.", [this](const QStringList&) {
        const auto* m = hangarShip();
        if (!m) return QString("no ship");
        std::vector<QMatrix4x4> g;
        m->pose(QMatrix4x4(), m->defaults(), g);
        QStringList l;
        for (const auto& n : m->nodes) {
            if (size_t(n.group) >= g.size()) continue;
            const QVector3D p = (g[size_t(n.group)] * n.inGroup).map(QVector3D());
            l << QString("%1  [%2, %3, %4]  %5").arg(n.id, -24).arg(p.x(), 0, 'f', 2).arg(p.y(), 0, 'f', 2).arg(p.z(), 0, 'f', 2).arg(n.part);
        }
        return l.join('\n');
    });
    c.addCommand("hangar.shots", "", "List the hangar ship's close-up shots.", [this](const QStringList&) {
        const auto* m = hangarShip();
        if (!m || m->def->shots.empty()) return QString("this ship has no shots");
        QStringList l;
        for (size_t i = 0; i < m->def->shots.size(); ++i)
            l << QString("%1  %2  %3%4").arg(i + 1).arg(m->def->shots[i].id, m->def->shots[i].name, int(i) == hangarShot_ ? "  (playing)" : "");
        return l.join('\n');
    });
    c.addBool("hangar.move", "The move keys move the ship (on) or the camera (off). Moving the ship, drags orbit the hangar's centre.",
              [this] { return hangarMoveShip_; }, [this](bool b) { hangarMoveShip_ = b; });
    c.addBool("hangar.ortho", "Draw the hangar orthographic (no perspective), for true side, top and front views.",
              [this] { return hangarOrtho_; }, [this](bool b) { hangarOrtho_ = b; });
    c.addBool("hangar.plain", "An even off-white backdrop in the hangar instead of the sky.", [this] { return hangarPlain_; }, [this](bool b) { hangarPlain_ = b; });
    c.addCommand("hangar.view", "<front|top|left>", "Put the hangar ship back at the centre, square, and look at it from straight ahead "
                 "(down the barrel), from above (nose up the screen) or from its left side (nose to the right).", [this](const QStringList& a) {
        const QString w = a.value(0, "front");
        if (w != "front" && w != "top" && w != "left") return QString("usage: hangar.view <front|top|left>");
        hangarPreset(w);
        return QString();
    }).complete = [](int, const QString&) { return QStringList{"front", "top", "left"}; };
    c.addCommand("hangar.rotate", "<pitch|yaw|roll> <deg>", "Turn the hangar ship about its own axes: pitch (positive: nose up), "
                 "yaw (positive: nose right), roll (positive: clockwise as the pilot sees it).", [this](const QStringList& a) {
        const int axis = a.value(0) == "pitch" ? 0 : a.value(0) == "yaw" ? 1 : a.value(0) == "roll" ? 2 : -1;
        bool ok = false;
        const double deg = a.value(1).toDouble(&ok);
        if (axis < 0 || !ok) return QString("usage: hangar.rotate <pitch|yaw|roll> <deg>");
        rotateHangarShip(axis, deg);
        return QString();
    });
    c.addCommand("hangar.zoom", "<steps>", "Move the hangar camera closer (positive) or farther (negative), about 12% a step.", [this](const QStringList& a) {
        bool ok = false;
        const double n = a.value(0).toDouble(&ok);
        if (!ok) return QString("usage: hangar.zoom <steps>");
        hangarShot_ = hangarShotNext_ = -1;
        chaseDist_ = std::clamp(chaseDist_ * std::pow(0.88, n), 0.05, 400.0);
        return QString();
    });
    c.addChoice("hangar.style", "How the hangar ship is drawn.",
                [] { return QVector<Option>{{"shaded", "Shaded"}, {"flat", "Flat (faceted)"}, {"clay", "Clay"}, {"edges", "Clay with edges"}, {"wireframe", "Wireframe"}}; },
                [this] { static const char* n[] = {"shaded", "flat", "clay", "edges", "wireframe"}; return QString(n[std::clamp(hangarStyle_, 0, 4)]); },
                [this](const QString& v) { const QStringList n{"shaded", "flat", "clay", "edges", "wireframe"}; if (n.contains(v)) hangarStyle_ = int(n.indexOf(v)); });
    c.addCommand("hangar.note", "[text]", "Note the hangar view (ship, camera, pose, joints) as one JSON line: written at once to the log, "
                 "the console and hangar-notes.jsonl in the game's data folder, so whoever is watching sees it arrive.", [this](const QStringList& a) {
        const QString line = hangarNote(a.join(' '));
        std::fprintf(stderr, "hangar.note %s\n", qPrintable(line));   // straight to the log, unbuffered
        std::fflush(stderr);
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(dir);
        QFile f(dir + "/hangar-notes.jsonl");
        if (f.open(QIODevice::Append | QIODevice::Text)) { f.write(line.toUtf8() + '\n'); f.flush(); }
        toast("Noted");
        return line;
    });
    c.addCommand("hangar.rest", "", "Stop the joint sweep and put every joint (the gimbal, the boom...) back at rest.", [this](const QStringList&) {
        hangarAnim_ = false;
        hangarChannels_.clear();   // the frame loop refills it with the ship's defaults
        return QString();
    });
    c.addCommand("hangar.camera.copy", "", "Copy the hangar view to the clipboard as a hangar.camera command, to send or replay.",
                 [this](const QStringList&) {
        const double yaw = std::fmod((kPi - orbitYaw_ - 2.4) / kDeg + 720.0, 360.0), pitch = (orbitPitch_ + 0.3) / kDeg;
        const QString line = QString("hangar.camera %1 %2 %3 %4 %5 %6").arg(yaw, 0, 'f', 1).arg(pitch, 0, 'f', 1).arg(chaseDist_, 0, 'f', 2)
                                 .arg(hangarFocus_.x, 0, 'f', 2).arg(hangarFocus_.y, 0, 'f', 2).arg(hangarFocus_.z, 0, 'f', 2);
        QGuiApplication::clipboard()->setText(line);
        toast("View copied: " + line);
        return line;
    });
    c.addCommand("hangar.camera.print", "", "Print the hangar camera as a shot camera, for a ship file's \"shots\".", [this](const QStringList&) {
        const double yaw = std::fmod((kPi - orbitYaw_ - 2.4) / kDeg + 720.0, 360.0), pitch = (orbitPitch_ + 0.3) / kDeg;
        return QString("{\"yaw\": %1, \"pitch\": %2, \"dist\": %3, \"look\": [%4, %5, %6]}")
            .arg(yaw, 0, 'f', 1).arg(pitch, 0, 'f', 1).arg(chaseDist_, 0, 'f', 2)
            .arg(hangarFocus_.x, 0, 'f', 2).arg(hangarFocus_.y, 0, 'f', 2).arg(hangarFocus_.z, 0, 'f', 2);
    });

    // ---------------- Commands ----------------
    c.addCommand("quit", "", "Leave the game.", [this](const QStringList&) {
        if (opt_.headless) QTimer::singleShot(0, qApp, [] { QCoreApplication::quit(); });   // no window to close
        else close();
        return QString();
    });
    c.addCommand("menu", "[main|settings|close]", "Open a menu page, or close the menu. With no argument, toggle the main menu.",
                 [this](const QStringList& a) {
                     const QString p = a.value(0);
                     if (p == "close" || (p.isEmpty() && menu_.isOpen())) { menu_.close(); closeMenu(); return QString(); }
                     if (!menu_.isOpen()) openMenu();
                     if (p == "settings" && menu_.page() != "settings") menu_.open("settings");
                     return QString();
                 }).complete = [](int, const QString&) { return QStringList{"main", "settings", "close"}; };
    c.addCommand("console", "", "Show or hide this console.", [this](const QStringList&) { toggleConsole(); return QString(); });
    c.addCommand("hangar.open", "[ship]", "Open the hangar (the ship viewer). In a shared game, only when you're not flying.",
                 [this](const QStringList& a) {
        if (!hangarAllowed()) return QString("error: the hangar is for when you're not flying: after you're destroyed or eject (or in a solo game)");
        enterHangar();
        return a.isEmpty() ? QString() : cmd_.setVar("hangar.ship", a[0]);
    }).complete = [this](int, const QString&) { QStringList l; for (const auto* m : lib_.ships()) l << m->def->id; return l; };
    c.addCommand("hangar.close", "", "Leave the hangar, back to your ship.", [this](const QStringList&) { exitHangar(); return QString(); });
    c.addCommand("hangar.next", "", "Next ship in the hangar.", [this](const QStringList&) { return cmd_.execute("cycle hangar.ship"); });
    c.addCommand("hangar.prev", "", "Previous ship in the hangar.", [this](const QStringList&) { return cmd_.execute("cycle hangar.ship -1"); });
    c.addCommand("hangar.skin.next", "", "Next skin for the hangar ship.", [this](const QStringList&) { return cmd_.execute("cycle hangar.skin"); });
    {   // Targets: next and previous by range, the nearest, and the one nearest the line of sight. A kind narrows each
        using Kind = World::TargetKind;
        auto kindOf = [](const QStringList& a, Kind& k) {
            const QString v = a.value(0).toLower();
            if (v.isEmpty() || v == "all") k = Kind::All;
            else if (v == "hostile" || v == "hostiles" || v == "enemy") k = Kind::Hostile;
            else if (v == "friendly" || v == "friend" || v == "friends") k = Kind::Friendly;
            else if (v == "neutral" || v == "neutrals") k = Kind::Neutral;
            else return false;
            return true;
        };
        auto result = [this](int id) {
            if (id == sj::kNoTarget) return QString("no target");
            lockTarget(id);
            const RemoteShip* r = world_.remote(id);
            return QString("%1, %2").arg(QString::fromStdString(r->name), fmtDist(norm(r->pos - world_.ship.bodyOrigin())));
        };
        const QString kinds = "[hostile|friendly|neutral]";
        auto step = [this, kindOf, result](int dir) {
            return [this, kindOf, result, dir](const QStringList& a) {
                Kind k;
                if (!kindOf(a, k)) return QString("error: kinds are hostile, friendly or neutral (none: all)");
                return result(world_.targetStep(k, focusLocked_ ? world_.focusId : sj::kNoTarget, dir));
            };
        };
        c.addCommand("target.next", kinds, "Lock the next target by range, nearest first (no kind: any ship).", step(+1));
        c.addCommand("target.prev", kinds, "Lock the previous target by range (no kind: any ship).", step(-1));
        c.addCommand("target.cycle", kinds, "The same as target.next (kept for old binds).", step(+1));
        c.addCommand("target.nearest", kinds, "Lock the nearest ship (no kind: any ship).", [this, kindOf, result](const QStringList& a) {
            Kind k;
            if (!kindOf(a, k)) return QString("error: kinds are hostile, friendly or neutral (none: all)");
            return result(world_.targetNearest(k));
        });
        c.addCommand("target.reticule", kinds, "Lock the ship nearest the reticule's line of sight, at any range (no kind: any ship).",
                     [this, kindOf, result](const QStringList& a) {
            Kind k;
            if (!kindOf(a, k)) return QString("error: kinds are hostile, friendly or neutral (none: all)");
            return result(world_.targetAlongSight(k, world_.ship.bodyOrigin(), world_.ship.podForward()));
        });
        c.addCommand("input.send", "<key|combination> [x y]",
                     "Testing: the window gets a press and release of a key, mouse button or wheel notch, as if from the hardware "
                     "(a mouse button at x y in HUD pixels, default the centre).", [this](const QStringList& a) {
            if (a.isEmpty() || !sj::cmd::validKey(a[0])) return QString("error: give a key, e.g. T, CTRL+T, MOUSE4, MWHEELUP");
            const QString base = sj::cmd::keyBase(a[0]);
            const int m = sj::cmd::keyMods(a[0]);
            const Qt::KeyboardModifiers qm = (m & sj::cmd::ModCtrl ? Qt::ControlModifier : Qt::NoModifier) | (m & sj::cmd::ModAlt ? Qt::AltModifier : Qt::NoModifier)
                                             | (m & sj::cmd::ModShift ? Qt::ShiftModifier : Qt::NoModifier) | (m & sj::cmd::ModMeta ? Qt::MetaModifier : Qt::NoModifier);
            const QPointF at = a.size() >= 3 ? QPointF(a[1].toDouble(), a[2].toDouble()) * uiScale() : QPointF(width() / 2.0, height() / 2.0);
            QTimer::singleShot(0, this, [this, base, qm, at] {   // after this command returns: the window's handlers may run commands
                if (base.startsWith("MWHEEL")) {
                    const QPoint d = base == "MWHEELUP" ? QPoint(0, 120) : base == "MWHEELDOWN" ? QPoint(0, -120) : base == "MWHEELLEFT" ? QPoint(120, 0) : QPoint(-120, 0);
                    QWheelEvent w(at, mapToGlobal(at), QPoint(), d, Qt::NoButton, qm, Qt::NoScrollPhase, false);
                    QCoreApplication::sendEvent(this, &w);
                } else if (base.startsWith("MOUSE")) {
                    const Qt::MouseButton b = Qt::MouseButton(1 << (base.mid(5).toInt() - 1));
                    QMouseEvent down(QEvent::MouseButtonPress, at, mapToGlobal(at), b, b, qm);
                    QCoreApplication::sendEvent(this, &down);
                    QMouseEvent up(QEvent::MouseButtonRelease, at, mapToGlobal(at), b, Qt::NoButton, qm);
                    QCoreApplication::sendEvent(this, &up);
                } else {
                    int k = sj::cmd::keyCode(base);
                    Qt::KeyboardModifiers km = qm;
                    if (k >= sj::cmd::kKeypad && k <= sj::cmd::kKeypad + 9) { k = Qt::Key_0 + (k - sj::cmd::kKeypad); km |= Qt::KeypadModifier; }
                    QKeyEvent down(QEvent::KeyPress, k, km);
                    QCoreApplication::sendEvent(this, &down);
                    QKeyEvent up(QEvent::KeyRelease, k, km);
                    QCoreApplication::sendEvent(this, &up);
                }
            });
            return QString();
        });
        c.addCommand("target.clear", "", "Release the locked target.", [this](const QStringList&) {
            focusLocked_ = false;
            world_.focusId = sj::kNoTarget;
            return QString();
        });
    }
    // Resupply (design notes "Refuelling 2a", "Refuelling 2b" and "One resupply command"): one command for the boom and
    // for agreeing what moves. Until the booms land, the line stands in for them: extend asks the nearest supplier for one,
    // retract lets go. give, ack and nak answer another pilot, which comes with ship-to-ship exchange.
    auto resupplyReport = [this](const std::string& r, const QString& what) {
        if (r.empty()) return QString();
        const auto sup = world_.nearestSupplier();
        if (r == "linking") {
            toast(QString("Resupply asked for%1: close to %2 m, under 0.5 m/s").arg(what).arg(world_.fuelLine.length, 0, 'f', 0));
            qInfo("resupply: asked supplier %d at %.0f m for %s (%s to give)", sup.id, sup.dist,
                  what.isEmpty() ? "everything" : qPrintable(what.mid(1)), sj::describeItems(sup.stock).c_str());
        } else if (r == "updated") {
            toast("Resupply request changed" + what);
            qInfo("resupply: request changed to %s", what.isEmpty() ? "everything" : qPrintable(what.mid(1)));
        } else if (r == "extending") {
            toast(world_.hasBoom() ? QString("Boom out%1: fly its coupling to theirs, inside 1 m and under 0.5 m/s").arg(what) : QString("Resupply asked for") + what);
            qInfo("resupply: boom extending%s", qPrintable(what));
        } else if (r == "retracting") {
            toast("Boom stowing");
            qInfo("resupply: boom stowing");
        } else if (r == "requested") {
            toast("Resupply request set" + what);
            qInfo("resupply: request set to %s", what.isEmpty() ? "everything" : qPrintable(what.mid(1)));
        } else if (r == "already out" || r == "already stowed" || r == "asked") {   // (an ask is toasted as it's sent)
            // nothing to say: a key pressed twice
        } else if (r == "released") {
            toast("Resupply line released");
            qInfo("resupply: released after %s", sj::describeItems(world_.fuel.moved).c_str());
        } else toast("Can't resupply: " + QString::fromStdString(r));
        return QString::fromStdString(r);
    };
    c.addCommand("resupply", "extend|retract|toggle|request [item [amount]]...|give [item [amount]]...|ack|nak",
                 "Resupply from a tanker, the depot or another pilot. extend puts the boom out (straight ahead: fly its coupling "
                 "within 1 m of theirs, under 0.5 m/s, and the magnets lock them), retract lets go and stows it, toggle does whichever "
                 "fits. request asks for items (water, oxygen, coilgun_rounds), each with an optional amount; none named asks for everything. "
                 "Hulls with a fixed probe ask for a line instead. With another pilot (coupled, or your target), request asks them "
                 "and give offers them items, the same way; they answer with ack or nak (Enter / a tap of Backspace).",
                 [this, resupplyReport](const QStringList& a) {
                     const QString verb = a.value(0).toLower();
                     if (verb.isEmpty()) {   // the dialog: ask (or offer) with the mouse
                         if (opt_.headless) return QString("usage: resupply extend|retract|toggle|request [item [amount]]...|give ...|ack|nak");
                         openResupplyDialog();
                         return QString();
                     }
                     if (verb == "extend") return resupplyReport(world_.resupplyExtend(), QString());
                     if (verb == "retract") return resupplyReport(world_.resupplyRetract(), QString());
                     if (verb == "toggle") return resupplyReport(world_.refuelToggle(), QString());
                     if (verb == "request") {
                         std::vector<std::string> words;
                         for (int i = 1; i < a.size(); ++i) words.push_back(a[i].toStdString());
                         sj::SupplyRequest want;
                         const std::string err = sj::parseSupplyRequest(words, want);
                         if (!err.empty()) return QString("error: ") + QString::fromStdString(err);
                         return resupplyReport(world_.resupplyRequest(want), words.empty() ? QString() : " " + a.mid(1).join(' '));
                     }
                     if (verb == "give") {
                         std::vector<std::string> words;
                         for (int i = 1; i < a.size(); ++i) words.push_back(a[i].toStdString());
                         sj::SupplyRequest items;
                         const std::string err = sj::parseSupplyRequest(words, items);
                         if (!err.empty()) return QString("error: ") + QString::fromStdString(err);
                         const std::string r = world_.resupplyGive(items);
                         if (r != "offered") toast("Can't give: " + QString::fromStdString(r));
                         return QString::fromStdString(r);
                     }
                     if (verb == "ack" || verb == "nak") {
                         const std::string r = world_.resupplyAnswer(verb == "ack");
                         return QString::fromStdString(r);
                     }
                     return QString("error: no such resupply action: %1").arg(verb);
                 }).flags = sj::cmd::Flight;
    c.addCommand("refuel", "", "Old name for \"resupply toggle\".", [this](const QStringList&) {
        return cmd_.execute("resupply toggle"); }).flags = sj::cmd::Flight;
    c.addCommand("refuel.tanker", "[metres] [depot] [coupling [roll [tilt]]]", "Testing, solo or host: a drone tanker (or with \"depot\", a depot) this far ahead (default 300 m), moving with us. "
                 "With \"coupling\": placed so its coupling faces our boom's (out) this far ahead of it, turned roll degrees and tilted tilt degrees.",
                 [this](const QStringList& a) {
                     if (!world_.authority) return QString("error: only the host places tankers");
                     if (a.contains("coupling")) {
                         const int ci = int(a.indexOf("coupling"));
                         const double d = a.isEmpty() || a[0] == "coupling" || a[0] == "depot" ? 2.0 : std::clamp(a[0].toDouble(), -10.0, 50.0);   // negative: behind ours (testing the warning)
                         const int id = world_.addTankerAtCoupling(d, a.contains("depot"), a.value(ci + 1).toDouble(), a.value(ci + 2).toDouble());
                         if (id < 0) return QString("error: needs a boom on our hull and on the supplier");
                         lockTarget(id);   // targeted, so its boom stays out
                         qInfo("refuel: %s %d placed, its coupling %.1f m from our boom's", a.contains("depot") ? "depot" : "tanker", id, d);
                         return QString("supplier %1, coupling %2 m ahead of ours").arg(id).arg(d, 0, 'f', 1);
                     }
                     const double d = a.isEmpty() ? 300 : std::clamp(a[0].toDouble(), 15.0, 20000.0);
                     const bool depot = a.value(1) == "depot";
                     const sj::Vec3 fwd = world_.ship.bodyForward();
                     const int id = world_.addTanker(world_.ship.pos + fwd * d, world_.ship.vel, fwd, depot);
                     if (id < 0) return QString("error: no %1 hull (its ship file)").arg(depot ? "depot" : "tanker");
                     lockTarget(id);
                     qInfo("refuel: %s %d placed %.0f m ahead", depot ? "depot" : "tanker", id, d);
                     return QString("%1 %2, %3 m ahead").arg(depot ? "depot" : "tanker").arg(id).arg(d, 0, 'f', 0);
                 });
    c.addCommand("drone.place", "<bearing deg> <range m> [elevation deg]",
                 "Place one hostile drone relative to your view (bearing positive left, 180 = astern). Alone only: for staging shots and tests.",
                 [this](const QStringList& a) {
        for (const RemoteShip& r : world_.remotes)
            if (!r.drone) return QString("error: only when you're alone");
        if (!world_.self.alive) return QString("error: not while dead");
        const double b = a.value(0, "0").toDouble() * kDeg, rng = a.value(1, "2000").toDouble(), e = a.value(2, "0").toDouble() * kDeg;
        const Ship& s = world_.ship;
        const Vec3 dir = s.qPod.rotate(Vec3{std::sin(b) * std::cos(e), std::sin(e), std::cos(b) * std::cos(e)});   // pod frame: +X left
        const Vec3 at = s.bodyOrigin() + dir * std::max(50.0, rng);
        const int id = world_.addDrone(at, s.vel, s.bodyOrigin() - at);
        return QString("drone %1 placed").arg(id);
    });
    c.addCommand("ship.set_heat", "<percent>",
                 "Set the heat sink's level. Alone only: for staging shots and tests of the heat cues.",
                 [this](const QStringList& a) {
        for (const RemoteShip& r : world_.remotes)
            if (!r.drone) return QString("error: only when you're alone");
        Ship& s = world_.ship;
        s.heat = std::clamp(a.value(0, "0").toDouble() / 100, 0.0, 1.0) * s.spec->heatMax;
        return QString("heat %1%").arg(100 * s.heat / s.spec->heatMax, 0, 'f', 0);
    });
    c.addCommand("ship.set_prop", "<percent>",
                 "Set the water in the tanks. Alone only: for staging shots and tests of resupply.",
                 [this](const QStringList& a) {
        for (const RemoteShip& r : world_.remotes)
            if (!r.drone) return QString("error: only when you're alone");
        Ship& s = world_.ship;
        s.prop = std::clamp(a.value(0, "100").toDouble() / 100, 0.0, 1.0) * s.spec->propMax;
        return QString("water %1 kg").arg(s.prop, 0, 'f', 0);
    });
    c.addCommand("coilgun.fire", "", "Fire the coilgun: the body swings onto your aim first.", [this](const QStringList&) { ++coilTrigger_; return QString(); });
    c.addCommand("game.restart", "", "Restart a solo game (drones back to level 1).", [this](const QStringList&) {
        for (const RemoteShip& r : world_.remotes)
            if (!r.drone) return QString("error: only when you're alone; in a shared game the host decides");
        world_.reset();
        toast("Restarted: drones back to level 1");
        return QString();
    });
    c.addCommand("view.zoom", "<degrees>", "Change the current view's field of view by this much (negative zooms in).", [this](const QStringList& a) {
        const double d = a.value(0, "-5").toDouble();
        return cmd_.execute(QString("inc %1 %2").arg(cockpit_ ? "video.fov_cockpit" : "video.fov_chase").arg(d));
    });
    c.addCommand("view.orbit", "<yaw> <pitch> [dist]", "Swing the chase camera round the ship: degrees of yaw and pitch, and metres away (testing and shots).",
                 [this](const QStringList& a) {
        if (a.size() < 2) return QString("usage: view.orbit <yaw> <pitch> [dist]");
        orbitYaw_ = a[0].toDouble() * sj::kDeg; orbitPitch_ = a[1].toDouble() * sj::kDeg;
        if (a.size() > 2) chaseDist_ = std::clamp(a[2].toDouble(), 2.0, 2000.0);
        return QString();
    });
    c.addCommand("view.home", "", "Reset the chase camera (and the hangar turntable).", [this](const QStringList&) {
        orbitYaw_ = orbitPitch_ = 0;
        hangarShot_ = hangarShotNext_ = -1;
        hangarFocus_ = Vec3{};
        if (hangar_) { hangarAngle_ = 0; hangarShipOff_ = Vec3{}; hangarShipQ_ = Quat{}; if (const auto* m = hangarShip()) chaseDist_ = m->radius * 2.4; }
        return QString();
    });
    c.addCommand("net.list", "", "List the games found on the LAN.", [this](const QStringList&) {
        if (!net_) return QString("error: networking is off (--offline)");
        QStringList l;
        const auto games = net_->found();
        for (size_t i = 0; i < games.size(); ++i)
            l << QString("%1. %2  %3:%4  %5 pilots  build %6").arg(i + 1).arg(games[i].name, games[i].addr.toString()).arg(games[i].port)
                     .arg(games[i].players).arg(games[i].build);
        return l.isEmpty() ? QString("no games found yet") : l.join('\n');
    });
    c.addCommand("net.join", "<number|host[:port]>", "Join a listed game (net.list) or a host by address.", [this](const QStringList& a) {
        if (!net_) return QString("error: networking is off (--offline)");
        if (a.isEmpty()) return QString("error: usage: net.join <number|host[:port]>");
        bool num = false;
        const int n = a[0].toInt(&num);
        if (num) {
            const auto games = net_->found();
            if (n < 1 || size_t(n) > games.size()) return QString("error: no game %1 (net.list)").arg(n);
            net_->join(games[size_t(n - 1)].addr, games[size_t(n - 1)].port);
            return QString();
        }
        const QStringList hp = a[0].split(':');
        QHostAddress addr;
        for (const QHostAddress& x : QHostInfo::fromName(hp[0]).addresses()) if (x.protocol() == QAbstractSocket::IPv4Protocol) { addr = x; break; }
        if (addr.isNull()) return QString("error: cannot resolve %1").arg(hp[0]);
        net_->join(addr, hp.size() > 1 ? quint16(hp[1].toUInt()) : quint16(47801));
        return QString();
    });
    c.addCommand("net.leave", "", "Leave the game you joined and host your own.", [this](const QStringList&) {
        if (!net_) return QString("error: networking is off (--offline)");
        net_->leave();
        return QString();
    });
    // Host moderation (roadmap item 1, phase 5): every guest's flight is checked against their hull
    c.addChoice("net.conformance", "Host: what happens to a pilot who fails 3 ship checks within a minute (flying beyond their hull). "
                "Every failure is shown to everyone either way.",
                [] { return QVector<Option>{{"notify", "Notify only"}, {"remove", "Remove"}, {"ban", "Ban"}}; },
                [this] { return settings_.conformance; }, [this, changed](const QString& v) { settings_.conformance = v; changed(); }, A);
    c.addCommand("net.pilots", "", "Host: list the pilots in your game, with their addresses and failed ship checks.", [this](const QStringList&) {
        if (!net_) return QString("error: networking is off (--offline)");
        const QStringList l = net_->pilots();
        return l.isEmpty() ? QString("no other pilots") : l.join('\n');
    });
    auto removeCmd = [this](bool ban) {
        return [this, ban](const QStringList& a) {
            if (!net_) return QString("error: networking is off (--offline)");
            if (a.isEmpty()) return QString("error: usage: %1 <pilot> [reason]").arg(ban ? "net.ban" : "net.remove");
            const QString reason = a.size() > 1 ? a.mid(1).join(' ') : QString(ban ? "banned by the host" : "removed by the host");
            const QString err = net_->removePilot(a[0], reason, ban);
            return err.isEmpty() ? QString() : "error: " + err;
        };
    };
    c.addCommand("net.lag", "", "How far behind the clock each other pilot is drawn (interpolation), and how late their updates arrive.",
                 [this](const QStringList&) {
                     if (!net_) return QString("error: networking is off (--offline)");
                     const QStringList l = net_->interpStats();
                     return l.isEmpty() ? QString("no other pilots") : l.join('\n');
                 });
    c.addCommand("net.teleport", "<pilot> near <pilot> [m] | orbit <km> | at <x> <y> <z>",
                 "Host: move a pilot (name, number from net.pilots, or me). near: beside another pilot on a parallel "
                 "track, at their velocity (default 75 m). orbit: a circular orbit at that altitude over the same ground. at: a point in km from Io's "
                 "centre, in a circular orbit. Tanks, heat and ammunition are kept.",
                 [this](const QStringList& a) {
                     if (!net_) return QString("error: networking is off (--offline)");
                     if (a.size() < 2) return QString("error: usage: net.teleport <pilot> near <pilot> [m] | orbit <km> | at <x> <y> <z>");
                     const QString err = net_->teleport(a[0], a.mid(1));
                     return err.isEmpty() ? QString() : "error: " + err;
                 });
    c.addCommand("net.remove", "<pilot> [reason]", "Host: disconnect a pilot (name or number from net.pilots). They can rejoin by hand.", removeCmd(false));
    c.addCommand("net.ban", "<pilot> [reason]", "Host: disconnect a pilot and refuse their name and address until you quit.", removeCmd(true));
    c.addCommand("net.unban", "<name|address>", "Host: lift a ban (net.bans lists them).", [this](const QStringList& a) {
        if (!net_) return QString("error: networking is off (--offline)");
        if (a.isEmpty()) return QString("error: usage: net.unban <name|address>");
        const QString err = net_->unban(a[0]);
        return err.isEmpty() ? QString("unbanned %1").arg(a[0]) : "error: " + err;
    });
    c.addChoice("net.ship_approval", "Host: community ships (a hull a guest brings that you don't have): ask approves each one by "
                "hand (net.approve); auto approves any within the budgets. Over-budget ships are always refused.",
                [] { return QVector<Option>{{"ask", "Ask me"}, {"auto", "Within budgets"}}; },
                [this] { return settings_.shipApproval; }, [this, changed](const QString& v) { settings_.shipApproval = v; changed(); }, A);
    c.addCommand("net.ships", "", "Host: community ships guests have brought, and their state.", [this](const QStringList&) {
        if (!community_) return QString("error: networking is off (--offline)");
        const QStringList l = community_->list();
        return l.isEmpty() ? QString("no community ships") : l.join('\n');
    });
    auto decide = [this](bool yes) {
        return [this, yes](const QStringList& a) {
            if (!community_ || !net_) return QString("error: networking is off (--offline)");
            CommunityShips::Entry* e = a.isEmpty() ? nullptr : community_->entry(a[0].toInt());
            if (!e) return QString("error: usage: %1 <number from net.ships>").arg(yes ? "net.approve" : "net.reject");
            if (!yes) {
                community_->reject(*e);
                net_->broadcastNotice(QString("%1's %2 was rejected by the host").arg(e->from, e->id));
                return QString("rejected %1").arg(e->id);
            }
            if (!community_->approve(*e)) return QString("error: %1 is over budget: %2").arg(e->id, e->problems.join("; "));
            net_->hullApproved(e->id, e->fp);
            net_->broadcastNotice(QString("%1's %2 is approved").arg(e->from, QString::fromStdString(e->spec.name)));
            return QString("approved %1").arg(e->id);
        };
    };
    c.addCommand("net.approve", "<n>", "Host: approve a community ship (net.ships). Its pilot flies it from their next respawn.", decide(true));
    c.addCommand("net.reject", "<n>", "Host: refuse a community ship (net.ships).", decide(false));
    c.addCommand("net.bans", "", "Host: list banned pilots.", [this](const QStringList&) {
        if (!net_) return QString("error: networking is off (--offline)");
        const QStringList l = net_->bans();
        return l.isEmpty() ? QString("no bans") : l.join('\n');
    });
    c.addCommand("screenshot", "[file]", "Save the next frame as a PNG (default: jovian-skies-<time>.png in the current directory).",
                 [this](const QStringList& a) {
                     pendingShot_ = a.isEmpty() ? QString("jovian-skies-%1.png").arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")) : a[0];
                     return "saving " + pendingShot_;
                 });
    // ---------------- Displays and surfaces ----------------
    auto saved = [this](const QString& r) { if (!r.startsWith("error") && !loadingConfig_) saveSettings(); return r; };
    c.addCommand("surface.list", "", "List the display surfaces: the HUD layouts (cockpit and chase view) and this ship's cockpit screens.",
                 [this](const QStringList&) { return surfaces_.list(cockpit_); });
    c.addCommand("surface.push", "<id> <x,y> <w,h> [task=..] [align=tl|t|tr|l|c|r|bl|b|br] [scale=..] [opacity=..] [margin=..] [layout=cockpit|chase]",
                 "Add a HUD surface (or move an existing one) on top of this view's layout. x,y is its centre and w,h its size, in "
                 "fractions of the view: 0,0 is the middle (y up) and 1,1 the whole view.",
                 [saved, this](const QStringList& a) { return saved(surfaces_.push(a)); });
    c.addCommand("surface.pop", "<id> [layout=cockpit|chase]", "Remove a HUD surface from this view's layout.",
                 [saved, this](const QStringList& a) { return saved(surfaces_.pop(a)); });
    c.addCommand("surface.set", "<surface> [opacity=0-1] [brightness=0-4] [layout=cockpit|chase]",
                 "How a surface's finished image is laid down: opacity (0 invisible, 1 solid) and brightness (a multiplier). On a cockpit "
                 "screen, below full opacity you see its panel through the image.",
                 [saved, this](const QStringList& a) { screenTimer_ = 0; return saved(surfaces_.set(a)); });
    c.addCommand("surface.power", "<surface>... on|off|hidden|toggle [layout=cockpit|chase]",
                 "Power surfaces without changing the layout. on: the task runs and draws. off: the surface shows \"OFFLINE\" and its task "
                 "doesn't run. hidden: nothing at all (a cockpit screen goes dark). toggle: on <-> off. An alias of these makes a mode.",
                 [saved, this](const QStringList& a) { screenTimer_ = 0; return saved(surfaces_.power(a)); });
    c.addCommand("surface.identify", "", "Toggle a test pattern and the name on every surface: the HUD's and the cockpit screens.",
                 [this](const QStringList&) { surfaces_.identify = !surfaces_.identify; screenTimer_ = 0; return QString(surfaces_.identify ? "identifying surfaces (surface.identify again to stop)" : "surfaces back to normal"); });
    c.addCommand("surface.reset", "", "Back to the ship's displays and the default HUD layouts (drops your changes).", [this](const QStringList&) {
        surfaces_.reset(flownDef());
        screenTimer_ = 0;
        saveSettings();
        return QString("displays reset to the defaults");
    });
    c.addCommand("display.assign", "<task|none> <surface> [surface...] [layout=cockpit|chase]",
                 "Show a display task on one or more surfaces (a HUD surface in this view's layout, or a cockpit screen).",
                 [saved, this](const QStringList& a) { screenTimer_ = 0; return saved(surfaces_.assign(a)); });
    c.addCommand("display.cycle", "<screen> <task> <task> [task...]",
                 "Page a cockpit screen through the listed tasks: the one after its current task, or the first. Bound by default: "
                 "F3 pages the left screen (systems, navigation), F4 the right (targeting, navigation).",
                 [saved, this](const QStringList& a) {
                     if (a.size() < 3) return QString("error: usage: display.cycle <screen> <task> <task> [task...]");
                     QString cur;
                     bool found = false;
                     for (const ScreenSurface& sc : surfaces_.screens()) if (sc.def.id == a[0]) { cur = sc.task; found = true; }
                     if (!found) return QString("error: no cockpit screen \"%1\" in this ship (surface.list shows them)").arg(a[0]);
                     const QStringList tasks = a.mid(1);
                     const QString next = tasks[(tasks.indexOf(cur) + 1) % tasks.size()];   // not listed: indexOf is -1, so the first
                     screenTimer_ = 0;
                     return saved(surfaces_.assign({next, a[0]}));
                 });
    c.addCommand("display.tasks", "", "List the display tasks that can be shown on a surface.", [this](const QStringList&) { return surfaces_.tasks(); });

    c.addCommand("save", "", "Write the settings and binds to config.cfg now.", [this](const QStringList&) {
        if (!settingsWritable_) return QString("error: settings are not saved in screenshot runs");
        saveSettings();
        return "saved " + configDir() + "/config.cfg";
    });
    c.addChoice("nav.target", "Body to navigate to: shows a transfer plan (window, flight time, delta-v) and highlights it.",
                [] {
                    QVector<Option> o{{"none", "None"}};
                    for (int b = kJupiter; b < kBodyCount; ++b) o << Option{lc(kBodyInfo[b].name), kBodyInfo[b].name};
                    return o;
                },
                [this] { return navTarget_ < 0 ? QString("none") : lc(kBodyInfo[navTarget_].name); },
                [this](const QString& v) {
                    navTarget_ = -1;
                    for (int b = kJupiter; b < kBodyCount; ++b) if (lc(kBodyInfo[b].name) == v) navTarget_ = b;
                    planAt_ = -1e9;
                    world_.navBody = navTarget_;
                    if (navTarget_ < 0 && ref_ == RefFrame::NavBody) ref_ = RefFrame::IoCentered;
                    qInfo("nav target: %s", navTarget_ < 0 ? "none" : kBodyInfo[navTarget_].name);
                    if (!loadingConfig_) toast(navTarget_ < 0 ? QString("Navigation off") : QString("Navigate to %1").arg(kBodyInfo[navTarget_].name));
                });
    c.addChoice("ship.hull", "The ship you fly. Solo, it changes at once (tanks and magazines full); in a shared game, at your next spawn.",
                [] {
                    QVector<Option> o;
                    for (const sj::ShipSpec* s : sj::shipSpecs())
                        if (!s->station) o << Option{QString::fromStdString(s->id), QString::fromStdString(s->name)};
                    if (o.isEmpty()) o << Option{"metis", "SJ-2 Metis"};
                    return o;
                },
                [this] { return QString::fromStdString((world_.hull ? world_.hull : world_.ship.spec)->id); },
                [this](const QString& v) {
                    const sj::ShipSpec* s = sj::findShipSpec(v.toStdString());
                    if (!s || s->station) return;
                    world_.hull = s;
                    const bool now = !sharedGame() || s == world_.ship.spec;
                    if (s != world_.ship.spec && now) {   // solo: swap in place, same position, velocity and attitude
                        if (!hangar_) chaseDist_ = std::clamp(chaseDist_ * s->boundRadius / world_.ship.spec->boundRadius, 8.0, 400.0);   // keep the framing
                        world_.ship.setSpec(*s);
                        world_.ship.reset(world_.ship.pos, world_.ship.vel, world_.ship.q);
                    }
                    qInfo("ship: %s, %.0f kg full (%s)", s->name.c_str(), world_.ship.mp.mass, now ? "now" : "from the next spawn");
                    if (!loadingConfig_) toast(now ? QString("Flying the %1").arg(QString::fromStdString(s->name))
                                                   : QString("The %1 from your next spawn").arg(QString::fromStdString(s->name)));
                }, A);
    c.addChoice("time.warp", "Time compression for long flights, while coasting (turns and burns run at 1x, then it ramps back). Solo only; not with hostiles nearby.",
                [] { return QVector<Option>{{"1", "1×"}, {"10", "10×"}, {"25", "25×"}, {"100", "100×"}, {"1000", "1000×"}}; },
                [this] { return QString::number(warp_); },
                [this](const QString& v) {
                    const int want = v.toInt();
                    if (want > 1 && sharedGame()) { toast("Time warp is for solo flights"); return; }
                    if (want > 1 && !warpSafe()) { toast("Can't warp: hostiles nearby"); return; }
                    if (want != warp_) qInfo("time warp %dx", want);
                    warp_ = std::max(1, want);
                });
    // How trips trade time for propellant, and what's kept for arrival (the autopilot and the flight director's plan)
    auto setPrefs = [this](sj::nav::TripPrefs p) {
        autopilot_.setPrefs(p);
        director_.setPrefs(p);
        if (!autopilot_.active() && director_.phase() != sj::nav::Autopilot::Phase::Off) { director_.disengage(); planAt_ = -1e9; }   // plan again
    };
    c.addChoice("autopilot.mode", "How the autopilot plans trips: timely spends propellant to arrive sooner, efficient waits for the cheapest window (days, between moons).",
                [] { return QVector<Option>{{"timely", "Timely"}, {"balanced", "Balanced"}, {"efficient", "Efficient"}}; },
                [this] { return QString(sj::nav::tripModeName(autopilot_.prefs().mode)); },
                [this, setPrefs](const QString& v) {
                    sj::nav::TripPrefs p = autopilot_.prefs();
                    p.mode = v == "timely" ? sj::nav::TripMode::Timely : v == "efficient" ? sj::nav::TripMode::Efficient : sj::nav::TripMode::Balanced;
                    setPrefs(p);
                    if (!loadingConfig_) saveSettings();
                }, A);
    c.addNumber("autopilot.reserve", "Propellant to keep for arrival, % of a full tank: the autopilot refuses trips that would leave less.", Type::Int, 0, 50, 5,
                [this] { return std::round(autopilot_.prefs().reserve * 100); },
                [this, setPrefs](double x) {
                    sj::nav::TripPrefs p = autopilot_.prefs();
                    p.reserve = x / 100;
                    setPrefs(p);
                    if (!loadingConfig_) saveSettings();
                }, A, "%");
    c.addCommand("autopilot.goto", "<body> [altitude_km]", "Fly to a moon or Jupiter and settle into a circular orbit (default 300 km; Jupiter 100,000 km). Combine with time.warp.",
                 [this](const QStringList& a) -> QString {
        if (sharedGame()) return "error: the autopilot is for solo flights";
        if (a.isEmpty()) return "error: usage: autopilot.goto <body> [altitude_km]";
        int b = -1;
        for (int i = kJupiter; i < kBodyCount; ++i) if (QString(kBodyInfo[i].name).compare(a[0], Qt::CaseInsensitive) == 0) b = i;
        if (b < 0) return "error: no body called " + a[0];
        const double alt = a.size() > 1 ? a[1].toDouble() * 1000 : defaultOrbitAlt(b);
        if (b == kJupiter && alt < 2000e3) return "error: orbits under 2,000 km are inside Jupiter's atmosphere";
        navTarget_ = b;
        world_.navBody = b;
        autopilot_.engage(world_, b, alt, director_.plan().ok && director_.plan().to == b ? &director_.plan() : nullptr);
        logAutopilot("engaged");
        if (autopilot_.phase() == sj::nav::Autopilot::Phase::Failed) return "error: " + QString::fromStdString(autopilot_.status());
        const auto& p = autopilot_.plan();
        if (autopilot_.phase() == sj::nav::Autopilot::Phase::Arrive) return QString("autopilot: arriving at %1").arg(kBodyInfo[b].name);
        return QString("autopilot: to %1, departing in %2, flight %3, delta-v %4 m/s")
            .arg(kBodyInfo[b].name, fmtHours(p.tDepart - world_.time), fmtHours(p.tof)).arg(p.dv(), 0, 'f', 0);
    }).flags = sj::cmd::Flight;
    c.addCommand("scenario.list", "", "List the autopilot test scenarios.", [](const QStringList&) {
        QStringList out{"Scenarios (scenario.run <id|all>):"};
        for (const std::string& id : sj::scenario::ids()) out << QString("  %1  %2").arg(QString::fromStdString(id), -18).arg(sj::scenario::make(id)->description());
        return out.join('\n');
    });
    c.addCommand("scenario.run", "<id|all>... [exit]",
                 "Fly autopilot test scenarios one after another, on screen, at 1000x warp, with a PASS/FAIL verdict for each. Restarts the "
                 "solo game with drones off. With exit, the game quits afterwards (exit code 1 if any failed).",
                 [this](const QStringList& a) -> QString {
        if (sharedGame()) return "error: scenarios are for solo games";
        QStringList ids;
        scenarioExit_ = false;
        for (const QString& x : a) {
            if (x == "exit") scenarioExit_ = true;
            else if (x == "all") for (const std::string& id : sj::scenario::ids()) ids << QString::fromStdString(id);
            else if (!sj::scenario::make(x.toStdString())) return "error: no scenario " + x + " (scenario.list shows them)";
            else ids << x;
        }
        if (ids.isEmpty()) return "error: usage: scenario.run <id|all>... [exit]";
        scenarioRan_ = scenarioFailed_ = 0;
        scenarioQueue_ = ids.mid(1);
        return startScenario(ids[0]);
    }).flags = sj::cmd::Flight;
    c.addCommand("scenario.stop", "", "Stop the running scenario (no verdict).", [this](const QStringList&) {
        if (!scenario_) return QString("no scenario running");
        scenario_.reset();
        scenarioQueue_.clear();
        autopilot_.disengage();
        warp_ = 1;
        world_.dronesEnabled = opt_.drones;
        return QString("scenario stopped");
    });
    c.addCommand("autopilot.toggle", "", "Fly to the navigation target (J), or turn the autopilot off.", [this](const QStringList&) -> QString {
        if (autopilot_.active()) { autopilot_.disengage(); logAutopilot("disengaged"); toast("Autopilot off"); return "autopilot off"; }
        if (navTarget_ < 0) { toast("Pick a target first [J]"); return "error: pick a target with nav.target (J) first"; }
        const QString r = cmd_.execute(QString("autopilot.goto %1").arg(lc(kBodyInfo[navTarget_].name)));
        if (r.startsWith("error")) toast(r.mid(7));
        else say(VoiceLine::AutopilotOn, false, QString("Autopilot on: to %1").arg(kBodyInfo[navTarget_].name));
        return r;
    }).flags = sj::cmd::Flight;
    c.addCommand("autopilot.off", "", "Disengage the autopilot.", [this](const QStringList&) -> QString {
        if (autopilot_.active()) { autopilot_.disengage(); logAutopilot("disengaged"); }
        return "autopilot off";
    }).flags = sj::cmd::Flight;
    c.addCommand("ship.teleport", "<body> [altitude_km] [sun_elevation_deg]", "Solo testing: put your ship in a circular orbit around a body (io, europa, ganymede, callisto, jupiter).",
                 [this](const QStringList& a) -> QString {
        if (sharedGame()) return "error: teleporting is for solo games";
        if (a.isEmpty()) return "error: usage: ship.teleport <body> [altitude_km]";
        int b = -1;
        for (int i = 0; i < kBodyCount; ++i) if (QString(kBodyInfo[i].name).compare(a[0], Qt::CaseInsensitive) == 0) b = i;
        if (b < 0) return "error: no body called " + a[0];
        const double alt = a.size() > 1 ? a[1].toDouble() * 1000 : (b == kJupiter ? 5000e3 : 300e3);
        const Vec3 c0 = world_.bodyPos(b);
        // Over the body's day side, on an orbit in the plane holding the Sun direction and +Y
        // Over the day side with the Sun this many degrees above the horizon (low sun shows relief)
        const double elev = (a.size() > 2 ? a[2].toDouble() : 60.0) * kDeg;
        const Vec3 sunH = normalized(world_.sunDir - Vec3{0, world_.sunDir.y, 0});
        const Vec3 out = normalized(sunH * std::sin(elev) + normalized(cross(Vec3{0, 1, 0}, sunH)) * std::cos(elev));
        const double r = kBodyInfo[b].radius + alt;
        const Vec3 pos = c0 + out * r;
        const Vec3 along = normalized(cross(Vec3{0, 1, 0}, out));
        world_.ship.reset(pos, world_.bodyVel(b) + along * std::sqrt(kBodyInfo[b].mu / r), world_.ship.q);
        world_.ship.qPod = world_.ship.q;
        aimAt(-out);
        world_.ship.qPod = podTarget_;
        return QString("in orbit %1 km above %2").arg(alt / 1000, 0, 'f', 0).arg(kBodyInfo[b].name);
    }).flags = sj::cmd::Flight;
    c.addCommand("debug.restore", "<time_s> <px> <py> <pz> <vx> <vy> <vz> [propellant_kg]",
                 "Solo testing: put the game clock and your ship at a recorded state (from the bus: ship.state time, pos_m, vel_ms).",
                 [this](const QStringList& a) -> QString {
        if (sharedGame()) return "error: solo games only";
        if (a.size() < 7) return "error: usage: debug.restore <time_s> <px> <py> <pz> <vx> <vy> <vz> [propellant_kg]";
        world_.time = a[0].toDouble();
        world_.ship.reset({a[1].toDouble(), a[2].toDouble(), a[3].toDouble()}, {a[4].toDouble(), a[5].toDouble(), a[6].toDouble()}, world_.ship.q);
        if (a.size() > 7) world_.ship.prop = a[7].toDouble();
        planAt_ = -1e9;
        director_.disengage();
        return QString("restored to t=%1 s").arg(world_.time, 0, 'f', 0);
    }).flags = sj::cmd::Flight;
    c.addCommand("ship.aim_at", "<body|sun> [yaw_deg] [pitch_deg]", "Point your aim at a body (or the Sun), optionally offset (testing and screenshots).",
                 [this](const QStringList& a) -> QString {
        if (a.isEmpty()) return "error: usage: ship.aim_at <body|sun> [yaw_deg] [pitch_deg]";
        Vec3 dir;
        if (a[0].compare("sun", Qt::CaseInsensitive) == 0) dir = world_.sunDir;
        else {
            int b = -1;
            for (int i = 0; i < kBodyCount; ++i) if (QString(kBodyInfo[i].name).compare(a[0], Qt::CaseInsensitive) == 0) b = i;
            if (b < 0) return "error: no body called " + a[0];
            dir = normalized(world_.bodyPos(b) - world_.ship.pos);
        }
        aimAt(dir);
        const double yaw = a.size() > 1 ? a[1].toDouble() * kDeg : 0, pitch = a.size() > 2 ? a[2].toDouble() * kDeg : 0;
        if (yaw != 0 || pitch != 0) rotateAim(yaw, pitch, 0);
        return QString("aiming at %1").arg(a[0]);
    }).flags = sj::cmd::Flight;
    c.addCommand("ship.status", "", "Your ship's state as JSON (altitude, speed, hull, propellant, heat, weapons).", [this](const QStringList&) {
        const Ship& s = world_.ship;
        const QJsonObject o{{"alive", world_.self.alive}, {"hull", world_.self.health}, {"altitude_km", (norm(s.pos) - env::kRIo) / 1000},
                            {"speed_ms", norm(s.vel)}, {"rel_speed_ms", norm(world_.relativeVelocity(ref_))}, {"propellant_kg", s.prop},
                            {"heat", s.heat / s.spec->heatMax}, {"radiators", s.radExt}, {"coil_left", s.ammo.size() > 0 ? s.ammo[0] : 0}, {"coil_right", s.ammo.size() > 1 ? s.ammo[1] : 0},
                            {"ship", QString::fromStdString(s.spec->id)},
                            {"wave", world_.wave}, {"kills", world_.self.kills}, {"deaths", world_.self.deaths}};
        return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    });

    // ---------------- Held actions ----------------
    for (const char* a : {"thrust.forward", "thrust.back", "thrust.left", "thrust.right", "thrust.up", "thrust.down"})
        c.addAction(a, "Thrust relative to your aim while held.");
    for (const char* a : {"aim.left", "aim.right", "aim.up", "aim.down", "roll.left", "roll.right"}) c.addAction(a, "Turn the aim while held.");
    c.addAction("match", "Match velocity with the reference frame while held.");
    for (const char* a : {"hangar.fly.forward", "hangar.fly.back", "hangar.fly.left", "hangar.fly.right", "hangar.fly.up", "hangar.fly.down"})
        c.addAction(a, "Move the hangar camera while held (W goes where it looks).");
    c.addAction("hangar.fly.slow", "Move the hangar camera slowly (0.3 m/s) while held.");
    c.addAction("hangar.fly.fast", "Move the hangar camera fast (15 m/s) while held.");
    c.addAction("fire", "Fire the plasma repeaters while held.");
    c.addAction("freelook", "Look around while held; release to re-aim.", [this](bool down) { if (!down) endFreeLook(); });
    // A tap of the eject key refuses an exchange offer that's waiting (design note "Ship-to-ship exchange"); held, it ejects
    c.addAction("eject", "Hold 1.5 s to eject (scuttle the ship and respawn). A tap refuses an offer that's waiting.", [this](bool down) {
        if (down) { ejectFired_ = false; return; }
        if (ejectFired_ || ejectHold_ >= 0.3) return;
        if (resupplyDialog_.active()) { resupplyDialog_.backspaceTap(); afterResupplyDialog(); }   // cancel, or refuse what's waiting
        else if (world_.dealIn.valid) cmd_.execute("resupply nak");
    });
}

void GameWindow::loadConfig() {
    loadingConfig_ = true;
    cmd_.setDefaultBinds(kDefaultBinds);
    if (settingsWritable_) {
        const QString cfg = configDir() + "/config.cfg", autoexec = configDir() + "/autoexec.cfg";
        auto errorsOnly = [](const QString& out) {   // at startup, only problems are worth showing
            QStringList e;
            for (const QString& l : out.split('\n')) if (l.startsWith("error")) e << l;
            return e.join('\n');
        };
        if (QFile::exists(cfg)) {
            const QString out = errorsOnly(cmd_.execute(QString("exec \"%1\"").arg(cfg)));
            if (!out.isEmpty()) { cmd_.print(out); qWarning("config.cfg: %s", qPrintable(out)); }
            QFile f(cfg);
            if (f.open(QIODevice::ReadOnly) && (f.readAll() + "\n").contains("\nunbindall\n")) {   // the old format: every bind after a bare unbindall
                const int n = cmd_.addMissingDefaultBinds();
                if (n) qInfo("config.cfg: added %d new default key binds", n);
            }
        } else {
            settings_.load();   // first run with commands: migrate the old .ini (if any)
            fovChase_ = settings_.fovChase;
            fovCockpit_ = settings_.fovCockpit;
        }
        if (QFile::exists(autoexec)) {
            const QString out = errorsOnly(cmd_.execute(QString("exec \"%1\"").arg(autoexec)));
            if (!out.isEmpty()) { cmd_.print(out); qWarning("autoexec.cfg: %s", qPrintable(out)); }
        }
    }
    loadingConfig_ = false;
}

void GameWindow::saveSettings() {
    if (!settingsWritable_) return;
    settings_.fovChase = fovChase_;
    settings_.fovCockpit = fovCockpit_;
    QDir().mkpath(configDir());
    QFile f(configDir() + "/config.cfg");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write((cmd_.archiveText() + surfaces_.overrideText()).toUtf8());
}

void GameWindow::toggleConsole() {
    console_.toggle();
    if (console_.isOpen()) {
        cmd_.releaseAllActions();
        setCaptured(false);
    }
}

Menu::Page GameWindow::buildMenu(const QString& id) {
    using Item = Menu::Item;
    Menu::Page page;
    auto report = [this](const QString& m) { toast(m, 3.0); console_.print(m); };
    auto var = [this, report](const QString& name, const QString& label, const QString& hint = {}) {
        return Item::var(cmd_, name, label, hint, report);
    };
    auto run = [this](const QString& command) { return [this, command] { const QString o = cmd_.execute(command); if (!o.isEmpty()) toast(o, 3.0); }; };
    if (id == "main") {
        page.title = menu_.overlay() ? "In flight" : "Jovian Skies";
        page.width = menu_.overlay() ? 440 : 520;
        std::vector<Item> v;
        v.push_back(Item::button(hangar_ ? "Back to the hangar" : "Resume", run("menu close")));
        if (hangar_) v.push_back(Item::button("Leave the hangar", run("hangar.close; menu close"), "Back to your ship."));
        else {
            v.push_back(Item::button("Hangar", run("hangar.open; menu close"), "View every ship: joints, skins and parts. ←/→ changes ship, S changes skin."));
            v.back().enabled = [this] { return hangarAllowed(); };
            v.back().hint = "View every ship. In a shared game: after you're destroyed or eject, since the battle doesn't wait.";
        }
        v.push_back(Item::button("Settings", run("menu settings"), "Video, audio, controls and your pilot."));
        v.push_back(Item::button("Console", run("menu close; console"), "Every setting and action as a command. Also: the ` key."));
        v.push_back(Item::button("Quit", run("quit")));
        v.push_back(Item::info("", [this] {
            return simFrozen() ? QStringLiteral("Paused.")
                               : QStringLiteral("Shared game: you're still flying. Controls work.");
        }));
        page.lists.push_back(v);
        return page;
    }
    page.title = "Settings";
    page.tabs = {"Video", "Audio", "Controls", "Keys", "Pilot"};
    {
        std::vector<Item> v;
        v.push_back(var("video.preset", "Quality preset", "Sets render resolution, anti-aliasing, shadows, glare and lens flare together."));
        v.push_back(var("video.display", "Display"));
        v.push_back(var("video.window", "Window size", "You can also drag the window to any size."));
        v.back().enabled = [this] { return !settings_.fullscreen; };
        v.push_back(var("video.render", "Render resolution"));
        v.push_back(var("video.msaa", "Anti-aliasing"));
        v.push_back(var("video.shadows", "Shadows"));
        v.push_back(var("video.glare", "Glare"));
        v.push_back(var("video.lens_flare", "Lens flare"));
        v.push_back(var("video.terrain_detail", "Terrain detail"));
        v.push_back(var("video.eye_adaptation", "Eye adaptation"));
        v.push_back(var("video.vsync", "Vertical sync", "Locks the frame rate to the display. Takes effect the next time the game starts."));
        v.push_back(var("video.gpu", "Graphics chip", "Automatic picks the faster discrete GPU on hybrid laptops. Takes effect the next time the game starts."));
        v.push_back(var("video.fov_chase", "Chase view field of view"));
        v.push_back(var("video.fov_cockpit", "Cockpit field of view"));
        v.push_back(Item::info("", [this] { return QString("%1 frames per second on %2").arg(fps_, 0, 'f', 0).arg(renderer_.gpuName()); }));
        page.lists.push_back(v);
    }
    {
        std::vector<Item> v;
        if (!audio_.available()) v.push_back(Item::info("No sound output: no audio device, or built without Qt Multimedia."));
        v.push_back(var("audio.mute", "Mute"));
        v.push_back(var("audio.master", "Master volume"));
        v.push_back(var("audio.effects", "Effects"));
        v.push_back(var("audio.voice", "Voice"));
        v.push_back(Item::button("Test the voice", [this] { audio_.say(VoiceLine::TargetDetected, true); }));
        page.lists.push_back(v);
    }
    {
        std::vector<Item> v;
        v.push_back(var("controls.mouse_sensitivity", "Mouse sensitivity"));
        v.push_back(var("controls.invert_y", "Invert mouse Y"));
        v.push_back(Item::info("Keys: the Keys tab, or the console ('binds', 'bind F6 \"cycle video.preset\"')."));
        v.push_back(Item::info("", [this] { return "Settings file: " + configDir() + "/config.cfg (your own commands: autoexec.cfg)"; }));
        page.lists.push_back(v);
    }
    {   // Keys: every action, its keys, and rebinding by pressing the new one
        std::vector<Item> v;
        static const std::pair<const char*, const char*> kActions[] = {
            {"Thrust forward", "+thrust.forward"}, {"Thrust back", "+thrust.back"}, {"Thrust left", "+thrust.left"},
            {"Thrust right", "+thrust.right"}, {"Thrust up", "+thrust.up"}, {"Thrust down", "+thrust.down"},
            {"Aim left", "+aim.left"}, {"Aim right", "+aim.right"}, {"Aim up", "+aim.up"}, {"Aim down", "+aim.down"},
            {"Roll left", "+roll.left"}, {"Roll right", "+roll.right"}, {"Match velocity (hold)", "+match"},
            {"Fire repeaters", "+fire"}, {"Fire coilgun", "coilgun.fire"}, {"Look around (hold)", "+freelook"},
            {"Eject (hold)", "+eject"}, {"Next target", "target.next"}, {"Previous target", "target.prev"},
            {"Target under the reticule", "target.reticule"}, {"Nearest target", "target.nearest"}, {"Nearest hostile", "target.nearest hostile"},
            {"Next hostile", "target.next hostile"}, {"Next friendly", "target.next friendly"}, {"Next neutral (tankers)", "target.next neutral"},
            {"Release target", "target.clear"}, {"Relative dampeners", "toggle ship.dampeners"},
            {"Resupply: reach out / let go", "resupply toggle"}, {"Resupply: everything", "resupply request"},
            {"Resupply: accept an offer", "resupply ack"}, {"Resupply: refuse an offer", "resupply nak"},
            {"Thrust limit up", "inc ship.thrust_limit 5"}, {"Thrust limit down", "inc ship.thrust_limit -5"}, {"Lock gimbal forward", "toggle ship.gimbal_lock"},
            {"Radiators", "toggle ship.radiators"}, {"Velocity reference", "cycle view.ref"}, {"Cockpit / chase view", "toggle view.cockpit"},
            {"Zoom in", "view.zoom -5"}, {"Zoom out", "view.zoom 5"}, {"Exhaust velocity up", "inc ship.exhaust_kms 10"},
            {"Exhaust velocity down", "inc ship.exhaust_kms -10"}, {"Reset camera", "view.home"}, {"Help", "toggle ui.help"},
            {"HUD", "toggle ui.hud"}, {"Scoreboard", "toggle ui.scores"}, {"Network panel", "toggle ui.net"},
            {"Mute", "toggle audio.mute"}, {"Pause (solo)", "toggle game.paused"}, {"Change faction", "cycle player.faction"},
            {"Restart (solo)", "game.restart"},
        };
        auto pretty = [](const QString& k) { return sj::cmd::prettyKey(k); };
        for (const auto& [label, command] : kActions) {
            const QString cmdText = command, name = label;
            Item row = Item::keyBind(name,
                [this, cmdText, pretty] {
                    QStringList k;
                    for (const QString& key : cmd_.keysFor(cmdText)) k << pretty(key);
                    return k.isEmpty() ? QStringLiteral("—") : k.join(" / ");
                },
                [this, cmdText, name](const QString& key) {
                    // The key moves here from whatever had it. A keyboard key replaces this action's other
                    // keyboard keys; mouse buttons are added alongside (fire on Space and the left button).
                    const QString was = cmd_.bindingFor(key);
                    auto isMouse = [](const QString& k) { const QString b = sj::cmd::keyBase(k); return b.startsWith("MOUSE") || b.startsWith("MWHEEL"); };
                    if (!isMouse(key))
                        for (const QString& k : cmd_.keysFor(cmdText)) if (!isMouse(k)) cmd_.unbind(k);
                    cmd_.bind(key, cmdText);
                    if (!was.isEmpty() && was != cmdText) toast(QString("%1 now: %2 (it was: %3)").arg(key, name, was), 4.0);
                    saveSettings();
                },
                QString("Enter or click, then press the new key or combination, and confirm. Console: bind \"%1\"").arg(cmdText));
            row.bindCommand = cmdText;
            v.push_back(row);
        }
        v.push_back(Item::button("Restore default keys", [this] { cmd_.execute("unbindall default"); saveSettings(); toast("Keys restored to the defaults", 3.0); }));
        page.lists.push_back(v);
    }
    {
        std::vector<Item> v;
        v.push_back(Item::info("", [this] { return "Name: " + QString::fromStdString(world_.localName) + "   (console: player.name \"New Name\"; takes effect next start)"; }));
        v.push_back(var("player.faction", "Faction"));
        v.push_back(var("autopilot.mode", "Autopilot trips", "Timely: arrive sooner, spend more propellant. Efficient: wait for the cheapest window, which can be days."));
        v.push_back(var("autopilot.reserve", "Autopilot reserve", "Propellant left on arrival. Trips that would leave less are refused."));
        v.push_back(Item::info("Ship selection, display colours and HUD layout come next."));
        page.lists.push_back(v);
    }
    return page;
}
