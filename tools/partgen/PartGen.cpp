#include <map>
#include "PartGen.h"

#include "assets/Obj.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>

#include <cmath>
#include <random>

// ---------------- JSON ----------------

J& J::set(const QString& k, const J& v) {
    if (t != Obj) { t = Obj; o.clear(); }
    for (auto& [key, val] : o) if (key == k) { val = v; return val; }
    o.push_back({k, v});
    return o.back().second;
}

static QByteArray numStr(double v) {
    if (std::fabs(v) < 5e-7) return "0";
    QByteArray s = QByteArray::number(v, 'g', 6);
    return s;
}

static QByteArray quote(const QString& s) {
    QByteArray out = "\"";
    for (QChar c : s) {
        switch (c.unicode()) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\t': out += "\\t"; break;
        default: out += QString(c).toUtf8();
        }
    }
    return out + "\"";
}

static QByteArray compact(const J& j) {
    switch (j.t) {
    case J::Null: return "null";
    case J::Bool: return j.b ? "true" : "false";
    case J::Num: return numStr(j.n);
    case J::Str: return quote(j.s);
    case J::Arr: {
        QByteArray s = "[";
        for (size_t i = 0; i < j.a.size(); ++i) s += (i ? ", " : "") + compact(j.a[i]);
        return s + "]";
    }
    case J::Obj: {
        QByteArray s = "{";
        for (size_t i = 0; i < j.o.size(); ++i) s += (i ? ", " : "") + quote(j.o[i].first) + ": " + compact(j.o[i].second);
        return s + "}";
    }
    }
    return {};
}

QByteArray J::dump(int indent) const {
    const QByteArray c = compact(*this);
    if ((t != Arr && t != Obj) || c.size() + indent <= 100) return c;
    const QByteArray pad(indent + 2, ' '), end(indent, ' ');
    QByteArray s = t == Arr ? "[\n" : "{\n";
    const size_t n = t == Arr ? a.size() : o.size();
    for (size_t i = 0; i < n; ++i) {
        s += pad;
        if (t == Arr) s += a[i].dump(indent + 2);
        else s += quote(o[i].first) + ": " + o[i].second.dump(indent + 2);
        s += i + 1 < n ? ",\n" : "\n";
    }
    return s + end + (t == Arr ? "]" : "}");
}

J v3(float x, float y, float z) { return J::arr({J(x), J(y), J(z)}); }
J v3(const QVector3D& v) { return v3(v.x(), v.y(), v.z()); }

// ---------------- Geometry helpers ----------------

QMatrix4x4 T(float x, float y, float z) { QMatrix4x4 m; m.translate(x, y, z); return m; }
QMatrix4x4 T(const QVector3D& p) { return T(p.x(), p.y(), p.z()); }
MeshData inward(MeshData m) {
    for (size_t k = 3; k + 2 < m.data.size(); k += 8) { m.data[k] = -m.data[k]; m.data[k + 1] = -m.data[k + 1]; m.data[k + 2] = -m.data[k + 2]; }
    return m;
}

MeshData latheFrame(const std::vector<std::pair<float, float>>& profile, int seg, float phiStart, float bar) {
    MeshData out;
    auto corner = [&](size_t i, int k) {
        const float phi = phiStart + 6.2831853f * float(k) / float(seg), r = profile[i].first;
        return QVector3D(r * std::sin(phi), -r * std::cos(phi), profile[i].second);
    };
    auto barBetween = [&](const QVector3D& a, const QVector3D& b) {
        if ((b - a).length() < 1e-3f) return;
        out.append(gen::box(bar, bar, (b - a).length() + bar), orientZ((a + b) / 2, b - a));
    };
    for (size_t i = 0; i < profile.size(); ++i)
        for (int k = 0; k < seg; ++k) {
            if (profile[i].first > 1e-3f) barBetween(corner(i, k), corner(i, k + 1));
            if (i + 1 < profile.size()) barBetween(corner(i, k), corner(i + 1, k));
        }
    return out;
}

QMatrix4x4 orientZ(const QVector3D& pos, const QVector3D& dir) {
    QMatrix4x4 m; m.translate(pos); m.rotate(QQuaternion::rotationTo({0, 0, 1}, dir.normalized())); return m;
}
QMatrix4x4 rotX(float d) { QMatrix4x4 m; m.rotate(d, 1, 0, 0); return m; }
QMatrix4x4 rotY(float d) { QMatrix4x4 m; m.rotate(d, 0, 1, 0); return m; }
QMatrix4x4 rotZ(float d) { QMatrix4x4 m; m.rotate(d, 0, 0, 1); return m; }

