// Command system tests: parsing, typed variables, builtins, actions, binds with contexts, saving.

#include "cmd/Commands.h"

#include <QJsonArray>

#include <cstdio>

using namespace sj::cmd;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

struct Fixture {
    System s;
    bool hud = true;
    double fov = 60, vol = 0.8;
    int msaa = 4;
    QString preset = "high", name = "pilot";
    int pressed = 0, released = 0;
    QStringList ran;
    Fixture() {
        s.addBool("ui.hud", "Show the HUD.", [this] { return hud; }, [this](bool b) { hud = b; });
        s.addNumber("video.fov", "Field of view.", Type::Float, 30, 110, 5, [this] { return fov; }, [this](double v) { fov = v; }, Archive, "°");
        s.addNumber("audio.master", "Volume.", Type::Float, 0, 1, 0.05, [this] { return vol; }, [this](double v) { vol = v; }, Archive, "%", 100);
        s.addNumber("video.msaa", "Samples.", Type::Int, 0, 8, 0, [this] { return msaa; }, [this](double v) { msaa = int(v); }, Archive | Restart);
        s.addChoice("video.preset", "Quality.", [] { return QVector<Option>{{"low", "Low"}, {"high", "High"}, {"ultra", "Ultra"}}; },
                    [this] { return preset; }, [this](const QString& v) { preset = v; }, Archive);
        s.addString("player.name", "Name.", [this] { return name; }, [this](const QString& v) { name = v; }, Archive);
        s.addAction("fire", "Fire.", [this](bool d) { (d ? pressed : released)++; });
        s.addCommand("hangar.ship", "<id>", "Show a ship.", [this](const QStringList& a) { ran << "ship:" + a.join(','); return QString(); })
            .complete = [](int, const QString&) { return QStringList{"metis", "thebe"}; };
    }
};

static void testParse() {
    const auto p = System::parse("a 1; b \"two words\" 3 // comment\nc \"say \\\"hi\\\"\"; ;");
    CHECK(p.size() == 3);
    CHECK(p[0] == (QStringList{"a", "1"}));
    CHECK(p[1] == (QStringList{"b", "two words", "3"}));
    CHECK(p[2] == (QStringList{"c", "say \"hi\""}));
    CHECK(System::parse("x \"a;b\"")[0][1] == "a;b");   // ';' inside quotes stays
}

static void testVariables() {
    Fixture f;
    f.s.execute("video.fov 75");
    CHECK(f.fov == 75);
    f.s.execute("set video.fov 500");                  // clamped
    CHECK(f.fov == 110);
    CHECK(f.s.execute("video.fov banana").startsWith("error"));
    CHECK(f.fov == 110);
    f.s.execute("ui.hud off");
    CHECK(!f.hud);
    f.s.execute("toggle ui.hud");
    CHECK(f.hud);
    f.s.execute("video.preset Ultra");                 // by label
    CHECK(f.preset == "ultra");
    CHECK(f.s.execute("video.preset medium").startsWith("error"));
    Var free; free.name = "video.window"; free.type = Type::Choice; QString win = "1600x900";
    free.options = [] { return QVector<Option>{{"1600x900", "1600 × 900"}}; };
    free.accept = [](const QString& t) { return t.contains('x'); };
    free.get = [&win] { return win; }; free.set = [&win](const QString& v) { win = v; };
    f.s.addVar(free);
    f.s.execute("video.window 1700x950");              // outside the list, accepted
    CHECK(win == "1700x950");
    CHECK(f.s.execute("video.window big").startsWith("error"));
    f.s.execute("cycle video.preset");                 // wraps
    CHECK(f.preset == "low");
    f.s.execute("cycle video.preset -1");
    CHECK(f.preset == "ultra");
    f.s.execute("inc video.fov -10");
    CHECK(f.fov == 100);
    f.s.execute("inc video.fov");                      // by step
    CHECK(f.fov == 105);
    f.s.execute("player.name \"Kyle M\"");
    CHECK(f.name == "Kyle M");
    CHECK(f.s.execute("video.msaa 2").contains("next time"));   // restart flag reported
    f.s.execute("reset video.fov");
    CHECK(f.fov == 60);
    CHECK(f.s.var("audio.master")->display() == "80%");
    CHECK(f.s.var("video.preset")->display() == "Ultra");
    CHECK(f.s.execute("video.fov").contains("video.fov = 60"));
    CHECK(f.s.execute("nonsense").startsWith("error"));
}

