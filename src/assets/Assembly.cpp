#include "assets/Assembly.h"

#include "assets/Obj.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQuaternion>

#include <algorithm>
#include <cmath>
#include <functional>

namespace sj::asset {

namespace {

constexpr double kDegF = 3.14159265358979323846 / 180.0;

QVector3D srgbHex(const QString& s, bool* ok) {
    QString h = s.trimmed();
    if (h.startsWith('#')) h = h.mid(1);
    bool good = false;
    const uint v = h.toUInt(&good, 16);
    if (ok) *ok = good && h.size() == 6;
    auto c = [](uint x) { return float(std::pow(x / 255.0, 2.2)); };
    return {c((v >> 16) & 255), c((v >> 8) & 255), c(v & 255)};
}

// Parsing context: collects errors with the file name.
struct Ctx {
    QString file;
    QStringList* errors;
    QStringList* warnings;
    bool ok = true;
    void err(const QString& m) { errors->push_back(file + ": " + m); ok = false; }
    void warn(const QString& m) { warnings->push_back(file + ": " + m); }

    bool vec3(const QJsonObject& o, const char* key, QVector3D& out, const QString& where) {
        if (!o.contains(key)) return false;
        const QJsonArray a = o.value(key).toArray();
        if (a.size() != 3 || !a[0].isDouble() || !a[1].isDouble() || !a[2].isDouble()) {
            err(where + ": \"" + key + "\" must be an array of 3 numbers");
            return false;
        }
        out = QVector3D(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
        return true;
    }
    double number(const QJsonObject& o, const char* key, double def, const QString& where, bool required = false) {
        const QJsonValue v = o.value(key);
        if (v.isUndefined()) { if (required) err(where + ": missing \"" + key + "\""); return def; }
        if (!v.isDouble()) { err(where + ": \"" + key + "\" must be a number"); return def; }
        return v.toDouble();
    }
    QMatrix4x4 transform(const QJsonObject& o, const QString& where) {
        QMatrix4x4 m;
        QVector3D pos, rot, dir;
        if (vec3(o, "pos", pos, where)) m.translate(pos);
        const bool hasRot = vec3(o, "rot", rot, where), hasDir = vec3(o, "dir", dir, where);
        if (hasRot && hasDir) err(where + ": use either \"rot\" or \"dir\", not both");
        if (hasRot) { m.rotate(rot.z(), 0, 0, 1); m.rotate(rot.y(), 0, 1, 0); m.rotate(rot.x(), 1, 0, 0); }
        if (hasDir) {
            if (dir.lengthSquared() < 1e-12f) err(where + ": \"dir\" is zero");
            else m.rotate(QQuaternion::rotationTo({0, 0, 1}, dir.normalized()));
        }
        const QJsonValue sc = o.value("scale");
        if (sc.isDouble()) m.scale(float(sc.toDouble()));
        else if (sc.isArray()) { QVector3D s; if (vec3(o, "scale", s, where)) m.scale(s); }
        else if (!sc.isUndefined()) err(where + ": \"scale\" must be a number or an array of 3 numbers");
        const QString mir = o.value("mirror").toString();
        if (mir == "x") m.scale(-1, 1, 1);
        else if (mir == "y") m.scale(1, -1, 1);
        else if (mir == "z") m.scale(1, 1, -1);
        else if (!mir.isEmpty()) err(where + ": \"mirror\" must be \"x\", \"y\" or \"z\"");
        return m;
    }
    Vis vis(const QJsonObject& o, const QString& where) {
        const QString v = o.value("visible").toString("always");
        if (v == "always") return Vis::Always;
        if (v == "exterior") return Vis::Exterior;
        if (v == "interior") return Vis::Interior;
        if (v == "first-person") return Vis::FirstPerson;
        if (v == "pilot") return Vis::Pilot;
        err(where + ": \"visible\" must be \"always\", \"exterior\", \"interior\", \"first-person\" or \"pilot\"");
        return Vis::Always;
    }
};

// A palette-style material object. "texture" is resolved relative to baseDir.
Material parseMaterial(const QJsonObject& m, const QDir& baseDir, Ctx& c) {
    Material mat;
    mat.name = m.value("name").toString();
    const QString where = "material \"" + mat.name + "\"";
    if (mat.name.isEmpty()) c.err("material without a name");
    bool ok = true;
    mat.color = srgbHex(m.value("color").toString("#808080"), &ok);
    if (!ok) c.err(where + ": \"color\" must be \"#rrggbb\"");
    mat.metal = float(c.number(m, "metal", 0, where));
    mat.rough = float(c.number(m, "rough", 1, where));
    mat.opacity = float(c.number(m, "opacity", 1, where));
    if (!(mat.opacity > 0 && mat.opacity <= 1)) { c.err(where + ": \"opacity\" must be above 0, and at most 1"); mat.opacity = 1; }
    if (m.contains("emissive")) {
        mat.emissive = srgbHex(m.value("emissive").toString(), &ok) * float(c.number(m, "emissiveScale", 1, where));
        if (!ok) c.err(where + ": \"emissive\" must be \"#rrggbb\"");
    }
    mat.display = int(c.number(m, "display", -1, where));
    if (m.contains("texture")) {
        mat.texture = baseDir.filePath(m.value("texture").toString());
        if (!QFile::exists(mat.texture)) c.err(where + ": texture " + mat.texture + " not found");
    }
    return mat;
}

QString shortName(const QString& n) { const int i = n.lastIndexOf('/'); return i < 0 ? n : n.mid(i + 1); }

bool readJson(const QString& file, QJsonObject& out, QStringList& errors) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) { errors.push_back(file + ": cannot open"); return false; }
    const QByteArray text = f.readAll();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(text, &pe);
    if (pe.error != QJsonParseError::NoError) {
        const int line = int(std::count(text.begin(), text.begin() + std::min<qsizetype>(pe.offset, text.size()), '\n')) + 1;
        errors.push_back(QStringLiteral("%1: line %2: %3").arg(file).arg(line).arg(pe.errorString()));
        return false;
    }
    if (!doc.isObject()) { errors.push_back(file + ": top level must be a JSON object"); return false; }
    out = doc.object();
    return true;
}

// A shape-library primitive declared inline.
bool shapeMesh(const QJsonObject& o, Ctx& c, const QString& where, MeshData& out) {
    const QString type = o.value("shape").toString();
    auto num = [&](const char* k, double d, bool req = false) { return float(c.number(o, k, d, where, req)); };
    auto seg = [&](const char* k, int d) { return std::clamp(int(c.number(o, k, d, where)), 3, 512); };
    if (type == "box") {
        QVector3D s;
        if (!c.vec3(o, "size", s, where)) { c.err(where + ": box needs \"size\": [x, y, z]"); return false; }
        out = gen::box(s.x(), s.y(), s.z());
    } else if (type == "cylinder") {
        const float r = num("r", 0.5f);
        out = gen::cylinderZ(num("r0", r), num("r1", r), num("length", 1, true), seg("segments", 24), o.value("caps").toBool(true));
    } else if (type == "sphere") {
        out = gen::sphere(num("r", 0.5f, true), seg("segments", 24), seg("rings", 12));
    } else if (type == "torus") {
        out = gen::torus(num("R", 1, true), num("r", 0.1f, true), seg("sides", 8), seg("segments", 32), float(num("arc", 360) * kDegF));
    } else if (type == "quad") {
        const QJsonArray a = o.value("size").toArray();
        if (a.size() != 2) { c.err(where + ": quad needs \"size\": [width, depth]"); return false; }
        out = gen::quadXZ(float(a[0].toDouble()), float(a[1].toDouble()));
    } else if (type == "annulus") {
        out = gen::annulus(num("rIn", 0.5f, true), num("rOut", 1, true), seg("segments", 48));
    } else if (type == "lathe") {
        std::vector<std::pair<float, float>> prof;
        for (const QJsonValue& v : o.value("profile").toArray()) {
            const QJsonArray p = v.toArray();
            if (p.size() != 2) { c.err(where + ": lathe profile entries are [radius, z]"); return false; }
            prof.push_back({float(p[0].toDouble()), float(p[1].toDouble())});
        }
        if (prof.size() < 2) { c.err(where + ": lathe needs at least 2 profile points"); return false; }
        out = gen::lathe(prof, seg("segments", 24), float(num("phiStart", 0) * kDegF), float(num("phiLength", 360) * kDegF),
                         o.value("flat").toBool(false));
    } else {
        c.err(where + ": unknown shape \"" + type + "\" (box, cylinder, sphere, torus, quad, annulus, lathe)");
        return false;
    }
    return true;
}

void mergePiece(std::vector<Piece>& pieces, int mat, Vis vis, const MeshData& m, const QMatrix4x4& xf) {
    for (Piece& p : pieces)
        if (p.material == mat && p.vis == vis) { p.mesh.append(m, xf); return; }
    Piece p; p.material = mat; p.vis = vis; p.mesh.append(m, xf);
    pieces.push_back(std::move(p));
}

} // namespace

