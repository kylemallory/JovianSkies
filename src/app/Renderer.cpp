#include "app/Renderer.h"

#include "app/Textures.h"
#include "core/Constants.h"

#include <QQuaternion>
#include <QRandomGenerator>

#include <array>
#include <map>

using namespace sj;

namespace {

enum Mat { Hull, Armor, Dark, Gold, Foil, Copper, Tungsten, Pipe, Glass, Ring, Accent, Cyan, Lens, Wall, Frame, Screen,
           DroneHull, DroneLight, MatCount };

QVector3D srgb(int hex) {
    auto c = [](int v) { return float(std::pow(v / 255.0, 2.2)); };
    return {c((hex >> 16) & 255), c((hex >> 8) & 255), c(hex & 255)};
}
QVector3D qv(const Vec3& v) { return {float(v.x), float(v.y), float(v.z)}; }

QMatrix4x4 T(float x, float y, float z) { QMatrix4x4 m; m.translate(x, y, z); return m; }
QMatrix4x4 T(const Vec3& v) { return T(float(v.x), float(v.y), float(v.z)); }
QMatrix4x4 orientZ(const QVector3D& pos, const QVector3D& dir) {
    QMatrix4x4 m; m.translate(pos); m.rotate(QQuaternion::rotationTo({0, 0, 1}, dir.normalized())); return m;
}
QMatrix4x4 pose(const Vec3& rel, const Quat& q) {
    double m[3][3];
    q.toMatrix(m);
    return QMatrix4x4(float(m[0][0]), float(m[0][1]), float(m[0][2]), float(rel.x),
                      float(m[1][0]), float(m[1][1]), float(m[1][2]), float(rel.y),
                      float(m[2][0]), float(m[2][1]), float(m[2][2]), float(rel.z),
                      0, 0, 0, 1);
}

struct Builder {
    std::map<int, MeshData> byMat;
    void add(int mat, const MeshData& m, const QMatrix4x4& xf = QMatrix4x4()) { byMat[mat].append(m, xf); }
    template <class PL> void finish(QOpenGLExtraFunctions* f, PL& out) {
        for (auto& [mat, data] : byMat) {
            auto mesh = std::make_unique<GpuMesh>();
            mesh->upload(f, data);
            out.push_back({std::move(mesh), mat});
        }
    }
};

const char* kMeshVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=2) in vec2 aUv;
uniform mat4 uModel; uniform mat4 uViewProj; uniform mat3 uNormalMat;
out vec3 vPos; out vec3 vN; out vec2 vUv;
void main() { vec4 wp = uModel * vec4(aPos, 1.0); vPos = wp.xyz; vN = uNormalMat * aNormal; vUv = aUv; gl_Position = uViewProj * wp; }
)";

const char* kMeshFS = R"(#version 330 core
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform vec3 uColor; uniform float uMetal; uniform float uRough; uniform vec3 uEmissive;
uniform vec3 uSunDir; uniform vec3 uSunCol; uniform vec3 uL1Dir; uniform vec3 uL1Col; uniform vec3 uL2Dir; uniform vec3 uL2Col;
uniform vec3 uUp; uniform vec3 uSky; uniform vec3 uGround; uniform vec3 uPointPos; uniform vec3 uPointCol;
vec3 tonemap(vec3 x) { vec3 a = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14); return pow(clamp(a, 0.0, 1.0), vec3(1.0 / 2.2)); }
vec3 lit(vec3 N, vec3 V, vec3 L, vec3 col, vec3 diff, vec3 spec, float sh) {
    float nl = max(dot(N, L), 0.0); vec3 H = normalize(L + V);
    float s = pow(max(dot(N, H), 0.0), sh) * (sh + 8.0) / 25.0;
    return col * nl * (diff + spec * s);
}
void main() {
    vec3 N = normalize(vN); vec3 V = normalize(-vPos);
    if (dot(N, V) < 0.0) N = -N;
    vec3 diff = uColor * (1.0 - uMetal); vec3 spec = mix(vec3(0.04), uColor, uMetal);
    float sh = mix(256.0, 6.0, uRough);
    vec3 c = lit(N, V, uSunDir, uSunCol, diff, spec, sh) + lit(N, V, uL1Dir, uL1Col, diff, spec, sh) + lit(N, V, uL2Dir, uL2Col, diff, spec, sh);
    vec3 Lp = uPointPos - vPos; float d2 = dot(Lp, Lp);
    c += lit(N, V, normalize(Lp), uPointCol / (1.0 + d2 * 0.02), diff, spec, sh);
    float hemi = dot(N, uUp) * 0.5 + 0.5; c += mix(uGround, uSky, hemi) * (diff + spec * 0.5);
    vec3 R = reflect(-V, N); float rh = dot(R, uUp) * 0.5 + 0.5;
    c += mix(uGround, uSky, rh) * spec * (1.0 - uRough) * 2.0;
    c += uEmissive;
    frag = vec4(tonemap(c), 1.0);
}
)";

const char* kPlanetFS = R"(#version 330 core
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform sampler2D uTex; uniform vec3 uSunDir; uniform vec3 uSunCol; uniform vec3 uAmbient;
vec3 tonemap(vec3 x) { vec3 a = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14); return pow(clamp(a, 0.0, 1.0), vec3(1.0 / 2.2)); }
void main() {
    vec3 albedo = pow(texture(uTex, vUv).rgb, vec3(2.2));
    float nl = dot(normalize(vN), uSunDir);
    vec3 c = albedo * (uSunCol * max(nl, 0.0) + uAmbient);
    frag = vec4(tonemap(c), 1.0);
}
)";