void Part::add(const QString& mat, const MeshData& m, const QMatrix4x4& xf, Vis v) { geo[int(v)][mat].append(m, xf); }

void Part::socket(const QString& sid, const QString& type, const QVector3D& pos, const QVector3D& rot) {
    J s = J::obj();
    s.set("id", sid);
    s.set("type", type);
    s.set("pos", v3(pos));
    if (!rot.isNull()) s.set("rot", v3(rot));
    sockets.push(s);
}

J& Part::shape(const QString& type, const QString& mat) {
    J s = J::obj();
    s.set("shape", type);
    s.set("material", mat);
    return shapes.push(s);
}

J& Ship::node(const QString& nid, const QString& parent, const QString& part) {
    J n = J::obj();
    n.set("id", nid);
    if (!parent.isEmpty()) n.set("parent", parent);
    if (!part.isEmpty()) n.set("part", part);
    return nodes.push(n);
}

void Ship::channel(const QString& name, double min, double max, double def, const QString& note) {
    J c = J::obj();
    c.set("name", name); c.set("min", min); c.set("max", max); c.set("default", def); c.set("note", note);
    channels.push(c);
}

J joint(const QString& type, const QVector3D& axis, const QString& channel) {
    J j = J::obj();
    j.set("type", type); j.set("axis", v3(axis)); j.set("channel", channel);
    return j;
}

// Box-projected UVs (2 m per texture tile) so textures have even density on every part.
static void boxUv(MeshData& m) {
    constexpr float kTile = 2.0f;
    for (size_t i = 0; i + 23 < m.data.size(); i += 24) {
        float* d = &m.data[i];
        const QVector3D a(d[0], d[1], d[2]), b(d[8], d[9], d[10]), c(d[16], d[17], d[18]);
        const QVector3D n = QVector3D::crossProduct(b - a, c - a);
        const float ax = std::fabs(n.x()), ay = std::fabs(n.y()), az = std::fabs(n.z());
        for (int k = 0; k < 3; ++k) {
            float* v = d + k * 8;
            float u, w;
            if (ax >= ay && ax >= az) { u = v[2]; w = v[1]; }
            else if (ay >= az) { u = v[0]; w = v[2]; }
            else { u = v[0]; w = v[1]; }
            v[6] = u / kTile; v[7] = w / kTile;
        }
    }
}

QString partId(const QString& legacy) {
    static const std::map<QString, QString> kIds{
        {"metis/cockpit_pod", "cockpit/gimbal/pod"},
        {"metis/cockpit_interior", "cockpit/gimbal/interior"},
        {"metis/gimbal_outer_ring", "cockpit/gimbal/outer-ring"},
        {"metis/gimbal_yaw_yoke", "cockpit/gimbal/yaw-yoke"},
        {"metis/gimbal_yoke_post", "cockpit/gimbal/yoke-post"},
        {"metis/sight_ring", "cockpit/gimbal/sight-ring"},
        {"metis/coilgun", "weapons/coil-gun"},
        {"metis/plasma_repeater", "weapons/plasma-repeater"},
        {"amalthea/laser_turret", "weapons/laser-turret"},
        {"metis/drive_nacelle", "thruster/fusion"},
        {"metis/magnetic_nozzle", "thruster/magnetic-nozzle"},
        {"metis/rcs_block", "rcs/thruster-block"},
        {"amalthea/rcs_station", "rcs/station"},
        {"amalthea/rcs_outrigger", "rcs/outrigger"},
        {"metis/water_tank", "fuel/water-tank"},
        {"carme/sphere_tank", "fuel/sphere-tank"},
        {"amalthea/propellant_tank", "fuel/propellant-tank"},
        {"metis/droplet_emitter", "cooling/droplet-emitter"},
        {"metis/radiator_collector", "cooling/droplet-collector"},
        {"metis/radiator_struts", "cooling/radiator-struts"},
        {"amalthea/radiator_panel", "cooling/radiator-panel"},
        {"amalthea/radiator_housing", "cooling/radiator-housing"},
        {"thebe/radiator_fin", "cooling/radiator-fin"},
        {"himalia/radiator_wing", "cooling/radiator-wing"},
        {"amalthea/deflector_coil", "shields/deflector-coil"},
        {"amalthea/reactor", "power/reactor"},
        {"amalthea/capacitor_bank", "power/capacitor-bank"},
        {"amalthea/shadow_shield", "power/shadow-shield"},
        {"amalthea/sensor_mast", "sensors/mast"},
        {"metis/crescent_arm", "metis/crescent-arm"},
        {"amalthea/crew_pod", "amalthea/crew-pod"},
        {"amalthea/spine_truss", "amalthea/spine-truss"},
        {"amalthea/keel_coilgun", "amalthea/keel-coilgun"},
        {"amalthea/magnetic_nozzle", "amalthea/magnetic-nozzle"},
        {"himalia/cab", "himalia/cab"},
        {"himalia/capacitor_bank", "himalia/capacitor-bank"},
        {"himalia/spinal_coilgun", "himalia/spinal-coilgun"},
        {"carme/boom_base", "carme/boom-base"},
        {"carme/boom_extension", "carme/boom-extension"},
        {"carme/outrigger", "carme/outrigger"},
        {"carme/truss_frame", "carme/truss-frame"},
        {"thebe/fuselage", "thebe/fuselage"},
        {"thebe/drive_core", "thebe/drive-core"},
        {"adrastea/ring_hull", "adrastea/ring-hull"},
        {"adrastea/turret_pod", "adrastea/turret-pod"},
        {"adrastea/yaw_ring", "adrastea/yaw-ring"},
    };
    const auto it = kIds.find(legacy);
    return it == kIds.end() ? legacy : it->second;
}

