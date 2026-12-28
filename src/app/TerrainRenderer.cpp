#include "app/TerrainRenderer.h"

#include "core/Bodies.h"
#include "core/Terrain.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>

using namespace sj;

namespace {

constexpr int kGrid = 33;                     // vertices per patch edge (32 x 32 quads), plus a skirt ring
constexpr int kVertsPerSide = kGrid + 2;      // the outer ring is the skirt that hides cracks between levels
constexpr int kFloats = 12;                   // pos 3, normal 3, body-frame direction 3, close-up colour 3

const char* kTerrainVS = R"(
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=2) in vec3 aDir; layout(location=3) in vec3 aCol;
uniform mat4 uModel; uniform mat4 uViewProj; uniform mat3 uNormalMat;
out vec3 vPos; out vec3 vN; out vec3 vDir; out vec3 vCol; out float vW;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0); vPos = wp.xyz; vN = uNormalMat * aNormal; vDir = aDir; vCol = aCol;
    gl_Position = uViewProj * wp; vW = gl_Position.w;
}
)";

// Lighting matches the planet shader (Minnaert, eclipses by other bodies, Jupiter-shine), with a global
// map for colour and fine detail from the geometry itself. Depth is logarithmic so the ground 100 m
// below and the horizon 1,000 km away share one depth buffer.
const char* kTerrainFS = R"(
in vec3 vPos; in vec3 vN; in vec3 vDir; in vec3 vCol; in float vW; out vec4 frag;
uniform sampler2D uTex; uniform int uSrgb; uniform float uAlbedoScale; uniform vec3 uTint; uniform float uMinnaert;
uniform vec3 uSunDir; uniform vec3 uSunE; uniform vec3 uShinePos; uniform vec3 uShineE;
uniform vec3 uOccPos[4]; uniform float uOccR[4]; uniform int uOccN;
uniform float uLogC;
float sunVis(vec3 P) {
    float v = 1.0;
    for (int i = 0; i < 4; ++i) {
        if (i >= uOccN) break;
        vec3 d = uOccPos[i] - P; float t = dot(d, uSunDir);
        if (t <= 0.0) continue;
        float pen = t * 0.00093 + 1000.0;
        v *= smoothstep(uOccR[i] - pen, uOccR[i] + pen, length(d - uSunDir * t));
    }
    return v;
}
void main() {
    vec3 d = normalize(vDir);
    float phi = atan(d.z, -d.x); if (phi < 0.0) phi += 6.2831853;
    vec2 uv = vec2(phi / 6.2831853, acos(clamp(d.y, -1.0, 1.0)) / 3.14159265);
    // Mip selection without a seam where longitude wraps: take the smaller derivative of u and of u + 0.5
    vec2 uvB = vec2(fract(uv.x + 0.5), uv.y);
    vec2 dx = dFdx(uv), dy = dFdy(uv), dxB = dFdx(uvB), dyB = dFdy(uvB);
    if (abs(dxB.x) < abs(dx.x)) dx.x = dxB.x;
    if (abs(dyB.x) < abs(dy.x)) dy.x = dyB.x;
    vec3 t = textureGrad(uTex, uv, dx, dy).rgb;
    // Close up, the procedural colour (which follows the relief) takes over from the coarse global map
    float near = 1.0 - smoothstep(400e3, 2500e3, length(vPos));
    vec3 albedo = (uSrgb == 1 ? pow(t, vec3(2.2)) : t) * uAlbedoScale * uTint * mix(vec3(1.0), vCol, near);
    vec3 N = normalize(vN); vec3 V = normalize(-vPos);
    float mu0 = max(dot(N, uSunDir), 0.0), mu = max(dot(N, V), 0.02);
    float minn = pow(mu0, uMinnaert) * pow(mu, uMinnaert - 1.0);
    vec3 c = albedo * uSunE * minn * sunVis(vPos);
    c += albedo * uShineE * max(dot(N, normalize(uShinePos - vPos)), 0.0);
    frag = vec4(any(isnan(c)) || any(isinf(c)) ? vec3(0.0) : min(c, vec3(6.0e4)), 1.0);
    gl_FragDepth = uLogC > 0.0 ? log2(max(vW, 1e-3) + 1.0) * uLogC : gl_FragCoord.z;   // 0: ordinary depth
}
)";

Vec3 rotY(const Vec3& d, double a) { const double c = std::cos(a), s = std::sin(a); return {c * d.x + s * d.z, d.y, -s * d.x + c * d.z}; }

} // namespace