const char* kFxFS = R"(#version 330 core
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform int uMode; uniform vec3 uColor; uniform float uI; uniform float uTime; uniform float uFlip;
float h(float n) { return fract(sin(n * 127.1) * 43758.5453); }
void main() {
    float rim = abs(dot(normalize(vN), normalize(-vPos)));
    vec3 col = uColor; float a;
    if (uMode == 1) {            // drive plume, narrow end at uv.y = 1
        a = uI * pow(vUv.y, 1.8) * pow(rim, 1.6);
    } else if (uMode == 2) {     // droplet radiator sheet
        float s = mix(vUv.x, 1.0 - vUv.x, uFlip);
        float ln = floor(vUv.y * 70.0); float r = h(ln); float lp = fract(vUv.y * 70.0);
        float lane = smoothstep(0.45, 0.1, abs(lp - 0.5));
        float p = fract(s * 9.0 - uTime * (1.4 + r * 0.9) + r * 13.0);
        float dotv = smoothstep(0.09, 0.0, abs(p - 0.5)) * lane;
        float cool = 1.0 - 0.6 * s;
        col = mix(vec3(0.85, 0.16, 0.04), vec3(1.0, 0.6, 0.22), cool);
        float edge = smoothstep(0.0, 0.05, vUv.y) * smoothstep(1.0, 0.95, vUv.y);
        a = uI * edge * (dotv * 1.6 + 0.07) * cool;
    } else if (uMode == 4) {     // plasma shockwave: hard outer edge, fading in toward the centre
        float r = vUv.y;
        a = uI * (0.08 + 0.92 * pow(r, 3.0)) * (1.0 - smoothstep(0.965, 1.0, r));
    } else if (uMode == 3) {     // RCS puff, nozzle at uv.y = 0
        a = uI * pow(1.0 - vUv.y, 1.5) * pow(rim, 1.2);
    } else {
        a = uI * pow(rim, 2.0);
    }
    frag = vec4(col * a, 1.0);
}
)";

const char* kScreenFS = R"(#version 330 core
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform sampler2D uTex;
void main() { frag = vec4(texture(uTex, vUv).rgb, 1.0); }
)";

const char* kBeamVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec2 aUv; layout(location=2) in vec4 aColor;
uniform mat4 uViewProj; out vec2 vUv; out vec4 vC;
void main() { vUv = aUv; vC = aColor; gl_Position = uViewProj * vec4(aPos, 1.0); }
)";
const char* kBeamFS = R"(#version 330 core
in vec2 vUv; in vec4 vC; out vec4 frag;
void main() {
    float across = 1.0 - abs(vUv.y * 2.0 - 1.0);
    float core = pow(across, 1.4);
    float along = mix(0.12, 1.0, vUv.x) + 0.8 * smoothstep(0.85, 1.0, vUv.x);   // brighter head
    float a = vC.a * core * along;
    frag = vec4((vC.rgb + vec3(0.6) * pow(across, 6.0)) * a, 1.0);   // white-hot centre line
}
)";

const char* kPointVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aColor; layout(location=2) in float aSize;
uniform mat4 uViewProj; out vec4 vC;
void main() { vC = aColor; gl_PointSize = aSize; gl_Position = uViewProj * vec4(aPos, 1.0); }
)";
const char* kPointFS = R"(#version 330 core
in vec4 vC; out vec4 frag;
void main() { vec2 d = gl_PointCoord * 2.0 - 1.0; float r2 = dot(d, d); if (r2 > 1.0) discard; frag = vec4(vC.rgb * vC.a * (1.0 - r2 * 0.7), 1.0); }
)";
const char* kLineVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aColor;
uniform mat4 uViewProj; out vec4 vC;
void main() { vC = aColor; gl_Position = uViewProj * vec4(aPos, 1.0); }
)";
const char* kLineFS = R"(#version 330 core
in vec4 vC; out vec4 frag;
void main() { frag = vec4(vC.rgb * vC.a, 1.0); }
)";

void compile(QOpenGLShaderProgram& p, const char* vs, const char* fs) {
    p.addShaderFromSourceCode(QOpenGLShader::Vertex, vs);
    p.addShaderFromSourceCode(QOpenGLShader::Fragment, fs);
    if (!p.link()) qFatal("Shader link failed: %s", qPrintable(p.log()));
}

} // namespace

Renderer::Renderer() = default;
Renderer::~Renderer() = default;

QMatrix4x4 Renderer::viewRotation(const Quat& q) {
    const Vec3 r = -q.rotate({1, 0, 0}), u = q.rotate({0, 1, 0}), b = -q.rotate({0, 0, 1});
    return QMatrix4x4(float(r.x), float(r.y), float(r.z), 0, float(u.x), float(u.y), float(u.z), 0,
                      float(b.x), float(b.y), float(b.z), 0, 0, 0, 0, 1);
}

QMatrix4x4 Renderer::shipProjection(float fovDeg, float aspect) {
    QMatrix4x4 p; p.perspective(fovDeg, aspect, 0.05f, 2.0e5f); return p;
}

