#include "Preview.h"

#include <QFont>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <limits>
#include <thread>

namespace forge {
namespace {

using V = QVector3D;
struct View { V right, up, toEye; };

View viewOf(const QString& n, const SheetOptions& o) {   // part axes: +Z forward, +Y up, +X left. "front" looks at the part's -Z side, as the pilot does
    if (n == "front") return {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}};
    if (n == "back") return {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    if (n == "left") return {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}};     // V::cross(up, toEye) = right throughout
    if (n == "right") return {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}};
    if (n == "top") return {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}};
    if (n == "bottom") return {{-1, 0, 0}, {0, 0, -1}, {0, -1, 0}};
    if (n != "three-quarter") throw Error("no view \"" + n + "\" (front, back, left, right, top, bottom, three-quarter)");
    const float y = float(o.yaw * sj::kDeg), p = float(o.pitch * sj::kDeg);
    const V e(std::sin(y) * std::cos(p), std::sin(p), -std::cos(y) * std::cos(p));
    const V r = V::crossProduct({0, 1, 0}, e).normalized();
    return {r, V::crossProduct(e, r), e};
}

struct Tri { V p[3], n[3]; const Material* m; };
struct Extent { float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f; float w() const { return x1 - x0; } float h() const { return y1 - y0; } };

Extent extentOf(const std::vector<Tri>& t, const View& v) {
    Extent e;
    for (const Tri& q : t) for (const V& p : q.p) {
        const float x = V::dotProduct(p, v.right), y = V::dotProduct(p, v.up);
        e.x0 = std::min(e.x0, x); e.x1 = std::max(e.x1, x); e.y0 = std::min(e.y0, y); e.y1 = std::max(e.y1, y);
    }
    return e;
}

// The game's own surface model (Renderer.cpp, kMeshFS) under a studio's lights: a key, a cool rim, a fill and a soft surround
V lit(V N, const V& E, const Material& m, float open, const View& v) {
    if (V::dotProduct(N, E) < 0) N = -N;
    const V diff = m.color * (1 - m.metal), spec = V(0.04f, 0.04f, 0.04f) * (1 - m.metal) + m.color * m.metal;
    const float sh = 256 + (6 - 256) * m.rough;
    auto dir = [&](float x, float y, float z) { return (v.right * x + v.up * y + E * z).normalized(); };
    static const struct { float x, y, z; V c; } L[3] = {{-0.55f, 0.75f, 0.6f, {4.2f, 4.0f, 3.7f}}, {0.9f, 0.35f, -0.35f, {2.6f, 3.0f, 3.6f}}, {0.6f, -0.1f, 0.8f, {0.7f, 0.75f, 0.85f}}};
    V c;
    for (const auto& l : L) {
        const V d = dir(l.x, l.y, l.z), H = (d + E).normalized();
        const float nl = std::max(V::dotProduct(N, d), 0.0f), s = std::pow(std::max(V::dotProduct(N, H), 0.0f), sh) * (sh + 8) / 25;
        c += l.c * nl * (diff + spec * s);
    }
    const V R = N * (2 * V::dotProduct(N, E)) - E;
    const float sky = 0.5f + 0.5f * V::dotProduct(N, v.up), glossy = 0.5f + 0.5f * V::dotProduct(R, v.up);
    c += (diff * (0.35f + 0.65f * sky) + spec * (1 - m.rough) * (0.2f + 1.6f * glossy * glossy)) * open;
    return c * (0.45f + 0.55f * open) + m.emissive;
}

