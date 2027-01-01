// Part forge tests: the language, fields, meshes and joints, and that every definition in tools/partforge/parts builds.
//   sj_forge_tests units | parts

#include "Export.h"
#include "Preview.h"

#include "assets/Assembly.h"
#include "assets/Obj.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

using namespace forge;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static QTemporaryDir* dir;
static QString write(const QString& name, const QByteArray& text) {
    QFile f(dir->filePath(name));
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size()) std::printf("FAIL: cannot write %s\n", qPrintable(name)), ++failures;
    return f.fileName();
}
static PartModel model(const QByteArray& text, BuildInputs in = {}) {
    Program p(in);
    p.load(write("t.forge", text));
    return p.build("t/p");
}
static QString errorOf(const QByteArray& text) { try { meshPart(model(text)); return "(no error)"; } catch (const std::exception& e) { return e.what(); } }
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

// Volume (a closed mesh facing out has the solid's own; one facing in, minus that) and edges with a side missing
static double volume(const MeshData& m, int* open = nullptr) {
    double v = 0;
    std::map<std::tuple<long, long, long>, int> ids;
    std::map<std::pair<int, int>, int> e;
    for (size_t i = 0; i + 23 < m.data.size(); i += 24) {
        QVector3D p[3]; int id[3];
        for (size_t k = 0; k < 3; ++k) {
            const float* d = &m.data[i + k * 8];
            p[k] = {d[0], d[1], d[2]};
            id[k] = ids.emplace(std::tuple(std::lround(d[0] * 1e6), std::lround(d[1] * 1e6), std::lround(d[2] * 1e6)), int(ids.size())).first->second;
        }
        v += double(QVector3D::dotProduct(p[0], QVector3D::crossProduct(p[1], p[2]))) / 6;
        for (int k = 0; k < 3; ++k) { ++e[{id[k], id[(k + 1) % 3]}]; --e[{id[(k + 1) % 3], id[k]}]; }
    }
    if (open) { *open = 0; for (const auto& [k, n] : e) *open += n > 0; }
    return v;
}
static MeshData all(const Built& b) { MeshData m; for (const auto& g : b.geo) for (const auto& [n, d] : g) m.append(d); return m; }
static Built body(const QByteArray& inside, const QByteArray& attrs = "detail=1.5mm") { return meshPart(model("part \"t/p\" { body Hull " + attrs + " { " + inside + " } }")); }

static void testLanguage() {
    const PartModel p = model("let a=2 # comment\npart \"t/p\" {\n param w=(a * 10mm)\n let v=((1, 2, 3) * 2mm + (0, 0, w))\n spec x=(v.z) y=if(a > 1, 5, 6) z=-3 s=(sin(30) - -1)\n body Hull { sphere r=(w) }\n}\n");
    CHECK(p.specs.size() == 4);
    // Figures and labels in a component count for the part that uses it; those of a part inside a part don't
    const PartModel m = model("component about { category cockpit; spec mass_kg=5 nozzles=2 }\npart \"t/p\" { use about; spec mass_kg=7; use \"t/q\" }\npart \"t/q\" { category weapon; spec mass_kg=9; block Hull size=(1, 1, 1) }");
    CHECK(m.category == "cockpit"); CHECK(m.specs.size() == 2 && m.specs[0].second.n[0] == 7 && m.specs[1].second.n[0] == 2);
    CHECK(near(p.specs[0].second.n[0], 0.026, 1e-9)); CHECK(p.specs[1].second.n[0] == 5); CHECK(p.specs[2].second.n[0] == -3); CHECK(near(p.specs[3].second.n[0], 1.5, 1e-9));
    // A spec can be text (in quotes) or a vector; a bare word that isn't a variable is a mistake
    const PartModel q = model("part \"t/p\" { spec port=\"fuel-supply\" pivot=(0, 1cm, 2) }");
    CHECK(q.specs[0].second.s == "fuel-supply"); CHECK(q.specs[1].second.t == Value::Vec && near(q.specs[1].second.n[1], 0.01, 1e-9));
    const PartModel b = model("part \"t/p\" { spec nozzle=true port=false }");   // the game reads a flag only as JSON true or false
    CHECK(b.specs[0].second.t == Value::Bool && b.specs[0].second.n[0] == 1); CHECK(b.specs[1].second.t == Value::Bool && b.specs[1].second.n[0] == 0);
    CHECK(errorOf("part \"t/p\" {\n spec mass_kg=heavy }").contains("t.forge:2"));
    // Mistakes are errors that name the line
    CHECK(errorOf("part \"t/p\" {\n body Hull {\n  sphere r=1 colour=2\n } }").contains("t.forge:3: sphere has no \"colour=\""));
    CHECK(errorOf("part \"t/p\" {\n body Hull { sphere r=wide } }").contains("t.forge:2"));
    CHECK(errorOf("part \"t/p\" { sphere r=1 }").contains("inside a body"));
    CHECK(errorOf("part \"t/p\" { use nothing }").contains("no component"));
    CHECK(errorOf("part \"t/p\" { body Hull { sphere r=5parsecs } }").contains("bad number"));
    CHECK(errorOf("part \"t/p\" { body Hull { cut { sphere r=1 } } }").contains("nothing here yet"));
    CHECK(errorOf("part \"t/p\" { body Hull { sphere r=1 at=@nowhere } }").contains("no anchor"));
    CHECK(errorOf("component c { use c }\npart \"t/p\" { use c }").contains("nested too deeply"));
}

