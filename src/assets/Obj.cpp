#include "assets/Obj.h"

#include <QStringList>

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <unordered_map>

namespace sj::asset {

namespace {

// Splits on spaces/tabs without allocating per token.
struct Tok {
    const char* p; const char* end;
    bool next(const char*& s, const char*& e) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r')) ++p;
        if (p >= end) return false;
        s = p;
        while (p < end && *p != ' ' && *p != '\t' && *p != '\r') ++p;
        e = p;
        return true;
    }
};

bool num(const char* s, const char* e, float& out) {
    char buf[64];
    const size_t n = size_t(e - s);
    if (n == 0 || n >= sizeof buf) return false;
    std::memcpy(buf, s, n); buf[n] = 0;
    char* end = nullptr;
    out = std::strtof(buf, &end);
    return end == buf + n;
}

bool idx(const char* s, const char* e, int count, int& out) {
    if (s == e) { out = -1; return true; }
    char buf[32];
    const size_t n = size_t(e - s);
    if (n >= sizeof buf) return false;
    std::memcpy(buf, s, n); buf[n] = 0;
    char* end = nullptr;
    const long v = std::strtol(buf, &end, 10);
    if (end != buf + n || v == 0) return false;
    out = v > 0 ? int(v - 1) : count + int(v);
    return out >= 0 && out < count;
}

} // namespace

ObjResult parseObj(const QByteArray& text) {
    ObjResult r;
    std::vector<QVector3D> V, N;
    std::vector<std::array<float, 2>> T;
    QString mat;
    const char* p = text.constData();
    const char* end = p + text.size();
    int line = 0;
    struct Corner { int v, t, n; };
    std::vector<Corner> poly;
    auto fail = [&](const QString& why) { r.error = QStringLiteral("line %1: %2").arg(line).arg(why); r.byMaterial.clear(); return r; };
    while (p < end) {
        const char* eol = static_cast<const char*>(std::memchr(p, '\n', size_t(end - p)));
        if (!eol) eol = end;
        ++line;
        Tok t{p, eol};
        p = eol + 1;
        const char *s, *e;
        if (!t.next(s, e) || *s == '#') continue;
        const std::string_view key(s, size_t(e - s));
        if (key == "v" || key == "vn") {
            float c[3];
            for (float& x : c) { if (!t.next(s, e) || !num(s, e, x)) return fail("bad " + QString::fromUtf8(key.data(), int(key.size()))); }
            (key == "v" ? V : N).push_back({c[0], c[1], c[2]});
        } else if (key == "vt") {
            std::array<float, 2> c{0, 0};
            if (!t.next(s, e) || !num(s, e, c[0])) return fail("bad vt");
            if (t.next(s, e) && !num(s, e, c[1])) return fail("bad vt");
            T.push_back(c);
        } else if (key == "f") {
            poly.clear();
            while (t.next(s, e)) {
                const char* sl1 = static_cast<const char*>(std::memchr(s, '/', size_t(e - s)));
                const char* sl2 = sl1 ? static_cast<const char*>(std::memchr(sl1 + 1, '/', size_t(e - sl1 - 1))) : nullptr;
                Corner c{-1, -1, -1};
                if (!idx(s, sl1 ? sl1 : e, int(V.size()), c.v) || c.v < 0) return fail("bad vertex index");
                if (sl1 && !idx(sl1 + 1, sl2 ? sl2 : e, int(T.size()), c.t)) return fail("bad texture index");
                if (sl2 && !idx(sl2 + 1, e, int(N.size()), c.n)) return fail("bad normal index");
                poly.push_back(c);
            }
            if (poly.size() < 3) return fail("face with fewer than 3 vertices");
            MeshData& m = r.byMaterial[mat];
            for (size_t k = 1; k + 1 < poly.size(); ++k) {
                const Corner tri[3] = {poly[0], poly[k], poly[k + 1]};
                const QVector3D flat = QVector3D::crossProduct(V[tri[1].v] - V[tri[0].v], V[tri[2].v] - V[tri[0].v]).normalized();
                for (const Corner& c : tri) {
                    const QVector3D n = c.n >= 0 ? N[c.n] : flat;
                    const float u = c.t >= 0 ? T[c.t][0] : 0, v = c.t >= 0 ? T[c.t][1] : 0;
                    m.vert(V[c.v], n, u, v);
                }
            }
            ++r.faces;
        } else if (key == "mtllib") {
            while (t.next(s, e)) r.mtllibs.push_back(QString::fromUtf8(s, int(e - s)));
        } else if (key == "usemtl") {
            mat = t.next(s, e) ? QString::fromUtf8(s, int(e - s)) : QString();
        }
        // o, g, s, mtllib, l, p and anything else: ignored
    }
    return r;
}