const Socket* PartDef::socket(const QString& sid) const {
    for (const Socket& s : sockets) if (s.id == sid) return &s;
    return nullptr;
}

int PartDef::triangles() const {
    int n = 0;
    for (const Piece& p : pieces) n += p.mesh.count() / 3;
    return n;
}

QMatrix4x4 Joint::transform(double channelValue) const {
    QMatrix4x4 m;
    const double v = std::clamp(channelValue * scale + offset, min, max);
    switch (type) {
    case JointType::Fixed: break;
    case JointType::Revolute:
        m.translate(pivot); m.rotate(float(v), axis); m.translate(-pivot);
        break;
    case JointType::Prismatic:
        m.translate(axis.normalized() * float(v));
        break;
    case JointType::Stretch: {
        const QVector3D a(std::fabs(axis.x()), std::fabs(axis.y()), std::fabs(axis.z()));
        m.translate(pivot); m.scale(QVector3D(1, 1, 1) + a.normalized() * float(v - 1)); m.translate(-pivot);
        break;
    }
    }
    return m;
}

int ShipModel::channelIndex(const QString& name) const {
    for (size_t i = 0; i < def->channels.size(); ++i) if (def->channels[i].name == name) return int(i);
    return -1;
}

std::vector<double> ShipModel::defaults() const {
    std::vector<double> v;
    for (const ChannelDef& c : def->channels) v.push_back(c.def);
    return v;
}

