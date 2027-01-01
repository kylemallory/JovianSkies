#pragma once
// Ship assembly from components (see docs/design-notes.md, "Ships assembled from components").
//
//   assets/palette.json                     shared materials (OBJ usemtl names pick these first)
//   assets/parts/<family>/<name>.part.json  a component: description, specs, sockets, geometry
//   assets/ships/<id>.ship.json             a ship: a tree of nodes placing parts, with joints
//
// At load, each ship is assembled: all geometry rigidly attached to the root, or to a moving node,
// is merged into one mesh per (material, visibility) for that rigid group. Moving nodes (any joint
// other than fixed) start a new group; the renderer poses groups from named channel values.
//
// Transforms (pieces, sockets and nodes) use:
//   "pos": [x, y, z]  metres     "rot": [x, y, z]  degrees, applied about X, then Y, then Z
//   "dir": [x, y, z]  points the local +Z along this direction (instead of rot)
//   "scale": s or [sx, sy, sz]   "mirror": "x" | "y" | "z"  (applied first, in the local frame)
// Ship frame: +Z forward (thrust), +Y dorsal, +X left (right-handed).
//
// Materials: a usemtl name that matches a palette entry uses the palette. Any other name must be
// defined in the OBJ's .mtl (Kd, Ks, Ns, Ke, Pr, Pm, map_Kd), and becomes a part-local material
// named "<part id>/<name>". Ships may declare skins: named material swaps (paint, wear), which can
// define their own materials with textures. Textures multiply the material colour.

#include "assets/Shapes.h"

#include <QJsonObject>
#include <QVector3D>
#include <QMatrix4x4>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QStringList>

#include <limits>
#include <map>
#include <memory>
#include <vector>

namespace sj::asset {

struct Material {
    QString name;
    QVector3D color;      // linear
    float metal = 0, rough = 1;
    float opacity = 1;    // below 1: glass, the share of the light behind it that a pane blocks, seen straight on
    QVector3D emissive;   // linear, already scaled
    int display = -1;     // >= 0: cockpit display screen (texture index)
    QString texture;      // albedo texture file (resolved path; may be a Qt resource), multiplies color
    bool glass() const { return opacity < 1; }
};

// Interior: drawn from that ship's cockpit (and from outside close enough to see in). FirstPerson: only from the cockpit
// (the pilot's arms). Pilot: the whole pilot, only where asked for (the hangar, our own ship in the chase view).
enum class Vis { Always, Exterior, Interior, FirstPerson, Pilot };
inline bool insideOnly(Vis v) { return v == Vis::Interior || v == Vis::FirstPerson || v == Vis::Pilot; }

struct Piece { int material = 0; Vis vis = Vis::Always; MeshData mesh; };

struct Socket { QString id, type; QMatrix4x4 xf; };

struct PartDef {
    QString id, name, category, description, attach, file;
    QJsonObject specs;                 // declared only (not read by physics yet)
    std::vector<Piece> pieces;         // in the part frame, merged per (material, visibility)
    std::vector<Socket> sockets;
    const Socket* socket(const QString& id) const;
    int triangles() const;
};

enum class JointType { Fixed, Revolute, Prismatic, Stretch };
struct Joint {
    JointType type = JointType::Fixed;
    QVector3D axis{1, 0, 0}, pivot;   // node frame
    QString channel;
    double scale = 1, offset = 0;     // joint value = channel * scale + offset (deg, m or factor)
    double min = -std::numeric_limits<double>::infinity(), max = std::numeric_limits<double>::infinity();
    // Declared constraints, not simulated yet: rate (deg/s or m/s), torque (N m) or force (N), torsion.
    double maxRate = 0, maxEffort = 0, stiffness = 0, damping = 0;
    QMatrix4x4 transform(double channelValue) const;
};

struct ChannelDef { QString name; double min = 0, max = 0, def = 0; QString note; };

struct SkinDef {
    QString id, name, description;
    std::vector<std::pair<QString, QString>> swaps;   // material name (full or short) -> replacement name
    std::vector<Material> materials;                  // materials this skin defines
};

struct NodeDef {
    QString id, parent, part, socket, note;
    QMatrix4x4 xf;
    Joint joint;
    Vis vis = Vis::Always;
};

// A physical display in the cockpit: the surface a display task can be drawn on. Its pixels show on every piece
// whose material is "Display<display>".
struct ScreenDef {
    QString id;                 // surface name, e.g. "cockpit.left"
    int display = 0;            // material Display<n>
    int width = 512, height = 320;   // texture size, pixels
    QString task;               // display task shown by default ("" = blank)
    bool transparent = false;   // see-through glass: unlit pixels show what's behind
    double opacity = 1;         // of the finished image over the screen's material: 0 invisible, 1 solid
    double brightness = 1;      // multiplies the finished image's colour (0-4)
    QString power = "on";       // at start: on (task runs), off (shows "OFFLINE", no task), hidden (powered down)
};

// A hangar camera shot (docs/ship-parts.md, "Shots"): where the camera starts and, optionally, where it moves to.
struct ShotCamera {
    double yaw = 0, pitch = 0;   // deg: 0 = from dead ahead, 90 = from the right; positive pitch = from above
    double dist = 5;             // m from the point looked at
    bool eye = false;            // look at the pilot's eye (the ship's flight data says where) instead of "look"
    QString node;                // or at this node's origin, at rest (so the shot follows the part if the ship changes)
    QVector3D look;              // or at this point, in the ship's frame (m; x left, y up, z forward)
};
struct ShotDef {
    QString id, name;
    ShotCamera from, to;         // to == from when the shot holds still
    double seconds = 0;          // the move from "from" to "to"; 0 = a still shot
};

// One entry of the ship map (docs/ship-parts.md, "Components"): a group of nodes that works, and later takes damage,
// as one, with its outline as the SHIP screen draws it from above. Outlines may be moved or narrowed for legibility,
// so hits come from the nodes, never the outline.
struct ComponentDef {
    QString id;                  // stable: damage state is keyed by it
    QString kind;                // drive, core, shield, tank, radiator, rcs, gun, gimbal, cockpit, life_support, boom, structure
    QStringList nodes;
    bool damageable = false;
    std::vector<std::vector<QPointF>> outline;   // closed loops of (x, z), body frame, m, filled together as one even-odd path
};

struct ShipDef {
    QString id, name, cls, description, file;
    bool flyable = false;
    QJsonObject specs;
    QJsonObject flight;           // how the whole ship flies (docs/ship-parts.md, "Flight"); read by buildShipSpec
    std::vector<ChannelDef> channels;
    std::vector<SkinDef> skins;
    std::vector<NodeDef> nodes;
    std::vector<ScreenDef> screens;
    std::vector<ShotDef> shots;   // the hangar's close-up views, in order
    std::vector<ComponentDef> components;   // the ship map, in drawing order (lowest first)
};

// An assembled ship: rigid groups ready for upload.
struct ShipModel {
    const ShipDef* def = nullptr;
    struct Group {
        QString node;              // the node that starts this group
        int parent = -1;           // parent group (always a lower index)
        QMatrix4x4 base;           // node frame in the parent group's frame
        Joint joint;
        int channel = -1;          // index into def->channels
        std::vector<Piece> pieces;
    };
    struct NodeInfo { QString id, part; int group = 0; QMatrix4x4 inGroup; };
    std::vector<Group> groups;
    std::vector<NodeInfo> nodes;   // kept for later milestones (per-part damage, debris)
    // Skin 0 is the ship as built. remap[material] gives the material to draw with under that skin.
    struct Skin { QString id, name, description; std::vector<int> remap; };
    std::vector<Skin> skins;
    float radius = 1;              // bounding radius about the root origin, rest pose
    int triangles = 0;

