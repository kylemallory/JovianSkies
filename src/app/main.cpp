// Jovian Skies: client entry point.

#include "app/GameWindow.h"
#include "assets/Assembly.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QSurfaceFormat>

#include <cstdio>

int main(int argc, char** argv) {
    // Mouse capture recentres the cursor, which native Wayland does not allow; use XWayland there.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") &&
        !qEnvironmentVariableIsEmpty("DISPLAY"))
        qputenv("QT_QPA_PLATFORM", "xcb");

    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);   // QPainter's GL engine needs it to fill and stroke paths
    fmt.setSamples(4);
    fmt.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(fmt);

    // Timestamp every log line.
    qSetMessagePattern("%{time yyyy-MM-dd hh:mm:ss.zzz} %{if-warning}WARNING %{endif}%{if-critical}CRITICAL %{endif}%{message}");
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("Jovian Skies");

    QCommandLineParser parser;
    parser.setApplicationDescription("Jovian Skies: physics-first space combat around Io.");
    parser.addHelpOption();
    QCommandLineOption shot("screenshot", "Render at a fixed 60 Hz, save a PNG after --frames frames, and quit.", "file");
    QCommandLineOption frames("frames", "Frames to simulate before the screenshot (default 120).", "n", "120");
    QCommandLineOption cockpit("cockpit", "Start in the cockpit view.");
    QCommandLineOption hold("hold", "Keys held from the start, e.g. W (testing).", "keys");
    QCommandLineOption noHelp("no-help", "Do not show the help overlay at start.");
    QCommandLineOption headYaw("head-yaw", "Initial free-look head turn in degrees (testing).", "deg", "0");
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
    QCommandLineOption check("check-assets", "Validate the ship assets (see --assets), print a report, and exit.");
    QCommandLineOption hangar("hangar", "Open the hangar viewer: every ship on a turntable, with joints and skins.");
    QCommandLineOption ship("ship", "Hangar: ship id to show first (e.g. metis, thebe).", "id");
    QCommandLineOption skin("skin", "Hangar: skin number to show first (0 = as built).", "n", "0");
    parser.addOptions({shot, frames, cockpit, hold, noHelp, headYaw, orbitYaw, tgt, name, connectTo, offline, noAuto, faction, noDrones, passive,
                       assets, check, hangar, ship, skin});
    parser.process(app);

    if (parser.isSet(check)) {
        sj::asset::Library lib;
        const QString root = parser.isSet(assets) ? parser.value(assets) : QStringLiteral(":/assets");
        const bool ok = lib.load(root);
        for (const QString& e : lib.errors()) std::fprintf(stderr, "error: %s\n", qPrintable(e));
        for (const QString& w : lib.warnings()) std::fprintf(stderr, "warning: %s\n", qPrintable(w));
        std::printf("%s: %d parts, %zu ships, %zu materials\n", qPrintable(root), lib.partCount(), lib.ships().size(), lib.materials().size());
        for (const sj::asset::ShipModel* m : lib.ships())
            std::printf("  %-10s %-16s %6d triangles, %2zu nodes, %zu rigid groups, %zu skins\n", qPrintable(m->def->id), qPrintable(m->def->name),
                        m->triangles, m->nodes.size(), m->groups.size(), m->skins.size());
        std::printf("%s\n", ok ? (lib.warnings().isEmpty() ? "OK" : "OK (with warnings)") : "FAILED");
        return ok ? 0 : 1;
    }

    Options opt;
    opt.screenshot = parser.value(shot);
    opt.frames = parser.value(frames).toInt();
    opt.cockpit = parser.isSet(cockpit);
    opt.hold = parser.value(hold);
    opt.help = !parser.isSet(noHelp);
    opt.headYawDeg = parser.value(headYaw).toDouble();
    opt.orbitYawDeg = parser.value(orbitYaw).toDouble();
    opt.targetRange = parser.value(tgt).toDouble();
    opt.name = parser.value(name);
    opt.connect = parser.value(connectTo);
    opt.network = !parser.isSet(offline);
    opt.autoJoin = !parser.isSet(noAuto);
    opt.faction = parser.value(faction).toInt();
    opt.drones = !parser.isSet(noDrones);
    opt.passiveDrones = parser.isSet(passive);
    opt.assets = parser.value(assets);
    opt.hangar = parser.isSet(hangar);
    opt.ship = parser.value(ship);
    opt.skin = parser.value(skin).toInt();
    if (opt.hangar) { opt.network = false; opt.drones = false; opt.help = false; }

    GameWindow w(opt);
    w.resize(1600, 900);
    w.show();
    return app.exec();
}