void ShipModel::pose(const QMatrix4x4& root, const std::vector<double>& ch, std::vector<QMatrix4x4>& out) const {
    out.resize(groups.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        const Group& g = groups[i];
        const QMatrix4x4 parent = g.parent < 0 ? root : out[size_t(g.parent)];
        const double v = g.channel >= 0 && size_t(g.channel) < ch.size() ? ch[size_t(g.channel)] : 0;
        out[i] = parent * g.base * g.joint.transform(v);
    }
}

int Library::material(const QString& name) const {
    for (size_t i = 0; i < materials_.size(); ++i) if (materials_[i].name.compare(name, Qt::CaseInsensitive) == 0) return int(i);
    return -1;
}

const PartDef* Library::part(const QString& id) const {
    auto it = parts_.find(id);
    return it == parts_.end() ? nullptr : it->second.get();
}

const ShipModel* Library::ship(const QString& id) const {
    auto it = ships_.find(id);
    return it == ships_.end() ? nullptr : it->second.get();
}

std::vector<const ShipModel*> Library::ships() const {
    std::vector<const ShipModel*> v;
    for (const auto& [id, s] : ships_) v.push_back(s.get());
    std::sort(v.begin(), v.end(), [](const ShipModel* a, const ShipModel* b) { return a->def->name < b->def->name; });
    return v;
}

bool Library::load(const QString& root, const QStringList& overlays) {
    root_ = root;
    overlays_ = overlays;
    errors_.clear(); warnings_.clear(); materials_.clear(); parts_.clear(); shipDefs_.clear(); ships_.clear();
    if (!loadPalette()) return false;
    const QString partsDir = root + "/parts";
    for (const QString& folder : QStringList{root} + overlays) {
        if (folder != root && !QFileInfo(folder).isDir()) { errors_.push_back(folder + ": no such folder"); continue; }
        const QString pd = folder + "/parts";
        // A part is a folder holding part.json and its meshes (id: the folder's path under parts/, e.g.
        // "weapons/coil-gun"). The older flat layout, <family>/<name>.part.json, still loads (id "<family>/<name>").
        QDirIterator pit(pd, {"part.json", "*.part.json"}, QDir::Files, QDirIterator::Subdirectories);
        QStringList partFiles;
        while (pit.hasNext()) partFiles.push_back(pit.next());
        partFiles.sort();
        for (const QString& f : partFiles) {
            // (absolute paths: relativeFilePath gives up on two relative ones, e.g. --assets assets)
            QString id = f.startsWith(':') ? QDir(pd).relativeFilePath(f) : QDir(QFileInfo(pd).absoluteFilePath()).relativeFilePath(QFileInfo(f).absoluteFilePath());
            if (QFileInfo(f).fileName() == "part.json") id = QFileInfo(id).path();
            else id.chop(int(strlen(".part.json")));
            loadPart(f, id);   // an overlay's part replaces the base's
        }
        QDirIterator sit(folder + "/ships", {"*.ship.json"}, QDir::Files);
        QStringList shipFiles;
        while (sit.hasNext()) shipFiles.push_back(sit.next());
        shipFiles.sort();
        folderShips_.clear();
        for (const QString& f : shipFiles) loadShip(f);
    }
    for (const auto& [id, def] : shipDefs_) assemble(*def);
    for (auto& [id, model] : ships_) buildSkins(*model);
    for (auto& [id, model] : ships_)   // skins may add materials: every remap covers the final list
        for (ShipModel::Skin& sk : model->skins)
            for (int i = int(sk.remap.size()); i < int(materials_.size()); ++i) sk.remap.push_back(i);
    if (parts_.empty()) errors_.push_back(partsDir + ": no parts found");
    if (ships_.empty()) errors_.push_back(root + "/ships: no ships found");
    return errors_.isEmpty();
}