QImage render(const std::vector<Tri>& tris, const View& v, V centre, float pxPerM, int size, bool wire, bool draft) {
    const int SS = draft ? 1 : 3;
    const int W = size * SS;
    const float s = pxPerM * SS;
    std::vector<float> z(size_t(W) * W, -std::numeric_limits<float>::infinity());
    std::vector<V> nrm(size_t(W) * W);
    std::vector<const Material*> mat(size_t(W) * W, nullptr);
    std::vector<char> line(wire ? size_t(W) * W : 0, 0);
    for (const Tri& t : tris) {
        float x[3], y[3], d[3];
        for (int k = 0; k < 3; ++k) {
            const V q = t.p[k] - centre;
            x[k] = W * 0.5f + V::dotProduct(q, v.right) * s; y[k] = W * 0.5f - V::dotProduct(q, v.up) * s; d[k] = V::dotProduct(q, v.toEye);
        }
        const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (std::fabs(area) < 1e-6f) continue;
        const int xa = std::max(0, int(std::floor(std::min({x[0], x[1], x[2]})))), xb = std::min(W - 1, int(std::ceil(std::max({x[0], x[1], x[2]}))));
        const int ya = std::max(0, int(std::floor(std::min({y[0], y[1], y[2]})))), yb = std::min(W - 1, int(std::ceil(std::max({y[0], y[1], y[2]}))));
        float len[3];
        for (int k = 0; k < 3; ++k) len[k] = std::hypot(x[(k + 2) % 3] - x[(k + 1) % 3], y[(k + 2) % 3] - y[(k + 1) % 3]);
        for (int j = ya; j <= yb; ++j) for (int i = xa; i <= xb; ++i) {
            const float px = i + 0.5f, py = j + 0.5f;
            float w[3];
            for (int k = 0; k < 3; ++k) { const int a = (k + 1) % 3, b = (k + 2) % 3; w[k] = ((x[b] - x[a]) * (py - y[a]) - (px - x[a]) * (y[b] - y[a])) / area; }
            if (w[0] < 0 || w[1] < 0 || w[2] < 0) continue;
            const float dep = w[0] * d[0] + w[1] * d[1] + w[2] * d[2];
            const size_t at = size_t(j) * W + i;
            if (dep <= z[at]) continue;
            z[at] = dep; mat[at] = t.m;
            nrm[at] = (t.n[0] * w[0] + t.n[1] * w[1] + t.n[2] * w[2]).normalized();
            if (wire) { float e = 1e9f; for (int k = 0; k < 3; ++k) e = std::min(e, w[k] * std::fabs(area) / std::max(len[k], 1e-6f)); line[at] = e < 1.1f; }
        }
    }
    QImage img(size, size, QImage::Format_RGB32);
    const float reach = 0.045f * W;   // of the ambient occlusion
    std::vector<std::thread> th;
    const int T = std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 8);
    for (int k = 0; k < T; ++k) img.scanLine(0), th.emplace_back([&, k] {
        for (int j = k; j < size; j += T) {
            QRgb* row = reinterpret_cast<QRgb*>(const_cast<uchar*>(img.constScanLine(j)));
            for (int i = 0; i < size; ++i) {
                V sum; const float g = 0.105f - 0.05f * float(j) / size;
                for (int sy = 0; sy < SS; ++sy) for (int sx = 0; sx < SS; ++sx) {
                    const int X = i * SS + sx, Y = j * SS + sy;
                    const size_t at = size_t(Y) * W + X;
                    V c(g, g * 1.02f, g * 1.07f);
                    if (mat[at]) {
                        float occ = 0; int n = 0;
                        V N = nrm[at]; if (V::dotProduct(N, v.toEye) < 0) N = -N;
                        for (int q = 0; q < 12 && !draft; ++q) {   // how much of the surroundings rises above this point's tangent plane
                            const float a = q * 2.399963f + float((X * 7 + Y * 13) % 9) * 0.7f, r = reach * std::sqrt((q + 0.5f) / 12);
                            const int x2 = X + int(std::cos(a) * r), y2 = Y + int(std::sin(a) * r);
                            ++n;
                            if (x2 < 0 || y2 < 0 || x2 >= W || y2 >= W || !mat[size_t(y2) * W + x2]) continue;
                            const V to = v.right * ((x2 - X) / s) - v.up * ((y2 - Y) / s) + v.toEye * (z[size_t(y2) * W + x2] - z[at]);
                            const float l = to.length(), up = V::dotProduct(to, N) / std::max(l, 1e-9f);
                            occ += std::max(0.0f, up - 0.08f) / (1 + std::pow(l * s / reach, 2.0f));
                        }
                        c = lit(N, v.toEye, *mat[at], std::clamp(1 - 2.2f * occ / std::max(n, 1), 0.0f, 1.0f), v);
                        if (wire && line[at]) c = c * 0.35f + V(0.02f, 0.35f, 0.42f);
                    }
                    auto tone = [](float q) { q *= 1.5f; return std::pow(std::clamp(q * (2.51f * q + 0.03f) / (q * (2.43f * q + 0.59f) + 0.14f), 0.0f, 1.0f), 1 / 2.2f); };
                    sum += V(tone(c.x()), tone(c.y()), tone(c.z()));
                }
                sum /= SS * SS;
                row[i] = qRgb(int(sum.x() * 255 + 0.5f), int(sum.y() * 255 + 0.5f), int(sum.z() * 255 + 0.5f));
            }
        }
    });
    for (auto& t : th) t.join();
    return img;
}

