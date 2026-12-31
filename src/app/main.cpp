// Jovian Skies: client entry point.

#include "app/GameWindow.h"
#include "app/ProfileSheet.h"
#include "assets/Interference.h"
#include "assets/ShipSpecBuild.h"
#include "app/Settings.h"
#include "assets/Assembly.h"

#include <QCommandLineParser>
#include <QPainter>
#include <QImage>
#include <QGuiApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QSurfaceFormat>
#include <QDateTime>
#include <QStandardPaths>

#include <cstdio>

#ifndef Q_OS_LINUX
// Windows and macOS start the game without a terminal, so the log also goes to a file (for playtest summaries):
// <app data>/logs/session-YYYYMMDD-HHMMSS.log, newest 10 kept. Linux players run it from a terminal or redirect it.
namespace {
QFile* gLog = nullptr;
QtMessageHandler gDefaultHandler = nullptr;
void logToFile(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (gLog) {
        gLog->write(qFormatLogMessage(type, ctx, msg).toUtf8() + '\n');
        gLog->flush();
    }
    if (gDefaultHandler) gDefaultHandler(type, ctx, msg);
}
void openLogFile() {
    const QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/logs");
    QDir().mkpath(dir.path());
    const QStringList old = dir.entryList({"session-*.log"}, QDir::Files, QDir::Name | QDir::Reversed);
    for (int i = 9; i < old.size(); ++i) QFile::remove(dir.filePath(old[i]));
    gLog = new QFile(dir.filePath(QDateTime::currentDateTime().toString("'session-'yyyyMMdd-HHmmss'.log'")));
    if (!gLog->open(QIODevice::WriteOnly | QIODevice::Text)) { delete gLog; gLog = nullptr; return; }
    gDefaultHandler = qInstallMessageHandler(logToFile);
}
} // namespace
#endif

#ifdef Q_OS_WIN
// Hybrid laptops on Windows: the drivers read these from the executable and render it on the discrete GPU
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char** argv) {
    // Mouse capture recentres the cursor, which native Wayland does not allow; use XWayland there.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") &&
        !qEnvironmentVariableIsEmpty("DISPLAY"))
        qputenv("QT_QPA_PLATFORM", "xcb");
    // Headless (and the dedicated server): no display at all. Qt's offscreen platform lets the game window exist without
    // a screen; it is never shown, so OpenGL is never touched (a server with no GPU, or a broken driver, is fine)
    bool headlessRun = false;
    for (int i = 1; i < argc; ++i) headlessRun |= QByteArray(argv[i]) == "--headless" || QByteArray(argv[i]) == "--server";
    if (headlessRun) qputenv("QT_QPA_PLATFORM", "offscreen");

    // Settings that must be known before any window exists: the GPU and vsync (from config.cfg).
    bool shotRun = false;
    for (int i = 1; i < argc; ++i) shotRun |= QByteArray(argv[i]).startsWith("--screenshot");
    QCoreApplication::setOrganizationName("JovianSkies");   // so Settings::path() resolves before the app object
    const QString gpu = qEnvironmentVariable("SJ_GPU", Settings::peekConfig("video.gpu", "auto"));
    const bool vsync = shotRun || Settings::peekConfig("video.vsync", "1") != "0";
    // Hybrid laptops: render on the discrete GPU (NVIDIA, AMD or Intel Arc next to an integrated chip). Chosen by vendor,
    // not by which GPU the machine booted on: a laptop may drive its display from the NVIDIA chip (boot_vga there), and
    // guessing "the other one is discrete" then picked the Intel chip, which Mesa served through zink (OpenGL over
    // Vulkan), unstable under window resizes (27 Dec). NVIDIA's own driver: its GLX library, plus PRIME render offload
    // when it isn't the display GPU. Mesa drivers (AMD, Intel, nouveau): DRI_PRIME when it isn't the display GPU.
    // A machine with one GPU needs nothing. All must be set before the GL library loads.
    QString gpuNote = "one GPU";
