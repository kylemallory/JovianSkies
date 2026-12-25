#pragma once
// OpenGL 3.3 core renderer.
// Two passes per frame: a background pass in kilometres (stars, Jupiter, Io) and a
// ship pass in metres. Everything is drawn camera-relative from double-precision
// world positions (floating origin), so float precision is never stressed.

#include "app/Mesh.h"
#include "assets/Assembly.h"
#include "core/World.h"

#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>

#include <map>
#include <memory>
#include <vector>

struct LineVertex { float x, y, z, r, g, b, a; };
struct PointVertex { float x, y, z, r, g, b, a, size; };
// A streak from a (tail) to b (head), camera-relative metres; at least minPx pixels wide.
// even = true draws it at uniform brightness (trails); otherwise it brightens toward the head.
struct Beam { float ax, ay, az, bx, by, bz, r, g, b, a, width, minPx; bool even = false; };

// Camera attitude uses the ship convention: +Z forward, +Y up, +X left.
struct CameraState { sj::Vec3 pos; sj::Quat q; float fovDeg = 60; float aspect = 1.6f; };

// A ship drawn from its assembly alone (the hangar showcase): no effects, no physics.
struct ShipDraw {
    const sj::asset::ShipModel* model = nullptr;
    sj::Vec3 pos;
    sj::Quat q;
    std::vector<double> channels;   // indexed like model->def->channels
    int skin = 0;
};

struct RenderInput {
    const sj::World* world = nullptr;
    CameraState cam;
    bool cockpit = false;
    bool hangar = false;              // draw only the showcase ships (not the pilots)
    std::vector<ShipDraw> showcase;
    std::vector<LineVertex> lines;    // camera-relative metres, additive
    std::vector<PointVertex> points;  // camera-relative metres, additive
    std::vector<Beam> beams;          // projectile streaks
};

class Renderer : protected QOpenGLExtraFunctions {
public:
    Renderer();
    ~Renderer();
    void init(const sj::asset::Library* lib);
    void render(const RenderInput& in, int fbW, int fbH);
    // Cockpit display contents (0 = left, 1 = centre, 2 = right). Images are kScreenW x kScreenH.
    void setScreen(int i, const QImage& img);
    static constexpr int kScreenW = 512, kScreenH = 320;

    static QMatrix4x4 viewRotation(const sj::Quat& q);
    static QMatrix4x4 shipProjection(float fovDeg, float aspect);

private:
    struct GPart { std::unique_ptr<GpuMesh> mesh; int mat = 0; sj::asset::Vis vis = sj::asset::Vis::Always; };
    struct GpuShip { const sj::asset::ShipModel* model = nullptr; std::vector<std::vector<GPart>> groups; };
    struct DisplayDraw { QMatrix4x4 model; const GpuMesh* mesh; int screen; };

    void uploadShip(const sj::asset::ShipModel& m);
    void drawShip(const sj::asset::ShipModel& model, const QMatrix4x4& root, const std::vector<double>& channels, int skin,
                  bool cockpit, std::vector<DisplayDraw>* displays);
    GLuint texture(const QString& path);   // loaded once, cached
    void buildPlanets();
    void setLights(const sj::World& w, const sj::Vec3& camPos, const QVector3D& plumePos, const QVector3D& plumeCol);
    void drawFx(const GpuMesh& mesh, const QMatrix4x4& model, int mode, const QVector3D& color, float intensity, float flip = 0);
    void drawLines(const std::vector<LineVertex>& v, const QMatrix4x4& viewProj);
    void drawPoints(const std::vector<PointVertex>& v, const QMatrix4x4& viewProj);
    void drawBeams(const std::vector<Beam>& beams, const QMatrix4x4& vp, float fovDeg, int fbH);

    QOpenGLShaderProgram meshProg_, planetProg_, fxProg_, pointProg_, lineProg_, screenProg_, beamProg_;
    GLuint screenTex_[3] = {0, 0, 0};
    const sj::asset::Library* lib_ = nullptr;
    const sj::asset::ShipModel* metis_ = nullptr;
    int chPitch_ = -1, chYaw_ = -1, chRoll_ = -1, chRad_ = -1;
    std::map<const sj::asset::ShipModel*, GpuShip> ships_;
    std::map<QString, GLuint> textures_;
    std::vector<QMatrix4x4> poses_;
    GpuMesh plume_[3], puff_, sheet_[2], flash_, planet_, ring_;
    GLuint texJupiter_ = 0, texIo_ = 0;
    QOpenGLVertexArrayObject dynVao_, starVao_;
    QOpenGLBuffer dynVbo_{QOpenGLBuffer::VertexBuffer}, starVbo_{QOpenGLBuffer::VertexBuffer};
    int starCount_ = 0;
    QMatrix4x4 viewProj_;
};
