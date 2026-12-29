#include "assets/ShipPackage.h"

#include "assets/ShipSpecBuild.h"
#include "core/Conformance.h"

#include <QDataStream>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <map>

namespace sj::asset {

namespace {
constexpr quint32 kMagic = 0x534A504B;   // "SJPK"
constexpr quint16 kVersion = 1;
const QStringList kTypes{"json", "obj", "mtl", "png", "jpg", "jpeg"};

// A path a package may hold: relative, under parts/ or ships/, plain names, a known file type
bool safePath(const QString& p) {
    static const QRegularExpression re("^(parts|ships)(/[A-Za-z0-9_][A-Za-z0-9_.\\-]*)+$");
    if (!re.match(p).hasMatch() || p.contains("..")) return false;
    return kTypes.contains(QFileInfo(p).suffix().toLower());
}

bool readFile(const QString& path, QByteArray& out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    out = f.readAll();
    return true;
}

// Every "texture" string in a ship file (materials and skins), relative to the file
void textures(const QJsonValue& v, QSet<QString>& out) {
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (it.key() == "texture" && it.value().isString()) out.insert(it.value().toString());
            else textures(it.value(), out);
        }
    } else if (v.isArray()) {
        for (const QJsonValue& x : v.toArray()) textures(x, out);
    }
}
} // namespace

bool packShip(const Library& lib, const QString& shipId, quint64 fingerprint, QByteArray& out, QString& why) {
    const ShipModel* m = lib.ship(shipId);
    if (!m) { why = "no ship \"" + shipId + "\""; return false; }
    std::map<QString, QString> files;   // package path -> source path
    const QFileInfo shipFile(m->def->file);
    files["ships/" + shipFile.fileName()] = m->def->file;
    {   // textures the ship file names
        QByteArray d;
        if (!readFile(m->def->file, d)) { why = "can't read " + m->def->file; return false; }
        QSet<QString> tex;
        textures(QJsonDocument::fromJson(d).object(), tex);
        for (const QString& t : tex) files["ships/" + QDir::cleanPath(t)] = shipFile.dir().filePath(t);
    }
    QSet<QString> parts;
    for (const NodeDef& n : m->def->nodes) if (!n.part.isEmpty()) parts.insert(n.part);
    for (const QString& id : parts) {
        const PartDef* p = lib.part(id);
        if (!p) { why = "no part \"" + id + "\""; return false; }
        const QFileInfo pf(p->file);
        if (pf.fileName() == "part.json") {   // a part folder: everything in it
            QDirIterator it(pf.path(), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                const QString rel = QDir(pf.path()).relativeFilePath(f);
                if (kTypes.contains(QFileInfo(f).suffix().toLower())) files["parts/" + id + "/" + rel] = f;
            }
        } else {                              // the older flat layout: its family folder
            const QString family = id.section('/', 0, -2);
            QDirIterator it(pf.path(), QDir::Files);
            while (it.hasNext()) {
                const QString f = it.next();
                if (kTypes.contains(QFileInfo(f).suffix().toLower())) files["parts/" + family + "/" + QFileInfo(f).fileName()] = f;
            }
        }
    }
    out.clear();
    QDataStream s(&out, QIODevice::WriteOnly);
    s.setVersion(QDataStream::Qt_6_0);
    s << kMagic << kVersion << shipId << fingerprint << quint32(files.size());
    qint64 total = 0;
    for (const auto& [path, src] : files) {
        if (!safePath(path)) { why = "can't pack " + path + " (names must be plain: letters, digits, _ . -)"; return false; }
        QByteArray d;
        if (!readFile(src, d)) { why = "can't read " + src; return false; }
        total += d.size();
        s << path << qCompress(d, 9);
    }
    if (total > kPackageMaxBytes) { why = QString("too big: %1 MB (limit %2)").arg(total >> 20).arg(kPackageMaxBytes >> 20); return false; }
    if (int(files.size()) > kPackageMaxFiles) { why = QString("too many files: %1 (limit %2)").arg(files.size()).arg(kPackageMaxFiles); return false; }
    return true;
}

// Walks a package, checking every entry; calls `each` with each file (path, unpacked bytes) if given
template <class F>
static bool walk(const QByteArray& pkg, PackageInfo& info, QString& why, F each) {
    QDataStream s(pkg);
    s.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0, n = 0;
    quint16 ver = 0;
    s >> magic >> ver;
    if (s.status() != QDataStream::Ok || magic != kMagic) { why = "not a ship package"; return false; }
    if (ver != kVersion) { why = QString("package version %1 (this build reads %2)").arg(ver).arg(kVersion); return false; }
    s >> info.shipId >> info.fingerprint >> n;
    if (s.status() != QDataStream::Ok || int(n) > kPackageMaxFiles || n == 0) { why = "bad package header"; return false; }
    info.files = int(n);
    info.bytes = 0;
    QSet<QString> seen;
    bool hasShip = false;
    for (quint32 i = 0; i < n; ++i) {
        QString path;
        QByteArray z;
        s >> path >> z;
        if (s.status() != QDataStream::Ok) { why = "package cut short"; return false; }
        if (!safePath(path) || seen.contains(path)) { why = "bad path in package: " + path.left(80); return false; }
        seen.insert(path);
        // qCompress stores the unpacked size first (big-endian): check it before unpacking
        if (z.size() < 4) { why = "bad entry " + path; return false; }
        const quint32 size = quint32(uchar(z[0])) << 24 | quint32(uchar(z[1])) << 16 | quint32(uchar(z[2])) << 8 | uchar(z[3]);
        info.bytes += size;
        if (info.bytes > kPackageMaxBytes) { why = QString("package too big (limit %1 MB)").arg(kPackageMaxBytes >> 20); return false; }
        const QByteArray d = qUncompress(z);
        if (d.size() != qsizetype(size)) { why = "bad entry " + path; return false; }
        hasShip |= path == "ships/" + info.shipId + ".ship.json" || (path.startsWith("ships/") && path.endsWith(".ship.json") && path.count('/') == 1);
        if (!each(path, d)) { why = "can't write " + path; return false; }
    }
    if (!hasShip) { why = "no ship file in package"; return false; }
    return true;
}

