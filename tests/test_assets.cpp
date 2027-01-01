// Asset tests: OBJ/MTL parsing, joints, and every part and ship in assets/ loading cleanly.

#include "assets/Assembly.h"
#include "assets/Interference.h"
#include "assets/Obj.h"
#include "assets/ShipPackage.h"
#include "assets/ShipSpecBuild.h"
#include "core/Conformance.h"
#include "core/Navigation.h"
#include "core/Scenarios.h"
#include "core/Ship.h"
#include "core/ShipDesign.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdio>

using namespace sj::asset;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool near(const QVector3D& a, const QVector3D& b, float tol = 1e-4f) { return (a - b).length() < tol; }

static void testChamferBox() {
    const MeshData m = gen::chamferBox(1.0f, 0.5f, 0.2f, 0.04f);
    assert(m.count() == (18 * 2 + 8) * 3);   // 6 faces and 12 bevels as quads, 8 corner triangles
    float maxCorner = 0;
    for (size_t i = 0; i < m.data.size(); i += 8) {
        const float x = std::fabs(m.data[i]), y = std::fabs(m.data[i + 1]), z = std::fabs(m.data[i + 2]);
        assert(x <= 0.5f + 1e-5f && y <= 0.25f + 1e-5f && z <= 0.1f + 1e-5f);   // inside the box
        maxCorner = std::max(maxCorner, x + y + z);
        const float nx = m.data[i + 3], ny = m.data[i + 4], nz = m.data[i + 5];
        assert(nx * m.data[i] + ny * m.data[i + 1] + nz * m.data[i + 2] > 0);   // every normal points outward
    }
    assert(maxCorner < 0.85f - 0.04f);   // the corners are cut
    assert(gen::chamferBox(1, 1, 1, 0).count() == gen::box(1, 1, 1).count());   // no chamfer: a plain box
    assert(gen::chamferBox(1, 1, 0.01f, 0.5f).count() > 0);                      // a chamfer wider than the box is clamped
    std::printf("chamfered box OK\n");
}

static void testObjParse() {
    const QByteArray text =
        "# comment\nmtllib x.mtl\no thing\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvn 0 0 1\nvt 0 0\nvt 1 1\n"
        "usemtl Hull\nf -4 -3 -2 -1\nusemtl Copper\nf 1//1 2//1 3//1\nf 1/1 2/2 3/1\n";
    ObjResult r = parseObj(text);
    CHECK(r.error.isEmpty());
    CHECK(r.faces == 3);
    CHECK(r.mtllibs == QStringList{"x.mtl"});
    CHECK(r.byMaterial.size() == 2);
    CHECK(r.byMaterial["Hull"].count() == 6);      // quad fan-triangulated
    CHECK(r.byMaterial["Copper"].count() == 6);
    const MeshData& h = r.byMaterial["Hull"];
    CHECK(near({h.data[3], h.data[4], h.data[5]}, {0, 0, 1}));   // flat normal when vn is missing
    const MeshData& c = r.byMaterial["Copper"];
    CHECK(std::fabs(c.data[32 + 6] - 1) < 1e-6f && std::fabs(c.data[32 + 7] - 1) < 1e-6f);   // vt carried through (2nd face, 2nd vertex)

    ObjResult bad = parseObj("v 0 0 0\nv 1 0 0\nf 1 2 7\n");
    CHECK(bad.error.startsWith("line 3"));
    CHECK(parseObj("v 0 0\n").error.startsWith("line 1"));
}

static void testObjRoundTrip() {
    std::map<QString, MeshData> m;
    m["Gold"] = gen::sphere(0.5f, 12, 6);
    m["Pipe"] = gen::box(1, 2, 3);
    const QByteArray text = writeObj(m, "t", {"header"}, "palette.mtl");
    ObjResult r = parseObj(text);
    CHECK(r.error.isEmpty());
    CHECK(r.byMaterial["Gold"].count() == m["Gold"].count());
    CHECK(r.byMaterial["Pipe"].count() == m["Pipe"].count());
    float maxErr = 0;
    for (size_t i = 0; i < m["Pipe"].data.size(); ++i) maxErr = std::max(maxErr, std::fabs(m["Pipe"].data[i] - r.byMaterial["Pipe"].data[i]));
    CHECK(maxErr < 1e-4f);
}

static void testMtl() {
    auto m = parseMtl("newmtl Paint\nKd 0.5 0.25 0.125\nNs 250\nPr 0.3\nPm 0.7\nmap_Kd -bm 1 tex/paint.png\nnewmtl Glow\nKe 1 2 3\n");
    CHECK(m.size() == 2);
    CHECK(near(m["Paint"].kd, {0.5f, 0.25f, 0.125f}));
    CHECK(std::fabs(m["Paint"].pr - 0.3f) < 1e-6f && std::fabs(m["Paint"].pm - 0.7f) < 1e-6f);
    CHECK(m["Paint"].mapKd == "tex/paint.png");
    CHECK(near(m["Glow"].ke, {1, 2, 3}));
}

static void testJoints() {
    Joint r;
    r.type = JointType::Revolute;
    r.axis = {1, 0, 0};
    r.pivot = {0, 0, 1};
    CHECK(near(r.transform(90).map(QVector3D(0, 1, 1)), {0, 0, 2}));   // about the pivot
    r.min = -10; r.max = 10;
    CHECK(near(r.transform(90).map(QVector3D(0, 1, 1)), QVector3D(0, std::cos(10 * 3.14159265f / 180), 1 + std::sin(10 * 3.14159265f / 180))));
    Joint p;
    p.type = JointType::Prismatic;
    p.axis = {0, 0, -2};
    p.scale = 4;
    CHECK(near(p.transform(0.5).map(QVector3D(1, 0, 0)), {1, 0, -2}));
    Joint s;
    s.type = JointType::Stretch;
    s.axis = {1, 0, 0};
    CHECK(near(s.transform(0.25).map(QVector3D(4, 1, 1)), {1, 1, 1}));
}