void Renderer::init() {
    initializeOpenGLFunctions();
    compile(meshProg_, kMeshVS, kMeshFS);
    compile(planetProg_, kMeshVS, kPlanetFS);
    compile(fxProg_, kMeshVS, kFxFS);
    compile(pointProg_, kPointVS, kPointFS);
    compile(lineProg_, kLineVS, kLineFS);
    compile(screenProg_, kMeshVS, kScreenFS);
    compile(beamProg_, kBeamVS, kBeamFS);

    materials_.resize(MatCount);
    materials_[Hull] = {srgb(0x5d636b), 0.4f, 0.55f, {}};
    materials_[Armor] = {srgb(0x2d3238), 0.3f, 0.75f, {}};
    materials_[Dark] = {srgb(0x191c20), 0.25f, 0.85f, {}};
    materials_[Gold] = {srgb(0xc79c3e), 0.95f, 0.36f, {}};
    materials_[Foil] = {srgb(0xb2b6bc), 0.9f, 0.3f, {}};
    materials_[Copper] = {srgb(0xa2643b), 0.95f, 0.34f, {}};
    materials_[Tungsten] = {srgb(0x4a4d52), 0.8f, 0.5f, {}};
    materials_[Pipe] = {srgb(0x6d7279), 0.7f, 0.45f, {}};
    materials_[Glass] = {srgb(0x0c1820), 0.9f, 0.05f, srgb(0x3a2a10) * 0.25f};
    materials_[Ring] = {srgb(0x8a8f96), 0.85f, 0.35f, {}};
    materials_[Accent] = {srgb(0x000000), 0, 1, srgb(0xe9a84c) * 1.4f};
    materials_[Cyan] = {srgb(0x000000), 0, 1, srgb(0x8fe3ff) * 1.4f};
    materials_[Lens] = {srgb(0x061418), 0.3f, 0.35f, srgb(0x2a8fb0) * 0.15f};
    materials_[Wall] = {srgb(0x23272c), 0.2f, 0.85f, {}};
    materials_[Frame] = {srgb(0x15181b), 0.4f, 0.6f, {}};
    materials_[Screen] = {srgb(0x05080a), 0.1f, 0.3f, srgb(0x1d4a5a) * 0.6f};
    materials_[DroneHull] = {srgb(0x3b4047), 0.5f, 0.6f, {}};
    materials_[DroneLight] = {srgb(0x000000), 0, 1, {}};

    buildShip();
    buildPlanets();

    {   // FX meshes
        // Drive jets: three nested layers, narrow at the nozzle (radii: far end, nozzle end).
        const float layers[3][2] = {{0.22f, 0.16f}, {0.8f, 0.35f}, {1.7f, 0.6f}};
        for (int i = 0; i < 3; ++i) {
            MeshData plume;
            plume.append(gen::cylinderZ(layers[i][0], layers[i][1], 1.0f, 28, false), T(0, 0, -0.5f));
            plume_[i].upload(this, plume);
        }
        ring_.upload(this, gen::annulus(0.02f, 1.0f, 96));
        MeshData pu = gen::cylinderZ(0.03f, 0.28f, 1.0f, 12, false);
        MeshData puff; puff.append(pu, T(0, 0, 0.5f)); puff_.upload(this, puff);
        for (int i = 0; i < 2; ++i) {
            const float sx = i == 0 ? 1.f : -1.f;
            MeshData sh; sh.append(gen::quadXZ(float(metis::kRadLength), float(metis::kRadDepth)), T(sx * float(metis::kRadLength) / 2, 0, 0));
            sheet_[i].upload(this, sh);
        }
        flash_.upload(this, gen::sphere(1, 20, 12));
    }
    {   // Stars
        QRandomGenerator rng(3);
        std::vector<PointVertex> stars;
        for (int i = 0; i < 6000; ++i) {
            const double u = rng.generateDouble() * 2 - 1, th = rng.generateDouble() * 2 * kPi, s = std::sqrt(1 - u * u);
            const float b = float(0.25 + std::pow(rng.generateDouble(), 3) * 0.9);
            const float sz = 1.0f + float(std::pow(rng.generateDouble(), 4)) * 2.0f;
            stars.push_back({float(1e6 * s * std::cos(th)), float(1e6 * u), float(1e6 * s * std::sin(th)), b, b * 0.97f, b, 1.0f, sz});
        }
        starCount_ = int(stars.size());
        starVao_.create(); starVao_.bind();
        starVbo_.create(); starVbo_.bind();
        starVbo_.allocate(stars.data(), int(stars.size() * sizeof(PointVertex)));
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PointVertex), nullptr);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(PointVertex), reinterpret_cast<void*>(12));
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(PointVertex), reinterpret_cast<void*>(28));
        starVao_.release(); starVbo_.release();
    }
    dynVao_.create();
    dynVbo_.create();
    dynVbo_.setUsagePattern(QOpenGLBuffer::StreamDraw);
}

