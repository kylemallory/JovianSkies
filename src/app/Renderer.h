#pragma once
// OpenGL 3.3 core renderer.
// Two passes per frame: a background pass in kilometres (stars, Jupiter, Io) and a
// ship pass in metres. Everything is drawn camera-relative from double-precision
// world positions (floating origin), so float precision is never stressed.

#include "app/Mesh.h"
#include "assets/Assembly.h"
#include "core/World.h"

#include <QOpenGLExtraFunctions>
#include "app/TerrainRenderer.h"
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>

#include <QRectF>
#include <map>
#include <memory>
#include <vector>

struct LineVertex { float x, y, z, r, g, b, a; };
struct PointVertex { float x, y, z, r, g, b, a, size; };
// A streak from a (tail) to b (head), camera-relative metres; at least minPx pixels wide.
// even = true draws it at uniform brightness (trails); otherwise it brightens toward the head.
struct Beam { float ax, ay, az, bx, by, bz, r, g, b, a, width, minPx; bool even = false; };

// Optional rendering layers (Video settings), so slower hardware can turn them down.
struct RenderQuality {
    int shadowSize = 2048;     // sun shadow map resolution; 0 = no shadows
    bool glare = true;         // bloom from bright light
    bool flare = true;         // lens flare from the Sun
    bool adaptation = true;    // eye adaptation (off: fixed exposure)
    int terrainDetail = 2;     // moon terrain: 0 off, 1 low, 2 medium, 3 high
};

// Camera attitude uses the ship convention: +Z forward, +Y up, +X left.
struct CameraState {
    sj::Vec3 pos; sj::Quat q; float fovDeg = 60; float aspect = 1.6f;
    float orthoHalf = 0;   // > 0: ships drawn orthographic, this many metres from the view's centre to its top (the hangar)
};

// A ship drawn from its assembly alone (the hangar showcase): no effects, no physics.
struct ShipDraw {
    const sj::asset::ShipModel* model = nullptr;
    sj::Vec3 pos;
    sj::Quat q;
    std::vector<double> channels;   // indexed like model->def->channels
    int skin = 0;
    bool pilot = true;              // seat the whole pilot in it (the hangar)
};

struct RenderInput {
    const sj::World* world = nullptr;
    CameraState cam;
    bool cockpit = false;
    bool hangar = false;              // draw only the showcase ships (not the pilots)
    bool holdControls = false;        // pose the cockpit stick and throttle at heldControls instead of as commanded
    QVector4D heldControls;           // pitch, roll, yaw (-1..1), throttle (0..1)
    bool plainBackground = false;
    int shipStyle = 0;                // the showcase: 0 shaded, 1 flat, 2 clay, 3 clay with edges, 4 wireframe     // an even off-white backdrop instead of the sky (the hangar)
    bool lockExposure = false;        // hold the eye adaptation where it is (hangar shots: a steady aperture)
    float fade = 1;                   // the finished image scaled toward black: 0 black, 1 full (fades between hangar shots)
    std::vector<ShipDraw> showcase;
    std::vector<LineVertex> lines;    // camera-relative metres, additive
    std::vector<PointVertex> points;  // camera-relative metres, additive
    std::vector<Beam> beams;          // projectile streaks
    float dt = 1.0f / 60;             // frame time, s (eye adaptation)
};

class Renderer : protected QOpenGLExtraFunctions {
public:
    Renderer();
    ~Renderer();
    void init(const sj::asset::Library* lib);
    // Renders the scene offscreen at the render resolution (renderHeight 0 = the window's) with `samples`
    // MSAA samples, then scales it onto framebuffer `target` (the window), ready for the HUD on top.
    void render(const RenderInput& in, int winW, int winH, GLuint target, int renderHeight = 0, int samples = 4);
    static QSize renderSize(int winW, int winH, int renderHeight);
    int maxSamples() const { return maxSamples_; }
    QString gpuName() const { return gpuName_; }
    void setQuality(const RenderQuality& q);   // call with a current GL context
    // A cockpit display's contents: the pixels shown on material Display<display> (0-15), any size. Transparent screens
    // add their light to what's behind them (glass); opaque ones replace it. Displays never set stay dark.
    // A cockpit screen's finished image. Opaque screens lay it over their own material at `opacity`; glass ones add its light
    // (times opacity) to what's behind. `brightness` multiplies it (and can exceed 1).
    void setScreen(int display, const QImage& img, bool transparent = false, float opacity = 1, float brightness = 1);
    void powerOffScreen(int display);   // dark glass, as an unpowered screen (until the next setScreen)
    // A community hull (phase 5c): its model, from the package's own library (which must outlive the renderer's use of it).
    // Uploaded at the start of the next frame; ships flying that spec are drawn with it.
    void addForeignShip(const sj::ShipSpec* spec, const sj::asset::Library* lib, const sj::asset::ShipModel* model);
    static constexpr int kMaxScreens = 16;

    static QMatrix4x4 viewRotation(const sj::Quat& q);
    static QMatrix4x4 shipProjection(float fovDeg, float aspect);

private:
    struct GPart { std::unique_ptr<GpuMesh> mesh; int mat = 0; sj::asset::Vis vis = sj::asset::Vis::Always; };
    struct GpuShip { const sj::asset::ShipModel* model = nullptr; const sj::asset::Library* lib = nullptr; std::vector<std::vector<GPart>> groups; };
    struct DisplayDraw { QMatrix4x4 model; const GpuMesh* mesh; int screen; };
    // Glass, collected during the ship pass and drawn after everything opaque (blended, so it must come last)
    struct GlassDraw { QMatrix4x4 model; const GpuMesh* mesh; int mat; const sj::asset::Library* lib; float dist; };
    std::vector<GlassDraw> glass_;
public:
    // The cockpit screens' extents in the last frame, in normalised device coordinates (x right, y up, -1..1)
    const std::vector<QRectF>& screenRects() const { return screenRects_; }
private:
    std::vector<QRectF> screenRects_;