size_t TerrainRenderer::KeyHash::operator()(const Key& k) const {
    size_t h = size_t(k.body) * 73856093u ^ size_t(k.face) * 19349663u ^ size_t(k.level) * 83492791u;
    return h ^ (size_t(k.x) * 2654435761u) ^ (size_t(k.y) * 40503u << 16);
}

TerrainRenderer::TerrainRenderer() {
    const unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
    for (unsigned i = 0; i < n; ++i) threads_.emplace_back([this] { worker(); });
}

TerrainRenderer::~TerrainRenderer() {
    stop_ = true;
    cv_.notify_all();
    for (std::thread& t : threads_) t.join();
}

void TerrainRenderer::init(QOpenGLExtraFunctions* gl, const char* vsHeader, const char* fsHeader) {
    gl_ = gl;
    prog_.addShaderFromSourceCode(QOpenGLShader::Vertex, QByteArray(vsHeader) + kTerrainVS);
    prog_.addShaderFromSourceCode(QOpenGLShader::Fragment, QByteArray(fsHeader) + kTerrainFS);
    if (!prog_.link()) qFatal("terrain shader: %s", qPrintable(prog_.log()));
    // One index buffer shared by every patch: the grid plus its skirt ring
    std::vector<GLuint> idx;
    auto at = [](int i, int j) { return GLuint(j * kVertsPerSide + i); };
    for (int j = 0; j < kVertsPerSide - 1; ++j)
        for (int i = 0; i < kVertsPerSide - 1; ++i) {
            idx.insert(idx.end(), {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j), at(i + 1, j + 1), at(i, j + 1)});
        }
    indexCount_ = int(idx.size());
    ibo_.create();
    ibo_.bind();
    ibo_.allocate(idx.data(), int(idx.size() * sizeof(GLuint)));
    ibo_.release();
}

Vec3 TerrainRenderer::cubeDir(int face, double u, double v) {
    // Tangent-adjusted cube map: spreads vertices more evenly than a plain cube projection
    u = std::tan(u * kPi / 4); v = std::tan(v * kPi / 4);
    Vec3 p;
    switch (face) {
    case 0: p = {1, v, -u}; break;
    case 1: p = {-1, v, u}; break;
    case 2: p = {u, 1, -v}; break;
    case 3: p = {u, -1, v}; break;
    case 4: p = {u, v, 1}; break;
    default: p = {-u, v, -1}; break;
    }
    return normalized(p);
}

TerrainRenderer::PatchData TerrainRenderer::build(const Key& k, uint32_t seed) {
    PatchData d{k, seed, {}, 0, {}};
    const double R = kBodyInfo[k.body].radius;
    const double span = 2.0 / (1 << k.level);
    const double u0 = -1 + k.x * span, v0 = -1 + k.y * span;
    // Heights on the grid plus one extra ring outside it (for normals at the edges)
    constexpr int G = kGrid + 2;
    std::vector<Vec3> pos(size_t(G * G)), dir(size_t(G * G));
    for (int j = 0; j < G; ++j)
        for (int i = 0; i < G; ++i) {
            const double u = u0 + (i - 1) * span / (kGrid - 1), v = v0 + (j - 1) * span / (kGrid - 1);
            const Vec3 dd = cubeDir(k.face, std::clamp(u, -1.0, 1.0), std::clamp(v, -1.0, 1.0));
            const double r = R + terrain::height(k.body, dd, seed);
            dir[size_t(j * G + i)] = dd;
            pos[size_t(j * G + i)] = dd * r;
        }
    const Vec3 cdir = cubeDir(k.face, u0 + span / 2, v0 + span / 2);
    d.center = cdir * (R + terrain::height(k.body, cdir, seed));
    auto P = [&](int i, int j) { return pos[size_t(j * G + i)]; };
    // Skirt depth: enough to hide the largest step between neighbouring levels
    const double edge = norm(P(1, 1) - P(kGrid, 1));
    const double skirt = std::min(edge * 0.05 + 20.0, 3000.0);
    d.verts.reserve(size_t(kVertsPerSide * kVertsPerSide * kFloats));
    for (int j = 0; j < kVertsPerSide; ++j)
        for (int i = 0; i < kVertsPerSide; ++i) {
            // Skirt ring vertices sit on the patch edge, pulled down toward the centre of the body
            const int gi = std::clamp(i, 1, kGrid), gj = std::clamp(j, 1, kGrid);
            const bool isSkirt = i != gi || j != gj;
            const Vec3 dd = dir[size_t(gj * G + gi)];
            Vec3 p = P(gi, gj);
            const Vec3 n = normalized(cross(P(gi, gj + 1) - P(gi, gj - 1), P(gi + 1, gj) - P(gi - 1, gj)));
            const Vec3 nn = dot(n, dd) < 0 ? -n : n;
            if (isSkirt) p = p - dd * skirt;
            const Vec3 rel = p - d.center;
            d.radius = std::max(d.radius, norm(rel));
            const Vec3 col = terrain::albedo(k.body, dd, seed);
            d.verts.insert(d.verts.end(), {float(rel.x), float(rel.y), float(rel.z), float(nn.x), float(nn.y), float(nn.z),
                                           float(dd.x), float(dd.y), float(dd.z), float(col.x), float(col.y), float(col.z)});
        }
    return d;
}

