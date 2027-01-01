#include "Export.h"

#include "assets/Obj.h"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>

#include <cmath>

namespace forge {

static const Material* find(const QString& n, const Materials& palette, const Materials& own) {
    if (auto it = palette.find(n); it != palette.end()) return &it->second;
    if (auto it = own.find(n); it != own.end()) return &it->second;
    // Displays beyond the four the palette lists: the ship file's "screens" gives them their image
    static const Material screen{"Display", {0.0008f, 0.0025f, 0.003f}, {0.01f, 0.05f, 0.06f}, 0.1f, 0.3f};
    return n.startsWith("Display") ? &screen : nullptr;
}

void checkMaterials(const Built& b, const Materials& palette, const Materials& own) {
    for (const auto& [n, m] : own) if (palette.count(n)) throw Error("material \"" + n + "\" is already in the game's palette: use another name");
    for (const auto& g : b.geo) for (const auto& [n, m] : g)
        if (!find(n, palette, own)) throw Error("part " + b.part.id + ": material \"" + n + "\" is not in the palette or defined with `material`");
}

// Compact JSON with our key order (QJson sorts keys)
static QByteArray num(double v) { return std::fabs(v) < 5e-7 ? QByteArray("0") : QByteArray::number(v, 'g', 6); }
static QByteArray str(const QString& s) { QByteArray a = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact); return a.mid(1, a.size() - 2); }
static QByteArray vec(const Vec3& v) { return "[" + num(v.x) + ", " + num(v.y) + ", " + num(v.z) + "]"; }

QStringList exportPart(const Built& b, const Materials& palette, const Materials& own, const QString& source, const QString& out, bool force) {
    checkMaterials(b, palette, own);
    const PartModel& p = b.part;
    const QString dir = out + "/parts/" + p.id + "/";
    std::vector<std::pair<QString, QByteArray>> files;

    std::map<QString, const Material*> used;
    QByteArray geo;
    const char* suffix[3] = {"", ".exterior", ".interior"};
    const char* vis[3] = {"always", "exterior", "interior"};
    for (int v = 0; v < 3; ++v) {
        if (b.geo[v].empty()) continue;
        for (const auto& [n, m] : b.geo[v]) used[n] = find(n, palette, own);
        const QString file = QString("mesh") + suffix[v] + ".obj";
        files.push_back({file, sj::asset::writeObj(b.geo[v], p.id.section('/', -1),
            {"Jovian Skies part: " + p.id + " (" + p.name + ")", "Made by sj_partforge from " + source + ": edit that, not this file.",
             "Units: metres. Ship axes: +Z forward, +Y up, +X left."}, "materials.mtl")});
        geo += QByteArray(geo.isEmpty() ? "" : ",") + "\n    {\"mesh\": " + str(file) + (v ? QByteArray(", \"visible\": \"") + vis[v] + "\"" : QByteArray()) + "}";
    }
    QByteArray mtl = "# Materials of " + p.id.toUtf8() + ". Names in assets/palette.json use the palette in the game; the others are this part's own.\n";
    for (const auto& [n, m] : used) {
        auto c = [](const QVector3D& x) { return QByteArray::number(x.x(), 'f', 4) + " " + QByteArray::number(x.y(), 'f', 4) + " " + QByteArray::number(x.z(), 'f', 4); };
        mtl += "\nnewmtl " + n.toUtf8() + "\nKd " + c(m->color) + "\nKs 0.5 0.5 0.5\nNs " + QByteArray::number((1 - m->rough) * (1 - m->rough) * 1000, 'f', 1) +
               "\nKe " + c(m->emissive) + "\nPr " + QByteArray::number(m->rough) + "\nPm " + QByteArray::number(m->metal) + "\nd 1\nillum 2\n";
    }
    files.push_back({"materials.mtl", mtl});

    auto figure = [](const Value& v) {
        if (v.t == Value::Str) return str(v.s);
        if (v.t == Value::Num) return num(v.n[0]);
        if (v.t == Value::Bool) return QByteArray(v.n[0] != 0 ? "true" : "false");
        QByteArray a = "[";
        for (size_t i = 0; i < v.n.size(); ++i) a += (i ? ", " : "") + num(v.n[i]);
        return a + "]";
    };
    QByteArray j = "{\n  \"format\": \"sj-part/1\",\n  \"id\": " + str(p.id) + ",\n  \"name\": " + str(p.name) + ",\n  \"category\": " + str(p.category) + ",\n";
    if (!p.attach.isEmpty()) j += "  \"attach\": " + str(p.attach) + ",\n";
    j += "  \"description\": " + str(p.description) + ",\n";
    if (!p.specs.empty()) {
        j += "  \"specs\": {";
        for (size_t i = 0; i < p.specs.size(); ++i) j += (i ? ", " : "") + str(p.specs[i].first) + ": " + figure(p.specs[i].second);
        j += "},\n";
    }
    j += "  \"geometry\": [" + geo + "\n  ]";
    if (!p.sockets.empty()) {
        j += ",\n  \"sockets\": [";
        for (size_t i = 0; i < p.sockets.size(); ++i) {
            const Socket& s = p.sockets[i];
            j += QByteArray(i ? "," : "") + "\n    {\"id\": " + str(s.id) + ", \"type\": " + str(s.type) + ", \"pos\": " + vec(s.pos);
            if (norm(s.rot) > 1e-6) j += ", \"rot\": " + vec(s.rot);
            j += "}";
        }
        j += "\n  ]";
    }
    files.push_back({"part.json", j + "\n}\n"});

    QStringList written;
    for (const auto& [n, data] : files) {
        QFile f(dir + n);
        if (!f.exists()) continue;
        if (!f.open(QIODevice::ReadOnly) || (f.readAll() != data && !force)) throw Error(dir + n + " exists and differs (--force replaces it)");
    }
    QDir().mkpath(dir);
    for (const auto& [n, data] : files) {
        QSaveFile f(dir + n);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) throw Error("cannot write " + dir + n);
        written.push_back(dir + n);
    }
    return written;
}