static void testBodies() {
    int open = 0;
    const double pi = sj::kPi;
    // Volumes, closed surfaces, facing out
    CHECK(near(volume(all(body("sphere r=50mm")), &open), 4.0 / 3 * pi * 0.05 * 0.05 * 0.05, 1.5e-5)); CHECK(open == 0);
    CHECK(near(volume(all(body("box size=(100mm, 60mm, 40mm)")), &open), 2.4e-4, 2e-6)); CHECK(open == 0);
    CHECK(near(volume(all(body("box size=(100mm, 60mm, 40mm); cut { cylinder r=10mm length=100mm }")), &open), 2.4e-4 - pi * 1e-4 * 0.04, 3e-6)); CHECK(open == 0);
    CHECK(near(volume(all(body("capsule r=20mm from=(0, 0, 0) to=(0, 80mm, 0)")), &open), pi * 4e-4 * 0.08 + 4.0 / 3 * pi * 8e-6, 4e-6)); CHECK(open == 0);
    // A plain box needs only its twelve triangles, its corners exact
    const Built box = body("box size=(100mm, 60mm, 40mm)");
    CHECK(box.triangles <= 16);
    CHECK(near(box.hi.x(), 0.05, 2e-4) && near(box.lo.y(), -0.03, 2e-4));
    // A blend adds a fillet; a cut's blend takes the edge off
    const QByteArray cross = "cylinder r=10mm length=100mm; cylinder r=10mm length=100mm dir=(1, 0, 0) blend=";
    CHECK(volume(all(body(cross + "8mm"))) > volume(all(body(cross + "0"))) + 2e-6);
    // Normals agree with the faces, and a sphere's point from its centre
    const MeshData s = all(body("sphere r=50mm"));
    for (size_t i = 0; i < s.data.size(); i += 8) CHECK(QVector3D::dotProduct(QVector3D(s.data[i], s.data[i + 1], s.data[i + 2]).normalized(), {s.data[i + 3], s.data[i + 4], s.data[i + 5]}) > 0.98f);
    // The stated accuracy is real
    const Built t = body("sphere r=50mm; box size=(30mm, 30mm, 140mm) blend=10mm", "detail=1.5mm tolerance=0.4mm");
    CHECK(t.stats[0].deviation < 0.0006); CHECK(t.stats[0].open == 0);
    // Paint divides the surface and leaves it closed
    const Built q = body("sphere r=50mm; paint Gold { plane at=(0, 0, 10mm) }");
    CHECK(q.geo[0].count("Hull") && q.geo[0].count("Gold"));
    volume(all(q), &open); CHECK(open == 0);
    float top = -1; const MeshData& g = q.geo[0].at("Gold");
    for (size_t i = 0; i < g.data.size(); i += 8) top = std::max(top, g.data[i + 2]);
    CHECK(near(top, 0.01, 0.0008));
}