#ifdef Q_OS_LINUX
    {
        struct Gpu { QString vendor; bool boot; };
        std::vector<Gpu> gpus;
        for (const QString& card : QDir("/sys/class/drm").entryList({"card*"}, QDir::Dirs | QDir::System)) {
            if (card.contains('-')) continue;   // connectors (card0-DP-1...)
            QFile v("/sys/class/drm/" + card + "/device/vendor"), b("/sys/class/drm/" + card + "/device/boot_vga");
            if (!v.open(QIODevice::ReadOnly)) continue;
            gpus.push_back({QString::fromLatin1(v.readAll()).trimmed(), b.open(QIODevice::ReadOnly) && b.readAll().trimmed() == "1"});
        }
        const bool nvidiaDriver = QFile::exists("/proc/driver/nvidia/version");
        const Gpu* pick = nullptr;
        if (gpus.size() > 1) {
            for (const Gpu& g : gpus) if (g.vendor == "0x10de" && nvidiaDriver) pick = &g;            // NVIDIA with its own driver
            if (!pick) for (const Gpu& g : gpus) if (g.vendor != "0x8086") pick = &g;                 // AMD (or nouveau) beside Intel
            if (!pick) for (const Gpu& g : gpus) if (!g.boot) pick = &g;                              // two of a kind: the non-display one
        }
        const bool envSet = !qEnvironmentVariableIsEmpty("__GLX_VENDOR_LIBRARY_NAME") || !qEnvironmentVariableIsEmpty("DRI_PRIME");
        if (gpu == "integrated") gpuNote = "integrated (video.gpu)";
        else if (envSet) gpuNote = "chosen by the environment";
        else if (pick) {
            const QString name = pick->vendor == "0x10de" ? "NVIDIA" : pick->vendor == "0x1002" ? "AMD" : pick->vendor == "0x8086" ? "Intel" : "GPU";
            if (pick->vendor == "0x10de" && nvidiaDriver) {
                qputenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia");
                if (!pick->boot) qputenv("__NV_PRIME_RENDER_OFFLOAD", "1");
                gpuNote = pick->boot ? "NVIDIA (drives the display; its own GLX)" : "discrete NVIDIA (PRIME render offload)";
            } else if (!pick->boot) {
                qputenv("DRI_PRIME", "1");
                gpuNote = QString("discrete %1 (DRI_PRIME)").arg(name);
            } else {
                gpuNote = QString("%1 (drives the display)").arg(name);
            }
        }
    }
#else
    // Windows: the exports below ask NVIDIA Optimus and AMD switchable graphics for the discrete GPU. macOS picks itself.
    gpuNote = "chosen by the system";
    (void)gpu;
#endif

    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);   // QPainter's GL engine needs it to fill and stroke paths
    fmt.setSamples(4);
    fmt.setSwapInterval(vsync ? 1 : 0);
    QSurfaceFormat::setDefaultFormat(fmt);

    // Timestamp every log line.
    qSetMessagePattern("%{time yyyy-MM-dd hh:mm:ss.zzz} %{if-warning}WARNING %{endif}%{if-critical}CRITICAL %{endif}%{message}");
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("Jovian Skies");
#ifndef Q_OS_LINUX
    openLogFile();