void TerrainRenderer::request(const Key& k) {
    std::lock_guard<std::mutex> l(m_);
    if (inFlight_.count(k)) return;
    inFlight_.insert(k);
    queue_.push_front({k, seed_});   // newest requests first: they're what the camera needs now
    cv_.notify_one();
}

void TerrainRenderer::worker() {
    for (;;) {
        std::pair<Key, uint32_t> job;
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait(l, [this] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            job = queue_.front();
            queue_.pop_front();
        }
        PatchData d = build(job.first, job.second);
        std::lock_guard<std::mutex> l(m_);
        done_.push_back(std::move(d));
    }
}

int TerrainRenderer::pending() const {
    std::lock_guard<std::mutex> l(m_);
    return int(inFlight_.size());
}

void TerrainRenderer::uploadReady(int budget) {
    std::vector<PatchData> ready;
    {
        std::lock_guard<std::mutex> l(m_);
        const int n = std::min(budget, int(done_.size()));
        ready.assign(std::make_move_iterator(done_.begin()), std::make_move_iterator(done_.begin() + n));
        done_.erase(done_.begin(), done_.begin() + n);
        for (const PatchData& d : ready) inFlight_.erase(d.key);
    }
    for (PatchData& d : ready) {
        if (d.seed != seed_) continue;   // stale: the seed changed while it was building
        Patch p;
        p.center = d.center;
        p.radius = d.radius;
        p.lastUsed = frame_;
        p.vao = std::make_unique<QOpenGLVertexArrayObject>();
        p.vao->create();
        p.vao->bind();
        p.vbo = std::make_unique<QOpenGLBuffer>(QOpenGLBuffer::VertexBuffer);
        p.vbo->create();
        p.vbo->bind();
        p.vbo->allocate(d.verts.data(), int(d.verts.size() * sizeof(float)));
        ibo_.bind();
        for (int a = 0; a < 4; ++a) {
            gl_->glEnableVertexAttribArray(GLuint(a));
            gl_->glVertexAttribPointer(GLuint(a), 3, GL_FLOAT, GL_FALSE, kFloats * sizeof(float), reinterpret_cast<void*>(size_t(a * 3) * sizeof(float)));
        }
        p.vao->release();
        patches_[d.key] = std::move(p);
    }
}

void TerrainRenderer::select(const World& w, const Key& k, const Vec3& camBody, double camDist, std::vector<Key>& out) {
    const double R = kBodyInfo[k.body].radius;
    const double span = 2.0 / (1 << k.level);
    const double u0 = -1 + k.x * span, v0 = -1 + k.y * span;
    const Vec3 cdir = cubeDir(k.face, u0 + span / 2, v0 + span / 2);
    const double size = R * span * 0.9;   // patch edge length, roughly
    const Vec3 c = cdir * R;
    const double dist = norm(camBody - c);
    // Beyond the horizon? (the patch's nearest point can't be seen over the limb)
    const double relief = terrain::maxRelief(k.body);
    const double bound = size * 0.75 + relief;
    const double horizon = std::sqrt(std::max(0.0, camDist * camDist - (R - relief) * (R - relief))) + std::sqrt(std::max(0.0, (R + relief) * (R + relief) - (R - relief) * (R - relief)));
    if (dist - bound > horizon) return;
    const bool split = k.level < maxLevel_ && dist < lodK_ * size;
    if (split) {
        Key ch[4] = {{k.body, k.face, k.level + 1, k.x * 2, k.y * 2}, {k.body, k.face, k.level + 1, k.x * 2 + 1, k.y * 2},
                     {k.body, k.face, k.level + 1, k.x * 2, k.y * 2 + 1}, {k.body, k.face, k.level + 1, k.x * 2 + 1, k.y * 2 + 1}};
        bool all = true;
        for (const Key& c4 : ch) if (!ready(c4)) { request(c4); all = false; }
        if (all) {
            for (const Key& c4 : ch) select(w, c4, camBody, camDist, out);
            return;
        }
    }
    if (ready(k)) out.push_back(k);
    else request(k);
}

