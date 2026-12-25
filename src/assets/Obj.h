#pragma once
// Wavefront OBJ: a minimal, dependency-free reader and writer for part meshes.
//
// Reader supports v, vt, vn, f (any polygon, fan-triangulated; v, v/vt, v//vn, v/vt/vn; negative
// indices), usemtl and mtllib (names collected). Faces without normals get flat normals. Everything
// else (o, g, s, l, p) is ignored. Geometry is returned per material name (the usemtl in effect; "" before any usemtl).

#include "assets/Shapes.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>

namespace sj::asset {

struct ObjResult {
    std::map<QString, MeshData> byMaterial;
    QString error;      // empty on success; otherwise "line N: ..."
    int faces = 0;
    QStringList mtllibs;    // material libraries named by mtllib
};
ObjResult parseObj(const QByteArray& text);

// One MTL material. Colours are as written (sRGB-ish, 0..1). Pr/Pm are the PBR extension
// (roughness/metallic) Blender can write; without them roughness is derived from Ns.
struct MtlMaterial {
    QVector3D kd{0.6f, 0.6f, 0.6f}, ks, ke;
    float ns = 50, pr = -1, pm = -1;
    QString mapKd;          // albedo texture path, relative to the .mtl file
};
std::map<QString, MtlMaterial> parseMtl(const QByteArray& text);

// Writes meshes as OBJ with shared, de-duplicated v/vt/vn tables. `header` lines are written as comments.
QByteArray writeObj(const std::map<QString, MeshData>& byMaterial, const QString& objectName,
                    const QStringList& header, const QString& mtllib = {});

} // namespace sj::asset