int Library::addMaterial(const Material& m) {
    const int i = material(m.name);
    if (i >= 0) return i;
    materials_.push_back(m);
    return int(materials_.size()) - 1;
}

bool Library::loadPalette() {
    const QString file = root_ + "/palette.json";
    QJsonObject o;
    if (!readJson(file, o, errors_)) return false;
    Ctx c{file, &errors_, &warnings_};
    for (const QJsonValue& v : o.value("materials").toArray()) {
        const Material mat = parseMaterial(v.toObject(), QFileInfo(file).dir(), c);
        if (mat.name.isEmpty()) continue;
        if (mat.name.contains('/')) c.err("material \"" + mat.name + "\": palette names may not contain '/'");
        if (material(mat.name) >= 0) c.err("material \"" + mat.name + "\": defined twice");
        materials_.push_back(mat);
    }
    if (materials_.empty()) c.err("no materials");
    return c.ok;
}

void Library::loadPart(const QString& file, const QString& id) {
    QJsonObject o;
    if (!readJson(file, o, errors_)) return;
    Ctx c{file, &errors_, &warnings_};
    if (o.value("format").toString() != "sj-part/1") c.warn("expected \"format\": \"sj-part/1\"");
    auto p = std::make_unique<PartDef>();
    p->id = id;
    p->file = file;
    if (o.contains("id") && o.value("id").toString() != id) c.err("\"id\" is \"" + o.value("id").toString() + "\" but the file path says \"" + id + "\"");
    p->name = o.value("name").toString(id);
    p->category = o.value("category").toString();
    p->description = o.value("description").toString();
    p->attach = o.value("attach").toString();
    p->specs = o.value("specs").toObject();
    // "nozzle" marks a drive exit and must be true or false: a number (the part forge once wrote 1) read as false, and the
    // nozzle silently stopped counting as a drive
    if (p->specs.contains("nozzle") && !p->specs.value("nozzle").isBool()) c.err("specs \"nozzle\" must be true or false");
    const QDir dir = QFileInfo(file).dir();
    int k = 0;
    for (const QJsonValue& v : o.value("geometry").toArray()) {
        const QJsonObject g = v.toObject();
        const QString where = QStringLiteral("geometry[%1]").arg(k++);
        const QMatrix4x4 xf = c.transform(g, where);
        const Vis vis = c.vis(g, where);
        QString matOverride = g.value("material").toString();
        int over = -1;
        if (!matOverride.isEmpty()) {
            over = material(matOverride);
            if (over < 0) { c.warn(where + ": unknown material \"" + matOverride + "\", using Hull"); over = std::max(0, material("Hull")); }
        }
        if (g.contains("mesh")) {
            const QString path = dir.filePath(g.value("mesh").toString());
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) { c.err(where + ": cannot open mesh " + path); continue; }
            ObjResult r = parseObj(f.readAll());
            if (!r.error.isEmpty()) { c.err(path + ": " + r.error); continue; }
            if (r.faces == 0) c.warn(where + ": mesh " + path + " has no faces");
            std::map<QString, MtlMaterial> mtl;
            const QDir objDir = QFileInfo(path).dir();
            for (const QString& lib : r.mtllibs) {
                QFile mf(objDir.filePath(lib));
                if (!mf.open(QIODevice::ReadOnly)) { c.warn(where + ": material library " + mf.fileName() + " not found"); continue; }
                const QDir mtlDir = QFileInfo(mf.fileName()).dir();
                for (auto& [name, m] : parseMtl(mf.readAll())) {
                    if (!m.mapKd.isEmpty()) m.mapKd = mtlDir.filePath(m.mapKd);
                    mtl.emplace(name, m);
                }
            }
            for (auto& [mname, mesh] : r.byMaterial) {
                int mi = over;
                if (mi < 0 && !mname.contains('/')) mi = material(mname);   // palette names win
                if (mi < 0) {
                    auto it = mtl.find(mname);
                    if (it == mtl.end()) {
                        c.warn(path + ": material \"" + mname + "\" is not in the palette or the .mtl, using Hull");
                        mi = std::max(0, material("Hull"));
                    } else {
                        const MtlMaterial& m = it->second;
                        Material local;
                        local.name = id + "/" + mname;
                        local.color = m.kd;
                        local.metal = m.pm >= 0 ? m.pm : 0.2f;
                        local.rough = m.pr >= 0 ? m.pr : std::clamp(1.0f - std::sqrt(std::max(0.0f, m.ns) / 1000.0f), 0.05f, 1.0f);
                        local.emissive = m.ke;
                        if (!m.mapKd.isEmpty()) {
                            if (QFile::exists(m.mapKd)) local.texture = m.mapKd;
                            else c.warn(where + ": texture " + m.mapKd + " not found");
                        }
                        mi = addMaterial(local);
                    }
                }
                mergePiece(p->pieces, mi, vis, mesh, xf);
            }
        } else if (g.contains("shape")) {
            if (over < 0) { c.err(where + ": shapes need a \"material\""); continue; }
            MeshData m;
            if (shapeMesh(g, c, where, m)) mergePiece(p->pieces, over, vis, m, xf);
        } else {
            c.err(where + ": needs \"mesh\" or \"shape\"");
        }
    }
    if (p->pieces.empty()) c.warn("part has no geometry");
    k = 0;
    for (const QJsonValue& v : o.value("sockets").toArray()) {
        const QJsonObject s = v.toObject();
        const QString where = QStringLiteral("sockets[%1]").arg(k++);
        Socket so{s.value("id").toString(), s.value("type").toString(), c.transform(s, where)};
        if (so.id.isEmpty()) c.err(where + ": missing \"id\"");
        else if (p->socket(so.id)) c.err(where + ": socket \"" + so.id + "\" defined twice");
        p->sockets.push_back(so);
    }
    if (c.ok) parts_[id] = std::move(p);
}