    int channelIndex(const QString& name) const;
    std::vector<double> defaults() const;
    // World matrix of every group, from the root matrix and channel values (indexed like def->channels).
    void pose(const QMatrix4x4& root, const std::vector<double>& channels, std::vector<QMatrix4x4>& out) const;
};

class Library {
public:
    // root: a directory on disk, or a Qt resource path such as ":/assets". Returns false on errors.
    // overlays: more asset folders (parts/ and ships/, no palette needed) laid over root in order: a part or ship whose id
    // is already loaded replaces it (local ships, community packages). Within one folder an id must still be unique.
    bool load(const QString& root, const QStringList& overlays = {});
    const QStringList& overlays() const { return overlays_; }
    const QStringList& errors() const { return errors_; }
    const QStringList& warnings() const { return warnings_; }
    QString root() const { return root_; }

    const std::vector<Material>& materials() const { return materials_; }
    int material(const QString& name) const;   // -1 if unknown (exact name, case-insensitive)
    const PartDef* part(const QString& id) const;
    const ShipModel* ship(const QString& id) const;
    std::vector<const ShipModel*> ships() const;   // ordered by id
    int partCount() const { return int(parts_.size()); }

private:
    bool loadPalette();
    int addMaterial(const Material& m);   // returns the existing index if the name is taken
    void buildSkins(ShipModel& model);
    void loadPart(const QString& file, const QString& id);
    void loadShip(const QString& file);
    void assemble(const ShipDef& def);

    QString root_;
    QStringList overlays_;
    QSet<QString> folderShips_;   // ship ids loaded from the folder being read (duplicates within it are errors)
    QStringList errors_, warnings_;
    std::vector<Material> materials_;
    std::map<QString, std::unique_ptr<PartDef>> parts_;
    std::map<QString, std::unique_ptr<ShipDef>> shipDefs_;
    std::map<QString, std::unique_ptr<ShipModel>> ships_;
};

} // namespace sj::asset
