#pragma once
// Runs .forge definitions: components, joints and parts in; bodies (fields), screens and sockets out.

#include "Lang.h"
#include "Skin.h"

#include "assets/Shapes.h"

#include <QVector3D>

#include <map>

namespace forge {

struct Material {
    QString name;
    QVector3D color{0.5f, 0.5f, 0.5f}, emissive;   // linear
    float metal = 0.2f, rough = 0.6f;
};
using Materials = std::map<QString, Material>;
Materials loadPalette(const QString& file);        // assets/palette.json

struct Body {
    QString name;
    std::vector<QString> materials;   // 0: the body's own; then one per paint
    FieldP field;
    std::vector<Paint> paints;
    MeshOptions mesh;
    Xf frame;                         // body to part
    int vis = 0;                      // 0 always, 1 exterior, 2 interior
    Loc loc;
};
struct Screen {   // a cockpit display's glass: faces -Z (toward a pilot looking along +Z), image upright, UV 0..1
    QString material;
    double w = 0, h = 0, corner = 0, curve = 0;
    Xf frame;
    int vis = 0;
};
struct Skin {   // a surface meshed directly (turn, loft)
    QString name, material;
    std::vector<Mesh::Tri> tris;
    Xf frame;
    int vis = 0;
};
struct Socket { QString id, type; Vec3 pos, rot; };
struct JointInfo { QString name, type; Vec3 value, min, max; };

struct PartModel {
    QString id, name, category, attach, description;
    std::vector<std::pair<QString, Value>> specs;   // a number, a vector or text
    int budget = 0;                      // most triangles the whole part may have; 0: whatever the tolerances need
    double density = 1;                  // scales every surface's triangles, about in proportion: bodies' tolerances, turns' and lofts' sides
    bool solid = false;                  // leave out what can't be seen from outside: see dropHidden
    int fixedTriangles() const;          // in skins and screens
    double facet = 0;                    // 0: smooth, as drawn. 1: flat facets and chamfers
    struct Slider { QString param; double min = 0, max = 1, step = 0, value = 0; };
    std::vector<Slider> sliders;         // params the part offers for tuning by hand
    std::vector<Body> bodies;
    std::vector<Skin> skins;
    std::vector<Screen> screens;
    std::vector<Socket> sockets;
    std::vector<JointInfo> joints;       // as posed; the output is static, with the pose baked in
    std::map<QString, Vec3> anchors;     // part frame
    QStringList warnings;
};

struct BuildInputs {
    QStringList libs;                    // more folders to look for imports in
    std::map<QString, Vec3> pose;        // joint name -> value (deg or m; hinge and slide use x)
    std::map<QString, double> set;       // parameters overridden from outside
    double density = 0;                  // instead of the part's own; 0: as the part says
    double facet = -1;                   // likewise, 0 to 1; -1: as the part says
    int budget = -1;                     // likewise for its triangle budget; -1: as the part says
    int solid = -1;                      // likewise, 0 or 1
};

class Program {
public:
    explicit Program(BuildInputs in) : in_(std::move(in)) {}
    void tune(const BuildInputs& in) { in_ = in; }   // for the next build()
    void load(const QString& file);              // the file to build: its `part`s are the output
    QStringList partIds() const { return parts_; }
    PartModel build(const QString& id, double coarse = 1) const;   // coarse: turns' and lofts' sides times this, to meet a budget
    const Materials& materials() const { return materials_; }   // defined by the files loaded
    const QStringList& files() const { return files_; }         // everything read (the preview watches these)

private:
    friend class Runner;
    struct Component { Stmt body; const Scope* scope = nullptr; bool part = false; };
    void read(const QString& file, bool top, const Loc& from);
    BuildInputs in_;
    std::map<QString, Component> comps_;
    std::vector<std::unique_ptr<Scope>> scopes_;
    std::vector<std::unique_ptr<std::vector<Stmt>>> asts_;
    Materials materials_;
    QStringList parts_, files_;
};

// A part with its triangles, per visibility and material: what is previewed and written.
struct Built {
    PartModel part;
    std::map<QString, MeshData> geo[3];
    struct Stat { QString name; int triangles = 0, dense = 0, open = 0; double deviation = 0, tolerance = 0, detail = 0; };
    std::vector<Stat> stats;
    int triangles = 0, hidden = 0;       // hidden: how many were left out
    QVector3D lo, hi;
};
Built meshPart(const PartModel& p);             // the budget reaches bodies only
int dropHidden(Built& b, bool quick = false);   // quick: for a count, a few too many. Removes triangles that can't be seen from anywhere outside; returns how many
Built buildPart(const Program& p, const QString& id);   // the whole job: if bodies can't meet the budget, turns, lofts and blocks give up detail too

} // namespace forge