void Library::loadShip(const QString& file) {
    QJsonObject o;
    if (!readJson(file, o, errors_)) return;
    Ctx c{file, &errors_, &warnings_};
    if (o.value("format").toString() != "sj-ship/1") c.warn("expected \"format\": \"sj-ship/1\"");
    auto s = std::make_unique<ShipDef>();
    QString stem = QFileInfo(file).fileName();
    stem.chop(int(strlen(".ship.json")));
    s->id = o.value("id").toString(stem);
    if (s->id != stem) c.err("\"id\" is \"" + s->id + "\" but the file name says \"" + stem + "\"");
    s->file = file;
    s->name = o.value("name").toString(s->id);
    s->cls = o.value("class").toString();
    s->description = o.value("description").toString();
    s->flyable = o.value("flyable").toBool(false);
    s->specs = o.value("specs").toObject();
    s->flight = o.value("flight").toObject();
    for (const QJsonValue& v : o.value("channels").toArray()) {
        const QJsonObject ch = v.toObject();
        ChannelDef d;
        d.name = ch.value("name").toString();
        const QString where = "channel \"" + d.name + "\"";
        if (d.name.isEmpty()) { c.err("channel without a name"); continue; }
        d.min = c.number(ch, "min", 0, where);
        d.max = c.number(ch, "max", 0, where);
        d.def = c.number(ch, "default", 0, where);
        d.note = ch.value("note").toString();
        s->channels.push_back(d);
    }
    for (const QJsonValue& v : o.value("skins").toArray()) {
        const QJsonObject sk = v.toObject();
        SkinDef d;
        d.id = sk.value("id").toString();
        const QString where = "skin \"" + d.id + "\"";
        if (d.id.isEmpty()) { c.err("skin without an \"id\""); continue; }
        d.name = sk.value("name").toString(d.id);
        d.description = sk.value("description").toString();
        const QJsonObject sw = sk.value("swap").toObject();
        for (auto it = sw.begin(); it != sw.end(); ++it) d.swaps.push_back({it.key(), it.value().toString()});
        for (const QJsonValue& mv : sk.value("materials").toArray()) {
            Material m = parseMaterial(mv.toObject(), QFileInfo(file).dir(), c);
            if (!m.name.isEmpty()) d.materials.push_back(m);
        }
        s->skins.push_back(d);
    }
    for (const QJsonValue& v : o.value("screens").toArray()) {
        const QJsonObject so = v.toObject();
        ScreenDef d;
        d.id = so.value("id").toString();
        const QString where = "screen \"" + d.id + "\"";
        if (d.id.isEmpty()) { c.err("screen without an \"id\""); continue; }
        d.display = int(c.number(so, "display", 0, where));
        const QJsonArray sz = so.value("size").toArray();
        if (!sz.isEmpty()) {
            if (sz.size() != 2) c.err(where + ": \"size\" must be [width, height]");
            else { d.width = sz[0].toInt(); d.height = sz[1].toInt(); }
        }
        if (d.display < 0 || d.display > 15) c.err(where + ": \"display\" must be 0-15");
        if (d.width < 16 || d.height < 16 || d.width > 2048 || d.height > 2048) c.err(where + ": \"size\" must be 16-2048 pixels each way");
        d.task = so.value("task").toString();
        d.transparent = so.value("transparent").toBool(false);
        d.opacity = so.value("opacity").toDouble(1);
        d.brightness = so.value("brightness").toDouble(1);
        if (d.opacity < 0 || d.opacity > 1) c.err(where + ": \"opacity\" must be 0-1");
        if (d.brightness < 0 || d.brightness > 4) c.err(where + ": \"brightness\" must be 0-4");
        d.power = so.value("power").toString("on");
        if (d.power != "on" && d.power != "off" && d.power != "hidden") c.err(where + ": \"power\" must be on, off or hidden");
        for (const ScreenDef& e : s->screens) {
            if (e.id == d.id) c.err(where + ": two screens with this id");
            if (e.display == d.display) c.err(where + ": display " + QString::number(d.display) + " is already screen \"" + e.id + "\"");
        }
        s->screens.push_back(d);
    }
    for (const QJsonValue& v : o.value("shots").toArray()) {
        const QJsonObject so = v.toObject();
        ShotDef d;
        d.id = so.value("id").toString();
        const QString where = "shot \"" + d.id + "\"";
        if (d.id.isEmpty()) { c.err("shot without an \"id\""); continue; }
        d.name = so.value("name").toString(d.id);
        auto camera = [&](const QJsonObject& co, const QString& w) {
            ShotCamera k;
            k.yaw = c.number(co, "yaw", 0, w);
            k.pitch = c.number(co, "pitch", 0, w);
            k.dist = c.number(co, "dist", 5, w);
            const QJsonValue lv = co.value("look");
            if (lv.isString()) {   // "eye", or a node id (checked once the nodes are read)
                k.eye = lv.toString() == "eye";
                if (!k.eye) k.node = lv.toString();
                if (k.node.isEmpty() && !k.eye) c.err(w + ": \"look\" must be [x, y, z], \"eye\" or a node id");
            } else if (!lv.isUndefined()) {
                const QJsonArray la = lv.toArray();
                if (la.size() != 3) c.err(w + ": \"look\" must be [x, y, z], \"eye\" or a node id");
                else k.look = QVector3D(float(la[0].toDouble()), float(la[1].toDouble()), float(la[2].toDouble()));
            }
            if (k.dist < 0.3 || k.dist > 400) c.err(w + ": \"dist\" must be 0.3-400 m");
            if (k.pitch < -89 || k.pitch > 89) c.err(w + ": \"pitch\" must be -89 to 89 deg");
            return k;
        };
        if (!so.value("from").isObject()) { c.err(where + ": needs a \"from\" camera"); continue; }
        d.from = camera(so.value("from").toObject(), where + " from");
        d.to = so.value("to").isObject() ? camera(so.value("to").toObject(), where + " to") : d.from;
        d.seconds = so.value("to").isObject() ? c.number(so, "seconds", 3, where) : 0;
        if (d.seconds < 0 || d.seconds > 20) c.err(where + ": \"seconds\" must be 0-20");
        for (const ShotDef& e : s->shots) if (e.id == d.id) c.err(where + ": two shots with this id");
        s->shots.push_back(d);
    }
    int k = 0;
    for (const QJsonValue& v : o.value("nodes").toArray()) {
        const QJsonObject n = v.toObject();
        NodeDef d;
        d.id = n.value("id").toString();
        const QString where = d.id.isEmpty() ? QStringLiteral("nodes[%1]").arg(k) : "node \"" + d.id + "\"";
        ++k;
        if (d.id.isEmpty()) c.err(where + ": missing \"id\"");
        d.parent = n.value("parent").toString();
        d.part = n.value("part").toString();
        d.socket = n.value("socket").toString();
        d.note = n.value("note").toString();
        d.xf = c.transform(n, where);
        d.vis = c.vis(n, where);
        if (n.contains("joint")) {
            const QJsonObject j = n.value("joint").toObject();
            const QString jt = j.value("type").toString("fixed");
            Joint& J = d.joint;
            if (jt == "fixed") J.type = JointType::Fixed;
            else if (jt == "revolute") J.type = JointType::Revolute;
            else if (jt == "prismatic") J.type = JointType::Prismatic;
            else if (jt == "stretch") J.type = JointType::Stretch;
            else c.err(where + ": joint type must be fixed, revolute, prismatic or stretch");
            c.vec3(j, "axis", J.axis, where);
            c.vec3(j, "pivot", J.pivot, where);
            if (J.axis.lengthSquared() < 1e-12f) c.err(where + ": joint axis is zero");
            J.channel = j.value("channel").toString();
            J.scale = c.number(j, "scale", 1, where);
            J.offset = c.number(j, "offset", 0, where);
            J.min = c.number(j, "min", J.min, where);
            J.max = c.number(j, "max", J.max, where);
            J.maxRate = c.number(j, "maxRate", 0, where);
            J.maxEffort = c.number(j, J.type == JointType::Revolute ? "maxTorque" : "maxForce", 0, where);
            J.stiffness = c.number(j, "stiffness", 0, where);
            J.damping = c.number(j, "damping", 0, where);
            if (J.type != JointType::Fixed) {
                if (J.channel.isEmpty()) c.err(where + ": moving joints need a \"channel\"");
                else if (std::none_of(s->channels.begin(), s->channels.end(), [&](const ChannelDef& ch) { return ch.name == J.channel; }))
                    c.err(where + ": channel \"" + J.channel + "\" is not declared in \"channels\"");
            }
            if (J.type == JointType::Stretch) {
                const QVector3D a = J.axis.normalized();
                const int nz = (std::fabs(a.x()) > 1e-6f) + (std::fabs(a.y()) > 1e-6f) + (std::fabs(a.z()) > 1e-6f);
                if (nz != 1) c.err(where + ": stretch joints need an axis along X, Y or Z");
            }
        }
        for (const NodeDef& o2 : s->nodes) if (o2.id == d.id) c.err(where + ": node id used twice");
        s->nodes.push_back(d);
    }
    if (s->nodes.empty()) c.err("no nodes");
    static const QStringList kKinds{"drive", "core", "shield", "tank", "radiator", "rcs", "gun", "gimbal", "cockpit", "life_support", "boom", "structure"};
    for (const QJsonValue& v : o.value("components").toArray()) {
        const QJsonObject co = v.toObject();
        ComponentDef d;
        d.id = co.value("id").toString();
        const QString where = "component \"" + d.id + "\"";
        if (d.id.isEmpty()) { c.err("component without an \"id\""); continue; }
        d.kind = co.value("kind").toString();
        if (!kKinds.contains(d.kind)) c.err(where + ": \"kind\" must be one of " + kKinds.join(", "));
        for (const QJsonValue& nv : co.value("nodes").toArray()) {
            const QString n = nv.toString();
            if (std::none_of(s->nodes.begin(), s->nodes.end(), [&](const NodeDef& nd) { return nd.id == n; })) c.err(where + ": no node \"" + n + "\"");
            d.nodes << n;
        }
        d.damageable = co.value("damageable").toBool(false);
        for (const QJsonValue& lv : co.value("outline").toArray()) {
            std::vector<QPointF> loop;
            for (const QJsonValue& pv : lv.toArray()) {
                const QJsonArray pa = pv.toArray();
                if (pa.size() != 2) { c.err(where + ": outline points must be [x, z]"); break; }
                loop.push_back(QPointF(pa[0].toDouble(), pa[1].toDouble()));
            }
            if (loop.size() < 3) c.err(where + ": an outline loop needs 3 points or more");
            d.outline.push_back(std::move(loop));
        }
        if (d.damageable && (d.nodes.isEmpty() || d.outline.empty())) c.err(where + ": a damageable component needs \"nodes\" and an \"outline\"");
        for (const ComponentDef& e : s->components) if (e.id == d.id) c.err(where + ": two components with this id");
        s->components.push_back(std::move(d));
    }
    for (const ShotDef& sh : s->shots)
        for (const ShotCamera* k : {&sh.from, &sh.to}) {
            if (k->node.isEmpty()) continue;
            bool found = false;
            for (const NodeDef& n : s->nodes) found |= n.id == k->node;
            if (!found) c.err("shot \"" + sh.id + "\": \"look\" names no node \"" + k->node + "\"");
        }
    if (folderShips_.contains(s->id)) c.err("ship id \"" + s->id + "\" used twice");
    folderShips_.insert(s->id);
    if (c.ok) shipDefs_[s->id] = std::move(s);   // a later folder's ship replaces an earlier one's
}

