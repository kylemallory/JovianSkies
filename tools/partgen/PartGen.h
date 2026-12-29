#pragma once
// sj_partgen: writes the built-in hulls out as part OBJs and assembly files (a bootstrap tool).
// After the first run the files are the source of truth; existing files are never overwritten
// without --force, so edits made in Blender are safe.

#include "assets/Shapes.h"

#include <QMatrix4x4>
#include <QQuaternion>
#include <QString>
#include <QStringList>

#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

// Ordered JSON value, so generated files read top-down (id, name, ... geometry) instead of alphabetically.
struct J {
    enum Type { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false;
    double n = 0;
    QString s;
    std::vector<J> a;
    std::vector<std::pair<QString, J>> o;
    J() = default;
    J(bool v) : t(Bool), b(v) {}
    J(double v) : t(Num), n(v) {}
    J(float v) : t(Num), n(v) {}
    J(int v) : t(Num), n(v) {}
    J(const char* v) : t(Str), s(QString::fromUtf8(v)) {}
    J(const QString& v) : t(Str), s(v) {}
    static J arr(std::initializer_list<J> v = {}) { J j; j.t = Arr; j.a = v; return j; }
    static J obj() { J j; j.t = Obj; return j; }
    J& set(const QString& k, const J& v);   // appends, or replaces an existing key
    J& push(const J& v) { a.push_back(v); return a.back(); }
    QByteArray dump(int indent = 0) const;
};
J v3(float x, float y, float z);
J v3(const QVector3D& v);

enum class Vis { Always, Exterior, Interior };

QMatrix4x4 T(float x, float y, float z);
QMatrix4x4 T(const QVector3D& p);
QMatrix4x4 orientZ(const QVector3D& pos, const QVector3D& dir);   // local +Z along dir
QMatrix4x4 rotX(float deg);
QMatrix4x4 rotY(float deg);
QMatrix4x4 rotZ(float deg);
// Cockpits: the same mesh with its normals turned inward (an inner wall lit from inside)
MeshData inward(MeshData m);
// Window frame for a glazed lathe section: a bar along every corner edge and a ring of bars at every profile point
// (profile and corner angles as gen::lathe; corner k at phiStart + k * 2 pi / seg)
MeshData latheFrame(const std::vector<std::pair<float, float>>& profile, int seg, float phiStart, float bar);

struct Part {
    QString id;            // its folder under parts/: "<family>/<component>" (shared) or "<ship>/<component>"
    QString name, category, description, attach;
    J specs = J::obj();
    std::map<QString, MeshData> geo[3];   // per visibility, per material name
    J shapes = J::arr();                  // inline shape-library pieces (written as JSON, not meshed)
    J sockets = J::arr();
    void add(const QString& mat, const MeshData& m, const QMatrix4x4& xf = QMatrix4x4(), Vis v = Vis::Always);
    void socket(const QString& sid, const QString& type, const QVector3D& pos, const QVector3D& rot = {});
    J& shape(const QString& type, const QString& mat);   // add an inline shape; set its params on the result
};

struct Ship {
    QString id, name, cls, description;
    bool flyable = false;
    J specs = J::obj(), channels = J::arr(), skins = J::arr(), nodes = J::arr(), screens = J::arr();
    J& node(const QString& nid, const QString& parent = {}, const QString& part = {});
    void channel(const QString& name, double min, double max, double def, const QString& note);
};

J joint(const QString& type, const QVector3D& axis, const QString& channel);

class Out {
public:
    Out(const QString& root, bool force) : root_(root), force_(force) {}
    void write(const Part& p);
    void write(const Ship& s);
    void palette();          // palette.json and the Blender palette.mtl copies
    void wearTexture();      // ships/skins/wear.png (tileable grime and chips; multiplies paint)
    void writeFile(const QString& rel, const QByteArray& data);
    int written = 0, skipped = 0;
    QStringList families;
private:
    QString root_;
    bool force_;
};

// The hulls (each writes its parts and its ship file).
void buildMetis(Out& out);
void buildAmalthea(Out& out);
void buildThebe(Out& out);
void buildAdrastea(Out& out);
void buildHimalia(Out& out);
void buildCarme(Out& out);

// The standard skins every hull gets: worn, and a faction livery in the given colour.
void standardSkins(Ship& s, const QString& liveryName, const QString& liveryColor);

// The part library's ids (folders under assets/parts), from the generator's own short names
// ("metis/coilgun" -> "weapons/coil-gun"): shared components live in family folders, the rest in the ship's.
QString partId(const QString& legacy);
