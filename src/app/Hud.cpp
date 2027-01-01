#include "app/Hud.h"
#include "assets/Assembly.h"

#include "core/Constants.h"
#include "core/LifeSupport.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QVector4D>

#include <cmath>
#include <map>

using namespace sj;

namespace {
// Coilgun rounds left per gun ("12 | 24"), for any number of guns
QString ammoText(const sj::Ship& s, const char* sep) {
    QStringList l;
    for (int a : s.ammo) l << QString::number(a);
    return l.join(sep);
}
int ammoLeft(const sj::Ship& s) { int n = 0; for (int a : s.ammo) n += a; return n; }

const QColor kAmber(255, 190, 110), kCyan(143, 227, 255), kGreen(130, 235, 160), kRed(255, 110, 80);
const QColor kDim(150, 160, 170), kText(222, 228, 232), kWarn(255, 106, 61), kPanel(8, 11, 15, 185);
// The HUD's own numbers in the screens' cyan (owner: it stands off white stars, dust and the sun better than white);
// second lines a dimmer cyan. Amber and red keep their meanings (caution, danger and hostiles)
const QColor kHud(120, 222, 255), kHudSub(118, 182, 206);

// Font sizes for text drawn over the view, in logical px at 1080 lines (scaled with the window). Fine is the floor:
// nothing on the HUD is smaller (9-12 px was too small to read even at 1080p; user, 27 Dec). Instruments with a design
// size (the cockpit screens' panels) use their own units and are scaled with their surface.
constexpr int kFine = 13, kBody = 15, kBig = 24;

// Where the stack of banners starts (the gate banner, then notices, then warnings), below the status line. In the cockpit
// it starts below the status console screen above the canopy (as seen from the seat), so it never covers it.
double hudStackTop(const HudContext& c) { return c.cockpit ? 186 : 42; }

QFont mono(int px, bool bold = false) {
    QFont f;
    f.setFamilies({"DejaVu Sans Mono", "Menlo", "Consolas", "monospace"});   // Linux, macOS (DejaVu-derived), Windows
    f.setStyleHint(QFont::Monospace);
    f.setPixelSize(px);
    f.setBold(bold);
    return f;
}

QString fmt(double v, int d) { return QString::number(v, 'f', d); }
QString fmtTime(double s) {
    if (!std::isfinite(s)) return QStringLiteral("—");
    if (s >= 3600) return fmt(s / 3600, 1) + " h";
    if (s >= 60) return QString("%1m %2s").arg(int(s / 60)).arg(int(std::fmod(s, 60)), 2, 10, QChar('0'));
    return fmt(s, 0) + " s";
}

} // namespace

QString fmtDist(double m) {   // every distance on the HUD and screens: whole metres under 1 km, km under 1 Mm, then Mm
    const double a = std::fabs(m);
    if (a >= 1e6) return QString::number(m / 1e6, 'f', 3) + " Mm";
    if (a >= 1e3) return QString::number(m / 1e3, 'f', 3) + " km";
    return QString::number(m, 'f', 0) + " m";
}

namespace {

struct Projector {
    const HudContext& c;
    bool toScreen(const Vec3& world, QPointF& out) const {
        const Vec3 r = world - c.camPos;
        const QVector4D clip = c.viewProj * QVector4D(float(r.x), float(r.y), float(r.z), 1.0f);
        const bool behind = clip.w() <= 0;
        const float w = std::fabs(clip.w()) < 1e-6f ? 1e-6f : clip.w();
        float nx = clip.x() / w, ny = clip.y() / w;
        if (behind) { nx = -nx; ny = -ny; }
        out = QPointF((nx + 1) / 2 * c.size.width(), (1 - ny) / 2 * c.size.height());
        return !behind && std::fabs(nx) <= 1 && std::fabs(ny) <= 1;
    }
};

// Bearing as a clock position seen from the seat (12 = ahead along the aim, 3 = right, 6 = astern)
int clockOf(const sj::Ship& s, const Vec3& world) {
    const Vec3 l = s.qPod.conj().rotate(world - s.bodyOrigin());   // pod frame: +Z ahead, +X left
    int h = int(std::lround(std::atan2(-l.x, l.z) / (30 * kDeg)));
    return h <= 0 ? h + 12 : h;
}
QColor faded(QColor c, double a) { c.setAlphaF(c.alphaF() * std::clamp(a, 0.0, 1.0)); return c; }
const QColor kHostileText(255, 96, 78);   // hostile labels: brighter than the box red, read on a dark plate
const QColor kNeutral(196, 186, 255);      // neither friend nor foe: the drone tanker (lavender, unlike any cue colour)
void plate(QPainter& p, const QRectF& r, int alpha) {
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, alpha));
    p.drawRoundedRect(r, 3, 3);
    p.setBrush(Qt::NoBrush);
}

// Screen rectangles taken by HUD text this frame. Readouts and warnings reserve theirs first; markers and edge arrows
// shift or drop their labels to stay clear, so two labels never print over each other.
std::vector<QRectF> g_taken;
size_t g_hardCount = 0;   // the first g_taken entries are the readouts and warning banners: a label must not cover them
QRectF g_radarRect;    // the HUD radar this frame (in g_taken: labels keep off it, except the target's, which it fades under)
QRectF g_focusArea;    // the target's box and label last frame: the HUD radar fades where they are (it draws first, underneath)
bool takenHit(const QRectF& r) {
    for (const QRectF& t : g_taken) if (t.intersects(r)) return true;
    return false;
}
QRectF textRect(QPointF baseline, const QString& s, int px, bool bold = false) {
    const QFontMetricsF fm(mono(px, bold));
    return QRectF(baseline.x(), baseline.y() - fm.ascent(), fm.horizontalAdvance(s), fm.height()).adjusted(-3, -2, 3, 2);
}

void label(QPainter& p, QPointF at, const QString& s, const QColor& col, int px = kFine, bool bold = false) {
    p.setFont(mono(px, bold));
    p.setPen(col);
    p.drawText(at, s);
}

// HUD text over the sky without a plate: a thin dark outline holds it up over the Milky Way or a lit frame member
void haloLabel(QPainter& p, QPointF at, const QString& s, const QColor& col, int px = kFine, bool bold = false) {
    p.setFont(mono(px, bold));
    p.setPen(QColor(0, 0, 0, std::min(200, col.alpha())));
    for (QPointF o : {QPointF(-1, 0), QPointF(1, 0), QPointF(0, -1), QPointF(0, 1), QPointF(1, 1)}) p.drawText(at + o, s);
    p.setPen(col);
    p.drawText(at, s);
}

void edgeArrow(QPainter& p, const QSize& size, QPointF toward, const QColor& col, const QString& text) {
    const QPointF ctr(size.width() / 2.0, size.height() / 2.0);
    QPointF d = toward - ctr;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-3) d = QPointF(0, 1); else d /= len;
    const double rx = size.width() / 2.0 - 46, ry = size.height() / 2.0 - 46;
    const double t = 1.0 / std::sqrt((d.x() * d.x()) / (rx * rx) + (d.y() * d.y()) / (ry * ry));
    const QPointF pos = ctr + d * t;
    const double a = std::atan2(d.y(), d.x());
    QPainterPath tri;
    tri.moveTo(pos + QPointF(std::cos(a), std::sin(a)) * 18);   // big enough to catch in peripheral vision
    tri.lineTo(pos + QPointF(std::cos(a + 2.5), std::sin(a + 2.5)) * 13);
    tri.lineTo(pos + QPointF(std::cos(a - 2.5), std::sin(a - 2.5)) * 13);
    tri.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawPath(tri);
    p.setBrush(Qt::NoBrush);
    QPointF at = pos + QPointF(-std::cos(a) * 34 - 22, -std::sin(a) * 24 + 4);
    // Two arrows pointing the same way would print their labels on top of each other: step this one along the edge
    const QPointF along(-std::sin(a), std::cos(a));
    QRectF r = textRect(at, text, kFine);
    for (int k = 1; k <= 6 && takenHit(r); ++k) {
        const QPointF step = along * (16.0 * ((k + 1) / 2) * (k % 2 ? 1 : -1));
        r = textRect(at + step, text, kFine);
        if (!takenHit(r)) { at += step; break; }
    }
    g_taken.push_back(textRect(at, text, kFine));
    label(p, at, text, col, kFine);
}

// ---- Stylized cockpit screens ------------------------------------------------------------------------------------------
// One look for every screen, from the owner-approved mockups (2026-12-29, design notes): a dark ground with a faint grid,
// a chamfered edge with lit corners, segmented dials and bars, big numbers. Every gauge has a level: normal (cyan),
// caution (amber) or critical (red), and the whole gauge takes its level's colour; the panel's edge and title take the
// worst level on it. The screens have no blur, so glow is the same line again in wider, fainter pens beneath it.
namespace sty {
const QColor kBg(6, 13, 18), kGrid(80, 170, 210, 18), kEdge(43, 90, 110), kEdgeHi(79, 142, 166), kCellDim(18, 38, 47);
const QColor kCy(95, 216, 255), kAm(255, 176, 32), kRd(255, 59, 47), kWh(223, 246, 255), kLbl(185, 220, 234), kSub(127, 179, 198);
const QColor kHostile(255, 150, 130), kHostileEdge(122, 51, 48);

QColor alpha(QColor c, int a) { c.setAlpha(a); return c; }
// Critical blinks: every critical gauge, label and edge drops to a dull red for part of each 0.6 s (in step on every screen,
// from the wall clock). Set by each stylized task from its context before drawing
double gBlinkClock = 0;
bool blinkOff() { return std::fmod(gBlinkClock, 0.6) > 0.38; }
QColor tone(int lv) { return lv >= 2 ? (blinkOff() ? QColor(96, 30, 26) : kRd) : lv == 1 ? kAm : kCy; }
QColor valueTone(int lv) { return lv >= 2 ? (blinkOff() ? QColor(128, 52, 46) : QColor(255, 106, 90)) : lv == 1 ? QColor(255, 200, 90) : kWh; }
QColor labelTone(int lv) { return lv >= 2 ? (blinkOff() ? QColor(128, 52, 46) : QColor(255, 106, 90)) : lv == 1 ? QColor(255, 200, 90) : kLbl; }
QColor dimTone(int lv) { return lv >= 2 ? QColor(48, 22, 20) : lv == 1 ? QColor(46, 36, 16) : kCellDim; }
QColor edgeTone(int lv) { return lv >= 2 ? (blinkOff() ? QColor(64, 26, 24) : QColor(150, 52, 46)) : lv == 1 ? QColor(120, 96, 44) : kEdge; }
int hiLevel(double v, double caution, double critical) { return v >= critical ? 2 : v >= caution ? 1 : 0; }
int loLevel(double v, double caution, double critical) { return v <= critical ? 2 : v <= caution ? 1 : 0; }
QColor mix(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor(int(a.red() + (b.red() - a.red()) * t), int(a.green() + (b.green() - a.green()) * t), int(a.blue() + (b.blue() - a.blue()) * t));
}

void glowPath(QPainter& p, const QPainterPath& path, const QColor& c, double w, Qt::PenCapStyle cap = Qt::FlatCap) {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(alpha(c, 40), w + 6, Qt::SolidLine, cap, Qt::MiterJoin)); p.drawPath(path);
    p.setPen(QPen(alpha(c, 85), w + 2.5, Qt::SolidLine, cap, Qt::MiterJoin)); p.drawPath(path);
    p.setPen(QPen(c, w, Qt::SolidLine, cap, Qt::MiterJoin)); p.drawPath(path);
}
void glowLine(QPainter& p, QPointF a, QPointF b, const QColor& c, double w) { QPainterPath l; l.moveTo(a); l.lineTo(b); glowPath(p, l, c, w); }
void glowText(QPainter& p, const QRectF& r, int flags, const QString& s, const QFont& f, const QColor& c) {
    p.setFont(f);
    p.setPen(alpha(c, 55));
    for (QPointF o : {QPointF(-1.2, 0), QPointF(1.2, 0), QPointF(0, -1.2), QPointF(0, 1.2)}) p.drawText(r.translated(o), flags, s);
    p.setPen(c);
    p.drawText(r, flags, s);
}
// The largest bold mono size up to px at which s fits in width w (never below 60%)
QFont fitFont(const QString& s, int px, double w, bool bold = true) {
    int f = px;
    while (f > px * 0.6 && QFontMetricsF(mono(f, bold)).horizontalAdvance(s) > w) --f;
    return mono(f, bold);
}
QPolygonF chamfer(const QRectF& r, double k) {
    return QPolygonF({QPointF(r.left() + k, r.top()), QPointF(r.right() - k, r.top()), QPointF(r.right(), r.top() + k), QPointF(r.right(), r.bottom() - k),
                      QPointF(r.right() - k, r.bottom()), QPointF(r.left() + k, r.bottom()), QPointF(r.left(), r.bottom() - k), QPointF(r.left(), r.top() + k)});
}
QPolygonF chamfer2(const QRectF& r, double k) {   // top right and bottom left cut, the other two square
    return QPolygonF({r.topLeft(), QPointF(r.right() - k, r.top()), QPointF(r.right(), r.top() + k), r.bottomRight(),
                      QPointF(r.left() + k, r.bottom()), QPointF(r.left(), r.bottom() - k)});
}

} // namespace sty