void Library::buildSkins(ShipModel& model) {
    const ShipDef& def = *model.def;
    Ctx c{def.file, &errors_, &warnings_};
    auto identity = [this] { std::vector<int> r(materials_.size()); for (size_t i = 0; i < r.size(); ++i) r[i] = int(i); return r; };
    model.skins.push_back({"default", "As built", "", identity()});
    for (const SkinDef& sd : def.skins) {
        ShipModel::Skin sk{sd.id, sd.name, sd.description, {}};
        std::map<QString, int> local;
        for (Material m : sd.materials) {
            const QString shortN = m.name;
            m.name = def.id + "/" + sd.id + "/" + shortN;
            local[shortN] = addMaterial(m);
        }
        sk.remap = identity();
        for (const auto& [from, to] : sd.swaps) {
            int target = local.count(to) ? local[to] : material(to);
            if (target < 0) { c.err("skin \"" + sd.id + "\": replacement material \"" + to + "\" not found"); continue; }
            bool any = false;
            for (size_t i = 0; i < materials_.size(); ++i)
                if (materials_[i].name == from || shortName(materials_[i].name) == from) { sk.remap[i] = target; any = true; }
            if (!any) c.warn("skin \"" + sd.id + "\": no material named \"" + from + "\"");
        }
        model.skins.push_back(sk);
    }
}