void Renderer::buildShip() {
    using namespace metis;
    const float tz = float(tankZ());
    {   // Thrust body
        Builder b;
        b.add(Hull, gen::crescent());
        for (float sx : {-1.f, 1.f}) {
            QMatrix4x4 m = T(sx * 3.0f, 0.4f, -1.6f); m.rotate(sx * 31.5f, 0, 1, 0);
            b.add(Armor, gen::box(1.1f, 0.06f, 2.6f), m);
            for (double th : {20.0, 10.0}) {
                const double deg = sx > 0 ? th : 180 - th, a = deg * kDeg, r = crescentOuter(deg) - 0.1;
                QMatrix4x4 am = T(float(r * std::cos(a)), 0.38f, float(r * std::sin(a)));
                am.rotate(float(90 - deg), 0, 1, 0);
                b.add(Accent, gen::box(0.05f, 0.04f, 0.45f), am);
            }
            const float nx = sx * float(kNacelleX);
            b.add(Hull, gen::cylinderZ(0.7f, 0.7f, 4.4f, 24, false), T(nx, 0, -0.2f));
            b.add(Armor, gen::cylinderZ(0.7f, 0.06f, 0.9f, 24, true), T(nx, 0, 2.45f));
            b.add(Foil, gen::torus(0.8f, 0.26f, 14, 32), T(nx, 0, 0.9f));
            b.add(Tungsten, gen::box(0.14f, 1.1f, 1.5f), T(nx - sx * 0.88f, 0, 0.9f));
            for (float z : {-1.4f, -0.4f}) b.add(Dark, gen::torus(0.71f, 0.04f, 6, 24), T(nx, 0, z));
            // Magnetic nozzle cage
            b.add(Copper, gen::torus(0.4f, 0.11f, 10, 28), T(nx, 0, -2.55f));
            const float rings[4][2] = {{0.5f, -0.5f}, {0.66f, -0.85f}, {0.82f, -1.2f}, {0.98f, -1.55f}};
            for (auto& r : rings) b.add(Copper, gen::torus(r[0], 0.05f, 8, 36), T(nx, 0, -2.4f + r[1]));
            for (int k = 0; k < 6; ++k) {
                const float a = k * float(kPi) / 3;
                const QVector3D p0(nx + std::cos(a) * 0.42f, std::sin(a) * 0.42f, -2.55f), p1(nx + std::cos(a) * 0.98f, std::sin(a) * 0.98f, -3.95f);
                b.add(Pipe, gen::box(0.05f, 0.05f, (p1 - p0).length()), orientZ((p0 + p1) / 2, p1 - p0));
            }
            // Water tanks, dorsal and ventral, centred on the CoM plane
            for (float sy : {-1.f, 1.f}) {
                const float x = sx * 2.95f, y = sy * 0.55f;
                b.add(Gold, gen::cylinderZ(0.45f, 0.45f, 2.3f, 24, false), T(x, y, tz));
                b.add(Gold, gen::sphere(0.45f, 24, 12), T(x, y, tz + 1.15f));
                b.add(Gold, gen::sphere(0.45f, 24, 12), T(x, y, tz - 1.15f));
                for (float z : {-0.6f, 0.6f}) b.add(Dark, gen::torus(0.46f, 0.025f, 6, 24), T(x, y, tz + z));
            }
            // Coilgun (secondary weapon; not yet active)
            b.add(Pipe, gen::cylinderZ(0.1f, 0.1f, 5.6f, 12, false), T(sx * 4.85f, -0.15f, 0.9f));
            for (float z = -1.6f; z <= 3.41f; z += 0.5f) b.add(Copper, gen::torus(0.15f, 0.04f, 6, 14), T(sx * 4.85f, -0.15f, z));
            b.add(Armor, gen::cylinderZ(0.17f, 0.17f, 0.3f, 12, true), T(sx * 4.85f, -0.15f, 3.7f));
            b.add(Dark, gen::box(0.4f, 0.5f, 1.8f), T(sx * 4.55f, -0.25f, -1.0f));
            b.add(Lens, gen::sphere(0.13f, 12, 8), T(sx * 2.45f, 0.05f, 1.85f));
            // Droplet radiator emitter
            b.add(Armor, gen::box(0.2f, 0.14f, 3.5f), T(sx * float(kRadEmitterX), float(kRadEmitterY), 0));
            b.add(Cyan, gen::box(0.06f, 0.06f, 3.3f), T(sx * float(kRadEmitterX + 0.1), float(kRadEmitterY) + 0.02f, 0));
            // Yoke: pitch-axis posts from the arms to the outer gimbal ring
            QMatrix4x4 ym = T(sx * float(kRingOuter + kRin) / 2, 0, 0); ym.rotate(90, 0, 1, 0);
            b.add(Pipe, gen::cylinderZ(0.11f, 0.11f, float(kRin - kRingOuter) + 0.15f, 12, true), ym);
            QMatrix4x4 bm = T(sx * float(kRin - 0.05), 0, 0); bm.rotate(90, 0, 1, 0);
            b.add(Dark, gen::cylinderZ(0.2f, 0.2f, 0.3f, 16, true), bm);
        }
        {   // Rear-centre sight ring joining the two arms, with avionics bays top and bottom
            const float rz = float(kSightRingZ), rr = float(kSightRingR);
            b.add(Hull, gen::torus(rr, float(kSightRingTube), 16, 72), T(0, 0, rz));
            b.add(Dark, gen::torus(float(kSightHoleR) + 0.02f, 0.045f, 8, 72), T(0, 0, rz));
            b.add(Accent, gen::torus(rr, 0.02f, 6, 72), T(0, 0, rz + float(kSightRingTube)));
            for (float sy : {-1.f, 1.f}) b.add(Armor, gen::box(0.8f, 0.42f, 0.62f), T(0, sy * (rr + 0.2f), rz));
            for (float sx : {-1.f, 1.f}) {
                const double a = (-90 + sx * kArcGapDeg) * kDeg, r = (kRin + crescentOuter(-90 + sx * kArcGapDeg)) / 2;
                const QVector3D p0(float(r * std::cos(a)), 0, float(r * std::sin(a))), p1(sx * (rr + 0.12f), 0, rz);
                b.add(Armor, gen::box(0.34f, 0.5f, (p1 - p0).length() + 0.3f), orientZ((p0 + p1) / 2, p1 - p0));
            }
        }
        for (const Vec3& s : kRcsStations) b.add(Armor, gen::box(0.28f, 0.28f, 0.28f), T(s));
        for (const Thruster& t : rcsThrusters())
            b.add(Dark, gen::cylinderZ(0.03f, 0.07f, 0.13f, 10, false), orientZ(qv(t.pos), -qv(t.force)));
        b.finish(this, body_);
    }
    {   // Outer gimbal ring (pitch, doubles as the deflector coil)
        Builder b;
        b.add(Ring, gen::torus(float(kRingOuter), 0.09f, 10, 64));
        b.add(Copper, gen::torus(float(kRingOuter), 0.035f, 6, 64), T(0, 0, 0.1f));
        for (float sy : {-1.f, 1.f}) {
            QMatrix4x4 m = T(0, sy * float(kRingOuter + kRingMiddle) / 2, 0); m.rotate(90, 1, 0, 0);
            b.add(Pipe, gen::cylinderZ(0.08f, 0.08f, float(kRingOuter - kRingMiddle) + 0.1f, 10, true), m);
        }
        b.finish(this, outer_);
    }
    {   // Middle yoke (yaw): rear half-ring carrying the roll bearing
        Builder b;
        QMatrix4x4 m; m.rotate(90, 0, 1, 0); m.rotate(-90, 0, 0, 1);
        b.add(Ring, gen::torus(float(kRingMiddle), 0.08f, 10, 40, float(kPi)), m);
        b.add(Dark, gen::cylinderZ(0.32f, 0.28f, float(kRingMiddle - kPodR) + 0.05f, 16, true), T(0, 0, -float(kRingMiddle + kPodR) / 2));
        b.finish(this, middle_);
    }
    {   // Pod: soccer-ball cage. Struts and opaque panels (rear and floor) are always drawn;
        // glass panels only from outside, so from the seat you look out through the cage.
        const gen::Polyhedron P = gen::soccerBall();
        const float R = float(kPodR);
        Builder cage, glass;
        for (auto [i, j] : P.edges) {
            const QVector3D a = P.verts[i] * (R + 0.01f), bb = P.verts[j] * (R + 0.01f);
            cage.add(Ring, gen::box(0.034f, 0.034f, (bb - a).length() + 0.02f), orientZ((a + bb) / 2, bb - a));
        }
        for (const QVector3D& v : P.verts) cage.add(Pipe, gen::sphere(0.03f, 8, 6), T(v.x() * (R + 0.01f), v.y() * (R + 0.01f), v.z() * (R + 0.01f)));
        for (size_t f = 0; f < P.faces.size(); ++f) {
            const QVector3D c = P.centers[f];
            // Solid behind and beneath the seat; glass forward and forward-low, so the pilot can see
            // the repeaters under the chin and their muzzle flashes.
            const bool opaque = c.z() < -0.35f || (c.y() < -0.55f && c.z() < 0.35f);
            MeshData face, inner;
            const auto& idx = P.faces[f];
            QVector3D mid;
            for (int k : idx) mid += P.verts[k];
            mid = mid / float(idx.size());
            for (size_t k = 0; k < idx.size(); ++k) {
                const QVector3D a = P.verts[idx[k]], bb = P.verts[idx[(k + 1) % idx.size()]];
                face.tri(mid * R, a * R, bb * R, c);
                inner.tri(mid * (R - 0.03f), a * (R - 0.03f), bb * (R - 0.03f), -c);
            }
            if (opaque) { cage.add(Hull, face); cage.add(Wall, inner); }
            else glass.add(Glass, face);
        }
        cage.add(Dark, gen::cylinderZ(0.42f, 0.42f, 0.1f, 24, true), T(0, 0, -R - 0.02f));
        cage.finish(this, podCage_);
        glass.finish(this, podShell_);
    }
    {   // Plasmoid repeaters under the pod's chin (visible from inside too)
        Builder b;
        for (float sx : {-1.f, 1.f}) {
            b.add(Armor, gen::box(0.26f, 0.16f, 0.5f), T(sx * 0.5f, -0.98f, 0.3f));
            b.add(Pipe, gen::cylinderZ(0.085f, 0.07f, 1.1f, 12, false), T(sx * 0.5f, -1.02f, 0.9f));
            for (float z : {0.65f, 0.9f, 1.15f}) b.add(Copper, gen::torus(0.1f, 0.03f, 6, 14), T(sx * 0.5f, -1.02f, z));
            b.add(Cyan, gen::sphere(0.065f, 10, 8), T(sx * 0.5f, -1.02f, 1.47f));
        }
        b.finish(this, podAlways_);
    }
    {   // Cockpit interior
        Builder b;
        // Displays sit outside the band the repeater fire rises through (about 20 deg either side of
        // centre, below the horizon): systems left, navigation right, ship diagram low-left.
        for (int i = 0; i < 3; ++i) {
            const float azs[3] = {40.f, 64.f, -40.f}, es[3] = {-22.f, -34.f, -22.f};
            const float az = azs[i], e = es[i], rr = 0.82f, d = float(kDeg);
            QMatrix4x4 m = T(std::sin(az * d) * std::cos(e * d) * rr, std::sin(e * d) * rr + 0.05f, std::cos(az * d) * std::cos(e * d) * rr);
            m.rotate(az, 0, 1, 0); m.rotate(-e, 1, 0, 0);
            QMatrix4x4 bez = m; bez.translate(0, 0, 0.015f);
            b.add(Frame, gen::box(0.38f, 0.26f, 0.02f), bez);
            QMatrix4x4 sm = m; sm.rotate(180, 0, 1, 0); sm.rotate(90, 1, 0, 0);
            MeshData q; q.append(gen::quadXZ(0.34f, 0.2125f), sm);
            screenMesh_[i].upload(this, q);
        }
        for (float sx : {-1.f, 1.f}) b.add(Frame, gen::box(0.22f, 0.1f, 0.5f), T(sx * 0.48f, -0.45f, 0.2f));
        b.finish(this, interior_);
    }
    for (int i = 0; i < 2; ++i) {   // Radiator slider struts (scaled by extension) and collector bar
        const float sx = i == 0 ? 1.f : -1.f;
        Builder s, c;
        for (float z : {-1.72f, 1.72f}) s.add(Pipe, gen::box(float(kRadLength), 0.05f, 0.05f), T(sx * float(kRadLength) / 2, 0, z));
        c.add(Armor, gen::box(0.16f, 0.12f, 3.5f));
        s.finish(this, slider_[i]);
        c.finish(this, collector_[i]);
    }
}