static void testLibrary() {
    Library lib;
    const bool ok = lib.load(SJ_ASSET_DIR);
    for (const QString& e : lib.errors()) std::printf("  error: %s\n", qPrintable(e));
    for (const QString& w : lib.warnings()) std::printf("  warning: %s\n", qPrintable(w));
    CHECK(ok);
    CHECK(lib.warnings().isEmpty());
    CHECK(lib.ships().size() == 8);   // seven hulls and the fuel depot
    CHECK(lib.ship("depot") && !lib.ship("depot")->def->flyable);
    for (const char* id : {"metis", "amalthea", "thebe", "adrastea", "himalia", "carme", "elara"}) {
        const ShipModel* s = lib.ship(id);
        CHECK(s);
        if (!s) continue;
        CHECK(s->triangles > 1000);
        CHECK(s->skins.size() == 3);   // as built, worn, livery
        CHECK(s->radius > 3 && s->radius < 30);
        std::printf("  %-9s %-24s %6d triangles, %2zu groups, %2zu nodes, radius %.1f m\n", id, qPrintable(s->def->name),
                    s->triangles, s->groups.size(), s->nodes.size(), s->radius);
    }
    const ShipModel* m = lib.ship("metis");
    if (m) {
        CHECK(m->def->flyable);
        for (const char* ch : {"gimbal.pitch", "gimbal.yaw", "gimbal.roll", "radiator.extension"}) CHECK(m->channelIndex(ch) >= 0);
        // body, outer, yaw, pod, struts x2, collectors x2, the controls (stick pitch, roll, twist and the throttle), and the
        // resupply boom's nine (two swivels, two bends, four tubes, the coupling's roll), and the carriage's sled
        CHECK(m->groups.size() == 22);
        for (const char* ch : {"control.pitch", "control.roll", "control.yaw", "control.throttle"}) CHECK(m->channelIndex(ch) >= 0);
        int displays = 0, exterior = 0, firstPerson = 0, pilot = 0;
        for (const auto& g : m->groups)
            for (const Piece& p : g.pieces) {
                if (lib.materials()[size_t(p.material)].display >= 0) { ++displays; CHECK(p.vis == Vis::Interior); }
                if (p.vis == Vis::Exterior) ++exterior;
                if (p.vis == Vis::FirstPerson) ++firstPerson;   // the pilot's arms, from the seat only
                if (p.vis == Vis::Pilot) ++pilot;               // the whole pilot, for the hangar and the chase view
            }
        CHECK(firstPerson > 0 && pilot > 0);
        CHECK(displays == 4);   // systems, ship diagram, navigation, status console
        CHECK(exterior >= 1);   // pod glass
        // Posing: the collector slides out with the radiator channel.
        std::vector<QMatrix4x4> out;
        std::vector<double> ch = m->defaults();
        const int rad = m->channelIndex("radiator.extension");
        size_t gi = 0;
        for (size_t i = 0; i < m->groups.size(); ++i) if (m->groups[i].node == "radiator_collector_L") gi = i;
        ch[size_t(rad)] = 0; m->pose(QMatrix4x4(), ch, out);
        const QVector3D stowed = out[gi].map(QVector3D());
        ch[size_t(rad)] = 1; m->pose(QMatrix4x4(), ch, out);
        const QVector3D open = out[gi].map(QVector3D());
        CHECK(std::fabs(open.x() - stowed.x() - 4.5f) < 1e-3f);
        // Mirrored right-hand side: its collector moves the other way.
        for (size_t i = 0; i < m->groups.size(); ++i) if (m->groups[i].node == "radiator_collector_R") gi = i;
        ch[size_t(rad)] = 0; m->pose(QMatrix4x4(), ch, out);
        const float r0 = out[gi].map(QVector3D()).x();
        ch[size_t(rad)] = 1; m->pose(QMatrix4x4(), ch, out);
        CHECK(std::fabs(out[gi].map(QVector3D()).x() - r0 + 4.5f) < 1e-3f);
        // Skins remap Hull to a textured material.
        const int hull = lib.material("Hull");
        const auto& worn = m->skins[1];
        CHECK(worn.remap.size() == lib.materials().size());
        CHECK(worn.remap[size_t(hull)] != hull);
        CHECK(!lib.materials()[size_t(worn.remap[size_t(hull)])].texture.isEmpty());
    }
}

// A contributor's part: custom .mtl material with a texture, plus a ship that uses it, a skin, and errors.
// The folder layout: a part is parts/<family>/<component>/part.json with its meshes beside it; its id is the
// folder path. Nested families work, a mismatched "id" is caught, and relative asset paths resolve.
static void testFolderLayout() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    put("palette.json", R"({"materials": [{"name": "Hull", "color": "#808080"}]})");
    put("parts/cockpit/gimbal/pod/mesh.obj", "v 0 0 0\nv 1 0 0\nv 0 0 1\nusemtl Hull\nf 1 2 3\n");
    put("parts/cockpit/gimbal/pod/part.json", R"({"format": "sj-part/1", "id": "cockpit/gimbal/pod", "name": "Pod",
        "geometry": [{"mesh": "mesh.obj"}], "sockets": [{"id": "gun", "type": "weapon", "pos": [0, 1, 0]}]})");
    put("parts/weapons/coil-gun/part.json", R"({"format": "sj-part/1", "name": "Coil gun", "attach": "weapon",
        "geometry": [{"shape": "box", "size": [0.2, 0.2, 2], "material": "Hull"}]})");
    put("ships/pod.ship.json", R"({"format": "sj-ship/1", "id": "pod", "name": "Pod",
        "nodes": [{"id": "pod", "part": "cockpit/gimbal/pod"}, {"id": "gun", "parent": "pod", "part": "weapons/coil-gun", "socket": "gun"}]})");
    Library lib;
    const bool ok = lib.load(tmp.path());
    for (const QString& e : lib.errors()) std::printf("  error: %s\n", qPrintable(e));
    CHECK(ok && lib.ship("pod") && lib.ship("pod")->groups.size() == 1);
    // A relative root (as with --assets assets) gives the same ids
    {
        const QString cwd = QDir::currentPath();
        QDir::setCurrent(QFileInfo(tmp.path()).path());
        Library rel;
        CHECK(rel.load(QFileInfo(tmp.path()).fileName()) && rel.ship("pod"));
        QDir::setCurrent(cwd);
    }
    // An "id" that disagrees with the folder is an error naming both
    put("parts/weapons/coil-gun/part.json", R"({"format": "sj-part/1", "id": "weapons/coilgun", "name": "Coil gun",
        "geometry": [{"shape": "box", "size": [0.2, 0.2, 2], "material": "Hull"}]})");
    Library bad;
    CHECK(!bad.load(tmp.path()));
    bool idErr = false;
    for (const QString& e : bad.errors()) idErr |= e.contains("weapons/coilgun") && e.contains("weapons/coil-gun");
    CHECK(idErr);
    // A "nozzle" spec that isn't a boolean is an error (a number read as false, and the drive went missing)
    QDir(tmp.filePath("parts/weapons/coil-gun")).removeRecursively();
    put("parts/thruster/numbered/part.json", R"({"format": "sj-part/1", "name": "Numbered nozzle", "specs": {"mass_kg": 10, "nozzle": 1},
        "geometry": [{"shape": "box", "size": [0.2, 0.2, 0.2], "material": "Hull"}]})");
    Library num;
    CHECK(!num.load(tmp.path()));
    bool nozErr = false;
    for (const QString& e : num.errors()) nozErr |= e.contains("thruster/numbered") && e.contains("nozzle");
    CHECK(nozErr);
}

