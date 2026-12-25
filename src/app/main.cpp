// Skies of Jupiter: client entry point.

#include "app/GameWindow.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QSurfaceFormat>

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
    QGuiApplication::setApplicationName("Skies of Jupiter");

    QCommandLineParser parser;
    parser.setApplicationDescription("Skies of Jupiter: physics-first space combat around Io.");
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
    parser.addOptions({shot, frames, cockpit, hold, noHelp, headYaw, orbitYaw, tgt, name, connectTo, offline, noAuto, faction, noDrones, passive});
    parser.process(app);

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

    GameWindow w(opt);
    w.resize(1600, 900);
    w.show();
    return app.exec();
}