static void testSkins() {
    int open = 0;
    const Built t = meshPart(model("part \"t/p\" { turn Hull sides=64 { point 0 0; point 30mm 0; point 30mm 50mm; point 0 50mm } }"));
    CHECK(near(volume(all(t), &open), sj::kPi * 9e-4 * 0.05, 1e-6)); CHECK(open == 0);
    const Built l = meshPart(model("part \"t/p\" { loft Hull sides=8 corner=0 steps=1 { key at=(0, 0, 0) size=(20mm, 10mm); key at=(0, 0, 100mm) size=(20mm, 10mm) } }"));
    CHECK(near(volume(all(l), &open), 0.04 * 0.02 * 0.1, 1e-8)); CHECK(open == 0);
    const Built r = meshPart(model("part \"t/p\" { loft Hull sides=48 cap=15mm steps=6 { key at=(0, 0, 0) size=15mm; key at=(0, 0, 100mm) size=15mm } }"));
    CHECK(volume(all(r), &open) > 0); CHECK(open == 0); CHECK(near(r.hi.z(), 0.1, 1e-4));
    CHECK(volume(all(meshPart(model("part \"t/p\" { turn Hull inside=1 { point 0 0; point 30mm 0; point 0 50mm } }")))) < 0);
    // Mirrored copies still face out
    CHECK(near(volume(all(meshPart(model("part \"t/p\" { mirror x { block Hull size=(10mm, 10mm, 10mm) at=(20mm, 0, 0) } }")))), 2e-6, 1e-9));
    // The budget reaches bodies, and says so when it can't be met
    const QByteArray sphere = "part \"t/p\" { triangles 200; body Hull detail=2mm tolerance=0.4mm { sphere r=50mm } }";
    CHECK(meshPart(model(sphere)).triangles <= 200);
    // buildPart: turns, lofts and blocks give up detail as well, and only when they must
    const auto whole = [](const QByteArray& text, int budget) {
        QTemporaryDir d; QFile f(d.filePath("t.forge")); CHECK(f.open(QIODevice::WriteOnly)); f.write(text); f.close();
        BuildInputs in; in.budget = budget; Program p(in); p.load(f.fileName()); return buildPart(p, "t/p"); };
    const QByteArray skins = "part \"t/p\" { turn Hull sides=48 { point 0 0; point 30mm 0; point 30mm 50mm; point 0 50mm }; block Hull size=(20mm, 20mm, 20mm) chamfer=2mm }";
    const int full = whole(skins, 0).triangles;
    CHECK(whole(skins, full).triangles == full);
    const Built half = whole(skins, full / 2);
    CHECK(half.triangles <= full / 2 && half.triangles > full / 4); CHECK(half.part.warnings.isEmpty());
    CHECK(!whole(skins, 10).part.warnings.isEmpty()); CHECK(whole(skins, 10).triangles < half.triangles);
    CHECK(!meshPart(model("part \"t/p\" { triangles 5; turn Hull { point 0 0; point 30mm 0; point 0 50mm } }")).part.warnings.isEmpty());
}

// Two halves, one turned round to face the other, meet corner to corner at any density
static void testHalves() {
    for (int sides : {48, 40, 24, 10}) for (double d : {0.9, 0.6, 0.35, 0.28, 0.22, 0.16, 0.1}) for (int half : {0, 1}) {
        BuildInputs in; in.density = d;
        const Built b = meshPart(model(QString("part \"t/p\" { repeat 2 as=k { group rot=(0, k * 180, 0) { turn Hull sides=%1 open=1 half=%2 { point 1 0; point 1 1 } } } }").arg(sides).arg(half).toUtf8(), in));
        std::vector<QVector3D> front, back;   // the corners each half has on the seam, z = 0
        const MeshData& m = b.geo[0].at("Hull");
        for (size_t i = 0, n = m.data.size() / 2; i < m.data.size(); i += 8) if (std::fabs(m.data[i + 2]) < 1e-5f) (i < n ? front : back).push_back({m.data[i], m.data[i + 1], 0});
        CHECK(!front.empty() && front.size() == back.size());
        for (const QVector3D& p : front) CHECK(std::any_of(back.begin(), back.end(), [&](const QVector3D& q) { return (p - q).length() < 1e-4f; }));
    }
}

// A flat loft: each corner's normal is its own face's, and its ends have no middle point
static void testFlatLoft() {
    const QByteArray body = " sides=4 power=20 steps=1 { key at=(0, 0, 0) size=0.1; key at=(0, 0, 1) size=0.1; key at=(1, 0, 2) size=0.1 } }";
    const Built round = meshPart(model("part \"t/p\" { loft Hull" + body)), flat = meshPart(model("part \"t/p\" { loft Hull flat=1" + body));
    CHECK(round.triangles == 24 && flat.triangles == 20);
    for (const auto& s : flat.stats) CHECK(s.open == 0);
    const std::vector<float>& d = flat.geo[0].at("Hull").data;
    for (size_t i = 0; i + 23 < d.size(); i += 24) {
        const QVector3D a(d[i], d[i + 1], d[i + 2]), b(d[i + 8], d[i + 9], d[i + 10]), c(d[i + 16], d[i + 17], d[i + 18]), n = QVector3D::crossProduct(b - a, c - a).normalized();
        for (size_t k : {size_t(3), size_t(11), size_t(19)}) CHECK(QVector3D::dotProduct(n, {d[i + k], d[i + k + 1], d[i + k + 2]}) > 0.99f);
    }
}