// The ship map ("components"): read in order with its loops; an unknown node or kind, a repeated id, or a damageable
// component without nodes or an outline is an error. The Metis has one.
static void testComponents() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    put("palette.json", R"({"materials": [{"name": "Hull", "color": "#808080"}]})");
    put("parts/hull/box/part.json", R"({"format": "sj-part/1", "name": "Box", "geometry": [{"shape": "box", "size": [1, 1, 1], "material": "Hull"}]})");
    auto ship = [&](const QByteArray& components) {
        put("ships/box.ship.json", R"({"format": "sj-ship/1", "id": "box", "name": "Box", "nodes": [{"id": "a", "part": "hull/box"},
            {"id": "b", "parent": "a", "part": "hull/box", "pos": [0, 0, 2]}], "components": )" + components + "}");
    };
    ship(R"([{"id": "core", "kind": "core", "nodes": ["a"], "damageable": true,
              "outline": [[[-1, -1], [1, -1], [1, 1], [-1, 1]], [[-0.5, -0.5], [0.5, -0.5], [0, 0.5]]]},
             {"id": "frame", "kind": "structure", "nodes": ["b"]}])");
    Library lib;
    CHECK(lib.load(tmp.path()));
    const ShipModel* m = lib.ship("box");
    CHECK(m && m->def->components.size() == 2);
    if (m && m->def->components.size() == 2) {
        const ComponentDef& c = m->def->components[0];
        CHECK(c.id == "core" && c.kind == "core" && c.damageable && c.nodes == QStringList{"a"});
        CHECK(c.outline.size() == 2 && c.outline[0].size() == 4 && c.outline[1][2] == QPointF(0, 0.5));
        CHECK(!m->def->components[1].damageable && m->def->components[1].outline.empty());
    }
    auto fails = [&](const QByteArray& components, const char* word) {
        ship(components);
        Library bad;
        const bool ok = bad.load(tmp.path());
        bool named = false;
        for (const QString& e : bad.errors()) named |= e.contains(word);
        return !ok && named;
    };
    CHECK(fails(R"([{"id": "x", "kind": "core", "nodes": ["nope"]}])", "nope"));
    CHECK(fails(R"([{"id": "x", "kind": "engine", "nodes": ["a"]}])", "kind"));
    CHECK(fails(R"([{"id": "x", "kind": "core", "nodes": ["a"]}, {"id": "x", "kind": "tank", "nodes": ["b"]}])", "two components"));
    CHECK(fails(R"([{"id": "x", "kind": "core", "nodes": ["a"], "damageable": true}])", "outline"));
    CHECK(fails(R"([{"id": "x", "kind": "core", "nodes": ["a"], "outline": [[[0, 0], [1, 0]]]}])", "3 points"));
    // The Metis: every damageable component has nodes and an outline (the loader's check), ids are unique
    Library game;
    CHECK(game.load(SJ_ASSET_DIR));
    const ShipModel* metis = game.ship("metis");
    CHECK(metis && metis->def->components.size() >= 20);
}

// "opacity" in the palette makes a material glass; out of range is an error
static void testGlass() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto load = [&](Library& lib, const QByteArray& opacity) {
        QFile f(tmp.filePath("palette.json"));
        if (f.open(QIODevice::WriteOnly)) f.write(R"({"materials": [{"name": "Hull", "color": "#808080"}, {"name": "Tint", "color": "#101010", "opacity": )" + opacity + "}]}");
        f.close();
        lib.load(tmp.path());
        return lib.errors().filter("opacity").isEmpty();
    };
    Library lib, none, over;
    CHECK(load(lib, "0.65"));
    bool seen = false;
    for (const Material& m : lib.materials()) {
        if (m.name == "Hull") CHECK(!m.glass());
        if (m.name == "Tint") { seen = true; CHECK(m.glass() && std::abs(m.opacity - 0.65f) < 1e-6f); }
    }
    CHECK(seen);
    CHECK(!load(none, "0"));
    CHECK(!load(over, "1.5"));
}

static void testContributedPart() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    put("palette.json", R"({"materials": [{"name": "Hull", "color": "#808080"}, {"name": "Copper", "color": "#a2643b", "metal": 0.9}]})");
    put("parts/acme/wing.obj", "mtllib wing.mtl\nv 0 0 0\nv 1 0 0\nv 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n"
                               "usemtl ScorchedPaint\nf 1/1 2/2 3/3\nusemtl Copper\nf 1 3 2\n");
    put("parts/acme/wing.mtl", "newmtl ScorchedPaint\nKd 0.8 0.1 0.1\nPr 0.6\nPm 0.1\nmap_Kd textures/scorch.png\n");
    QImage img(4, 4, QImage::Format_RGB888); img.fill(Qt::gray);
    QDir().mkpath(tmp.filePath("parts/acme/textures"));
    img.save(tmp.filePath("parts/acme/textures/scorch.png"));
    put("parts/acme/wing.part.json", R"({"format": "sj-part/1", "name": "Wing", "attach": "wing.root",
        "geometry": [{"mesh": "wing.obj"}, {"shape": "box", "size": [1, 1, 1], "material": "Hull", "pos": [0, 2, 0]}],
        "sockets": [{"id": "tip", "type": "light.nav", "pos": [1, 0, 0]}]})");
    put("parts/acme/body.part.json", R"({"format": "sj-part/1", "name": "Body",
        "geometry": [{"shape": "cylinder", "r": 0.5, "length": 3, "material": "Hull"}],
        "sockets": [{"id": "wing", "type": "wing.root", "pos": [0.5, 0, 0]}, {"id": "odd", "type": "gun", "pos": [0, 1, 0]}]})");
    put("ships/kite.ship.json", R"({"format": "sj-ship/1", "id": "kite", "name": "Kite",
        "channels": [{"name": "wing.fold", "min": 0, "max": 90, "default": 0}],
        "skins": [{"id": "clean", "name": "Clean", "swap": {"ScorchedPaint": "Hull"}}],
        "nodes": [{"id": "body", "part": "acme/body"},
                  {"id": "wing_L", "parent": "body", "part": "acme/wing", "socket": "wing",
                   "joint": {"type": "revolute", "axis": [0, 0, 1], "channel": "wing.fold"}},
                  {"id": "wing_R", "parent": "body", "part": "acme/wing", "socket": "wing", "mirror": "x"},
                  {"id": "wing_odd", "parent": "body", "part": "acme/wing", "socket": "odd"}]})");
    Library lib;
    const bool ok = lib.load(tmp.path());
    for (const QString& e : lib.errors()) std::printf("  error: %s\n", qPrintable(e));
    CHECK(ok);
    const int custom = lib.material("acme/wing/ScorchedPaint");
    CHECK(custom >= 0);
    if (custom >= 0) {
        const Material& m = lib.materials()[size_t(custom)];
        CHECK(near(m.color, {0.8f, 0.1f, 0.1f}));
        CHECK(std::fabs(m.rough - 0.6f) < 1e-6f);
        CHECK(m.texture.endsWith("textures/scorch.png"));
    }
    const ShipModel* k = lib.ship("kite");
    CHECK(k && k->groups.size() == 2);   // body (with the fixed wings) and the folding wing
    CHECK(k && k->skins.size() == 2 && k->skins[1].remap[size_t(custom)] == lib.material("Hull"));
    // The socket type mismatch (gun vs wing.root) is a warning, not an error.
    CHECK(lib.warnings().size() == 1 && lib.warnings()[0].contains("wing_odd"));

    // Broken references are reported with the file and node.
    put("ships/bad.ship.json", R"({"id": "bad", "nodes": [{"id": "a", "part": "acme/nope"}, {"id": "b", "parent": "zz"}]})");
    Library bad;
    CHECK(!bad.load(tmp.path()));
    bool partErr = false, parentErr = false;
    for (const QString& e : bad.errors()) {
        partErr |= e.contains("bad.ship.json") && e.contains("acme/nope");
        parentErr |= e.contains("parent \"zz\"");
    }
    CHECK(partErr && parentErr);
}

