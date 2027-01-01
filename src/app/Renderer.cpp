#include "app/Renderer.h"

#include "app/Textures.h"
#include "core/Bodies.h"
#include "core/Constants.h"
#include "core/Ephemeris.h"

#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQuaternion>
#include <QRandomGenerator>

#include <array>
#include <map>

using namespace sj;

namespace {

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


// Polygon mode (wireframe) is desktop OpenGL, outside the ES-compatible function set the renderer uses: loaded from the context
#ifndef GL_LINE
#define GL_LINE 0x1B01
#endif
#ifndef GL_FILL
#define GL_FILL 0x1B02
#endif
#ifndef GL_POLYGON_OFFSET_LINE
#define GL_POLYGON_OFFSET_LINE 0x2A02
#endif
void polygonMode(GLenum face, GLenum mode) {
    using Fn = void (QOPENGLF_APIENTRYP)(GLenum, GLenum);
    static Fn fn = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        if (auto* ctx = QOpenGLContext::currentContext()) fn = reinterpret_cast<Fn>(ctx->getProcAddress("glPolygonMode"));
    }
    if (fn) fn(face, mode);
}

const char* kMeshVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=2) in vec2 aUv;
uniform mat4 uModel; uniform mat4 uViewProj; uniform mat3 uNormalMat;
out vec3 vPos; out vec3 vN; out vec2 vUv;
void main() { vec4 wp = uModel * vec4(aPos, 1.0); vPos = wp.xyz; vN = uNormalMat * aNormal; vUv = aUv; gl_Position = uViewProj * wp; }
)";

// The scene is rendered in linear HDR. Eye adaptation sets the exposure; overlays that must stay readable
// (beams, lines, cockpit screens) divide it back out.
#define SJ_EXPOSURE_GLSL \
    "uniform sampler2D uAdapt; uniform float uKey; uniform vec2 uExpRange;\n" \
    "float exposure() { return clamp(uKey / max(texelFetch(uAdapt, ivec2(0), 0).r, 1e-6), uExpRange.x, uExpRange.y); }\n"

const char* kMeshFS = R"(#version 330 core
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform vec3 uColor; uniform float uMetal; uniform float uRough; uniform vec3 uEmissive;
uniform float uGlass;   // 0: opaque. Otherwise the share of the light behind a pane it blocks, seen straight on
uniform sampler2D uAlbedo; uniform int uUseTex;
// Drawing style (the hangar): 0 shaded, 1 flat (faceted, no textures), 2 clay (faceted grey), 3 clay with edges, 9 a line colour
uniform int uStyle; uniform vec3 uWire;
// Lights: the Sun (shadowed), Jupiter, Io's day side below (a bright hemisphere), faint fill, the drive plume.
uniform vec3 uSunDir; uniform vec3 uSunE; uniform vec3 uJupDir; uniform vec3 uJupE;
uniform vec3 uUp; uniform vec3 uIoE; uniform vec3 uFillE; uniform vec3 uPointPos; uniform vec3 uPointCol;
uniform sampler2DShadow uShadow; uniform mat4 uLightVP; uniform int uUseShadow; uniform float uShadowTexel;
vec3 lit(vec3 N, vec3 V, vec3 L, vec3 col, vec3 diff, vec3 spec, float sh) {
    float nl = max(dot(N, L), 0.0); vec3 H = L + V; H *= inversesqrt(max(dot(H, H), 1e-12));   // never NaN
    float s = pow(max(dot(N, H), 0.0), sh) * (sh + 8.0) / 25.0;
    return col * nl * (diff + spec * s);
}
float sunShadow(vec3 P, vec3 N) {
    if (uUseShadow == 0) return 1.0;
    vec4 q = uLightVP * vec4(P + N * 0.02, 1.0);
    vec3 c = q.xyz / q.w * 0.5 + 0.5;
    if (c.x < 0.0 || c.y < 0.0 || c.x > 1.0 || c.y > 1.0 || c.z > 1.0) return 1.0;
    float s = 0.0;
    for (int i = -1; i <= 1; ++i)
        for (int j = -1; j <= 1; ++j) s += texture(uShadow, vec3(c.xy + vec2(i, j) * uShadowTexel, c.z - 0.0008));
    return s / 9.0;
}
void main() {
    if (uStyle == 9) { frag = vec4(uWire, 1.0); return; }
    vec3 N = uStyle >= 1 ? normalize(cross(dFdx(vPos), dFdy(vPos))) : normalize(vN); vec3 V = normalize(-vPos);
    if (dot(N, V) < 0.0) N = -N;
    vec3 base = uColor;
    if (uUseTex == 1 && uStyle == 0) base *= pow(texture(uAlbedo, vUv).rgb, vec3(2.2));   // paint and wear multiply the colour
    float metal = uMetal, rough = uRough;
    if (uStyle >= 2) { base = vec3(0.16); metal = 0.0; rough = 0.8; }   // clay: every part the same, to read the forms
    vec3 diff = base * (1.0 - metal); vec3 spec = mix(vec3(0.04), base, metal);
    float sh = mix(256.0, 6.0, rough);
    vec3 c = lit(N, V, uSunDir, uSunE * sunShadow(vPos, N), diff, spec, sh) + lit(N, V, uJupDir, uJupE, diff, spec, sh);
    float g = clamp(0.5 - 0.5 * dot(N, uUp), 0.0, 1.0);               // facing Io
    vec3 R = reflect(-V, N); float rg = clamp(0.5 - 0.5 * dot(R, uUp), 0.0, 1.0);
    c += uIoE * (g * diff + rg * spec * (1.0 - rough));
    c += uFillE * (diff + spec * 0.3);
    vec3 Lp = uPointPos - vPos; float d2 = dot(Lp, Lp);
    c += lit(N, V, Lp * inversesqrt(max(d2, 1e-12)), uPointCol / (1.0 + d2 * 0.02), diff, spec, sh);
    c += uEmissive;
    // Glass: premultiplied, so its reflections add and the tint dims what's behind; at grazing angles it is all mirror (Fresnel)
    float a = 1.0;
    if (uGlass > 0.0 && uStyle < 2) a = mix(uGlass, 1.0, pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0));
    frag = vec4(any(isnan(c)) || any(isinf(c)) ? vec3(0.0) : min(c, vec3(6.0e4)), a);
}
)";

const char* kPlanetFS = R"(#version 330 core
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform sampler2D uTex; uniform int uSrgb; uniform float uAlbedoScale; uniform vec3 uTint; uniform float uMinnaert;
uniform vec3 uSunDir; uniform vec3 uSunE;
uniform vec3 uOccPos[4]; uniform float uOccR[4]; uniform int uOccN;   // bodies that can shadow this one (km, camera-relative)
uniform vec3 uShinePos; uniform vec3 uShineE;   // light reflected from a nearby body (Jupiter-shine on Io)
uniform vec3 uHaze;                             // limb haze (Jupiter's upper atmosphere)
float sunVis(vec3 P) {   // shadows of the other bodies, each with a penumbra from the Sun's 0.05 deg radius
    float v = 1.0;
    for (int i = 0; i < 4; ++i) {
        if (i >= uOccN) break;
        vec3 d = uOccPos[i] - P; float t = dot(d, uSunDir);
        if (t <= 0.0) continue;
        float pen = t * 0.00093 + 1.0;
        v *= smoothstep(uOccR[i] - pen, uOccR[i] + pen, length(d - uSunDir * t));
    }
    return v;
}
void main() {
    vec3 N = normalize(vN); vec3 V = normalize(-vPos);
    vec3 t = texture(uTex, vUv).rgb;
    vec3 albedo = (uSrgb == 1 ? pow(t, vec3(2.2)) : t) * uAlbedoScale * uTint;
    float mu0 = max(dot(N, uSunDir), 0.0), mu = max(dot(N, V), 0.02);
    float minn = pow(mu0, uMinnaert) * pow(mu, uMinnaert - 1.0);   // Minnaert law (k = 1: Lambert)
    vec3 c = albedo * uSunE * minn * sunVis(vPos);
    c += albedo * uShineE * max(dot(N, normalize(uShinePos - vPos)), 0.0);
    c += uHaze * pow(1.0 - mu, 4.0) * smoothstep(-0.15, 0.35, dot(N, uSunDir));
    frag = vec4(any(isnan(c)) || any(isinf(c)) ? vec3(0.0) : min(c, vec3(6.0e4)), 1.0);
}
)";

const char* kFxFS = R"(#version 330 core
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform int uMode; uniform vec3 uColor; uniform float uI; uniform float uTime; uniform float uFlip;
float h(float n) { return fract(sin(n * 127.1) * 43758.5453); }
void main() {
    float rim = clamp(abs(dot(normalize(vN), normalize(-vPos))), 0.0, 1.0);
    vec2 uv = clamp(vUv, 0.0, 1.0);   // interpolation can step just outside 0..1, and pow() of a negative is NaN
    vec3 col = uColor; float a;
    if (uMode == 1) {            // drive plume, narrow end at uv.y = 1
        a = uI * pow(uv.y, 1.8) * pow(rim, 1.6);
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
        float r = uv.y;
        a = uI * (0.08 + 0.92 * pow(r, 3.0)) * (1.0 - smoothstep(0.965, 1.0, r));
    } else if (uMode == 3) {     // RCS puff, nozzle at uv.y = 0
        a = uI * pow(1.0 - uv.y, 1.5) * pow(rim, 1.2);
    } else {
        a = uI * pow(rim, 2.0);
    }
    vec3 o = col * a;
    frag = vec4(any(isnan(o)) || any(isinf(o)) ? vec3(0.0) : min(o, vec3(6.0e4)), 1.0);
}
)";