void Renderer::buildPlanets() {
    planet_.upload(this, gen::sphere(1.0f, 128, 64));
    auto upload = [this](const QImage& img) {
        GLuint id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        const QImage im = img.convertToFormat(QImage::Format_RGBA8888);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, im.width(), im.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return id;
    };
    texJupiter_ = upload(tex::jupiter());
    texIo_ = upload(tex::io());
    QImage blank(kScreenW, kScreenH, QImage::Format_RGBA8888);
    blank.fill(QColor(4, 7, 10));
    for (GLuint& t : screenTex_) {
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kScreenW, kScreenH, 0, GL_RGBA, GL_UNSIGNED_BYTE, blank.constBits());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
}

void Renderer::setScreen(int i, const QImage& img) {
    if (i < 0 || i > 2 || !screenTex_[i]) return;
    const QImage im = img.convertToFormat(QImage::Format_RGBA8888);
    if (im.width() != kScreenW || im.height() != kScreenH) return;
    glBindTexture(GL_TEXTURE_2D, screenTex_[i]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kScreenW, kScreenH, GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
}

void Renderer::drawParts(const PartList& parts, const QMatrix4x4& model) {
    meshProg_.setUniformValue("uModel", model);
    meshProg_.setUniformValue("uNormalMat", model.normalMatrix());
    for (const Part& p : parts) {
        const Material& m = materials_[p.mat];
        meshProg_.setUniformValue("uColor", m.color);
        meshProg_.setUniformValue("uMetal", m.metal);
        meshProg_.setUniformValue("uRough", m.rough);
        meshProg_.setUniformValue("uEmissive", m.emissive);
        p.mesh->draw(this);
    }
}

void Renderer::setLights(const World& w, const Vec3& camPos, const QVector3D& plumePos, const QVector3D& plumeCol) {
    const Vec3 shipPos = w.ship.pos;
    const Vec3 up = normalized(shipPos);
    const double day = 0.25 + 0.75 * std::max(0.0, dot(up, w.sunDir));
    (void)camPos;
    meshProg_.setUniformValue("uSunDir", qv(w.sunDir));
    meshProg_.setUniformValue("uSunCol", QVector3D(2.6f, 2.5f, 2.35f));
    meshProg_.setUniformValue("uL1Dir", qv(normalized(w.jupiterPos() - shipPos)));
    meshProg_.setUniformValue("uL1Col", QVector3D(0.30f, 0.20f, 0.11f));
    meshProg_.setUniformValue("uL2Dir", qv(-up));
    meshProg_.setUniformValue("uL2Col", QVector3D(0.42f, 0.36f, 0.18f) * float(day));
    meshProg_.setUniformValue("uUp", qv(up));
    meshProg_.setUniformValue("uSky", QVector3D(0.012f, 0.016f, 0.025f));
    meshProg_.setUniformValue("uGround", QVector3D(0.07f, 0.055f, 0.025f) * float(day));
    meshProg_.setUniformValue("uPointPos", plumePos);
    meshProg_.setUniformValue("uPointCol", plumeCol);
}

void Renderer::drawFx(const GpuMesh& mesh, const QMatrix4x4& model, int mode, const QVector3D& color, float intensity, float flip) {
    fxProg_.setUniformValue("uModel", model);
    fxProg_.setUniformValue("uNormalMat", model.normalMatrix());
    fxProg_.setUniformValue("uMode", mode);
    fxProg_.setUniformValue("uColor", color);
    fxProg_.setUniformValue("uI", intensity);
    fxProg_.setUniformValue("uFlip", flip);
    mesh.draw(this);
}

void Renderer::drawLines(const std::vector<LineVertex>& v, const QMatrix4x4& vp) {
    if (v.empty()) return;
    lineProg_.bind();
    lineProg_.setUniformValue("uViewProj", vp);
    dynVao_.bind(); dynVbo_.bind();
    dynVbo_.allocate(v.data(), int(v.size() * sizeof(LineVertex)));
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), nullptr);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(LineVertex), reinterpret_cast<void*>(12));
    glDisableVertexAttribArray(2);
    glDrawArrays(GL_LINES, 0, GLsizei(v.size()));
    dynVao_.release(); dynVbo_.release();
}

