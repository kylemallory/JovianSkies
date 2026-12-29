#include "app/Hud.h"

#include "core/Constants.h"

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
void plate(QPainter& p, const QRectF& r, int alpha) {
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, alpha));
    p.drawRoundedRect(r, 3, 3);
    p.setBrush(Qt::NoBrush);
}

// Screen rectangles taken by HUD text this frame. Readouts and warnings reserve theirs first; markers and edge arrows
// shift or drop their labels to stay clear, so two labels never print over each other.
std::vector<QRectF> g_taken;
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
        const QColor col = tgt ? kCyan : QColor(170, 180, 190, 190);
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
    const bool nav = !w.focusAlive() && w.navBody >= 0;
    const double g = w.heightAboveGround(s.pos);
    return {
        {"Hull", QString("%1 %").arg(fmt(w.self.health, 0)), w.self.health < 30 ? kWarn : kText},
        {"Target", nav ? QString(kBodyInfo[w.navBody].name) : focusName(w), nav ? kCyan : kRed},
        {"Target range", w.focusAlive() ? fmtDist(norm(w.focusPos() - s.pos))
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

void drawBodyDiagram(QPainter& p, const Ship& s, const QRectF& area) {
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
        p.setPen(QPen(QColor(170, 180, 190, 140), 2.6));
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
        p.setPen(QPen(QColor(175, 185, 195), 2.4));
        p.setBrush(QColor(90, 100, 110, 90));
        arm(kArcStartDeg, -90 - kArcGapDeg);
        arm(-90 + kArcGapDeg, kArcEndDeg);
        p.setBrush(Qt::NoBrush);
        QPolygonF ring;
        for (int i = 0; i <= 48; ++i) { const double a = i * 2 * kPi / 48; ring << P({kSightRingR * std::cos(a), kSightRingR * std::sin(a), kSightRingZ}); }
        p.drawPolyline(ring);
        for (double sx : {-1.0, 1.0}) {
            p.setPen(QPen(QColor(160, 170, 180), 3));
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
    label(p, tz + QPointF(4, 4), "THRUST", kCyan, 10);
    p.setPen(QPen(kAmber, 2));
    const double podR = metisHull ? kPodR : s.spec->podRadius;
    if (podR > 0 && s.spec->control != ControlStyle::Fixed) p.drawEllipse(ctr, podR * k, podR * k * 0.9);
    p.drawLine(ctr, ctr + QPointF(0, -mark * 0.87 * k));
    label(p, ctr + QPointF(5, -mark * 0.87 * k + 2), "AIM", kAmber, 10);
    p.restore();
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
            // The target's lines on a dark plate (they're read over the Milky Way or a frame member): name and range in red,
            // closing or opening and its hull in near-white, as the HUD's own numbers are
            const QString l1 = QString("%1 %2").arg(name, fmtDist(range));
            const QString l2 = focus ? QString("%1 %2 m/s").arg(closing > 0 ? "closing" : "opening").arg(fmt(std::fabs(closing), 1)) : QString();
            const QString l3 = focus ? QString("hull %1%").arg(fmt(100 * health / std::max(1.0, maxHealth), 0)) : QString();
            // Right of the box; if that lands on a screen or another label, left of it, then above it
            int lines = focus ? 3 : 1;   // all three; then name, range and closing; then name and range alone
            bool full = lines == 3;
            auto block = [&](QPointF a) {
                QRectF b = textRect(a, l1, kFine, focus);
                if (lines >= 2) b = b.united(textRect(a + QPointF(0, 17), l2, kFine));
                if (lines >= 3) b = b.united(textRect(a + QPointF(0, 33), l3, kFine));
                return b;
            };
            // Candidates: right, left, above, then right and left raised. The first clear one wins; if none is, the one
            // overlapping the least (the screens and labels it would cover)
            QPointF a1;
            double best = 1e18;
            auto place = [&]() {
                const double up = r + (lines - 1) * 16.5 + 10, bw = block(QPointF(0, 0)).width();
                const QPointF cands[] = {sp + QPointF(r + 6, -6), sp + QPointF(-r - bw, -6), sp + QPointF(-bw / 2 + 3, -up),
                                         sp + QPointF(r + 6, -up), sp + QPointF(-r - bw, -up)};
                a1 = cands[0];
                best = 1e18;
                for (const QPointF& cand : cands) {
                    const QRectF bb = block(cand);
                    double cover = 0;
                    for (const QRectF& t : g_taken) { const QRectF i = t.intersected(bb); cover += i.width() * i.height(); }
                    if (cover < best) { best = cover; a1 = cand; }
                    if (cover == 0) break;
                }
            };
            place();
            if (best > 0 && focus) {   // no clear room for three lines: two, then one, if that is much clearer
                const QPointF a3l = a1; const double b3 = best;
                bool better = false;
                for (int n : {2, 1}) {
                    lines = n;
                    place();
                    if (best <= 0.25 * b3) { better = true; break; }
                }
                if (!better) { lines = 3; a1 = a3l; best = b3; }   // not much better: keep three lines, least covered
            }
            full = lines == 3;
            const QPointF a2 = a1 + QPointF(0, 17), a3 = a1 + QPointF(0, 33);
            const QRectF lr = block(a1);
            if (focus) plate(p, lr.adjusted(-1, 0, 1, 0), 155);
            label(p, a1, l1, focus ? kHostileText : col, kFine, focus);
            if (lines >= 2) label(p, a2, l2, kText, kFine);
            if (lines >= 3) label(p, a3, l3, QColor(196, 206, 214), kFine);
            g_taken.push_back(lr);
            g_taken.push_back(QRectF(sp - QPointF(r + 2, r + 2), QSizeF(2 * r + 4, 2 * r + (focus ? 4 : 12))));   // the box (and its bar)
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
    auto ally = [&](const Vec3& pos, double health, const QString& name) {
        const QColor col(110, 235, 140, 200);
        if (!pr.toScreen(pos, sp)) return;
        p.setPen(QPen(col, 1.3));
        p.setBrush(Qt::NoBrush);
        const double r = 11;
        p.drawPolygon(QPolygonF({sp + QPointF(0, -r), sp + QPointF(r, r * 0.75), sp + QPointF(-r, r * 0.75)}));   // a triangle: diamonds mean the coilgun
        bar(p, QRectF(sp.x() - r, sp.y() + r + 4, 2 * r, 3), health / kShipHealth, col);
        label(p, sp + QPointF(r + 4, -8), QString("%1 %2").arg(name, fmtDist(norm(pos - s.pos))), col, kFine);
    };
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive) continue;
        const QString nm = QString::fromStdString(r.name).toUpper();
        if (r.faction == w.localFaction) ally(r.pos, r.st.health, nm);
        else hostile(r.id, r.pos, r.vel, r.st.health, kShipHealth, nm);
    }
    // Lead markers for the focused hostile: where to aim so each weapon's projectile meets it. Both are aim cues, so both
    // amber; the shape says which gun (the repeater's a circle drawn round the coilgun's diamond, so both show when they
    // coincide). Their times sit in a fixed slot under the target box, each line led by its own glyph.
    if (w.focusAlive()) {
        const Vec3 rp = w.focusPos() - pod, rv = w.focusVel() - s.vel;
        struct Lead { bool coil = false, has = false, inRange = false, onScreen = false; double t = 0; QPointF at; };
        const bool coilWait = c.coilCooldown > 0 || t.coilAligning;   // the coilgun can't fire yet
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
        std::vector<Lead> leads;
        const sj::RepeaterSpec& rep = s.spec->repeaters;
        const sj::CoilgunSpec& coil = s.spec->coilguns;
        if (!rep.muzzles.empty()) leads.push_back(solve(rep.boltSpeed, rep.boltLife, false));
        if (!coil.muzzles.empty()) leads.push_back(solve(coil.slugSpeed, coil.slugLife, true));
        auto glyph = [&](QPointF at, bool coilShape, double r, const QColor& col, double width) {
            p.setPen(QPen(col, width));
            p.setBrush(Qt::NoBrush);
            if (coilShape) p.drawPolygon(QPolygonF{at + QPointF(0, -r), at + QPointF(r, 0), at + QPointF(0, r), at + QPointF(-r, 0)});
            else p.drawEllipse(at, r, r);
        };
        for (const Lead& L : leads) if (L.onScreen) {   // a dark outline first, so the pip holds up over a bright sky
            glyph(L.at, L.coil, L.coil ? 6 : 10, QColor(0, 0, 0, 150), 4);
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
        }
        QPointF tp;
        if (!leads.empty() && pr.toScreen(w.focusPos(), tp)) {
            const double r = 16, lh = 16;
            const QFontMetricsF fm(mono(kFine));
            double tw = 0;
            QStringList texts;
            for (const Lead& L : leads) {   // the coilgun's line says when it can fire until it can
                // the coilgun keeps its time of flight and adds when it can fire (one countdown, rounded up, only here)
                const QString tof = L.inRange ? QString("%1 s").arg(fmt(L.t, 2)) : QString("out of range");
                texts << (L.coil && coilWait ? tof + (t.coilAligning ? QString("  ALIGN") : QString("  CHG %1").arg(fmt(std::ceil(c.coilCooldown * 10) / 10, 1)))
                          : tof);
                tw = std::max(tw, fm.horizontalAdvance(texts.back()));
            }
            // Sized once for the longest it can read, so the plate doesn't grow when the gun fires
            for (const Lead& L : leads) tw = std::max(tw, fm.horizontalAdvance(L.coil ? QString("0.00 s  CHG 0.0") : QString("0.00 s")));
            auto slotAt = [&](double y1) { return QRectF(tp.x() - r, y1 - fm.ascent() - 3, tw + 22, lh * leads.size() + 2); };
            double y1 = tp.y() + r + 27;                        // under the box, clear of the label's third line
            if (takenHit(slotAt(y1))) y1 = tp.y() - r - 10 - lh * (leads.size() - 1);   // blocked: above the box
            if (takenHit(slotAt(y1))) y1 = tp.y() + r + 27;     // both blocked: under it anyway (the times matter more than what they cover)
            const QRectF slot = slotAt(y1);
            g_taken.push_back(slot);
            plate(p, slot, 150);
            for (size_t i = 0; i < leads.size(); ++i) {
                const Lead& L = leads[i];
                const double y = y1 + i * lh;
                const QPointF g(slot.left() + 9, y - fm.ascent() / 2 + 1);
                const bool wait = L.coil && coilWait;
                glyph(g, L.coil, 4.5, wait ? faded(kAmber, 0.45) : L.inRange ? kAmber : kDim, 1.5);
                label(p, QPointF(slot.left() + 19, y), texts[i], wait ? faded(kAmber, 0.75) : L.inRange ? kAmber : kDim, kFine);
                if (L.onScreen && std::hypot(tp.x() - L.at.x(), tp.y() - L.at.y()) > 15) {   // a leader from a pip away from the box to its line
                    p.setPen(QPen(QColor(kAmber.red(), kAmber.green(), kAmber.blue(), 110), 1.0));
                    p.drawLine(L.at, QPointF(slot.left(), y - fm.ascent() / 2));
                }
            }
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
        p.setPen(QPen(QColor(0, 0, 0, 180), 1));
        p.setBrush(QColor(176, 36, 24, int(235 * pulse)));
        p.drawRoundedRect(box, 3, 3);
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
void drawRadar(QPainter& p, const HudContext& c, QPointF ctr) {
    const World& w = *c.world;
    const Ship& s = w.ship;
    const double R = 100;
    const Quat qi = s.qPod.conj();
    const Vec3 pod = s.bodyOrigin();
    // A fight happens inside a few km: while a hostile is within 6 km the scope ranges to 10 km, so close contacts spread
    // out instead of crowding own-ship
    // ...to the smallest of 2, 5 and 10 km that holds every hostile within 10 km inside 80% of the radius
    bool close = false;
    double far = 0;
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive || r.faction == w.localFaction) continue;
        const double d = norm(r.pos - pod);
        close |= d < 6000;
        if (d < 10000) far = std::max(far, d);
    }
    double kMax = 20000;
    if (close) for (double m : {2000.0, 5000.0, 10000.0}) if (std::sqrt(far / m) <= 0.8) { kMax = m; break; }
    auto scale = [&](double d) { return R * std::sqrt(std::min(d, kMax) / kMax); };
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QColor(60, 90, 100, 190));
    p.setBrush(QColor(3, 7, 10, 238));   // nearly opaque: frame members behind it mustn't show through
    p.drawEllipse(ctr, R, R);
    p.setBrush(Qt::NoBrush);
    const std::vector<double> rings = kMax <= 2000 ? std::vector<double>{0.5, 1, 2} : kMax <= 5000 ? std::vector<double>{1, 2, 5}
                                    : kMax <= 10000 ? std::vector<double>{2, 5, 10} : std::vector<double>{2, 5, 10, 20};
    for (double km : rings) {
        const bool outer = km * 1000 >= kMax;
        p.setPen(QPen(QColor(60, 90, 100, 110), 1, Qt::DotLine));
        if (!outer) p.drawEllipse(ctr, scale(km * 1000), scale(km * 1000));
        // Ring labels along the right-hand spoke, inside each ring: side by side, they never stack
        const QPointF at = ctr + QPointF(scale(km * 1000) - 3 - QFontMetricsF(mono(kFine)).horizontalAdvance(QString::number(km, 'g', 2)), -3);
        label(p, at, QString::number(km, 'g', 2), QColor(90, 130, 140, 190), kFine);
    }
    label(p, ctr + QPointF(-R, -R + 4), QString("RADAR %1 km").arg(kMax / 1000, 0, 'g', 2), QColor(206, 216, 222, 210), kFine, true);
    // Astern, shaded (the 120 degrees you can't see without turning your head), and the view's wedge
    bool astern = false;   // a hostile in the arc astern tints it: red means danger, never decoration
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive || r.faction == w.localFaction) continue;
        const Vec3 l = qi.rotate(r.pos - pod);
        if (std::hypot(l.x, l.z) < kMax && std::atan2(std::fabs(l.x), -l.z) < 60 * kDeg) astern = true;
    }
    p.setPen(Qt::NoPen);
    p.setBrush(astern ? QColor(255, 90, 70, 40) : QColor(150, 160, 170, 22));
    p.drawPie(QRectF(ctr.x() - R, ctr.y() - R, 2 * R, 2 * R), 210 * 16, 120 * 16);
    p.setBrush(Qt::NoBrush);
    const double half = std::atan(std::tan(c.fov * kDeg / 2) * c.size.width() / std::max(1, c.size.height()));
    p.setPen(QPen(QColor(120, 200, 230, 130), 1.2));
    p.drawLine(ctr, ctr + QPointF(std::sin(half), -std::cos(half)) * R);
    p.drawLine(ctr, ctr + QPointF(-std::sin(half), -std::cos(half)) * R);
    p.setPen(QPen(kAmber, 1.5));
    p.drawLine(ctr + QPointF(-4, 3), ctr + QPointF(0, -5));
    p.drawLine(ctr + QPointF(4, 3), ctr + QPointF(0, -5));
    auto place = [&](const Vec3& world, QPointF& base, QPointF& blip, bool& rim) {
        const Vec3 l = qi.rotate(world - pod);
        const double dh = std::hypot(l.x, l.z), a = std::atan2(-l.x, l.z);
        rim = dh > kMax;
        base = ctr + QPointF(std::sin(a), -std::cos(a)) * scale(dh);
        // Height on a stem; at least 6 px whenever the contact is more than 10 deg above or below (the HUD says HIGH/LOW)
        double stem = 0.5 * scale(std::fabs(l.y));
        if (std::atan2(std::fabs(l.y), dh) > 10 * kDeg) stem = std::max(stem, 6.0);
        stem *= l.y >= 0 ? 1 : -1;
        blip = base - QPointF(0, stem);
    };
    QPointF base, blip;
    bool rim;
    if (w.zoneActive) {
        place(w.zonePos, base, blip, rim);
        p.setPen(QPen(QColor(255, 190, 80, 170), 1.2, Qt::DashLine));
        const double zr = std::max(4.0, scale(norm(w.zonePos - pod) + kZoneRadius) - scale(norm(w.zonePos - pod)));
        p.drawEllipse(blip, zr, zr);
        p.drawLine(base, blip);
    }
    const double pulse = 0.5 + 0.5 * std::sin(w.time * 12);
    for (const RemoteShip& r : w.remotes) {
        if (!r.st.alive) continue;
        place(r.pos, base, blip, rim);
        const bool ally = r.faction == w.localFaction;
        bool attacker = false;
        for (const auto& a : c.attackers) attacker |= a.id == r.id;
        QColor col = ally ? QColor(110, 235, 140) : kRed;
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
        label(p, ctr + QPointF(-R, R + 18), dz < kZoneRadius ? QString("IN DRONE ZONE") : QString("ZONE %1").arg(fmtDist(dz)),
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
    const QRectF r(W / 2.0 - 400, H / 2.0 - 340, 800, 700);
    p.setPen(QColor(60, 72, 86));
    p.setBrush(QColor(6, 9, 12, 235));
    p.drawRoundedRect(r, 8, 8);
    p.setBrush(Qt::NoBrush);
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
        "Red box          hostile: range, closing rate, health.",
        "Green diamond    ally (same faction: no friendly fire).",
        "Radar            you at centre, aim up; stems = height.",
        "Amber dashes     drone zone: drones wait there.",
        "P / C circles    lead: aim here for plasma / coilgun.",
        "Cockpit screens  left: systems   centre: your ship",
        "                 vs. your aim   right: navigation",
        "Dust             at rest in the reference frame:",
        "                 streaks show your relative motion.",
        "Rear ring        look/shoot straight back through it.",
        "Nothing slows you down but thrust.",
    };
    p.setFont(mono(kFine));
    for (int i = 0; i < left.size(); ++i) { p.setPen(i == 0 ? kCyan : kText); p.drawText(QPointF(r.left() + 24, r.top() + 34 + i * 25), left[i]); }
    for (int i = 0; i < right.size(); ++i) { p.setPen(i == 0 ? kCyan : kText); p.drawText(QPointF(r.left() + 420, r.top() + 34 + i * 25), right[i]); }
    p.setPen(kDim);
    p.drawText(QPointF(r.left() + 24, r.bottom() - 14), "Press F1 to close.");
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

void taskSystems(QPainter& p, const QSizeF& area, const HudContext& c) {
    const Ship& s = c.world->ship;
    screenTitle(p, area, "SYSTEMS");
    const std::vector<Row> rs = systemsRows(s);
    const double lh = std::min(22.0, (area.height() - 48 - 40) / std::max<size_t>(1, rs.size()));   // leave room for the heat bar
    rows(p, QRectF(14, 48, area.width() - 28, rs.size() * lh), rs, lh >= 20 ? 17 : 15, lh);
    bar(p, QRectF(14, area.height() - 24, area.width() - 28, 10), s.heat / s.spec->heatMax, s.heat > 0.8 * s.spec->heatMax ? kWarn : kAmber);
    label(p, QPointF(14, area.height() - 30), "HEAT SINK", kDim, 13);
}

void taskShipAim(QPainter& p, const QSizeF& area, const HudContext& c) {
    if (!c.world->self.alive) return;
    screenTitle(p, area, "YOUR SHIP vs. YOUR AIM");
    drawBodyDiagram(p, c.world->ship, QRectF(6, 44, area.width() - 12, area.height() - 54));
}

void taskNavigation(QPainter& p, const QSizeF& area, const HudContext& c) {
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
        if (w.focusAlive()) {   // a fight: closure and the slug's time of flight instead of the orbit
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
                if (r.st.alive && r.faction != w.localFaction && r.id != w.focusId) others.push_back({norm(r.pos - s.pos), &r});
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
    const QColor sub(196, 206, 214);   // second lines: one step below the values, still readable at a glance
    R.l.push_back({QString("%1 m/s").arg(fmt(norm(w.relativeVelocity(ref)), 1)), kText, kBody, true});
    R.l.push_back({QString("vs %1").arg(vsName), sub, kFine, false});
    R.l.push_back({QString("HULL %1%").arg(fmt(w.self.health, 0)), w.self.health < 30 ? kWarn : kText, kFine, true, w.self.health / kShipHealth});
    R.l.push_back({QString("Δv %1 km/s").arg(fmt(s.deltaV() / 1000, 1)), sub, kFine, false});
    QString drive = "COAST";
    QColor dc = kDim;   // grey: nothing active
    if (t.burning) { drive = QString("BURN %1 g%2").arg(fmt(norm(t.accel) / env::kG0, 1)).arg(t.throttle < 0.999 ? "  " + QString::fromStdString(t.govAxis) + " LIMIT" : QString()); dc = kAmber; }
    else if (t.hasCmd) { drive = QString("ALIGNING %1°").arg(fmt(t.alignErrDeg, 0)); dc = kCyan; }
    R.r.push_back({drive, dc, kBody, true});
    if (!s.ammo.empty()) {   // and whether it can fire now: the state is the decision at the pip
        int left = 0;
        for (const auto& a : s.ammo) left += int(a);
        // Three letters, so the block keeps its width when the gun fires (a plate that grew with "CHG 0.6 s" drew the eye
        // every shot, and moved the gauges' marks); the time to ready is at the pip, in the lead slot
        const QString state = left == 0 ? "EMPTY" : t.coilAligning ? "ALN" : c.coilCooldown > 0 ? "CHG" : "RDY";
        // Charging after every shot is routine, so it dims rather than turning amber (four amber readouts per shot wore the
        // colour out); amber is kept for ALIGN, red for EMPTY
        R.r.push_back({QString("COIL %1 %2").arg(ammoText(s, "|"), state), left == 0 ? kRed : state == "ALN" ? kAmber : state == "CHG" ? kDim : kText, kFine, true});
    }
    // Propellant and heat end fights, so they live here, in view, not on a console below the coaming. The underline is
    // the glance read: amber past 70% heat or under 20% propellant, red past 90% / under 10%
    const double propF = s.spec->propMax > 0 ? s.prop / s.spec->propMax : 0, heatF = s.spec->heatMax > 0 ? s.heat / s.spec->heatMax : 0;
    R.r.push_back({QString("PROP %1 t").arg(fmt(s.prop / 1000, 2)), propF < 0.1 ? kRed : propF < 0.2 ? kAmber : kText, kFine, true, propF});
    {   // with its trend once it matters: rising or falling (a level alone doesn't say whether to stop firing)
        // measured, not modelled: the heat sink's change over the last half second (radiators and body both reject)
        static double hLast = 0, tLast = -1, rate = 0;
        if (w.time - tLast > 0.5 || w.time < tLast) {
            if (tLast >= 0 && w.time > tLast) rate = (s.heat - hLast) / (w.time - tLast);
            hLast = s.heat; tLast = w.time;
        }
        const QString trend = heatF > 0.5 && std::fabs(rate) > 2e5 ? (rate > 0 ? QString(" ▲") : QString(" ▼")) : QString();
        R.r.push_back({QString("HEAT %1%%2").arg(fmt(100 * heatF, 0), trend), heatF >= 0.9 ? kRed : heatF >= 0.7 ? kAmber : kText, kFine, true, heatF, 0.7});
    }
    if (s.radExt < 0.98) R.r.push_back({s.radExt < 0.02 ? "RADS STOWED" : "RADS MOVING", kAmber, kFine, true});
    const double W = c.size.width(), H = c.size.height();
    const double f = (H / 2) / std::tan(c.fov * kDeg / 2);   // px per unit tangent
    // Past 95 deg the blocks (fixed in pixels) are wider than the pane, so they move out beside it, over open sky
    const double gap = c.fov > 95 ? f * std::tan(25 * kDeg) : std::max(40.0, f * std::tan(5 * kDeg)), bottom = H / 2 - 22;
    auto size = [](const std::vector<RLine>& ls) {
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
        plate(p, box, alpha);
        double y = box.top() + 16;
        for (const RLine& l : *lines) {
            label(p, QPointF(box.left() + 7, y), l.t, l.col, l.px, l.bold);
            if (l.bar >= 0) {   // a gauge under the row: four cells, so it reads as a gauge even when full (a full bar read as a rule)
                const double x0 = box.left() + 7, wd = box.width() - 14, gap = 2, cw = (wd - 3 * gap) / 4, y0 = y + 3, ht = 4;
                const double f = std::clamp(l.bar, 0.0, 1.0) * 4;
                const QColor fill = l.col == kText ? QColor(222, 228, 232, 220) : l.col;
                for (int k = 0; k < 4; ++k) {
                    const QRectF cell(x0 + k * (cw + gap), y0, cw, ht);
                    p.fillRect(cell, QColor(255, 255, 255, 40));
                    p.setPen(QPen(QColor(255, 255, 255, 90), 1));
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
        if (c.cockpit) { const Readouts L = readoutLayout(c); g_taken.push_back(L.left); g_taken.push_back(L.right); }
        const int nw = int(warnings(c).size());
        if (nw > 0) {
            // Cockpit: the warning banner has a fixed slot just above the astern plate's home; toasts stack above it
            const double y0 = c.cockpit ? H / 2.0 - 172 : hudStackTop(c) + (c.gates.empty() ? 0 : 48) + c.toasts.size() * 24 + 4;
            g_taken.push_back(QRectF(W / 2.0 - 320, y0, 640, nw * 24.0));
        }
        g_taken.push_back(QRectF(W - 230, 0, 230, 230));   // radar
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
    drawReadouts(p, c, readoutLayout(c));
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
    if (t.gimbalLocked) warn << "GIMBAL LOCKED [Z]";
    return warn;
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
        p.setPen(Qt::NoPen);
        p.setBrush(caution ? QColor(40, 26, 4, 190) : QColor(40, 8, 4, 190));
        p.drawRoundedRect(r, 3, 3);
        p.setBrush(Qt::NoBrush);
        p.setPen(caution ? kAmber : kWarn);
        p.drawText(r, Qt::AlignCenter, warn[i]);
    }
    if (c.ejectHold > 0) {
        p.setFont(mono(kBig, true));
        p.setPen(kWarn);
        p.drawText(QRectF(0, H / 2.0 + 60, W, 30), Qt::AlignCenter, QString("EJECTING — keep holding Backspace (%1 s)").arg(fmt(1.5 * (1 - c.ejectHold), 1)));
    }
    for (int i = 0; i < c.toasts.size(); ++i) {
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

void taskRadar(QPainter& p, const QSizeF& area, const HudContext& c) { drawRadar(p, c, QPointF(area.width() / 2, 112)); }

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
    label(p, QPointF(6, 18), QString("KILLS %1   DEATHS %2").arg(c.world->self.kills).arg(c.world->self.deaths), QColor(170, 180, 190), kBody, true);   // amber is for cautions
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

void taskStatus(QPainter& p, const QSizeF& area, const HudContext& c) {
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

} // namespace

const std::vector<DisplayTask>& displayTasks() {
    static const std::vector<DisplayTask> tasks = {
        {"world", "Markers for bodies, ships, aim and drives; the flight readouts around your aim.", {}, false, taskWorld},
        {"gates", "The navigation gate: where and when to burn.", {}, false, taskGates},
        {"alerts", "Hits and the drone zone, the status line, warnings and notices.", {}, false, taskAlerts},
        {"overlays", "Scoreboard [K], network [N] and help [F1].", {}, false, taskOverlays},
        {"radar", "Radar scope, 20 km.", {230, 250}, false, taskRadar},
        {"score", "Your kills and deaths.", {300, 26}, false, taskScore},
        {"footer", "View, field of view, sound and frame rate.", {760, 40}, false, taskFooter},
        {"warp", "Time warp, while it's above 1x: the rate and what it's doing.", {320, 72}, false, taskWarp},
        {"systems", "Weapons, drives, propellant and heat.", {512, 320}, true, taskSystems},
        {"navigation", "The trip, your orbit and reference frame.", {512, 320}, true, taskNavigation},
        {"systems.brief", "Systems for a cockpit screen: weapons, drives, propellant and heat in big type.", {512, 320}, true, taskSystemsBrief},
        {"navigation.brief", "Navigation for a cockpit screen: target, range, closing speed and orbit in big type.", {512, 320}, true, taskNavigationBrief},
        {"ship.aim", "Your ship vs. your aim: the body and pod from above.", {512, 320}, true, taskShipAim},
        {"status.brief", "Ammunition, propellant, heat and radiators in four large cells (cockpit strip).", {640, 120}, true, taskStatusBrief},
        {"status", "Status console: what the ship is doing, and recent notices.", {1024, 192}, true, taskStatus},
        {"burn.preview", "The next burn: your path now and after it, and what it changes.", {512, 320}, false, taskBurnPreview},
    };
    return tasks;
}

const DisplayTask* displayTask(const QString& id) {
    for (const DisplayTask& t : displayTasks()) if (t.id == id) return &t;
    return nullptr;
}