// ---------------- Output ----------------

void Out::writeFile(const QString& rel, const QByteArray& data) {
    const QString path = root_ + "/" + rel;
    if (QFile::exists(path) && !force_) { ++skipped; return; }
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { qWarning("cannot write %s", qPrintable(path)); return; }
    f.write(data);
    ++written;
}

void Out::write(const Part& p) {
    // Each part is a folder: part.json, mesh[.exterior|.interior].obj, and palette.mtl for Blender
    const QString dir = "parts/" + p.id + "/";
    if (!families.contains(p.id)) families.push_back(p.id);
    J j = J::obj();
    j.set("format", "sj-part/1");
    j.set("id", p.id);
    j.set("name", p.name);
    j.set("category", p.category);
    if (!p.attach.isEmpty()) j.set("attach", p.attach);
    j.set("description", p.description);
    if (!p.specs.o.empty()) j.set("specs", p.specs);
    J geo = J::arr();
    const char* visName[3] = {"always", "exterior", "interior"};
    const char* suffix[3] = {"", ".exterior", ".interior"};
    for (int v = 0; v < 3; ++v) {
        if (p.geo[v].empty()) continue;
        std::map<QString, MeshData> meshes = p.geo[v];
        for (auto& [mat, m] : meshes) if (!mat.startsWith("Display")) boxUv(m);
        const QString file = QString("mesh") + suffix[v] + ".obj";
        writeFile(dir + file,
                  sj::asset::writeObj(meshes, p.id.section('/', -1), {"Jovian Skies part: " + p.id + " (" + p.name + ")",
                                                     "Units: metres. Ship axes: +Z forward, +Y up, +X left.",
                                                     "Blender: import and export with Forward -Z, Up Y (the defaults); nose faces -Y in Blender.",
                                                     "Material names that match assets/palette.json use the shared palette."},
                                      "palette.mtl"));
        J g = J::obj();
        g.set("mesh", file);
        if (v) g.set("visible", visName[v]);
        geo.push(g);
    }
    for (const J& s : p.shapes.a) geo.push(s);
    j.set("geometry", geo);
    if (!p.sockets.a.empty()) j.set("sockets", p.sockets);
    writeFile(dir + "part.json", j.dump() + "\n");
}

void Out::write(const Ship& s) {
    J j = J::obj();
    j.set("format", "sj-ship/1");
    j.set("id", s.id);
    j.set("name", s.name);
    j.set("class", s.cls);
    j.set("flyable", s.flyable);
    j.set("description", s.description);
    if (!s.specs.o.empty()) j.set("specs", s.specs);
    j.set("channels", s.channels);
    if (!s.skins.a.empty()) j.set("skins", s.skins);
    j.set("nodes", s.nodes);
    if (!s.screens.a.empty()) j.set("screens", s.screens);
    writeFile("ships/" + s.id + ".ship.json", j.dump() + "\n");
}