void TerrainRenderer::evict() {
    if (patches_.size() < 3000) return;
    std::vector<std::pair<int, Key>> age;
    for (const auto& [k, p] : patches_) if (k.level > 0) age.push_back({p.lastUsed, k});
    std::sort(age.begin(), age.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < age.size() / 3; ++i) patches_.erase(age[i].second);
}

void TerrainRenderer::clear() {
    patches_.clear();
    std::lock_guard<std::mutex> l(m_);
    queue_.clear();
}

bool TerrainRenderer::covered(int body) const {
    for (int f = 0; f < 6; ++f) if (!ready({body, f, 0, 0, 0})) return false;
    return true;
}

int TerrainRenderer::draw(const World& w, int body, const Vec3& camPos, const QMatrix4x4& viewProj, float logC,
                          const TerrainLook& look, const TerrainLighting& light) {
    ++frame_;
    if (w.terrainSeed != seed_) { clear(); seed_ = w.terrainSeed; }
    uploadReady(24);
    const double rot = w.bodyRotation(body);
    const Vec3 bp = w.bodyPos(body);
    const Vec3 camBody = rotY(camPos - bp, -rot);   // the camera in the body-fixed frame
    const double camDist = norm(camBody);
    evict();   // before selecting: evicting after it freed patches just selected (by age, not yet stamped this frame)
    std::vector<Key>& sel = sel_;
    sel.clear();
    lastBody_ = body; lastCam_ = camPos;
    for (int f = 0; f < 6; ++f) {
        const Key root{body, f, 0, 0, 0};
        if (!ready(root)) { request(root); continue; }
        select(w, root, camBody, camDist, sel);
    }
    if (sel.empty()) return 0;
    lastLook_ = look; lastLight_ = light;
    return drawSelected(w, viewProj, logC);
}

int TerrainRenderer::redraw(const World& w, const QMatrix4x4& viewProj, float logC) {
    return sel_.empty() ? 0 : drawSelected(w, viewProj, logC);
}

int TerrainRenderer::drawSelected(const World& w, const QMatrix4x4& viewProj, float logC) {
    const int body = lastBody_;
    const Vec3 camPos = lastCam_;
    const TerrainLook& look = lastLook_;
    const TerrainLighting& light = lastLight_;
    const double rot = w.bodyRotation(body);
    const Vec3 bp = w.bodyPos(body);
    const std::vector<Key>& sel = sel_;
    prog_.bind();
    prog_.setUniformValue("uViewProj", viewProj);
    prog_.setUniformValue("uLogC", logC);
    prog_.setUniformValue("uTex", 0);
    prog_.setUniformValue("uSrgb", look.srgb ? 1 : 0);
    prog_.setUniformValue("uAlbedoScale", look.albedoScale);
    prog_.setUniformValue("uTint", look.tint);
    prog_.setUniformValue("uMinnaert", look.minnaert);
    prog_.setUniformValue("uSunDir", light.sunDir);
    prog_.setUniformValue("uSunE", light.sunE);
    prog_.setUniformValue("uShinePos", light.shinePos);
    prog_.setUniformValue("uShineE", light.shineE);
    prog_.setUniformValueArray("uOccPos", light.occPos, light.occN);
    prog_.setUniformValueArray("uOccR", light.occR, light.occN, 1);
    prog_.setUniformValue("uOccN", light.occN);
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, look.texture);
    // The body's rotation, shared by every patch; positions relative to the camera in double first
    QMatrix4x4 rotM;
    rotM.rotate(float(rot / kDeg), 0, 1, 0);
    const QMatrix3x3 nm = rotM.normalMatrix();
    prog_.setUniformValue("uNormalMat", nm);
    for (const Key& k : sel) {
        const auto it = patches_.find(k);   // never operator[]: it would make an empty patch with no vertex array
        if (it == patches_.end() || !it->second.vao) continue;
        Patch& p = it->second;
        p.lastUsed = frame_;
        const Vec3 rel = bp + rotY(p.center, rot) - camPos;
        QMatrix4x4 m;
        m.translate(float(rel.x), float(rel.y), float(rel.z));
        m *= rotM;
        prog_.setUniformValue("uModel", m);
        p.vao->bind();
        gl_->glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    }
    gl_->glBindVertexArray(0);
    return int(sel.size());
}