    // Light reaching a point near Io from the Sun, Io's day side and Jupiter (linear, Sun = kSunE).
    struct Lighting { QVector3D sunE, ioE, jupE, jupDir, up; };
    Lighting lightingAt(const sj::World& w, const sj::Vec3& p) const;
    double sunVisibility(const sj::World& w, const sj::Vec3& p) const;   // 0..1: eclipses by Io and Jupiter
    void renderScene(const RenderInput& in, int fbW, int fbH, QOpenGLFramebufferObject* target);
    void ensureTargets(int w, int h, int samples);
    void ensureShadowMap();
    void loadPlanetTextures();
    void uploadShip(const sj::asset::ShipModel& m, const sj::asset::Library* lib);   // lib: whose materials it uses
    void drawShip(const sj::asset::ShipModel& model, const QMatrix4x4& root, const std::vector<double>& channels, int skin,
                  bool cockpit, std::vector<DisplayDraw>* displays, bool shadowPass = false, bool pilot = false);
    GLuint texture(const QString& path);   // loaded once, cached
    void buildPlanets();
    void setLights(const sj::World& w, const sj::Vec3& camPos, const QVector3D& plumePos, const QVector3D& plumeCol);
    void drawFx(const GpuMesh& mesh, const QMatrix4x4& model, int mode, const QVector3D& color, float intensity, float flip = 0);
    void drawLines(const std::vector<LineVertex>& v, const QMatrix4x4& viewProj);
    void drawPoints(const std::vector<PointVertex>& v, const QMatrix4x4& viewProj);
    void drawBeams(const std::vector<Beam>& beams, const QMatrix4x4& vp, float fovDeg, int fbH);

    QOpenGLShaderProgram meshProg_, planetProg_, fxProg_, pointProg_, lineProg_, screenProg_, beamProg_, presentProg_;
    QOpenGLShaderProgram skyProg_, depthProg_, adaptProg_, flareProg_, bloomDownProg_, bloomUpProg_;
    std::vector<std::unique_ptr<QOpenGLFramebufferObject>> bloom_;   // glare chain: 1/2, 1/4, ... resolution
    std::unique_ptr<QOpenGLFramebufferObject> sceneFbo_, resolveFbo_;   // HDR: MSAA scene, and its resolved texture (with mips)
    std::unique_ptr<QOpenGLFramebufferObject> adaptFbo_[2];              // 1x1 adapted scene luminance, ping-pong
    int adaptIdx_ = 0;
    bool adaptInit_ = true;
    GLuint shadowFbo_ = 0, shadowTex_ = 0;
    int shadowSize_ = 2048;
    RenderQuality quality_;
    bool flareOn_ = true;
    QMatrix4x4 lightVP_;
    bool shadowOn_ = false;
    GLuint sunQuery_[2] = {0, 0};   // samples of a sun sprite with and without the depth test (lens-flare occlusion)
    bool sunQueryPending_ = false;
    float sunOcclusion_ = 1;        // fraction of the sun sprite not hidden by ships (from the last frame's queries)
    QVector3D sunNdc_;              // where the sun is on screen this frame (z < 0: behind the camera)
    float sunFlare_ = 0;            // lens-flare strength this frame
    GLuint texSky_ = 0;
    bool ioLinear_ = false, jupiterLinear_ = false;   // texture stores linear reflectance (not sRGB)
    QOpenGLVertexArrayObject presentVao_;
    GLint maxSamples_ = 4;
    QString gpuName_;
    int targetSamples_ = -1, nativeH_ = 0;
    struct ScreenTex { GLuint tex = 0; int w = 0, h = 0; bool transparent = false, powered = true; float opacity = 1, brightness = 1; };
    ScreenTex screens_[kMaxScreens];
    GLuint screenOff_ = 0;   // a dark pixel for displays nothing has drawn on (powered off)
    const sj::asset::Library* lib_ = nullptr;
    const sj::asset::ShipModel* metis_ = nullptr;
    std::map<const sj::asset::ShipModel*, GpuShip> ships_;
    struct Foreign { const sj::ShipSpec* spec; const sj::asset::Library* lib; const sj::asset::ShipModel* model; };
    std::vector<Foreign> foreignPending_;
    std::map<const sj::ShipSpec*, const sj::asset::ShipModel*> foreign_;   // community hulls' models, by spec
    std::map<QString, GLuint> textures_;
    std::vector<QMatrix4x4> poses_;
    GpuMesh plume_[3], puff_, sheet_[2], flash_, planet_, ring_;
    // The droplet sheets of a ship model: from each emitter outboard to its collector, radiators deployed (ship frame)
    struct RadSheet { QVector3D at; float length = 0; int side = 0; };   // side 0: toward +X, 1: toward -X
    const sj::asset::ShipModel* radSheetsFor_ = nullptr;
    std::vector<RadSheet> radSheets_;
    const std::vector<RadSheet>& radSheets(const sj::asset::ShipModel& model);
    GLuint texJupiter_ = 0, texIo_ = 0, texMoon_[3] = {0, 0, 0};   // Europa, Ganymede, Callisto
    TerrainRenderer terrain_;
    int terrainDetail_ = 2;        // 0 off, 1 low, 2 medium, 3 high
    int terrainDrawn_ = 0;
    QOpenGLVertexArrayObject dynVao_;
    QOpenGLBuffer dynVbo_{QOpenGLBuffer::VertexBuffer};
    QMatrix4x4 viewProj_;
};
