#pragma once
// GPU mesh wrapper. Geometry comes from the shape library and OBJ parts (src/assets).

#include "assets/Shapes.h"

#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLVertexArrayObject>

class GpuMesh {
public:
    void upload(QOpenGLExtraFunctions* f, const MeshData& d);
    void draw(QOpenGLExtraFunctions* f) const;
    int count = 0;
    QVector3D lo, hi;   // bounding box (model space)
private:
    QOpenGLVertexArrayObject vao_;
    QOpenGLBuffer vbo_{QOpenGLBuffer::VertexBuffer};
};