const char* kScreenFS = R"(#version 330 core
)" SJ_EXPOSURE_GLSL R"(
in vec3 vPos; in vec3 vN; in vec2 vUv; out vec4 frag;
uniform sampler2D uTex; uniform float uOpacity; uniform float uBrightness;
void main() {   // readable at any exposure; alpha lays it over the screen's material (or scales glass's added light)
    frag = vec4(pow(texture(uTex, vUv).rgb, vec3(2.2)) * 1.3 * uBrightness / exposure(), uOpacity);
}
)";

const char* kBeamVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec2 aUv; layout(location=2) in vec4 aColor;
uniform mat4 uViewProj; out vec2 vUv; out vec4 vC;
void main() { vUv = aUv; vC = aColor; gl_Position = uViewProj * vec4(aPos, 1.0); }
)";
const char* kBeamFS = R"(#version 330 core
)" SJ_EXPOSURE_GLSL R"(
in vec2 vUv; in vec4 vC; out vec4 frag;
void main() {
    float across = clamp(1.0 - abs(vUv.y * 2.0 - 1.0), 0.0, 1.0);   // pow() of a negative is NaN
    float core = pow(across, 1.4);
    float along = mix(0.12, 1.0, clamp(vUv.x, 0.0, 1.0)) + 0.8 * smoothstep(0.85, 1.0, vUv.x);   // brighter head
    float a = vC.a * core * along;
    frag = vec4((vC.rgb + vec3(0.6) * pow(across, 6.0)) * a / exposure(), 1.0);   // white-hot centre line
}
)";

// Scales the offscreen scene (any render resolution) onto the window.
const char* kPresentVS = R"(#version 330 core
out vec2 vUv;
void main() { vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0); vUv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }
)";
const char* kPresentFS = R"(#version 330 core
)" SJ_EXPOSURE_GLSL R"(
in vec2 vUv; out vec4 frag; uniform sampler2D uTex; uniform sampler2D uBloom; uniform int uLevels; uniform float uFade;
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    float e = exposure();
    vec3 c = texture(uTex, vUv).rgb * e;
    if (any(isnan(c)) || any(isinf(c))) c = vec3(0.0);
    // Glare: light scattered in the eye and optics (the bloom chain, summed over its levels).
    vec3 b = uLevels > 0 ? texture(uBloom, vUv).rgb * (e / float(uLevels)) : vec3(0.0);
    if (any(isnan(b)) || any(isinf(b))) b = vec3(0.0);
    c += b * 0.05 + min(max(b - 1.5, vec3(0.0)) * 0.08, vec3(0.6));
    frag = vec4(pow(aces(c), vec3(1.0 / 2.2)) * uFade, 1.0);
}
)";

const char* kPointVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aColor; layout(location=2) in float aSize;
uniform mat4 uViewProj; uniform float uPxScale; out vec4 vC;
void main() { vC = aColor; gl_PointSize = max(1.0, aSize * uPxScale); gl_Position = uViewProj * vec4(aPos, 1.0); }
)";
const char* kPointFS = R"(#version 330 core
)" SJ_EXPOSURE_GLSL R"(
in vec4 vC; out vec4 frag; uniform int uFixed;
void main() {
    vec2 d = gl_PointCoord * 2.0 - 1.0; float r2 = dot(d, d); if (r2 > 1.0) discard;
    frag = vec4(vC.rgb * vC.a * (1.0 - r2 * 0.7) / (uFixed == 1 ? exposure() : 1.0), 1.0);
}
)";
const char* kLineVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aColor;
uniform mat4 uViewProj; out vec4 vC;
void main() { vC = aColor; gl_Position = uViewProj * vec4(aPos, 1.0); }
)";
const char* kLineFS = R"(#version 330 core
)" SJ_EXPOSURE_GLSL R"(
in vec4 vC; out vec4 frag;
void main() { frag = vec4(vC.rgb * vC.a / exposure(), 1.0); }
)";

// Sky: the Milky Way (celestial coordinates) and the Sun's disc, per pixel from the view direction.
const char* kSkyFS = R"(#version 330 core
in vec2 vUv; out vec4 frag;
uniform mat3 uViewToWorld; uniform vec2 uTanHalf; uniform mat3 uWorldToEq;
uniform sampler2D uSky; uniform float uSkyScale;
uniform vec3 uSunDir; uniform float uSunCos; uniform vec3 uSunL;
const float PI = 3.14159265;
void main() {
    vec2 ndc = vUv * 2.0 - 1.0;
    vec3 d = normalize(uViewToWorld * vec3(ndc.x * uTanHalf.x, ndc.y * uTanHalf.y, -1.0));
    vec3 q = uWorldToEq * d;
    vec2 uv = vec2(fract(0.5 - atan(q.y, q.x) / (2.0 * PI)), 0.5 - asin(clamp(q.z, -1.0, 1.0)) / PI);
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    dx.x -= floor(dx.x + 0.5); dy.x -= floor(dy.x + 0.5);   // no mip seam where RA wraps
    vec3 v = textureGrad(uSky, uv, dx, dy).rgb;
    vec3 c = v * v * v * uSkyScale;                         // stored as the cube root of radiance
    float sd = dot(d, uSunDir);
    c += uSunL * smoothstep(uSunCos - (1.0 - uSunCos) * 0.6, uSunCos + (1.0 - uSunCos) * 0.3, sd);
    frag = vec4(c, 1.0);
}
)";

// Glare (bloom): a chain of half-resolution blurs. Downsample with a 13-tap filter (Jimenez, "Next
// generation post processing in Call of Duty: Advanced Warfare", 2014), the first pass weighting each tap
// group by 1/(1+luma) so one very bright pixel (the Sun) cannot dominate or flicker; then upsample with a
// tent filter, adding each level into the next larger one. Round, smooth and stable as things move.
const char* kBloomDownFS = R"(#version 330 core
in vec2 vUv; out vec4 frag;
uniform sampler2D uSrc; uniform vec2 uTexel; uniform int uKaris;
// Level 0 only: the scene texture has mips.
vec3 s(vec2 o) { vec3 c = textureLod(uSrc, vUv + o * uTexel, 0.0).rgb; return any(isnan(c)) || any(isinf(c)) ? vec3(0.0) : min(c, vec3(6.0e4)); }
float w(vec3 c) { return uKaris == 1 ? 1.0 / (1.0 + dot(c, vec3(0.2126, 0.7152, 0.0722))) : 1.0; }
void main() {
    vec3 a = s(vec2(-2, 2)), b = s(vec2(0, 2)), c = s(vec2(2, 2));
    vec3 d = s(vec2(-2, 0)), e = s(vec2(0, 0)), f = s(vec2(2, 0));
    vec3 g = s(vec2(-2, -2)), h = s(vec2(0, -2)), i = s(vec2(2, -2));
    vec3 j = s(vec2(-1, 1)), k = s(vec2(1, 1)), l = s(vec2(-1, -1)), m = s(vec2(1, -1));
    vec3 g0 = (j + k + l + m) * 0.25, g1 = (a + b + d + e) * 0.25, g2 = (b + c + e + f) * 0.25;
    vec3 g3 = (d + e + g + h) * 0.25, g4 = (e + f + h + i) * 0.25;
    float w0 = w(g0) * 0.5, w1 = w(g1) * 0.125, w2 = w(g2) * 0.125, w3 = w(g3) * 0.125, w4 = w(g4) * 0.125;
    frag = vec4((g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4), 1.0);
}
)";
const char* kBloomUpFS = R"(#version 330 core
in vec2 vUv; out vec4 frag;
uniform sampler2D uSrc; uniform vec2 uTexel;
void main() {
    vec3 c = texture(uSrc, vUv).rgb * 4.0;
    c += (texture(uSrc, vUv + vec2(-1, 0) * uTexel).rgb + texture(uSrc, vUv + vec2(1, 0) * uTexel).rgb +
          texture(uSrc, vUv + vec2(0, -1) * uTexel).rgb + texture(uSrc, vUv + vec2(0, 1) * uTexel).rgb) * 2.0;
    c += texture(uSrc, vUv + vec2(-1, -1) * uTexel).rgb + texture(uSrc, vUv + vec2(1, -1) * uTexel).rgb +
         texture(uSrc, vUv + vec2(-1, 1) * uTexel).rgb + texture(uSrc, vUv + vec2(1, 1) * uTexel).rgb;
    frag = vec4(c / 16.0, 1.0);
}
)";

const char* kDepthFS = R"(#version 330 core
void main() {}
)";

// Eye adaptation: ease the adapted luminance toward the scene's average (fast to brighten, slow to darken).
const char* kAdaptFS = R"(#version 330 core
out vec4 frag;
uniform sampler2D uScene; uniform float uLod; uniform sampler2D uPrev; uniform float uDt; uniform int uInit; uniform float uFixedL;
uniform vec2 uLRange;   // the luminances where exposure hits its limits: the iris never goes past them
uniform vec2 uMeter;    // half-size, in screen UV, of the metered region: a fixed cone round the view axis
float lum(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
void main() {
    if (uFixedL > 0.0) { frag = vec4(uFixedL, log(uFixedL), log(uFixedL), 1.0); return; }
    // Average over the screen, plus a share of the brightest region: a sunlit planet in view sets the
    // exposure even when it covers little of the screen (and the stars drop out, as they would).
    // Only a fixed cone round the view axis is metered (the same angles at every field of view), so zooming in or
    // out doesn't change the exposure: the field of view is a display setting, not what the pilot's eye takes in
    float lod = max(uLod - 4.0 + log2(max(2.0 * max(uMeter.x, uMeter.y), 1e-3)), 0.0);
    float mean = 0.0, peak = 0.0;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            vec2 uv = vec2(0.5) + (vec2(float(x), float(y)) + 0.5) / 16.0 * 2.0 * uMeter - uMeter;
            float l = lum(textureLod(uScene, uv, lod).rgb);
            mean += l; peak = max(peak, l);
        }
    }
    mean /= 256.0;
    float L = max(mean + 0.6 * peak, 1e-6);
    // Iris: two followers in log luminance. The fast one covers the first half of a change within about
    // a second; the slow one finishes it, so full adaptation takes ~6.5 s to brightness and ~9 s to dark.
    vec4 prev = texelFetch(uPrev, ivec2(0), 0);
    float target = log(clamp(isnan(L) || isinf(L) ? 0.05 : L, uLRange.x, uLRange.y));
    if (uInit == 1 || isnan(prev.g) || isinf(prev.g) || isnan(prev.b) || isinf(prev.b)) prev = vec4(0.0, target, target, 0.0);
    bool closing = target > prev.b;                  // getting brighter: the iris closes
    float tf = closing ? 0.25 : 0.4, ts = closing ? 1.4 : 2.0;
    float f = prev.g + (target - prev.g) * (1.0 - exp(-uDt / tf));
    float sl = prev.b + (target - prev.b) * (1.0 - exp(-uDt / ts));
    frag = vec4(exp(0.5 * f + 0.5 * sl), f, sl, 1.0);   // r: adapted luminance (read by exposure())
}
)";