// Local asset folders laid over the built-in ones (phase 5d): an overlay's ship replaces the base's by id, and a new ship
// can use base parts. A ship id twice within one folder is still an error; across folders it's a replacement.
static void testOverlayFolders() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    QFile thebe(QString(SJ_ASSET_DIR) + "/ships/thebe.ship.json");
    CHECK(thebe.open(QIODevice::ReadOnly));
    QByteArray t = thebe.readAll();
    QFile wear(QString(SJ_ASSET_DIR) + "/ships/skins/wear.png");   // skin textures are found beside the ship file
    CHECK(wear.open(QIODevice::ReadOnly));
    const QByteArray png = wear.readAll();
    for (const char* d : {"over", "dup"}) put(QString(d) + "/ships/skins/wear.png", png);
    put("over/ships/thebe.ship.json", t.replace("\"name\": \"SJ-3 Thebe\"", "\"name\": \"Thebe Mk2\""));   // same id, new name
    put("over/ships/kestrel.ship.json", t.replace("\"id\": \"thebe\"", "\"id\": \"kestrel\""));        // a new hull on base parts
    Library lib;
    const bool ok = lib.load(SJ_ASSET_DIR, {tmp.filePath("over")});
    for (const QString& e : lib.errors()) std::printf("  error: %s\n", qPrintable(e));
    CHECK(ok);
    CHECK(lib.ship("thebe") && lib.ship("thebe")->def->name == "Thebe Mk2");
    CHECK(lib.ship("kestrel") && lib.ship("metis"));
    CHECK(lib.ships().size() == 9);

    put("dup/ships/a.ship.json", t);
    put("dup/ships/b.ship.json", t);   // kestrel twice in one folder
    Library dup;
    CHECK(!dup.load(SJ_ASSET_DIR, {tmp.filePath("dup")}));
    Library missing;
    CHECK(!missing.load(SJ_ASSET_DIR, {tmp.filePath("nowhere")}));
}

// Interference: an arm that swings through a post is found (in some poses, not all); moved clear, nothing is
static void testInterference() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    put("t/parts/t/block/part.json", R"({"format": "sj-part/1", "id": "t/block", "name": "Block", "category": "structure",
        "geometry": [{"shape": "box", "material": "Hull", "size": [1, 1, 1]}]})");
    put("t/parts/t/arm/part.json", R"({"format": "sj-part/1", "id": "t/arm", "name": "Arm", "category": "structure",
        "geometry": [{"shape": "box", "material": "Hull", "size": [0.2, 0.2, 3], "pos": [0, 0, 1.5]}]})");
    auto ship = [](const char* id, const char* postPos) {
        return QByteArray(R"({"format": "sj-ship/1", "id": ")") + id + R"(", "name": "T",
            "channels": [{"name": "swing", "min": -90, "max": 90, "default": 0}],
            "nodes": [{"id": "root", "part": "t/block"},
                      {"id": "post", "parent": "root", "part": "t/block", "pos": )" + postPos + R"(},
                      {"id": "arm", "parent": "root", "part": "t/arm",
                       "joint": {"type": "revolute", "axis": [0, 1, 0], "channel": "swing", "min": -90, "max": 90}}]})";
    };
    put("t/ships/hits.ship.json", ship("hits", "[2, 0, 0]"));     // at swing 90 the arm lies along +X, through the post
    put("t/ships/clear.ship.json", ship("clear", "[0, 3, 0]"));   // above the arm's sweep
    Library lib;
    const bool ok = lib.load(SJ_ASSET_DIR, {tmp.filePath("t")});
    for (const QString& e : lib.errors()) std::printf("  error: %s\n", qPrintable(e));
    CHECK(ok);
    const ShipModel* hits = lib.ship("hits");
    const ShipModel* clear = lib.ship("clear");
    CHECK(hits && clear);
    if (!hits || !clear) return;
    const auto found = findInterference(lib, *hits);
    CHECK(found.size() == 1);   // root-post and root-arm are mounted on each other: not counted
    if (found.size() == 1) {
        CHECK((found[0].a == "post" && found[0].b == "arm") || (found[0].a == "arm" && found[0].b == "post"));
        CHECK(found[0].poses == 1 && found[0].of == 5);   // swing -90, -45, 0, 45, 90: only at 90
    }
    CHECK(findInterference(lib, *clear).empty());
}

// The pilot's eye is given in the cockpit's frame: the Amalthea's sits 2.55 m up its pod, wherever the pod is mounted
static void testEyeInCockpitFrame() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    const ShipModel* m = lib.ship("amalthea");
    CHECK(m);
    if (!m) return;
    sj::ShipSpec s;
    QStringList problems;
    CHECK(buildShipSpec(lib, *m, s, problems));
    QVector3D pod;
    for (const ShipModel::NodeInfo& n : m->nodes) if (n.id == "pod") pod = n.inGroup.map(QVector3D(0, 0.25f, 2.55f));
    CHECK(std::fabs(s.eye.x - pod.x()) < 1e-4 && std::fabs(s.eye.y - pod.y()) < 1e-4 && std::fabs(s.eye.z - pod.z()) < 1e-4);
    CHECK(pod.z() > 3);   // the pod is in the nose, well forward of the root
}

// Cockpit screens: the surfaces display tasks are drawn on. The Metis declares four, each backed by a Display<n>
// material its model uses; a ship file that gives two screens one display is an error.
// Hangar shots: a still shot, a moving one (seconds default 3), "eye" as the point looked at, and bad values refused
// The view from the seat: the Thebe's open canopy sees most of the forward half; a ray straight into the hull is blocked.
static void testCockpitView() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    const ShipModel* m = lib.ship("thebe");
    CHECK(m);
    if (!m) return;
    sj::ShipSpec s;
    QStringList problems;
    CHECK(buildShipSpec(lib, *m, s, problems));
    const QVector3D eye(float(s.eye.x), float(s.eye.y), float(s.eye.z));
    const CockpitView v = cockpitView(lib, *m, eye, 0);
    CHECK(v.clear.size() == 360);
    CHECK(v.forward >= 140 && v.forward <= 180);
    CHECK(v.clear[180]);                                    // dead ahead
    const CockpitRays rays(lib, *m, eye);
    CHECK(rays.blocked(CockpitRays::dir(0, -89)));          // straight down into the seat and hull
    CHECK(near(CockpitRays::dir(90, 0), {1, 0, 0}));        // +x is left
}

// Refuelling ports (roadmap 2a): every flyable hull carries a fuel probe; the Carme's drogue is measured with the boom
// lowered and extended (well below and aft of the truss, facing aft and down), with its line length and flow rate.
static void testFuelPorts() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    for (const ShipModel* m : lib.ships()) {
        if (!m->def->flyable) continue;
        sj::ShipSpec s;
        QStringList problems;
        CHECK(buildShipSpec(lib, *m, s, problems));
        int probes = 0;
        for (const sj::Port& p : s.ports) probes += p.type == sj::Port::Type::Fuel;
        if (probes != 1) std::printf("FAIL %s has %d fuel probes\n", qPrintable(m->def->id), probes);
        CHECK(probes == 1);
    }
    const ShipModel* c = lib.ship("carme");
    CHECK(c);
    if (!c) return;
    sj::ShipSpec s;
    QStringList problems;
    CHECK(buildShipSpec(lib, *c, s, problems));
    const sj::Port* drogue = nullptr;
    for (const sj::Port& p : s.ports) if (p.type == sj::Port::Type::FuelSupply) drogue = &p;
    CHECK(drogue);
    if (!drogue) return;
    std::printf("  carme coupling out at (%.2f %.2f %.2f)\n", drogue->pos.x, drogue->pos.y, drogue->pos.z);
    CHECK(drogue->pos.y < -9 && drogue->pos.z < -15);     // the boom out (lowered, telescope at 75%); stowed it lies along the truss
    CHECK(drogue->dir.y < -0.3 && drogue->dir.z < -0.7);
    CHECK(drogue->reach == 20 && drogue->rate == 25);
    // The depot: a station (no drives needed), its boom hanging underneath facing down, all its water to give
    const ShipModel* d = lib.ship("depot");
    CHECK(d);
    if (!d) return;
    sj::ShipSpec ds;
    problems.clear();
    CHECK(buildShipSpec(lib, *d, ds, problems));
    CHECK(ds.station && ds.cargoWater == ds.propMax && ds.propMax >= 70000);
    const sj::Port* hose = nullptr;
    for (const sj::Port& p : ds.ports) if (p.type == sj::Port::Type::FuelSupply) hose = &p;
    CHECK(hose && hose->reach == 20 && hose->rate == 40 && hose->dir.y < -0.99 && hose->pos.y < -16);   // telescope at 75%
}

