#pragma once
// OpenGL 3.3 core renderer.
// Two passes per frame: a background pass in kilometres (stars, Jupiter, Io) and a
// ship pass in metres. Everything is drawn camera-relative from double-precision
// world positions (floating origin), so float precision is never stressed.

#include "app/Mesh.h"
#include "core/World.h"

#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>

#include <memory>
#include <vector>

struct LineVertex { float x, y, z, r, g, b, a; };
struct PointVertex { float x, y, z, r, g, b, a, size; };
// A streak from a (tail) to b (head), camera-relative metres; at least minPx pixels wide.
// even = true draws it at uniform brightness (trails); otherwise it brightens toward the head.
struct Beam { float ax, ay, az, bx, by, bz, r, g, b, a, width, minPx; bool even = false; };

// Camera attitude uses the ship convention: +Z forward, +Y up, +X left.
struct CameraState { sj::Vec3 pos; sj::Quat q; float fovDeg = 60; float aspect = 1.6f; };

struct RenderInput {
    const sj::World* world = nullptr;
    CameraState cam;
    bool cockpit = false;
    std::vector<LineVertex> lines;    // camera-relative metres, additive
    std::vector<PointVertex> points;  // camera-relative metres, additive
    std::vector<Beam> beams;          // projectile streaks
};

class Renderer : protected QOpenGLExtraFunctions {
public:
    Renderer();
    ~Renderer();
    void init();
    void render(const RenderInput& in, int fbW, int fbH);
    // Cockpit display contents (0 = left, 1 = centre, 2 = right). Images are kScreenW x kScreenH.
    void setScreen(int i, const QImage& img);
    static constexpr int kScreenW = 512, kScreenH = 320;

    static QMatrix4x4 viewRotation(const sj::Quat& q);
    static QMatrix4x4 shipProjection(float fovDeg, float aspect);

private:
    struct Material { QVector3D color; float metal, rough; QVector3D emissive; };
    struct Part { std::unique_ptr<GpuMesh> mesh; int mat; };
    using PartList = std::vector<Part>;

    void buildShip();
    void buildPlanets();
    void drawParts(const PartList& parts, const QMatrix4x4& model);
    void setLights(const sj::World& w, const sj::Vec3& camPos, const QVector3D& plumePos, const QVector3D& plumeCol);
    void drawFx(const GpuMesh& mesh, const QMatrix4x4& model, int mode, const QVector3D& color, float intensity, float flip = 0);
    void drawLines(const std::vector<LineVertex>& v, const QMatrix4x4& viewProj);
    void drawPoints(const std::vector<PointVertex>& v, const QMatrix4x4& viewProj);
    void drawBeams(const std::vector<Beam>& beams, const QMatrix4x4& vp, float fovDeg, int fbH);

    QOpenGLShaderProgram meshProg_, planetProg_, fxProg_, pointProg_, lineProg_, screenProg_, beamProg_;
    GpuMesh screenMesh_[3];
    GLuint screenTex_[3] = {0, 0, 0};
    std::vector<Material> materials_;
    PartList body_, outer_, middle_, podShell_, podCage_, podAlways_, interior_;
    PartList slider_[2], collector_[2];
    GpuMesh plume_[3], puff_, sheet_[2], flash_, planet_, ring_;
    GLuint texJupiter_ = 0, texIo_ = 0;
    QOpenGLVertexArrayObject dynVao_, starVao_;
    QOpenGLBuffer dynVbo_{QOpenGLBuffer::VertexBuffer}, starVbo_{QOpenGLBuffer::VertexBuffer};
    int starCount_ = 0;
    QMatrix4x4 viewProj_;
};
