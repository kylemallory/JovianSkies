// Asset tests: OBJ/MTL parsing, joints, and every part and ship in assets/ loading cleanly.

#include "assets/Assembly.h"
#include "assets/Obj.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>

using namespace sj::asset;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool near(const QVector3D& a, const QVector3D& b, float tol = 1e-4f) { return (a - b).length() < tol; }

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
    CHECK(lib.ships().size() == 6);
    for (const char* id : {"metis", "amalthea", "thebe", "adrastea", "himalia", "carme"}) {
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
        CHECK(m->groups.size() == 8);   // body, outer, yaw, pod, struts x2, collectors x2
        int displays = 0, exterior = 0;
        for (const auto& g : m->groups)
            for (const Piece& p : g.pieces) {
                if (lib.materials()[size_t(p.material)].display >= 0) { ++displays; CHECK(p.vis == Vis::Interior); }
                if (p.vis == Vis::Exterior) ++exterior;
            }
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

// Cockpit screens: the surfaces display tasks are drawn on. The Metis declares four, each backed by a Display<n>
// material its model uses; a ship file that gives two screens one display is an error.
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

int main() {
    testObjParse();
    testObjRoundTrip();
    testMtl();
    testJoints();
    testLibrary();
    testContributedPart();
    testFolderLayout();
    testScreens();
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("All asset tests passed.\n");
    return 0;
}