bool readPackageInfo(const QByteArray& pkg, PackageInfo& info, QString& why) {
    return walk(pkg, info, why, [](const QString&, const QByteArray&) { return true; });
}

bool unpackShip(const QByteArray& pkg, const QString& dir, PackageInfo& info, QString& why) {
    if (!readPackageInfo(pkg, info, why)) return false;   // check it all before writing anything
    QDir d(dir);
    if (d.exists() && !d.isEmpty()) { why = dir + " isn't empty"; return false; }
    return walk(pkg, info, why, [&](const QString& path, const QByteArray& data) {
        const QString out = QDir(dir).filePath(path);
        QDir().mkpath(QFileInfo(out).path());
        QFile f(out);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
    });
}

bool loadPackage(const QString& root, const QString& dir, const PackageInfo& info, Library& lib, sj::ShipSpec& spec, QString& why) {
    if (!lib.load(root, {dir})) { why = lib.errors().value(0, "the package doesn't load"); return false; }
    const ShipModel* m = lib.ship(info.shipId);
    if (!m) { why = "the package has no ship \"" + info.shipId + "\""; return false; }
    QStringList problems;
    if (!buildShipSpec(lib, *m, spec, problems)) { why = problems.value(0, "its flight figures don't build"); return false; }
    const quint64 fp = sj::specFingerprint(spec);
    if (fp != info.fingerprint) { why = "it doesn't build to the hull its sender flies (fingerprints differ)"; return false; }
    spec.fingerprint = fp;
    return true;
}

QStringList budgetProblems(const sj::ShipSpec& s, const ShipModel& m, qint64 bytes) {
    QStringList p;
    auto over = [&](bool bad, const QString& what) { if (bad) p << what; };
    const double full = sj::massProps(s, s.propMax, 0, std::vector<int>(s.coilguns.muzzles.size(), s.coilguns.rounds)).mass;
    const double accel = sj::Conformance::maxAccel(s);
    const double slugJ = 0.5 * s.coilguns.slugMass * s.coilguns.slugSpeed * s.coilguns.slugSpeed;
    over(bytes > 16 << 20, QString("files %1 MB, limit 16").arg(bytes / 1048576.0, 0, 'f', 1));
    over(m.triangles > 200000, QString("%1 triangles, limit 200,000").arg(m.triangles));
    over(full > 2e6, QString("mass %1 t, limit 2,000").arg(full / 1000, 0, 'f', 0));
    over(accel > 40 * 9.81, QString("acceleration up to %1 g, limit 40").arg(accel / 9.81, 0, 'f', 0));
    over(s.bodyRateMax > 360 * sj::kDeg, QString("turns at %1 deg/s, limit 360").arg(s.bodyRateMax / sj::kDeg, 0, 'f', 0));
    over(s.repeaters.rate * s.repeaters.muzzles.size() > 0 && s.repeaters.rate > 30, QString("repeaters fire %1 a second, limit 30").arg(s.repeaters.rate));
    over(s.repeaters.boltSpeed > 30e3, QString("bolts at %1 km/s, limit 30").arg(s.repeaters.boltSpeed / 1000));
    over(slugJ > 2e9, QString("coilgun slugs carry %1 GJ, limit 2").arg(slugJ / 1e9, 0, 'f', 1));
    over(s.coilguns.rounds * int(s.coilguns.muzzles.size()) > 100, QString("%1 coilgun rounds, limit 100").arg(s.coilguns.rounds * int(s.coilguns.muzzles.size())));
    over(s.jetPower > 2e12, QString("drive power %1 GW, limit 2,000").arg(s.jetPower / 1e9, 0, 'f', 0));
    return p;
}

QString packageSummary(const sj::ShipSpec& s, const ShipModel& m, qint64 bytes) {
    const double full = sj::massProps(s, s.propMax, 0, std::vector<int>(s.coilguns.muzzles.size(), s.coilguns.rounds)).mass;
    return QString("%1 (%2): %3 t, up to %4 g, %5 repeaters, %6 coilguns, %7 triangles, %8 MB")
        .arg(QString::fromStdString(s.name), m.def->cls.isEmpty() ? QString("no class") : m.def->cls)
        .arg(full / 1000, 0, 'f', 1).arg(sj::Conformance::maxAccel(s) / 9.81, 0, 'f', 0)
        .arg(s.repeaters.muzzles.size()).arg(s.coilguns.muzzles.size()).arg(m.triangles).arg(bytes / 1048576.0, 0, 'f', 1);
}

} // namespace sj::asset
