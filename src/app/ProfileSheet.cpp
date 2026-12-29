#include "app/ProfileSheet.h"

#include "assets/Assembly.h"
#include "assets/ShipSpecBuild.h"

#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace sj::asset;

namespace {

constexpr int kSS = 2;   // supersampling per axis (anti-aliasing), then averaged down

// A view: screen x and y (image up) and depth (toward the viewer) as ship-frame axes; nose to the right in both.
struct View {
    QVector3D right, up, toViewer, light;   // light: unit, toward the light
};
// Side: from starboard (-X), so +Z (nose) is to the right and +Y up. Top: from above, port (+X) at the top of the image.
const View kSide{{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, QVector3D(-0.70f, 0.55f, 0.45f).normalized()};
const View kTop{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}, QVector3D(0.45f, 0.75f, 0.45f).normalized()};

struct Tri { QVector3D p[3], n[3]; int mat; };

// Every triangle of the ship as seen from outside (no interior-only pieces), in the ship frame, at the default pose.
std::vector<Tri> triangles(const ShipModel& m) {
    std::vector<QMatrix4x4> poses;
    m.pose(QMatrix4x4(), m.defaults(), poses);
    std::vector<Tri> out;
    for (size_t g = 0; g < m.groups.size(); ++g) {
        const QMatrix4x4& M = poses[g];
        const QMatrix3x3 N = M.normalMatrix();
        for (const Piece& pc : m.groups[g].pieces) {
            if (pc.vis == Vis::Interior) continue;
            const std::vector<float>& d = pc.mesh.data;   // 8 floats per vertex: position, normal, uv
            for (size_t v = 0; v + 23 < d.size(); v += 24) {
                Tri t;
                t.mat = pc.material;
                for (int c = 0; c < 3; ++c) {
                    const float* f = &d[v + 8 * c];
                    t.p[c] = M.map(QVector3D(f[0], f[1], f[2]));
                    const QVector3D n(f[3], f[4], f[5]);
                    t.n[c] = QVector3D(N(0, 0) * n.x() + N(0, 1) * n.y() + N(0, 2) * n.z(), N(1, 0) * n.x() + N(1, 1) * n.y() + N(1, 2) * n.z(),
                                       N(2, 0) * n.x() + N(2, 1) * n.y() + N(2, 2) * n.z()).normalized();
                }
                out.push_back(t);
            }
        }
    }
    return out;
}

struct Extent { float x0, x1, y0, y1; };   // metres, along the view's right and up

Extent extent(const std::vector<Tri>& tris, const View& v) {
    Extent e{1e9f, -1e9f, 1e9f, -1e9f};
    for (const Tri& t : tris)
        for (const QVector3D& p : t.p) {
            const float x = QVector3D::dotProduct(p, v.right), y = QVector3D::dotProduct(p, v.up);
            e.x0 = std::min(e.x0, x); e.x1 = std::max(e.x1, x); e.y0 = std::min(e.y0, y); e.y1 = std::max(e.y1, y);
        }
    return e;
}

float toSrgb(float c) { return std::pow(std::clamp(c, 0.0f, 1.0f), 1 / 2.2f); }

// Draws the ship into `img` (transparent where empty) with the view's x0 at pixel ox and its y1 at pixel oy; s = px/m.
void rasterize(const std::vector<Tri>& tris, const std::vector<Material>& mats, const View& v, const Extent& e, double s, QImage& img) {
    const int W = img.width(), H = img.height();
    std::vector<float> depth(size_t(W) * H, -std::numeric_limits<float>::infinity());
    auto* px = reinterpret_cast<QRgb*>(img.bits());
    for (const Tri& t : tris) {
        float sx[3], sy[3], sz[3];
        for (int c = 0; c < 3; ++c) {
            sx[c] = float((QVector3D::dotProduct(t.p[c], v.right) - e.x0) * s);
            sy[c] = float((e.y1 - QVector3D::dotProduct(t.p[c], v.up)) * s);
            sz[c] = QVector3D::dotProduct(t.p[c], v.toViewer);
        }
        const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
        if (std::fabs(area) < 1e-9f) continue;
        const int xa = std::max(0, int(std::floor(std::min({sx[0], sx[1], sx[2]})))), xb = std::min(W - 1, int(std::ceil(std::max({sx[0], sx[1], sx[2]}))));
        const int ya = std::max(0, int(std::floor(std::min({sy[0], sy[1], sy[2]})))), yb = std::min(H - 1, int(std::ceil(std::max({sy[0], sy[1], sy[2]}))));
        const Material* mat = t.mat >= 0 && size_t(t.mat) < mats.size() ? &mats[size_t(t.mat)] : nullptr;
        const QVector3D albedo = mat ? mat->color : QVector3D(0.5f, 0.5f, 0.5f), glow = mat ? mat->emissive : QVector3D();
        for (int y = ya; y <= yb; ++y)
            for (int x = xa; x <= xb; ++x) {
                const float qx = x + 0.5f, qy = y + 0.5f;
                const float w0 = ((sx[1] - qx) * (sy[2] - qy) - (sx[2] - qx) * (sy[1] - qy)) / area;
                const float w1 = ((sx[2] - qx) * (sy[0] - qy) - (sx[0] - qx) * (sy[2] - qy)) / area;
                const float w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                const float z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2];
                float& d = depth[size_t(y) * W + x];
                if (z <= d) continue;
                d = z;
                QVector3D n = (t.n[0] * w0 + t.n[1] * w1 + t.n[2] * w2).normalized();
                if (QVector3D::dotProduct(n, v.toViewer) < 0) n = -n;   // seen from behind (open shells, mirrored parts)
                const float lam = std::max(0.0f, QVector3D::dotProduct(n, v.light));
                const float face = std::max(0.0f, QVector3D::dotProduct(n, v.toViewer));   // a little fill from the viewer
                const QVector3D c = albedo * (0.10f + 0.75f * lam + 0.20f * face) + glow;
                px[size_t(y) * W + x] = qRgb(int(255 * toSrgb(c.x())), int(255 * toSrgb(c.y())), int(255 * toSrgb(c.z())));
            }
    }
}