static void testDescribeAndComplete() {
    Fixture f;
    const QJsonObject d = f.s.describe("video.preset");
    CHECK(d["type"].toString() == "choice");
    CHECK(d["value"].toString() == "high");
    CHECK(d["options"].toArray().size() == 3);
    CHECK(d["options"].toArray()[2].toObject()["label"].toString() == "Ultra");
    const QJsonObject n = f.s.describe("audio.master");
    CHECK(n["min"].toDouble() == 0 && n["max"].toDouble() == 1 && n["step"].toDouble() == 0.05);
    CHECK(f.s.describe("hangar.ship")["kind"].toString() == "command");
    CHECK(f.s.describe("+fire")["kind"].toString() == "action");
    CHECK(f.s.execute("describe video.fov").startsWith("{"));

    CHECK(f.s.complete("video.p") == QStringList{"video.preset"});
    CHECK(f.s.complete("video.preset u") == QStringList{"ultra"});
    CHECK(f.s.complete("ui.hud ").size() == 2);
    CHECK(f.s.complete("hangar.ship th") == QStringList{"thebe"});
    CHECK(f.s.complete("toggle ui.h") == QStringList{"ui.hud"});
    CHECK(f.s.complete("echo a; vid").size() == 3);
    CHECK(System::commonPrefix({"video.fov", "video.msaa"}) == "video.");
}

static void testActionsAndBinds() {
    Fixture f;
    f.s.bind("SPACE", "+fire");
    CHECK(f.s.keyEvent("SPACE", true));
    CHECK(f.s.actionDown("fire") && f.pressed == 1);
    CHECK(f.s.keyEvent("SPACE", false));
    CHECK(!f.s.actionDown("fire") && f.released == 1);
    // Releasing sends - even if the bind changed while held
    f.s.keyEvent("SPACE", true);
    f.s.bind("SPACE", "echo x");
    f.s.keyEvent("SPACE", false);
    CHECK(!f.s.actionDown("fire") && f.released == 2);
    // Contexts are separate
    f.s.bind("hangar:S", "hangar.ship thebe");
    f.s.bind("S", "toggle ui.hud");
    f.s.keyEvent("S", true, "hangar");
    CHECK(f.ran == QStringList{"ship:thebe"} && f.hud);
    f.s.keyEvent("S", true);
    CHECK(!f.hud);
    CHECK(!f.s.keyEvent("Q", true));                   // unbound
    CHECK(f.s.execute("bind ESCAPE quit").startsWith("error"));   // reserved
    CHECK(f.s.execute("bind NOTAKEY quit").startsWith("error"));
    CHECK(f.s.keysFor("hangar.ship thebe", "hangar") == QStringList{"S"});
    // Several held actions on one key, and releaseAll
    f.s.addAction("boost", "Boost.");
    f.s.bind("B", "+fire; +boost");
    f.s.keyEvent("B", true);
    CHECK(f.s.actionDown("fire") && f.s.actionDown("boost"));
    f.s.releaseAllActions();
    CHECK(!f.s.actionDown("fire") && !f.s.actionDown("boost"));
    // Aliases, and loop protection
    f.s.execute("alias zoom \"video.fov 30; ui.hud 0\"");
    f.s.execute("zoom");
    CHECK(f.fov == 30 && !f.hud);
    f.s.execute("alias loop loop");
    CHECK(f.s.execute("loop").contains("nested"));
}

