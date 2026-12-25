#include "app/Mesh.h"

void GpuMesh::upload(QOpenGLExtraFunctions* f, const MeshData& d) {
    count = d.count();
    vao_.create();
    vao_.bind();
    vbo_.create();
    vbo_.bind();
    vbo_.allocate(d.data.data(), int(d.data.size() * sizeof(float)));
    f->glEnableVertexAttribArray(0);
    f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
    f->glEnableVertexAttribArray(1);
    f->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    f->glEnableVertexAttribArray(2);
    f->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
    vao_.release();
    vbo_.release();
}

void GpuMesh::draw(QOpenGLExtraFunctions* f) const {
    if (!count) return;
    const_cast<QOpenGLVertexArrayObject&>(vao_).bind();
    f->glDrawArrays(GL_TRIANGLES, 0, count);
    const_cast<QOpenGLVertexArrayObject&>(vao_).release();
}