void Library::assemble(const ShipDef& def) {
    Ctx c{def.file, &errors_, &warnings_};
    std::map<QString, int> index;
    for (size_t i = 0; i < def.nodes.size(); ++i) index[def.nodes[i].id] = int(i);
    std::vector<std::vector<int>> children(def.nodes.size());
    int root = -1;
    for (size_t i = 0; i < def.nodes.size(); ++i) {
        const NodeDef& n = def.nodes[i];
        if (n.parent.isEmpty()) {
            if (root >= 0) c.err("node \"" + n.id + "\": a second root (only one node may omit \"parent\")");
            root = int(i);
        } else if (!index.count(n.parent)) {
            c.err("node \"" + n.id + "\": parent \"" + n.parent + "\" does not exist");
        } else {
            children[size_t(index[n.parent])].push_back(int(i));
        }
        if (!n.part.isEmpty() && !part(n.part)) c.err("node \"" + n.id + "\": part \"" + n.part + "\" not found");
        if (!n.socket.isEmpty() && n.parent.isEmpty()) c.err("node \"" + n.id + "\": a socket needs a parent");
    }
    if (root < 0) { c.err("no root node (one node must omit \"parent\")"); return; }
    if (!c.ok) return;

    auto model = std::make_unique<ShipModel>();
    model->def = &def;
    model->groups.push_back({def.nodes[size_t(root)].id, -1, QMatrix4x4(), Joint{}, -1, {}});
    int visited = 0;
    std::function<void(int, int, const QMatrix4x4&, const PartDef*, Vis)> visit =
        [&](int ni, int group, const QMatrix4x4& parentInGroup, const PartDef* parentPart, Vis inherited) {
        ++visited;
        const NodeDef& n = def.nodes[size_t(ni)];
        const PartDef* p = n.part.isEmpty() ? nullptr : part(n.part);
        QMatrix4x4 local = n.xf;
        if (!n.socket.isEmpty()) {
            const Socket* s = parentPart ? parentPart->socket(n.socket) : nullptr;
            if (!s) { c.err("node \"" + n.id + "\": parent part has no socket \"" + n.socket + "\""); return; }
            local = s->xf * n.xf;
            if (p && !p->attach.isEmpty() && !s->type.isEmpty() && p->attach != s->type)
                c.warn("node \"" + n.id + "\": part attaches by \"" + p->attach + "\" but socket \"" + n.socket + "\" is \"" + s->type + "\"");
        }
        QMatrix4x4 inGroup = parentInGroup * local;
        if (ni != root && n.joint.type != JointType::Fixed) {
            int ch = -1;
            for (size_t i = 0; i < def.channels.size(); ++i) if (def.channels[i].name == n.joint.channel) ch = int(i);
            model->groups.push_back({n.id, group, inGroup, n.joint, ch, {}});
            group = int(model->groups.size()) - 1;
            inGroup = QMatrix4x4();
        }
        const Vis vis = n.vis != Vis::Always ? n.vis : inherited;
        if (p)
            for (const Piece& pc : p->pieces)
                mergePiece(model->groups[size_t(group)].pieces, pc.material, vis != Vis::Always ? vis : pc.vis, pc.mesh, inGroup);
        model->nodes.push_back({n.id, n.part, group, inGroup});
        for (int ch : children[size_t(ni)]) visit(ch, group, inGroup, p, vis);
    };
    visit(root, 0, QMatrix4x4(), nullptr, Vis::Always);
    if (visited != int(def.nodes.size())) c.err("some nodes are not connected to the root (a parent cycle?)");
    if (!c.ok) return;

    std::vector<QMatrix4x4> poses;
    model->pose(QMatrix4x4(), model->defaults(), poses);
    float r2 = 0;
    for (size_t g = 0; g < model->groups.size(); ++g)
        for (const Piece& pc : model->groups[g].pieces) {
            model->triangles += pc.mesh.count() / 3;
            for (size_t i = 0; i + 7 < pc.mesh.data.size(); i += 8)
                r2 = std::max(r2, poses[g].map(QVector3D(pc.mesh.data[i], pc.mesh.data[i + 1], pc.mesh.data[i + 2])).lengthSquared());
        }
    model->radius = std::sqrt(r2);
    if (model->triangles == 0) c.warn("ship has no geometry");
    ships_[def.id] = std::move(model);
}

} // namespace sj::asset