// `solid 1` leaves out what can't be seen from outside, and nothing else
static void testHidden() {
    const auto count = [](const QByteArray& shapes) { Built b = meshPart(model("part \"t/p\" { " + shapes + " }")); const int all = b.triangles, gone = dropHidden(b); CHECK(b.triangles == all - gone); return gone; };
    CHECK(count("block Hull size=(1, 1, 1)") == 0);
    CHECK(count("block Hull size=(1, 1, 1); block Gold size=(0.5, 0.5, 0.5)") == 12);                       // buried
    CHECK(count("block Hull size=(1, 1, 1); block Gold size=(0.2, 0.2, 0.4) at=(0, 0, 0.6)") == 2);         // half sunk: its foot
    CHECK(count("block Glass size=(1, 1, 1); block Gold size=(0.5, 0.5, 0.5)") == 0);                       // seen through glass
    CHECK(count("turn Hull sides=16 open=1 { point 0.5 0; point 0.5 1 }; block Gold size=(0.2, 0.2, 0.2) at=(0, 0, 0.5)") == 0);   // down an open tube
    CHECK(count("mirror z { group at=(0, 0, 0.501) { block Hull size=(1, 1, 1) } }") == 0);                 // a 2 mm gap shows a sliver
}

// One figure tunes the triangles of every kind of surface, and outside settings replace the part's own
static void testDensity() {
    const QByteArray t = "part \"t/p\" { density 1; triangles 100000; param r=50mm; slider \"r\" min=10mm max=90mm; body Hull detail=2mm tolerance=0.3mm { sphere r=(r) }\n"
                         " turn Hull sides=24 { point 0 0; point 30mm 0; point 0 50mm }; loft Hull sides=16 corner=2mm steps=1 { key at=(0, 0, 0) size=20mm; key at=(0, 0, 1) size=20mm } }";
    std::map<double, Built> b;
    for (double d : {0.5, 1.0, 2.0}) { BuildInputs in; in.density = d; b.emplace(d, meshPart(model(t, in))); }
    for (size_t i = 0; i < 3; ++i) CHECK(b.at(0.5).stats[i].triangles < b.at(1).stats[i].triangles && b.at(1).stats[i].triangles < b.at(2).stats[i].triangles);
    CHECK(b.at(2).triangles > 1.6 * b.at(1).triangles && b.at(2).triangles < 2.5 * b.at(1).triangles);
    CHECK(b.at(2).part.budget == 200000);
    int open = 0; volume(all(b.at(0.5)), &open); CHECK(open == 0);
    BuildInputs in; in.budget = 7; in.set["r"] = 0.02;
    const PartModel p = model(t, in);
    CHECK(p.budget == 7); CHECK(p.sliders.size() == 1 && near(p.sliders[0].value, 0.02, 1e-12));
}

// Facets: the same part, cut in flat planes; closed and facing out all the way between
static void testFacets() {
    const QByteArray sweep = "sweep power=2 cap=4mm { key at=(0, 0, 0) size=20mm; key at=(0, 0, 50mm) size=30mm; key at=(0, 10mm, 100mm) size=20mm }; capsule r=10mm from=(0, 0, 50mm) to=(50mm, 0, 50mm) blend=8mm";
    int open = 0; double vol[3]; int i = 0;
    for (const char* f : {"0", "0.5", "1"}) {
        const Built b = body(sweep, QByteArray("detail=2mm tolerance=0.3mm facet=") + f);
        vol[i++] = volume(all(b), &open); CHECK(open == 0); CHECK(vol[i - 1] > 0);
    }
    CHECK(vol[1] > 0.9 * vol[0] && vol[2] > 0.85 * vol[0] && vol[2] < 1.15 * vol[0]);
    // An ellipsoid becomes an exact 26-faced solid, with few triangles and each face shaded flat
    BuildInputs in; in.facet = 1;
    const Built e = meshPart(model("part \"t/p\" { body Hull detail=2mm tolerance=0.2mm { sphere r=40mm } }", in));
    CHECK(e.triangles <= 70); CHECK(near(e.hi.x(), 0.04, 3e-4));
    const MeshData m = all(e);
    for (size_t k = 0; k + 23 < m.data.size(); k += 24) {
        const QVector3D a(m.data[k + 3], m.data[k + 4], m.data[k + 5]), b(m.data[k + 11], m.data[k + 12], m.data[k + 13]);
        CHECK(QVector3D::dotProduct(a, b) > 0.995f);
    }
    // A section that isn't round needs an up= clear of its path
    CHECK(errorOf("part \"t/p\" { body Hull { sweep { key at=(0, 0, 0) size=(1, 2); key at=(0, 0, 5) size=(1, 2); key at=(0, 3, 9) size=(1, 2) } } }").contains("stands clear"));
    CHECK(errorOf("part \"t/p\" { facet 2; body Hull { sphere r=1 } }").contains("between 0 and 1"));
}