static void testGuardAndChanges() {
    Fixture f;
    f.s.addCommand("coilgun.fire", "", "Fire.", [](const QStringList&) { return QString("bang"); }).flags = Flight;
    CHECK(f.s.isFlight("+fire") && f.s.isFlight("-fire") && f.s.isFlight("coilgun.fire") && !f.s.isFlight("ui.hud"));
    QStringList changed;
    f.s.addChangeListener([&](const Var& v) { changed << v.name + "=" + v.get(); });
    f.s.execute("ui.hud 0; ui.hud 0; video.fov 90");
    CHECK(changed == (QStringList{"ui.hud=0", "video.fov=90"}));   // no event when the value doesn't change
    f.s.setGuard([&f](const QString& n) { return f.s.isFlight(n) ? QString("error: blocked") : QString(); });
    CHECK(f.s.execute("+fire") == "error: blocked" && !f.s.actionDown("fire"));
    CHECK(f.s.execute("coilgun.fire") == "error: blocked");
    f.s.execute("alias shoot +fire");
    CHECK(f.s.execute("shoot") == "error: blocked");                 // aliases can't smuggle it past
    CHECK(f.s.execute("toggle ui.hud").isEmpty() && f.hud);           // non-flight still works
    f.s.setGuard({});
    CHECK(f.s.execute("coilgun.fire") == "bang");
}

static void testArchiveRoundTrip() {
    Fixture a;
    a.s.execute("video.fov 85; audio.master 0.35; video.preset low; player.name \"A B\"; ui.hud 0");
    a.s.bind("W", "+fire");
    a.s.bind("hangar:S", "hangar.ship thebe");
    const QString cfg = a.s.archiveText();
    Fixture b;
    b.s.bind("Q", "echo stale");
    b.s.execute(cfg);
    CHECK(b.fov == 85 && b.vol == 0.35 && b.preset == "low" && b.name == "A B");
    CHECK(b.hud);                                       // not archived
    CHECK(b.s.bindingFor("W") == "+fire");
    CHECK(b.s.bindingFor("S", "hangar") == "hangar.ship thebe");
    CHECK(b.s.bindingFor("Q").isEmpty());               // back to the defaults (none here) first
    // Only differences from the defaults are saved, so a default added later still arrives
    {
        Fixture c;
        c.s.setDefaultBinds("bind Q echo q; bind E echo e");
        c.s.unbind("E");
        c.s.bind("Q", "echo mine");
        const QString saved = c.s.archiveText();
        Fixture d;
        d.s.setDefaultBinds("bind Q echo q; bind E echo e; bind J echo new");
        d.s.execute(saved);
        CHECK(d.s.bindingFor("Q") == "echo mine" && d.s.bindingFor("E").isEmpty() && d.s.bindingFor("J") == "echo new");
        // An old-format config (bare unbindall plus every bind) gets new defaults whose key and command are free
        Fixture o;
        o.s.setDefaultBinds("bind Q echo q; bind J echo new; bind K echo k");
        o.s.execute("unbindall; bind Q \"echo q\"; bind K \"echo other\"; bind L \"echo k\"");
        CHECK(o.s.addMissingDefaultBinds() == 1 && o.s.bindingFor("J") == "echo new" && o.s.bindingFor("K") == "echo other");
    }
    b.s.setDefaultBinds("bind Q echo default");
    b.s.execute("unbindall default");
    CHECK(b.s.bindingFor("Q") == "echo default" && b.s.bindingFor("W").isEmpty());
}

static void testKeyNames() {
    CHECK(keyName(Qt::Key_W) == "W" && keyCode("w") == Qt::Key_W);
    CHECK(keyName(Qt::Key_F12) == "F12" && keyCode("F12") == Qt::Key_F12);
    CHECK(keyName(Qt::Key_PageUp) == "PGUP" && keyCode("pgup") == Qt::Key_PageUp);
    CHECK(keyName(Qt::Key_Equal) == "=" && keyCode("=") == Qt::Key_Equal);
    CHECK(keyCode("nope") == 0);
    // Mouse buttons by number in Qt's order, and the wheels' notches
    CHECK(mouseButtonName(Qt::LeftButton) == "MOUSE1" && mouseButtonName(Qt::MiddleButton) == "MOUSE3");
    CHECK(mouseButtonName(Qt::BackButton) == "MOUSE4" && mouseButtonName(Qt::ForwardButton) == "MOUSE5");
    CHECK(mouseButtonName(Qt::ExtraButton3) == "MOUSE6" && mouseButtonName(Qt::NoButton).isEmpty());
    CHECK(validKey("mouse5") && validKey("MOUSE12") && validKey("MWHEELUP") && validKey("mwheelright") && validKey("KP_7"));
    CHECK(!validKey("MOUSE0") && !validKey("MOUSE") && !validKey("MWHEEL") && !validKey("nope"));
    CHECK(prettyKey("MOUSE4") == "Mouse 4 (back)" && prettyKey("MWHEELDOWN") == "Wheel down" && prettyKey("PGUP") == "Pgup");
    Fixture f;
    CHECK(f.s.execute("bind MOUSE5 \"toggle ui.hud\"").isEmpty() && f.s.execute("bind MWHEELLEFT \"toggle ui.hud\"").isEmpty());
    f.s.keyEvent("MWHEELLEFT", true);
    CHECK(!f.hud);   // it starts shown
}