std::map<QString, MtlMaterial> parseMtl(const QByteArray& text) {
    std::map<QString, MtlMaterial> out;
    MtlMaterial* cur = nullptr;
    for (const QByteArray& raw : text.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const int sp = line.indexOf(' ');
        const QByteArray key = sp < 0 ? line : line.left(sp);
        const QByteArray rest = sp < 0 ? QByteArray() : line.mid(sp + 1).trimmed();
        const QList<QByteArray> f = rest.simplified().split(' ');
        auto v3 = [&] { return QVector3D(f.value(0).toFloat(), f.value(1, f.value(0)).toFloat(), f.value(2, f.value(0)).toFloat()); };
        if (key == "newmtl") { cur = &out[QString::fromUtf8(rest)]; continue; }
        if (!cur) continue;
        if (key == "Kd") cur->kd = v3();
        else if (key == "Ks") cur->ks = v3();
        else if (key == "Ke") cur->ke = v3();
        else if (key == "Ns") cur->ns = rest.toFloat();
        else if (key == "Pr") cur->pr = rest.toFloat();
        else if (key == "Pm") cur->pm = rest.toFloat();
        else if (key == "map_Kd" && !f.isEmpty()) cur->mapKd = QString::fromUtf8(f.last());   // options before the file name are ignored
    }
    return out;
}

QByteArray writeObj(const std::map<QString, MeshData>& byMaterial, const QString& objectName,
                    const QStringList& header, const QString& mtllib) {
    QByteArray out;
    for (const QString& h : header) out += "# " + h.toUtf8() + "\n";
    if (!mtllib.isEmpty()) out += "mtllib " + mtllib.toUtf8() + "\n";
    out += "o " + objectName.toUtf8() + "\n";
    // De-duplicate on values rounded to the written precision.
    auto key3 = [](float a, float b, float c, double q) {
        return QStringLiteral("%1 %2 %3").arg(std::round(a * q) / q, 0, 'g', 9).arg(std::round(b * q) / q, 0, 'g', 9).arg(std::round(c * q) / q, 0, 'g', 9);
    };
    std::unordered_map<QString, int> vi, ti, ni;
    QByteArray vs, ts, ns, fs;
    auto fmt = [](double x, int dec) {
        QString s = QString::number(x, 'f', dec);
        if (s.contains('.')) { while (s.endsWith('0')) s.chop(1); if (s.endsWith('.')) s.chop(1); }
        if (s == "-0") s = "0";
        return s.toUtf8();
    };
    auto get = [](std::unordered_map<QString, int>& map, const QString& k, QByteArray& table, const QByteArray& line) {
        auto it = map.find(k);
        if (it != map.end()) return it->second;
        const int i = int(map.size()) + 1;
        map.emplace(k, i);
        table += line;
        return i;
    };
    for (const auto& [mat, m] : byMaterial) {
        if (m.empty()) continue;
        fs += "usemtl " + mat.toUtf8() + "\n";
        for (size_t i = 0; i + 23 < m.data.size(); i += 24) {
            fs += "f";
            for (int c = 0; c < 3; ++c) {
                const float* d = &m.data[i + size_t(c) * 8];
                const int a = get(vi, key3(d[0], d[1], d[2], 1e5), vs, "v " + fmt(d[0], 5) + " " + fmt(d[1], 5) + " " + fmt(d[2], 5) + "\n");
                const int b = get(ti, key3(d[6], d[7], 0, 1e5), ts, "vt " + fmt(d[6], 5) + " " + fmt(d[7], 5) + "\n");
                const int n = get(ni, key3(d[3], d[4], d[5], 1e4), ns, "vn " + fmt(d[3], 4) + " " + fmt(d[4], 4) + " " + fmt(d[5], 4) + "\n");
                fs += " " + QByteArray::number(a) + "/" + QByteArray::number(b) + "/" + QByteArray::number(n);
            }
            fs += "\n";
        }
    }
    out += vs + ts + ns + fs;
    return out;
}

} // namespace sj::asset