void Renderer::drawPoints(const std::vector<PointVertex>& v, const QMatrix4x4& vp) {
    if (v.empty()) return;
    pointProg_.bind();
    pointProg_.setUniformValue("uViewProj", vp);
    dynVao_.bind(); dynVbo_.bind();
    dynVbo_.allocate(v.data(), int(v.size() * sizeof(PointVertex)));
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PointVertex), nullptr);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(PointVertex), reinterpret_cast<void*>(12));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(PointVertex), reinterpret_cast<void*>(28));
    glDrawArrays(GL_POINTS, 0, GLsizei(v.size()));
    dynVao_.release(); dynVbo_.release();
}

void Renderer::render(const RenderInput& in, int fbW, int fbH) {
    const World& w = *in.world;
    const Ship& s = w.ship;
    const Vec3 cam = in.cam.pos;
    const QMatrix4x4 viewRot = viewRotation(in.cam.q);

    glViewport(0, 0, fbW, fbH);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_PROGRAM_POINT_SIZE);

    // ---------------- Background pass (kilometres) ----------------
    {
        QMatrix4x4 proj; proj.perspective(in.cam.fovDeg, in.cam.aspect, 1.0f, 2.0e6f);
        const QMatrix4x4 vp = proj * viewRot;
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
        pointProg_.bind();
        pointProg_.setUniformValue("uViewProj", vp);
        starVao_.bind(); glDrawArrays(GL_POINTS, 0, starCount_); starVao_.release();
        const Vec3 sd = w.sunDir * 1e6;
        drawPoints({{float(sd.x), float(sd.y), float(sd.z), 1.0f, 0.97f, 0.9f, 1.0f, 9.0f}}, vp);
        glDisable(GL_BLEND);

        planetProg_.bind();
        planetProg_.setUniformValue("uViewProj", vp);
        planetProg_.setUniformValue("uSunDir", qv(w.sunDir));
        planetProg_.setUniformValue("uSunCol", QVector3D(2.4f, 2.3f, 2.2f));
        planetProg_.setUniformValue("uTex", 0);
        glActiveTexture(GL_TEXTURE0);
        auto drawPlanet = [&](const Vec3& center, double radius, double flatten, double spin, GLuint texId, QVector3D amb) {
            const Vec3 rel = (center - cam) / 1000.0;
            QMatrix4x4 m = T(rel);
            m.rotate(float(spin / kDeg), 0, 1, 0);
            m.scale(float(radius / 1000), float(radius * flatten / 1000), float(radius / 1000));
            planetProg_.setUniformValue("uModel", m);
            planetProg_.setUniformValue("uNormalMat", m.normalMatrix());
            planetProg_.setUniformValue("uAmbient", amb);
            glBindTexture(GL_TEXTURE_2D, texId);
            glClear(GL_DEPTH_BUFFER_BIT);
            glEnable(GL_DEPTH_TEST);
            planet_.draw(this);
        };
        drawPlanet(w.jupiterPos(), env::kRJupiter, 0.935, w.jupiterRotation(), texJupiter_, QVector3D(0.01f, 0.01f, 0.012f));
        drawPlanet({0, 0, 0}, env::kRIo, 1.0, w.ioRotation(), texIo_, QVector3D(0.03f, 0.022f, 0.012f));   // Jupiter-shine on Io's night side
    }

    // ---------------- Ship pass (metres, camera-relative) ----------------
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    const QMatrix4x4 vp = shipProjection(in.cam.fovDeg, in.cam.aspect) * viewRot;
    viewProj_ = vp;

    // Every Metis in view: ours, other players', and the practice drone.
    struct MetisInst {
        QMatrix4x4 bodyM;
        Vec3 gimbal;
        float radExt = 1, throttle = 0, exhaustVel = 50e3f, radLoad = 0.45f;
        bool burning = false, cockpit = false;
        std::array<float, 20> rcs{};
    };
    std::vector<MetisInst> ships;
    if (w.self.alive) {
        MetisInst m;
        m.bodyM = pose(s.bodyOrigin() - cam, s.q);
        m.gimbal = eulerXYZ(s.q.conj() * s.qPod);
        m.radExt = float(s.radExt);
        m.burning = s.tel.burning;
        m.throttle = float(s.tel.throttle);
        m.exhaustVel = float(s.exhaustVel);
        for (size_t i = 0; i < m.rcs.size() && i < s.tel.rcsLevel.size(); ++i) m.rcs[i] = float(s.tel.rcsLevel[i]);
        m.cockpit = in.cockpit;
        m.radLoad = float(std::min(1.0, (s.heat > 0 ? s.tel.reject : s.tel.waste) / std::max(1.0, s.tel.reject)));
        ships.push_back(m);
    }
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive) continue;
        MetisInst m;
        m.bodyM = pose(r.pos - cam, r.q);
        m.gimbal = eulerXYZ(r.q.conj() * r.qPod);
        m.radExt = r.vis.radExt;
        m.burning = r.vis.burning;
        m.throttle = r.vis.throttle;
        m.exhaustVel = r.vis.exhaustVel;
        for (size_t i = 0; i < m.rcs.size(); ++i) m.rcs[i] = r.vis.rcs[i] / 255.0f;
        ships.push_back(m);
    }
    if (w.target.alive) {
        MetisInst m;
        m.bodyM = pose(w.target.pos - cam, w.target.q);
        ships.push_back(m);
    }
    auto plumeColour = [](float ve) {
        const float vf = std::clamp((ve - 50e3f) / 250e3f, 0.0f, 1.0f);
        return QVector3D(1.0f, 0.68f, 0.42f) * (1 - vf) + QVector3D(0.55f, 0.62f, 1.0f) * vf;
    };

    meshProg_.bind();
    meshProg_.setUniformValue("uViewProj", vp);
    {   // Plume light from our own drives (the closest bright source)
        QVector3D lp, lc;
        if (w.self.alive && s.tel.burning) {
            lp = ships.front().bodyM.map(QVector3D(0, 0, -6));
            lc = plumeColour(float(s.exhaustVel)) * float(3.0 * std::sqrt(std::max(0.0, s.tel.throttle)));
        }
        setLights(w, cam, lp, lc);
    }
    QMatrix4x4 cockpitPodM;
    bool haveCockpit = false;
    for (const MetisInst& m : ships) {
        QMatrix4x4 outerM = m.bodyM; outerM.rotate(float(m.gimbal.x / kDeg), 1, 0, 0);
        QMatrix4x4 middleM = outerM; middleM.rotate(float(m.gimbal.y / kDeg), 0, 1, 0);
        QMatrix4x4 podM = middleM; podM.rotate(float(m.gimbal.z / kDeg), 0, 0, 1);
        drawParts(body_, m.bodyM);
        drawParts(outer_, outerM);
        drawParts(middle_, middleM);
        drawParts(podAlways_, podM);
        drawParts(podCage_, podM);
        if (m.cockpit) { drawParts(interior_, podM); cockpitPodM = podM; haveCockpit = true; }
        else drawParts(podShell_, podM);
        for (int i = 0; i < 2; ++i) {
            const float sx = i == 0 ? 1.f : -1.f;
            const QMatrix4x4 sm = m.bodyM * T(sx * float(metis::kRadEmitterX), float(metis::kRadEmitterY), 0);
            QMatrix4x4 slide = sm; slide.scale(std::max(0.01f, m.radExt), 1, 1);
            if (m.radExt > 0.02f) drawParts(slider_[i], slide);
            drawParts(collector_[i], sm * T(sx * float(metis::kRadLength) * m.radExt, 0, 0));
        }
    }

    if (haveCockpit) {   // Cockpit displays
        screenProg_.bind();
        screenProg_.setUniformValue("uViewProj", vp);
        screenProg_.setUniformValue("uModel", cockpitPodM);
        screenProg_.setUniformValue("uNormalMat", cockpitPodM.normalMatrix());
        screenProg_.setUniformValue("uTex", 0);
        glActiveTexture(GL_TEXTURE0);
        for (int i = 0; i < 3; ++i) { glBindTexture(GL_TEXTURE_2D, screenTex_[i]); screenMesh_[i].draw(this); }
    }

    // ---------------- Additive effects ----------------
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    fxProg_.bind();
    fxProg_.setUniformValue("uViewProj", vp);
    fxProg_.setUniformValue("uTime", float(std::fmod(w.time, 1000.0)));
    std::vector<PointVertex> flares;
    const auto& th = metis::rcsThrusters();
    for (const MetisInst& m : ships) {
        if (m.burning && m.throttle > 0.001f) {
            // Narrow jets. Colour follows exhaust velocity (warm, dense, high-thrust at 50 km/s;
            // thin and blue-violet at 300 km/s); brightness and core whiteness follow throttle.
            const float plumeI = std::sqrt(m.throttle);
            const float vf = std::clamp((m.exhaustVel - 50e3f) / 250e3f, 0.0f, 1.0f);
            const QVector3D col = plumeColour(m.exhaustVel);
            const float flick = 0.92f + 0.08f * float(QRandomGenerator::global()->generateDouble());
            const float len = 9 + 16 * vf + 6 * plumeI, wid = 1 - 0.45f * vf;
            const float k[3] = {1.0f, 0.55f, 0.28f};
            const QVector3D core = col * (0.45f - 0.2f * plumeI) + QVector3D(1, 1, 1) * (0.55f + 0.2f * plumeI);
            for (const Vec3& dp : metis::kDrivePos) {
                QMatrix4x4 pm = m.bodyM * T(dp + Vec3{0, 0, -0.2});
                pm.scale(wid, wid, len);
                for (int i = 0; i < 3; ++i)
                    drawFx(plume_[i], pm, 1, i == 0 ? core : col, 1.5f * k[i] * flick * (0.45f + 0.55f * plumeI));
                // Nozzle glow: a fixed-size sprite would look like a sun at long range, so it shrinks with distance.
                const QVector3D p = m.bodyM.map(qv(dp + Vec3{0, 0, -0.35}));
                const float k = std::clamp(30.0f / std::max(1.0f, p.length()), 0.05f, 1.0f);
                flares.push_back({p.x(), p.y(), p.z(), col.x(), col.y(), col.z(), 0.7f * plumeI * std::sqrt(k), std::max(2.0f, 40.0f * k)});
                flares.push_back({p.x(), p.y(), p.z(), 1.0f, 1.0f, 1.0f, 0.9f * plumeI * std::sqrt(k), std::max(1.5f, 12.0f * k)});
            }
        }
        for (size_t i = 0; i < th.size() && i < m.rcs.size(); ++i) {
            const float lv = m.rcs[i];
            if (lv < 0.02f) continue;
            QMatrix4x4 pm = m.bodyM * orientZ(qv(th[i].pos), -qv(th[i].force));
            pm.scale(1, 1, 0.4f + 1.6f * lv);
            drawFx(puff_, pm, 3, QVector3D(0.8f, 0.9f, 1.0f), 0.35f + 0.65f * lv);
        }
        if (m.radExt > 0.97f)
            for (int i = 0; i < 2; ++i) {
                const float sx = i == 0 ? 1.f : -1.f;
                drawFx(sheet_[i], m.bodyM * T(sx * float(metis::kRadEmitterX), float(metis::kRadEmitterY), 0), 2, {},
                       0.35f + 0.65f * m.radLoad, i == 0 ? 0.0f : 1.0f);
            }
    }
    for (const Explosion& e : w.explosions) {   // fireballs
        const float t = float(e.age);
        QMatrix4x4 m = T(e.pos - cam); m.scale(6 + 45 * std::sqrt(t));
        drawFx(flash_, m, 0, QVector3D(1.0f, 0.62f, 0.3f), std::max(0.0f, 2.2f * (1.0f - t / 2.0f)));
        QMatrix4x4 m2 = T(e.pos - cam); m2.scale(4 + 14 * std::sqrt(t));
        drawFx(flash_, m2, 0, QVector3D(1.0f, 0.95f, 0.85f), std::max(0.0f, 3.0f * (1.0f - t / 0.6f)));
    }
    for (const Impact& im : w.impacts) {
        const float a = float(im.age / kImpactLife);
        if (im.kind == Weapon::Plasma) {   // plasma shockwave: up to ~40 m across, hard edge, fading
            const float grow = 1.0f - (1.0f - a) * (1.0f - a) * (1.0f - a);
            QMatrix4x4 m = orientZ(qv(im.pos - cam), qv(im.dir)); m.scale(1.0f + 19.0f * grow);
            drawFx(ring_, m, 4, QVector3D(0.55f, 0.8f, 1.0f), 1.8f * std::pow(1.0f - a, 1.4f));
            if (a < 0.2f) {
                QMatrix4x4 f = T(im.pos - cam); f.scale(1.5f + 12.0f * a);
                drawFx(flash_, f, 0, QVector3D(0.8f, 0.92f, 1.0f), 3.0f * (1.0f - a / 0.2f));
            }
        } else if (im.kind == Weapon::Slug && a < 0.45f) {   // kinetic impact: white-hot flash
            QMatrix4x4 f = T(im.pos - cam); f.scale(2.0f + 22.0f * a);
            drawFx(flash_, f, 0, QVector3D(1.0f, 0.85f, 0.6f), 4.0f * (1.0f - a / 0.45f));
        }
    }
    drawBeams(in.beams, vp, in.cam.fovDeg, fbH);
    drawLines(in.lines, vp);
    flares.insert(flares.end(), in.points.begin(), in.points.end());
    drawPoints(flares, vp);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