namespace {
struct Pal { const char* name; const char* color; float metal, rough; const char* emissive; float escale; int display; float opacity = 1; };
const Pal kPalette[] = {
    {"Hull", "#5d636b", 0.4f, 0.55f, nullptr, 0, -1},
    {"HullLight", "#a9aeb4", 0.35f, 0.5f, nullptr, 0, -1},
    {"Armor", "#2d3238", 0.3f, 0.75f, nullptr, 0, -1},
    {"Dark", "#191c20", 0.25f, 0.85f, nullptr, 0, -1},
    {"Gold", "#c79c3e", 0.95f, 0.36f, nullptr, 0, -1},
    {"Foil", "#b2b6bc", 0.9f, 0.3f, nullptr, 0, -1},
    {"Copper", "#a2643b", 0.95f, 0.34f, nullptr, 0, -1},
    {"Tungsten", "#4a4d52", 0.8f, 0.5f, nullptr, 0, -1},
    {"Pipe", "#6d7279", 0.7f, 0.45f, nullptr, 0, -1},
    {"Glass", "#0c1820", 0.9f, 0.05f, "#3a2a10", 0.25f, -1, 0.35f},
    {"TintedGlass", "#06090c", 0.9f, 0.08f, nullptr, 0, -1, 0.9f},   // looks about 65% opaque: the eye reads a tenth of the light as a third
    {"Ring", "#8a8f96", 0.85f, 0.35f, nullptr, 0, -1},
    {"Radiator", "#101215", 0.15f, 0.9f, nullptr, 0, -1},
    {"Accent", "#000000", 0, 1, "#e9a84c", 1.4f, -1},
    {"Cyan", "#000000", 0, 1, "#8fe3ff", 1.4f, -1},
    {"Lens", "#061418", 0.3f, 0.35f, "#2a8fb0", 0.15f, -1},
    {"Wall", "#23272c", 0.2f, 0.85f, nullptr, 0, -1},
    {"Frame", "#15181b", 0.4f, 0.6f, nullptr, 0, -1},
    {"Screen", "#05080a", 0.1f, 0.3f, "#1d4a5a", 0.6f, -1},
    {"Display0", "#05080a", 0.1f, 0.3f, "#1d4a5a", 0.6f, 0},
    {"Display1", "#05080a", 0.1f, 0.3f, "#1d4a5a", 0.6f, 1},
    {"Display2", "#05080a", 0.1f, 0.3f, "#1d4a5a", 0.6f, 2},
    {"Display3", "#05080a", 0.1f, 0.3f, "#1d4a5a", 0.6f, 3},
};
float lin(int v) { return float(std::pow(v / 255.0, 2.2)); }
QVector3D hexLin(const char* h) { const uint v = QString(h).mid(1).toUInt(nullptr, 16); return {lin((v >> 16) & 255), lin((v >> 8) & 255), lin(v & 255)}; }
} // namespace

void Out::palette() {
    J j = J::obj();
    j.set("format", "sj-palette/1");
    j.set("note", "Shared materials. OBJ usemtl names that match these use them; any other name must be defined in the part's .mtl. "
                  "Display0-15 are cockpit screens (a ship's \"screens\" say which is which).");
    J mats = J::arr();
    QByteArray mtl = "# Jovian Skies palette, for Blender (generated from assets/palette.json by sj_partgen)\n";
    for (const Pal& p : kPalette) {
        J m = J::obj();
        m.set("name", p.name); m.set("color", p.color); m.set("metal", p.metal); m.set("rough", p.rough);
        if (p.opacity < 1) m.set("opacity", p.opacity);
        if (p.emissive) { m.set("emissive", p.emissive); m.set("emissiveScale", p.escale); }
        if (p.display >= 0) m.set("display", p.display);
        mats.push(m);
        const QVector3D kd = hexLin(p.color), ke = p.emissive ? hexLin(p.emissive) * p.escale : QVector3D();
        auto v = [](const QVector3D& c) { return QByteArray::number(c.x(), 'f', 4) + " " + QByteArray::number(c.y(), 'f', 4) + " " + QByteArray::number(c.z(), 'f', 4); };
        mtl += "\nnewmtl " + QByteArray(p.name) + "\nKd " + v(kd) + "\nKs 0.5 0.5 0.5\nNs " +
               QByteArray::number((1 - p.rough) * (1 - p.rough) * 1000, 'f', 1) + "\nKe " + v(ke) +
               "\nPr " + QByteArray::number(p.rough) + "\nPm " + QByteArray::number(p.metal) + "\nd " + QByteArray::number(p.opacity) + "\nillum 2\n";
    }
    j.set("materials", mats);
    writeFile("palette.json", j.dump() + "\n");
    for (const QString& f : families) writeFile("parts/" + f + "/palette.mtl", mtl);   // one per part folder
}