Built readObj(const QString& file, bool zUp, const Materials& palette, Materials& own) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) throw Error("cannot read " + file);
    const sj::asset::ObjResult r = sj::asset::parseObj(f.readAll());
    if (!r.error.isEmpty()) throw Error(file + ": " + r.error);
    std::map<QString, sj::asset::MtlMaterial> mtl;
    for (const QString& l : r.mtllibs) { QFile m(QFileInfo(file).dir().filePath(l)); if (m.open(QIODevice::ReadOnly)) mtl.merge(sj::asset::parseMtl(m.readAll())); }
    Built b;
    b.part.id = QFileInfo(file).completeBaseName();
    bool first = true;
    for (const auto& [n, src] : r.byMaterial) {
        const QString name = n.isEmpty() ? QStringLiteral("(none)") : n;
        if (!palette.count(name)) {
            Material m{name, {0.014f, 0.0155f, 0.018f}, {}, 0.2f, 0.5f};
            if (const auto it = mtl.find(n); it != mtl.end()) { m.color = it->second.kd; m.emissive = it->second.ke; if (it->second.pm >= 0) m.metal = it->second.pm; if (it->second.pr >= 0) m.rough = it->second.pr; }
            own[name] = m;
        }
        MeshData d = src;
        for (size_t i = 0; i < d.data.size(); i += 8) {
            if (zUp) for (size_t k : {i, i + 3}) { const float y = d.data[k + 1]; d.data[k] = -d.data[k]; d.data[k + 1] = d.data[k + 2]; d.data[k + 2] = y; }
            const QVector3D v(d.data[i], d.data[i + 1], d.data[i + 2]);
            if (first) { b.lo = b.hi = v; first = false; }
            for (int k = 0; k < 3; ++k) { b.lo[k] = std::min(b.lo[k], v[k]); b.hi[k] = std::max(b.hi[k], v[k]); }
        }
        b.triangles += d.count() / 3;
        b.geo[0][name] = d;
    }
    if (!b.triangles) throw Error(file + " has no faces");
    return b;
}

} // namespace forge