// The resupply boom: the core's chain puts the coupling's face exactly where the assembled mesh does, for random poses
// on every ship with a boom; the solver reaches a point in front of the Metis, aimed; out of reach it falls short and says
// by how much.
static void testResupplyBoom() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    int booms = 0;
    for (const ShipModel* m : lib.ships()) {
        sj::ShipSpec s;
        QStringList problems;
        buildShipSpec(lib, *m, s, problems);
        if (!s.boom.present()) continue;
        ++booms;
        const sj::BoomSpec& b = s.boom;
        int faceNode = -1;
        for (size_t i = 0; i < m->nodes.size(); ++i) if (m->nodes[i].id == "boom_coupling") faceNode = int(i);
        CHECK(faceNode >= 0);
        if (faceNode < 0) continue;
        const Socket* face = lib.part(m->nodes[size_t(faceNode)].part)->socket("face");
        double worst = 0;
        unsigned seed = 7;
        auto rnd = [&] { seed = seed * 1103515245u + 12345u; return double((seed >> 8) & 0xffff) / 65535.0; };
        for (int t = 0; t < 40; ++t) {
            sj::BoomPose c;
            for (int k = 0; k < sj::kBoomChannels; ++k) c[size_t(k)] = b.lo[size_t(k)] + (b.hi[size_t(k)] - b.lo[size_t(k)]) * rnd();
            std::vector<double> ch = m->defaults();
            for (int k = 0; k < sj::kBoomChannels; ++k) { const int i = m->channelIndex(sj::boomChannelName(k)); if (i >= 0) ch[size_t(i)] = c[size_t(k)]; }
            // The core's chain is rooted with the carriage out (the boom moves only then): pose the mesh the same way
            if (const int ci = m->channelIndex(sj::kCarriageChannel); ci >= 0) ch[size_t(ci)] = m->def->channels[size_t(ci)].max;
            std::vector<QMatrix4x4> g;
            m->pose(QMatrix4x4(), ch, g);
            const QMatrix4x4 F = g[size_t(m->nodes[size_t(faceNode)].group)] * m->nodes[size_t(faceNode)].inGroup * face->xf;
            const sj::Frame f = sj::boomFace(b, c);
            const QVector3D mp = F.map(QVector3D()), mz = F.mapVector({0, 0, 1});
            worst = std::max({worst, sj::norm(f.p - sj::Vec3{mp.x(), mp.y(), mp.z()}), sj::norm(f.q.rotate({0, 0, 1}) - sj::Vec3{mz.x(), mz.y(), mz.z()})});
        }
        const sj::Frame st = sj::boomFace(b, b.stowed), out = sj::boomFace(b, b.out);
        std::printf("  %s boom: core vs mesh within %.2g; face stowed (%.2f %.2f %.2f), out (%.2f %.2f %.2f) facing (%.2f %.2f %.2f); telescope %.2f m\n",
                    qPrintable(m->def->id), worst, st.p.x, st.p.y, st.p.z, out.p.x, out.p.y, out.p.z, s.ports[size_t(b.port)].dir.x,
                    s.ports[size_t(b.port)].dir.y, s.ports[size_t(b.port)].dir.z, b.extLength);
        CHECK(worst < 1e-4);
        if (m->def->id == "metis") {
            // out: facing straight ahead, on the centreline in front of the pod (0.8 m above the eye, 3.5 m ahead)
            CHECK(out.q.rotate({0, 0, 1}).z > 0.999 && std::fabs(out.p.x) < 0.01 && std::fabs(out.p.y - 0.8) < 0.01 && std::fabs(out.p.z - 3.5) < 0.01);
            // Reach a point half a metre off the out pose, aimed 10 degrees off ahead
            sj::BoomPose c = b.out;
            const sj::Vec3 target = out.p + sj::Vec3{-0.4, 0.2, -0.3};
            const sj::Vec3 aim = sj::normalized(sj::Vec3{std::sin(10 * sj::kDeg), 0, std::cos(10 * sj::kDeg)});
            double miss = 1;
            for (int k = 0; k < 6 && miss > 1e-3; ++k) miss = sj::boomSolve(b, c, target, aim);
            const sj::Frame got = sj::boomFace(b, c);
            const double aimErr = std::acos(std::min(1.0, sj::dot(got.q.rotate({0, 0, 1}), aim))) / sj::kDeg;
            std::printf("  metis solve: %.4f m short, aim %.2f deg off (swivel %.1f bend %.1f ext %.3f tip %.1f %.1f)\n", miss, aimErr, c[0], c[1], c[2], c[3], c[4]);
            CHECK(miss < 0.005 && aimErr < 0.5);
            sj::BoomPose far = b.out;
            const double shortBy = sj::boomSolve(b, far, out.p + sj::Vec3{0, 0, 8}, {0, 0, 1}, 20);
            // Fully extended and short by about the distance the straight boom can't cover from its shoulder
            const double straightShort = sj::norm(out.p + sj::Vec3{0, 0, 8} - sj::boomMount(b)) - sj::boomStraightReach(b, 1);
            std::printf("  metis 8 m ahead of out: %.2f m short (straight from the shoulder: %.2f)\n", shortBy, straightShort);
            CHECK(shortBy > straightShort - 0.5 && shortBy < 8 && far[sj::kExtension] > 0.99);
            // Roll: our coupling against one turned 180 about Y and then 50 degrees: the error is the 50, wrapped to the nearest petal
            const sj::Quat theirs = got.q * sj::Quat::fromAxisAngle({0, 1, 0}, sj::kPi) * sj::Quat::fromAxisAngle({0, 0, 1}, 50 * sj::kDeg);
            const double re = sj::boomRollError(got.q, theirs);
            sj::BoomPose r = c;
            r[sj::kTipRoll] += re;
            const double after = sj::boomRollError(sj::boomFace(b, r).q, theirs);
            std::printf("  roll: %.2f deg to turn, %.3f deg after turning\n", re, after);
            CHECK(std::fabs(std::fabs(re) - 50) < 0.5 || std::fabs(std::fabs(re) - 70) < 0.5);
            CHECK(std::fabs(after) < 0.05);
        }
    }
    CHECK(booms >= 3);
}