// One ship's view at s px/m, anti-aliased, transparent background
QImage render(const std::vector<Tri>& tris, const std::vector<Material>& mats, const View& v, const Extent& e, double s) {
    const double ss = s * kSS;
    QImage big(std::max(1, int(std::ceil((e.x1 - e.x0) * ss)) + 2), std::max(1, int(std::ceil((e.y1 - e.y0) * ss)) + 2), QImage::Format_ARGB32);
    big.fill(Qt::transparent);
    rasterize(tris, mats, v, e, ss, big);
    return big.scaled(big.width() / kSS, big.height() / kSS, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// A 1.8 m person, standing, feet at (x, y) in pixels
void drawPerson(QPainter& p, double x, double y, double s) {
    const double h = 1.8 * s;
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(230, 200, 120));
    p.drawEllipse(QPointF(x, y - h * 0.93), h * 0.065, h * 0.07);
    QPainterPath body;
    body.addRoundedRect(QRectF(x - h * 0.1, y - h * 0.84, h * 0.2, h * 0.38), h * 0.04, h * 0.04);
    body.addRect(QRectF(x - h * 0.09, y - h * 0.48, h * 0.07, h * 0.48));
    body.addRect(QRectF(x + h * 0.02, y - h * 0.48, h * 0.07, h * 0.48));
    p.drawPath(body);
    p.restore();
}

struct Cell {
    const ShipModel* m;
    QImage side, top;
    Extent es, et;
    QStringList text;
    int w = 0, h = 0;
};

} // namespace