// Lens flare, in display space over the tonemapped image: glow, starburst, halo and ghosts along the
// line from the Sun through the centre of the screen.
const char* kFlareFS = R"(#version 330 core
in vec2 vUv; out vec4 frag;
uniform vec2 uSun; uniform float uAspect; uniform float uI;
vec3 ghost(vec2 p, vec2 c, float r, vec3 col) {
    vec2 d = p - c; d.x *= uAspect;
    float k = length(d) / r;
    return col * (smoothstep(1.0, 0.7, k) * (0.6 + 0.4 * k * k));   // soft-edged: a glint, not a bright-rimmed disc
}
void main() {
    vec2 p = vUv;
    vec2 d = p - uSun; d.x *= uAspect;
    float r = length(d), ang = atan(d.y, d.x);
    vec3 c = vec3(1.0, 0.95, 0.88) * (0.00012 / (r * r + 0.00006));                   // tight glow: the Sun is a 6-arcminute point from Jupiter
    float burst = pow(abs(cos(ang * 3.0 + 0.3)), 60.0) + 0.5 * pow(abs(cos(ang * 3.0 + 1.35)), 90.0);
    c += vec3(1.0, 0.96, 0.9) * burst * 0.012 / (r * 14.0 + 0.012) * smoothstep(0.25, 0.0, r);   // short starburst
    c += vec3(0.55, 0.75, 1.0) * exp(-pow((r - 0.16) / 0.006, 2.0)) * 0.012;           // faint halo
    vec2 axis = vec2(0.5) - uSun;
    c += ghost(p, uSun + axis * 0.55, 0.030, vec3(0.30, 0.55, 1.0)) * 0.05;
    c += ghost(p, uSun + axis * 0.85, 0.014, vec3(1.0, 0.55, 0.25)) * 0.07;
    c += ghost(p, uSun + axis * 1.25, 0.050, vec3(0.35, 1.0, 0.55)) * 0.025;
    c += ghost(p, uSun + axis * 1.50, 0.020, vec3(0.75, 0.45, 1.0)) * 0.05;
    c += ghost(p, uSun + axis * 1.85, 0.080, vec3(1.0, 0.75, 0.40)) * 0.018;
    frag = vec4(c * uI, 1.0);
}
)";

// Light levels (linear). Sunlight at Jupiter sets the scale; eye adaptation maps the scene to the display.
constexpr float kSunE = 2.6f;
const QVector3D kSunColour(1.0f, 0.96f, 0.90f);
constexpr float kKey = 0.18f;                          // the adapted average maps to this (middle grey)
constexpr float kExpMin = 0.04f, kExpMax = 48.0f;      // eye adaptation limits (bright day ... deep space)
constexpr float kSkyScale = 1.0f;                      // Milky Way radiance (artistic; real space is far darker)
constexpr float kSunAngR = 8.8e-4f;                    // the Sun's angular radius from Jupiter, rad
constexpr float kIoAlbedo = 0.6f, kJupiterAlbedo = 0.52f;
const QVector3D kIoTint(1.0f, 0.86f, 0.58f), kJupiterTint(1.0f, 0.88f, 0.70f);
constexpr GLenum kSamplesPassed = 0x8914;
constexpr int kBloomLevels = 6;   // GL_SAMPLES_PASSED (desktop GL)

// Lambert-sphere phase function: light reflected by a sphere at phase angle a (0 = full).
double phaseLambert(double a) { return (std::sin(a) + (kPi - a) * std::cos(a)) / kPi; }