static void testScreen() {
    const Built b = meshPart(model("part \"t/p\" { screen 3 size=(300mm, 200mm) corner=10mm }"));
    const MeshData& m = b.geo[0].at("Display3");
    for (size_t i = 0; i < m.data.size(); i += 8) {
        CHECK(near(m.data[i + 5], -1, 1e-6));                                    // faces the pilot
        CHECK(near(m.data[i + 6], 0.5 - m.data[i] / 0.3, 1e-5));                 // image left at +X, which is the pilot's left
        CHECK(near(m.data[i + 7], 0.5 - m.data[i + 1] / 0.2, 1e-5));             // image top at the top
    }
}

static void testPaintOnPlate() {   // a seam slanting across a flat plate: no folded faces, and every face on its own side of the line
    const Built b = body("box size=(0.8, 0.04, 0.6); paint Gold { box size=(0.15, 1, 2) rot=(0, 18, 0) }");
    const double c = std::cos(18 * sj::kDeg), s = std::sin(18 * sj::kDeg);
    int wrong = 0, folded = 0, gold = 0;
    for (const auto& [name, m] : b.geo[0])
        for (size_t i = 0; i + 23 < m.data.size(); i += 24) {
            const float* d = m.data.data() + i;
            const Vec3 p0{d[0], d[1], d[2]}, p1{d[8], d[9], d[10]}, p2{d[16], d[17], d[18]}, mid = (p0 + p1 + p2) / 3, n = cross(p1 - p0, p2 - p0);
            const double off = std::fabs(c * mid.x - s * mid.z) - 0.075;   // from the painted band's edge
            const bool isGold = name == "Gold";
            gold += isGold;
            if (std::fabs(off) > 0.005 && isGold != (off < 0)) ++wrong;
            if (dot(n, Vec3{d[3], d[4], d[5]}) < 0.5 * norm(n)) ++folded;
        }
    CHECK(gold > 0); CHECK(wrong == 0); CHECK(folded == 0);
}

static void testJoints() {
    const QByteArray arm = "joint a axis=(0, 0, 1) min=-170 max=170 rest=20 { joint b at=(1, 0, 0) axis=(0, 0, 1) min=-170 max=170 rest=30 { anchor tip at=(1, 0, 0) } }";
    BuildInputs in; in.pose["a"] = {90, 0, 0}; in.pose["b"] = {-90, 0, 0};
    const Vec3 p = model("part \"t/p\" { " + arm + " }", in).anchors.at("tip");
    CHECK(norm(p - Vec3{1, 1, 0}) < 1e-9);
    in.pose["a"] = {999, 0, 0};   // limits hold
    CHECK(near(model("part \"t/p\" { " + arm + " }", in).joints[0].value.x, 170, 1e-9));
    // Inverse kinematics reaches what it can, and says when it can't
    const PartModel k = model("part \"t/p\" { " + arm + "\n ik tip=@tip target=(0.6, 1.1, 0) joints=2 }");
    CHECK(norm(k.anchors.at("tip") - Vec3{0.6, 1.1, 0}) < 1e-3); CHECK(k.warnings.isEmpty());
    CHECK(!model("part \"t/p\" { " + arm + "\n ik tip=@tip target=(5, 0, 0) joints=2 }").warnings.isEmpty());
    // Anchors follow joints and may be used before they're placed; instance names keep copies apart
    const PartModel n = model("component leg { param l=1; joint j axis=(0, 0, 1) { anchor foot at=(l, 0, 0) } }\npart \"t/p\" { anchor copy at=@left.foot; use leg as=left l=2; use leg as=right at=(0, 5, 0) }");
    CHECK(norm(n.anchors.at("copy") - Vec3{2, 0, 0}) < 1e-9); CHECK(norm(n.anchors.at("right.foot") - Vec3{1, 5, 0}) < 1e-9);
    // A shape can run between two anchors that are placed further down (a skin over a skeleton)
    const PartModel skin = model("part \"t/p\" { body Hull { sweep { key at=@p size=0.1; key at=@q size=0.1 } capsule r=0.1 from=@q to=@p }\n anchor p at=(0, 0, 0); anchor q at=(0, 1, 0) }");
    CHECK(skin.bodies.size() == 1 && near(skin.bodies[0].field->d({0.3, 0.5, 0}), 0.2, 1e-3));
}