static void testShots() {
    QTemporaryDir tmp;
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    put("palette.json", R"({"materials": [{"name": "Hull", "color": "#808080"}]})");
    put("parts/pod/part.json", R"({"format": "sj-part/1", "name": "Pod", "geometry": [{"shape": "box", "size": [1, 1, 1], "material": "Hull"}]})");
    put("ships/pod.ship.json", R"({"format": "sj-ship/1", "id": "pod", "nodes": [{"id": "pod", "part": "pod"}],
        "shots": [{"id": "nose", "name": "The nose", "from": {"yaw": 10, "pitch": 5, "dist": 2, "look": [0, 0.5, 1]}},
                  {"id": "pan", "from": {"yaw": 0, "dist": 4, "look": "eye"}, "to": {"yaw": 60, "pitch": 20, "dist": 1.5, "look": "pod"}}]})");
    Library ok;
    CHECK(ok.load(tmp.path()));
    const ShipModel* pod = ok.ship("pod");
    CHECK(pod && pod->def && pod->def->shots.size() == 2);
    if (pod && pod->def && pod->def->shots.size() == 2) {
        const ShotDef& a = pod->def->shots[0];
        CHECK(a.name == "The nose" && a.seconds == 0 && a.from.dist == 2 && a.from.look == QVector3D(0, 0.5f, 1) && !a.from.eye);
        CHECK(a.to.yaw == a.from.yaw && a.to.dist == a.from.dist);   // a still shot holds
        const ShotDef& b = pod->def->shots[1];
        CHECK(b.name == "pan" && b.seconds == 3 && b.from.eye && !b.to.eye && b.to.node == "pod" && b.to.yaw == 60 && b.to.dist == 1.5);
    }
    put("ships/pod.ship.json", R"({"format": "sj-ship/1", "id": "pod", "nodes": [{"id": "pod", "part": "pod"}],
        "shots": [{"id": "a", "from": {"dist": 0.1, "pitch": 95, "look": [1, 2]}}, {"id": "c", "from": {"look": "nowhere"}}, {"id": "a", "from": {}, "to": {}, "seconds": 30}, {"id": "b"}]})");
    Library bad;
    CHECK(!bad.load(tmp.path()));
    bool dist = false, pitch = false, look = false, dup = false, secs = false, from = false, node = false;
    for (const QString& e : bad.errors()) {
        dist |= e.contains("\"dist\" must be 0.3-400");
        pitch |= e.contains("\"pitch\" must be -89 to 89");
        look |= e.contains("\"look\" must be");
        dup |= e.contains("two shots with this id");
        secs |= e.contains("\"seconds\" must be 0-20");
        from |= e.contains("needs a \"from\" camera");
        node |= e.contains("names no node \"nowhere\"");
    }
    CHECK(dist && pitch && look && dup && secs && from && node);
}

static void testScreens() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    const ShipModel* m = lib.ship("metis");
    CHECK(m && m->def);
    if (!m || !m->def) return;
    CHECK(m->def->screens.size() == 4);
    for (const ScreenDef& sc : m->def->screens) {
        bool used = false;
        for (const ShipModel::Group& g : m->groups)
            for (const Piece& pc : g.pieces) used |= lib.materials()[pc.material].display == sc.display;
        CHECK(used);
        CHECK(!sc.task.isEmpty());
    }
    bool top = false;
    for (const ScreenDef& sc : m->def->screens) top |= sc.id == "cockpit.top" && sc.display == 3 && sc.width == 1024 && sc.height == 192 && sc.task == "status";
    CHECK(top);

    QTemporaryDir tmp;
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    put("palette.json", R"({"materials": [{"name": "Hull", "color": "#808080"}]})");
    put("parts/pod/part.json", R"({"format": "sj-part/1", "name": "Pod", "geometry": [{"shape": "box", "size": [1, 1, 1], "material": "Hull"}]})");
    put("ships/pod.ship.json", R"({"format": "sj-ship/1", "id": "pod", "nodes": [{"id": "pod", "part": "pod"}],
        "screens": [{"id": "a", "display": 0}, {"id": "b", "display": 0}]})");
    Library bad;
    CHECK(!bad.load(tmp.path()));
    bool dupErr = false;
    for (const QString& e : bad.errors()) dupErr |= e.contains("already screen");
    CHECK(dupErr);

    // How the finished image is laid down: opacity 0-1 and brightness 0-4 (defaults 1), anything else refused
    for (const ScreenDef& sc : m->def->screens) CHECK(sc.opacity == 1 && sc.brightness == 1 && sc.power == "on");
    put("ships/pod.ship.json", R"({"format": "sj-ship/1", "id": "pod", "nodes": [{"id": "pod", "part": "pod"}],
        "screens": [{"id": "a", "display": 0, "opacity": 0.5, "brightness": 1.5, "transparent": true, "power": "hidden"}]})");
    Library look;
    CHECK(look.load(tmp.path()));
    const ShipModel* pod = look.ship("pod");
    CHECK(pod && pod->def && pod->def->screens.size() == 1);
    if (pod && pod->def && !pod->def->screens.empty()) {
        const ScreenDef& sc = pod->def->screens[0];
        CHECK(sc.opacity == 0.5 && sc.brightness == 1.5 && sc.transparent && sc.power == "hidden");
    }
    put("ships/pod.ship.json", R"({"format": "sj-ship/1", "id": "pod", "nodes": [{"id": "pod", "part": "pod"}],
        "screens": [{"id": "a", "display": 0, "opacity": 1.5, "brightness": 9, "power": "dim"}]})");
    Library range;
    CHECK(!range.load(tmp.path()));
    bool opErr = false, brErr = false, pwErr = false;
    for (const QString& e : range.errors()) {
        opErr |= e.contains("\"opacity\" must be 0-1");
        brErr |= e.contains("\"brightness\" must be 0-4");
        pwErr |= e.contains("\"power\" must be on, off or hidden");
    }
    CHECK(opErr && brErr && pwErr);
}