void compile(QOpenGLShaderProgram& p, const char* vs, const char* fs) {
    if (!p.addShaderFromSourceCode(QOpenGLShader::Vertex, vs) || !p.addShaderFromSourceCode(QOpenGLShader::Fragment, fs))
        qFatal("Shader compile failed: %s", qPrintable(p.log()));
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

// Where a ship's droplet sheets run: each emitter (part cooling/droplet-emitter) to the nearest collector on its side
// (cooling/droplet-collector) with the radiators deployed. Worked out once per model, from its assembly.
const std::vector<Renderer::RadSheet>& Renderer::radSheets(const asset::ShipModel& model) {
    if (radSheetsFor_ == &model) return radSheets_;
    radSheetsFor_ = &model;
    radSheets_.clear();
    std::vector<double> ch = model.defaults();
    if (const int i = model.channelIndex("radiator.extension"); i >= 0) ch[size_t(i)] = model.def->channels[size_t(i)].max;
    std::vector<QMatrix4x4> g;
    model.pose(QMatrix4x4(), ch, g);
    std::vector<QVector3D> emitters, collectors;
    for (const auto& n : model.nodes) {
        if (size_t(n.group) >= g.size()) continue;
        const QVector3D p = (g[size_t(n.group)] * n.inGroup).map(QVector3D());
        if (n.part == "cooling/droplet-emitter") emitters.push_back(p);
        else if (n.part == "cooling/droplet-collector") collectors.push_back(p);
    }
    for (const QVector3D& e : emitters) {
        float best = 1e9f;
        for (const QVector3D& c : collectors)
            if ((c.x() > 0) == (e.x() > 0)) best = std::min(best, std::fabs(c.x() - e.x()));
        if (best < 1e8f && best > 0.1f) radSheets_.push_back({e, best, e.x() > 0 ? 0 : 1});
    }
    return radSheets_;
}

QMatrix4x4 Renderer::shipProjection(float fovDeg, float aspect) {
    QMatrix4x4 p; p.perspective(fovDeg, aspect, 0.05f, 2.0e5f); return p;
}

void Renderer::init(const asset::Library* lib) {
    lib_ = lib;
    initializeOpenGLFunctions();
    gpuName_ = QString::fromLatin1(reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    qInfo("renderer: %s, OpenGL %s", qPrintable(gpuName_), reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    compile(meshProg_, kMeshVS, kMeshFS);
    compile(planetProg_, kMeshVS, kPlanetFS);
    compile(fxProg_, kMeshVS, kFxFS);
    compile(pointProg_, kPointVS, kPointFS);
    compile(lineProg_, kLineVS, kLineFS);
    compile(screenProg_, kMeshVS, kScreenFS);
    compile(beamProg_, kBeamVS, kBeamFS);
    compile(presentProg_, kPresentVS, kPresentFS);
    compile(skyProg_, kPresentVS, kSkyFS);
    compile(depthProg_, kMeshVS, kDepthFS);
    compile(adaptProg_, kPresentVS, kAdaptFS);
    terrain_.init(this, "#version 330 core\n", "#version 330 core\n");
    compile(flareProg_, kPresentVS, kFlareFS);
    compile(bloomDownProg_, kPresentVS, kBloomDownFS);
    compile(bloomUpProg_, kPresentVS, kBloomUpFS);
    presentVao_.create();
    glGenQueries(2, sunQuery_);
    for (auto& f : adaptFbo_) {
        QOpenGLFramebufferObjectFormat af;
        af.setInternalTextureFormat(GL_RGBA32F);   // r: adapted luminance; g, b: fast and slow log followers
        f = std::make_unique<QOpenGLFramebufferObject>(1, 1, af);
    }
    ensureShadowMap();
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples_);

    if (lib_)
        for (const asset::ShipModel* m : lib_->ships()) uploadShip(*m, lib_);
    metis_ = lib_ ? lib_->ship("metis") : nullptr;
    if (!metis_) qCritical("renderer: ship model \"metis\" is missing; ships without their own model will not be drawn");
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
    dynVao_.create();
    dynVbo_.create();
    dynVbo_.setUsagePattern(QOpenGLBuffer::StreamDraw);
}

GLuint Renderer::texture(const QString& path) {
    auto it = textures_.find(path);
    if (it != textures_.end()) return it->second;
    QImage img(path);
    GLuint id = 0;
    if (img.isNull()) {
        qWarning("renderer: cannot load texture %s", qPrintable(path));
    } else {
        const QImage im = img.convertToFormat(QImage::Format_RGBA8888);
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, im.width(), im.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    textures_[path] = id;
    return id;
}

void Renderer::addForeignShip(const ShipSpec* spec, const asset::Library* lib, const asset::ShipModel* model) {
    if (spec && lib && model) foreignPending_.push_back({spec, lib, model});
}

void Renderer::uploadShip(const asset::ShipModel& m, const asset::Library* lib) {
    GpuShip g;
    g.model = &m;
    g.lib = lib;
    for (const auto& grp : m.groups) {
        std::vector<GPart> parts;
        for (const asset::Piece& pc : grp.pieces) {
            if (pc.mesh.empty()) continue;
            GPart gp;
            gp.mesh = std::make_unique<GpuMesh>();
            gp.mesh->upload(this, pc.mesh);
            gp.mat = pc.material;
            gp.vis = pc.vis;
            parts.push_back(std::move(gp));
        }
        g.groups.push_back(std::move(parts));
    }
    ships_[&m] = std::move(g);
}

void Renderer::drawShip(const asset::ShipModel& model, const QMatrix4x4& root, const std::vector<double>& channels, int skin,
                        bool cockpit, std::vector<DisplayDraw>* displays, bool shadowPass, bool pilot) {
    auto it = ships_.find(&model);
    if (it == ships_.end() || !it->second.lib) return;
    const GpuShip& g = it->second;
    const auto& mats = g.lib->materials();
    const std::vector<int>* remap = skin > 0 && size_t(skin) < model.skins.size() ? &model.skins[size_t(skin)].remap : nullptr;
    model.pose(root, channels, poses_);
    // From outside, the cockpit's inside is drawn too when the ship is close enough to see through its glass: the
    // canopy is transparent, and an empty pod reads as a hole. Past that it can't be made out, so it's skipped
    const float dist = root.column(3).toVector3D().length();
    const bool seeInside = !shadowPass && !cockpit && dist < 120.f;
    for (size_t gi = 0; gi < g.groups.size(); ++gi) {
        const QMatrix4x4& M = poses_[gi];
        QOpenGLShaderProgram& prog = shadowPass ? depthProg_ : meshProg_;
        prog.setUniformValue("uModel", M);
        prog.setUniformValue("uNormalMat", M.normalMatrix());
        for (const GPart& p : g.groups[gi]) {
            // The pilot's arms only from the seat; the whole pilot only where asked for, never with the arms
            if (p.vis == asset::Vis::FirstPerson && !cockpit) continue;
            if (p.vis == asset::Vis::Pilot && (cockpit || !pilot)) continue;
            if (shadowPass) {   // everything casts shadows except glass (sunlight comes in through it) and screens
                const asset::Material& sm = mats[size_t(p.mat)];
                if (sm.display >= 0 || sm.glass()) continue;
                p.mesh->draw(this);
                continue;
            }
            if (p.vis == asset::Vis::Interior && !cockpit && !seeInside) continue;
            if (p.vis == asset::Vis::Exterior && cockpit) continue;
            const int mi = remap && size_t(p.mat) < remap->size() ? (*remap)[size_t(p.mat)] : p.mat;
            const asset::Material& m = mats[size_t(mi)];
            if (m.glass()) {   // drawn last, blended
                glass_.push_back({M, p.mesh.get(), mi, g.lib, dist});
                continue;
            }
            if (m.display >= 0) {   // cockpit screens: drawn afterwards with their live textures
                if (displays) displays->push_back({M, p.mesh.get(), m.display});
                const bool glass = m.display < kMaxScreens && screens_[m.display].transparent;
                if (glass) continue;   // an opaque screen's material is drawn too: the image is laid over it (seen from
                                       // outside, through the canopy, it is just that dark material)
            }
            meshProg_.setUniformValue("uColor", m.color);
            meshProg_.setUniformValue("uMetal", m.metal);
            meshProg_.setUniformValue("uRough", m.rough);
            meshProg_.setUniformValue("uEmissive", m.emissive);
            const GLuint tex = m.texture.isEmpty() ? 0 : texture(m.texture);
            meshProg_.setUniformValue("uUseTex", tex ? 1 : 0);
            if (tex) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex); }
            p.mesh->draw(this);
        }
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
        auto* ctx = QOpenGLContext::currentContext();
        if (ctx && (ctx->hasExtension("GL_EXT_texture_filter_anisotropic") || ctx->hasExtension("GL_ARB_texture_filter_anisotropic")))
            glTexParameterf(GL_TEXTURE_2D, 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY */, 8.0f);
        return id;
    };
    // Photographic maps (assets/textures, NASA/USGS public domain); procedural fallbacks if they are missing.
    GLint maxSize = 4096;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    auto load = [&](const char* path) {
        QImage img(path);
        if (img.isNull()) { qWarning("renderer: %s not found, using a procedural stand-in", path); return img; }
        if (img.width() > maxSize) img = img.scaled(maxSize, maxSize / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        return img;
    };
    {
        const QImage j = load(":/assets/textures/jupiter.jpg");
        texJupiter_ = upload(j.isNull() ? tex::jupiter() : j);
        jupiterLinear_ = false;
        const QImage io = load(":/assets/textures/io.jpg");
        texIo_ = upload(io.isNull() ? tex::io() : io);
        ioLinear_ = !io.isNull();   // the USGS mosaic stores linear reflectance
        const char* moons[3] = {":/assets/textures/europa.jpg", ":/assets/textures/ganymede.jpg", ":/assets/textures/callisto.jpg"};
        for (int i = 0; i < 3; ++i) {
            const QImage m = load(moons[i]);
            texMoon_[i] = upload(m.isNull() ? tex::io() : m.convertToFormat(QImage::Format_RGB888));
        }
        const QImage sky = load(":/assets/textures/milkyway.jpg");
        if (!sky.isNull()) texSky_ = upload(sky);
    }
    const unsigned char off[4] = {4, 7, 10, 255};
    glGenTextures(1, &screenOff_);
    glBindTexture(GL_TEXTURE_2D, screenOff_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, off);
}

void Renderer::powerOffScreen(int display) {
    if (display >= 0 && display < kMaxScreens) screens_[display].powered = false;
}

void Renderer::setScreen(int display, const QImage& img, bool transparent, float opacity, float brightness) {
    if (display < 0 || display >= kMaxScreens || img.isNull()) return;
    ScreenTex& s = screens_[display];
    const QImage im = img.convertToFormat(QImage::Format_RGBA8888);
    s.transparent = transparent;
    s.powered = true;
    s.opacity = std::clamp(opacity, 0.0f, 1.0f);
    s.brightness = std::max(0.0f, brightness);
    if (!s.tex) {
        glGenTextures(1, &s.tex);
        glBindTexture(GL_TEXTURE_2D, s.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, s.tex);
    if (s.w != im.width() || s.h != im.height()) {
        s.w = im.width(); s.h = im.height();
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, s.w, s.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, s.w, s.h, GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
    }
}

double Renderer::sunVisibility(const World& w, const Vec3& p) const {
    // The Sun's disc against Io's and Jupiter's discs seen from p, with a soft edge (the Sun is 0.05 deg in radius).
    double vis = 1;
    auto occlude = [&](const Vec3& centre, double radius) {
        const Vec3 d = centre - p;
        const double dist = norm(d);
        if (dist <= radius) { vis = 0; return; }
        const double body = std::asin(radius / dist);
        const double sep = std::acos(std::clamp(dot(normalized(d), w.sunDir), -1.0, 1.0));
        const double t = std::clamp((sep - (body - kSunAngR)) / (2 * kSunAngR), 0.0, 1.0);
        vis *= t * t * (3 - 2 * t);
    };
    for (int b = 0; b < kBodyCount; ++b) occlude(w.bodyPos(b), kBodyInfo[b].radius);
    return vis;
}

Renderer::Lighting Renderer::lightingAt(const World& w, const Vec3& p) const {
    Lighting L;
    L.sunE = kSunColour * kSunE * float(sunVisibility(w, p));
    // The nearest moon's day side below: a big Lambert sphere (Io fills ~60 deg of sky at 300 km).
    // Dark when that moon is eclipsed.
    int moon = kIo;
    double best = -1;
    for (int b : {kIo, kEuropa, kGanymede, kCallisto}) {
        const double sr = kBodyInfo[b].radius / std::max(norm(p - w.bodyPos(b)), kBodyInfo[b].radius + 1.0);
        if (sr * sr * kBodyInfo[b].albedo > best) { best = sr * sr * kBodyInfo[b].albedo; moon = b; }
    }
    const Vec3 mp = w.bodyPos(moon), off = p - mp;
    const double h = std::max(norm(off), kBodyInfo[moon].radius + 1.0);
    L.up = qv(off / h);
    const double sinRho = kBodyInfo[moon].radius / h;
    const double aM = std::acos(std::clamp(dot(off / h, w.sunDir), -1.0, 1.0));    // phase angle at the moon
    const double lit = sunVisibility(w, mp + w.sunDir * (kBodyInfo[moon].radius * 1.01));   // its sunward face eclipsed?
    const QVector3D tint = moon == kIo ? kIoTint : QVector3D(0.95f, 0.92f, 0.88f);
    L.ioE = tint * float(kSunE * kBodyInfo[moon].albedo * sinRho * sinRho * phaseLambert(aM) * lit);
    // Jupiter-shine
    const Vec3 dj = w.jupiterPos() - p;
    const double dist = norm(dj), sinJ = env::kRJupiter / dist;
    const double aJ = std::acos(std::clamp(dot(-dj / dist, w.sunDir), -1.0, 1.0));
    L.jupDir = qv(dj / dist);
    L.jupE = kJupiterTint * float(kSunE * kJupiterAlbedo * sinJ * sinJ * phaseLambert(aJ));
    return L;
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

void Renderer::ensureTargets(int w, int h, int samples) {
    if (resolveFbo_ && resolveFbo_->width() == w && resolveFbo_->height() == h && samples == targetSamples_) return;
    sceneFbo_.reset();
    resolveFbo_.reset();
    targetSamples_ = samples;
    QOpenGLFramebufferObjectFormat rf;
    rf.setInternalTextureFormat(GL_RGBA16F);
    rf.setMipmap(true);   // the mip chain feeds glare and eye adaptation
    rf.setAttachment(samples > 0 ? QOpenGLFramebufferObject::NoAttachment : QOpenGLFramebufferObject::CombinedDepthStencil);
    resolveFbo_ = std::make_unique<QOpenGLFramebufferObject>(w, h, rf);
    glBindTexture(GL_TEXTURE_2D, resolveFbo_->texture());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    bloom_.clear();
    for (int i = 0, bw = w / 2, bh = h / 2; i < kBloomLevels && bw >= 4 && bh >= 4; ++i, bw /= 2, bh /= 2) {
        QOpenGLFramebufferObjectFormat bf;
        bf.setInternalTextureFormat(GL_RGBA16F);
        bloom_.push_back(std::make_unique<QOpenGLFramebufferObject>(bw, bh, bf));
        glBindTexture(GL_TEXTURE_2D, bloom_.back()->texture());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    if (samples > 0) {
        QOpenGLFramebufferObjectFormat sf;
        sf.setInternalTextureFormat(GL_RGBA16F);
        sf.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        sf.setSamples(samples);
        sceneFbo_ = std::make_unique<QOpenGLFramebufferObject>(w, h, sf);
    }
}

void Renderer::setQuality(const RenderQuality& q) {
    quality_ = q;
    flareOn_ = q.flare;
    terrainDetail_ = std::clamp(q.terrainDetail, 0, 3);
    static const double lodK[4] = {0, 2.0, 3.0, 4.5};
    static const int maxLevel[4] = {0, 12, 14, 16};
    terrain_.setDetail(lodK[terrainDetail_], maxLevel[terrainDetail_]);
    const int size = q.shadowSize <= 0 ? 0 : std::clamp(q.shadowSize, 512, 8192);
    if (size != shadowSize_) {
        if (shadowFbo_) { glDeleteFramebuffers(1, &shadowFbo_); shadowFbo_ = 0; }
        if (shadowTex_) { glDeleteTextures(1, &shadowTex_); shadowTex_ = 0; }
        shadowSize_ = size;
        if (shadowSize_ > 0) ensureShadowMap();
    }
}

void Renderer::ensureShadowMap() {
    if (shadowFbo_ || shadowSize_ <= 0) return;
    glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize_, shadowSize_, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &shadowFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
    const GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) qWarning("renderer: shadow map framebuffer incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

QSize Renderer::renderSize(int winW, int winH, int renderHeight) {
    if (renderHeight <= 0 || renderHeight >= winH || winH <= 0) return {winW, winH};
    return {std::max(1, int(std::lround(double(winW) * renderHeight / winH))), renderHeight};
}

void Renderer::render(const RenderInput& in, int winW, int winH, GLuint target, int renderHeight, int samples) {
    for (const Foreign& f : foreignPending_) {   // community hulls that arrived since the last frame
        if (!ships_.count(f.model)) uploadShip(*f.model, f.lib);
        foreign_[f.spec] = f.model;
    }
    foreignPending_.clear();
    const QSize rs = renderSize(winW, winH, renderHeight);
    samples = std::clamp(samples, 0, std::max(0, int(maxSamples_)));
    ensureTargets(rs.width(), rs.height(), samples);
    nativeH_ = winH;
    QOpenGLFramebufferObject* scene = sceneFbo_ ? sceneFbo_.get() : resolveFbo_.get();
    // Exposure for the shaders that divide it out (overlays), from last frame's adapted luminance (unit 3).
    auto bindAdapt = [this] {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, adaptFbo_[adaptIdx_]->texture());
        glActiveTexture(GL_TEXTURE0);
    };
    bindAdapt();
    for (QOpenGLShaderProgram* p : {&screenProg_, &beamProg_, &pointProg_, &lineProg_, &presentProg_}) {
        p->bind();
        p->setUniformValue("uAdapt", 3);
        p->setUniformValue("uKey", kKey);
        p->setUniformValue("uExpRange", QVector2D(kExpMin, kExpMax));
    }
    pointProg_.bind();
    pointProg_.setUniformValue("uPxScale", float(rs.height()) / float(std::max(1, winH)));
    renderScene(in, rs.width(), rs.height(), scene);
    if (sceneFbo_) QOpenGLFramebufferObject::blitFramebuffer(resolveFbo_.get(), sceneFbo_.get(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, resolveFbo_->texture());
    glGenerateMipmap(GL_TEXTURE_2D);
    const int levels = int(std::floor(std::log2(double(std::max(rs.width(), rs.height())))));
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
    presentVao_.bind();
    if (!in.lockExposure || adaptInit_) {   // Eye adaptation (GPU only: no read-back stall)
        adaptFbo_[1 - adaptIdx_]->bind();
        glViewport(0, 0, 1, 1);
        adaptProg_.bind();
        adaptProg_.setUniformValue("uScene", 0);
        adaptProg_.setUniformValue("uPrev", 1);
        adaptProg_.setUniformValue("uLod", float(levels));
        adaptProg_.setUniformValue("uDt", std::clamp(in.dt, 0.0f, 0.25f));
        adaptProg_.setUniformValue("uInit", adaptInit_ ? 1 : 0);
        adaptProg_.setUniformValue("uLRange", QVector2D(kKey / kExpMax, kKey / kExpMin));
        {   // the metered cone: 25 deg either side of the view axis, which every field of view (50 deg up) contains
            const float tanY = std::tan(in.cam.fovDeg * 0.5f * float(kDeg)), tanM = std::tan(25.0f * float(kDeg));
            adaptProg_.setUniformValue("uMeter", QVector2D(0.5f * std::min(1.0f, tanM / (tanY * in.cam.aspect)), 0.5f * std::min(1.0f, tanM / tanY)));
        }
        // off: a fixed exposure. The hangar always has one: its lights are fixed, so the exposure is too
        adaptProg_.setUniformValue("uFixedL", quality_.adaptation && !in.hangar ? 0.0f : kKey / 1.6f);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, adaptFbo_[adaptIdx_]->texture());
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, resolveFbo_->texture());
        glDrawArrays(GL_TRIANGLES, 0, 3);
        adaptIdx_ = 1 - adaptIdx_;
        adaptInit_ = false;
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
    }
    const bool bloom = quality_.glare && !bloom_.empty();
    if (bloom) {   // Glare chain: downsample, then upsample adding into each larger level
        glActiveTexture(GL_TEXTURE0);
        bloomDownProg_.bind();
        bloomDownProg_.setUniformValue("uSrc", 0);
        GLuint src = resolveFbo_->texture();
        QSize srcSize = rs;
        for (size_t i = 0; i < bloom_.size(); ++i) {
            bloom_[i]->bind();
            glViewport(0, 0, bloom_[i]->width(), bloom_[i]->height());
            bloomDownProg_.setUniformValue("uTexel", QVector2D(1.0f / srcSize.width(), 1.0f / srcSize.height()));
            bloomDownProg_.setUniformValue("uKaris", i == 0 ? 1 : 0);
            glBindTexture(GL_TEXTURE_2D, src);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            src = bloom_[i]->texture();
            srcSize = bloom_[i]->size();
        }
        bloomUpProg_.bind();
        bloomUpProg_.setUniformValue("uSrc", 0);
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
        for (size_t i = bloom_.size() - 1; i > 0; --i) {
            bloom_[i - 1]->bind();
            glViewport(0, 0, bloom_[i - 1]->width(), bloom_[i - 1]->height());
            bloomUpProg_.setUniformValue("uTexel", QVector2D(1.0f / bloom_[i]->width(), 1.0f / bloom_[i]->height()));
            glBindTexture(GL_TEXTURE_2D, bloom_[i]->texture());
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_BLEND);
    }
    // Present: exposure, glare and tone mapping onto the window.
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, winW, winH);
    glDepthMask(GL_TRUE);
    bindAdapt();
    presentProg_.bind();
    presentProg_.setUniformValue("uTex", 0);
    presentProg_.setUniformValue("uBloom", 1);
    presentProg_.setUniformValue("uLevels", bloom ? int(bloom_.size()) : 0);
    presentProg_.setUniformValue("uFade", std::clamp(in.fade, 0.0f, 1.0f));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloom ? bloom_.front()->texture() : 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, resolveFbo_->texture());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (sunFlare_ > 0.002f) {   // lens flare over the finished image
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
        flareProg_.bind();
        flareProg_.setUniformValue("uSun", QVector2D(sunNdc_.x() * 0.5f + 0.5f, sunNdc_.y() * 0.5f + 0.5f));
        flareProg_.setUniformValue("uAspect", float(winW) / float(std::max(1, winH)));
        flareProg_.setUniformValue("uI", sunFlare_ * std::clamp(in.fade, 0.0f, 1.0f));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_BLEND);
    }
    presentVao_.release();
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0);
}