// HUD plates in the screens' look: a translucent dark chamfered ground, a faint edge and lit corner brackets in the
// plate's colour (cyan for our own numbers, red for a hostile's)
void hudPlate(QPainter& p, const QRectF& r, int alphaFill, const QColor& edge) {
    const double k = std::min(7.0, r.height() / 4), L = std::min(14.0, r.width() / 4), D = std::min(8.0, r.height() / 3);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(4, 10, 14, alphaFill));
    p.drawPolygon(sty::chamfer(r, k));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(sty::alpha(edge, 70), 1));
    p.drawPolygon(sty::chamfer(r, k));
    QPainterPath b;
    b.moveTo(r.left(), r.top() + k + D); b.lineTo(r.left(), r.top() + k); b.lineTo(r.left() + k, r.top()); b.lineTo(r.left() + k + L, r.top());
    b.moveTo(r.right() - k - L, r.top()); b.lineTo(r.right() - k, r.top()); b.lineTo(r.right(), r.top() + k); b.lineTo(r.right(), r.top() + k + D);
    b.moveTo(r.right(), r.bottom() - k - D); b.lineTo(r.right(), r.bottom() - k); b.lineTo(r.right() - k, r.bottom()); b.lineTo(r.right() - k - L, r.bottom());
    b.moveTo(r.left() + k + L, r.bottom()); b.lineTo(r.left() + k, r.bottom()); b.lineTo(r.left(), r.bottom() - k); b.lineTo(r.left(), r.bottom() - k - D);
    p.setPen(QPen(sty::alpha(edge, 220), 1.6, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    p.drawPath(b);
}

struct Row { QString k, v; QColor col = kText; };

void rows(QPainter& p, const QRectF& area, const std::vector<Row>& rs, int px, double lh) {
    p.setFont(mono(px));
    for (size_t i = 0; i < rs.size(); ++i) {
        const QRectF rr(area.left(), area.top() + i * lh, area.width(), lh);
        p.setPen(kDim);
        p.drawText(rr, Qt::AlignLeft | Qt::AlignVCenter, rs[i].k);
        p.setPen(rs[i].col);
        p.drawText(rr, Qt::AlignRight | Qt::AlignVCenter, rs[i].v);
    }
}

// Jupiter and the moons: a marker with name and range where each is on screen; the navigation target in cyan.
void drawBodyMarkers(QPainter& p, const HudContext& c) {
    const World& w = *c.world;
    const Projector pr{c};
    for (int b = 0; b < kBodyCount; ++b) {
        const Vec3 bp = w.bodyPos(b);
        const double range = norm(bp - c.camPos);
        QPointF sp;
        if (range < kBodyInfo[b].radius * 1.5 || !pr.toScreen(bp, sp)) continue;
        const bool tgt = b == c.navTarget;
        const QColor col = tgt ? kCyan : sty::alpha(kHudSub, 200);
        const double s = tgt ? 7 : 5;
        const QRectF mk(sp.x() - s * 0.8, sp.y() - s * 0.8, s * 1.6, s * 1.6);
        // A body's square is drawn with its name, or alone for the navigation target; never on the reticle or a readout.
        // (An orphan square near the aim read as a fourth reticle tick, or a contact)
        auto marker = [&]() {
            if (takenHit(mk.adjusted(-4, -4, 4, 4))) return;
            p.setPen(QPen(col, tgt ? 1.6 : 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawRect(mk);   // a square: diamonds mean the coilgun
        };
        // No name over the gunsight: within 90 px of the centre only the target's marker is drawn
        if (std::hypot(sp.x() - c.size.width() / 2.0, sp.y() - c.size.height() / 2.0) < 90) { if (tgt) marker(); continue; }
        // In the cockpit, nothing is written over the console and coaming: below about 30 deg under the pod's horizon
        // the line of sight ends on the interior, not on glass
        if (c.cockpit) {
            const Vec3 dp = w.ship.qPod.conj().rotate(normalized(bp - c.camPos));
            if (dp.y < -0.5) { if (tgt) marker(); continue; }
        }
        const QString text = QString("%1  %2").arg(kBodyInfo[b].name, fmtDist(range - kBodyInfo[b].radius));
        QPointF at(sp.x() + s + 4, sp.y() - 9);   // above the marker's line, off a frame member
        QRectF r = textRect(at, text, kFine, tgt);
        if (r.right() > c.size.width() - 4) { at.setX(sp.x() - s - 4 - (r.width() - 6)); r = textRect(at, text, kFine, tgt); }   // flip left, never cut off
        if (takenHit(r.adjusted(-6, -6, 6, 6))) { if (tgt) marker(); continue; }   // a readout, warning or arrow is there (or nearly)
        marker();
        g_taken.push_back(r);
        p.setFont(mono(kFine, tgt));
        p.setPen(col);
        p.drawText(at, text);
    }
    const QPointF mid(c.size.width() / 2.0, c.size.height() / 2.0);
    // Off screen: pin to the edge, pointing the way to turn
    auto edge = [&](QPointF sp) {
        const QPointF d = sp - mid;
        const double sx = (c.size.width() / 2.0 - 40) / std::max(1e-6, std::fabs(d.x())), sy = (c.size.height() / 2.0 - 40) / std::max(1e-6, std::fabs(d.y()));
        return mid + d * std::min(sx, sy);
    };
    // Where the navigation target will be when we arrive (about Jupiter)
    if (c.hasIntercept) {
        QPointF sp;
        if (pr.toScreen(c.intercept, sp)) {
            p.setPen(QPen(kCyan, 1.2, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(QPolygonF{{sp.x(), sp.y() - 10}, {sp.x() + 10, sp.y()}, {sp.x(), sp.y() + 10}, {sp.x() - 10, sp.y()}});
            p.setFont(mono(kFine));
            p.setPen(kCyan);
            p.drawText(QPointF(sp.x() + 14, sp.y() + 16), QString("%1 AT ARRIVAL  %2 h").arg(QString(kBodyInfo[c.navTarget].name).toUpper()).arg(c.interceptIn / 3600, 0, 'f', 1));
        }
    }
    // Flight director: thrust this way (aim here and hold W until the delta-v runs out)
    if (norm(c.cueDir) > 0.5) {
        QPointF sp;
        const bool on = pr.toScreen(c.camPos + c.cueDir * 1e7, sp);
        const QColor col(255, 120, 230);
        p.setBrush(Qt::NoBrush);
        p.setFont(mono(kFine, true));
        if (on) {
            p.setPen(QPen(col, 2.0));
            p.drawEllipse(sp, 14.0, 14.0);
            p.drawLine(sp + QPointF(-22, 0), sp + QPointF(-8, 0)); p.drawLine(sp + QPointF(8, 0), sp + QPointF(22, 0));
            p.drawLine(sp + QPointF(0, -22), sp + QPointF(0, -8)); p.drawLine(sp + QPointF(0, 8), sp + QPointF(0, 22));
            p.setPen(col);
            p.drawText(QPointF(sp.x() + 26, sp.y() - 8), QString("BURN  %1 m/s").arg(c.cueDv, 0, 'f', 0));
        } else {
            const QPointF e = edge(sp);
            const QPointF dir = (e - mid) / std::max(1e-6, std::hypot(e.x() - mid.x(), e.y() - mid.y()));
            const QPointF n(-dir.y(), dir.x());
            p.setPen(QPen(col, 2.0));
            p.setBrush(col);
            p.drawPolygon(QPolygonF{e + dir * 14, e - dir * 6 + n * 9, e - dir * 6 - n * 9});
            p.setBrush(Qt::NoBrush);
            p.setPen(col);
            p.drawText(e - dir * 30 + QPointF(-40, 4), QString("BURN %1").arg(c.cueDv, 0, 'f', 0));
        }
    }
}

void panel(QPainter& p, QPointF topLeft, double width, const QString& title, const std::vector<Row>& rs) {
    const double lh = 19, h = 30 + rs.size() * lh + 6;
    const QRectF r(topLeft, QSizeF(width, h));
    p.setPen(QColor(39, 48, 58));
    p.setBrush(kPanel);
    p.drawRoundedRect(r, 5, 5);
    p.setBrush(Qt::NoBrush);
    p.setFont(mono(kFine, true));
    p.setPen(kCyan);
    p.drawText(r.adjusted(10, 7, -10, 0), Qt::AlignLeft | Qt::AlignTop, title);
    rows(p, QRectF(r.left() + 10, r.top() + 28, width - 20, rs.size() * lh), rs, kFine, lh);
}

void bar(QPainter& p, const QRectF& r, double frac, const QColor& col) {
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(20, 33, 42));
    p.drawRect(r);
    p.setBrush(col);
    p.drawRect(QRectF(r.left(), r.top(), r.width() * std::clamp(frac, 0.0, 1.0), r.height()));
    p.setBrush(Qt::NoBrush);
}

// --- Shared data ----------------------------------------------------------------------------------
struct Orbit { QString body; double alt, speed; QString peri, apo; bool periLow; };
Orbit orbitOf(const World& w) {   // about the dominant body (the moon whose sphere of influence we're in, else Jupiter)
    const World::OrbitInfo i = w.orbitAbout(w.ship.pos, w.ship.vel);
    Orbit o{kBodyInfo[i.body].name, i.altitude / 1000, i.speed / 1000, fmtDist(i.periAlt), i.escaping ? QString("escape") : fmtDist(i.apoAlt), i.periAlt < 0};
    return o;
}

double battleTimer(const Ship& s) {
    return s.tel.waste > s.spec->bodyReject ? (s.spec->heatMax - s.heat) / (s.tel.waste - s.spec->bodyReject) : INFINITY;
}

int jetsFiring(const Ship& s) { int n = 0; for (double lv : s.tel.rcsLevel) n += lv > 0.03; return n; }

std::vector<Row> systemsRows(const Ship& s) {
    const Telemetry& t = s.tel;
    QString drive = "idle", gov = "—";
    QColor dcol = kText;
    if (t.burning) { drive = QString("BURN %1%").arg(fmt(t.throttle * 100, 0)); dcol = kAmber;
                     gov = t.throttle < 0.999 ? QString::fromStdString(t.govAxis) + " limit" : "full thrust"; }
    else if (t.hasCmd) { drive = QString("aligning %1°").arg(fmt(t.alignErrDeg, 0)); dcol = kCyan; }
    const int jets = jetsFiring(s);
    // The HUD's words (RDY, CHG n s, ALIGN, EMPTY), so the screen confirms the HUD rather than translating it
    const bool empty = !s.ammo.empty() && ammoLeft(s) == 0;
    // No countdown here: the screens refresh at 10 Hz, so a number would disagree with the one at the aim
    const QString coil = empty ? QString("EMPTY") : t.coilAligning ? QString("ALIGN") : s.coilCooldown > 0 ? QString("CHG") : QString("RDY");
    std::vector<Row> rows{
        {s.ammo.size() == 2 ? "Coilgun L | R" : "Coilgun", s.ammo.empty() ? QString("none") : QString("%1  %2").arg(ammoText(s, "|")).arg(coil),
         empty ? kWarn : t.coilAligning ? kAmber : s.coilCooldown > 0 ? kDim : kText},
        {"Main drives", drive, dcol},
        {"G-limiter", gov},
        {"RCS jets firing", QString::number(jets), jets ? kAmber : kText},
        {"Exhaust vel [PgUp/Dn]", fmt(s.exhaustVel / 1000, 0) + " km/s"},
        {"Max accel", fmt(s.maxAccel() / env::kG0, 1) + " g"},
        {"Propellant", fmt(s.prop / 1000, 2) + " t", s.prop < 800 ? kWarn : kText},
        {"Δv left", fmt(s.deltaV() / 1000, 1) + " km/s"},
        {"Heat sink", fmt(100 * s.heat / s.spec->heatMax, 0) + " %", s.heat >= 0.9 * s.spec->heatMax ? kWarn : kText},   // one rule everywhere: amber from 70%, red from 90%
        {"Radiators [G]", s.radExt > 0.98 ? "OUT" : s.radExt < 0.02 ? "STOWED" : "moving", s.radExt < 0.02 ? kAmber : kText},
        {"Battle timer (stowed)", fmtTime(battleTimer(s))},
    };
    // The lock (Z) holds a gimballed pod or a turret forward; a fixed hull has nothing to lock.
    if (s.spec->control != ControlStyle::Fixed)
        rows.insert(rows.begin() + 1, Row{s.spec->control == ControlStyle::Turret ? "Turret [Z]" : "Gimbal [Z]",
                                          t.gimbalLocked ? QString("LOCKED forward") : QString("free"), t.gimbalLocked ? kAmber : kText});
    return rows;
}

// The velocity reference as shown: with nothing locked the "target" frame is the ship itself (always 0 m/s), so the
// speed is shown against the body we orbit instead
RefFrame shownRef(const World& w, RefFrame ref) { return ref == RefFrame::Target && !w.remote(w.focusId) ? RefFrame::IoCentered : ref; }
Row velocityRow(const World& w, RefFrame ref) {
    const RefFrame r = shownRef(w, ref);
    const QString v = fmt(norm(w.relativeVelocity(r)), 1) + " m/s";
    return r == ref ? Row{"Rel. velocity", v} : Row{"Speed vs " + refFrameName(r, &w), v};
}

QString focusName(const World& w) {
    const RemoteShip* r = w.remote(w.focusId);
    return r ? QString::fromStdString(r->name).toUpper() : QString("—");
}

// The target rows show the combat target when one is selected, else the navigation target (a body).
std::vector<Row> navRows(const World& w, RefFrame ref) {
    const Ship& s = w.ship;
    const Orbit o = orbitOf(w);
    const bool nav = !w.focusValid() && w.navBody >= 0;
    const double g = w.heightAboveGround(s.pos);
    return {
        {"Hull", QString("%1 %").arg(fmt(w.self.health, 0)), w.self.health < 30 ? kWarn : kText},
        {"Target", nav ? QString(kBodyInfo[w.navBody].name) : focusName(w), nav ? kCyan : w.focusNeutral() ? kNeutral : w.focusFriendly() ? QColor(110, 235, 140) : kRed},
        {"Target range", w.focusValid() ? fmtDist(norm(w.focusPos() - s.pos))
                         : nav ? fmtDist(norm(w.bodyPos(w.navBody) - s.pos) - kBodyInfo[w.navBody].radius) : QString("—")},
        {"Reference [V]", refFrameName(ref, &w), kCyan},
        velocityRow(w, ref),
        {"Altitude (" + o.body + ")", fmtDist(o.alt * 1000)},
        {"Above ground", g < 100e3 ? fmtDist(g) : QString("—"), g < 1000 ? kWarn : kText},
        {"Orbital speed", fmt(o.speed, 3) + " km/s"},
        {"Periapsis", o.peri, o.periLow ? kWarn : kText},
        {"Apoapsis", o.apo},
        {"Kills / deaths", QString("%1 / %2").arg(w.self.kills).arg(w.self.deaths)},
    };
}

// Points on a hull's surface, from its inHull test, for the schematic of any ship (once per hull: about 80^3 lookups).
static const std::vector<Vec3>& hullPoints(const ShipSpec& spec) {
    static std::map<const ShipSpec*, std::vector<Vec3>> cache;
    auto [it, fresh] = cache.try_emplace(&spec);
    if (!fresh || !spec.inHull || spec.boundRadius <= 0) return it->second;
    constexpr int n = 40;
    const double h = spec.boundRadius / n;
    auto in = [&](int i, int j, int l) { return spec.inHull({i * h, j * h, l * h}, 0.0); };
    std::vector<Vec3> pts;
    for (int i = -n; i <= n; ++i)
        for (int j = -n; j <= n; ++j)
            for (int l = -n; l <= n; ++l)
                if (in(i, j, l) && (!in(i + 1, j, l) || !in(i - 1, j, l) || !in(i, j + 1, l) || !in(i, j - 1, l) || !in(i, j, l + 1) || !in(i, j, l - 1)))
                    pts.push_back({i * h, j * h, l * h});
    const size_t keep = 2500, stride = std::max<size_t>(1, pts.size() / keep);
    for (size_t i = 0; i < pts.size(); i += stride) it->second.push_back(pts[i]);
    return it->second;
}

void drawBodyDiagram(QPainter& p, const Ship& s, const QRectF& area, const QColor& tint = QColor(175, 185, 195)) {
    using namespace metis;
    const bool metisHull = s.spec->id == "metis";
    const Quat toPod = s.qPod.conj() * s.q;   // body -> pod frame
    const QPointF ctr = area.center();
    // Scale: the Metis's drawing is laid out for 21 m across; other hulls fit their bounding sphere.
    const double span = metisHull ? 15.0 : 1.7 * std::max(1.0, s.spec->boundRadius);   // fills the screen; the arms may clip at full gimbal
    const double k = std::min(area.width(), area.height()) / span, mark = span / 21.0 * 5.0;   // mark: THRUST and AIM line length, m
    auto P = [&](const Vec3& b) {
        const Vec3 v = toPod.rotate(b);
        return QPointF(ctr.x() - v.x * k, ctr.y() - (0.87 * v.z + 0.5 * v.y) * k);
    };
    p.save();
    p.setClipRect(area);
    p.setRenderHint(QPainter::Antialiasing);
    if (!metisHull) {
        QPolygonF dots;
        for (const Vec3& v : hullPoints(*s.spec)) dots << P(v);
        QColor dc = tint; dc.setAlpha(140);
        p.setPen(QPen(dc, 2.6));
        p.drawPoints(dots);
    } else {
        auto arm = [&](double th0, double th1) {
            QPolygonF poly;
            for (double th = th0; th <= th1 + 1e-6; th += 5) {
                const double a = th * kDeg, ro = crescentOuter(th);
                poly << P({ro * std::cos(a), 0, ro * std::sin(a)});
            }
            for (double th = th1; th >= th0 - 1e-6; th -= 5) poly << P({kRin * std::cos(th * kDeg), 0, kRin * std::sin(th * kDeg)});
            p.drawPolygon(poly);
        };
        p.setPen(QPen(tint, 2.4));
        p.setBrush(QColor(tint.red() / 2, tint.green() / 2, tint.blue() / 2, 90));
        arm(kArcStartDeg, -90 - kArcGapDeg);
        arm(-90 + kArcGapDeg, kArcEndDeg);
        p.setBrush(Qt::NoBrush);
        QPolygonF ring;
        for (int i = 0; i <= 48; ++i) { const double a = i * 2 * kPi / 48; ring << P({kSightRingR * std::cos(a), kSightRingR * std::sin(a), kSightRingZ}); }
        p.drawPolyline(ring);
        for (double sx : {-1.0, 1.0}) {
            p.setPen(QPen(tint.darker(110), 3));
            p.drawLine(P({sx * kNacelleX, 0, 2.9}), P({sx * kNacelleX, 0, -2.4}));
            if (s.radExt > 0.05) {
                const double x0 = sx * kRadEmitterX, x1 = sx * (kRadEmitterX + kRadLength * s.radExt);
                p.setPen(QPen(QColor(255, 120, 50, 200), 1));
                p.drawPolyline(QPolygonF() << P({x0, kRadEmitterY, -1.7}) << P({x1, kRadEmitterY, -1.7}) << P({x1, kRadEmitterY, 1.7})
                                           << P({x0, kRadEmitterY, 1.7}) << P({x0, kRadEmitterY, -1.7}));
            }
        }
    }
    if (s.tel.burning)
        for (const Vec3& d : s.spec->drives) { p.setPen(QPen(kAmber, 3)); p.drawLine(P(d), P(d + Vec3{0, 0, -(2.5 + 3 * s.tel.throttle) * mark / 5})); }
    const auto& th = s.spec->rcs;
    for (size_t i = 0; i < th.size() && i < s.tel.rcsLevel.size(); ++i) {
        const double lv = s.tel.rcsLevel[i];
        if (lv > 0.03) {
            p.setPen(QPen(kAmber, 2));
            p.drawLine(P(th[i].pos), P(th[i].pos - th[i].force * (0.6 + 1.8 * lv) * mark / 5));
            p.setBrush(kAmber);
            p.drawEllipse(P(th[i].pos), 2.5 + 2 * lv, 2.5 + 2 * lv);
            p.setBrush(Qt::NoBrush);
        }
    }
    p.setPen(QPen(kCyan, 2));
    const QPointF tz = P({0, 0, 1.1 * mark});
    p.drawLine(P({0, 0, 0}), tz);
    label(p, tz + QPointF(-50, 12), "THRUST", kCyan, 10);   // left of its line: AIM is to the right of the aim line
    p.setPen(QPen(kAmber, 2));
    const double podR = metisHull ? kPodR : s.spec->podRadius;
    if (podR > 0 && s.spec->control != ControlStyle::Fixed) p.drawEllipse(ctr, podR * k, podR * k * 0.9);
    p.drawLine(ctr, ctr + QPointF(0, -mark * 0.87 * k));
    label(p, ctr + QPointF(5, -mark * 0.87 * k + 2), "AIM", kAmber, 10);
    p.restore();
}

// The ship map (design note "The ship map"): the hull from above, nose up, holding still, drawn from the ship file's
// components in their order; the pod, its guns and the gimbal turn inside it with the pod's attitude. Live: the water
// in the tanks, coilgun rounds, the drives' flames, the RCS jets firing, the radiators, and the aim. Each component's
// loops are one even-odd path (the cores' and nozzles' inner loops are openings). Returns false when the hull has no
// map, so the caller can draw the older diagram.
bool drawShipMap(QPainter& p, const HudContext& c, const QRectF& area, const QColor& tint) {
    using namespace sty;
    const asset::ShipModel* m = c.shipModel;
    if (!m || m->def->components.empty()) return false;
    const Ship& s = c.world->ship;
    const auto& comps = m->def->components;
    // Each component moves as its first node's group does between the rest pose and now, with only the pod's joints
    // set from the ship (the boom is drawn where it stows; the radiators as drawn)
    std::vector<double> ch = m->defaults();
    std::vector<QMatrix4x4> rest, now;
    m->pose(QMatrix4x4(), ch, rest);
    const Quat rel = s.q.conj() * s.qPod;
    auto set = [&](const char* name, double v) { const int i = m->channelIndex(name); if (i >= 0) ch[size_t(i)] = v; };
    if (s.spec->control == ControlStyle::Turret) {
        const Vec3 d = rel.rotate({0, 0, 1});
        set("turret.yaw", std::atan2(d.x, d.z) / kDeg);
        set("turret.pitch", -std::atan2(d.y, std::hypot(d.x, d.z)) / kDeg);
    } else {
        const Vec3 g = eulerXYZ(rel);
        set("gimbal.pitch", g.x / kDeg); set("gimbal.yaw", g.y / kDeg); set("gimbal.roll", g.z / kDeg);
    }
    m->pose(QMatrix4x4(), ch, now);
    auto nodeInfo = [&](const QString& id) -> const asset::ShipModel::NodeInfo* {
        for (const auto& n : m->nodes) if (n.id == id) return &n;
        return nullptr;
    };
    std::vector<QMatrix4x4> move(comps.size());
    for (size_t i = 0; i < comps.size(); ++i) {
        if (comps[i].nodes.isEmpty() || comps[i].kind == "boom") continue;
        const auto* n = nodeInfo(comps[i].nodes.first());
        if (!n || size_t(n->group) >= now.size()) continue;
        // Flat top-down outlines can't tip over, so the map turns them only in its plane: to the heading their part
        // now has, about its node, moved to where that node now is (the aim line shows the pod's true direction)
        const QMatrix4x4 M = now[size_t(n->group)] * rest[size_t(n->group)].inverted();
        const QVector3D o = (rest[size_t(n->group)] * n->inGroup).map(QVector3D()), o2 = M.map(o);
        QVector3D f = M.mapVector({0, 0, 1});
        if (std::hypot(f.x(), f.z()) < 0.3f) { const QVector3D r = M.mapVector({1, 0, 0}); f = QVector3D(-r.z(), 0, r.x()); }   // nose up or down: the right side's heading
        const float turn = float(std::atan2(f.x(), f.z()) / kDeg);
        QMatrix4x4 T;
        T.translate(o2.x(), 0, o2.z());
        T.rotate(turn, 0, 1, 0);
        T.translate(-o.x(), 0, -o.z());
        move[i] = T;
    }
    // Fit the whole map, at rest, into the area: nose up, the ship's left (+x) on the left
    QRectF box;
    for (const auto& cp : comps) for (const auto& loop : cp.outline) for (const QPointF& q : loop) box = box.isNull() ? QRectF(q, QSizeF(1e-6, 1e-6)) : box.united(QRectF(q, QSizeF(1e-6, 1e-6)));
    const double k = std::min(area.width() / box.width(), area.height() / box.height()) * 0.96;
    const QPointF ctr = area.center(), mid = box.center();
    auto S = [&](double x, double z) { return QPointF(ctr.x() - (x - mid.x()) * k, ctr.y() - (z - mid.y()) * k); };
    auto SV = [&](const Vec3& v) { return S(v.x, v.z); };
    p.save();
    p.setClipRect(area);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor water(70, 140, 220);
    const double radLoad = std::min(1.0, (s.heat > 0 ? s.tel.reject : s.tel.waste) / std::max(1.0, s.tel.reject));   // as the renderer's sheets
    const double wf = s.spec->propMax > 0 ? std::clamp(s.prop / s.spec->propMax, 0.0, 1.0) : 0;
    QPointF podAt = S(0, 0);
    for (size_t i = 0; i < comps.size(); ++i) {
        const auto& cp = comps[i];
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        for (const auto& loop : cp.outline) {
            QPolygonF poly;
            for (const QPointF& q : loop) { const QVector3D v = move[i].map(QVector3D(float(q.x()), 0, float(q.y()))); poly << S(v.x(), v.z()); }
            poly << poly.first();
            path.addPolygon(poly);
        }
        QColor fill = tint, edge = tint;
        fill.setAlpha(cp.kind == "structure" || cp.kind == "gimbal" ? 28 : 55);
        if (cp.kind == "radiator") {   // glowing with the load when out; dim when stowed
            fill = s.radExt > 0.98 ? QColor(255, 120, 50, 60 + int(120 * std::clamp(radLoad, 0.0, 1.0))) : QColor(255, 120, 50, 25);
            edge = s.radExt > 0.98 ? QColor(255, 140, 70) : QColor(255, 140, 70, 110);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawPath(path);
        if (cp.kind == "tank") {   // the water, from the back of the tank up to its level
            const QRectF b = path.boundingRect();
            p.save();
            p.setClipPath(path, Qt::IntersectClip);
            p.fillRect(QRectF(b.left(), b.bottom() - b.height() * wf, b.width(), b.height() * wf), alpha(water, 200));
            p.restore();
        }
        p.setPen(QPen(edge, 1.3));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        if (cp.kind == "cockpit") podAt = path.boundingRect().center();
        const char* tag = cp.kind == "core" ? "CORE" : cp.kind == "life_support" ? "LIFE" : cp.kind == "boom" ? "BOOM" : nullptr;
        if (tag) {
            p.setFont(mono(9, true));
            const QRectF b = path.boundingRect();
            const QRectF t(b.center().x() - 20, b.center().y() - 7, 40, 14);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(8, 16, 22, 210));
            p.drawRect(t.adjusted(6, 1, -6, -1));
            p.setPen(kWh);
            p.drawText(t, Qt::AlignCenter, tag);
        }
    }
    // The coilguns' rounds, above each muzzle
    p.setFont(mono(11, true));
    for (size_t i = 0; i < s.spec->coilguns.muzzles.size() && i < s.ammo.size(); ++i) {
        const QPointF q = SV(s.spec->coilguns.muzzles[i]);
        p.setPen(s.ammo[i] == 0 ? kRd : kWh);
        p.drawText(QRectF(q.x() - 20, q.y() - 20, 40, 14), Qt::AlignCenter, QString::number(s.ammo[i]));
    }
    // Drives burning: a flame behind each, as long as the throttle
    if (s.tel.burning)
        for (const Vec3& d : s.spec->drives) {
            const QPointF a = SV(d), b = SV(d + Vec3{0, 0, -(1.5 + 3.0 * s.tel.throttle)});
            QLinearGradient g(a, b);
            g.setColorAt(0, QColor(230, 245, 255, 230));
            g.setColorAt(1, QColor(120, 200, 255, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawPolygon(QPolygonF() << a + QPointF(-0.7 * k, 0) << a + QPointF(0.7 * k, 0) << b);
        }
    // RCS jets firing
    const auto& th = s.spec->rcs;
    for (size_t i = 0; i < th.size() && i < s.tel.rcsLevel.size(); ++i) {
        const double lv = s.tel.rcsLevel[i];
        if (lv < 0.03) continue;
        const QPointF a = SV(th[i].pos), b = SV(th[i].pos - th[i].force * (0.5 + 1.5 * lv));
        p.setPen(QPen(kAmber, 2));
        p.drawLine(a, b);
        p.setBrush(kAmber);
        p.drawEllipse(a, 2 + 1.5 * lv, 2 + 1.5 * lv);
    }
    // The aim: from the pod along its nose, seen from above (short when the pod looks up or down)
    const Vec3 fwd = rel.rotate({0, 0, 1});
    const double L = 0.32 * std::min(area.width(), area.height());
    const QPointF tip = podAt + QPointF(-fwd.x, -fwd.z) * L;
    p.setPen(QPen(kAmber, 2));
    p.drawLine(podAt, tip);
    const double ang = std::atan2(tip.y() - podAt.y(), tip.x() - podAt.x());
    if (std::hypot(fwd.x, fwd.z) > 0.15)
        p.drawPolygon(QPolygonF() << tip << tip - QPointF(std::cos(ang - 0.4), std::sin(ang - 0.4)) * 9 << tip - QPointF(std::cos(ang + 0.4), std::sin(ang + 0.4)) * 9);
    p.setBrush(kWh);
    p.setPen(Qt::NoPen);
    p.drawEllipse(podAt, 3, 3);
    label(p, tip + QPointF(6, 4), "AIM", kAmber, 10);
    p.setFont(mono(10));
    p.setPen(kSub);
    p.drawText(QRectF(area.left() + 2, area.top(), 20, 14), Qt::AlignLeft, "L");
    p.drawText(QRectF(area.right() - 22, area.top(), 20, 14), Qt::AlignRight, "R");
    p.restore();
    return true;
}

constexpr double kHintShown = 15, kHintFade = 2;   // s of wall clock: the controls hint, then its fade

QString statusText(const HudContext& c) {
    const World& w = *c.world;
    const Telemetry& t = w.ship.tel;
    const double vmag = norm(w.relativeVelocity(c.ref));
    if (c.paused) return "PAUSED (P)";
    if (!w.self.alive) return w.authority ? QString("SHIP DESTROYED — respawning in %1 s").arg(fmt(std::max(0.0, w.self.respawnIn), 0))
                                          : QString("SHIP DESTROYED — respawning shortly");
    // The controls hint: only for the game's first moments (it fades out), anyone who plays games knows the rest from F1
    if (!c.captured) return c.wallClock < kHintShown + kHintFade ? "Click the view to take mouse control (aim). W/S/A/D/R/F thrust relative to your aim. F1: help  Esc: menu" : "";
    if (c.matching) return vmag > 0.2 ? QString("MATCHING VELOCITY with %1 — %2 m/s to go").arg(refFrameName(c.ref, c.world)).arg(fmt(vmag, 1))
                                      : QString("Velocity matched with %1").arg(refFrameName(c.ref, c.world));
    if (t.burning) return QString("BURNING — %1 g%2").arg(fmt(norm(t.accel) / env::kG0, 2))
                       .arg(t.throttle < 0.999 ? QString(" (limited to %1% by %2)").arg(fmt(t.throttle * 100, 0)).arg(QString::fromStdString(t.govAxis)) : QString());
    if (t.hasCmd) return QString("SWINGING THRUST BODY — %1° to align%2").arg(fmt(t.alignErrDeg, 0), t.rcsTranslating ? " (RCS also pushing)" : "");
    if (t.dry) return "PROPELLANT EXHAUSTED — no thrust, no RCS. Hold Backspace to eject";
    if (t.coilAligning) return "COILGUN — swinging the body onto your aim";
    return "";   // coasting: nothing to say
}

// A slim notched arrowhead centred on m, pointing along d (unit, screen space), len px long. Twice as long as it is wide,
// so its direction reads at a glance (a fat triangle read as pointing down whatever its rotation)
static QPolygonF steerArrow(QPointF m, QPointF d, double len) {
    const QPointF n(-d.y(), d.x());
    return QPolygonF{m + d * (len / 2), m - d * (len / 2) + n * (len * 0.32), m - d * (len * 0.22), m - d * (len / 2) - n * (len * 0.32)};
}

struct RLine { QString t; QColor col; int px; bool bold; double bar = -1, caution = -1; };   // bar: gauge fraction; caution: its amber tick
struct Readouts { QRectF left, right; std::vector<RLine> l, r; };
Readouts readoutLayout(const HudContext& c);

void drawMarkers(QPainter& p, const HudContext& c) {
    const World& w = *c.world;
    const Ship& s = w.ship;
    const Telemetry& t = s.tel;
    const Projector pr{c};
    const Vec3 pod = s.bodyOrigin();
    auto dirPoint = [&](const Vec3& d) { return pod + d * 4000.0; };
    QPointF sp, reticle;
    bool reticleOn = false;

    if (pr.toScreen(dirPoint(s.podForward()), sp)) {
        reticle = sp;
        reticleOn = true;
        g_taken.push_back(QRectF(sp - QPointF(54, 54), QSizeF(108, 108)));   // nothing prints on the reticle, its threat ring or heat arc
        // Heat at the aim: holding the trigger fills the heat sink, and at 100% the drive won't burn. From 70% a thin arc
        // on the ring at five o'clock grows clockwise with heat (60 deg at 70%, 120 at 100%), amber, red from 90%
        if (s.spec->heatMax > 0 && s.heat >= 0.7 * s.spec->heatMax) {
            // On its own ring (48 px, outside the threat arc's 40), on the right, over a faint track from five o'clock up to
            // one o'clock with a tick at 90%: it fills upward like a thermometer (one curving under the reticle read as a smile)
            const double hf = std::min(1.0, s.heat / s.spec->heatMax), span = 120 * (hf - 0.7) / 0.3;
            const QRectF ring(sp - QPointF(48, 48), QSizeF(96, 96));
            p.setPen(QPen(QColor(0, 0, 0, 150), 6, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(ring, -60 * 16, 120 * 16);
            p.setPen(QPen(QColor(255, 255, 255, 50), 3, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(ring, -60 * 16, 120 * 16);
            p.setPen(QPen(hf >= 0.9 ? QColor(255, 64, 50) : kAmber, 3, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(ring, -60 * 16, int(std::max(4.0, span) * 16));
            const double ta = (-60 + 80) * kDeg;   // the 90% tick
            p.setPen(QPen(QColor(255, 255, 255, 140), 1.5));
            p.drawLine(sp + QPointF(std::cos(ta), -std::sin(ta)) * 44, sp + QPointF(std::cos(ta), -std::sin(ta)) * 53);
        }
        p.setPen(QPen(t.inhibit ? kWarn : kAmber, 2));
        p.drawEllipse(sp, 14, 14);
        p.drawLine(sp + QPointF(-30, 0), sp + QPointF(-18, 0));
        p.drawLine(sp + QPointF(18, 0), sp + QPointF(30, 0));
        p.drawLine(sp + QPointF(0, -30), sp + QPointF(0, -18));
        // Level with the reticle, to its left (DRIVES sits right): nothing in the band below it, where the fire rises
        // The captions teach the two markers in the first moments, then fade (ui.marker_labels keeps them); BLOCKED always shows
        if (t.inhibit) label(p, sp + QPointF(-66, 18), "BLOCKED", kWarn, kFine);
        else if (c.markerLabels > 0) label(p, sp + QPointF(-66, 18), "AIM", faded(kAmber, c.markerLabels), kFine);
    }
    // The drives' marker is a chevron (filled while burning): diamonds mean the coilgun's lead
    auto chevron = [&](QPointF at, double r, bool filled, const QColor& col, Qt::PenStyle style) {
        const QPolygonF v{at + QPointF(-r, r * 0.6), at + QPointF(0, -r * 0.6), at + QPointF(r, r * 0.6), at + QPointF(0, r * 0.1)};
        p.setPen(QPen(col, 2, style));
        p.setBrush(filled ? QBrush(col) : Qt::NoBrush);
        p.drawPolygon(v);
        p.setBrush(Qt::NoBrush);
    };
    if (pr.toScreen(dirPoint(s.bodyForward()), sp)) {
        chevron(sp, 8, t.burning, kCyan, Qt::SolidLine);
        // Beside the marker, level with it: above are the cockpit readouts, below is the band the fire rises through
        if (c.markerLabels > 0) label(p, sp + QPointF(30, 18), t.burning ? "DRIVES (burning)" : "DRIVES", faded(kCyan, c.markerLabels), kFine);
    } else {
        edgeArrow(p, c.size, sp, kCyan, "DRIVES");
    }
    if (t.hasCmd && !t.burning) {
        if (pr.toScreen(dirPoint(t.thrustCmdWorld), sp)) {
            chevron(sp, 11, false, kCyan, Qt::DashLine);
            label(p, sp + QPointF(14, -8), "COMMANDED", kCyan, kFine);
        } else {
            edgeArrow(p, c.size, sp, kCyan, "CMD");
        }
    }
    // Velocity markers: reference information, not cues, so near-white outlines (green meant allies too), and only once
    // the speed means something: shown above 5 m/s, hidden below 3 (at walking pace they swing with every small burn).
    // Never over the reticle: within 30 px of the aim they're not drawn, out to 60 px only faintly and unlabelled
    const Vec3 vrel = w.relativeVelocity(c.ref);
    const double vmag = norm(vrel);
    static bool velShown = false;
    velShown = vmag > (velShown ? 3.0 : 5.0);
    if (velShown) {
        const Vec3 vd = vrel / vmag;
        const QColor vc(216, 222, 228, 215);
        auto nearAim = [&](QPointF q) { return reticleOn ? std::hypot(q.x() - reticle.x(), q.y() - reticle.y()) : 1e9; };
        auto glyph = [&](QPointF q, bool pro, const QString& text) {
            const double d = nearAim(q);
            if (d < 30) return;
            p.setPen(QPen(d < 60 ? faded(vc, 0.4) : vc, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(q, 7, 7);
            if (pro) {
                p.drawLine(q + QPointF(-7, 0), q + QPointF(-12, 0));
                p.drawLine(q + QPointF(7, 0), q + QPointF(12, 0));
                p.drawLine(q + QPointF(0, -7), q + QPointF(0, -12));
            } else {
                p.drawLine(q + QPointF(-5, -5), q + QPointF(5, 5));
                p.drawLine(q + QPointF(-5, 5), q + QPointF(5, -5));
            }
            if (d >= 60) label(p, q + QPointF(14, 4), text, faded(vc, 0.85), kFine);
        };
        if (pr.toScreen(dirPoint(vd), sp)) glyph(sp, true, QString("PRO %1 m/s").arg(fmt(vmag, 0)));
        else {   // off screen: a hollow caret at the edge, no word (filled arrows are for threats)
            const QPointF ctr(c.size.width() / 2.0, c.size.height() / 2.0);
            QPointF d = sp - ctr;
            const double len = std::hypot(d.x(), d.y());
            d = len < 1e-3 ? QPointF(0, 1) : d / len;
            const double rx = c.size.width() / 2.0 - 30, ry = c.size.height() / 2.0 - 30;
            const QPointF at = ctr + d * (1.0 / std::sqrt(d.x() * d.x() / (rx * rx) + d.y() * d.y() / (ry * ry)));
            p.setPen(QPen(vc, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(steerArrow(at, d, 12));
        }
        if (pr.toScreen(dirPoint(-vd), sp)) glyph(sp, false, "RETRO");
    }
    // Other ships: hostiles in red (the focused one gets range/closing and an edge arrow), allies in
    // green with a diamond marker.
    // A hostile well astern gets a cue of its own, drawn last (after the target, its labels and the lead slot), so it can
    // keep clear of them; only one is shown: the target if it's astern, else the nearest
    struct Astern { bool focus = false; double range = 1e18, steer = 90; int hl = 0; QString name; bool any = false; };
    Astern astern;
    // Lead solutions for the focused hostile: where to aim so each weapon's projectile meets it. Solved before the ships so
    // their times print in the target's label (one block beside the box; a separate slot under it fell on the radar)
    struct Lead { bool coil = false, has = false, inRange = false, onScreen = false; double t = 0; QPointF at; };
    const bool coilWait = c.coilCooldown > 0 || t.coilAligning;   // the coilgun can't fire yet
    std::vector<Lead> leads;
    QStringList leadTexts;
    std::vector<QPointF> leadRowAt;   // where each lead's line was printed (its glyph), for the pip's leader
    if (w.focusAlive()) {
        const Vec3 rp = w.focusPos() - pod, rv = w.focusVel() - s.vel;
        auto solve = [&](double speed, double life, bool coil) {
            Lead L; L.coil = coil; L.has = true;
            const double a = dot(rv, rv) - speed * speed, b = 2 * dot(rp, rv), cc = dot(rp, rp);
            const double disc = b * b - 4 * a * cc;
            if (disc < 0 || std::fabs(a) < 1e-9) return L;
            const double r1 = (-b - std::sqrt(disc)) / (2 * a), r2 = (-b + std::sqrt(disc)) / (2 * a);
            L.t = (r1 > 0 && (r2 <= 0 || r1 < r2)) ? r1 : r2;
            L.inRange = L.t > 0 && L.t <= life;
            if (L.inRange) L.onScreen = pr.toScreen(pod + rp + rv * L.t, L.at);
            return L;
        };
        const sj::RepeaterSpec& rep = s.spec->repeaters;
        const sj::CoilgunSpec& coil = s.spec->coilguns;
        if (!rep.muzzles.empty()) leads.push_back(solve(rep.boltSpeed, rep.boltLife, false));
        if (!coil.muzzles.empty()) leads.push_back(solve(coil.slugSpeed, coil.slugLife, true));
        for (const Lead& L : leads) {   // the coilgun's line says when it can fire until it can
            const QString tof = L.inRange ? QString("%1 s").arg(fmt(L.t, 2)) : QString("out of range");
            leadTexts << (L.coil && coilWait ? tof + (t.coilAligning ? QString("  ALIGN") : QString("  CHG %1").arg(fmt(std::ceil(c.coilCooldown * 10) / 10, 1)))
                          : tof);
        }
        leadRowAt.assign(leads.size(), QPointF(-1, -1));
    }
    auto glyph = [&](QPointF at, bool coilShape, double r, const QColor& col, double width) {
        p.setPen(QPen(col, width));
        p.setBrush(Qt::NoBrush);
        if (coilShape) p.drawPolygon(QPolygonF{at + QPointF(0, -r), at + QPointF(r, 0), at + QPointF(0, r), at + QPointF(-r, 0)});
        else p.drawEllipse(at, r, r);
    };
    auto hostile = [&](int id, const Vec3& pos, const Vec3& vel, double health, double maxHealth, const QString& name) {
        const bool focus = id == w.focusId;
        const QColor col = focus ? kRed : QColor(255, 140, 120, 170);
        const Vec3 toT = pos - s.pos;
        const double range = norm(toT);
        const double closing = dot(s.vel - vel, toT) / std::max(range, 1e-6);
        if (pr.toScreen(pos, sp)) {
            p.setPen(QPen(col, focus ? 1.8 : 1.2));
            const double r = focus ? 16 : 12;
            p.drawRect(QRectF(sp - QPointF(r, r), QSizeF(2 * r, 2 * r)));
            // Hull under the box for every hostile, the target's included: a glance at the box reads damage without the label
            bar(p, QRectF(sp.x() - r, sp.y() + r + 4, 2 * r, focus ? 5 : 4), health / maxHealth, col);
            // The target's lines on a dark plate (they're read over the Milky Way or a frame member): name and range in red;
            // each weapon's lead time (amber, led by its pip's glyph); closing or opening and its hull in near-white
            struct Ln { QString t; QColor col; bool bold = false; int g = -1; QColor gc; };
            std::vector<Ln> all{{QString("%1 %2").arg(name, fmtDist(range)), focus ? kHostileText : col, focus}};
            if (focus && c.targetLabel == 0) all.clear();
            if (focus && c.targetLabel == 2) {
                for (size_t i = 0; i < leads.size(); ++i) {
                    const bool wait = leads[i].coil && coilWait;
                    const QColor lc = wait ? faded(kAmber, 0.75) : leads[i].inRange ? kAmber : kDim;
                    all.push_back({leadTexts[i], lc, false, leads[i].coil ? 1 : 0, wait ? faded(kAmber, 0.45) : lc});
                }
                all.push_back({QString("%1 %2 m/s").arg(closing > 0 ? "closing" : "opening").arg(fmt(std::fabs(closing), 1)), kHud});
                all.push_back({QString("hull %1%").arg(fmt(100 * health / std::max(1.0, maxHealth), 0)), kHudSub});
            } else if (focus && c.targetLabel == 1) {   // lean: closing, small and dim under the name
                all.push_back({QString("%1 %2 m/s").arg(closing > 0 ? "closing" : "opening").arg(fmt(std::fabs(closing), 0)), kHudSub});
            }
            const double lh = 16.5;
            int lines = int(all.size());
            auto rowAt = [&](QPointF a, int i) { return a + QPointF(all[i].g >= 0 ? 14 : 0, std::round(lh * i)); };
            auto block = [&](QPointF a) {
                QRectF b;
                for (int i = 0; i < lines; ++i) b = b.united(textRect(rowAt(a, i), all[i].t, kFine, all[i].bold));
                return b.adjusted(-2, 0, 2, 0);
            };
            // Candidates: right, left, above, then right and left raised. The first clear one wins; if none is, the one
            // overlapping the least. The HUD radar doesn't count: it gives way (fades) under the target's label
            QPointF a1;
            double best = 1e18;
            auto place = [&]() {
                const double up = r + (lines - 1) * lh + 10, bw = block(QPointF(0, 0)).width();
                const QPointF cands[] = {sp + QPointF(r + 8, -6), sp + QPointF(-r - bw - 2, -6), sp + QPointF(-bw / 2 + 3, -up),
                                         sp + QPointF(r + 8, -up), sp + QPointF(-r - bw - 2, -up)};
                a1 = cands[0];
                best = 1e18;
                for (const QPointF& cand : cands) {
                    const QRectF bb = block(cand);
                    double cover = 0;
                    for (size_t k = 0; k < g_taken.size(); ++k) {
                        const QRectF& t = g_taken[k];
                        if (t == g_radarRect) continue;
                        const QRectF i = t.intersected(bb);
                        cover += i.width() * i.height() * (k < g_hardCount ? 20 : 1);   // over a screen's edge before a readout
                    }
                    if (cover < best) { best = cover; a1 = cand; }
                    if (cover == 0) break;
                }
            };
            place();
            if (best > 0 && focus) {   // no clear room: drop the hull line, then closing, if that is much clearer (the leads stay)
                const QPointF aAll = a1; const double bAll = best; const int nAll = lines;
                bool better = false;
                for (int n : {nAll - 1, nAll - 2}) {
                    if (n < 1) break;
                    lines = n;
                    place();
                    if (best <= 0.25 * bAll) { better = true; break; }
                }
                if (!better) { lines = nAll; a1 = aAll; best = bAll; }
            }
            const QRectF lr = block(a1);
            const QRectF boxR(sp - QPointF(r, r), QSizeF(2 * r, 2 * r + (focus ? 9 : 8)));
            if (focus && lines > 0) {   // no plate: outlined text, so the gunsight stays visible through it
                // Away from the box, a leader joins them, from the box's nearest edge to the label's nearest edge
                const QPointF bc = boxR.center();
                const QPointF lp(std::clamp(bc.x(), lr.left(), lr.right()), std::clamp(bc.y(), lr.top(), lr.bottom()));
                const QPointF bp(std::clamp(lp.x(), boxR.left(), boxR.right()), std::clamp(lp.y(), boxR.top(), boxR.bottom()));
                if (std::hypot(lp.x() - bp.x(), lp.y() - bp.y()) > 10) {
                    p.setPen(QPen(faded(kRed, 0.7), 1.2));
                    p.drawLine(bp, lp);
                }
                g_focusArea = lr.united(boxR);
            }
            const QFontMetricsF fm(mono(kFine));
            int li = 0;
            for (int i = 0; i < lines; ++i) {
                const QPointF at = rowAt(a1, i);
                if (all[i].g >= 0) {
                    const QPointF g(a1.x() + 5, at.y() - fm.ascent() / 2 + 1);
                    glyph(g, all[i].g == 1, 4.5, all[i].gc, 1.5);
                    if (li < int(leadRowAt.size())) leadRowAt[li] = g;
                    ++li;
                }
                haloLabel(p, at, all[i].t, all[i].col, kFine, all[i].bold);
            }
            if (lines > 0) g_taken.push_back(lr);
            g_taken.push_back(boxR.adjusted(-2, -2, 2, focus ? 2 : 4));   // the box (and its bar)
        } else if (focus || range < 6000) {   // off screen: the target, and any hostile close enough to matter (one astern)
            const Vec3 aimF = s.qPod.rotate(Vec3{0, 0, 1}), podUp = s.qPod.rotate(Vec3{0, 1, 0}), podLeft = s.qPod.rotate(Vec3{1, 0, 0});
            const Vec3 u = normalized(toT);
            // The way to turn toward it, on screen (right, down): the threat arc on the reticle's ring and the astern cue's
            // chevron both point this way, and the cue's words name it, so the two never disagree
            double ax = -dot(u, podLeft), ay = -dot(u, podUp);
            if (std::hypot(ax, ay) < 1e-3) ay = 1;   // dead astern: the bottom of the ring
            const double th = std::atan2(ay, ax) / kDeg;
            if (reticleOn) {
                const double pulse = range < 3000 ? 0.6 + 0.4 * (0.5 + 0.5 * std::sin(c.wallClock * 4 * M_PI)) : 1.0;   // 2 Hz inside 3 km
                const QColor ac = faded(QColor(255, 64, 50), pulse);   // full red for any hostile: the faded label red read as salmon
                const QRectF ring(reticle - QPointF(40, 40), QSizeF(80, 80));
                p.setPen(QPen(QColor(0, 0, 0, 150), 8, Qt::SolidLine, Qt::FlatCap));   // a dark backing: holds up over the Milky Way
                p.drawArc(ring, int((-th - 25) * 16), 50 * 16);
                p.setPen(QPen(ac, 5, Qt::SolidLine, Qt::FlatCap));
                p.drawArc(ring, int((-th - 25) * 16), 50 * 16);
                const QPointF d(std::cos(th * kDeg), std::sin(th * kDeg)), nn(-d.y(), d.x()), tip = reticle + d * 49;
                p.setPen(QPen(QColor(0, 0, 0, 160), 1));
                p.setBrush(ac);
                p.drawPolygon(steerArrow(tip - d * 6, d, 13));   // pointing outward: turn this way
                p.setBrush(Qt::NoBrush);
            }
            if (dot(u, aimF) < -0.5) {
                if (!astern.any || (focus && !astern.focus) || (focus == astern.focus && range < astern.range)) {
                    const double el = std::asin(std::clamp(dot(u, podUp), -1.0, 1.0)) / kDeg;
                    astern = {focus, range, th, el > 10 ? 1 : el < -10 ? -1 : 0, name, true};
                }
            } else {
                edgeArrow(p, c.size, sp, focus ? kRed : col, focus ? name : fmtDist(range));   // others by range: names can repeat
            }
        }
    };
    auto ally = [&](const Vec3& pos, double health, const QString& name, bool neutral = false) {
        const QColor col = neutral ? QColor(kNeutral.red(), kNeutral.green(), kNeutral.blue(), 210) : QColor(110, 235, 140, 200);
        if (!pr.toScreen(pos, sp)) return;
        p.setPen(QPen(col, 1.3));
        p.setBrush(Qt::NoBrush);
        const double r = 11;
        if (neutral) p.drawRect(QRectF(sp.x() - r * 0.8, sp.y() - r * 0.8, r * 1.6, r * 1.6));   // a square: not in the fight
        else p.drawPolygon(QPolygonF({sp + QPointF(0, -r), sp + QPointF(r, r * 0.75), sp + QPointF(-r, r * 0.75)}));   // a triangle: diamonds mean the coilgun
        if (!neutral) bar(p, QRectF(sp.x() - r, sp.y() + r + 4, 2 * r, 3), health / kShipHealth, col);
        label(p, sp + QPointF(r + 4, -8), QString("%1 %2").arg(name, fmtDist(norm(pos - s.pos))), col, kFine);
    };
    // A locked neutral (a tanker, the depot): a rendezvous, not a fight. A bold lavender square with the numbers for flying
    // to it (closure, relative speed, the closest approach if nothing changes), an arrow at the edge when it's out of view,
    // and its drogue marked with the range and speed from our probe. The velocity markers are against it too (ref TARGET)
    auto rendezvousMark = [&](const RemoteShip& r, const QString& name, const QColor& col) {
        const World::Rendezvous z = w.rendezvous();
        if (!z.valid) return;
        if (!pr.toScreen(r.pos, sp)) { edgeArrow(p, c.size, sp, col, name); return; }
        const double rr = 15;
        p.setPen(QPen(QColor(0, 0, 0, 150), 4));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(sp - QPointF(rr, rr), QSizeF(2 * rr, 2 * rr)));
        p.setPen(QPen(col, 1.8));
        p.drawRect(QRectF(sp - QPointF(rr, rr), QSizeF(2 * rr, 2 * rr)));
        QStringList ls{QString("%1 %2").arg(name, fmtDist(z.range)),
                       QString("%1 %2 m/s").arg(z.closing >= 0 ? "closing" : "opening").arg(fmt(std::fabs(z.closing), 1)),
                       QString("rel %1 m/s").arg(fmt(z.relSpeed, z.relSpeed < 10 ? 2 : 1))};
        if (z.relSpeed > 0.05 && z.cpaTime > 0)
            ls << QString("closest %1 in %2").arg(fmtDist(z.cpaDist), z.cpaTime < 600 ? fmt(z.cpaTime, 0) + " s" : fmt(z.cpaTime / 60, 0) + " min");
        for (int i = 0; i < ls.size(); ++i) haloLabel(p, sp + QPointF(rr + 8, -6 + 16.5 * i), ls[i], i == 0 ? col : kHud, kFine, i == 0);
        if (!z.supplier || z.range > 5000) return;
        QPointF dp;
        if (!pr.toScreen(z.drogue, dp)) return;
        const QColor dc = z.boom > 0.99 ? col : faded(col, 0.5);
        p.setPen(QPen(QColor(0, 0, 0, 150), 4));
        p.drawEllipse(dp, 6.0, 6.0);
        p.setPen(QPen(dc, 1.6));
        p.drawEllipse(dp, 6.0, 6.0);
        p.drawLine(dp + QPointF(-10, 0), dp + QPointF(-6, 0)); p.drawLine(dp + QPointF(6, 0), dp + QPointF(10, 0));
        p.drawLine(dp + QPointF(0, -10), dp + QPointF(0, -6)); p.drawLine(dp + QPointF(0, 6), dp + QPointF(0, 10));
        const QString dl = z.boom > 0.99 ? QString(w.hasBoom() ? "COUPLING %1  %2 m/s" : "DROGUE %1  %2 m/s").arg(fmtDist(z.probeDist), fmt(z.probeRel, z.probeRel < 10 ? 2 : 1))
                                         : QString("BOOM %1%").arg(fmt(100 * z.boom, 0));
        haloLabel(p, dp + QPointF(-QFontMetricsF(mono(kFine)).horizontalAdvance(dl) / 2, 24), dl, dc, kFine);
    };
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive) continue;
        const QString nm = QString::fromStdString(r.name).toUpper();
        if (r.faction == w.localFaction && r.id == w.focusId) rendezvousMark(r, nm, QColor(110, 235, 140));   // a wingman: fly to them
        else if (r.faction == w.localFaction) ally(r.pos, r.st.health, nm);
        else if (r.faction == kNeutralFaction && r.id == w.focusId) rendezvousMark(r, nm, kNeutral);
        else if (r.faction == kNeutralFaction) ally(r.pos, r.st.health, nm, true);
        else hostile(r.id, r.pos, r.vel, r.st.health, kShipHealth, nm);
    }
    // Lead pips for the focused hostile. Both are aim cues, so both amber; the shape says which gun (the repeater's a circle
    // drawn round the coilgun's diamond, so both show when they coincide). Their times are in the target's label
    for (size_t i = 0; i < leads.size(); ++i) {
        const Lead& L = leads[i];
        if (!L.onScreen) continue;
        glyph(L.at, L.coil, L.coil ? 6 : 10, QColor(0, 0, 0, 150), 4);   // a dark outline first, so the pip holds up over a bright sky
        if (L.coil && coilWait) {
            // Charging: the whole diamond outlined, faint, and filling from the bottom as the capacitor charges (a
            // part-traced outline read as a ">" play symbol); aligning: the faint outline alone
            glyph(L.at, true, 6, faded(kAmber, 0.5), 1.5);
            if (!t.coilAligning) {
                const double f = std::clamp(1 - c.coilCooldown / std::max(0.1, s.spec->coilguns.cooldown), 0.0, 1.0);
                const QPolygonF dia{L.at + QPointF(0, -6), L.at + QPointF(6, 0), L.at + QPointF(0, 6), L.at + QPointF(-6, 0)};
                p.save();
                p.setClipRect(QRectF(L.at.x() - 7, L.at.y() + 6 - 12 * f, 14, 12 * f));
                p.setPen(Qt::NoPen);
                p.setBrush(faded(kAmber, 0.8));
                p.drawPolygon(dia);
                p.restore();
            }
        } else glyph(L.at, L.coil, L.coil ? 6 : 10, kAmber, 2);
        // A pip well away from the target box gets a faint leader to its line in the label
        QPointF tp;
        if (i < leadRowAt.size() && leadRowAt[i].x() >= 0 && pr.toScreen(w.focusPos(), tp) && std::hypot(tp.x() - L.at.x(), tp.y() - L.at.y()) > 15) {
            p.setPen(QPen(QColor(kAmber.red(), kAmber.green(), kAmber.blue(), 110), 1.0));
            p.drawLine(L.at, leadRowAt[i] - QPointF(6, 0));
        }
    }
    // The astern cue: the one filled-red plate on the HUD (a warning, not a label like the target's), with near-white words
    // naming the turn and a chevron pointing it, as the reticle's threat arc does. Low, on the coaming between the side
    // screens' posts (higher at wide views, where the console strip sits there); if the target or its labels are there, it
    // moves above the readouts
    if (astern.any) {
        const double W = c.size.width(), H = c.size.height();
        const double ax = std::cos(astern.steer * kDeg);
        const QString side = ax < -0.3 ? "L " : ax > 0.3 ? "R " : "";   // short, so the plate sits inside the pane at 80 deg
        const QString text = QString("%1BEHIND %2%3  %4").arg(astern.focus ? astern.name + "  " : QString(), side,
                                                               astern.hl > 0 ? "HIGH" : astern.hl < 0 ? "LOW" : "LEVEL", astern.range < 10000 ? fmt(astern.range / 1000, 1) + " km" : fmtDist(astern.range));
        const double tw = QFontMetricsF(mono(kFine, true)).horizontalAdvance(text);
        // One home at every field of view: centred just above the speed and drive blocks, where a glance up from the
        // readouts finds it (low over the coaming it moved with the view and the screens). Only a target or its label
        // there pushes it up, a line at a time
        const Readouts R = readoutLayout(c);
        auto boxAt = [&](QPointF at) { return textRect(at, text, kFine, true).adjusted(-26, -4, 6, 4); };
        QPointF at(W / 2 - (tw + 26) / 2 + 26, 0);
        at.setY(std::min(R.left.top(), R.right.top()) - 8 - (boxAt(at).bottom() - at.y()));
        for (int k = 0; k < 6 && takenHit(boxAt(at)); ++k) at.setY(at.y() - 18);
        (void)H;
        const QRectF box = boxAt(at);
        g_taken.push_back(box);
        const double pulse = astern.range < 3000 ? 0.75 + 0.25 * (0.5 + 0.5 * std::sin(c.wallClock * 4 * M_PI)) : 1.0;
        p.setPen(QPen(QColor(255, 120, 100, int(220 * pulse)), 1.2));
        p.setBrush(QColor(176, 36, 24, int(235 * pulse)));
        p.drawPolygon(sty::chamfer(box, 6));   // chamfered, as the screens' panels are
        const QPointF m(box.left() + 13, box.center().y()), d(std::cos(astern.steer * kDeg), std::sin(astern.steer * kDeg)), nn(-d.y(), d.x());
        p.setPen(Qt::NoPen);
        p.setBrush(kText);
        p.drawPolygon(steerArrow(m, d, 16));   // the same arrow as on the reticle's ring
        p.setBrush(Qt::NoBrush);
        label(p, at, text, QColor(246, 246, 246), kFine, true);
    }
}

// Radar scope, seen from above your seat, your aim straight up. Range rings at 2, 5, 10 and 20 km on a square-root scale;
// contacts sit on stems showing height above or below you. (The field-of-view wedge uses c.size: the viewport.)
// Rx, Ry: the scope's half-width and half-height in px. Unequal, it is the plane seen tilted away (a wide screen fills its
// width); bearings and ranges map onto the ellipse, height stems stay vertical
void drawRadar(QPainter& p, const HudContext& c, QPointF ctr, double Rx, double Ry) {
    const World& w = *c.world;
    const Ship& s = w.ship;
    const Quat qi = s.qPod.conj();
    const Vec3 pod = s.bodyOrigin();
    // A fight happens inside a few km: while a hostile is within 6 km the scope ranges to 10 km, so close contacts spread
    // out instead of crowding own-ship
    // ...to the smallest of 2, 5 and 10 km that holds every hostile within 10 km inside 80% of the radius
    bool close = false;
    double far = 0;
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive || r.faction == w.localFaction || r.faction == kNeutralFaction) continue;
        const double d = norm(r.pos - pod);
        close |= d < 6000;
        if (d < 10000) far = std::max(far, d);
    }
    double kMax = 20000;
    if (close) for (double m : {2000.0, 5000.0, 10000.0}) if (std::sqrt(far / m) <= 0.8) { kMax = m; break; }
    auto frac = [&](double d) { return std::sqrt(std::min(d, kMax) / kMax); };   // of the scope's radius
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(sty::alpha(sty::kEdgeHi, 210), 1.4));
    p.setBrush(QColor(4, 11, 15, 238));   // nearly opaque: frame members behind it mustn't show through
    p.drawEllipse(ctr, Rx, Ry);
    p.setBrush(Qt::NoBrush);
    const std::vector<double> rings = kMax <= 2000 ? std::vector<double>{0.5, 1, 2} : kMax <= 5000 ? std::vector<double>{1, 2, 5}
                                    : kMax <= 10000 ? std::vector<double>{2, 5, 10} : std::vector<double>{2, 5, 10, 20};
    for (double km : rings) {
        const bool outer = km * 1000 >= kMax;
        p.setPen(QPen(sty::alpha(sty::kEdgeHi, 120), 1, Qt::DotLine));
        if (!outer) p.drawEllipse(ctr, frac(km * 1000) * Rx, frac(km * 1000) * Ry);
        // Ring labels along the right-hand spoke, inside each ring: side by side, they never stack
        const QPointF at = ctr + QPointF(frac(km * 1000) * Rx - 3 - QFontMetricsF(mono(kFine)).horizontalAdvance(QString::number(km, 'g', 2)), -3);
        label(p, at, QString::number(km, 'g', 2), sty::alpha(sty::kSub, 200), kFine);
    }
    // The title sits at the bottom: at the top it fell inside the box of a target dead ahead
    label(p, ctr + QPointF(-Rx + 20, Ry - 2), QString("RADAR %1 km").arg(kMax / 1000, 0, 'g', 2), sty::kCy, kFine, true);
    // Astern, shaded (the 120 degrees you can't see without turning your head), and the view's wedge
    bool astern = false;   // a hostile in the arc astern tints it: red means danger, never decoration
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive || r.faction == w.localFaction || r.faction == kNeutralFaction) continue;
        const Vec3 l = qi.rotate(r.pos - pod);
        if (std::hypot(l.x, l.z) < kMax && std::atan2(std::fabs(l.x), -l.z) < 60 * kDeg) astern = true;
    }
    p.setPen(Qt::NoPen);
    p.setBrush(astern ? QColor(255, 90, 70, 40) : QColor(150, 160, 170, 22));
    QPolygonF wedge{ctr};
    for (int k = 0; k <= 24; ++k) { const double a = (120 + 5 * k) * kDeg; wedge << ctr + QPointF(std::sin(a) * Rx, -std::cos(a) * Ry); }
    p.drawPolygon(wedge);
    p.setBrush(Qt::NoBrush);
    const double half = std::atan(std::tan(c.fov * kDeg / 2) * c.size.width() / std::max(1, c.size.height()));
    p.setPen(QPen(QColor(120, 200, 230, 130), 1.2));
    p.drawLine(ctr, ctr + QPointF(std::sin(half) * Rx, -std::cos(half) * Ry));
    p.drawLine(ctr, ctr + QPointF(-std::sin(half) * Rx, -std::cos(half) * Ry));
    p.setPen(QPen(kAmber, 1.5));
    p.drawLine(ctr + QPointF(-4, 3), ctr + QPointF(0, -5));
    p.drawLine(ctr + QPointF(4, 3), ctr + QPointF(0, -5));
    auto place = [&](const Vec3& world, QPointF& base, QPointF& blip, bool& rim) {
        const Vec3 l = qi.rotate(world - pod);
        const double dh = std::hypot(l.x, l.z), a = std::atan2(-l.x, l.z);
        rim = dh > kMax;
        base = ctr + QPointF(std::sin(a) * frac(dh) * Rx, -std::cos(a) * frac(dh) * Ry);
        // Height on a stem; at least 6 px whenever the contact is more than 10 deg above or below (the HUD says HIGH/LOW)
        double stem = 0.5 * Ry * frac(std::fabs(l.y));
        if (std::atan2(std::fabs(l.y), dh) > 10 * kDeg) stem = std::max(stem, 6.0);
        stem *= l.y >= 0 ? 1 : -1;
        blip = base - QPointF(0, stem);
    };
    QPointF base, blip;
    bool rim;
    if (w.zoneActive) {
        place(w.zonePos, base, blip, rim);
        p.setPen(QPen(QColor(255, 190, 80, 170), 1.2, Qt::DashLine));
        const double zr = std::max(4.0 / Ry, frac(norm(w.zonePos - pod) + kZoneRadius) - frac(norm(w.zonePos - pod)));
        p.drawEllipse(blip, zr * Rx, zr * Ry);
        p.drawLine(base, blip);
    }
    const double pulse = 0.5 + 0.5 * std::sin(w.time * 12);
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive) continue;
        place(r.pos, base, blip, rim);
        const bool ally = r.faction == w.localFaction;
        bool attacker = false;
        for (const auto& a : c.attackers) attacker |= a.id == r.id;
        QColor col = ally ? QColor(110, 235, 140) : r.faction == kNeutralFaction ? kNeutral : kRed;
        if (attacker) col = QColor(255, int(80 + 175 * pulse), int(80 + 175 * pulse));
        if (r.id == w.focusId) { p.setPen(QPen(QColor(255, 90, 70, 200), 1)); p.setBrush(Qt::NoBrush); p.drawEllipse(blip, 8, 8); }   // under the stem
        p.setPen(QPen(col, 2));
        p.drawLine(base, blip);
        if (std::fabs(blip.y() - base.y()) > 2) p.drawLine(base - QPointF(2, 0), base + QPointF(2, 0));   // the stem's foot, on the plane
        // A dark outline; in the astern sector a near-white one (red on the red wedge was about 2:1)
        const Vec3 lr = qi.rotate(r.pos - pod);
        const bool inAstern = std::atan2(std::fabs(lr.x), -lr.z) < 60 * kDeg;
        p.setPen(inAstern ? QPen(QColor(235, 240, 244, 230), 1.5) : QPen(QColor(0, 0, 0, 220), 1));
        p.setBrush(col);
        const double sz = r.id == w.focusId ? 4.5 : 3.0;
        if (ally) p.drawPolygon(QPolygonF({blip + QPointF(0, -sz), blip + QPointF(sz, sz * 0.75), blip + QPointF(-sz, sz * 0.75)}));   // a triangle, as on the HUD
        else p.drawRect(QRectF(blip - QPointF(sz, sz), QSizeF(2 * sz, 2 * sz)));
        p.setBrush(Qt::NoBrush);
        if (attacker) { p.setPen(QPen(col, 1.5)); p.drawEllipse(blip, 6 + 6 * pulse, 6 + 6 * pulse); }
    }
    if (w.zoneActive) {
        const double dz = norm(w.zonePos - pod);
        label(p, ctr + QPointF(-Rx, Ry + 18), dz < kZoneRadius ? QString("IN DRONE ZONE") : QString("ZONE %1").arg(fmtDist(dz)),
              dz < kZoneRadius ? kWarn : QColor(255, 190, 80), kFine, true);
    }
    p.restore();
}

// The drone zone in view, and who just hit us.
void drawThreats(QPainter& p, const HudContext& c) {
    const World& w = *c.world;
    const Ship& s = w.ship;
    const Projector pr{c};
    const Vec3 pod = s.bodyOrigin();
    QPointF sp;
    if (w.zoneActive) {
        const double dz = norm(w.zonePos - pod);
        const QColor zc(255, 190, 80, 190);
        if (dz > kZoneRadius) {
            if (pr.toScreen(w.zonePos, sp)) {
                p.setPen(QPen(zc, 1.3, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                const double ang = std::atan(kZoneRadius / dz);
                const double rpx = std::clamp(ang / (c.fov * kDeg / 2) * c.size.height() / 2, 10.0, 600.0);
                p.drawEllipse(sp, rpx, rpx);
                label(p, sp + QPointF(-40, -rpx - 6), QString("DRONE ZONE %1").arg(fmtDist(dz)), zc, kFine, true);
            } else {
                edgeArrow(p, c.size, sp, zc, "ZONE");
            }
        }
    }
    const QPointF ctr(c.size.width() / 2.0, c.size.height() / 2.0);
    for (const auto& a : c.attackers) {
        const RemoteShip* r = w.remote(a.id);
        if (!r || !r->st.alive) continue;
        const double fade = std::clamp(1.0 - a.age / 4.0, 0.0, 1.0);
        const QColor col(255, 70, 50, int(255 * fade));
        const QString name = QString::fromStdString(r->name).toUpper();
        const double range = norm(r->pos - pod);
        const bool on = pr.toScreen(r->pos, sp);
        // Damage-direction wedge around the centre of view
        const QPointF d = sp - ctr;
        const double ang = std::atan2(d.y(), d.x()) / kDeg;
        p.setPen(QPen(col, 5, Qt::SolidLine, Qt::FlatCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(ctr - QPointF(90, 90), QSizeF(180, 180)), int((-ang - 22) * 16), int(44 * 16));
        if (on) {
            const double r0 = 22 + 4 * std::sin(w.time * 14);
            p.setPen(QPen(col, 2));
            for (int qx : {-1, 1}) for (int qy : {-1, 1}) {
                const QPointF k = sp + QPointF(qx * r0, qy * r0);
                p.drawLine(k, k - QPointF(qx * 9, 0));
                p.drawLine(k, k - QPointF(0, qy * 9));
            }
            label(p, sp + QPointF(-r0, -r0 - 6), "HIT BY " + name, col, kFine, true);
        } else {
            edgeArrow(p, c.size, sp, col, QString("HIT: %1 %2").arg(name, fmtDist(range)));
        }
    }
}

void drawStatusLine(QPainter& p, const HudContext& c) {
    const QString text = statusText(c);
    if (text.isEmpty()) return;
    p.save();
    if (!c.captured && c.world->self.alive && !c.paused) p.setOpacity(std::clamp((kHintShown + kHintFade - c.wallClock) / kHintFade, 0.0, 1.0));
    p.setFont(mono(kBody, true));
    const QRectF r(c.size.width() / 2.0 - 500, 10, 1000, 26);
    p.setPen(Qt::NoPen);
    p.setBrush(kPanel);
    p.drawRoundedRect(r, 4, 4);
    p.setBrush(Qt::NoBrush);
    p.setPen(!c.world->self.alive ? kWarn : kText);
    p.drawText(r, Qt::AlignCenter, text);
    p.restore();
}

void drawHelp(QPainter& p, const HudContext& c) {
    const int W = c.size.width(), H = c.size.height();
    const QStringList left = {
        "CONTROLS (keyboard + mouse)", "",
        "Click view      take mouse control (Esc: menu)",
        "Mouse           aim the pod (your view + repeaters)",
        "Alt + mouse     look around (past your neck, the",
        "                gimbal turns; release to re-aim)",
        "Arrow keys      aim without the mouse",
        "Q / E           roll the pod",
        "W / S           thrust toward / away from aim",
        "A / D           thrust left / right of aim",
        "R / F           thrust up / down (relative to aim)",
        "B (hold)        match velocity with reference",
        "Space / LMB     fire repeaters",
        "C / RMB         coilgun (body swings onto aim)",
        "T               cycle targets (locks the one picked)",
        "Z               lock gimbal forward (ship turns to aim)",
        "Backspace hold  eject (scuttle and respawn)",
        "G               deploy / stow radiators",
        "PgUp / PgDn     exhaust velocity (thrust vs. economy)",
        "Tab             cockpit / chase view",
        "Right-drag      orbit the chase camera (Home resets)",
        "Wheel, + / -    zoom / field of view",
        "V               velocity reference: target, orbit,",
        "                nearest body, nav target",
        "F2              change faction (allies: green)",
        "J               navigation target (Jupiter, moons)",
        ". / ,           time warp up / off (solo, no hostiles)",
        "U               autopilot to the nav target / off",
        "Num pad         pick each screen's display: 7 4 1",
        "                left, 8 5 2 centre, 9 6 3 right",
        "F3 / F4         page the left / right screen",
        "Flying by hand  aim at the BURN marker, hold W until",
        "                its delta-v reaches 0",
        "Esc menu   ` console (every key is a bind)   N network",
        "K scores   M mute   P pause   H HUD",
    };
    const QStringList right = {
        "WHAT YOU ARE SEEING", "",
        "Amber circle     your aim. Repeaters fire here.",
        "                 Turns red when your hull blocks it.",
        "Cyan diamond     where the main drives push now.",
        "Dashed diamond   the thrust you asked for. The",
        "                 body swings until they line up,",
        "                 then the drives light.",
        "Green circle     prograde: your velocity relative",
        "                 to the reference frame (V).",
        "Green X          retrograde. Thrust here to slow.",
        "Red box          hostile: name, range, closing.",
        "Green diamond    ally (same faction: no friendly fire).",
        "Radar            you at centre, aim up; stems = height.",
        "Amber dashes     drone zone: drones wait there.",
        "Amber o / <>     lead: aim the circle for the",
        "                 repeaters, the diamond for the",
        "                 coilgun (it fills as it charges).",
        "Cockpit screens  left SYSTEMS, centre SHIP,",
        "                 right TARGETING, top: master",
        "                 caution and recent events.",
        "Colours          cyan normal, amber caution,",
        "                 red critical (blinks, alarm).",
        "Dust             at rest in the reference frame:",
        "                 streaks show your relative motion.",
        "Rear ring        look/shoot straight back through it.",
        "Nothing slows you down but thrust.",
    };
    // Laid out at its natural size (two columns as wide as their longest lines), then scaled down to fit the window: a
    // fixed 800 x 700 panel overflowed short windows and its columns ran into each other
    p.setFont(mono(kFine));
    const QFontMetricsF fm(p.font());
    double wl = 0, wr = 0;
    for (const QString& t : left) wl = std::max(wl, fm.horizontalAdvance(t));
    for (const QString& t : right) wr = std::max(wr, fm.horizontalAdvance(t));
    const double pad = 24, gap = 40, lh = fm.height() + 4;
    const QSizeF sz(pad * 2 + wl + gap + wr, pad + std::max(left.size(), right.size()) * lh + 36);
    const double k = std::min({1.0, W * 0.94 / sz.width(), H * 0.94 / sz.height()});
    p.save();
    p.translate(W / 2.0 - sz.width() * k / 2, H / 2.0 - sz.height() * k / 2);
    p.scale(k, k);
    const QRectF r(QPointF(0, 0), sz);
    p.setPen(QColor(60, 72, 86));
    p.setBrush(QColor(6, 9, 12, 235));
    p.drawRoundedRect(r, 8, 8);
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < left.size(); ++i) { p.setPen(i == 0 ? kCyan : kText); p.drawText(QPointF(pad, pad + fm.ascent() + i * lh), left[i]); }
    for (int i = 0; i < right.size(); ++i) { p.setPen(i == 0 ? kCyan : kText); p.drawText(QPointF(pad + wl + gap, pad + fm.ascent() + i * lh), right[i]); }
    p.setPen(kDim);
    p.drawText(QPointF(pad, r.bottom() - 14), "Press F1 to close.");
    p.restore();
}

} // namespace

QString refFrameName(RefFrame f, const World* w) {
    switch (f) {
    case RefFrame::Target: return "TARGET";
    case RefFrame::CircularOrbit: return "CIRCULAR ORBIT";
    case RefFrame::IoCentered: return w ? QString(kBodyInfo[w->dominantBody(w->ship.pos)].name).toUpper() : QString("BODY");
    case RefFrame::NavBody: return w && w->navBody >= 0 ? QString(kBodyInfo[w->navBody].name).toUpper() + " (NAV)" : QString("NAV TARGET");
    }
    return {};
}

// ---------------- Display tasks: instruments drawn into any surface (Surfaces.h) ----------------

namespace {

void screenTitle(QPainter& p, const QSizeF& area, const QString& title) {
    label(p, QPointF(14, 28), title, QColor(206, 216, 222), 20, true);   // near-white: cyan is the drive direction's colour
    p.fillRect(QRectF(14, 38, area.width() - 28, 2), QColor(52, 66, 75));
}

void taskSystemsList(QPainter& p, const QSizeF& area, const HudContext& c) {
    const Ship& s = c.world->ship;
    screenTitle(p, area, "SYSTEMS");
    const std::vector<Row> rs = systemsRows(s);
    const double lh = std::min(22.0, (area.height() - 48 - 40) / std::max<size_t>(1, rs.size()));   // leave room for the heat bar
    rows(p, QRectF(14, 48, area.width() - 28, rs.size() * lh), rs, lh >= 20 ? 17 : 15, lh);
    bar(p, QRectF(14, area.height() - 24, area.width() - 28, 10), s.heat / s.spec->heatMax, s.heat > 0.8 * s.spec->heatMax ? kWarn : kAmber);
    label(p, QPointF(14, area.height() - 30), "HEAT SINK", kDim, 13);
}

// GIMBAL LOCKED, under a ship display's header (it lived on the HUD's banners, over the view)
static void gimbalTag(QPainter& p, const QSizeF& a, const Ship& s, double top) {
    if (!s.tel.gimbalLocked) return;
    const QRectF r(a.width() / 2 - 110, top, 220, 22);
    p.setPen(QPen(QColor(255, 200, 90), 1.2)); p.setBrush(QColor(60, 44, 14, 220));
    p.drawRect(r);
    p.setFont(mono(12, true));
    p.drawText(r, Qt::AlignCenter, s.spec->control == ControlStyle::Turret ? "TURRET LOCKED [Z]" : "GIMBAL LOCKED [Z]");
}

void taskShipAim(QPainter& p, const QSizeF& area, const HudContext& c) {
    if (!c.world->self.alive) return;
    screenTitle(p, area, "YOUR SHIP vs. YOUR AIM");
    const QRectF mapArea(6, 44, area.width() - 12, area.height() - 54);
    if (!drawShipMap(p, c, mapArea, QColor(175, 185, 195))) drawBodyDiagram(p, c.world->ship, mapArea);
    gimbalTag(p, area, c.world->ship, 46);
}

void taskNavigationList(QPainter& p, const QSizeF& area, const HudContext& c) {
    const World& w = *c.world;
    screenTitle(p, area, QString("NAVIGATION"));
    if (!c.nav.empty()) {   // navigating: the trip, then where we are
        std::vector<Row> rs;
        for (const auto& [k, v] : c.nav) rs.push_back({k, v, c.navUnaffordable && (k.startsWith("Target") || k == "Trip delta-v") ? kWarn : k.startsWith("Target") ? kCyan : kText});
        const Orbit o = orbitOf(w);
        rs.push_back({"Altitude (" + o.body + ")", fmtDist(o.alt * 1000)});
        rs.push_back({"Reference [V]", refFrameName(c.ref, c.world), kCyan});
        rs.push_back(velocityRow(w, c.ref));
        const double lh = std::min(25.0, (area.height() - 56.0) / rs.size());
        rows(p, QRectF(14, 50, area.width() - 28, rs.size() * lh), rs, lh >= 22 ? 17 : 14, lh);
    } else {
        rows(p, QRectF(14, 50, area.width() - 28, 200), navRows(w, c.ref), 17, 25);
    }
}

// Brief screens for the cockpit: the six rows that matter in a fight, in type big enough to read at a glance from the
// seat (the screens are ~0.8 m away and well off-axis), each value a short tab after its label
void briefRows(QPainter& p, const QSizeF& area, const std::vector<Row>& rs, double top, double bottom) {
    // Few rows, large type, spread over the panel (rows bunched at the top left a dead band at the bottom)
    const double lh = std::min(78.0, (bottom - top) / std::max<size_t>(1, rs.size()));
    const int px = int(std::min(52.0, lh) * 0.62);
    const double tab = area.width() * 0.47;
    for (size_t i = 0; i < rs.size(); ++i) {
        const QRectF rr(16, top + i * lh, area.width() - 32, lh);
        p.setFont(mono(int(px * 0.86), true));
        p.setPen(QColor(184, 196, 204));   // labels bold, a step below the values (thin grey ones misread: COIL as COTL)
        p.drawText(rr, Qt::AlignLeft | Qt::AlignVCenter, rs[i].k);
        // A value never elides (a cut "charg..." read as a bug): it shrinks to fit, down to 70%
        const double avail = area.width() - tab - 16;
        int vpx = px;
        while (vpx > px * 0.7 && QFontMetricsF(mono(vpx, true)).horizontalAdvance(rs[i].v) > avail) --vpx;
        p.setFont(mono(vpx, true));
        p.setPen(rs[i].col);
        p.drawText(QRectF(tab, rr.top(), avail, lh), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(rs[i].v, Qt::ElideRight, int(avail)));
    }
}

std::vector<Row> pick(const std::vector<Row>& all, std::initializer_list<const char*> keys) {
    std::vector<Row> out;
    for (const char* k : keys) for (const Row& r : all) if (r.k.startsWith(k)) { out.push_back(r); break; }
    return out;
}

void taskSystemsBrief(QPainter& p, const QSizeF& area, const HudContext& c) {
    const Ship& s = c.world->ship;
    screenTitle(p, area, "SYSTEMS");
    // Complements the console strip (ammo, propellant, heat, radiators): the gun and heat stay, as they matter most
    // in a fight; the rest is what the strip doesn't show
    // Three rows in large type: the drives and the gimbal are shown by the HUD's drive marker and block
    std::vector<Row> rs = pick(systemsRows(s), {"Coilgun", "Δv", "Heat sink"});
    for (Row& r : rs) {
        if (r.k.startsWith("Gimbal")) r.k = "Gimbal";
        if (r.k.startsWith("Coilgun")) r.k = "Coil";   // short, so the value never elides (the value says L | R)
        if (r.k.startsWith("Heat") && s.heat > 0.7 * s.spec->heatMax && r.col != kWarn) r.col = kAmber;   // caution before warning
        if (r.k.startsWith("Heat")) { r.k = "Heat"; r.v.replace(" %", "%"); }   // as the HUD writes it
        if (r.k.startsWith("Radiators") && r.v == "OUT") { r.v = "DEPLOYED"; r.col = kText; }   // the normal state: neutral, not a colour
    }
    briefRows(p, area, rs, 46, area.height() - 40);
    const QRectF hb(16, area.height() - 30, area.width() - 32, 16);   // the heat row's bar, a tick at the 70% caution point
    bar(p, hb, s.heat / s.spec->heatMax, s.heat > 0.7 * s.spec->heatMax ? (s.heat > 0.9 * s.spec->heatMax ? kWarn : kAmber) : kText);   // neutral until it matters
    p.setPen(QPen(kAmber, 2));   // the caution mark, amber as on the HUD's gauge
    p.drawLine(QPointF(hb.left() + 0.7 * hb.width(), hb.top() - 3), QPointF(hb.left() + 0.7 * hb.width(), hb.bottom() + 3));
}

// The console strip: four cells, each a small label over a large value, readable from the seat at a glance
void taskStatusBrief(QPainter& p, const QSizeF& area, const HudContext& c) {
    const Ship& s = c.world->ship;
    std::vector<Row> rs = pick(systemsRows(s), {"Coilgun", "Propellant", "Heat sink", "Radiators"});
    const char* names[] = {"COIL", "PROP", "HEAT", "RADS"};   // the same names as the HUD
    const double cw = area.width() / std::max<size_t>(1, rs.size());
    for (size_t i = 0; i < rs.size(); ++i) {
        Row r = rs[i];
        if (i == 0) r.v = r.v.section(' ', 0, 0);   // "24|24": rounds per gun, left|right (not "of"), without the state
        if (r.k.startsWith("Heat") && s.heat > 0.7 * s.spec->heatMax && r.col != kWarn) r.col = kAmber;
        if (r.k.startsWith("Radiators") && r.v == "OUT") { r.v = "DEPLOYED"; r.col = kText; }   // the same word as everywhere
        const QRectF cell(i * cw, 0, cw, area.height());
        p.setFont(mono(int(area.height() * 0.2)));
        p.setPen(QColor(182, 192, 202));
        p.drawText(cell.adjusted(0, 4, 0, -area.height() * 0.6), Qt::AlignCenter, names[i]);
        int px = int(area.height() * 0.36);
        while (px > 10 && QFontMetrics(mono(px, true)).horizontalAdvance(r.v) > cw - 12) --px;   // fit the cell
        p.setFont(mono(px, true));
        p.setPen(r.col);
        p.drawText(cell.adjusted(4, area.height() * 0.35, -4, -4), Qt::AlignCenter, r.v);
        if (i) { p.setPen(QPen(kDim, 1.5)); p.drawLine(QPointF(cell.left(), 12), QPointF(cell.left(), area.height() - 12)); }
    }
}

void taskNavigationBrief(QPainter& p, const QSizeF& area, const HudContext& c) {
    const World& w = *c.world;
    screenTitle(p, area, "NAVIGATION");
    std::vector<Row> rs;
    if (!c.nav.empty()) {   // navigating: the trip first
        for (const auto& [k, v] : c.nav) if (rs.size() < 4) rs.push_back({k, v, k.startsWith("Target") ? kCyan : kText});
        const Orbit o = orbitOf(w);
        rs.push_back({"Altitude", fmtDist(o.alt * 1000)});
        rs.push_back(velocityRow(w, c.ref));
    } else {
        rs = w.focusAlive() ? std::vector<Row>{} : pick(navRows(w, c.ref), {"Speed vs", "Rel. velocity", "Altitude", "Periapsis", "Apoapsis"});
        for (Row& r : rs) if (r.k.startsWith("Altitude")) r.k = "Altitude";
        if (const World::Rendezvous z = w.rendezvous(); z.valid && !w.focusAlive()) {   // flying to a tanker or a wingman: closure and the miss
            rs.clear();
            rs.push_back({focusName(w), fmtDist(z.range), w.focusNeutral() ? kNeutral : QColor(110, 235, 140)});
            rs.push_back({z.closing >= 0 ? "Closing" : "Opening", fmt(std::fabs(z.closing), 1) + " m/s"});
            rs.push_back({"Rel. speed", fmt(z.relSpeed, z.relSpeed < 10 ? 2 : 1) + " m/s"});
            if (z.supplier && z.range < 5000 && z.boom > 0.99) rs.push_back({"Drogue", fmtDist(z.probeDist) + "  " + fmt(z.probeRel, 2) + " m/s"});
            else if (z.relSpeed > 0.05 && z.cpaTime > 0) rs.push_back({"Closest", fmtDist(z.cpaDist) + " in " + fmt(z.cpaTime, 0) + " s"});
        } else if (w.focusAlive()) {   // a fight: closure and the slug's time of flight instead of the orbit
            const Ship& s = w.ship;
            const Vec3 d = w.focusPos() - s.pos;
            const double range = norm(d), closure = -dot(w.focusVel() - s.vel, d) / std::max(1.0, range);   // m/s, + closing
            const double slug = s.spec->coilguns.slugSpeed;
            // A threat list: the target (name and range) first, its closure and the slug's time to hit, then other hostiles
            // by range with a clock bearing. Speed and the reference are on the HUD already
            rs.clear();
            rs.push_back({focusName(w), fmtDist(range), kHostileText});
            if (closure >= 0) rs.push_back({"Closing", fmt(closure, 1) + " m/s", closure > 0.5 ? kAmber : kText});   // the same word and decimals as the HUD
            else rs.push_back({"Opening", fmt(-closure, 1) + " m/s"});
            // The slug's time of flight along the line of sight: it gains on the target at slug + closure (less when the
            // target is opening), and it only flies for its life, so past that the target is out of reach
            const double gain = slug + closure, tof = gain > 1 ? range / gain : 1e9, life = s.spec->coilguns.slugLife;
            if (slug <= 0) rs.push_back({"COIL to hit", QString("—")});
            else if (life > 0 && tof > life) rs.push_back({"COIL to hit", "out of range", kDim});
            else rs.push_back({"COIL to hit", fmt(tof, 2) + " s" + (s.coilCooldown > 0 || s.tel.coilAligning ? QString("  CHG") : QString()),
                               s.tel.coilAligning ? kAmber : s.coilCooldown > 0 ? kDim : kText});
            std::vector<std::pair<double, const RemoteShip*>> others;
            for (const RemoteShip& r : w.remotes)
                if (r.st.alive && r.faction != w.localFaction && r.faction != kNeutralFaction && r.id != w.focusId) others.push_back({norm(r.pos - s.pos), &r});
            std::sort(others.begin(), others.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            // The next hostile by bearing and height (names repeat; bearings don't): four rows in large type
            for (size_t i = 0; i < others.size() && rs.size() < 4; ++i) {
                // In the HUD's words ("Behind left", "HIGH"), so a glance from the astern cue to here confirms, not translates
                const Vec3 u = s.qPod.conj().rotate(normalized(others[i].second->pos - s.pos));   // pod frame: +X left, +Z ahead
                const double el = std::asin(std::clamp(u.y, -1.0, 1.0)) / kDeg;
                const double hx = -u.x, hy = -u.y, hn = std::hypot(hx, hy);
                const QString side = hn > 1e-3 && hx / hn < -0.3 ? "left" : hn > 1e-3 && hx / hn > 0.3 ? "right" : "";
                const QString where = u.z < -0.5 ? (side.isEmpty() ? "Behind" : "Behind " + side)
                                    : u.z > 0.5 ? "Ahead" : side.isEmpty() ? (el > 0 ? "Above" : "Below") : side == "left" ? "Left" : "Right";
                const double d = others[i].first;   // the astern plate's format: 0.1 km under 10 km
                rs.push_back({where, QString("%1 %2").arg(el > 10 ? "HIGH" : el < -10 ? "LOW" : "LEVEL", d < 10000 ? fmt(d / 1000, 1) + " km" : fmtDist(d)), QColor(255, 150, 130)});
            }
        }

    }
    briefRows(p, area, rs, 46, area.height() - 8);
}

} // namespace

// The gate: one, always - the next action. WHERE is its place on the HUD (the direction to aim). WHEN is its size:
// a tight ring two minutes or more out, opening to a ~45-degree cone around the view at 0:00 (ignition while
// coasting, cut-off while burning). An inner ring is the aim tolerance (narrowing toward ignition): green with the
// drives lined up, flashing red OFF COURSE outside the gate when it matters. Off screen: an edge arrow.
void drawGates(QPainter& p, const HudContext& c) {
    if (c.gates.empty()) return;
    const HudContext::GateView& g = c.gates[0];
    if (sj::norm(g.dir) < 0.5) return;
    const Projector pr{c};
    const double W = c.size.width(), H = c.size.height();
    const QPointF mid(W / 2.0, H / 2.0);
    const double focal = (H / 2.0) / std::tan(c.fov * 0.5 * kDeg);
    auto clock = [](double s) {
        s = std::max(0.0, s);
        const int t = int(s + 0.5);
        return t >= 3600 ? QString("%1:%2:%3").arg(t / 3600).arg(t / 60 % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'))
                         : QString("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QChar('0'));
    };
    const bool burnNow = g.burning || g.ignIn <= 0;
    const double T = g.burning ? std::max(0.0, g.cutIn) : std::max(0.0, g.ignIn);
    const double k = std::clamp(1.0 - T / 120.0, 0.0, 1.0);
    const double outerDeg = 2.0 + 43.0 * k * k;                       // WHEN
    const double innerDeg = std::min(g.burning ? 3.0 : 10.0 - 7.0 * k, 0.6 * outerDeg);   // aim tolerance, always inside the gate
    const bool flash = c.gateArmed && c.aimOffDeg > outerDeg && std::fmod(c.wallClock, 0.5) < 0.25;
    const QColor magenta(255, 120, 230), green(110, 240, 140), red(255, 70, 60);
    const QColor col = flash ? red : (c.gateReady ? green : magenta);
    QPointF sp;
    const bool vis = pr.toScreen(c.camPos + g.dir * 1e7, sp);
    if (vis) {
        const double ro = std::tan(std::min(outerDeg, 80.0) * kDeg) * focal, ri = std::tan(innerDeg * kDeg) * focal;
        p.setBrush(Qt::NoBrush);
        // The outer ring fades out over the gate's last 5 s and is gone for the last 2: at 0:00 it's wide open, and a
        // burn's own countdown (to cut-off) starts it small again, so it used to bounce as the gate was crossed
        const double outerAlpha = std::clamp((T - 2.0) / 3.0, 0.0, 1.0);
        if (outerAlpha > 0) {
            QColor oc = col;
            oc.setAlphaF(outerAlpha);
            p.setPen(QPen(oc, 2.4));
            p.drawEllipse(sp, ro, ro);
        }
        p.setPen(QPen(col, 1.4, Qt::DashLine));
        p.drawEllipse(sp, ri, ri);
        // countdown and what: centred above the inner ring (the outer ring's edge went off screen near 0:00, and the
        // sides and below hold the drive and aim markers' labels)
        p.setPen(col);
        const QString when = burnNow ? (g.burning ? QString("BURN %1").arg(clock(g.cutIn)) : QString("BURN NOW")) : QString("COAST %1").arg(clock(g.ignIn));
        const QString what = g.burning ? QString("%1 m/s to go").arg(g.dv, 0, 'f', 0) : QString("Δv %1 m/s").arg(g.dv, 0, 'f', 0);
        const double top = sp.y() - std::max(ri, 24.0) - 8;
        p.setFont(mono(kFine));
        p.drawText(QPointF(sp.x() - QFontMetricsF(p.font()).horizontalAdvance(what) / 2, top), what);
        p.setFont(mono(kBody, true));
        p.drawText(QPointF(sp.x() - QFontMetricsF(p.font()).horizontalAdvance(when) / 2, top - 16), when);
    } else {   // which way to turn
        QPointF d = sp - mid;
        const double len = std::hypot(d.x(), d.y());
        d = len > 1e-6 ? d / len : QPointF(0, -1);
        const double hintR = 0.42 * std::min(W, H);
        const QPointF tip = mid + d * hintR, nrm(-d.y(), d.x());
        p.setPen(QPen(col, 2.0));
        p.setBrush(col);
        p.drawPolygon(QPolygonF{tip + d * 14, tip - d * 4 + nrm * 9, tip - d * 4 - nrm * 9});
        p.setBrush(Qt::NoBrush);
        p.setFont(mono(kFine, true));
        p.drawText(tip - d * 26 + QPointF(-30, 4), burnNow ? (g.burning ? QString("BURN %1").arg(clock(g.cutIn)) : QString("BURN NOW")) : QString("COAST %1").arg(clock(g.ignIn)));
    }
    // Banner: what to do, and when
    const QRectF band(W / 2.0 - 380, hudStackTop(c), 760, 44);
    p.setPen(Qt::NoPen);
    p.setBrush(flash ? QColor(60, 6, 4, 200) : QColor(30, 10, 28, 175));
    p.drawRoundedRect(band, 3, 3);
    p.setBrush(Qt::NoBrush);
    p.setPen(flash ? red : magenta);
    p.setFont(mono(kBody, true));
    p.drawText(band.adjusted(0, 2, 0, -22), Qt::AlignCenter, flash ? QString("OFF COURSE — aim into the gate") : c.navInstruction);
    p.setFont(mono(kFine));
    const QString line2 = g.burning ? QString("cut-off in %1  ·  %2 m/s to go").arg(clock(g.cutIn)).arg(g.dv, 0, 'f', 0)
                        : burnNow  ? QString("burn now  ·  Δv %1 m/s  ·  %2 s").arg(g.dv, 0, 'f', 0).arg(g.cutIn - g.ignIn, 0, 'f', 0)
                                   : QString("burn in %1  ·  Δv %2 m/s  ·  %3 s burn").arg(clock(g.ignIn)).arg(g.dv, 0, 'f', 0).arg(g.cutIn - g.ignIn, 0, 'f', 0);
    p.drawText(band.adjusted(0, 22, 0, -2), Qt::AlignCenter, line2);
}


namespace {

// World layer (full screen): body and ship markers, the aim and drive markers, the eye-line, and (cockpit) the flight
// readouts flanking your aim.
QStringList warnings(const HudContext& c);

// The cockpit readouts either side of the aim: four rows each (left: speed, reference, hull, delta-v; right: drive, coilgun,
// propellant, heat), bars as underlines. Their inner edges sit 5 deg from the aim (an angle, so they follow the field of
// view) and both end above the reticle's line, so at 60-80 deg they fit inside the gunsight pane, clear of its struts.
Readouts readoutLayout(const HudContext& c) {
    const World& w = *c.world;
    const Ship& s = w.ship;
    const Telemetry& t = s.tel;
    Readouts R;
    const RefFrame ref = shownRef(w, c.ref);   // nothing locked: speed against the body we orbit, not the ship itself (0 m/s)
    const QString vsName = ref == RefFrame::Target ? focusName(w) : refFrameName(ref, c.world);
    const QColor sub = kHudSub;   // second lines: one step below the values, still readable at a glance
    R.l.push_back({QString("%1 m/s").arg(fmt(norm(w.relativeVelocity(ref)), 1)), kHud, kBody, true});
    R.l.push_back({QString("vs %1").arg(vsName), sub, kFine, false});
    R.l.push_back({QString("HULL %1%").arg(fmt(w.self.health, 0)), w.self.health < 30 ? kWarn : w.self.health < 50 ? kAmber : kHud, kFine, true, w.self.health / kShipHealth});
    R.l.push_back({QString("Δv %1 km/s").arg(fmt(s.deltaV() / 1000, 1)), sub, kFine, false});
    QString drive = "COAST";
    QColor dc = kHudSub;   // grey: nothing active
    if (t.burning) { drive = QString("BURN %1 g%2").arg(fmt(norm(t.accel) / env::kG0, 1)).arg(t.throttle < 0.999 ? "  " + QString::fromStdString(t.govAxis) + " LIMIT" : QString()); dc = kAmber; }
    else if (t.rcsOnly) { drive = "RCS"; dc = kCyan; }
    else if (t.hasCmd) { drive = QString("ALIGNING %1°").arg(fmt(t.alignErrDeg, 0)); dc = kCyan; }
    R.r.push_back({drive, dc, kBody, true});
    {   // The aids, one line, only when one is doing something: dampeners (holding, or switched on with nothing to hold to),
        // proximity shaping, the thrust limit lever
        QStringList a;
        bool warn = false;
        if (c.damping) a << "DAMP " + focusName(w);
        else if (c.dampenOn) { a << "DAMP: NO TARGET"; warn = true; }
        if (c.shaped) a << "FINE";
        if (c.thrustLimit < 0.999) a << QString("THR %1%").arg(fmt(100 * c.thrustLimit, 0));
        if (!a.isEmpty()) R.r.push_back({a.join("  "), warn || c.thrustLimit < 0.999 ? kAmber : kCyan, kFine, true});
    }
    // A hull with no guns at all says so where the weapon line would be, so a dead trigger is never a mystery
    if (s.ammo.empty() && s.spec->repeaters.muzzles.empty()) R.r.push_back({"NO GUNS", kHudSub, kFine, true});   // dim, not amber: a permanent state is not a caution
    if (!s.ammo.empty()) {   // and whether it can fire now: the state is the decision at the pip
        int left = 0;
        for (const auto& a : s.ammo) left += int(a);
        // Three letters, so the block keeps its width when the gun fires (a plate that grew with "CHG 0.6 s" drew the eye
        // every shot, and moved the gauges' marks); the time to ready is at the pip, in the lead slot
        const QString state = left == 0 ? "EMPTY" : t.coilAligning ? "ALN" : c.coilCooldown > 0 ? "CHG" : "RDY";
        // Charging after every shot is routine, so it dims rather than turning amber (four amber readouts per shot wore the
        // colour out); amber is kept for ALIGN, red for EMPTY
        R.r.push_back({QString("COIL %1 %2").arg(ammoText(s, "|"), state), left == 0 ? kRed : state == "ALN" ? kAmber : state == "CHG" ? kHudSub : kHud, kFine, true});
    }
    // Propellant and heat end fights, so they live here, in view, not on a console below the coaming. The underline is
    // the glance read: amber past 70% heat or under 20% propellant, red past 90% / under 10%
    const double propF = s.spec->propMax > 0 ? s.prop / s.spec->propMax : 0, heatF = s.spec->heatMax > 0 ? s.heat / s.spec->heatMax : 0;
    R.r.push_back({QString("PROP %1 t").arg(fmt(s.prop / 1000, 2)), propF < 0.1 ? kRed : propF < 0.2 ? kAmber : kHud, kFine, true, propF});
    {   // with its trend once it matters: rising or falling (a level alone doesn't say whether to stop firing)
        // measured, not modelled: the heat sink's change over the last half second (radiators and body both reject)
        static double hLast = 0, tLast = -1, rate = 0;
        if (w.time - tLast > 0.5 || w.time < tLast) {
            if (tLast >= 0 && w.time > tLast) rate = (s.heat - hLast) / (w.time - tLast);
            hLast = s.heat; tLast = w.time;
        }
        const QString trend = heatF > 0.5 && std::fabs(rate) > 2e5 ? (rate > 0 ? QString(" ▲") : QString(" ▼")) : QString();
        R.r.push_back({QString("HEAT %1%%2").arg(fmt(100 * heatF, 0), trend), heatF >= 0.9 ? kRed : heatF >= 0.7 ? kAmber : kHud, kFine, true, heatF, 0.7});
    }
    if (s.radExt < 0.98) R.r.push_back({s.radExt < 0.02 ? "RADS STOWED" : "RADS MOVING", kAmber, kFine, true});
    if (c.readouts == 1) {   // lean: speed and the coilgun always; the rest only when it needs attention (all of it is on the strip)
        const double hullF = w.self.health / kShipHealth;
        std::vector<RLine> l{R.l[0], R.l[1]};
        if (hullF < 0.5) l.push_back(R.l[2]);
        std::vector<RLine> r;
        for (const RLine& x : R.r) {
            const bool keep = x.t.startsWith("COIL") || x.t == "NO GUNS" || x.t.startsWith("RADS") || (x.t.startsWith("PROP") && propF < 0.25) ||
                              (x.t.startsWith("HEAT") && heatF >= 0.5) || (!x.t.startsWith("COAST") && &x == &R.r[0]);
            if (keep) r.push_back(x);
        }
        R.l = l;
        R.r = r;
    }
    const double W = c.size.width(), H = c.size.height();
    const double f = (H / 2) / std::tan(c.fov * kDeg / 2);   // px per unit tangent
    // Past 95 deg the blocks (fixed in pixels) are wider than the pane, so they move out beside it, over open sky
    const double gap = c.fov > 95 ? f * std::tan(25 * kDeg) : std::max(40.0, f * std::tan(5 * kDeg)), bottom = H / 2 - 22;
    auto size = [](const std::vector<RLine>& ls) {
        if (ls.empty()) return QSizeF(0, 0);
        double wd = 0;
        for (const RLine& l : ls) wd = std::max(wd, QFontMetricsF(mono(l.px, l.bold)).horizontalAdvance(l.t));
        return QSizeF(wd + 14, (ls.back().bar >= 0 ? 27.0 : 21.0) + 18.0 * (ls.size() - 1));   // room for a gauge under the last row
    };
    const QSizeF ls = size(R.l), rs = size(R.r);
    R.left = QRectF(W / 2 - gap - ls.width(), bottom - ls.height(), ls.width(), ls.height());
    R.right = QRectF(W / 2 + gap, bottom - rs.height(), rs.width(), rs.height());
    return R;
}

void drawReadouts(QPainter& p, const HudContext& c, const Readouts& R) {
    const int alpha = c.fov > 85 ? 190 : 150;   // wide views: the blocks are wider than the pane, so struts lie behind them
    for (const auto& [box, lines] : {std::pair{R.left, &R.l}, std::pair{R.right, &R.r}}) {
        (void)alpha;   // no plate: bare outlined text, as a gunsight's numbers are
        double y = box.top() + 16;
        for (const RLine& l : *lines) {
            haloLabel(p, QPointF(box.left() + 7, y), l.t, l.col, l.px, l.bold);
            if (l.bar >= 0) {   // a gauge under the row: four cells, so it reads as a gauge even when full (a full bar read as a rule)
                const double x0 = box.left() + 7, wd = box.width() - 14, gap = 2, cw = (wd - 3 * gap) / 4, y0 = y + 3, ht = 4;
                const double f = std::clamp(l.bar, 0.0, 1.0) * 4;
                const QColor fill = l.col == kHud ? sty::kCy : l.col;   // the screens' gauge colours: cyan, amber, red
                for (int k = 0; k < 4; ++k) {
                    const QRectF cell(x0 + k * (cw + gap), y0, cw, ht);
                    p.fillRect(cell.adjusted(-1, -1, 1, 1), QColor(0, 0, 0, 150));   // a dark rim, for the sky behind
                    p.fillRect(cell, sty::alpha(sty::kCellDim, 200));
                    p.setPen(QPen(sty::alpha(sty::kEdgeHi, 150), 1));
                    p.setBrush(Qt::NoBrush);
                    p.drawRect(cell.adjusted(0.5, 0.5, -0.5, -0.5));
                    const double part = std::clamp(f - k, 0.0, 1.0);
                    if (part > 0) p.fillRect(QRectF(cell.left(), cell.top(), cell.width() * part, ht), fill);
                }
                if (l.caution > 0) p.fillRect(QRectF(x0 + l.caution * wd - 1, y0 - 2, 2, ht + 4), kAmber);
            }
            y += 18;
        }
    }
}

void taskWorld(QPainter& p, const QSizeF&, const HudContext& c) {
    const World& w = *c.world;
    const Ship& s = w.ship;
    const int W = c.size.width(), H = c.size.height();
    g_taken.clear();   // the world task runs first each frame
    {   // reserve what is drawn later at fixed places: the readouts either side of the aim, the warning banners, the radar
        if (c.cockpit && c.readouts > 0) { const Readouts L = readoutLayout(c); g_taken.push_back(L.left); g_taken.push_back(L.right); }
        const int nw = int(warnings(c).size());
        if (nw > 0) {
            // Cockpit: the warning banner has a fixed slot just above the astern plate's home; toasts stack above it
            const double y0 = c.cockpit ? H / 2.0 - 172 : hudStackTop(c) + (c.gates.empty() ? 0 : 48) + c.toasts.size() * 24 + 4;
            g_taken.push_back(QRectF(W / 2.0 - 320, y0, 640, nw * 24.0));
        }
        if (c.cockpit) g_taken.push_back(QRectF(W / 2.0 - 52, H / 2.0 - 52, 104, 104));   // the reticle and its threat ring
        g_hardCount = g_taken.size();
        g_taken.push_back(QRectF(W - 230, 0, 230, 230));   // radar
        g_radarRect = QRectF();
        if (c.cockpit && !c.radarOnScreen) { g_radarRect = radarDockRect(c.size, c.screenRects); g_taken.push_back(g_radarRect); }
        g_focusArea = QRectF();
        if (c.cockpit) for (const QRectF& r : c.screenRects) {   // the cockpit screens with their housings (~2.5 cm bezel on a 25 cm face)
            const double b = 0.11 * r.width() + 6;
            g_taken.push_back(r.adjusted(-b, -b, b, b));
        }
    }
    drawMarkers(p, c);   // target box and arrows first: body labels give way to them
    drawBodyMarkers(p, c);
    if (!c.cockpit) return;
    {   // eye-line, the centre of your view: only when the head has turned away from the aim (on the reticle it's clutter)
        const Projector pr{c};
        QPointF ret;
        const bool on = pr.toScreen(s.bodyOrigin() + s.podForward() * 4000.0, ret);
        if (!on || std::hypot(ret.x() - W / 2.0, ret.y() - H / 2.0) > 24) {
            p.setPen(QPen(QColor(200, 208, 214, 200), 1.4));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(W / 2.0, H / 2.0), 2.0, 2.0);
        }
    }
    if (c.readouts > 0) drawReadouts(p, c, readoutLayout(c));
}

void taskGates(QPainter& p, const QSizeF&, const HudContext& c) { drawGates(p, c); }

QStringList warnings(const HudContext& c) {
    const World& w = *c.world;
    const Ship& s = w.ship;
    const Telemetry& t = s.tel;
    QStringList warn;
    const double propPct = 100 * s.prop / s.spec->propMax;
    if (!w.self.alive) return warn;
    if (t.dry) warn << "PROPELLANT EXHAUSTED — hold Backspace to eject";
    else if (propPct < 5) warn << QString("PROPELLANT CRITICAL (%1%)").arg(fmt(propPct, 1));
    else if (propPct < 15) warn << QString("LOW PROPELLANT (%1%)").arg(fmt(propPct, 0));
    if (w.self.health < 30) warn << QString("HULL CRITICAL (%1%)").arg(fmt(w.self.health, 0));
    if (s.heat >= s.spec->heatMax) warn << "DRIVE CUT — HEAT";   // the drive won't burn at a full heat sink (Ship.cpp)
    else if (s.heat > 0.75 * s.spec->heatMax) {   // with the time left before the drive cuts, while it is rising
        const double bt = battleTimer(s);
        warn << QString("HEAT %1%%2").arg(fmt(100 * s.heat / s.spec->heatMax, 0), std::isfinite(bt) && bt < 60 ? QString("  DRIVE CUT %1 s").arg(fmt(bt, 0)) : QString());
    }
    if (s.radExt < 0.02) warn << QString("RADIATORS STOWED — battle timer %1").arg(fmtTime(battleTimer(s)));
    if (orbitOf(w).periLow) warn << "PERIAPSIS BELOW SURFACE";
    if (w.atmosphere.inside && w.atmosphere.heatW > 1e5) {
        const Atmosphere& a = w.atmosphere;
        if (a.burn > 0) warn << QString("BURNING UP — HULL %1% THROUGH — CLIMB OUT").arg(fmt(100 * a.burn, 0));
        else warn << QString("JUPITER ATMOSPHERE: heating %1 MW, drag %2 g").arg(fmt(a.heatW / 1e6, 0), fmt(a.dragG, 2));
    }
    if (w.fuel.state == FuelLink::State::Linked && w.fuel.stretch > w.fuelLine.breakStretch)
        warn << "RESUPPLY LINE BREAKING — CLOSE IN";
    return warn;
}

// The fuel line (refuelling 2a), under the banners: while linking, range and relative speed against their limits and the
// 3 s hold; once linked, the flow, what's been taken and the line's tension; then for 5 s, why it ended.
static void drawPanelBox(QPainter& p, const HudContext& c, double top, const QStringList& lines, const std::vector<QColor>& cols, double bar);

// The boom out and no link yet: our coupling against the nearest presented supplier coupling within 60 m (range and speed
// against the magnets' limits), then the capture (the gap closing, the roll turning true)
static bool drawBoomApproach(QPainter& p, const HudContext& c, double top) {
    const World& w = *c.world;
    if (!w.hasBoom() || w.fuel.active() || (!w.boom.extended && w.boom.phase == BoomState::Phase::Free)) return false;
    const BoomPartner pt = w.boomPartner();
    QStringList lines;
    std::vector<QColor> cols;
    double bar = -1;
    const RemoteShip* r = pt.valid ? w.remote(pt.id) : nullptr;
    const QString who = r ? QString::fromStdString(r->name) : QString("TANKER");
    if (w.boom.phase == BoomState::Phase::Capture) {
        lines << QString("MAGNETS — %1").arg(who) << QString("GAP %1 m    ROLL %2°").arg(fmt(w.boom.gap, 2), fmt(w.boom.rollErr, 1));
        cols = {kCyan, std::fabs(w.boom.rollErr) < kRollTolerance ? kHud : kAmber};
        bar = 1 - std::clamp(w.boom.gap / kCaptureRange, 0.0, 1.0);
    } else if (w.boom.phase == BoomState::Phase::Recover) {
        lines << "BOOM FREE" << "straightens 3 s after you part";
        cols = {kHud, kHudSub};
    } else {
        if (!pt.valid) return false;
        const double d = norm(pt.face.p - boomFace(w.ship.spec->boom, w.boom.ch).p), rel = norm(pt.relVel);
        if (d > 60) return false;
        const bool inR = d <= kCaptureRange, inV = rel < kCaptureSpeed;
        lines << QString("COUPLING — %1").arg(who)
              << QString("RANGE %1 m / %2    REL %3 m/s / %4").arg(fmt(d, d < 10 ? 2 : 1), fmt(kCaptureRange, 1), fmt(rel, 2), fmt(kCaptureSpeed, 1))
              << QString(!inV ? "match speed" : !inR ? "fly the coupling to theirs" : "capturing");
        cols = {kHud, inR && inV ? kHud : kAmber, kHudSub};
    }
    drawPanelBox(p, c, top, lines, cols, bar);
    return true;
}

// What a link has moved, in words: "1200 kg water, 2 coilgun rounds" ("nothing" yet)
static QString tookText(const Items& moved) { return QString::fromStdString(describeItems(moved)).toLower(); }

static void drawFuelPanel(QPainter& p, const HudContext& c, double top) {
    const World& w = *c.world;
    const FuelLink& fl = w.fuel;
    if (w.hasBoom()) return;   // a boom: the resupply display carries all of it
    if (drawBoomApproach(p, c, top)) return;
    static double endedAt = -1, lastActive = -1;
    static FuelLink last;
    if (fl.active()) { lastActive = w.time; last = fl; endedAt = -1; }
    else if (lastActive >= 0 && endedAt < 0) endedAt = w.time;
    if (w.time < lastActive) lastActive = endedAt = -1;   // a restart
    const bool showEnd = !fl.active() && endedAt >= 0 && w.time - endedAt < 5 && last.state == FuelLink::State::Linked;
    if (!fl.active() && !showEnd) return;
    const RemoteShip* r = w.remote(fl.supplier);
    const QString who = r ? QString::fromStdString(r->name) : QString("TANKER");
    const double W = c.size.width();
    QStringList lines;
    std::vector<QColor> cols;
    double bar = -1;
    if (showEnd) {
        using E = FuelLink::End;
        const QString why = fl.ended == E::Broke ? QString("RESUPPLY LINE BROKE AWAY") : fl.ended == E::Released ? QString("RESUPPLY LINE RELEASED")
                          : fl.ended == E::Full ? QString("RESUPPLY COMPLETE") : fl.ended == E::Empty ? who + " EMPTY" : QString("RESUPPLY LINE LOST");
        lines << why << "took " + tookText(fl.moved);
        cols = {fl.ended == E::Broke ? kWarn : kHud, kHudSub};
    } else {
        Vec3 dro, pro, rv;
        if (!w.fuelEnds(dro, pro, &rv)) return;
        const double range = norm(pro - dro), rel = norm(rv);
        if (fl.state == FuelLink::State::Linking) {
            const bool inR = range <= w.fuelLine.length, inV = rel < w.fuelLine.speedTol;
            World::SupplierView sv;
            lines << QString("RESUPPLY LINE — %1").arg(who);
            cols.push_back(kHud);
            if (w.supplierView(fl.supplier, sv) && sv.boom < 0.99) { lines << "boom coming out"; cols.push_back(kHudSub); }
            else {
                lines << QString("RANGE %1 m / %2    REL %3 m/s / %4").arg(fmt(range, range < 100 ? 1 : 0), fmt(w.fuelLine.length, 0), fmt(rel, 2), fmt(w.fuelLine.speedTol, 1));
                cols.push_back(inR && inV ? kHud : kAmber);
                lines << (inR && inV ? QString("HOLD %1 s").arg(fmt(std::max(0.0, w.fuelLine.linkHold - fl.count), 1)) : QString(!inR ? "close in" : "match speed"));
                cols.push_back(inR && inV ? kCyan : kHudSub);
                bar = fl.count / w.fuelLine.linkHold;
            }
        } else {
            const Ship& s = w.ship;
            const bool strained = fl.stretch > w.fuelLine.strain;
            if (fl.hold) {   // a boom's lock
                lines << QString("RESUPPLY LINE — %1    %2").arg(who, fl.done ? QString("COMPLETE") : QString("+%1 kg/s").arg(fmt(w.fuelLine.rate[Item::Water], 0)));
                cols.push_back(kHud);
                lines << QString("took %1    PROP %2%").arg(tookText(fl.moved), fmt(100 * s.prop / s.spec->propMax, 0));
                cols.push_back(kHudSub);
                lines << QString("STRAIN %1 m / %2    TENSION %3 kN%4    [L] lets go").arg(fmt(std::max(0.0, fl.stretch), 2), fmt(w.fuelLine.breakStretch, 1), fmt(fl.tension / 1000, 1), strained ? QString("  STRAINED") : QString());
                cols.push_back(strained ? kAmber : kHudSub);
            } else {
            lines << QString("RESUPPLY LINE — %1    +%2 kg/s").arg(who, fmt(w.fuelLine.rate[Item::Water], 0));
            cols.push_back(kHud);
            lines << QString("took %1    PROP %2%").arg(tookText(fl.moved), fmt(100 * s.prop / s.spec->propMax, 0));
            cols.push_back(kHudSub);
            lines << QString("LINE %1 m / %2    TENSION %3 kN%4").arg(fmt(range, 1), fmt(w.fuelLine.length, 0), fmt(fl.tension / 1000, 1), strained ? QString("  STRAINED") : QString());
            cols.push_back(strained ? kAmber : kHudSub);
            }
            bar = std::clamp(s.prop / s.spec->propMax, 0.0, 1.0);
        }
    }
    drawPanelBox(p, c, top, lines, cols, bar);
}

static void drawPanelBox(QPainter& p, const HudContext& c, double top, const QStringList& lines, const std::vector<QColor>& cols, double bar) {
    const double W = c.size.width();
    p.setFont(mono(kFine, true));
    const QFontMetricsF fm(p.font());
    double tw = 0;
    for (const QString& l : lines) tw = std::max(tw, fm.horizontalAdvance(l));
    tw += 28;
    const double lh = 17, h = lines.size() * lh + (bar >= 0 ? 10 : 0) + 8;
    const QRectF box(W / 2.0 - tw / 2, top, tw, h);
    p.setPen(QPen(sty::alpha(kHud, 120), 1.2));
    p.setBrush(QColor(4, 14, 20, 190));
    p.drawPolygon(sty::chamfer(box, 6));
    for (int i = 0; i < lines.size(); ++i) {
        p.setPen(cols[size_t(i)]);
        p.drawText(QRectF(box.left(), top + 4 + i * lh, tw, lh), Qt::AlignCenter, lines[i]);
    }
    if (bar >= 0) {
        const QRectF b(box.left() + 14, top + 6 + lines.size() * lh, tw - 28, 4);
        p.fillRect(b, QColor(40, 60, 70, 200));
        p.fillRect(QRectF(b.left(), b.top(), b.width() * std::clamp(bar, 0.0, 1.0), b.height()), kCyan);
    }
}

// Alerts layer (full screen): who hit us and the drone zone, the status line, warnings, toasts, ejecting.
void taskAlerts(QPainter& p, const QSizeF&, const HudContext& c) {
    const int W = c.size.width(), H = c.size.height();
    drawThreats(p, c);
    drawStatusLine(p, c);
    const QStringList warn = warnings(c);
    // Below the gate banner, never under it; in the cockpit, above the gunsight (below it is the band the fire rises through)
    // Cockpit: the warning banner has a fixed slot just above the astern plate's home, and toasts stack above the banner
    const double y0 = c.cockpit ? H / 2.0 - 172 : hudStackTop(c) + (c.gates.empty() ? 0 : 48) + c.toasts.size() * 24 + 4;
    const double toastTop = y0 - 4 - c.toasts.size() * 24;
    const double heatF = c.world->ship.spec->heatMax > 0 ? c.world->ship.heat / c.world->ship.spec->heatMax : 0;
    for (int i = 0; i < warn.size(); ++i) {
        p.setFont(mono(kBody, true));
        // Cautions (heat under 90%, low propellant) in amber, dangers in red. In the cockpit a plate as wide as its words,
        // inside the pane between the upper hubs, so it never reads as a second astern plate
        const bool caution = (warn[i].startsWith("HEAT") && heatF < 0.9) || warn[i].startsWith("LOW PROPELLANT");
        const double tw = QFontMetricsF(p.font()).horizontalAdvance(warn[i]) + 24;
        const QRectF r = c.cockpit ? QRectF(W / 2.0 - tw / 2, y0 + i * 24, tw, 22) : QRectF(W / 2.0 - 320, y0 + i * 24, 640, 22);
        p.setPen(QPen(sty::alpha(caution ? kAmber : kWarn, 170), 1.2));
        p.setBrush(caution ? QColor(40, 26, 4, 200) : QColor(40, 8, 4, 200));
        p.drawPolygon(sty::chamfer(r, 6));
        p.setBrush(Qt::NoBrush);
        p.setPen(caution ? kAmber : kWarn);
        p.drawText(r, Qt::AlignCenter, warn[i]);
    }
    drawFuelPanel(p, c, y0 + warn.size() * 24 + 4);
    if (c.ejectHold > 0) {
        p.setFont(mono(kBig, true));
        p.setPen(kWarn);
        p.drawText(QRectF(0, H / 2.0 + 60, W, 30), Qt::AlignCenter, QString("EJECTING — keep holding Backspace (%1 s)").arg(fmt(1.5 * (1 - c.ejectHold), 1)));
    }
    for (int i = 0; i < c.toasts.size() && !(c.cockpit && c.stripOn); ++i) {   // in the cockpit they're on the strip's log
        p.setFont(mono(kBody, true));
        p.setPen(QColor(215, 225, 232));   // notices in white: amber is for cautions
        p.drawText(QRectF(W / 2.0 - 300, toastTop + i * 24, 600, 22), Qt::AlignCenter, c.toasts[i]);
    }
}

// Overlays (full screen, on top): the scoreboard, the network panel, the help.
void taskOverlays(QPainter& p, const QSizeF&, const HudContext& c) {
    const World& w = *c.world;
    const int W = c.size.width();
    if (c.showScores) {
        std::vector<Row> rs;
        rs.push_back({QString("%1 (you) [%2]").arg(QString::fromStdString(w.localName), factionName(w.localFaction)),
                      QString("%1 / %2").arg(w.self.kills).arg(w.self.deaths), kAmber});
        for (const RemoteShip& r : w.remotes)
            if (!r.drone)
                rs.push_back({QString("%1 [%2]").arg(QString::fromStdString(r.name), factionName(r.faction)),
                              QString("%1 / %2%3").arg(r.st.kills).arg(r.st.deaths).arg(r.st.alive ? "" : "  (down)"),
                              r.faction == w.localFaction ? QColor(110, 235, 140) : kText});
        rs.push_back({w.wave < 0 ? QString("Drones: first wave soon") : QString("Drone wave %1: %2 × L%3").arg(w.wave + 1).arg(waveSize(w.wave)).arg(waveLevel(w.wave)),
                      QString("%1 destroyed").arg(w.dronesDestroyed), kRed});
        panel(p, QPointF(W / 2.0 - 230, 120), 460, "SCOREBOARD — kills / deaths   [K]", rs);
    }
    if (c.showNet) {
        const QRectF r(W / 2.0 - 380, 110, 760, 120 + 22.0 * (c.netGames.size() + c.netLog.size()));
        p.setPen(QColor(60, 72, 86));
        p.setBrush(QColor(6, 9, 12, 235));
        p.drawRoundedRect(r, 6, 6);
        p.setBrush(Qt::NoBrush);
        double y = r.top() + 28;
        label(p, QPointF(r.left() + 18, y), "NETWORK   [N] close", kCyan, kFine, true); y += 24;
        label(p, QPointF(r.left() + 18, y), c.netStatus, kText, kFine); y += 26;
        label(p, QPointF(r.left() + 18, y), c.netGames.isEmpty() ? "No other games found on the LAN yet (they announce every 5 s)." : "Press a number to join:  (L leaves your current game)", kDim, kFine); y += 22;
        for (const QString& g : c.netGames) { label(p, QPointF(r.left() + 30, y), g, kAmber, kFine); y += 22; }
        if (!c.netLog.isEmpty()) { y += 6; label(p, QPointF(r.left() + 18, y), "DAMAGE REPORTS (host)", kCyan, kFine, true); y += 20; }
        for (const QString& l : c.netLog) { label(p, QPointF(r.left() + 30, y), l, kDim, kFine); y += 20; }
    }
    if (c.help) drawHelp(p, c);
}

void taskRadar(QPainter& p, const QSizeF& area, const HudContext& c) { drawRadar(p, c, QPointF(area.width() / 2, 112), 100, 100); }

// The cockpit's radar: on the HUD, translucent, in the gap between the two side screens (wherever they are in the view at
// this field of view), sized to the gap. Without both screens in view (looking around) it sits low in the middle; when the
// gap is too small to read it in (wide views), it goes to the top right corner at full size
} // namespace
QRectF radarDockRect(const QSizeF& area, const std::vector<QRectF>& screens) {
    const QPointF mid(area.width() / 2, area.height() / 2);
    const QRectF* L = nullptr;
    const QRectF* R = nullptr;
    for (const QRectF& r : screens) {
        if (r.center().y() < mid.y() || r.width() < area.width() * 0.05) continue;   // the side screens are below the middle
        if (r.center().x() < mid.x() && r.right() < mid.x() + 4 && (!L || r.right() > L->right())) L = &r;
        if (r.center().x() > mid.x() && r.left() > mid.x() - 4 && (!R || r.left() < R->left())) R = &r;
    }
    const QRectF* C = nullptr;   // the centre screen, under the gap
    for (const QRectF& r : screens)
        if (r.center().y() > mid.y() && std::fabs(r.center().x() - mid.x()) < area.width() * 0.06 && r.width() > area.width() * 0.05) C = &r;
    QRectF gap;
    if (L && R) {
        gap = QRectF(QPointF(L->right(), std::min(L->top(), R->top())), QPointF(R->left(), std::max(L->bottom(), R->bottom())));
        if (C && C->top() < gap.bottom()) gap.setBottom(C->top() - 4);
    }
    else gap = QRectF(mid.x() - area.height() * 0.13, area.height() * 0.66, area.height() * 0.26, area.height() * 0.28);
    const QSizeF design(230, 250);
    // Sat on the gap's floor (the centre screen's top), within 92% of its height: as far below the reticle as it can be,
    // where a target just under the nose crowds it least
    const double k = std::min({gap.width() * 0.96 / design.width(), gap.height() * 0.92 / design.height(), 1.6});
    if (k < 0.5) return QRectF(area.width() - design.width() - 8, 4, design.width(), design.height());
    return QRectF(gap.center().x() - design.width() * k / 2, gap.bottom() - design.height() * k, design.width() * k, design.height() * k);
}
namespace {

void taskRadarDock(QPainter& p, const QSizeF& area, const HudContext& c) {
    if (c.radarOnScreen) return;
    const QRectF r = radarDockRect(area, c.screenRects);
    const double k = r.width() / 230.0;
    // Under the target's box or label (last frame's), it fades: the target's numbers win
    const QRectF scope(r.left() + 15 * k, r.top() + 12 * k, 200 * k, 200 * k);
    const bool under = !g_focusArea.isNull() && g_focusArea.intersects(scope);
    p.save();
    p.setOpacity(under ? 0.28 : 0.72);
    {   // lit corner brackets round the scope, in the screens' look
        const double L = 16 * k, m = 2;
        const QRectF b = scope.adjusted(-m, -m, m, m);
        QPainterPath br;
        br.moveTo(b.left(), b.top() + L); br.lineTo(b.topLeft()); br.lineTo(b.left() + L, b.top());
        br.moveTo(b.right() - L, b.top()); br.lineTo(b.topRight()); br.lineTo(b.right(), b.top() + L);
        br.moveTo(b.right(), b.bottom() - L); br.lineTo(b.bottomRight()); br.lineTo(b.right() - L, b.bottom());
        br.moveTo(b.left() + L, b.bottom()); br.lineTo(b.bottomLeft()); br.lineTo(b.left(), b.bottom() - L);
        sty::glowPath(p, br, sty::kCy, 1.6);
    }
    p.translate(r.topLeft());
    p.scale(k, k);
    drawRadar(p, c, QPointF(115, 112), 100, 100);
    p.restore();
}

// Time warp: not a ship system, so not on the ship's readouts. Shown only while it's above 1x, with what it's doing.
void taskWarp(QPainter& p, const QSizeF& area, const HudContext& c) {
    if (c.warp < 1.05) return;
    const QString big = QString("WARP %1×").arg(c.warp < 10 ? fmt(c.warp, 1) : fmt(c.warp, 0));
    QString sub;
    if (c.warpAim + 0.5 < c.warpSet) sub = "easing down for the next burn";   // held under the burn's ceiling
    else if (c.warp + 0.5 < c.warpAim) sub = QString("easing up to %1×").arg(fmt(c.warpAim, 0));
    const QRectF box(4, area.height() - 66, 300, 58);
    p.setPen(QColor(39, 48, 58));
    p.setBrush(kPanel);
    p.drawRoundedRect(box, 6, 6);
    p.setBrush(Qt::NoBrush);
    label(p, box.topLeft() + QPointF(12, 30), big, kCyan, kBig, true);
    if (!sub.isEmpty()) label(p, box.topLeft() + QPointF(12, 49), sub, kDim, kFine);
}

void taskScore(QPainter& p, const QSizeF&, const HudContext& c) {
    label(p, QPointF(6, 18), QString("KILLS %1   DEATHS %2").arg(c.world->self.kills).arg(c.world->self.deaths), kHudSub, kBody, true);   // amber is for cautions
}

void taskFooter(QPainter& p, const QSizeF& area, const HudContext& c) {
    p.setFont(mono(kFine));
    p.setPen(kDim);
    const QString sound = !c.audio ? "no audio" : c.muted ? "muted [M]" : "sound [M]";
    if (c.cockpit) {
        p.drawText(QPointF(2, area.height() - 4), QString("COCKPIT [Tab]  FOV %1° [+/-, wheel]   %2   %3 fps").arg(fmt(c.fov, 0)).arg(sound).arg(fmt(c.fps, 0)));
    } else {
        p.drawText(QPointF(2, area.height() - 20), QString("VIEW [Tab]: CHASE  FOV %1° [+/-]  dist %2 m [wheel]  orbit [right-drag, Home]")
                   .arg(fmt(c.fov, 0)).arg(fmt(c.chaseDist, 0)));
        p.drawText(QPointF(2, area.height() - 4), QString("Dust = particles at rest relative to %1 [V]   %2   %3 fps")
                   .arg(refFrameName(c.ref, c.world)).arg(sound).arg(fmt(c.fps, 0)));
    }
}

// The status console: what the ship is doing now (wrapping onto a second line if it must), then the most recent notices,
// newest at the bottom.
// The next burn, before and after: the path we're on (dim, dashed) and the path once it's done (cyan), seen from above
// the orbit plane around the body that matters at the burn, with the numbers that say what the burn is for.
void taskBurnPreview(QPainter& p, const QSizeF& area, const HudContext& c) {
    const sj::nav::BurnPreview* bp = c.burnPreview ? c.burnPreview() : nullptr;
    if (!bp || c.gates.empty()) return;
    const HudContext::GateView& g = c.gates[0];
    p.setPen(QColor(39, 48, 58));
    p.setBrush(kPanel);
    p.drawRoundedRect(QRectF(QPointF(0, 0), area).adjusted(1, 1, -1, -1), 6, 6);
    p.setBrush(Qt::NoBrush);
    const QColor magenta(255, 120, 230);
    const bool generic = g.name.isEmpty() || g.name == "burn";   // unnamed: nothing to add
    label(p, QPointF(14, 28), generic ? QString("NEXT BURN") : QString("NEXT BURN: %1").arg(g.name.toUpper()), kCyan, 20, true);
    p.setPen(QColor(39, 48, 58));
    p.drawLine(QPointF(14, 38), QPointF(area.width() - 14, 38));

    // Plot: the orbit plane (from the path we're on), the burn point to the right
    const QRectF plot(10, 44, 264, area.height() - 54);
    const double R = kBodyInfo[bp->body].radius;
    Vec3 n = cross(bp->before.front(), bp->before[std::min<size_t>(1, bp->before.size() - 1)] - bp->before.front());
    if (norm(n) < 1e-9) n = {0, 1, 0};
    n = n / norm(n);
    Vec3 e1 = bp->burnAt - n * dot(bp->burnAt, n);
    e1 = norm(e1) > 1 ? e1 / norm(e1) : Vec3{1, 0, 0};
    const Vec3 e2 = cross(n, e1);
    // Fit: everything bound, but escapes only out to a few times the burn's distance
    double ext = std::max(1.3 * R, norm(bp->burnAt) * 1.15);
    const double cap = norm(bp->burnAt) * 3.5;
    for (const auto* path : {&bp->before, &bp->after})
        for (const Vec3& q : *path) { if (norm(q) > soiRadius(bp->body)) break; ext = std::max(ext, std::min(norm(q) * 1.08, cap)); }
    const double k = std::min(plot.width(), plot.height()) / 2 / ext;
    const QPointF ctr = plot.center();
    auto toPx = [&](const Vec3& q) { return ctr + QPointF(dot(q, e1) * k, -dot(q, e2) * k); };
    p.save();
    p.setClipRect(plot);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(70, 62, 48));
    p.drawEllipse(ctr, R * k, R * k);
    p.setBrush(Qt::NoBrush);
    // Drawn until it leaves the body's sphere of influence: beyond, the body-centred path swings with the moon's orbit
    const double soi = soiRadius(bp->body);
    auto path = [&](const std::vector<Vec3>& pts, size_t from = 0, size_t to = SIZE_MAX) {
        to = std::min(to, pts.size());
        QPainterPath pp(toPx(pts[std::min(from, pts.size() - 1)]));
        for (size_t i = from; i < to; ++i) { if (norm(pts[i]) > soi) break; pp.lineTo(toPx(pts[i])); }
        return pp;
    };
    // The path we're on: dashed, except the stretch still to fly before the burn, which shrinks as we close in
    p.setPen(QPen(QColor(150, 160, 170, 170), 1.4, Qt::DashLine));
    p.drawPath(path(bp->before, bp->toBurn ? bp->toBurn - 1 : 0));
    const bool impact = bp->hitsFirst >= 0;   // our path strikes a body before the burn: no burn to show
    if (!impact) {
        p.setPen(QPen(kCyan, 2.0));
        p.drawPath(path(bp->after));
    }
    if (bp->toBurn > 1) {
        QPainterPath ahead = path(bp->before, 0, bp->toBurn);
        if (!impact && bp->toBurn < bp->before.size()) ahead.lineTo(toPx(bp->burnAt));   // (the path reaches the burn)
        p.setPen(QPen(impact ? kWarn : kAmber, 2.2));
        p.drawPath(ahead);
    }
    // The burn: a point and the way it pushes
    const QPointF b = toPx(bp->burnAt);
    if (impact) {   // where it ends instead
        p.setPen(QPen(kWarn, 2.0));
        p.drawLine(b + QPointF(-5, -5), b + QPointF(5, 5));
        p.drawLine(b + QPointF(-5, 5), b + QPointF(5, -5));
    } else {
    QPointF d(dot(bp->burnDir, e1), -dot(bp->burnDir, e2));
    const double dl = std::hypot(d.x(), d.y());
    p.setPen(QPen(magenta, 2.0));
    p.drawEllipse(b, 5.0, 5.0);
    if (dl > 0.2) {
        d /= dl;
        const QPointF tip = b + d * 26, nrm(-d.y(), d.x());
        p.drawLine(b + d * 5, tip);
        p.drawLine(tip, tip - d * 7 + nrm * 5);
        p.drawLine(tip, tip - d * 7 - nrm * 5);
    }
    }
    // Us, now: an arrowhead the way we're going (along the path)
    const QPointF me = toPx(bp->ship);
    QPointF fwd = toPx(bp->before[std::min<size_t>(2, bp->before.size() - 1)]) - toPx(bp->before.front());
    const double fl = std::hypot(fwd.x(), fwd.y());
    fwd = fl > 0.01 ? fwd / fl : QPointF(1, 0);
    const QPointF side(-fwd.y(), fwd.x());
    p.setPen(QPen(QColor(10, 14, 18), 1.0));
    p.setBrush(kAmber);
    p.drawPolygon(QPolygonF({me + fwd * 9, me - fwd * 5 + side * 6, me - fwd * 2, me - fwd * 5 - side * 6}));
    p.setBrush(Qt::NoBrush);
    // Labels, nudged away from the body's centre so they sit outside the orbit
    // (inside the orbit for us when the two are close, so they don't collide)
    auto tag = [&](const QPointF& at, const QString& s, const QColor& col, bool inward) {
        QPointF out = at - ctr;
        const double ol = std::hypot(out.x(), out.y());
        out = ol > 1 ? out / ol : QPointF(0, -1);
        if (inward) out = -out;
        const double w = QFontMetricsF(mono(kFine, true)).horizontalAdvance(s);
        label(p, at + out * 16 + QPointF(-w / 2 + out.x() * w / 2, 5), s, col, kFine, true);
    };
    const bool close = std::hypot(me.x() - b.x(), me.y() - b.y()) < 40;
    tag(me, "YOU", kAmber, close);
    tag(b, impact ? "IMPACT" : "BURN", impact ? kWarn : magenta, false);
    p.restore();
    label(p, plot.bottomLeft() + QPointF(4, -4), kBodyInfo[bp->body].name, kDim, 15);

    // The numbers
    auto orbit = [&](const sj::nav::OrbitSummary& o) {
        if (o.impact) return QString("hits %1").arg(kBodyInfo[bp->body].name);
        if (!o.bound) return QString("escape, %1 km/s").arg(fmt(o.vInf / 1000, 2));
        // whole km under 1 Mm, else Mm; one unit for both ends so it reads as a pair
        if (o.apoAlt < 1e6) return QString("%1 × %2 km").arg(fmt(o.periAlt / 1000, 0), fmt(o.apoAlt / 1000, 0));
        return QString("%1 × %2 Mm").arg(fmt(o.periAlt / 1e6, o.periAlt < 1e6 ? 3 : 1), fmt(o.apoAlt / 1e6, 1));
    };
    auto clock = [](double s) {
        const int t = int(std::max(0.0, s) + 0.5);
        return t >= 3600 ? QString("%1:%2:%3").arg(t / 3600).arg(t / 60 % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'))
                         : QString("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QChar('0'));
    };
    const double x = 286;
    double y = 64;
    auto row = [&](const QString& head, const QString& val, const QColor& col) {
        label(p, QPointF(x, y), head, kDim, 15);
        int px = 17;   // smaller rather than cut off at the panel's edge
        while (px > kFine && QFontMetricsF(mono(px, true)).horizontalAdvance(val) > area.width() - x - 10) --px;
        label(p, QPointF(x, y + 19), val, col, px, true);
        y += 46;
    };
    row(g.burning ? "BURNING" : "BURN IN", g.burning ? QString("%1 m/s to go").arg(fmt(g.dv, 0)) : QString("%1  Δv %2").arg(clock(g.ignIn), fmt(g.dv, 0)), magenta);
    if (impact) {
        row("NOW", QString("hits %1 first").arg(kBodyInfo[bp->hitsFirst].name), kWarn);
        row("UNTIL CORRECTED", "no burn to preview", kDim);
        return;
    }
    row("NOW", orbit(bp->orbitBefore), kDim);
    row("AFTER", orbit(bp->orbitAfter), kCyan);
    if (bp->target >= 0 && bp->target != bp->body && bp->closestAfter < 1e29) {
        const QString tn = kBodyInfo[bp->target].name;
        // from the surface; within 3 days of the burn
        const double rT = kBodyInfo[bp->target].radius;
        auto d2 = [](double m) {   // a pair: 2 decimals in Mm and km
            return m >= 1e6 ? QString::number(m / 1e6, 'f', 2) + " Mm" : m >= 1e3 ? QString::number(m / 1e3, 'f', 2) + " km" : fmtDist(m);
        };
        row(QString("PASSES %1 AT").arg(tn.toUpper()), QString("%1 → %2").arg(d2(std::max(0.0, bp->closestBefore - rT)), d2(std::max(0.0, bp->closestAfter - rT))), kText);
    }
}

void taskStatusList(QPainter& p, const QSizeF& area, const HudContext& c) {
    const int lines = 6;
    const double lh = area.height() / lines, w = area.width() - 28;
    const int px = int(lh * 0.62);
    p.setFont(mono(px, true));
    p.setPen(c.world->self.alive ? kCyan : kWarn);
    const QString now = c.statusNow.isEmpty() ? statusText(c) : c.statusNow;
    const QFontMetrics fm(p.font());
    const int nowLines = fm.horizontalAdvance(now) > w ? 2 : 1;
    p.drawText(QRectF(14, 0, w, lh * nowLines), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, now);
    p.fillRect(QRectF(14, lh * nowLines - 2, w, 1.5), QColor(52, 66, 75));
    p.setFont(mono(px));
    // Notices: newest at the bottom, fully opaque; older ones above fade to half for the oldest shown
    const int n = std::min<int>(lines - nowLines, c.statusLog.size());
    for (int i = 0; i < n; ++i) {   // i = age: 0 is the newest
        QColor col = kText;
        col.setAlphaF(n > 1 ? 1.0 - 0.5 * i / (n - 1) : 1.0);
        p.setPen(col);
        p.drawText(QRectF(14, lh * (lines - 1 - i), w, lh), Qt::AlignVCenter | Qt::AlignLeft,
                   QFontMetrics(p.font()).elidedText(c.statusLog[i], Qt::ElideRight, int(w)));
    }
}

namespace sty {   // (its colours and shape helpers are defined near the top, for the HUD too)

// The panel: ground, grid, chamfered edge and lit corner brackets in the panel's level colour
void panelBase(QPainter& p, const QSizeF& a, int lv) {
    p.fillRect(QRectF(QPointF(0, 0), a), kBg);
    p.setPen(QPen(kGrid, 1));
    for (double x = 16; x < a.width(); x += 16) p.drawLine(QPointF(x, 0), QPointF(x, a.height()));
    for (double y = 16; y < a.height(); y += 16) p.drawLine(QPointF(0, y), QPointF(a.width(), y));
    const QRectF r(3, 3, a.width() - 6, a.height() - 6);
    p.setPen(QPen(edgeTone(lv), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawPolygon(chamfer(r, 11));
    const double k = 11, L = 26, D = 16;
    QPainterPath b;
    b.moveTo(r.left(), r.top() + k + D); b.lineTo(r.left(), r.top() + k); b.lineTo(r.left() + k, r.top()); b.lineTo(r.left() + k + L, r.top());
    b.moveTo(r.right() - k - L, r.top()); b.lineTo(r.right() - k, r.top()); b.lineTo(r.right(), r.top() + k); b.lineTo(r.right(), r.top() + k + D);
    b.moveTo(r.right(), r.bottom() - k - D); b.lineTo(r.right(), r.bottom() - k); b.lineTo(r.right() - k, r.bottom()); b.lineTo(r.right() - k - L, r.bottom());
    b.moveTo(r.left() + k + L, r.bottom()); b.lineTo(r.left() + k, r.bottom()); b.lineTo(r.left(), r.bottom() - k); b.lineTo(r.left(), r.bottom() - k - D);
    glowPath(p, b, tone(lv), 2.2);
}

// The title over its rule, a line of small print, and on the right the caution tag (or a note when all is well)
void panelHeader(QPainter& p, const QSizeF& a, const QString& title, const QString& micro, int lv, const QString& note = {}) {
    const QFont tf = mono(22, true);
    const double tw = QFontMetricsF(tf).horizontalAdvance(title);
    glowText(p, QRectF(14, 5, tw + 12, 30), Qt::AlignLeft | Qt::AlignVCenter, title, tf, lv ? valueTone(lv) : kWh);
    p.setPen(QPen(edgeTone(lv), 1.5));
    p.drawPolyline(QPolygonF({QPointF(12, 40), QPointF(18 + tw, 40), QPointF(26 + tw, 33), QPointF(a.width() - 12, 33)}));
    p.fillRect(QRectF(12, 38, tw + 6, 3), alpha(tone(lv), 210));
    p.setFont(mono(9));
    p.setPen(kEdgeHi);
    p.drawText(QPointF(38 + tw, 27), micro);
    if (lv) {
        const QString tag = lv >= 2 ? "MASTER CAUTION" : "CAUTION";
        const QFont f = mono(12, true);
        const double w = QFontMetricsF(f).horizontalAdvance(tag) + 18;
        const QRectF tr(a.width() - 16 - w, 7, w, 20);
        p.setPen(QPen(tone(lv), 1.5));
        p.setBrush(alpha(tone(lv), 36));
        p.drawRect(tr);
        p.setBrush(Qt::NoBrush);
        glowText(p, tr, Qt::AlignCenter, tag, f, valueTone(lv));
    } else if (!note.isEmpty()) {
        p.setFont(mono(12));
        p.setPen(kCy);
        p.drawText(QRectF(a.width() - 236, 7, 220, 22), Qt::AlignRight | Qt::AlignVCenter, note);
    }
}

// A dial: 270 degrees in 30 segments from lower left, clockwise, lit to frac; ticks every 5% inside it, caution and
// critical marks across it, the value large in the middle, a note under it and the name in brackets below.
struct Mark { double at; QColor c; };
void dial(QPainter& p, QPointF c, double frac, int lv, const QString& value, const QString& unit, const QString& sub, const QString& name,
          std::initializer_list<Mark> marks) {
    const double r = 38, a0 = 135, sw = 270;
    const int N = 30;
    auto pt = [&](double a, double rr) { return c + QPointF(rr * std::cos(a * kDeg), rr * std::sin(a * kDeg)); };
    p.setPen(QPen(QColor(29, 61, 74), 1, Qt::DotLine));
    p.drawEllipse(c, 49.0, 49.0);
    for (int k = 0; k <= 20; ++k) {
        const double a = a0 + sw * k / 20.0;
        p.setPen(QPen(k % 5 ? kEdge : kEdgeHi, k % 5 ? 1.0 : 1.5));
        p.drawLine(pt(a, k % 5 ? 30 : 27), pt(a, 32.5));
    }
    QPainterPath lit, dim;
    const QRectF box(c.x() - r, c.y() - r, 2 * r, 2 * r);
    for (int i = 0; i < N; ++i) {
        const double s = a0 + sw * i / N + 1.2, e = a0 + sw * (i + 1) / N - 1.2;
        QPainterPath& path = (i + 0.5) / N <= frac ? lit : dim;
        path.arcMoveTo(box, -s);   // Qt measures angles anticlockwise; ours run clockwise on screen
        path.arcTo(box, -s, -(e - s));
    }
    p.setPen(QPen(dimTone(lv), 9, Qt::SolidLine, Qt::FlatCap));
    p.drawPath(dim);
    glowPath(p, lit, tone(lv), 9);
    for (const Mark& m : marks) glowLine(p, pt(a0 + sw * m.at, 31), pt(a0 + sw * m.at, 47), m.c, 3);
    // The number large, its unit small under it: beside it, even small, the pair crowded the arc
    glowText(p, QRectF(c.x() - 30, c.y() - 20, 60, 28), Qt::AlignCenter, value, fitFont(value, 24, 54), valueTone(lv));
    if (!unit.isEmpty()) {
        p.setFont(mono(10, true));
        p.setPen(valueTone(lv));
        p.drawText(QRectF(c.x() - 24, c.y() + 7, 48, 13), Qt::AlignCenter, unit);
    }
    p.setFont(mono(10));   // in the gap at the bottom of the arc, below its ends
    p.setPen(kSub);
    p.drawText(QRectF(c.x() - 48, c.y() + 28, 96, 13), Qt::AlignCenter, sub);
    p.setPen(QPen(kEdgeHi, 1.5));
    for (double sx : {-1.0, 1.0}) {
        const double x0 = c.x() + sx * 25, x1 = c.x() + sx * 30;
        p.drawPolyline(QPolygonF({QPointF(x0, c.y() + 42), QPointF(x1, c.y() + 42), QPointF(x1, c.y() + 58), QPointF(x0, c.y() + 58)}));
    }
    p.setFont(mono(14, true));
    p.setPen(labelTone(lv));
    p.drawText(QRectF(c.x() - 30, c.y() + 42, 60, 17), Qt::AlignCenter, name);
}

// A segmented bar in a thin box: n cells, lit to frac in col, the rest dim
void segBar(QPainter& p, const QRectF& r, double frac, int n, const QColor& col, const QColor& dimC, const QColor& edge, bool glow = false) {
    if (glow) { p.setPen(QPen(alpha(col, 60), 5)); p.setBrush(Qt::NoBrush); p.drawRect(r); }
    p.setPen(QPen(edge, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);
    const QRectF in = r.adjusted(2.5, 2.5, -2.5, -2.5);
    const double gap = 2, cw = (in.width() - gap * (n - 1)) / n;
    p.setPen(Qt::NoPen);
    for (int i = 0; i < n; ++i) {
        p.setBrush((i + 0.5) / n <= frac ? col : dimC);
        p.drawRect(QRectF(in.left() + i * (cw + gap), in.top(), cw, in.height()));
    }
    p.setBrush(Qt::NoBrush);
}
void barMark(QPainter& p, const QRectF& r, double at, const QColor& c) {
    const double x = r.left() + r.width() * std::clamp(at, 0.0, 1.0);
    glowLine(p, QPointF(x, r.top() - 5), QPointF(x, r.bottom() + 5), c, 2);
}
// A centred bar for a signed load: zero sits where the limits put it (neg of neg+pos from the left), cells light from
// zero toward the value, and the ends are the limits
void centreBar(QPainter& p, const QRectF& r, double v, double neg, double pos, int lv) {
    p.setPen(QPen(edgeTone(lv), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);
    const QRectF in = r.adjusted(2.5, 2.5, -2.5, -2.5);
    const int n = 20;
    const double gap = 1.5, cw = (in.width() - gap * (n - 1)) / n, span = neg + pos;
    const double z = neg / span, f = std::clamp((v + neg) / span, 0.0, 1.0);
    p.setPen(Qt::NoPen);
    for (int i = 0; i < n; ++i) {
        const double m = (i + 0.5) / n;
        p.setBrush((m >= std::min(z, f) && m <= std::max(z, f)) ? tone(lv) : dimTone(lv));
        p.drawRect(QRectF(in.left() + i * (cw + gap), in.top(), cw, in.height()));
    }
    p.setBrush(Qt::NoBrush);
    const double x = r.left() + r.width() * z;
    p.setPen(QPen(kWh, 2));
    p.drawLine(QPointF(x, r.top() - 4), QPointF(x, r.bottom() + 4));
}
void rowName(QPainter& p, const QRectF& r, const QString& s, int px = 14) {
    p.setFont(mono(px, true));
    p.setPen(kLbl);
    p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, s);
}
void chip(QPainter& p, const QRectF& r, const QString& k, const QString& v, int lv) {
    p.setPen(QPen(lv ? edgeTone(lv) : kEdge, 1.5));
    p.setBrush(QColor(10, 22, 29));
    p.drawPolygon(chamfer2(r, 9));
    p.setBrush(Qt::NoBrush);
    p.setFont(mono(10));
    p.setPen(kSub);
    p.drawText(QRectF(r.left() + 8, r.top() + 4, r.width() - 14, 13), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(p.font()).elidedText(k, Qt::ElideRight, r.width() - 14));
    p.setFont(fitFont(v, 13, r.width() - 14));
    p.setPen(valueTone(lv));
    p.drawText(QRectF(r.left() + 8, r.top() + 17, r.width() - 14, 18), Qt::AlignLeft | Qt::AlignVCenter, v);
}
QString doseText(double sv) { return sv < 0.01 ? fmt(sv * 1000, 2) + " mSv" : sv < 1 ? fmt(sv * 1000, 0) + " mSv" : fmt(sv, 2) + " Sv"; }
} // namespace sty

// SYSTEMS: heat, hull, radiation and oxygen dials; the coilguns, g-load, and propellant with its delta-v; five chips
void taskSystems(QPainter& p, const QSizeF& a, const HudContext& c) {
    sty::gBlinkClock = c.wallClock;
    using namespace sty;
    const World& w = *c.world;
    const Ship& s = w.ship;
    const Telemetry& t = s.tel;
    const double heat = s.heat / s.spec->heatMax, hull = w.self.health / kShipHealth, o2 = s.o2 / kO2Reserve;
    const double prop = s.spec->propMax > 0 ? s.prop / s.spec->propMax : 0;
    const int lHeat = hiLevel(heat, 0.7, 0.9), lHull = loLevel(hull, 0.5, 0.3), lRad = hiLevel(s.dose, kDoseCaution, kDoseCritical),
              lO2 = loLevel(o2, kO2Caution, kO2Critical), lProp = s.prop < 800 ? 2 : prop < 0.25 ? 1 : 0;
    const bool limiting = t.burning && t.throttle < 0.999;   // the g-governor is holding the drives back
    const int lG = limiting ? 1 : 0;
    const bool empty = !s.ammo.empty() && ammoLeft(s) == 0;
    const int lCoil = empty ? 2 : t.coilAligning ? 1 : 0;
    const int lv = std::max({lHeat, lHull, lRad, lO2, lProp, lG, lCoil});
    panelBase(p, a, lv);
    panelHeader(p, a, "SYSTEMS", "SYS.MON // " + QString::fromStdString(s.spec->name).toUpper(), lv);

    // Heat's trend from a measured rate over half a second (the screen redraws at 10 Hz)
    static double h0 = -1, t0 = 0, hRate = 0;
    if (h0 < 0 || w.time < t0 || w.time - t0 >= 0.5) { if (h0 >= 0 && w.time > t0) hRate = (heat - h0) / (w.time - t0); h0 = heat; t0 = w.time; }
    const double bt = battleTimer(s);
    const QString heatSub = bt < 600 ? "cut " + fmtTime(bt) : hRate > 0.002 ? QString("rising") : hRate < -0.002 ? QString("falling") : QString("steady");
    const double x0 = 69, dx = 124.7, cy = 98;
    dial(p, {x0, cy}, heat, lHeat, fmt(100 * heat, 0), "%", heatSub, "HEAT", {{0.7, kAm}, {0.9, kRd}});
    dial(p, {x0 + dx, cy}, hull, lHull, fmt(100 * hull, 0), "%", "integrity", "HULL", {{0.5, kAm}, {0.3, kRd}});
    const double radScale = 1.2 * kDoseCritical;   // Sv at the dial's end
    const bool sv = s.dose >= 1;   // dose in mSv to 999, then Sv
    dial(p, {x0 + 2 * dx, cy}, s.dose / radScale, lRad, sv ? fmt(s.dose, 2) : fmt(s.dose * 1000, s.dose < 0.01 ? 2 : s.dose < 0.1 ? 1 : 0), sv ? "Sv" : "mSv",
         fmt(s.doseRate * 3600e3, 1) + " mSv/h", "RAD",
         {{kDoseCaution / radScale, kAm}, {kDoseCritical / radScale, kRd}});
    dial(p, {x0 + 3 * dx, cy}, o2, lO2, fmt(100 * o2, 0), "%", fmt(s.o2 / kO2Use / 3600, 0) + " h left", "O2", {{kO2Caution, kAm}, {kO2Critical, kRd}});

    p.fillRect(QRectF(14, 160, a.width() - 28, 1), QColor(29, 61, 74));
    // G-load on the pilot, pod frame, one centred bar per axis: eyeballs in/out (Gx), head-to-seat (Gz), side to side
    // (Gy). People take far more +G than -G, so each zero sits where that axis's limits put it. Amber while the
    // governor is holding the drives back on that axis
    rowName(p, QRectF(14, 164, 50, 32), "G");
    const Vec3 gl = s.qPod.conj().rotate(t.accel / env::kG0);   // +Z eyeballs-in, +Y head-to-seat, X lateral
    const GLimits& L = s.spec->g;
    struct Ax { const char* n; double v, neg, pos; bool lim; };
    const std::string gov = limiting ? t.govAxis : std::string();
    const Ax ax[] = {{"Gx", gl.z, L.xNeg, L.xPos, gov.find("Gx") != std::string::npos}, {"Gz", gl.y, L.zNeg, L.zPos, gov.find("Gz") != std::string::npos},
                     {"Gy", -gl.x, L.y, L.y, gov == "Gy"}};
    const double aw = (a.width() - 28 - 60) / 3;
    for (int i = 0; i < 3; ++i) {
        const double ax0 = 74 + i * aw;
        const int lvA = ax[i].lim ? 1 : std::fabs(ax[i].v) > (ax[i].v >= 0 ? ax[i].pos : ax[i].neg) ? 2 : 0;
        p.setFont(mono(11, true));
        p.setPen(kSub);
        p.drawText(QRectF(ax0, 164, 24, 32), Qt::AlignLeft | Qt::AlignVCenter, ax[i].n);
        centreBar(p, QRectF(ax0 + 24, 173, aw - 76, 14), ax[i].v, ax[i].neg, ax[i].pos, lvA);
        p.setFont(mono(14, true));
        p.setPen(valueTone(lvA));
        p.drawText(QRectF(ax0 + aw - 50, 164, 44, 32), Qt::AlignRight | Qt::AlignVCenter, (ax[i].v < -0.05 ? "−" : "") + fmt(std::fabs(ax[i].v), 1));
    }
    // Propellant and delta-v on one bar: the fill is propellant; the scale under it is delta-v. dv = ve ln(m / (m - p)),
    // so its marks spread out toward the full end: the last tonnes buy the least. The exhaust velocity sets the scale
    rowName(p, QRectF(14, 204, 50, 18), "PROP");
    p.setFont(mono(11));
    p.setPen(kSub);
    p.drawText(QRectF(14, 222, 50, 14), Qt::AlignLeft | Qt::AlignVCenter, "Δv");
    const QRectF pr(74, 205, a.width() - 28 - 60 - 150, 16);
    segBar(p, pr, prop, 30, tone(lProp), dimTone(lProp), edgeTone(lProp));
    barMark(p, pr, 800 / std::max(1.0, s.spec->propMax), kAm);   // the LOW PROPELLANT line
    const double dry = s.mp.mass - s.prop, ve = s.exhaustVel;
    if (dry > 0 && ve > 0 && s.spec->propMax > 0) {
        const double dvMax = ve * std::log((dry + s.spec->propMax) / dry);
        const double step = dvMax > 30e3 ? 10e3 : dvMax > 12e3 ? 5e3 : dvMax > 5e3 ? 2e3 : 1e3;
        p.setFont(mono(10));
        for (double k = step; k < dvMax - step * 0.3; k += step) {
            const double x = pr.left() + pr.width() * dry * (std::exp(k / ve) - 1) / s.spec->propMax;
            p.setPen(QPen(kEdgeHi, 1.5));
            p.drawLine(QPointF(x, pr.bottom() + 1), QPointF(x, pr.bottom() + 6));
            p.setPen(kSub);
            p.drawText(QRectF(x - 16, pr.bottom() + 6, 32, 12), Qt::AlignCenter, fmt(k / 1000, 0));
        }
    }
    p.setFont(mono(17, true));
    p.setPen(valueTone(lProp));
    p.drawText(QRectF(pr.right() + 6, 202, 144, 20), Qt::AlignRight | Qt::AlignVCenter, fmt(s.prop / 1000, 2) + " t");
    p.setFont(mono(13, true));
    p.drawText(QRectF(pr.right() + 6, 221, 144, 16), Qt::AlignRight | Qt::AlignVCenter, "Δv " + fmt(s.deltaV() / 1000, 1) + " km/s");
    p.setFont(mono(10));
    p.setPen(kSub);
    p.drawText(QRectF(pr.right() + 6, 237, 144, 12), Qt::AlignRight | Qt::AlignVCenter, "ve " + fmt(ve / 1000, 0) + " km/s [PgUp/Dn]");
    // Chips: the coilguns (until the armament display), the drives, radiators, gimbal lock and RCS jets
    const bool noGuns = s.ammo.empty() && s.spec->repeaters.muzzles.empty();
    const QString coil = s.ammo.empty() ? QString("none") : ammoText(s, "|") + " " + (empty ? "EMPTY" : t.coilAligning ? "ALN" : s.coilCooldown > 0 ? "CHG" : "RDY");
    QString drive = "COAST";
    if (t.burning) drive = "BURN " + fmt(t.throttle * 100, 0) + "%";
    else if (t.rcsOnly) drive = "RCS";
    else if (t.hasCmd) drive = "ALIGN " + fmt(t.alignErrDeg, 0) + "°";
    // Dampeners on: the drive flies relative to the target, named on the chip's value line. The label reads DAMPENED TO
    // off the main drive (holding still against it, or moving on the RCS) and REL and the throttle while burning.
    // Switched on with no target yet: amber until one is locked.
    QString driveKey = "DRIVE";
    int driveLv = 0;
    if (c.dampenOn) {
        if (w.focusValid()) {
            driveKey = t.burning ? "REL " + drive : QString("DAMPENED TO");
            drive = QString::fromStdString(w.remote(w.focusId)->name).toUpper();
        } else { driveKey = "DAMPENERS"; drive = "NO TARGET"; driveLv = 1; }
    }
    const QString rads = s.radExt > 0.98 ? "DEPLOYED" : s.radExt < 0.02 ? "STOWED" : "MOVING";
    struct Ch { QString k, v; int lv; };
    std::vector<Ch> chips{{noGuns ? "GUNS" : "COIL", noGuns ? QString("NONE") : coil, lCoil}, {driveKey, drive, driveLv}, {"RADIATORS", rads, s.radExt < 0.02 ? 1 : 0}};
    if (s.spec->control != ControlStyle::Fixed)
        chips.push_back({s.spec->control == ControlStyle::Turret ? "TURRET [Z]" : "GIMBAL [Z]", t.gimbalLocked ? "LOCKED" : "FREE", t.gimbalLocked ? 1 : 0});
    chips.push_back({"RCS JETS", QString::number(jetsFiring(s)), 0});
    const double cw = (a.width() - 28 - 6.0 * (chips.size() - 1)) / chips.size();
    for (size_t i = 0; i < chips.size(); ++i) chip(p, QRectF(14 + i * (cw + 6), 258, cw, 46), chips[i].k, chips[i].v, chips[i].lv);
}

// Contacts other than the target, nearest first, with a bearing scope (pod frame: up is ahead) and the HUD's words;
// hostiles in red, friends in green
void contactRows(QPainter& p, const QSizeF& a, const HudContext& c, double top, int maxRows, bool hostileOnly) {
    using namespace sty;
    const World& w = *c.world;
    const Ship& s = w.ship;
    std::vector<std::pair<double, const RemoteShip*>> others;
    for (const RemoteShip& o : w.remotes)
        if (o.st.alive && o.id != w.focusId && (!hostileOnly || (o.faction != w.localFaction && o.faction != kNeutralFaction))) others.push_back({norm(o.pos - s.pos), &o});
    std::sort(others.begin(), others.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    p.setFont(mono(10));
    p.setPen(kSub);
    const QString what = hostileOnly ? (w.focusAlive() ? "OTHER HOSTILES" : "HOSTILES") : (w.focusAlive() ? "OTHER CONTACTS" : "CONTACTS");
    p.drawText(QRectF(16, top, 300, 14), Qt::AlignLeft | Qt::AlignVCenter, others.empty() ? "NO " + what : QString("%1 // %2").arg(what).arg(others.size()));
    for (size_t i = 0; i < std::min<size_t>(size_t(maxRows), others.size()); ++i) {
        const QRectF rr(14, top + 16 + i * 30.0, a.width() - 28, 27);
        const RemoteShip& o = *others[i].second;
        const bool neutral = o.faction == kNeutralFaction, foe = o.faction != w.localFaction && !neutral;
        QColor fc = foe ? kHostile : kGreen, fe = foe ? kHostileEdge : QColor(60, 120, 80), fs = foe ? QColor(201, 138, 130) : QColor(130, 190, 150);
        if (neutral) { fc = kNeutral; fe = QColor(86, 80, 130); fs = QColor(160, 152, 200); }
        p.setPen(QPen(fe, 1.5));
        p.setBrush(QColor(16, 22, 26));
        p.drawPolygon(chamfer2(rr, 8));
        p.setBrush(Qt::NoBrush);
        const Vec3 uu = s.qPod.conj().rotate(normalized(o.pos - s.pos));   // pod frame: +X left, +Y up, +Z ahead
        const double el = std::asin(std::clamp(uu.y, -1.0, 1.0)) / kDeg;
        const double hx = -uu.x, hy = -uu.y, hn = std::hypot(hx, hy);
        const QString side = hn > 1e-3 && hx / hn < -0.3 ? "left" : hn > 1e-3 && hx / hn > 0.3 ? "right" : "";
        const QString where = uu.z < -0.5 ? (side.isEmpty() ? "Behind" : "Behind " + side)
                            : uu.z > 0.5 ? "Ahead" : side.isEmpty() ? (el > 0 ? "Above" : "Below") : side == "left" ? "Left" : "Right";
        const QPointF sc(rr.left() + 20, rr.center().y());
        p.setPen(QPen(kEdgeHi, 1.2, Qt::DashLine));
        p.drawEllipse(sc, 10.0, 10.0);
        p.setPen(Qt::NoPen);
        p.setBrush(kSub);
        p.drawPolygon(QPolygonF({sc + QPointF(0, -8), sc + QPointF(-2.5, -4), sc + QPointF(2.5, -4)}));
        const double brg = std::atan2(-uu.x, uu.z);   // 0 ahead, + right
        p.setBrush(fc);
        p.drawEllipse(sc + QPointF(6 * std::sin(brg), -6 * std::cos(brg)), 3.0, 3.0);
        p.setBrush(Qt::NoBrush);
        p.setFont(mono(14, true));
        p.setPen(fc);
        p.drawText(QRectF(rr.left() + 38, rr.top(), 150, rr.height()), Qt::AlignLeft | Qt::AlignVCenter, where);
        p.setFont(mono(11));
        p.setPen(fs);
        p.drawText(QRectF(rr.left() + 186, rr.top(), 110, rr.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   QString::fromStdString(o.spec->name).toUpper().left(14));
        p.setFont(mono(12, true));
        p.setPen(fc);
        p.drawText(QRectF(rr.right() - 170, rr.top(), 62, rr.height()), Qt::AlignRight | Qt::AlignVCenter, el > 10 ? "HIGH" : el < -10 ? "LOW" : "LEVEL");
        p.setFont(mono(14, true));
        p.setPen(kWh);
        const double dd = others[i].first;
        p.drawText(QRectF(rr.right() - 96, rr.top(), 84, rr.height()), Qt::AlignRight | Qt::AlignVCenter, dd < 10000 ? fmt(dd / 1000, 1) + " km" : fmtDist(dd));
    }
}

// A ship's hull as seen from our seat: its surface points projected square to the line of sight (our pod's up is up),
// the far side dimmer, an amber arrow for its nose (where its drives push) and a red tick for its pod's aim when that
// differs. Returns the aspect: degrees between its nose and the line to us (0 = nose on)
double drawSeenHull(QPainter& p, const QRectF& box, const RemoteShip& t, const Ship& me) {
    using namespace sty;
    const Vec3 f = normalized(t.pos - me.pos), upW = me.qPod.rotate(Vec3{0, 1, 0});
    const Vec3 left = normalized(cross(upW, f)), up = cross(f, left);
    const double R = std::max(1.0, t.spec->boundRadius), k = 0.42 * std::min(box.width(), box.height()) / R;
    const QPointF c = box.center();
    auto P = [&](const Vec3& v) { return QPointF(c.x() - dot(v, left) * k, c.y() - dot(v, up) * k); };
    QPolygonF bins[4];
    for (const Vec3& b : hullPoints(*t.spec)) {
        const Vec3 v = t.q.rotate(b);
        const double depth = std::clamp(dot(v, f) / R, -1.0, 1.0);   // + far side
        bins[std::clamp(int((1 - depth) * 2), 0, 3)] << P(v);
    }
    for (int i = 0; i < 4; ++i) {
        QColor col = kHostile;
        col.setAlpha(50 + 55 * i);
        p.setPen(QPen(col, 2.4));
        p.drawPoints(bins[i]);
    }
    const Vec3 nose = t.q.rotate(Vec3{0, 0, 1}), aim = t.qPod.rotate(Vec3{0, 0, 1});
    const QPointF tip = P(nose * (R * 1.15));
    glowLine(p, c, tip, kAm, 2.5);
    const QPointF d = tip - c;
    const double dl = std::hypot(d.x(), d.y());
    if (dl > 6) {   // an arrowhead while the nose isn't pointed straight along the line of sight
        const QPointF u = d / dl, n(-u.y(), u.x());
        p.setPen(Qt::NoPen);
        p.setBrush(kAm);
        p.drawPolygon(QPolygonF({tip + u * 7, tip - u * 4 + n * 5, tip - u * 4 - n * 5}));
        p.setBrush(Qt::NoBrush);
    } else {   // end-on: a ring if it points at us, a cross if away
        p.setPen(QPen(kAm, 2));
        if (dot(nose, f) < 0) p.drawEllipse(c, 7.0, 7.0);
        else { p.drawLine(c + QPointF(-6, -6), c + QPointF(6, 6)); p.drawLine(c + QPointF(-6, 6), c + QPointF(6, -6)); }
    }
    if (dot(aim, nose) < 0.995) glowLine(p, c, P(aim * (R * 0.9)), kRd, 2);
    return std::acos(std::clamp(-dot(nose, f), -1.0, 1.0)) / kDeg;
}

// NAVIGATION in a fight: the target drawn as we see it (identity and attitude at a glance), its name, class, range,
// closing speed and hull; under it the other hostiles by range with bearing scopes. Weapon timing stays at the aim
void navFight(QPainter& p, const QSizeF& a, const HudContext& c) {
    sty::gBlinkClock = c.wallClock;
    using namespace sty;
    const World& w = *c.world;
    const Ship& s = w.ship;
    const RemoteShip* tgt = w.remote(w.focusId);
    const Vec3 d = w.focusPos() - s.pos;
    const double range = norm(d), closure = -dot(w.focusVel() - s.vel, d) / std::max(1.0, range);   // m/s, + closing
    panelBase(p, a, 0);
    panelHeader(p, a, "TARGETING", "TAC // LOCKED", 0, "vs " + refFrameName(shownRef(w, c.ref), &w));
    // The target: a chamfered box, the hull view on the left, the numbers on the right
    const QRectF tb(14, 50, a.width() - 28, 150);
    p.setPen(QPen(kHostileEdge, 1.5));
    p.setBrush(QColor(255, 70, 50, 15));
    p.drawPolygon(chamfer(tb, 10));
    p.setBrush(Qt::NoBrush);
    QPainterPath br;
    br.moveTo(tb.left(), tb.top() + 14); br.lineTo(tb.left(), tb.top()); br.lineTo(tb.left() + 14, tb.top());
    br.moveTo(tb.right() - 14, tb.bottom()); br.lineTo(tb.right(), tb.bottom()); br.lineTo(tb.right(), tb.bottom() - 14);
    glowPath(p, br, QColor(255, 90, 72), 2.5);
    const QRectF view(tb.left() + 6, tb.top() + 6, 190, tb.height() - 12);
    p.setPen(QPen(QColor(122, 51, 48, 160), 1, Qt::DotLine));   // a sight ring behind the hull
    p.drawEllipse(view.center(), 62.0, 62.0);
    p.drawLine(QPointF(view.center().x() - 70, view.center().y()), QPointF(view.center().x() + 70, view.center().y()));
    p.drawLine(QPointF(view.center().x(), view.center().y() - 70), QPointF(view.center().x(), view.center().y() + 70));
    double aspect = -1;
    if (tgt) { p.save(); p.setClipRect(view); aspect = drawSeenHull(p, view, *tgt, s); p.restore(); }
    if (aspect >= 0) {
        const QString as = aspect < 30 ? "NOSE ON" : aspect > 150 ? "TAIL ON" : "BEAM";
        p.setFont(mono(10, true));
        p.setPen(kAm);
        p.drawText(QRectF(view.left() + 4, view.bottom() - 14, view.width(), 13), Qt::AlignLeft | Qt::AlignVCenter, as + " " + fmt(aspect, 0) + "°");
    }
    const double x0 = view.right() + 12, iw = tb.right() - 12 - x0;
    p.setFont(mono(10));
    p.setPen(QColor(201, 138, 130));
    const QString cls = tgt ? QString::fromStdString(tgt->spec->name).toUpper() : QString();
    p.drawText(QRectF(x0, tb.top() + 6, iw, 14), Qt::AlignLeft | Qt::AlignVCenter, "TARGET // LOCKED");
    const QString name = focusName(w);
    glowText(p, QRectF(x0, tb.top() + 20, iw, 26), Qt::AlignLeft | Qt::AlignVCenter, name, fitFont(name, 21, iw), QColor(255, 106, 90));
    p.setFont(fitFont(cls, 11, iw, false));
    p.setPen(QColor(201, 138, 130));
    p.drawText(QRectF(x0, tb.top() + 46, iw, 14), Qt::AlignLeft | Qt::AlignVCenter, cls);
    glowText(p, QRectF(x0, tb.top() + 60, iw, 38), Qt::AlignLeft | Qt::AlignVCenter, fmtDist(range), fitFont(fmtDist(range), 32, iw), kWh);
    // closing speed as one line: amber from 20 m/s closing, red from 100 (the dial cost a third of the screen)
    const QColor cc = closure < 20 ? kWh : closure < 100 ? kAm : kRd;
    p.setFont(mono(16, true));
    p.setPen(cc);
    const QString cl = (closure >= 0 ? "+" : "−") + fmt(std::fabs(closure), 1);
    p.drawText(QRectF(x0, tb.top() + 98, iw, 20), Qt::AlignLeft | Qt::AlignVCenter, cl);
    p.setFont(mono(10));
    p.setPen(kSub);
    p.drawText(QRectF(x0 + QFontMetricsF(mono(16, true)).horizontalAdvance(cl) + 6, tb.top() + 100, 120, 18), Qt::AlignLeft | Qt::AlignVCenter,
               closure >= 0 ? "m/s closing" : "m/s opening");
    const double th = tgt ? tgt->st.health / kShipHealth : 0;
    const int lT = loLevel(th, 0.5, 0.3);   // the target's state, in the same colours as our own
    p.setFont(mono(10));
    p.setPen(QColor(201, 138, 130));
    p.drawText(QRectF(x0, tb.top() + 124, 34, 14), Qt::AlignLeft | Qt::AlignVCenter, "HULL");
    segBar(p, QRectF(x0 + 36, tb.top() + 126, iw - 36 - 48, 11), th, 20, lT == 2 ? kRd : lT == 1 ? kAm : kHostile, QColor(42, 26, 26), kHostileEdge);
    p.setFont(mono(12, true));
    p.setPen(lT ? valueTone(lT) : kHostile);
    p.drawText(QRectF(tb.right() - 12 - 46, tb.top() + 122, 46, 18), Qt::AlignRight | Qt::AlignVCenter, fmt(100 * th, 0) + "%");
    contactRows(p, a, c, 204, 3, true);
}

// ARMAMENT: one row per mount, whatever the ship carries. Coilguns: rounds left, the shared capacitor's charge and the state
// word. Repeaters: unlimited rounds but limited by waste heat, so the bar is the ship's heat against the drive-cut line.
// Rows share the screen's height, so any number of mounts fits
void taskArmament(QPainter& p, const QSizeF& a, const HudContext& c) {
    using namespace sty;
    gBlinkClock = c.wallClock;
    const World& w = *c.world;
    const Ship& s = w.ship;
    const Telemetry& t = s.tel;
    const CoilgunSpec& cg = s.spec->coilguns;
    const RepeaterSpec& rp = s.spec->repeaters;
    const double heat = s.heat / s.spec->heatMax;
    struct Mount { QString name, kind, bar, right, count, state; double frac, sub = -1; int lv; };
    std::vector<Mount> ms;
    if (!rp.muzzles.empty()) {
        const int lv = hiLevel(heat, 0.7, 0.9);
        ms.push_back({"REPEATER", QString("PLASMA ×%1 · %2/s").arg(rp.muzzles.size()).arg(fmt(rp.rate, 0)), "HEAT", fmt(100 * heat, 0) + "% · cut 90%",
                      "∞", t.firing ? "FIRE" : t.inhibit ? "HOLD" : heat >= 0.9 ? "HOT" : "RDY", heat, -1, t.firing ? 0 : lv});
    }
    const double charge = cg.cooldown > 0 ? std::clamp(1 - s.coilCooldown / cg.cooldown, 0.0, 1.0) : 1;
    for (size_t i = 0; i < cg.muzzles.size() && i < s.ammo.size(); ++i) {
        const int n = s.ammo[i];
        const QString side = cg.muzzles.size() == 2 ? (i == 0 ? " L" : " R") : cg.muzzles.size() > 1 ? QString(" %1").arg(i + 1) : QString();
        const QString st = n == 0 ? "EMPTY" : t.coilAligning ? "ALN" : s.coilCooldown > 0 ? "CHG" : "RDY";
        ms.push_back({"COIL" + side, (cg.slugMass >= 1 ? "COILGUN · " + fmt(cg.slugMass, cg.slugMass < 10 ? 1 : 0) + " kg SLUG" : "COILGUN · " + fmt(cg.slugMass * 1000, 0) + " g SLUG"), "ROUNDS",
                      "slug " + fmt(cg.slugLife, 1) + " s", QString::number(n), st, cg.rounds > 0 ? double(n) / cg.rounds : 0, charge,
                      n == 0 ? 2 : t.coilAligning ? 1 : 0});
    }
    int lv = 0;
    for (const Mount& m : ms) lv = std::max(lv, m.lv == 2 ? 1 : m.lv);   // an empty gun is caution for the panel, not master caution
    panelBase(p, a, lv);
    panelHeader(p, a, "ARMAMENT", QString("ARM // %1 MOUNTS").arg(ms.size()), lv);
    if (ms.empty()) {
        p.setFont(mono(16, true));
        p.setPen(kSub);
        p.drawText(QRectF(0, 50, a.width(), a.height() - 60), Qt::AlignCenter, "UNARMED");
        return;
    }
    const double top = 50, gap = 6, rh = std::min(64.0, (a.height() - top - 12 - gap * (ms.size() - 1)) / ms.size());
    for (size_t i = 0; i < ms.size(); ++i) {
        const Mount& m = ms[i];
        const QRectF rr(14, top + i * (rh + gap), a.width() - 28, rh);
        const QColor col = tone(m.lv);
        p.setPen(QPen(edgeTone(m.lv), 1.5));
        p.setBrush(QColor(11, 20, 25));
        p.drawPolygon(chamfer2(rr, 10));
        p.setBrush(Qt::NoBrush);
        const double nameW = std::min(150.0, rr.width() * 0.3), stW = 58, cntW = 52;
        glowText(p, QRectF(rr.left() + 12, rr.top() + 4, nameW, rh * 0.55), Qt::AlignLeft | Qt::AlignBottom, m.name, fitFont(m.name, 17, nameW), m.lv ? valueTone(m.lv) : kWh);
        p.setFont(fitFont(m.kind, 9, nameW, false));
        p.setPen(kSub);
        p.drawText(QRectF(rr.left() + 12, rr.top() + rh * 0.58, nameW, rh * 0.36), Qt::AlignLeft | Qt::AlignTop, m.kind);
        const double bx = rr.left() + 18 + nameW, bw = rr.right() - stW - cntW - 16 - bx;
        const double by = rr.top() + rh * 0.24, bh = std::max(8.0, rh * 0.22);
        segBar(p, QRectF(bx, by, bw, bh), m.frac, 24, col, dimTone(m.lv), edgeTone(m.lv));
        if (m.name == "REPEATER") barMark(p, QRectF(bx, by, bw, bh), 0.9, kRd);
        if (m.sub >= 0) {   // the capacitor's charge, a thin line under the rounds
            p.fillRect(QRectF(bx, by + bh + 3, bw, 3), kCellDim);
            p.fillRect(QRectF(bx, by + bh + 3, bw * m.sub, 3), m.sub >= 1 ? kWh : QColor(159, 188, 203));
        }
        p.setFont(mono(9));
        p.setPen(kSub);
        p.drawText(QRectF(bx, by + bh + 7, bw, 12), Qt::AlignLeft | Qt::AlignVCenter, m.bar + (m.sub >= 0 ? " · CHARGE" : ""));
        p.drawText(QRectF(bx, by + bh + 7, bw, 12), Qt::AlignRight | Qt::AlignVCenter, m.right);
        p.setFont(fitFont(m.count, 22, cntW));
        p.setPen(m.lv ? valueTone(m.lv) : kWh);
        p.drawText(QRectF(rr.right() - stW - cntW - 8, rr.top(), cntW, rh), Qt::AlignRight | Qt::AlignVCenter, m.count);
        p.setFont(fitFont(m.state, 13, stW - 6));
        p.setPen(m.state == "FIRE" ? kCy : m.lv ? valueTone(m.lv) : m.state == "CHG" ? QColor(159, 188, 203) : kWh);   // CHG is routine: dim
        p.drawText(QRectF(rr.right() - stW, rr.top(), stW - 8, rh), Qt::AlignRight | Qt::AlignVCenter, m.state);
    }
}

// The radar on a cockpit screen, in the screens' look (the HUD's copy stands down while one shows it)
void taskRadarScreen(QPainter& p, const QSizeF& a, const HudContext& c) {
    using namespace sty;
    gBlinkClock = c.wallClock;
    panelBase(p, a, 0);
    panelHeader(p, a, "RADAR", "SCOPE // POD FRAME", 0);
    // The scope fills the glass: as wide as the screen, as tall as leaves room for the range label above and the zone below
    const QRectF room(14, 50, a.width() - 28, a.height() - 50 - 30);
    const double Rx = room.width() / 2, Ry = std::min(room.height() / 2 - 8, Rx);
    drawRadar(p, c, QPointF(room.center().x(), room.top() + 8 + Ry), Rx, Ry);
}

// The centre console: our ship and its pod against the aim, in the screens' look. The edge takes the hull's level;
// with the damage milestone each part will light by its own state
void taskShip(QPainter& p, const QSizeF& a, const HudContext& c) {
    sty::gBlinkClock = c.wallClock;
    using namespace sty;
    const World& w = *c.world;
    const Ship& s = w.ship;
    const int lv = w.self.alive ? loLevel(w.self.health / kShipHealth, 0.5, 0.3) : 2;
    panelBase(p, a, lv);
    panelHeader(p, a, "SHIP", "POD vs AIM // " + QString::fromStdString(s.spec->name).toUpper(), lv);
    if (!w.self.alive) return;
    const double lw = 74;   // the thrust lever's column on the right
    const QRectF mapArea(10, 48, a.width() - 20 - lw, a.height() - 58);
    const QColor tone = lv == 2 ? kRd : lv == 1 ? kAm : kCy;
    if (!drawShipMap(p, c, mapArea, tone)) drawBodyDiagram(p, s, mapArea, tone);
    gimbalTag(p, QSizeF(a.width() - lw, a.height()), s, 52);
    // The thrust limit lever (second wheel, [ and ]): a tall bar filled to the limit, amber below full; under it the
    // dampeners' switch, and FINE while proximity shaping holds the thrust back
    const double x0 = a.width() - 10 - lw + 8, bw = 22, top = 70, bot = a.height() - 74;
    const QRectF bar(x0 + (lw - 16 - bw) / 2, top, bw, bot - top);
    const double f = std::clamp(c.thrustLimit, 0.0, 1.0);
    const QColor lc = f < 0.999 ? kAm : kCy;
    p.setFont(mono(10));
    p.setPen(kSub);
    p.drawText(QRectF(x0, 50, lw - 16, 14), Qt::AlignCenter, "THRUST");
    p.setPen(QPen(kEdge, 1.2));
    p.setBrush(QColor(16, 22, 26));
    p.drawRect(bar);
    p.setPen(Qt::NoPen);
    p.setBrush(alpha(lc, 170));
    p.drawRect(QRectF(bar.left() + 2, bar.bottom() - 2 - (bar.height() - 4) * f, bar.width() - 4, (bar.height() - 4) * f));
    p.setPen(QPen(kSub, 1));
    for (int i = 1; i < 4; ++i) { const double y = bar.bottom() - bar.height() * i / 4; p.drawLine(QPointF(bar.right() + 2, y), QPointF(bar.right() + 6, y)); }
    p.setFont(mono(14, true));
    p.setPen(lc);
    p.drawText(QRectF(x0, bot + 2, lw - 16, 18), Qt::AlignCenter, fmt(100 * f, 0) + "%");
    p.setFont(mono(10, true));
    p.setPen(c.damping ? kCy : c.dampenOn ? kAm : kSub);
    p.drawText(QRectF(x0 - 4, bot + 22, lw - 8, 14), Qt::AlignCenter, c.damping ? "DAMP ON" : c.dampenOn ? "DAMP: NO TGT" : "DAMP [X]");
    if (c.shaped) { p.setPen(kCy); p.drawText(QRectF(x0, bot + 38, lw - 16, 14), Qt::AlignCenter, "FINE"); }
}

// RESUPPLY: a scope looking down our coupling's axis, and the numbers that matter for mating it. The partner coupling is the
// ring (where it is across our axis, rings at 0.1, 1, 5 and 20 m), the cross is how far its face is turned from ours (the
// dashed circle is the magnets' 25 degrees), and the three ticks on the ring are its petals against ours (at the top).
// Both centred, ticks lined up: mated.
void taskResupply(QPainter& p, const QSizeF& a, const HudContext& c) {
    using namespace sty;
    const World& w = *c.world;
    const World::Rendezvous z = w.rendezvous();
    const bool boomHull = w.hasBoom();
    const BoomPartner pt = boomHull ? w.boomPartner() : BoomPartner{};
    using P = BoomState::Phase;
    const P ph = w.boom.phase;
    const QString state = !boomHull ? QString("PROBE") : ph == P::Locked ? QString("LOCKED") : ph == P::Capture ? QString("MAGNETS")
                        : ph == P::Recover ? QString("BROKEN AWAY") : w.boom.extended ? QString("BOOM OUT") : QString("BOOM STOWED");
    const bool tooClose = w.couplingTooClose();
    const int lv = tooClose ? 2 : ph == P::Recover ? 1 : 0;
    panelBase(p, a, lv);
    panelHeader(p, a, "RESUPPLY", "COUPLING // " + state, lv);
    if (!w.self.alive) return;
    // The scope
    const QPointF o(136, 186);
    const double R = 122;
    auto radial = [&](double m) { return R * std::log10(1 + m / 0.1) / std::log10(1 + 20 / 0.1); };
    p.setBrush(Qt::NoBrush);
    for (double m : {0.1, 1.0, 5.0, 20.0}) {
        p.setPen(QPen(m == 1.0 ? kEdgeHi : kEdge, m == 1.0 ? 1.6 : 1));
        const double r = radial(m);
        p.drawEllipse(o, r, r);
        p.setFont(mono(9)); p.setPen(kSub);
        if (m >= 1) p.drawText(QPointF(o.x() + r * 0.72 + 2, o.y() - r * 0.72 - 2), m == 1.0 ? QString("1 MAGNETS") : m == 5.0 ? QString("5 ALIGN") : QString::number(int(m)));
    }
    p.setPen(QPen(kEdge, 1));
    p.drawLine(QPointF(o.x() - R, o.y()), QPointF(o.x() + R, o.y()));
    p.drawLine(QPointF(o.x(), o.y() - R), QPointF(o.x(), o.y() + R));
    // The couplings in wire frame, seen from a little above and behind ours (35 deg): each a square with its petals and an
    // arrow out of its face. Placed where they are across our axis (the rings); turned as they are turned; mated, they make
    // one square, one arrow up and one down.
    const double pitch = 35 * kDeg;
    auto proj = [&](const Vec3& v) { return QPointF(v.x, -(v.y * std::cos(pitch) + v.z * std::sin(pitch))); };   // our face's frame, px
    auto coupling = [&](QPointF c, Vec3 x, Vec3 y, Vec3 n, double h, const QColor& col, double width) {
        p.setPen(QPen(col, width)); p.setBrush(Qt::NoBrush);
        QPolygonF sq;
        for (const auto& [u, v] : {std::pair{1, 1}, {-1, 1}, {-1, -1}, {1, -1}}) sq << c + proj((x * double(u) + y * double(v)) * h);
        p.drawPolygon(sq);
        for (int k = 0; k < 3; ++k) {   // petals
            const double t = (90 + 120 * k) * kDeg;
            const Vec3 d = x * std::cos(t) + y * std::sin(t);
            p.drawLine(c + proj(d * (h * 0.25)), c + proj(d * (h * 0.7)));
        }
        const QPointF tip = c + proj(n * (h * 1.3));   // the arrow out of the face
        p.drawLine(c, tip);
        const QPointF dir = tip - c;
        const double len = std::hypot(dir.x(), dir.y());
        if (len > 4) {
            const QPointF u = dir / len, side(-u.y(), u.x());
            p.drawLine(tip, tip - u * 7 + side * 4); p.drawLine(tip, tip - u * 7 - side * 4);
        } else p.drawEllipse(c, 3, 3);   // seen end on
    };
    const double sqH = 40;
    coupling(o, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, sqH, kWh, 2);   // ours
    if (!boomHull) {
        std::vector<Row> rs;
        p.setFont(mono(12)); p.setPen(kLbl);
        p.drawText(QRectF(272, 56, a.width() - 282, 60), Qt::AlignLeft | Qt::TextWordWrap, "LINE [L]: REQUEST");
        if (z.supplier) {
            chip(p, QRectF(272, 120, a.width() - 282, 40), "DROGUE", fmtDist(z.probeDist) + "  " + fmt(z.probeRel, 2) + " m/s", z.probeRel > 0.5 ? 1 : 0);
        }
        return;
    }
    const Frame me = boomFace(w.ship.spec->boom, w.boom.ch);
    const bool haveSupplier = z.valid && z.supplier;
    // The boom itself, as an indicator (the systems display's style)
    // With a carriage, it slides out first: half the way out is the carriage, half the boom
    const double dep = w.ship.spec->boom.carriage > 0 ? 0.5 * w.boom.carriage + 0.5 * boomDeployed(w.ship.spec->boom, w.boom.ch)
                                                      : boomDeployed(w.ship.spec->boom, w.boom.ch);
    const QString boomState = ph == P::Locked ? (w.fuel.state == FuelLink::State::Linked ? QString("MATED") : QString("LOCKING"))
                            : ph == P::Capture ? QString("CAPTURING") : ph == P::Recover ? QString("BROKEN AWAY")
                            : w.boom.extended ? (dep < 0.99 && !(pt.valid && norm(pt.face.p - boomFace(w.ship.spec->boom, w.boom.ch).p) < kTrackRange) ? "EXTENDING " + fmt(100 * dep, 0) + "%" : QString("EXTENDED"))
                                              : (dep > 0.01 ? "STOWING " + fmt(100 * dep, 0) + "%" : QString("STOWED"));
    // The supplier's boom, beside ours
    // Which way theirs is moving, from frame to frame (the view gives only how far out it is)
    static double lastRemote = 0;
    static bool remoteIn = false;
    if (haveSupplier && std::fabs(z.boom - lastRemote) > 1e-4) remoteIn = z.boom < lastRemote;
    lastRemote = haveSupplier ? z.boom : 0;
    const QString remoteState = !haveSupplier ? QString("—")
                              : ph == P::Locked ? (w.fuel.state == FuelLink::State::Linked ? QString("MATED") : QString("LOCKING"))
                              : ph == P::Capture ? QString("CAPTURING")
                              : z.boom >= 0.99 ? QString("EXTENDED") : z.boom > 0.01 ? (remoteIn ? "STOWING " : "EXTENDING ") + fmt(100 * z.boom, 0) + "%" : QString("STOWED");
    const double ix0 = 272, icw = (a.width() - ix0 - 10 - 8) / 2;
    auto indicators = [&] {   // one row, the same place in every state of the display
        chip(p, QRectF(ix0, 52, icw, 40), "BOOM [L]", boomState, ph == P::Recover ? 1 : 0);
        chip(p, QRectF(ix0 + icw + 8, 52, icw, 40), "REMOTE BOOM", remoteState, 0);
    };
    indicators();   // first, top row, in every state
    if (pt.valid) {
        const Vec3 rel = me.q.conj().rotate(pt.face.p - me.p);   // their face in our face's frame: +Z ahead
        const Vec3 v = me.q.conj().rotate(pt.relVel);
        const Vec3 tz = me.q.conj().rotate(pt.face.q.rotate({0, 0, 1}));   // their facing: mated, it is our -Z
        const double lat = std::hypot(rel.x, rel.y), dist = norm(rel);
        const bool near = dist < 25;
        // Their ring, across our axis (screen x = our face's +X, up = +Y)
        const QPointF at = o + (lat > 1e-6 ? QPointF(rel.x, -rel.y) / lat * radial(lat) : QPointF());
        const QColor rc = ph == P::Locked ? kCy : dist < kCaptureRange ? kWh : kAm;
        if (near) {
            // Theirs: its facing as it is; its petals turned by the roll still to take up (zero when they fit); nearer is larger
            const double rollNow = ph == P::Free ? boomRollError(me.q, pt.face.q) : w.boom.rollErr;
            const double r0 = -rollNow * kDeg;
            const Vec3 n = normalized(tz, {0, 0, -1});
            Vec3 x = Vec3{std::cos(r0), std::sin(r0), 0};
            x = normalized(x - n * dot(n, x), {1, 0, 0});
            const Vec3 y = cross(n, x);
            const double scale = rel.z >= 0 ? std::clamp(1 / (1 + rel.z / 3), 0.5, 1.0) : 1 + std::min(-rel.z, 3.0) * 0.15;
            const double tilt = std::acos(std::clamp(-tz.z, -1.0, 1.0)) / kDeg;
            const QColor tc = tooClose ? kRd : ph == P::Locked || (tilt < kLockAim && dist < 0.2) ? kCy : tilt < kCaptureCone ? rc : kAm;
            coupling(at, x, y, n, sqH * scale, tc, 2.4);
        } else {
            p.setFont(mono(12)); p.setPen(kSub);
            p.drawText(QRectF(o.x() - R, o.y() + R - 20, 2 * R, 18), Qt::AlignCenter, "partner beyond 25 m");
        }
        const double closing = -v.z;
        // In the alignment zone, a coupling that can't turn to face the other (its joints are at their limits)
        const bool misaligned = ph == P::Free && (w.boom.ourMisaligned || w.boom.theirMisaligned) && !tooClose;
        const double aim = w.boom.aimErr;
        const double roll = ph == P::Free ? boomRollError(me.q, pt.face.q) : w.boom.rollErr;
        const double x0 = 272, cw = (a.width() - x0 - 10 - 8) / 2;
        const FuelLink& fl = w.fuel;
        const bool mated = ph == P::Locked && fl.state == FuelLink::State::Linked;
        if (mated) {   // the resupply itself
            const Ship& s = w.ship;
            const bool strained = fl.stretch > w.fuelLine.strain;
            chip(p, QRectF(x0, 106, cw, 40), "FLOW", fl.done ? QString("FULL") : "+" + fmt(w.fuelLine.rate[Item::Water], 0) + " kg/s", 0);
            chip(p, QRectF(x0 + cw + 8, 106, cw, 40), "TAKEN", fmt(fl.moved[Item::Water], 0) + " kg", 0);
            chip(p, QRectF(x0, 152, cw, 40), "PROP", fmt(100 * s.prop / s.spec->propMax, 0) + "%", 0);
            QStringList names, vals;   // everything else taken, by its short name ("COIL / O2")
            for (int i = 0; i < kItemCount; ++i) {
                if (Item(i) == Item::Water) continue;
                const ItemInfo& f = itemInfo(i);
                names << f.abbrev;
                vals << fmt(fl.moved[i], f.whole ? 0 : 1);
            }
            chip(p, QRectF(x0 + cw + 8, 152, cw, 40), names.join(" / "), vals.join(" / "), 0);
            chip(p, QRectF(x0, 198, cw, 40), "TENSION", fmt(fl.tension / 1000, 1) + " kN", strained ? 1 : 0);
            chip(p, QRectF(x0 + cw + 8, 198, cw, 40), "STRAIN / 0.4", fmt(std::max(0.0, w.boom.strain), 2) + " m", w.boom.strain > 0.25 ? 2 : strained ? 1 : 0);
        } else {
            chip(p, QRectF(x0, 106, cw, 40), "RANGE  / 1.0 m", dist < 10 ? fmt(dist, 2) + " m" : fmtDist(dist), tooClose ? 2 : dist < kCaptureRange ? 0 : 1);
            chip(p, QRectF(x0 + cw + 8, 106, cw, 40), "CLOSING / 0.5", fmt(closing, 2) + " m/s", norm(pt.relVel) < kCaptureSpeed ? 0 : 1);
            chip(p, QRectF(x0, 152, cw, 40), "ACROSS", fmt(lat, 2) + " m", 0);
            chip(p, QRectF(x0 + cw + 8, 152, cw, 40), "ANGLE  / 25°", fmt(aim, 1) + "°", aim < kCaptureCone ? 0 : 1);
            chip(p, QRectF(x0, 198, cw, 40), "ROLL", fmt(roll, 1) + "°", 0);
            QString st;
            int sl = 0;
            if (ph == P::Capture) st = "GAP " + fmt(w.boom.gap, 2) + " m";
            else if (ph == P::Locked) st = "LOCKED";
            else if (misaligned) { st = "MISALIGNED"; sl = 2; }
            else st = dist < kCaptureRange ? (aim < kCaptureCone ? "SLOW" : "TURN") : dist < kTrackRange ? "ALIGNING" : "CLOSE IN";
            chip(p, QRectF(x0 + cw + 8, 198, cw, 40), "MAGNETS", st, sl);
        }
        const QRectF hintBox(x0, 248, a.width() - x0 - 10, 52);   // the alert, in the key's place
        if (tooClose || misaligned) {
            // The alert: TOO CLOSE flashes (critical, with the alarm); MISALIGNED is steady
            const bool on = !tooClose || !blinkOff();
            p.setPen(QPen(kRd, 1.5)); p.setBrush(on ? QColor(150, 40, 34) : QColor(60, 18, 16));
            p.drawPolygon(chamfer2(hintBox, 8));
            p.setPen(kWh);
            p.setFont(mono(16, true));
            p.drawText(hintBox.adjusted(8, 2, -8, -24), Qt::AlignLeft | Qt::AlignVCenter, tooClose ? "TOO CLOSE" : "MISALIGNED");
            p.setFont(mono(11, true));
            const QString why = tooClose ? QString("BACK OFF")
                              : w.boom.ourMisaligned && w.boom.theirMisaligned ? QString("BOTH AT LIMITS: COME ROUND")
                              : w.boom.ourMisaligned ? QString("OURS %1° OFF: TURN").arg(fmt(w.boom.ourPoint, 0))
                                                     : QString("THEIRS %1° OFF: REPOSITION").arg(fmt(w.boom.theirPoint, 0));
            p.drawText(hintBox.adjusted(8, 26, -8, -2), Qt::AlignLeft | Qt::AlignVCenter, why);
        } else {   // the key
            const double ky = 266, kx = x0 + 12;
            p.setFont(mono(11));
            coupling(QPointF(kx, ky), {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 7, kWh, 1.5);
            p.setPen(kLbl); p.drawText(QPointF(kx + 18, ky + 4), "OURS");
            coupling(QPointF(kx + 100, ky), {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, 7, kAm, 1.5);
            p.setPen(kLbl); p.drawText(QPointF(kx + 118, ky + 4), "REMOTE");
            p.drawText(QPointF(kx - 6, ky + 28), "MATED: ONE SQUARE");
        }
    } else {
        p.setFont(mono(12)); p.setPen(kLbl);
        if (haveSupplier) {
            chip(p, QRectF(ix0, 106, icw, 40), "RANGE  / 75 m", fmtDist(z.range), z.range > kPresentRange ? 1 : 0);
            chip(p, QRectF(ix0 + icw + 8, 106, icw, 40), "REL", fmt(z.relSpeed, 2) + " m/s", 0);
        }
    }
}

// NAVIGATION cruising: the orbit drawn about its body (heights stretched so they show), and the numbers beside it
void navCruise(QPainter& p, const QSizeF& a, const HudContext& c) {
    using namespace sty;
    const World& w = *c.world;
    const World::OrbitInfo oi = w.orbitAbout(w.ship.pos, w.ship.vel);
    const double R = kBodyInfo[oi.body].radius;
    const bool low = oi.periAlt < 0;
    panelBase(p, a, low ? 1 : 0);
    panelHeader(p, a, "NAVIGATION", "NAV // " + QString(kBodyInfo[oi.body].name).toUpper(), low ? 1 : 0, "vs " + refFrameName(shownRef(w, c.ref), &w));
    // Where we are on the orbit (true anomaly) from the radius, and which half from whether we're climbing
    static double lastAlt = 0;
    const bool climbing = oi.altitude >= lastAlt;
    lastAlt = oi.altitude;
    const double e = std::clamp(oi.ecc, 0.0, 0.999), rp = R + oi.periAlt, pSemi = rp * (1 + e);
    const double rNow = R + oi.altitude;
    double nu = 0;
    if (e > 1e-4) { nu = std::acos(std::clamp((pSemi / rNow - 1) / e, -1.0, 1.0)); if (!climbing) nu = -nu; }
    const double apoAlt = oi.escaping ? std::max(2 * oi.altitude, oi.periAlt + 1) : oi.apoAlt;
    const double Rpx = 60, roomPx = 52;
    const double k = roomPx / std::max(1.0, apoAlt);   // px per metre of height
    const double stretch = k * R / Rpx;                 // heights drawn this many times their true scale
    auto radPx = [&](double nuv) { const double rr = pSemi / (1 + e * std::cos(nuv)); return Rpx + (rr - R) * k; };
    const double periPx = Rpx + std::max(0.0, oi.periAlt) * k, apoPx = Rpx + apoAlt * k;
    const QPointF body(122 - (apoPx - periPx) / 2, 182);
    auto P = [&](double nuv, double rr) { return body + QPointF(-rr * std::cos(nuv), -rr * std::sin(nuv)); };   // peri left, apo right
    QPainterPath orbit;
    bool started = false;
    for (int i = 0; i <= 180; ++i) {
        const double nuv = -kPi + 2 * kPi * i / 180;
        if (1 + e * std::cos(nuv) <= 0.05) { started = false; continue; }
        const double rr = radPx(nuv);
        if (rr > 118 || rr < 0) { started = false; continue; }
        if (!started) { orbit.moveTo(P(nuv, rr)); started = true; } else orbit.lineTo(P(nuv, rr));
    }
    p.setPen(QPen(low ? kAm : kCy, 2, Qt::DashLine));
    p.drawPath(orbit);
    p.setPen(QPen(QColor(138, 122, 82), 1.5));
    p.setBrush(QColor(42, 36, 24));
    p.drawEllipse(body, Rpx, Rpx);
    p.setBrush(Qt::NoBrush);
    p.setFont(mono(14, true));
    p.setPen(QColor(200, 185, 142));
    p.drawText(QRectF(body.x() - 50, body.y() - 10, 100, 20), Qt::AlignCenter, QString(kBodyInfo[oi.body].name).toUpper());
    p.setFont(mono(12, true));
    p.setPen(kWh);
    const QPointF pe = P(0, radPx(0));
    p.setBrush(kWh);
    p.drawEllipse(pe, 4.0, 4.0);
    p.drawText(pe + QPointF(6, 20), "Pe");
    if (!oi.escaping) { const QPointF ap = P(kPi, radPx(kPi)); p.drawEllipse(ap, 4.0, 4.0); p.drawText(ap + QPointF(-24, 20), "Ap"); }
    p.setBrush(Qt::NoBrush);
    const QPointF me = P(nu, radPx(nu));
    const QPointF ahead = P(nu + 0.05, radPx(nu + 0.05));
    const QPointF dir = (ahead - me) / std::max(1e-6, std::hypot((ahead - me).x(), (ahead - me).y()));
    glowLine(p, me, me + dir * 26, kAm, 2.5);
    p.setPen(QPen(kAm, 3));
    p.setBrush(kBg);
    p.drawEllipse(me, 7.0, 7.0);
    p.setBrush(Qt::NoBrush);
    p.setFont(mono(11));
    p.setPen(kSub);
    p.drawText(QRectF(14, 296, 220, 14), Qt::AlignCenter, stretch > 1.5 ? "height ×" + fmt(stretch, 0) : QString("to scale"));
    // The numbers: the trip first when navigating, else the orbit and the target
    std::vector<Row> rs;
    if (!c.nav.empty()) {
        for (const auto& [kk, v] : c.nav) if (rs.size() < 4) rs.push_back({kk, v, c.navUnaffordable && (kk.startsWith("Target") || kk == "Trip delta-v") ? kWarn : kk.startsWith("Target") ? kCy : kWh});
        rs.push_back({"Altitude", fmtDist(oi.altitude), kWh});
        rs.push_back(velocityRow(w, c.ref));
    } else {
        const Row vr = velocityRow(w, c.ref);
        rs.push_back({vr.k.startsWith("Speed") ? QString("Speed") : vr.k, vr.v, kWh});
        const double g = w.heightAboveGround(w.ship.pos);
        rs.push_back(g < 100e3 ? Row{"Above ground", fmtDist(g), g < 1000 ? valueTone(2) : kWh} : Row{"Altitude", fmtDist(oi.altitude), kWh});
        rs.push_back({"Periapsis", fmtDist(oi.periAlt), low ? valueTone(2) : kWh});
        rs.push_back({"Apoapsis", oi.escaping ? QString("escape") : fmtDist(oi.apoAlt), kWh});
        rs.push_back({"Orbital speed", fmt(oi.speed / 1000, 3) + " km/s", kWh});
        if (w.navBody >= 0) rs.push_back({QString("To ") + kBodyInfo[w.navBody].name, fmtDist(norm(w.bodyPos(w.navBody) - w.ship.pos) - kBodyInfo[w.navBody].radius), kCy});
        else rs.push_back({"Kills / deaths", QString("%1 / %2").arg(w.self.kills).arg(w.self.deaths), kWh});
    }
    for (size_t i = 0; i < rs.size() && i < 6; ++i) {
        const QRectF rr(252, 50 + i * 34.0, a.width() - 266, 32);
        p.setFont(mono(12));
        p.setPen(kSub);
        p.drawText(rr, Qt::AlignLeft | Qt::AlignVCenter, rs[i].k.toUpper());
        const double kw = QFontMetricsF(mono(12)).horizontalAdvance(rs[i].k.toUpper()) + 8;
        p.setFont(fitFont(rs[i].v, 17, rr.width() - kw));
        p.setPen(rs[i].col == kText ? kWh : rs[i].col);
        p.drawText(rr, Qt::AlignRight | Qt::AlignVCenter, rs[i].v);
        p.fillRect(QRectF(rr.left(), rr.bottom(), rr.width(), 1), QColor(18, 38, 47));
    }
    // Altitude between the ground and apoapsis, periapsis marked
    const QRectF ab(288, 262, a.width() - 266 - 36 - 30, 12);
    p.setFont(mono(10));
    p.setPen(kSub);
    p.drawText(QRectF(252, 256, 34, 24), Qt::AlignLeft | Qt::AlignVCenter, "GND");
    p.drawText(QRectF(ab.right() + 6, 256, 30, 24), Qt::AlignLeft | Qt::AlignVCenter, oi.escaping ? "→" : "Ap");
    segBar(p, ab, oi.altitude / std::max(1.0, apoAlt), 24, low ? kAm : kWh, kCellDim, kEdge);
    if (oi.periAlt > 0) barMark(p, ab, oi.periAlt / std::max(1.0, apoAlt), kCy);
}

// Navigation is always about bodies: the orbit, the trip. Targeting is always about the selected contact and the others
// near us. Neither switches to the other's job (design notes, 2026-12-29)
void taskNavigation(QPainter& p, const QSizeF& a, const HudContext& c) { navCruise(p, a, c); }

// TARGETING on a tanker or the depot: a rendezvous. The supplier as we see it, its range, closure, relative speed and the
// closest approach if nothing changes; then the drogue against our probe, against the fuel line's limits; then its stock
void navRendezvous(QPainter& p, const QSizeF& a, const HudContext& c) {
    sty::gBlinkClock = c.wallClock;
    using namespace sty;
    const World& w = *c.world;
    const Ship& s = w.ship;
    const RemoteShip* tgt = w.remote(w.focusId);
    const World::Rendezvous z = w.rendezvous();
    const bool fr = w.focusFriendly();   // a wingman in green; a tanker or the depot in lavender
    const QColor ed = fr ? QColor(70, 150, 95) : QColor(120, 110, 180), hi = fr ? QColor(110, 235, 140) : QColor(196, 186, 255),
                 sub = fr ? QColor(130, 190, 150) : QColor(160, 152, 200);
    panelBase(p, a, 0);
    panelHeader(p, a, "TARGETING", "RENDEZVOUS", 0, "vs " + refFrameName(shownRef(w, c.ref), &w));
    const QRectF tb(14, 50, a.width() - 28, 150);
    p.setPen(QPen(ed, 1.5));
    p.setBrush(fr ? QColor(110, 235, 140, 12) : QColor(150, 140, 255, 14));
    p.drawPolygon(chamfer(tb, 10));
    p.setBrush(Qt::NoBrush);
    const QRectF view(tb.left() + 6, tb.top() + 6, 190, tb.height() - 12);
    if (tgt) { p.save(); p.setClipRect(view); drawSeenHull(p, view, *tgt, s); p.restore(); }
    const double x0 = view.right() + 12, iw = tb.right() - 12 - x0;
    p.setFont(mono(10));
    p.setPen(sub);
    p.drawText(QRectF(x0, tb.top() + 6, iw, 14), Qt::AlignLeft | Qt::AlignVCenter, fr ? "FRIENDLY" : z.supplier ? "NEUTRAL // SUPPLY" : "NEUTRAL");
    const QString name = focusName(w);
    glowText(p, QRectF(x0, tb.top() + 20, iw, 26), Qt::AlignLeft | Qt::AlignVCenter, name, fitFont(name, 21, iw), hi);
    const QString cls = tgt && tgt->spec ? QString::fromStdString(tgt->spec->name).toUpper() : QString();
    p.setFont(fitFont(cls, 11, iw, false));
    p.setPen(sub);
    p.drawText(QRectF(x0, tb.top() + 46, iw, 14), Qt::AlignLeft | Qt::AlignVCenter, cls);
    glowText(p, QRectF(x0, tb.top() + 60, iw, 38), Qt::AlignLeft | Qt::AlignVCenter, fmtDist(z.range), fitFont(fmtDist(z.range), 32, iw), kWh);
    // Closing in amber from 20 m/s inside 2 km and red from 50 (a fast arrival needs a long braking burn); opening is white
    const QColor cc = z.closing < 20 || z.range > 2000 ? kWh : z.closing < 50 ? kAm : kRd;
    p.setFont(mono(16, true));
    p.setPen(cc);
    const QString cl = (z.closing >= 0 ? "+" : "−") + fmt(std::fabs(z.closing), 1);
    p.drawText(QRectF(x0, tb.top() + 98, iw, 20), Qt::AlignLeft | Qt::AlignVCenter, cl);
    p.setFont(mono(10));
    p.setPen(kSub);
    p.drawText(QRectF(x0 + QFontMetricsF(mono(16, true)).horizontalAdvance(cl) + 6, tb.top() + 100, 140, 18), Qt::AlignLeft | Qt::AlignVCenter,
               z.closing >= 0 ? "m/s closing" : "m/s opening");
    p.setFont(mono(11));
    p.setPen(kWh);
    p.drawText(QRectF(x0, tb.top() + 120, iw, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("REL %1 m/s").arg(fmt(z.relSpeed, z.relSpeed < 10 ? 2 : 1)) +
               (z.relSpeed > 0.05 && z.cpaTime > 0 ? QString("   MISS %1 IN %2 s").arg(fmtDist(z.cpaDist), fmt(z.cpaTime, 0)) : QString()));
    // The drogue against the line's limits: reach and speed, each green once inside (the link's 3 s hold starts there)
    double y = tb.bottom() + 10;
    auto row = [&](const QString& k, const QString& v, const QColor& col) {
        p.setFont(mono(11));
        p.setPen(sub);
        p.drawText(QRectF(18, y, 120, 20), Qt::AlignLeft | Qt::AlignVCenter, k);
        p.setFont(mono(12, true));
        p.setPen(col);
        p.drawText(QRectF(130, y, a.width() - 148, 20), Qt::AlignLeft | Qt::AlignVCenter, v);
        y += 22;
    };
    World::SupplierView v;
    if (z.supplier) {
        if (z.boom < 0.99) row("BOOM", z.boom > 0.005 ? QString("DEPLOYING %1%").arg(fmt(100 * z.boom, 0)) : QString("STOWED — comes out inside %1 m").arg(int(kPresentRange)), kAm);
        else {
            const QColor ok(110, 235, 140);
            if (w.hasBoom()) {   // couplings: within 1 m and under 0.5 m/s the magnets take hold
                row("COUPLING", QString("%1 / %2 m").arg(fmt(z.probeDist, z.probeDist < 100 ? 2 : 0), fmt(kCaptureRange, 1)), z.probeDist <= kCaptureRange ? ok : kWh);
                row("REL SPEED", QString("%1 / %2 m/s").arg(fmt(z.probeRel, 2), fmt(kCaptureSpeed, 1)), z.probeRel < kCaptureSpeed ? ok : kWh);
            } else {
                const double reach = tgt && tgt->spec && z.port >= 0 ? tgt->spec->ports[size_t(z.port)].reach : w.fuelLine.length;
                row("DROGUE", QString("%1 / %2 m").arg(fmt(z.probeDist, z.probeDist < 100 ? 1 : 0), fmt(reach, 0)), z.probeDist <= reach ? ok : kWh);
                row("REL SPEED", QString("%1 / %2 m/s").arg(fmt(z.probeRel, 2), fmt(w.fuelLine.speedTol, 1)), z.probeRel < w.fuelLine.speedTol ? ok : kWh);
            }
        }
        if (w.supplierView(w.focusId, v))
        {
            bool some = false;
            for (int i = 0; i < kItemCount; ++i) some = some || (v.stock[i] >= itemInfo(i).least && v.stock[i] < kUncounted);
            row("STOCK", some ? QString::fromStdString(describeItems(v.stock)).toLower() : QString("empty"), some ? kWh : kAm);
        }
        if (w.hasBoom() && !w.boom.extended && w.boom.phase == BoomState::Phase::Free) row("BOOM [L]", "STOWED", kSub);
        else if (!w.hasBoom() && w.fuel.state == FuelLink::State::Idle) row("LINE [L]", "REQUEST", kSub);
    }
    contactRows(p, a, c, y + 6, 2, false);
}

void taskTargeting(QPainter& p, const QSizeF& a, const HudContext& c) {
    using namespace sty;
    const World& w = *c.world;
    if (w.focusAlive() && w.remote(w.focusId)) { navFight(p, a, c); return; }
    if (w.focusValid() && w.remote(w.focusId)) { navRendezvous(p, a, c); return; }   // a tanker, the depot or a wingman
    gBlinkClock = c.wallClock;
    panelBase(p, a, 0);
    panelHeader(p, a, "TARGETING", "TAC // SEARCH", 0);
    const QRectF nb(14, 50, a.width() - 28, 54);
    p.setPen(QPen(kEdge, 1.5));
    p.setBrush(QColor(16, 22, 26));
    p.drawPolygon(chamfer(nb, 9));
    p.setBrush(Qt::NoBrush);
    glowText(p, nb.adjusted(16, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, "NO TARGET", mono(24, true), QColor(159, 188, 203));
    p.setFont(mono(13));
    p.setPen(kSub);
    p.drawText(nb.adjusted(0, 0, -16, 0), Qt::AlignRight | Qt::AlignVCenter, "[T] next target   [Mouse 4] under the reticule");
    contactRows(p, a, c, 112, 6, false);
}

// The overhead strip: what the ship is doing, the last four notices (older ones fading), and four bars
// The status strip: the master caution panel and the event log. Left: what the ship is doing, a master caution lamp, and
// the last four notices (toasts land here in the cockpit, not over the canopy). Right: one tile per thing that ends a
// flight (heat, hull, propellant, dose, oxygen, coilgun), each with its value and a bar, in its level's colour; the lamp
// lights with the worst of them. The numbers are kept: a tile says how bad, not just that something is
void taskStatus(QPainter& p, const QSizeF& a, const HudContext& c) {
    sty::gBlinkClock = c.wallClock;
    using namespace sty;
    const World& w = *c.world;
    const Ship& s = w.ship;
    const double heat = s.heat / s.spec->heatMax, hull = w.self.health / kShipHealth, prop = s.spec->propMax > 0 ? s.prop / s.spec->propMax : 0;
    const double o2 = s.o2 / kO2Reserve;
    int rounds = 0;
    for (int n : s.ammo) rounds += n;
    const int maxRounds = s.spec->coilguns.rounds * int(s.spec->coilguns.muzzles.size());
    const bool hasCoil = maxRounds > 0;
    const int lHeat = hiLevel(heat, 0.7, 0.9), lHull = loLevel(hull, 0.5, 0.3), lProp = s.prop < 800 ? 2 : prop < 0.25 ? 1 : 0,
              lRad = hiLevel(s.dose, kDoseCaution, kDoseCritical), lO2 = loLevel(o2, kO2Caution, kO2Critical),
              lCoil = hasCoil && rounds == 0 ? 1 : 0;   // an empty gun is a caution: the ship still flies and the repeater still fires
    const int lv = std::max({lHeat, lHull, lProp, lRad, lO2, lCoil, w.self.alive ? 0 : 2});
    panelBase(p, a, lv);
    // Master caution lamp: dark until something is in caution (amber) or critical (red, blinking with the gauges)
    const QRectF lamp(486, 12, 162, 34);
    {
        const QColor lc = lv ? tone(lv) : kEdge;
        p.setPen(QPen(lc, lv ? 2.0 : 1.2));
        p.setBrush(lv ? alpha(lc, 55) : QColor(10, 20, 26));
        p.drawPolygon(chamfer(lamp, 7));
        p.setBrush(Qt::NoBrush);
        const QString lt = lv >= 2 ? "MASTER WARNING" : "MASTER CAUTION";
        if (lv) glowText(p, lamp, Qt::AlignCenter, lt, fitFont(lt, 15, lamp.width() - 12), valueTone(lv));
        else { p.setFont(fitFont(lt, 15, lamp.width() - 12)); p.setPen(alpha(kSub, 90)); p.drawText(lamp, Qt::AlignCenter, lt); }
    }
    QString now = c.statusNow.isEmpty() ? statusText(c) : c.statusNow;
    if (now.isEmpty()) {   // nothing to report: the drives and our speed
        now = (s.tel.burning ? "BURN" : s.tel.rcsOnly ? "RCS" : s.tel.hasCmd ? "ALIGN" : "COAST") + QString(" · ") + velocityRow(w, c.ref).v + " vs " + refFrameName(shownRef(w, c.ref), &w);
        if (c.damping) now += "  · DAMP";
        if (c.thrustLimit < 0.999) now += QString("  · THR %1%").arg(fmt(100 * c.thrustLimit, 0));
    }
    {   // one line, shrunk to fit beside the lamp; a long hint wraps onto two in smaller type
        const QColor hc = w.self.alive ? kCy : valueTone(2);
        const double hw = lamp.left() - 18 - 10;
        if (QFontMetricsF(mono(17, true)).horizontalAdvance(now) <= hw)
            glowText(p, QRectF(18, 8, hw, 40), Qt::AlignLeft | Qt::AlignVCenter, now, fitFont(now, 28, hw), hc);
        else glowText(p, QRectF(18, 6, hw, 44), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, now, fitFont(now, 15, 2 * hw), hc);
    }
    p.setPen(QPen(edgeTone(lv), 1.5));
    p.drawPolyline(QPolygonF({QPointF(14, 54), QPointF(560, 54), QPointF(568, 47), QPointF(640, 47)}));
    p.drawLine(QPointF(660, 14), QPointF(660, a.height() - 14));
    for (int i = 0; i < 4; ++i) {   // the log's four rows, ruled faintly so an empty one reads as room for the next notice
        const double y = 60 + i * 31.0;
        p.setPen(QPen(alpha(kEdge, 70), 1, Qt::DotLine));
        p.drawLine(QPointF(38, y + 29), QPointF(646, y + 29));
    }
    const int n = std::min<int>(4, c.statusLog.size());
    for (int i = 0; i < n; ++i) {   // i = age: 0 is the newest, at the bottom
        const double y = 60 + (3 - i) * 31.0;
        const double op = 1.0 - 0.15 * i;
        const QColor mark = i == 0 ? kCy : kEdgeHi;
        p.fillRect(QRectF(24, y + 6, 4, 18), alpha(mark, int(255 * op)));
        p.setFont(fitFont(c.statusLog[i], 20, 610));
        p.setPen(alpha(kWh, int(255 * op)));
        p.drawText(QRectF(38, y, 610, 30), Qt::AlignLeft | Qt::AlignVCenter, c.statusLog[i]);
    }
    // The tiles, three by two
    struct T { const char* k; QString v; double f; int lv; double mark; QColor markC; };
    const bool noGuns = !hasCoil && s.spec->repeaters.muzzles.empty();   // a hull with no weapons says so plainly
    const QString coilV = noGuns ? QString("NONE") : !hasCoil ? QString("—") : rounds == 0 ? QString("EMPTY") : s.coilCooldown > 0 ? QString("%1 CHG").arg(rounds) : QString::number(rounds);
    const T tiles[] = {{"HEAT", fmt(100 * heat, 0) + "%", heat, lHeat, 0.7, kAm},
                       {"HULL", fmt(100 * hull, 0) + "%", hull, lHull, 0.3, kRd},
                       {"PROP", fmt(s.prop / 1000, 2) + " t", prop, lProp, 800 / std::max(1.0, s.spec->propMax), kRd},
                       {"RAD", doseText(s.dose), s.dose / (1.2 * kDoseCritical), lRad, kDoseCaution / (1.2 * kDoseCritical), kAm},
                       {"O2", fmt(100 * o2, 0) + "%", o2, lO2, kO2Caution, kAm},
                       {noGuns ? "GUNS" : "COIL", coilV, hasCoil ? double(rounds) / maxRounds : 0, lCoil, -1, kAm}};
    const double x0 = 672, y0 = 14, gx = 8, gy = 8, tw = (a.width() - 16 - x0 - 2 * gx) / 3, th = (a.height() - 14 - y0 - gy) / 2;
    for (int i = 0; i < 6; ++i) {
        const T& t = tiles[i];
        const QRectF r(x0 + (i % 3) * (tw + gx), y0 + (i / 3) * (th + gy), tw, th);
        p.setPen(QPen(t.lv ? tone(t.lv) : kEdge, t.lv ? 1.8 : 1.2));
        p.setBrush(t.lv ? alpha(tone(t.lv), 34) : QColor(9, 18, 23));
        p.drawPolygon(chamfer2(r, 9));
        p.setBrush(Qt::NoBrush);
        p.setFont(mono(13, true));
        p.setPen(labelTone(t.lv));
        p.drawText(QRectF(r.left() + 9, r.top() + 4, r.width() - 18, 20), Qt::AlignLeft | Qt::AlignVCenter, t.k);
        glowText(p, QRectF(r.left() + 6, r.top() + 20, r.width() - 14, th - 38), Qt::AlignRight | Qt::AlignVCenter, t.v,
                 fitFont(t.v, 26, r.width() - 16), t.lv ? valueTone(t.lv) : kWh);
        const QRectF br(r.left() + 9, r.bottom() - 15, r.width() - 18, 8);
        segBar(p, br, t.f, 10, tone(t.lv), dimTone(t.lv), edgeTone(t.lv));
        if (t.mark > 0) barMark(p, br, t.mark, t.markC);
    }
}

} // namespace

const std::vector<DisplayTask>& displayTasks() {
    static const std::vector<DisplayTask> tasks = {
        {"world", "Markers for bodies, ships, aim and drives; the flight readouts around your aim.", {}, false, taskWorld},
        {"gates", "The navigation gate: where and when to burn.", {}, false, taskGates},
        {"alerts", "Hits and the drone zone, the status line, warnings and notices.", {}, false, taskAlerts},
        {"overlays", "Scoreboard [K], network [N] and help [F1].", {}, false, taskOverlays},
        {"radar", "Radar scope, 20 km.", {230, 250}, false, taskRadar},
        {"radar.dock", "Radar scope on the HUD, translucent, between the cockpit's side screens.", {}, false, taskRadarDock},
        {"score", "Your kills and deaths.", {300, 26}, false, taskScore},
        {"footer", "View, field of view, sound and frame rate.", {760, 40}, false, taskFooter},
        {"warp", "Time warp, while it's above 1x: the rate and what it's doing.", {320, 72}, false, taskWarp},
        {"systems", "Systems: heat, hull, radiation and oxygen dials; coilguns, g-load, propellant and delta-v; drive state.", {512, 320}, true, taskSystems, true},
        {"systems.list", "Weapons, drives, propellant and heat as a text list.", {512, 320}, true, taskSystemsList},
        {"navigation", "Navigation: your orbit drawn about its body, its numbers, and the trip.", {512, 320}, true, taskNavigation, true},
        {"armament", "Armament: each weapon mount, its rounds or heat, the coilguns' charge and its state.", {512, 320}, true, taskArmament, true},
        {"radar.screen", "The radar on a cockpit screen (the HUD's radar stands down while it shows).", {400, 318}, true, taskRadarScreen, true},
        {"targeting", "Targeting: the locked contact drawn as you see it, its range, closing speed and hull, and the other contacts; with none locked, the contacts nearby.", {512, 320}, true, taskTargeting, true},
        {"navigation.list", "The trip, your orbit and reference frame as a text list.", {512, 320}, true, taskNavigationList},
        {"systems.brief", "Systems for a cockpit screen: weapons, drives, propellant and heat in big type.", {512, 320}, true, taskSystemsBrief},
        {"navigation.brief", "Navigation for a cockpit screen: target, range, closing speed and orbit in big type.", {512, 320}, true, taskNavigationBrief},
        {"ship", "Your ship and its pod against your aim, in the screens' gauge style.", {400, 318}, true, taskShip, true},
        {"ship.aim", "Your ship vs. your aim: the body and pod from above.", {512, 320}, true, taskShipAim},
        {"status.brief", "Ammunition, propellant, heat and radiators in four large cells (cockpit strip).", {640, 120}, true, taskStatusBrief},
        {"status", "Status strip: what the ship is doing, a master caution lamp, recent notices, and heat, hull, propellant, dose, oxygen and coilgun tiles.", {1024, 192}, true, taskStatus, true},
        {"status.list", "Status console as text: what the ship is doing, and recent notices.", {1024, 192}, true, taskStatusList},
        {"resupply", "Resupply: both couplings in wire frame (where theirs is, how it is turned, its petals), range, closing speed, the magnets and the TOO CLOSE alert.", {512, 320}, true, taskResupply, true},
        {"burn.preview", "The next burn: your path now and after it, and what it changes.", {512, 320}, false, taskBurnPreview},
    };
    return tasks;
}

const DisplayTask* displayTask(const QString& id) {
    for (const DisplayTask& t : displayTasks()) if (t.id == id) return &t;
    return nullptr;
}