// The Metis as the game flies it, from its ship file (the new Metis of 2026-12-31). The code-built Metis in ShipDesign
// stays only for the core tests, so this checks the ship on its own terms: the same capacities and drive power as
// before (the balance of the game), its balance on the thrust line, RCS that can push and turn every way with no jet
// fired into the hull's length (none forward from the rear pods, none aft from the front ones), and clear lines of fire.
static void testMetisSpecFromData() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    const ShipModel* m = lib.ship("metis");
    CHECK(m);
    if (!m) return;
    sj::ShipSpec d;
    QStringList problems;
    CHECK(buildShipSpec(lib, *m, d, problems));
    for (const QString& p : problems) std::printf("    note: %s\n", qPrintable(p));
    const sj::ShipSpec& c = sj::metis::spec();
    CHECK(d.control == sj::ControlStyle::Gimbal);
    CHECK(d.propMax == c.propMax && d.jacketMax == c.jacketMax && d.jetPower == c.jetPower && d.radCapacity == c.radCapacity);
    CHECK(d.drives.size() == 2 && d.coilguns.muzzles.size() == 2 && d.repeaters.muzzles.size() == 2);
    const sj::MassProps full = sj::massProps(d, d.propMax, 1.0, {24, 24}), dry = sj::massProps(d, 0, 1.0, {24, 24});
    std::printf("    Metis: %.0f kg full, %.0f dry; inertia pitch/yaw/roll %.0f / %.0f / %.0f kg m^2; bound %.1f m; %zu RCS jets\n",
                full.mass, dry.mass, full.inertia.m[0][0], full.inertia.m[1][1], full.inertia.m[2][2], d.boundRadius, d.rcs.size());
    // Balance: the drives push along +Z, so the thrust line is their mean x, y. Up and down the centre of mass must be
    // within 5 cm of it: the two drives sit either side, so only the RCS can hold a pitch torque. Sideways, throttling one
    // drive against the other trims it, so 10 cm is allowed.
    sj::Vec3 line;
    for (const sj::Vec3& p : d.drives) line = line + p * (1.0 / double(d.drives.size()));
    for (const sj::MassProps* mp : {&full, &dry}) CHECK(std::fabs(mp->com.y - line.y) < 0.05 && std::fabs(mp->com.x - line.x) < 0.1);
    // RCS: some jet pushes along each axis both ways, and some jet turns the ship about each axis both ways
    for (int k = 0; k < 6; ++k) {
        sj::Vec3 ax; (k % 3 == 0 ? ax.x : k % 3 == 1 ? ax.y : ax.z) = k < 3 ? 1 : -1;
        bool push = false, turn = false;
        for (const sj::Thruster& t : d.rcs) {
            push |= sj::dot(t.force, ax) > 0.7;
            turn |= sj::dot(sj::cross(t.pos - full.com, t.force), ax) > 0.5;
        }
        CHECK(push && turn);
    }
    for (const sj::Thruster& t : d.rcs) {
        if (t.pos.z < full.com.z - 2) CHECK(t.force.z > -0.5);   // rear pods: no jet exhausting forward, along the hull
        if (t.pos.z > full.com.z + 2) CHECK(t.force.z < 0.5);    // front pods: none exhausting aft, into it
    }
    // The hull is the parts' surfaces: a line across the ship meets it; open space stays open; both repeaters' lines
    // straight ahead are clear of the ship
    auto crosses = [&](sj::Vec3 a, sj::Vec3 b) {
        for (double t = 0; t <= 1; t += 0.005) if (d.inHull(a + (b - a) * t, 1.0)) return true;
        return false;
    };
    CHECK(crosses({-8, line.y, 0}, {8, line.y, 0}));
    CHECK(!d.inHull(sj::Vec3{0, 5, 0}, 1.0));
    for (const sj::Vec3& mz : d.repeaters.muzzles) CHECK(!crosses(mz + sj::Vec3{0, 0, 0.3}, mz + sj::Vec3{0, 0, 25}));
    for (const sj::Vec3& mz : d.coilguns.muzzles) CHECK(!crosses(mz + sj::Vec3{0, 0, 0.3}, mz + sj::Vec3{0, 0, 25}));
}

// Every ship file builds a ShipSpec, or says what it lacks (printed: the hull clean-up list for roadmap item 1)
static void testAllShipSpecs() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    for (const ShipModel* m : lib.ships()) {
        sj::ShipSpec s;
        QStringList problems;
        const bool ok = buildShipSpec(lib, *m, s, problems);
        double mass = 0;
        if (ok) mass = sj::massProps(s, s.propMax, 1.0, std::vector<int>(s.coilguns.muzzles.size(), s.coilguns.rounds)).mass;
        std::printf("    %-9s %s  %6.0f kg  prop %5.0f kg  drives %zu (%.1f GW)  rcs %zu  guns %zu+%zu  ports %zu  fingerprint %016llx\n",
                    qPrintable(m->def->id), ok ? "builds" : "FAILS ", mass, s.propMax, s.drives.size(), s.jetPower / 1e9, s.rcs.size(),
                    s.repeaters.muzzles.size(), s.coilguns.muzzles.size(), s.ports.size(), (unsigned long long)sj::specFingerprint(s));
        if (ok) {   // the same file builds the same fingerprint every time (what lets two machines agree)
            sj::ShipSpec again;
            QStringList p2;
            buildShipSpec(lib, *m, again, p2);
            CHECK(sj::specFingerprint(again) == sj::specFingerprint(s));
        }
        if (ok && !s.drives.empty()) {   // the drives push +Z: how far their mean line misses the centre of mass, full and dry
            sj::Vec3 d{};
            for (const sj::Vec3& p : s.drives) d += p;
            d = d * (1.0 / double(s.drives.size()));
            const std::vector<int> ammo(s.coilguns.muzzles.size(), s.coilguns.rounds);
            const sj::Vec3 cf = sj::massProps(s, s.propMax, 0.0, ammo).com, ce = sj::massProps(s, 0, 0.0, ammo).com;
            std::printf("              thrust line: drives at x %.2f y %.2f; centre of mass full x %.2f y %.2f (off %.2f m), dry x %.2f y %.2f (off %.2f m)\n",
                        d.x, d.y, cf.x, cf.y, std::hypot(d.x - cf.x, d.y - cf.y), ce.x, ce.y, std::hypot(d.x - ce.x, d.y - ce.y));
        }
        for (const QString& p : problems) std::printf("              %s\n", qPrintable(p));
        if (m->def->flyable) CHECK(ok);   // a ship marked flyable must build
    }
}

// Every hull, built from its file, flies through the real flight computer in free space: a burn straight ahead reaches
// at least half its thrust/mass speed (governors may trim it) and burns propellant; then a 30-degree aim change settles
// (the pod for gimbal, the hull for fixed, the turret for turret) with nothing going non-finite.
static void testEveryHullFlies() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    const sj::Ship::GravityFn none = [](const sj::Vec3&) { return sj::Vec3{}; };
    for (const ShipModel* m : lib.ships()) {
        if (!m->def->flyable) continue;   // the depot never flies
        static std::vector<std::unique_ptr<sj::ShipSpec>> keep;   // Ship holds a pointer to its spec
        keep.push_back(std::make_unique<sj::ShipSpec>());
        QStringList problems;
        if (!buildShipSpec(lib, *m, *keep.back(), problems)) { CHECK(false); continue; }
        sj::Ship s(*keep.back());
        s.reset({}, {}, sj::Quat{});
        const double a0 = s.maxAccel(), p0 = s.prop;
        sj::Controls c;
        c.podTarget = s.qPod;
        c.thrustCmd = {0, 0, 1};
        for (int i = 0; i < 240 * 5; ++i) s.step(1.0 / 240, c, none);
        const double v = sj::norm(s.vel);
        c.thrustCmd = {};
        c.podTarget = s.qPod * sj::Quat::fromAxisAngle({0, 1, 0}, 30 * sj::kDeg);
        for (int i = 0; i < 240 * 8; ++i) s.step(1.0 / 240, c, none);
        const double err = std::acos(std::clamp(sj::dot(s.qPod.rotate({0, 0, 1}), c.podTarget.rotate({0, 0, 1})), -1.0, 1.0)) / sj::kDeg;
        std::printf("    %-9s %.1f g max: 5 s burn %.0f m/s (%.0f%% of max), %.0f kg used; aim error after 8 s %.2f deg\n", qPrintable(m->def->id),
                    a0 / 9.81, v, 100 * v / (a0 * 5), p0 - s.prop, err);
        CHECK(std::isfinite(v) && std::isfinite(err) && std::isfinite(s.q.w));
        CHECK(v > 0.5 * a0 * 5 && v < 1.05 * a0 * 5);
        CHECK(s.prop < p0);
        CHECK(err < 2.0);
    }
}