#endif
    qInfo("gpu: %s", headlessRun ? "none (headless)" : qPrintable(gpuNote));

    QCommandLineParser parser;
    parser.setApplicationDescription("Jovian Skies: physics-first space combat around Io.");
    parser.addHelpOption();
    QCommandLineOption shot("screenshot", "Render at a fixed 60 Hz, save a PNG after --frames frames, and quit.", "file");
    QCommandLineOption frames("frames", "Frames to simulate before the screenshot (default 120).", "n", "120");
    QCommandLineOption cockpit("cockpit", "Start in the cockpit view (the default unless the pilot saved the chase view).");
    QCommandLineOption chase("chase", "Start in the chase view.");
    QCommandLineOption hold("hold", "Keys held from the start, e.g. W (testing).", "keys");
    QCommandLineOption noHelp("no-help", "Do not show the help overlay at start (the default now; F1 shows it).");
    QCommandLineOption headYaw("head-yaw", "Initial free-look head turn in degrees, positive left (testing).", "deg", "0");
    QCommandLineOption headPitch("head-pitch", "Initial free-look head tilt in degrees, positive down (testing).", "deg", "0");
    QCommandLineOption orbitYaw("orbit-yaw", "Initial chase-camera orbit in degrees (testing).", "deg", "0");
    QCommandLineOption tgt("target-range", "First target distance in metres (testing).", "m", "3000");
    QCommandLineOption name("pilot", "Pilot name shown to other players (--name is taken by Qt on X11).", "name");
    QCommandLineOption connectTo("connect", "Join a game directly by address (e.g. over a VPN).", "host[:port]");
    QCommandLineOption offline("offline", "Disable networking.");
    QCommandLineOption noAuto("no-autojoin", "Do not automatically join a game found on the LAN at startup.");
    QCommandLineOption faction("faction", "Starting faction: 0 Io, 1 Europa, 2 Ganymede, 3 Callisto (F2 changes it in game).", "n", "0");
    QCommandLineOption noDrones("no-drones", "Host without AI drones.");
    QCommandLineOption passive("passive-drones", "Drones fly straight and never shoot (testing).");
    QCommandLineOption assets("assets", "Load ship assets (palette, parts, ships) from this directory instead of the built-in copy.", "dir");
    QCommandLineOption localAssets("local-assets", "Lay another asset folder (parts/, ships/) over the ships, replacing any part or ship with the same id. "
                                   "Repeatable. <app data>/local-assets is always added when it exists.", "dir");
    QCommandLineOption check("check-assets", "Validate the ship assets (see --assets), print a report, and exit.");
    QCommandLineOption viewSheet("view-sheet", "Map what each pilot can see from the seat (sky or ship, all round) on one sheet and exit.", "file.png");
    QCommandLineOption profileSheet("profile-sheet", "Draw every ship to scale (side and top) on one contact sheet and exit.", "file.png");
    QCommandLineOption pxPerM("px-per-m", "Scale for --profile-sheet, pixels per metre (default 100: 1 px per cm).", "n", "100");
    QCommandLineOption hangar("hangar", "Open the hangar viewer: every ship on a turntable, with joints and skins.");
    QCommandLineOption ship("ship", "Hangar: ship id to show first (e.g. metis, thebe).", "id");
    QCommandLineOption skin("skin", "Hangar: skin number to show first (0 = as built).", "n", "0");
    QCommandLineOption menuOpt("menu", "Open the menu at start: main, settings, settings:1 (testing).", "page");
    QCommandLineOption renderH("render-height", "Render the 3D scene at this height, 0 = native (testing; not saved).", "px", "-1");
    QCommandLineOption msaaOpt("msaa", "Scene anti-aliasing samples (testing; not saved).", "n", "-1");
    QCommandLineOption aimOpt("aim", "Aim at sun or jupiter at start (testing, screenshots).", "what");
    QCommandLineOption cmdOpt("cmd", "Run console commands at startup, e.g. \"hangar.open carme; video.preset ultra\".", "commands");
    QCommandLineOption busOpt("bus", "Ship bus socket path (default $XDG_RUNTIME_DIR/jovian-skies/bus.sock), or \"off\".", "path");
    QCommandLineOption noHud("no-hud", "Hide the HUD (screenshots).");
    QCommandLineOption headlessOpt("headless", "Run with no window, GPU or sound: a pilot flown through the ship bus (and commands typed "
                                   "into the terminal). Combine with --connect to join a game.");
    QCommandLineOption portOpt("port", "First UDP port to host on (default 47801; the next free one is used).", "n");
    QCommandLineOption noAnnounceOpt("no-announce", "Don't advertise this game on the LAN: players join by address (--connect).");
    QCommandLineOption serverOpt("server", "Run a dedicated server: host a game without flying a ship of your own. Headless; type "
                                 "commands into the terminal (net.pilots, net.teleport, quit).");
    QCommandLineOption noInputOpt("no-input", "Take no keyboard or mouse: the window shows, but is driven only by the ship bus (a test wingman).");
    QCommandLineOption winOpt("window", "Window size, e.g. 1920x1080 (screenshots).", "WxH");
    QCommandLineOption orbitPitch("orbit-pitch", "Initial chase-camera pitch in degrees (screenshots).", "deg", "0");
    QCommandLineOption scenarioOpt("scenario", "Fly autopilot test scenarios on screen, then exit with 0 if all passed: "
                                   "ids separated by commas, or all (offline).", "ids");
    QCommandLineOption epochOpt("epoch-hours", "Start this many hours after the game epoch, 2026-12-25 15:00 UT (lighting; testing).", "h", "0");
    parser.addOptions({shot, frames, cockpit, chase, hold, noHelp, headYaw, headPitch, orbitYaw, tgt, name, connectTo, offline, noAuto, faction, noDrones, passive,
                       assets, localAssets, check, profileSheet, viewSheet, pxPerM, hangar, ship, skin, menuOpt, renderH, msaaOpt, aimOpt, epochOpt, noHud, headlessOpt, serverOpt, portOpt, noAnnounceOpt, noInputOpt, winOpt, orbitPitch, cmdOpt, busOpt, scenarioOpt});
    parser.process(app);

    // Local ship folders (roadmap item 1, phase 5d): the user's own folder, then any given on the command line
    QStringList overlays;
    {
        const QString own = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/local-assets";
        if (QFileInfo(own).isDir()) overlays << own;
        overlays << parser.values(localAssets);
    }
    if (parser.isSet(viewSheet)) {
        // One row per ship: yaw -180..180 across (dead ahead in the middle, left on the left), pitch -60..80 up, 2 px a degree.
        // Sky blue = clear (glass counts as clear), grey = ship; lines every 30 deg, the forward 160 deg marked in yellow.
        sj::asset::Library lib;
        if (!lib.load(parser.isSet(assets) ? parser.value(assets) : QStringLiteral(":/assets"), overlays)) return 1;
        const int W = 360, H = 140, px = 2, label = 18;
        const auto ships = lib.ships();
        QImage img(W * px, int(ships.size()) * (H * px + label), QImage::Format_RGB32);
        img.fill(QColor(20, 20, 24));
        QPainter pt(&img);
        int row = 0;
        for (const sj::asset::ShipModel* m : ships) {
            sj::ShipSpec s;
            QStringList problems;
            if (!sj::asset::buildShipSpec(lib, *m, s, problems)) continue;
            const sj::asset::CockpitRays rays(lib, *m, QVector3D(float(s.eye.x), float(s.eye.y), float(s.eye.z)));
            const int y0 = row * (H * px + label) + label;
            int fwd = 0;
            for (int j = 0; j < H; ++j)
                for (int i = 0; i < W; ++i) {
                    const double yaw = 180 - i - 0.5, pitch = 80 - j - 0.5;   // left of the image = left of the pilot
                    const bool clear = !rays.blocked(sj::asset::CockpitRays::dir(yaw, pitch));
                    if (clear && std::fabs(pitch) < 1 && std::fabs(yaw) <= 90) ++fwd;
                    pt.fillRect(i * px, y0 + j * px, px, px, clear ? QColor(110, 160, 220) : QColor(70, 70, 76));
                }
            pt.setPen(QColor(0, 0, 0, 90));
            for (int a = -180; a <= 180; a += 30) pt.drawLine((180 - a) * px, y0, (180 - a) * px, y0 + H * px);
            for (int b = -60; b <= 80; b += 30) pt.drawLine(0, y0 + (80 - b) * px, W * px, y0 + (80 - b) * px);
            pt.setPen(QPen(QColor(255, 210, 60), 1));
            pt.drawLine(0, y0 + 80 * px, W * px, y0 + 80 * px);
            pt.drawLine((180 - 80) * px, y0, (180 - 80) * px, y0 + H * px);
            pt.drawLine((180 + 80) * px, y0, (180 + 80) * px, y0 + H * px);
            pt.setPen(Qt::white);
            pt.drawText(4, y0 - 4, QString("%1   eye level: %2 of the forward 180 deg clear").arg(m->def->name).arg(fwd / 2));
            ++row;
            std::printf("%s\n", qPrintable(m->def->id));
        }
        pt.end();
        img.save(parser.value(viewSheet));
        return 0;
    }
    if (parser.isSet(profileSheet)) {
        sj::asset::Library lib;
        const QString root = parser.isSet(assets) ? parser.value(assets) : QStringLiteral(":/assets");
        if (!lib.load(root, overlays)) {
            for (const QString& e : lib.errors()) std::fprintf(stderr, "error: %s\n", qPrintable(e));
            return 1;
        }
        QString why;
        if (!writeProfileSheet(lib, parser.value(profileSheet), parser.value(pxPerM).toDouble(), why)) {
            std::fprintf(stderr, "profile sheet: %s\n", qPrintable(why));
            return 1;
        }
        std::printf("wrote %s (%zu ships)\n", qPrintable(parser.value(profileSheet)), lib.ships().size());
        return 0;
    }
    if (parser.isSet(check)) {
        sj::asset::Library lib;
        const QString root = parser.isSet(assets) ? parser.value(assets) : QStringLiteral(":/assets");
        const bool ok = lib.load(root, overlays);
        for (const QString& o : overlays) std::printf("overlay: %s\n", qPrintable(o));
        for (const QString& e : lib.errors()) std::fprintf(stderr, "error: %s\n", qPrintable(e));
        for (const QString& w : lib.warnings()) std::fprintf(stderr, "warning: %s\n", qPrintable(w));
        std::printf("%s: %d parts, %zu ships, %zu materials\n", qPrintable(root), lib.partCount(), lib.ships().size(), lib.materials().size());
        for (const sj::asset::ShipModel* m : lib.ships()) {
            std::printf("  %-10s %-16s %6d triangles, %2zu nodes, %zu rigid groups, %zu skins\n", qPrintable(m->def->id), qPrintable(m->def->name),
                        m->triangles, m->nodes.size(), m->groups.size(), m->skins.size());
            // Parts that pass through each other, at rest or anywhere in their joints' travel
            for (const sj::asset::Interference& x : sj::asset::findInterference(lib, *m))
                std::printf("             CLIPS: %s and %s (%s; %d of %d poses)\n", qPrintable(x.a), qPrintable(x.b), qPrintable(x.pose), x.poses, x.of);
            // Its flight figures, for ship authors: mass, drive, and how far the thrust line misses the centre of mass
            sj::ShipSpec s;
            QStringList problems;
            if (!sj::asset::buildShipSpec(lib, *m, s, problems)) {
                for (const QString& p : problems) std::printf("             does not fly: %s\n", qPrintable(p));
                continue;
            }
            if (!s.station) {   // The pilot's view of the sky at eye level and 20 deg up: aim for about 160 deg of the forward 180
                const QVector3D eye(float(s.eye.x), float(s.eye.y), float(s.eye.z));
                const auto lv = sj::asset::cockpitView(lib, *m, eye, 0), up = sj::asset::cockpitView(lib, *m, eye, 20);
                std::printf("             view from the seat: %d of the forward 180 deg clear at eye level (to %d left, %d right), %d at 20 deg up\n",
                            lv.forward, lv.left, lv.right, up.forward);
            }
            {   // Docking collars and refuelling points: where, facing which way (a flyable ship needs a fuel probe to refuel)
                bool probe = false;
                for (const sj::Port& p : s.ports) {
                    const char* ty = p.type == sj::Port::Type::Fuel ? "resupply port" : p.type == sj::Port::Type::FuelSupply ? "resupply (gives)" : "dock";
                    probe |= p.type == sj::Port::Type::Fuel;
                    std::printf("             port %s (%s) at %.2f %.2f %.2f facing %.2f %.2f %.2f", p.id.c_str(), ty, p.pos.x, p.pos.y, p.pos.z, p.dir.x,
                                p.dir.y, p.dir.z);
                    if (p.type == sj::Port::Type::FuelSupply) std::printf(", %.0f m line, %.0f kg/s", p.reach, p.rate);
                    std::printf("\n");
                }
                if (!probe && !s.station) std::printf("             no resupply port: this ship can't take on water\n");
            }
            const std::vector<int> ammo(s.coilguns.muzzles.size(), s.coilguns.rounds);
            const sj::MassProps full = sj::massProps(s, s.propMax, 1.0, ammo), dry = sj::massProps(s, 0, 1.0, ammo);
            std::printf("             %.1f t full (%.1f t water), drive %.0f GW: %.1f g full, %.1f g dry; turns at up to %.0f deg/s\n",
                        full.mass / 1000, s.propMax / 1000, s.jetPower / 1e9, s.thrust(50e3) / full.mass / 9.81, s.thrust(50e3) / dry.mass / 9.81,
                        s.bodyRateMax / sj::kDeg);
            if (!s.drives.empty()) {
                sj::Vec3 d{};
                for (const sj::Vec3& p : s.drives) d += p;
                d = d * (1.0 / double(s.drives.size()));
                std::printf("             thrust line at x %.2f y %.2f; centre of mass full x %.2f y %.2f, dry x %.2f y %.2f (aim for under ~0.05 m)\n",
                            d.x, d.y, full.com.x, full.com.y, dry.com.x, dry.com.y);
            }
        }
        std::printf("%s\n", ok ? (lib.warnings().isEmpty() ? "OK" : "OK (with warnings)") : "FAILED");
        return ok ? 0 : 1;
    }

    Options opt;
    opt.screenshot = parser.value(shot);
    opt.frames = parser.value(frames).toInt();
    opt.view = parser.isSet(chase) ? 2 : parser.isSet(cockpit) ? 1 : 0;
    opt.hold = parser.value(hold);
    opt.help = false;   // hidden at start; F1 toggles it (--no-help kept for old scripts)
    opt.headYawDeg = parser.value(headYaw).toDouble();
    opt.headPitchDeg = parser.value(headPitch).toDouble();
    opt.orbitYawDeg = parser.value(orbitYaw).toDouble();
    opt.targetRange = parser.value(tgt).toDouble();
    opt.name = parser.value(name);
    opt.connect = parser.value(connectTo);
    opt.network = !parser.isSet(offline);
    opt.autoJoin = !parser.isSet(noAuto);
    opt.faction = parser.isSet(faction) ? parser.value(faction).toInt() : -1;   // -1: the saved faction
    opt.drones = !parser.isSet(noDrones);
    opt.passiveDrones = parser.isSet(passive);
    opt.assets = parser.value(assets);
    opt.overlays = overlays;
    opt.hangar = parser.isSet(hangar);
    opt.ship = parser.value(ship);
    opt.skin = parser.value(skin).toInt();
    opt.menu = parser.value(menuOpt);
    opt.renderHeight = parser.value(renderH).toInt();
    opt.msaa = parser.value(msaaOpt).toInt();
    opt.aim = parser.value(aimOpt);
    opt.cmd = parser.value(cmdOpt);
    if (parser.isSet(scenarioOpt)) {   // a flight test: solo, and it ends the game when it's done
        opt.network = false;
        opt.cmd += (opt.cmd.isEmpty() ? "" : "; ") + QString("scenario.run %1 exit").arg(parser.value(scenarioOpt).replace(',', ' '));
    }
    opt.bus = parser.value(busOpt);
    opt.hud = !parser.isSet(noHud);
    opt.noInput = parser.isSet(noInputOpt) || !opt.screenshot.isEmpty();
    if (parser.isSet(winOpt)) { const QStringList wh = parser.value(winOpt).split('x'); if (wh.size() == 2) opt.window = QSize(wh[0].toInt(), wh[1].toInt()); }
    opt.orbitPitchDeg = parser.value(orbitPitch).toDouble();
    opt.epochHours = parser.value(epochOpt).toDouble();
    if (opt.hangar) { opt.network = false; opt.drones = false; opt.help = false; }
    opt.server = parser.isSet(serverOpt);
    opt.port = parser.value(portOpt).toInt();
    opt.announce = !parser.isSet(noAnnounceOpt);
    opt.headless = parser.isSet(headlessOpt) || opt.server;
    if (opt.server) { opt.connect.clear(); opt.autoJoin = false; opt.network = true; }   // it hosts; it never joins another game
    if (opt.headless) opt.noInput = true;

    GameWindow w(opt);
    if (opt.headless) w.startHeadless();
    else w.start();
    const int rc = app.exec();
    qInfo("exiting normally (code %d)", rc);   // so a log that stops without this line means a crash
    return rc;
}