void Out::wearTexture() {
    // Tileable value noise (lattice wraps), a few octaves; streaks run along v (down the hull).
    constexpr int N = 512;
    std::mt19937 rng(7);
    auto lattice = [&](int cells) {
        std::vector<float> g(size_t(cells * cells));
        std::uniform_real_distribution<float> u(0, 1);
        for (float& x : g) x = u(rng);
        return g;
    };
    auto sample = [](const std::vector<float>& g, int cx, int cy, float x, float y) {
        const float fx = x * cx, fy = y * cy;
        const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
        const float tx = fx - x0, ty = fy - y0;
        auto at = [&](int i, int j) { return g[size_t(((j % cy + cy) % cy) * cx + ((i % cx + cx) % cx))]; };
        auto s = [](float t) { return t * t * (3 - 2 * t); };
        const float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * s(tx);
        const float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * s(tx);
        return a + (b - a) * s(ty);
    };
    const int oct[5] = {4, 8, 16, 32, 64};
    std::vector<std::vector<float>> g;
    for (int c : oct) g.push_back(lattice(c));
    auto streakG = lattice(64 * 4);   // 64 x 4 cells used
    auto chipG = lattice(96);
    auto fineG = lattice(256);
    QImage img(N, N, QImage::Format_RGB888);
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            const float u = float(x) / N, v = float(y) / N;
            float f = 0, amp = 0.5f, tot = 0;
            for (size_t k = 0; k < g.size(); ++k) { f += amp * sample(g[k], oct[k], oct[k], u, v); tot += amp; amp *= 0.55f; }
            f /= tot;                                                     // 0..1, mean 0.5
            const float streak = sample(streakG, 64, 4, u, v);           // long along v
            const float chip = sample(chipG, 96, 96, u, v) * 0.55f + sample(fineG, 256, 256, u, v) * 0.45f;
            float val = 0.93f + 0.08f * (f - 0.5f);                      // mottling
            val -= 0.10f * std::max(0.0f, streak - 0.55f) * 2.2f;        // grime streaks
            if (chip > 0.75f) val = 0.6f + 0.1f * f;                     // chipped paint
            else if (chip > 0.72f) val = std::min(1.0f, val + 0.05f);    // worn edge around chips
            val = std::clamp(val, 0.0f, 1.0f);
            const int c = int(val * 255 + 0.5f);
            img.setPixel(x, y, qRgb(c, int(c * 0.985f), int(c * 0.96f)));   // faint warm cast
        }
    const QString path = root_ + "/ships/skins/wear.png";
    if (QFile::exists(path) && !force_) { ++skipped; return; }
    QDir().mkpath(QFileInfo(path).path());
    if (img.save(path)) ++written; else qWarning("cannot write %s", qPrintable(path));
}

void standardSkins(Ship& s, const QString& liveryName, const QString& liveryColor) {
    auto mat = [](const QString& name, const QString& color, float metal, float rough) {
        J m = J::obj();
        m.set("name", name); m.set("color", color); m.set("metal", metal); m.set("rough", rough);
        m.set("texture", "skins/wear.png");
        return m;
    };
    {
        J sk = J::obj();
        sk.set("id", "worn");
        sk.set("name", "Battle-worn");
        sk.set("description", "Months on the line: grime streaks, chipped paint, scorched armour.");
        sk.set("materials", J::arr({mat("HullWorn", "#5d636b", 0.35f, 0.7f), mat("ArmorWorn", "#2d3238", 0.25f, 0.85f),
                                    mat("PipeWorn", "#6d7279", 0.6f, 0.6f)}));
        J sw = J::obj();
        sw.set("Hull", "HullWorn"); sw.set("HullLight", "HullWorn"); sw.set("Armor", "ArmorWorn"); sw.set("Pipe", "PipeWorn");
        sk.set("swap", sw);
        s.skins.push(sk);
    }
    {
        J sk = J::obj();
        sk.set("id", "livery");
        sk.set("name", liveryName);
        sk.set("description", "Faction paint over the worn hull.");
        sk.set("materials", J::arr({mat("Paint", liveryColor, 0.3f, 0.6f), mat("ArmorWorn", "#2d3238", 0.25f, 0.85f)}));
        J sw = J::obj();
        sw.set("Hull", "Paint"); sw.set("HullLight", "Paint"); sw.set("Armor", "ArmorWorn");
        sk.set("swap", sw);
        s.skins.push(sk);
    }
}