// Key combinations: names, canonical order, the combination's bind over the plain key's, the plain key's when unbound,
// releases to whichever bind the press ran; and "bind <command>" asking for a key.
static void testCombos() {
    CHECK(comboName("t", ModShift | ModCtrl) == "CTRL+SHIFT+T" && comboName("SHIFT", ModShift | ModAlt) == "ALT+SHIFT");
    CHECK(keyBase("ctrl+mouse4") == "MOUSE4" && keyMods("shift+ctrl+t") == (ModCtrl | ModShift));
    CHECK(keyBase("CTRL++") == "+" && keyMods("CTRL++") == ModCtrl && keyBase("+") == "+" && keyMods("+") == 0);
    CHECK(validKey("ctrl+t") && validKey("SHIFT+MWHEELUP") && validKey("ALT+MOUSE5") && validKey("CTRL++") && validKey("ALT"));
    CHECK(!validKey("CTRL+SHIFT") && !validKey("BOGUS+T") && !validKey("CTRL+NOPE") && !validKey("CTRL+"));
    CHECK(prettyKey("shift+ctrl+mouse4") == "Ctrl+Shift+Mouse 4 (back)" && prettyKey("ALT") == "Alt");
    Fixture f;
    f.s.addAction("fire", "Fire.", [&](bool d) { d ? ++f.pressed : ++f.released; });
    CHECK(f.s.execute("bind shift+ctrl+h \"toggle ui.hud\"").isEmpty());
    CHECK(f.s.bindingFor("CTRL+SHIFT+H") == "toggle ui.hud" && f.s.keysFor("toggle ui.hud") == QStringList{"CTRL+SHIFT+H"});
    f.s.bind("H", "+fire");
    f.s.keyEvent("H", true, {}, ModCtrl | ModShift);   // the combination
    CHECK(!f.hud && f.pressed == 0);
    f.s.keyEvent("H", false, {}, 0);                   // modifiers let go first: still the combination's release
    CHECK(f.released == 0);
    f.s.keyEvent("H", true, {}, ModShift);             // Shift+H unbound: the plain key
    CHECK(f.pressed == 1);
    f.s.keyEvent("H", false, {}, 0);
    CHECK(f.released == 1);
    CHECK(f.s.execute("bind CTRL+SHIFT quit").startsWith("error"));
    // bind <command>: asks for a key when a window can capture one; a typo is still an unknown key
    QString asked;
    CHECK(f.s.execute("bind toggle ui.hud").startsWith("error"));   // no window: as before
    f.s.onCaptureBind = [&](const QString& c) { asked = c; };
    CHECK(!f.s.execute("bind toggle ui.hud").startsWith("error") && asked == "toggle ui.hud");
    CHECK(!f.s.execute("bind +fire").startsWith("error") && asked == "+fire");
    CHECK(f.s.execute("bind NOTAKEY quit").startsWith("error"));
}

int main() {
    testParse();
    testVariables();
    testDescribeAndComplete();
    testActionsAndBinds();
    testGuardAndChanges();
    testArchiveRoundTrip();
    testKeyNames();
    testCombos();
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("All command tests passed.\n");
    return 0;
}