QString millimetres(double m) { return m >= 1 ? QString("%1 m").arg(m, 0, 'f', 2) : QString("%1 mm").arg(m * 1000, 0, 'f', m < 0.1 ? 1 : 0); }

} // namespace

QImage contactSheet(const Built& b, const Materials& palette, const Materials& own, const SheetOptions& o) {
    if (o.views.size() != 4) throw Error("the sheet has four views");
    static const Material glass{"Display", {0.001f, 0.003f, 0.004f}, {0.01f, 0.05f, 0.06f}, 0.1f, 0.3f};
    std::vector<Tri> tris;
    for (const auto& g : b.geo) for (const auto& [n, m] : g) {
        const auto p = palette.find(n), q = own.find(n);
        const Material* mat = p != palette.end() ? &p->second : q != own.end() ? &q->second : &glass;
        for (size_t i = 0; i + 23 < m.data.size(); i += 24) {
            Tri t; t.m = mat;
            for (size_t k = 0; k < 3; ++k) { const float* d = &m.data[i + k * 8]; t.p[k] = {d[0], d[1], d[2]}; t.n[k] = {d[3], d[4], d[5]}; }
            tris.push_back(t);
        }
    }
    const int S = o.panel, head = 46, gap = 2;
    const QSize whole(S * 2 + gap, S * 2 + gap + head);
    const bool draft = o.draftOver.size() == whole;
    QImage sheet = draft ? o.draftOver : QImage(whole, QImage::Format_RGB32);
    if (!draft) sheet.fill(QColor(12, 13, 15));
    QPainter p(&sheet);
    p.setRenderHint(QPainter::Antialiasing);
    float flat = 0;
    for (const QString& n : o.views) if (n != "three-quarter" && !draft) { const Extent e = extentOf(tris, viewOf(n, o)); flat = std::max({flat, e.w(), e.h()}); }
    const V centre = (b.lo + b.hi) / 2;
    QFont f("DejaVu Sans"); f.setPixelSize(15);
    p.setFont(f);
    for (int i = 0; i < 4; ++i) {
        if (draft && o.views[i] != "three-quarter") continue;
        const View v = viewOf(o.views[i], o);
        const Extent e = extentOf(tris, v);
        const bool tq = o.views[i] == "three-quarter";
        const float span = std::max(1e-4f, tq ? std::max(e.w(), e.h()) : flat), ppm = float(S * 0.86f / span * (tq ? o.zoom : 1));
        V c = centre;   // centred on what this view shows
        c += v.right * ((e.x0 + e.x1) / 2 - V::dotProduct(c, v.right)) + v.up * ((e.y0 + e.y1) / 2 - V::dotProduct(c, v.up));
        const QPoint at((i % 2) * (S + gap), head + (i / 2) * (S + gap));
        p.drawImage(at, render(tris, v, c, ppm, S, o.wire, draft));
        p.setPen(QColor(210, 214, 220));
        p.drawText(at + QPoint(12, 22), o.views[i].toUpper());
        double bar = std::pow(10, std::floor(std::log10(S * 0.3 / ppm)));   // a round length, about a quarter of the panel
        for (double k : {5.0, 2.0}) if (bar * k * ppm < S * 0.3) { bar *= k; break; }
        const int L = int(bar * ppm), y = at.y() + S - 16;
        p.drawLine(at.x() + 12, y, at.x() + 12 + L, y); p.drawLine(at.x() + 12, y - 4, at.x() + 12, y + 4); p.drawLine(at.x() + 12 + L, y - 4, at.x() + 12 + L, y + 4);
        p.drawText(at.x() + 20 + L, y + 5, millimetres(bar));
    }
    if (draft) return sheet;
    const V size = b.hi - b.lo;
    f.setPixelSize(17); f.setBold(true); p.setFont(f); p.setPen(QColor(240, 242, 245));
    p.drawText(14, 29, b.part.id);
    const int x = 14 + QFontMetrics(f).horizontalAdvance(b.part.id) + 20;
    f.setBold(false); f.setPixelSize(15); p.setFont(f); p.setPen(QColor(160, 166, 174));
    p.drawText(x, 29, QString("%1 triangles   %2 x %3 x %4 (W x H x D)").arg(b.triangles).arg(millimetres(size.x()), millimetres(size.y()), millimetres(size.z())));
    return sheet;
}

} // namespace forge
