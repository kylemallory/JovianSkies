// Ship bus tests: a real server and client over a Unix socket in a temporary directory.

#include "bus/Bus.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTemporaryDir>

#include <cstdio>

using namespace sj;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// Pump events until the client has a full line (or time runs out).
static QByteArray readLine(QLocalSocket& s, int ms = 2000) {
    QElapsedTimer t; t.start();
    while (!s.canReadLine() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return s.canReadLine() ? s.readLine().trimmed() : QByteArray();
}
static QJsonObject readJson(QLocalSocket& s) { return QJsonDocument::fromJson(readLine(s)).object(); }
// The reply to request id, skipping topic messages that arrive in between.
static QJsonObject reply(QLocalSocket& s, int id) {
    for (int i = 0; i < 50; ++i) {
        const QJsonObject o = readJson(s);
        if (o.isEmpty() || o["id"].toInt() == id) return o;
    }
    return {};
}
static void pump(int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10); }

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    cmd::System cs;
    bool hud = true;
    double fov = 60;
    int shots = 0;
    bool shared = false;
    cs.addBool("ui.hud", "HUD.", [&] { return hud; }, [&](bool b) { hud = b; });
    cs.addNumber("video.fov", "FOV.", cmd::Type::Float, 30, 110, 5, [&] { return fov; }, [&](double v) { fov = v; });
    cs.addAction("fire", "Fire.");
    cs.addCommand("coilgun.fire", "", "Fire.", [&](const QStringList&) { ++shots; return QString(); }).flags = cmd::Flight;

    bus::Bus b(cs);
    int samples = 0;
    b.addTopic({"ship.state", "State.", 10, 60, [&] { ++samples; return QJsonObject{{"speed", 1676.0}}; }});
    b.setHello([] { return QJsonObject{{"build", "test"}}; });
    b.setFlightPolicy([&] { return shared ? QString("error: flight input from apps is off in shared games") : QString(); });
#ifdef Q_OS_WIN
    const QString path = QString("sj-bus-test-%1").arg(QCoreApplication::applicationPid());   // a named pipe
#else
    const QString path = tmp.filePath("bus.sock");
#endif
    CHECK(b.listen(path));
    CHECK(b.socketPath().endsWith(path));   // Windows reports the full pipe name, \\.\pipe\<name>

    QLocalSocket c;
    c.connectToServer(path);
    CHECK(c.waitForConnected(1000));
    const QJsonObject hello = readJson(c);
    CHECK(hello["topic"].toString() == "hello");
    CHECK(hello["data"].toObject()["protocol"].toInt() == bus::kProtocol);
    CHECK(hello["data"].toObject()["build"].toString() == "test");
    CHECK(b.clientCount() == 1);

    // Plain text: console commands, plain replies
    c.write("video.fov 90\nvideo.fov\n");
    CHECK(fov == 90 || (pump(50), fov == 90));
    CHECK(readLine(c).startsWith("video.fov = 90"));
    CHECK(readLine(c).contains("FOV."));   // the description line

    // JSON requests with ids
    c.write(R"({"id":7,"cmd":"toggle ui.hud"})" "\n");
    QJsonObject r = reply(c, 7);
    CHECK(r["id"].toInt() == 7 && r["ok"].toBool() && !hud);
    c.write(R"({"id":8,"describe":"video.fov"})" "\n");
    r = reply(c, 8);
    CHECK(r["ok"].toBool() && r["result"].toObject()["max"].toDouble() == 110);
    c.write(R"({"id":9,"cmd":"nonsense"})" "\n");
    r = reply(c, 9);
    CHECK(!r["ok"].toBool() && r["error"].toString().startsWith("error"));
    c.write("{not json\n");
    CHECK(!readJson(c)["ok"].toBool());
    c.write(R"({"id":10,"list":"video"})" "\n");
    CHECK(reply(c, 10)["result"].toArray().size() == 1);

    // Subscriptions: sampled at the asked rate, events pushed
    c.write(R"({"id":11,"subscribe":["ship.state","settings"],"hz":20})" "\n");
    CHECK(reply(c, 11)["ok"].toBool());
    for (double t = 0; t <= 1.0001; t += 1.0 / 60) b.tick(t);   // one second of frames at 60 Hz
    pump(50);
    int states = 0;
    while (c.canReadLine() || (pump(20), c.canReadLine())) {
        const QJsonObject m = QJsonDocument::fromJson(c.readLine()).object();
        if (m["topic"].toString() == "ship.state") { ++states; CHECK(m["data"].toObject()["speed"].toDouble() == 1676); }
    }
    CHECK(states >= 19 && states <= 22);   // ~20 Hz
    cs.execute("video.fov 70");             // a change made elsewhere (e.g. the console) reaches apps
    const QJsonObject ch = readJson(c);
    CHECK(ch["topic"].toString() == "settings" && ch["data"].toObject()["name"].toString() == "video.fov");
    c.write(R"({"id":12,"subscribe":"nope"})" "\n");
    CHECK(!reply(c, 12)["ok"].toBool());

    // Flight input policy
    c.write(R"({"id":13,"cmd":"coilgun.fire"})" "\n");
    CHECK(reply(c, 13)["ok"].toBool() && shots == 1);
    shared = true;
    c.write(R"({"id":14,"cmd":"coilgun.fire; +fire"})" "\n");
    r = reply(c, 14);
    CHECK(!r["ok"].toBool() && shots == 1 && !cs.actionDown("fire"));
    c.write(R"({"id":15,"cmd":"ui.hud 1"})" "\n");   // read-only-ish use is never blocked
    CHECK(reply(c, 15)["ok"].toBool() && hud);
    CHECK(cs.execute("coilgun.fire").isEmpty() && shots == 2);   // local console is never guarded

    // A second game on the same path gets its own socket
    bus::Bus b2(cs);
    CHECK(b2.listen(path));
    CHECK(!b2.socketPath().endsWith(path) && b2.socketPath().contains(QString::number(QCoreApplication::applicationPid())));

    c.disconnectFromServer();
    pump(100);
    CHECK(b.clientCount() == 0);
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("All bus tests passed.\n");
    return 0;
}