// Conformance (phase 5a): no hull is ever flagged when flown honestly. Each flies the whole qualification course while
// the host's checker watches its state stream (30 a second) and shots.
static void testConformanceEveryHull() {
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR));
    for (const ShipModel* m : lib.ships()) {
        if (!m->def->flyable) continue;
        sj::ShipSpec spec;
        QStringList problems;
        if (!buildShipSpec(lib, *m, spec, problems)) { CHECK(false); continue; }
        const sj::ShipSpec* reg = &sj::registerShipSpec(spec);   // registered specs live for the process
        const sj::ShipSpec& sp = *reg;
        const auto sc = sj::scenario::make("qualify");
        sj::World w;
        sj::scenario::freshWorld(w);
        w.ship.setSpec(sp);
        sj::nav::Autopilot ap;
        std::string why;
        CHECK(sc->setup(w, ap, why));
        sj::Conformance cf([&w](const sj::Vec3& p, double t) { return w.gravityAt(p, t); });
        int flags = 0, steps = 0, shots = 0;
        const double t0 = w.time;
        auto note = [&](const std::vector<sj::Violation>& v) {
            for (const sj::Violation& x : v) { ++flags; std::printf("    %s flagged: %s\n", sp.id.c_str(), x.detail.c_str()); }
        };
        while (!sc->finished(w, ap) && w.time - t0 < sc->maxSeconds()) {
            sj::Controls c;
            c.podTarget = w.ship.qPod;
            sc->pilot(w, c);
            w.step(1.0 / 240, c);
            sc->observe(w, ap);
            for (const sj::ShotEvent& e : w.outShots) if (e.owner == w.localId) { ++shots; note(cf.shot(*w.ship.spec, e)); }
            w.outShots.clear();
            if (++steps % 8 == 0) note(cf.state(*w.ship.spec, w.time, w.ship.bodyOrigin(), w.ship.vel, w.ship.q, w.ship.qPod, w.self.alive));
        }
        std::printf("    %-9s course %.0f s, %d shots, %d flags (envelope %.0f m/s^2)\n", sp.id.c_str(), w.time - t0, shots, flags,
                    sj::Conformance::maxAccel(sp));
        CHECK(flags == 0);
    }
}

// Ship packages (phase 5c): a modified hull from a local folder packs, unpacks and loads to the same fingerprint; bad
// paths, a false fingerprint and a hull over the budgets are refused; every built-in hull fits the budgets.
static void testShipPackages() {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    auto put = [&](const QString& rel, const QByteArray& data) {
        const QString path = tmp.filePath(rel);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    QFile src(QString(SJ_ASSET_DIR) + "/ships/thebe.ship.json");
    CHECK(src.open(QIODevice::ReadOnly));
    QByteArray t = src.readAll();
    t.replace("\"id\": \"thebe\"", "\"id\": \"kestrel\"").replace("\"name\": \"SJ-3 Thebe\"", "\"name\": \"Kestrel\"");
    put("local/ships/kestrel.ship.json", t);
    QFile wear(QString(SJ_ASSET_DIR) + "/ships/skins/wear.png");
    CHECK(wear.open(QIODevice::ReadOnly));
    put("local/ships/skins/wear.png", wear.readAll());
    Library lib;
    CHECK(lib.load(SJ_ASSET_DIR, {tmp.filePath("local")}));
    const ShipModel* k = lib.ship("kestrel");
    CHECK(k != nullptr);
    if (!k) return;
    sj::ShipSpec spec;
    QStringList problems;
    CHECK(buildShipSpec(lib, *k, spec, problems));
    const quint64 fp = sj::specFingerprint(spec);
    QByteArray pkg;
    QString why;
    CHECK(packShip(lib, "kestrel", fp, pkg, why));
    PackageInfo info;
    CHECK(readPackageInfo(pkg, info, why));
    std::printf("    kestrel package: %d files, %.1f MB unpacked, %.1f MB packed\n", info.files, info.bytes / 1048576.0, pkg.size() / 1048576.0);
    CHECK(info.shipId == "kestrel" && info.fingerprint == fp);
    CHECK(unpackShip(pkg, tmp.filePath("cache/a"), info, why));
    CHECK(!unpackShip(pkg, tmp.filePath("cache/a"), info, why));   // not over an existing one
    Library pl;
    sj::ShipSpec got;
    const bool loaded = loadPackage(SJ_ASSET_DIR, tmp.filePath("cache/a"), info, pl, got, why);
    if (!loaded) std::printf("  load: %s\n", qPrintable(why));
    CHECK(loaded && got.fingerprint == fp && got.name == "Kestrel");
    CHECK(budgetProblems(got, *pl.ship("kestrel"), info.bytes).isEmpty());
    // A false fingerprint: the package doesn't build to what its sender claims
    PackageInfo liar = info;
    liar.fingerprint ^= 1;
    Library l2; sj::ShipSpec s2;
    CHECK(!loadPackage(SJ_ASSET_DIR, tmp.filePath("cache/a"), liar, l2, s2, why) && why.contains("fingerprint"));
    // Hand-made packages with bad paths
    auto forge = [](const QString& path) {
        QByteArray b;
        QDataStream s(&b, QIODevice::WriteOnly);
        s.setVersion(QDataStream::Qt_6_0);
        s << quint32(0x534A504B) << quint16(1) << QString("x") << quint64(1) << quint32(2)
          << QString("ships/x.ship.json") << qCompress(QByteArray("{}")) << path << qCompress(QByteArray("evil"));
        return b;
    };
    for (const char* bad : {"../evil.json", "ships/../../evil.json", "/etc/evil.json", "parts/a/run.sh", "other/x.json", "ships//x.json"}) {
        PackageInfo i;
        CHECK(!readPackageInfo(forge(bad), i, why));
    }
    PackageInfo okInfo;
    CHECK(readPackageInfo(forge("parts/a/b.obj"), okInfo, why));
    CHECK(!readPackageInfo(QByteArray("not a package"), okInfo, why));
    // Budgets: every built-in hull fits; a 100 TW drive doesn't
    Library base;
    CHECK(base.load(SJ_ASSET_DIR));
    for (const ShipModel* m : base.ships()) {
        sj::ShipSpec s;
        QStringList pr;
        if (!buildShipSpec(base, *m, s, pr)) continue;
        const QStringList b = budgetProblems(s, *m, 4 << 20);
        for (const QString& x : b) std::printf("    %s over budget: %s\n", qPrintable(m->def->id), qPrintable(x));
        CHECK(b.isEmpty());
        if (m->def->id == "thebe") std::printf("    %s\n", qPrintable(packageSummary(s, *m, 4 << 20)));
    }
    sj::ShipSpec big = got;
    big.jetPower = 1e14;
    CHECK(!budgetProblems(big, *pl.ship("kestrel"), info.bytes).isEmpty());
}

int main() {
    testChamferBox();
    testObjParse();
    testObjRoundTrip();
    testMtl();
    testJoints();
    testLibrary();
    testGlass();
    testComponents();
    testContributedPart();
    testFolderLayout();
    testOverlayFolders();
    testScreens();
    testShots();
    testCockpitView();
    testFuelPorts();
    testResupplyBoom();
    testInterference();
    testEyeInCockpitFrame();
    testMetisSpecFromData();
    testAllShipSpecs();
    testEveryHullFlies();
    testConformanceEveryHull();
    testShipPackages();
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("All asset tests passed.\n");
    return 0;
}