static void testExport() {
    const Materials pal = loadPalette(QString(SJ_SOURCE_DIR) + "/assets/palette.json");
    Program p{BuildInputs{}};
    p.load(write("e.forge", "material Mine color=\"#ff0000\" rough=0.3\npart \"t/p\" { name \"A \\ part\"; category test; body Hull { sphere r=20mm }; block Mine size=(1, 1, 1) visible=interior; socket s type=x at=(1, 2, 3) rot=(10, 20, 30) }"));
    const Built b = meshPart(p.build("t/p"));
    const QString out = dir->filePath("out");
    CHECK(exportPart(b, pal, p.materials(), "e.forge", out, false).size() == 4);
    CHECK(exportPart(b, pal, p.materials(), "e.forge", out, false).size() == 4);   // the same again is fine
    QFile f(out + "/parts/t/p/part.json");
    CHECK(f.open(QIODevice::Append)); f.write(" "); f.close();
    bool refused = false;
    try { exportPart(b, pal, p.materials(), "e.forge", out, false); } catch (const std::exception&) { refused = true; }
    CHECK(refused);   // a file edited by hand is kept
    CHECK(exportPart(b, pal, p.materials(), "e.forge", out, true).size() == 4);
    // The game reads it
    sj::asset::Library lib;
    lib.load(QString(SJ_SOURCE_DIR) + "/assets", {out});
    for (const QString& e : lib.errors()) std::printf("  %s\n", qPrintable(e));
    CHECK(lib.errors().isEmpty()); CHECK(lib.part("t/p")); CHECK(lib.material("t/p/Mine") >= 0);
}

// Every definition shipped: builds, closed, within its budget, known materials, and draws
static void testParts() {
    const QString src = SJ_SOURCE_DIR;
    const Materials pal = loadPalette(src + "/assets/palette.json");
    for (const QString& folder : QDir(src + "/tools/partforge/parts").entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        for (const QString& f : QDir(src + "/tools/partforge/parts/" + folder).entryList({"*.forge"})) {
            try {
                Program p{BuildInputs{}};
                p.load(src + "/tools/partforge/parts/" + folder + "/" + f);
                for (const QString& id : p.partIds()) {
                    const PartModel drawn = p.build(id);
                    const Built b = drawn.solid ? buildPart(p, id) : meshPart(drawn);   // a solid part's budget counts what is left of it
                    if (drawn.solid) CHECK(b.stats.size() == meshPart(drawn).stats.size() && b.part.fixedTriangles() == drawn.fixedTriangles());   // fits as drawn, not made coarser
                    checkMaterials(b, pal, p.materials());
                    for (const auto& s : b.stats) CHECK(s.open == 0);
                    for (const QString& w : b.part.warnings) { std::printf("FAIL %s: %s\n", qPrintable(id), qPrintable(w)); ++failures; }
                    SheetOptions o; o.panel = 96;
                    CHECK(contactSheet(b, pal, p.materials(), o).width() == 194);
                    std::printf("  %s: %d triangles\n", qPrintable(id), b.triangles);
                }
            } catch (const std::exception& e) { std::printf("FAIL %s: %s\n", qPrintable(f), e.what()); ++failures; }
        }
}

int main(int argc, char** argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QTemporaryDir d; dir = &d;
    const QString only = argc > 1 ? argv[1] : "";
    try {
        if (only != "parts") { testLanguage(); testBodies(); testSkins(); testHalves(); testHidden(); testFlatLoft(); testDensity(); testFacets(); testScreen(); testPaintOnPlate(); testJoints(); testExport(); }
        if (only != "units") testParts();
    } catch (const std::exception& e) { std::printf("FAIL: %s\n", e.what()); ++failures; }
    std::printf(failures ? "%d failure(s)\n" : "forge tests OK\n", failures);
    return failures ? 1 : 0;
}