// Camera-facing streaks: each segment becomes a quad at least `minPx` pixels wide.
void Renderer::drawBeams(const std::vector<Beam>& beams, const QMatrix4x4& vp, float fovDeg, int fbH) {
    if (beams.empty()) return;
    const float pixAngle = 2.0f * std::tan(fovDeg * 0.5f * float(kDeg)) / std::max(1, fbH);
    std::vector<float> v;
    v.reserve(beams.size() * 6 * 9);
    for (const Beam& b : beams) {
        const QVector3D A(b.ax, b.ay, b.az), B(b.bx, b.by, b.bz), mid = (A + B) * 0.5f;
        QVector3D side = QVector3D::crossProduct(B - A, mid);
        if (side.lengthSquared() < 1e-12f) continue;
        side.normalize();
        const float wA = std::max(b.width, b.minPx * A.length() * pixAngle) * 0.5f;
        const float wB = std::max(b.width, b.minPx * B.length() * pixAngle) * 0.5f;
        const QVector3D a0 = A - side * wA, a1 = A + side * wA, b0 = B - side * wB, b1 = B + side * wB;
        auto put = [&](const QVector3D& p, float u, float vv) { v.insert(v.end(), {p.x(), p.y(), p.z(), u, vv, b.r, b.g, b.b, b.a}); };
        const float ua = b.even ? 0.5f : 0.0f, ub = b.even ? 0.5f : 1.0f;   // even: constant brightness along
        put(a0, ua, 0); put(a1, ua, 1); put(b1, ub, 1);
        put(a0, ua, 0); put(b1, ub, 1); put(b0, ub, 0);
    }
    beamProg_.bind();
    beamProg_.setUniformValue("uViewProj", vp);
    dynVao_.bind(); dynVbo_.bind();
    dynVbo_.allocate(v.data(), int(v.size() * sizeof(float)));
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float), reinterpret_cast<void*>(12));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 9 * sizeof(float), reinterpret_cast<void*>(20));
    glDrawArrays(GL_TRIANGLES, 0, GLsizei(v.size() / 9));
    dynVao_.release(); dynVbo_.release();
}