void Renderer::renderScene(const RenderInput& in, int fbW, int fbH, QOpenGLFramebufferObject* target) {
    const World& w = *in.world;
    const Ship& s = w.ship;
    const Vec3 cam = in.cam.pos;
    const QMatrix4x4 viewRot = viewRotation(in.cam.q);
    QMatrix4x4 proj = shipProjection(in.cam.fovDeg, in.cam.aspect);
    if (in.cam.orthoHalf > 0) {   // orthographic: depth reaches well behind the camera, so moving it along the view changes nothing
        const float h = in.cam.orthoHalf;
        proj.setToIdentity();
        proj.ortho(-h * in.cam.aspect, h * in.cam.aspect, -h, h, -1000.0f, 1000.0f);
    }
    const QMatrix4x4 vp = proj * viewRot;
    viewProj_ = vp;

    // Every ship in view: ours, other players', and the practice drone, each drawn as its own hull (its ShipModel, with
    // effects at its spec's drives and RCS nozzles).
    struct ShipInst {
        const asset::ShipModel* model = nullptr;
        const ShipSpec* spec = nullptr;
        QMatrix4x4 bodyM;
        Quat rel;   // cockpit (or turret) attitude relative to the hull
        float radExt = 1, throttle = 0, exhaustVel = 50e3f, radLoad = 0.45f, boom = 0;
        bool boomOn = false;
        BoomPose boomCh{};
        float boomCarriage = 1;
        bool burning = false, cockpit = false, pilot = false;
        std::vector<float> rcs;
        Vec3 stick;   // the flight computer's commanded turn, pilot's frame, -1..1 (x pitch, y yaw, z roll)
    };
    auto modelFor = [this](const ShipSpec* sp) {
        if (sp && sp->foreign) { auto f = foreign_.find(sp); if (f != foreign_.end()) return f->second; }
        const asset::ShipModel* m = lib_ && sp && !sp->foreign ? lib_->ship(QString::fromStdString(sp->id)) : nullptr;
        return m ? m : metis_;
    };
    // The hull's moving parts from the ship state: the gimbal (Euler angles), or the turret (yaw, and pitch positive nose-down)
    auto channelsFor = [](const ShipInst& m) {
        std::vector<double> ch = m.model->defaults();
        auto set = [&](const char* name, double v) { const int i = m.model->channelIndex(name); if (i >= 0) ch[size_t(i)] = v; };
        if (m.spec && m.spec->control == ControlStyle::Turret) {
            const Vec3 d = m.rel.rotate({0, 0, 1});
            set("turret.yaw", std::atan2(d.x, d.z) / kDeg);
            set("turret.pitch", -std::atan2(d.y, std::hypot(d.x, d.z)) / kDeg);
        } else {
            const Vec3 g = eulerXYZ(m.rel);
            set("gimbal.pitch", g.x / kDeg); set("gimbal.yaw", g.y / kDeg); set("gimbal.roll", g.z / kDeg);
        }
        set("radiator.extension", m.radExt);
        if (m.spec && m.spec->boom.present()) {   // the resupply boom: a pilot's as it is, a tanker's by how far it's out
            const BoomPose b = m.boomOn ? m.boomCh : boomBlend(m.spec->boom, m.boom);
            for (int k = 0; k < kBoomChannels; ++k) set(boomChannelName(k), b[size_t(k)]);
            set(kCarriageChannel, m.boomOn ? m.boomCarriage : 1.0);
        }
        // The stick and throttle in the cockpit show what the flight computer commands, on autopilot too
        set("control.pitch", m.stick.x); set("control.yaw", m.stick.y); set("control.roll", m.stick.z);
        set("control.throttle", m.throttle);
        return ch;
    };
    std::vector<ShipInst> ships;
    if (w.self.alive && !in.hangar) {
        ShipInst m;
        m.spec = s.spec;
        m.model = modelFor(s.spec);
        m.bodyM = pose(s.bodyOrigin() - cam, s.q);
        m.rel = s.q.conj() * s.qPod;
        m.radExt = float(s.radExt);
        m.burning = s.tel.burning;
        m.throttle = float(s.tel.throttle);
        m.exhaustVel = float(s.exhaustVel);
        for (double lv : s.tel.rcsLevel) m.rcs.push_back(float(lv));
        m.cockpit = in.cockpit;
        m.pilot = !in.cockpit;   // our own pilot, seen from outside
        m.stick = s.tel.stick;
        if (in.holdControls) {
            m.stick = {in.heldControls.x(), in.heldControls.z(), in.heldControls.y()};   // x pitch, y yaw, z roll
            m.throttle = in.heldControls.w();
        }
        m.radLoad = float(std::min(1.0, (s.heat > 0 ? s.tel.reject : s.tel.waste) / std::max(1.0, s.tel.reject)));
        m.boomOn = s.spec && s.spec->boom.present();
        m.boomCh = w.boom.ch;
        m.boomCarriage = m.boomOn && boomCarriageOut(s.spec->boom, w.boom.carriage) ? 1.0f : float(w.boom.carriage);
        if (m.model) ships.push_back(m);
    }
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive || in.hangar) continue;
        ShipInst m;
        m.spec = r.spec;
        m.model = modelFor(r.spec);
        m.bodyM = pose(r.pos - cam, r.q);
        m.rel = r.q.conj() * r.qPod;
        m.radExt = r.vis.radExt;
        m.burning = r.vis.burning;
        m.throttle = r.vis.throttle;
        m.exhaustVel = r.vis.exhaustVel;
        m.boom = r.vis.boom;
        m.boomOn = r.vis.boomOn;
        for (int k = 0; k < kBoomChannels; ++k) m.boomCh[size_t(k)] = r.vis.boomCh[size_t(k)];
        m.boomCarriage = r.vis.boomCarriage;
        for (auto lv : r.vis.rcs) m.rcs.push_back(lv / 255.0f);
        if (m.model) ships.push_back(m);
    }


    // ---------------- Lighting at the focus: our ship, the showcase ship, or the camera ----------------
    Vec3 focusW = cam;
    float shadowHalf = 16;
    if (in.hangar && !in.showcase.empty() && in.showcase.front().model) {
        focusW = in.showcase.front().pos;
        shadowHalf = std::max(16.0f, in.showcase.front().model->radius * 1.15f);
    } else if (w.self.alive) {
        focusW = s.bodyOrigin();
    }
    const QVector3D focusRel = qv(focusW - cam);
    Lighting L = lightingAt(w, focusW);
    // The hangar has its own lights, fixed to the showcase ship, so every ship is shown the same way wherever the Sun is:
    // a warm key from above, left and ahead (it casts the shadows), a cool fill from the right, a bounce from the floor
    // and a rim light from behind and above
    QVector3D keyDir = qv(w.sunDir), rimPos, rimCol;
    const bool studio = in.hangar && !in.showcase.empty() && in.showcase.front().model;
    if (studio) {
        const ShipDraw& sd = in.showcase.front();
        auto toWorld = [&](QVector3D v) { const Vec3 r = sd.q.rotate(Vec3{v.x(), v.y(), v.z()}); return QVector3D(float(r.x), float(r.y), float(r.z)); };
        const float R = sd.model->radius;
        keyDir = toWorld(QVector3D(0.55f, 0.75f, 0.6f).normalized());
        L.sunE = QVector3D(1.0f, 0.95f, 0.88f) * 2.4f;
        L.jupDir = toWorld(QVector3D(-0.8f, 0.1f, 0.35f).normalized());
        L.jupE = QVector3D(0.75f, 0.85f, 1.0f) * 0.45f;
        L.up = toWorld(QVector3D(0, 1, 0));
        L.ioE = QVector3D(0.16f, 0.15f, 0.14f);
        rimPos = focusRel + toWorld(QVector3D(0, 0.9f * R, -1.6f * R));
        const float d2 = QVector3D::dotProduct(rimPos - focusRel, rimPos - focusRel);
        rimCol = QVector3D(0.85f, 0.92f, 1.0f) * 1.1f * (1.0f + d2 * 0.02f);   // undo the point light's falloff at the ship
    }

    // ---------------- Shadow map: the Sun's view of ships near the focus ----------------
    shadowOn_ = L.sunE.length() > 1e-4f && metis_ && shadowFbo_;
    if (shadowOn_) {
        const QVector3D S = keyDir;
        QMatrix4x4 view, proj;
        view.lookAt(focusRel + S * 200.0f, focusRel, std::fabs(S.y()) < 0.9f ? QVector3D(0, 1, 0) : QVector3D(1, 0, 0));
        proj.ortho(-shadowHalf, shadowHalf, -shadowHalf, shadowHalf, 100.0f, 300.0f);
        lightVP_ = proj * view;
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
        glViewport(0, 0, shadowSize_, shadowSize_);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.5f, 3.0f);
        depthProg_.bind();
        depthProg_.setUniformValue("uViewProj", lightVP_);
        for (const ShipInst& m : ships) {
            if ((m.bodyM.column(3).toVector3D() - focusRel).length() > shadowHalf * 2) continue;
            drawShip(*m.model, m.bodyM, channelsFor(m), 0, m.cockpit, nullptr, true, m.pilot);
        }
        for (const ShipDraw& sd : in.showcase)
            if (sd.model) drawShip(*sd.model, pose(sd.pos - cam, sd.q), sd.channels, sd.skin, false, nullptr, true, sd.pilot);
        glDisable(GL_POLYGON_OFFSET_FILL);
    }

    target->bind();
    glViewport(0, 0, fbW, fbH);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    if (in.plainBackground) glClearColor(0.20f, 0.193f, 0.182f, 1.0f);   // linear: a dull off-white once exposed (about 182 of 255 on screen)
    else glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_PROGRAM_POINT_SIZE);

    int terrainBody = -1;
    TerrainLook terrainLook;
    TerrainLighting terrainLight;
    // ---------------- Background: sky and Sun, then the planet and moons (kilometres) ----------------
    const float tanY = std::tan(in.cam.fovDeg * 0.5f * float(kDeg));
    if (!in.plainBackground) {   // (an orthographic view keeps the sky in perspective: it's a backdrop at infinity)
        glDisable(GL_DEPTH_TEST);
        skyProg_.bind();
        QMatrix3x3 v2w;
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) v2w(r, c) = viewRot(c, r);
        skyProg_.setUniformValue("uViewToWorld", v2w);
        skyProg_.setUniformValue("uTanHalf", QVector2D(tanY * in.cam.aspect, tanY));
        const float so = float(std::sin(ephem::kObliquity)), co = float(std::cos(ephem::kObliquity));
        const float w2q[9] = {1, 0, 0, 0, -so, -co, 0, co, -so};   // world -> ecliptic -> celestial (J2000)
        skyProg_.setUniformValue("uWorldToEq", QMatrix3x3(w2q));
        skyProg_.setUniformValue("uSky", 0);
        skyProg_.setUniformValue("uSkyScale", texSky_ ? kSkyScale : 0.0f);
        // The Sun's disc is smaller than a pixel: spread it over about one pixel, conserving its light.
        const float pix = 2.0f * tanY / float(std::max(1, fbH));
        const float rEff = std::max(kSunAngR, 0.9f * pix);
        const float sunL = std::min(2.0e4f, float(kSunE / (kPi * kSunAngR * kSunAngR)) * (kSunAngR / rEff) * (kSunAngR / rEff));
        skyProg_.setUniformValue("uSunDir", qv(w.sunDir));
        skyProg_.setUniformValue("uSunCos", std::cos(rEff));
        skyProg_.setUniformValue("uSunL", kSunColour * sunL);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texSky_);
        presentVao_.bind();
        glDrawArrays(GL_TRIANGLES, 0, 3);
        presentVao_.release();

        // Jupiter and the four moons, farthest first, each with its own depth range (Callisto can be
        // 2.3 million km away while Io's surface is a few hundred km below us).
        planetProg_.bind();
        planetProg_.setUniformValue("uSunDir", qv(w.sunDir));
        planetProg_.setUniformValue("uSunE", kSunColour * kSunE);
        planetProg_.setUniformValue("uTex", 0);
        std::array<Vec3, kBodyCount> rel;   // camera-relative, km
        for (int b = 0; b < kBodyCount; ++b) rel[size_t(b)] = (w.bodyPos(b) - cam) / 1000.0;
        std::array<int, kBodyCount> order{kJupiter, kIo, kEuropa, kGanymede, kCallisto};
        std::sort(order.begin(), order.end(), [&](int a, int b) { return norm(rel[size_t(a)]) > norm(rel[size_t(b)]); });
        const Vec3 jw = w.jupiterPos();
        // Procedural terrain for the nearest moon within a few radii of the camera (drawn below)
        terrainBody = -1;
        for (int b : {kIo, kEuropa, kGanymede, kCallisto})
            if (terrainDetail_ > 0 && norm(rel[size_t(b)]) * 1000 < 5 * kBodyInfo[b].radius &&
                (terrainBody < 0 || norm(rel[size_t(b)]) < norm(rel[size_t(terrainBody)])))
                terrainBody = b;
        for (int b : order) {
            const BodyInfo& info = kBodyInfo[b];
            const Vec3 r = rel[size_t(b)];
            const double dist = norm(r), R = info.radius / 1000;
            if (dist - R > 4.0e6) continue;   // too far to matter
            const bool byTerrain = b == terrainBody && terrain_.covered(b);   // the terrain pass draws this one
            QMatrix4x4 proj;
            // Near plane on view depth, not distance: off to the side of the view the near face sits at a
            // smaller depth than its distance (cos of up to ~50 deg at the corners), and a near plane at
            // dist - R clipped it away, leaving the inside of the far hemisphere. A quarter of that is safe;
            // each body has its own depth range, so precision doesn't suffer.
            proj.perspective(in.cam.fovDeg, in.cam.aspect, float(std::max(0.5, (dist - R * 1.2) * 0.25)), float(dist + R * 1.2));
            planetProg_.setUniformValue("uViewProj", proj * viewRot);
            // Shadows from every other body that could pass between this one and the Sun
            QVector3D occP[4]; GLfloat occR[4]; int n = 0;
            for (int o = 0; o < kBodyCount && n < 4; ++o)
                if (o != b) { occP[n] = qv(rel[size_t(o)]); occR[n] = GLfloat(kBodyInfo[o].radius / 1000); ++n; }
            planetProg_.setUniformValueArray("uOccPos", occP, n);
            planetProg_.setUniformValueArray("uOccR", occR, n, 1);
            planetProg_.setUniformValue("uOccN", n);
            GLuint tex = texIo_;
            float albedoScale = 1, minnaert = 0.8f;
            bool srgb = false;
            QVector3D tint(1, 1, 1), haze, shine;
            if (b == kJupiter) { tex = texJupiter_; srgb = !jupiterLinear_; albedoScale = 0.85f; minnaert = 0.95f; haze = QVector3D(0.05f, 0.07f, 0.11f); }
            else if (b == kIo) { srgb = !ioLinear_; albedoScale = ioLinear_ ? 1.2f : 1.0f; }   // USGS mosaic: DN x 0.0047 = reflectance
            else {
                tex = texMoon_[b - kEuropa];
                albedoScale = float(info.albedo / 0.5);   // maps are normalised to a mean of 0.5
                tint = b == kEuropa ? QVector3D(1.0f, 0.97f, 0.93f) : b == kGanymede ? QVector3D(0.96f, 0.92f, 0.86f) : QVector3D(0.86f, 0.80f, 0.74f);
                minnaert = b == kEuropa ? 0.7f : 0.85f;
            }
            if (b != kJupiter) {   // Jupiter-shine on the moon's night side
                const Vec3 dj = jw - w.bodyPos(b);
                const double aJ = std::acos(std::clamp(dot(-dj / norm(dj), w.sunDir), -1.0, 1.0));
                const double sJ = env::kRJupiter / norm(dj);
                shine = kJupiterTint * float(kSunE * kJupiterAlbedo * sJ * sJ * phaseLambert(aJ));
            }
            if (b == terrainBody) {
                terrainLook = {tex, srgb, albedoScale, tint, minnaert};
                terrainLight.sunDir = qv(w.sunDir);
                terrainLight.sunE = kSunColour * kSunE;
                terrainLight.shinePos = qv(rel[kJupiter] * 1000.0);
                terrainLight.shineE = shine;
                terrainLight.occN = n;
                for (int i = 0; i < n; ++i) { terrainLight.occPos[i] = occP[i] * 1000.0f; terrainLight.occR[i] = occR[i] * 1000.0f; }
            }
            if (byTerrain) continue;
            planetProg_.setUniformValue("uSrgb", srgb ? 1 : 0);
            planetProg_.setUniformValue("uAlbedoScale", albedoScale);
            planetProg_.setUniformValue("uTint", tint);
            planetProg_.setUniformValue("uMinnaert", minnaert);
            planetProg_.setUniformValue("uShinePos", qv(rel[kJupiter]));
            planetProg_.setUniformValue("uShineE", shine);
            planetProg_.setUniformValue("uHaze", haze);
            QMatrix4x4 m = T(r);
            m.rotate(float(w.bodyRotation(b) / kDeg), 0, 1, 0);
            m.scale(float(R), float(info.polarRadius / 1000), float(R));
            planetProg_.setUniformValue("uModel", m);
            planetProg_.setUniformValue("uNormalMat", m.normalMatrix());
            glBindTexture(GL_TEXTURE_2D, tex);
            glClear(GL_DEPTH_BUFFER_BIT);
            glEnable(GL_DEPTH_TEST);
            planet_.draw(this);
        }
    }

    // ---------------- Terrain of the nearest moon (metres, camera-relative, logarithmic depth) ----------------
    terrainDrawn_ = 0;
    if (terrainBody >= 0) {
        QMatrix4x4 proj;
        proj.perspective(in.cam.fovDeg, in.cam.aspect, 0.5f, 2.0e7f);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        terrainDrawn_ = terrain_.draw(w, terrainBody, cam, proj * viewRot, float(1.0 / std::log2(2.0e7 + 1.0)), terrainLook, terrainLight);
    }

    // ---------------- Ship pass (metres, camera-relative) ----------------
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    if (terrainDrawn_ > 0 && w.heightAboveGround(cam) < 100e3) {   // ground depth, so ships behind a ridge are hidden
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        terrain_.redraw(w, vp, 0.0f);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    auto plumeColour = [](float ve) {
        const float vf = std::clamp((ve - 50e3f) / 250e3f, 0.0f, 1.0f);
        return QVector3D(1.0f, 0.68f, 0.42f) * (1 - vf) + QVector3D(0.55f, 0.62f, 1.0f) * vf;
    };
    meshProg_.bind();
    meshProg_.setUniformValue("uViewProj", vp);
    meshProg_.setUniformValue("uAlbedo", 0);
    meshProg_.setUniformValue("uShadow", 2);
    meshProg_.setUniformValue("uUseShadow", shadowOn_ ? 1 : 0);
    meshProg_.setUniformValue("uLightVP", lightVP_);
    meshProg_.setUniformValue("uShadowTexel", 1.0f / shadowSize_);
    meshProg_.setUniformValue("uSunDir", keyDir);
    meshProg_.setUniformValue("uSunE", L.sunE);
    meshProg_.setUniformValue("uJupDir", L.jupDir);
    meshProg_.setUniformValue("uJupE", L.jupE);
    meshProg_.setUniformValue("uUp", L.up);
    meshProg_.setUniformValue("uIoE", L.ioE);
    meshProg_.setUniformValue("uFillE", QVector3D(0.022f, 0.024f, 0.028f));   // light bounced off our own hull and nearby structure
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glActiveTexture(GL_TEXTURE0);
    {   // Plume light from our own drives (the closest bright source)
        QVector3D lp, lc;
        if (w.self.alive && s.tel.burning && !ships.empty()) {
            lp = ships.front().bodyM.map(QVector3D(0, 0, -6));
            lc = plumeColour(float(s.exhaustVel)) * float(3.0 * std::sqrt(std::max(0.0, s.tel.throttle)));
        }
        if (studio) { lp = rimPos; lc = rimCol; }
        meshProg_.setUniformValue("uPointPos", lp);
        meshProg_.setUniformValue("uPointCol", lc);
    }
    std::vector<DisplayDraw> displays;
    glass_.clear();
    meshProg_.setUniformValue("uGlass", 0.0f);
    meshProg_.setUniformValue("uStyle", 0);
    for (const ShipInst& m : ships) drawShip(*m.model, m.bodyM, channelsFor(m), 0, m.cockpit, m.cockpit ? &displays : nullptr, false, m.pilot);
    // The showcase in its drawing style. The style stays set through the glass pass below (the showcase is its only glass);
    // wireframe keeps the polygons as lines until after it.
    const int style = in.showcase.empty() ? 0 : in.shipStyle;
    const QVector3D wire = in.plainBackground ? QVector3D(0.01f, 0.025f, 0.06f) : QVector3D(0.05f, 0.1f, 0.15f);
    if (style == 4) polygonMode(GL_FRONT_AND_BACK, GL_LINE);
    meshProg_.setUniformValue("uStyle", style == 4 ? 9 : style);
    meshProg_.setUniformValue("uWire", wire);
    for (const ShipDraw& sd : in.showcase)
        if (sd.model) drawShip(*sd.model, pose(sd.pos - cam, sd.q), sd.channels, sd.skin, false, nullptr, false, sd.pilot);
    if (style == 3) {   // clay with edges: the triangles' outlines over the solid
        const size_t glassBefore = glass_.size();
        polygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glEnable(GL_POLYGON_OFFSET_LINE);
        glPolygonOffset(-1.0f, -1.0f);
        meshProg_.setUniformValue("uStyle", 9);
        meshProg_.setUniformValue("uWire", QVector3D(0.004f, 0.005f, 0.007f));
        for (const ShipDraw& sd : in.showcase)
            if (sd.model) drawShip(*sd.model, pose(sd.pos - cam, sd.q), sd.channels, sd.skin, false, nullptr, false, sd.pilot);
        glass_.resize(glassBefore);   // the outline pass adds no glass of its own
        glDisable(GL_POLYGON_OFFSET_LINE);
        polygonMode(GL_FRONT_AND_BACK, GL_FILL);
        meshProg_.setUniformValue("uStyle", 3);
    }

    screenRects_.clear();
    for (const DisplayDraw& d : displays) {   // where each cockpit screen lands in the view (NDC), so the HUD can keep off it
        const QMatrix4x4 mvp = vp * d.model;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        bool ok = true;
        for (int k = 0; k < 8 && ok; ++k) {
            const QVector3D c((k & 1) ? d.mesh->hi.x() : d.mesh->lo.x(), (k & 2) ? d.mesh->hi.y() : d.mesh->lo.y(), (k & 4) ? d.mesh->hi.z() : d.mesh->lo.z());
            const QVector4D q = mvp * QVector4D(c, 1);
            if (q.w() <= 1e-4f) { ok = false; break; }   // a corner behind the eye: skip the screen
            x0 = std::min(x0, q.x() / q.w()); x1 = std::max(x1, q.x() / q.w());
            y0 = std::min(y0, q.y() / q.w()); y1 = std::max(y1, q.y() / q.w());
        }
        if (ok && x1 > -1 && x0 < 1 && y1 > -1 && y0 < 1) screenRects_.push_back(QRectF(QPointF(x0, y0), QPointF(x1, y1)));   // (QRectF::united ignores empty rects)
    }
    if (!displays.empty()) {   // Cockpit displays
        screenProg_.bind();
        screenProg_.setUniformValue("uViewProj", vp);
        screenProg_.setUniformValue("uTex", 0);
        glActiveTexture(GL_TEXTURE0);
        // Opaque screens over their own material (same geometry, so LEQUAL), then glass ones adding light to what's behind
        glEnable(GL_BLEND);
        glDepthFunc(GL_LEQUAL);
        for (int pass = 0; pass < 2; ++pass) {
            if (pass == 0) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            else { glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDepthMask(GL_FALSE); }
            for (const DisplayDraw& d : displays) {
                if (d.screen < 0 || d.screen >= kMaxScreens || screens_[d.screen].transparent != (pass == 1)) continue;
                const ScreenTex& st = screens_[d.screen];
                const bool lit = st.tex && st.powered;
                screenProg_.setUniformValue("uOpacity", lit ? st.opacity : 1.0f);
                screenProg_.setUniformValue("uBrightness", lit ? st.brightness : 1.0f);
                screenProg_.setUniformValue("uModel", d.model);
                screenProg_.setUniformValue("uNormalMat", d.model.normalMatrix());
                glBindTexture(GL_TEXTURE_2D, lit ? st.tex : screenOff_);
                d.mesh->draw(this);
            }
        }
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
        glDisable(GL_BLEND);
    }
    if (!glass_.empty()) {   // Glass: far to near, blended over everything opaque, not writing depth
        std::sort(glass_.begin(), glass_.end(), [](const GlassDraw& a, const GlassDraw& b) { return a.dist > b.dist; });
        meshProg_.bind();
        meshProg_.setUniformValue("uUseTex", 0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        for (const GlassDraw& gd : glass_) {
            const asset::Material& m = gd.lib->materials()[size_t(gd.mat)];
            meshProg_.setUniformValue("uModel", gd.model);
            meshProg_.setUniformValue("uNormalMat", gd.model.normalMatrix());
            meshProg_.setUniformValue("uGlass", m.opacity);
            meshProg_.setUniformValue("uColor", m.color);
            meshProg_.setUniformValue("uMetal", m.metal);
            meshProg_.setUniformValue("uRough", m.rough);
            // no glow: the palette's faint amber stood in for a lit cabin behind opaque glass; now the cabin shows itself
            meshProg_.setUniformValue("uEmissive", QVector3D());
            gd.mesh->draw(this);
        }
        meshProg_.setUniformValue("uGlass", 0.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glass_.clear();
    }

    polygonMode(GL_FRONT_AND_BACK, GL_FILL);   // (after wireframe's glass)
    meshProg_.bind();
    meshProg_.setUniformValue("uStyle", 0);

    // ---------------- Lens flare: is the Sun on screen, and not behind a ship or a planet? ----------------
    {
        const QVector3D sunRel = qv(w.sunDir) * 1.5e5f;   // inside the ship pass's depth range
        const QVector4D clip = vp * QVector4D(sunRel, 1.0f);
        sunNdc_ = clip.w() > 0 ? clip.toVector3DAffine() : QVector3D(0, 0, -2);
        if (sunQueryPending_) {   // last frame's queries
            GLuint ready = 0;
            glGetQueryObjectuiv(sunQuery_[1], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (ready) {
                GLuint passed = 0, total = 0;
                glGetQueryObjectuiv(sunQuery_[0], GL_QUERY_RESULT, &passed);
                glGetQueryObjectuiv(sunQuery_[1], GL_QUERY_RESULT, &total);
                sunOcclusion_ = total > 0 ? float(passed) / float(total) : 0.0f;
                sunQueryPending_ = false;
            }
        }
        if (!sunQueryPending_ && clip.w() > 0 && flareOn_) {
            const std::vector<PointVertex> sprite{{sunRel.x(), sunRel.y(), sunRel.z(), 1, 1, 1, 1, 9.0f}};
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glDepthMask(GL_FALSE);
            glBeginQuery(kSamplesPassed, sunQuery_[0]);
            drawPoints(sprite, vp);
            glEndQuery(kSamplesPassed);
            glDisable(GL_DEPTH_TEST);
            glBeginQuery(kSamplesPassed, sunQuery_[1]);
            drawPoints(sprite, vp);
            glEndQuery(kSamplesPassed);
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            sunQueryPending_ = true;
        }
        const float edge = std::max(std::fabs(sunNdc_.x()), std::fabs(sunNdc_.y()));
        const float onScreen = clip.w() > 0 ? std::clamp((1.25f - edge) / 0.35f, 0.0f, 1.0f) : 0.0f;
        // Eased (~0.2 s): the occlusion query, the edge fade and eclipses can all jump between frames, and
        // the ghosts popping on and off read as discs flickering over planets.
        const float target = flareOn_ ? onScreen * sunOcclusion_ * float(sunVisibility(w, cam)) : 0.0f;
        sunFlare_ += (target - sunFlare_) * std::clamp(in.dt / 0.2f, 0.0f, 1.0f);
    }

    if (in.plainBackground || in.cam.orthoHalf > 0) sunNdc_ = QVector3D(0, 0, -2);   // no Sun in view: no flare
    // ---------------- Additive effects ----------------
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    fxProg_.bind();
    fxProg_.setUniformValue("uViewProj", vp);
    fxProg_.setUniformValue("uTime", float(std::fmod(w.time, 1000.0)));
    std::vector<PointVertex> flares;
    for (const ShipInst& m : ships) {
        static const std::vector<Thruster> noRcs;
        const auto& th = m.spec ? m.spec->rcs : noRcs;
        static const std::vector<Vec3> noDrives;
        const auto& drives = m.spec ? m.spec->drives : noDrives;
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
            for (const Vec3& dp : drives) {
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
        if (m.radExt > 0.97f && m.model == metis_)   // the droplet sheet is drawn for the Metis's emitters only, for now
            for (const RadSheet& r : radSheets(*m.model)) {
                QMatrix4x4 sm = m.bodyM * T(r.at.x(), r.at.y(), r.at.z());
                sm.scale(r.length / float(metis::kRadLength), 1, 1);   // the sheet mesh is kRadLength long; this ship's may differ
                drawFx(sheet_[r.side], sm, 2, {}, 0.35f + 0.65f * m.radLoad, r.side == 0 ? 0.0f : 1.0f);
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
    drawBeams(in.beams, vp, in.cam.fovDeg, nativeH_ > 0 ? nativeH_ : fbH);   // minimum widths are in window pixels
    drawLines(in.lines, vp);
    pointProg_.bind();
    pointProg_.setUniformValue("uFixed", 0);   // nozzle glows: physical light, adapts with the eye
    drawPoints(flares, vp);
    pointProg_.bind();
    pointProg_.setUniformValue("uFixed", 1);   // overlay points: readable at any exposure
    drawPoints(in.points, vp);
    pointProg_.bind();
    pointProg_.setUniformValue("uFixed", 0);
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