bool writeProfileSheet(const Library& lib, const QString& file, double pxPerM, QString& why) {
    const double s = std::clamp(pxPerM, 5.0, 400.0);
    const int pad = std::max(24, int(1.2 * s)), textH = std::max(70, int(0.9 * s));
    QFont title("Sans"), big("Sans"), small("Sans");
    title.setPixelSize(std::max(28, int(0.42 * s)));
    big.setPixelSize(std::max(20, int(0.30 * s)));
    small.setPixelSize(std::max(15, int(0.22 * s)));
    const QFontMetrics fmBig(big), fmSmall(small);
    std::vector<Cell> cells;
    for (const ShipModel* m : lib.ships()) {
        const std::vector<Tri> tris = triangles(*m);
        if (tris.empty()) continue;
        Cell c;
        c.m = m;
        c.es = extent(tris, kSide);
        c.et = extent(tris, kTop);
        c.side = render(tris, lib.materials(), kSide, c.es, s);
        c.top = render(tris, lib.materials(), kTop, c.et, s);
        QString mass;
        sj::ShipSpec spec;
        QStringList problems;
        if (buildShipSpec(lib, *m, spec, problems))
            mass = QString(", %1 t full").arg(sj::massProps(spec, spec.propMax, 1, std::vector<int>(spec.coilguns.muzzles.size(), spec.coilguns.rounds)).mass / 1000, 0, 'f', 1);
        c.text << m->def->name + (m->def->cls.isEmpty() ? QString() : "  (" + m->def->cls + ")")
               << QString("%1 m long, %2 m high, %3 m wide%4").arg(c.es.x1 - c.es.x0, 0, 'f', 1).arg(c.es.y1 - c.es.y0, 0, 'f', 1)
                      .arg(c.et.y1 - c.et.y0, 0, 'f', 1).arg(mass);
        const double len = std::max(c.es.x1 - c.es.x0, c.et.x1 - c.et.x0);
        c.w = int(len * s) + int(2.6 * s) + 2 * pad;   // room for the person
        c.w = std::max({c.w, fmBig.horizontalAdvance(c.text.value(0)) + 3 * pad, fmSmall.horizontalAdvance(c.text.value(1)) + 3 * pad});
        c.h = textH + c.side.height() + pad + c.top.height() + 2 * pad;
        cells.push_back(std::move(c));
    }
    if (cells.empty()) { why = "no ships to draw"; return false; }
    std::sort(cells.begin(), cells.end(), [](const Cell& a, const Cell& b) { return a.w > b.w; });

    // Rows: largest first, wrapping at the larger of the widest cell and ~2.2 of them
    const int rowMax = std::max(cells.front().w, int(cells.front().w * 2.2));
    struct Row { std::vector<int> idx; int w = 0, h = 0; };
    std::vector<Row> rows(1);
    for (int i = 0; i < int(cells.size()); ++i) {
        if (rows.back().w + cells[size_t(i)].w > rowMax && !rows.back().idx.empty()) rows.emplace_back();
        rows.back().idx.push_back(i);
        rows.back().w += cells[size_t(i)].w;
        rows.back().h = std::max(rows.back().h, cells[size_t(i)].h);
    }
    const int titleH = std::max(80, int(1.0 * s));
    int W = 0, H = titleH;
    for (const Row& r : rows) { W = std::max(W, r.w); H += r.h; }
    if (double(W) * H > 6e8) { why = QString("the sheet would be %1 x %2 px; use a smaller --px-per-m").arg(W).arg(H); return false; }

    QImage sheet(W, H, QImage::Format_RGB32);
    sheet.fill(QColor(24, 28, 33));
    QPainter p(&sheet);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QColor(220, 225, 230));
    p.setFont(title);
    p.drawText(QRect(pad, 0, W - 2 * pad, titleH), Qt::AlignVCenter,
               QString("Jovian Skies ships, to scale: %1 px per metre (%2). Grid 1 m, bold every 5 m; the figure is 1.8 m.")
                   .arg(s, 0, 'f', 0).arg(s == 100 ? QString("1 px per cm") : QString("1 px per %1 cm").arg(100 / s, 0, 'g', 3)));

    int y = titleH;
    for (const Row& r : rows) {
        int x = 0;
        for (int i : r.idx) {
            const Cell& c = cells[size_t(i)];
            const QRect box(x + pad / 3, y + pad / 3, c.w - 2 * pad / 3, r.h - 2 * pad / 3);
            p.fillRect(box, QColor(30, 35, 41));
            // Grid: every metre, bolder every 5, measured from the cell's left drawing edge and each view's top
            const int gx0 = x + pad;
            auto grid = [&](int top, int height) {
                for (int k = 0; gx0 + k * s <= box.right() - pad / 3.0; ++k) {
                    p.setPen(QPen(k % 5 ? QColor(40, 46, 53) : QColor(58, 66, 76), 1));
                    p.drawLine(QPointF(gx0 + k * s, top), QPointF(gx0 + k * s, top + height));
                }
                for (int k = 0; k * s <= height; ++k) {
                    p.setPen(QPen(k % 5 ? QColor(40, 46, 53) : QColor(58, 66, 76), 1));
                    p.drawLine(QPointF(box.left(), top + k * s), QPointF(box.right(), top + k * s));
                }
            };
            const int sideTop = y + textH, topTop = sideTop + c.side.height() + pad;
            grid(sideTop, c.side.height());
            grid(topTop, c.top.height());
            p.drawImage(gx0, sideTop, c.side);
            p.drawImage(gx0, topTop, c.top);
            drawPerson(p, gx0 + (c.es.x1 - c.es.x0) * s + 1.3 * s, sideTop + c.side.height(), s);
            p.setPen(QColor(225, 230, 235));
            p.setFont(big);
            p.drawText(QRect(gx0, y + pad / 3, c.w - 2 * pad, textH / 2 + 4), Qt::AlignBottom, c.text.value(0));
            p.setPen(QColor(150, 160, 170));
            p.setFont(small);
            p.drawText(QRect(gx0, y + pad / 3 + textH / 2 + 4, c.w - 2 * pad, textH / 2), Qt::AlignTop, c.text.value(1));
            p.drawText(QRect(gx0 - pad, sideTop, pad - 4, int(0.6 * s)), Qt::AlignRight | Qt::AlignTop, "side");
            p.drawText(QRect(gx0 - pad, topTop, pad - 4, int(0.6 * s)), Qt::AlignRight | Qt::AlignTop, "top");
            x += c.w;
        }
        y += r.h;
    }
    p.end();
    if (!sheet.save(file)) { why = "can't write " + file; return false; }
    return true;
}
