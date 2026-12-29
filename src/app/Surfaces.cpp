#include "app/Surfaces.h"

#include <QFont>
#include <QLineF>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {

QFont monoFont(int px, bool bold = false) {
    QFont f;
    f.setFamilies({"DejaVu Sans Mono", "Menlo", "Consolas", "monospace"});   // Linux, macOS (DejaVu-derived), Windows
    f.setStyleHint(QFont::Monospace);
    f.setPixelSize(std::max(1, px));
    f.setBold(bold);
    return f;
}

HudSurface full(const QString& id, const QString& task) {
    HudSurface s;
    s.id = id; s.task = task; s.margin = 0;
    return s;
}

// The 3x3 grid: hud.tl ... hud.br, each a third of the view, its task aligned toward its own corner or edge
std::vector<HudSurface> grid() {
    const char* rows[3] = {"t", "m", "b"};
    const char* cols[3] = {"l", "c", "r"};
    std::vector<HudSurface> g;
    for (int r = 0; r < 3; ++r)
        for (int k = 0; k < 3; ++k) {
            HudSurface s;
            s.id = QString("hud.%1%2").arg(rows[r]).arg(cols[k]);
            s.x = (k - 1) / 3.0; s.y = (1 - r) / 3.0; s.w = s.h = 1 / 3.0;
            QString a = QString(r == 0 ? "t" : r == 2 ? "b" : "") + QString(k == 0 ? "l" : k == 2 ? "r" : "");
            s.align = a.isEmpty() ? "c" : a;
            g.push_back(s);
        }
    return g;
}

HudSurface* find(std::vector<HudSurface>& v, const QString& id) {
    for (HudSurface& s : v) if (s.id == id) return &s;
    return nullptr;
}

std::vector<HudSurface> defaultLayout(bool cockpit) {
    // The gate rings are part of the view: under the panels (they used to cross over them)
    std::vector<HudSurface> v;
    if (cockpit) v.push_back(full("hud.radar", "radar.dock"));   // first, so the target's box and label draw over it
    v.push_back(full("hud.world", "world"));
    v.push_back(full("hud.gates", "gates"));
    for (const HudSurface& s : grid()) v.push_back(s);
    v.push_back(full("hud.alerts", "alerts"));
    v.push_back(full("hud.overlay", "overlays"));
    auto set = [&](const char* id, const char* task, double scale = 1) { HudSurface* s = find(v, id); s->task = task; s->scale = scale; };
    set("hud.ml", "burn.preview", cockpit ? 0.8 : 1.0);   // draws nothing until a burn is planned
    set("hud.bl", "warp");                                  // draws nothing at 1x
    if (cockpit) {   // lean: the cockpit screens carry the rest
        set("hud.tl", "score");
        // The radar between the side screens (radar.dock places itself); top right left it the only display up there
        // Nothing bottom centre: that is where the repeater fire rises, and the console screen has the ship diagram
    } else {         // chase view: no screens to look at, so the panels are on the HUD, full size (they fit a grid cell at 1080p)
        set("hud.tl", "navigation");
        set("hud.tr", "systems");
        set("hud.bc", "ship.aim", 0.7);   // smaller: it would cover the ship
        set("hud.br", "radar");
    }
    return v;
}

QRectF rectOf(const HudSurface& s, const QSizeF& view) {
    return QRectF((0.5 + s.x - s.w / 2) * view.width(), (0.5 - s.y - s.h / 2) * view.height(), s.w * view.width(), s.h * view.height());
}

bool parseKv(const QString& a, QString& k, QString& v) {
    const int i = a.indexOf('=');
    if (i <= 0) return false;
    k = a.left(i).toLower(); v = a.mid(i + 1);
    return true;
}

bool parsePair(const QString& a, double& x, double& y) {
    const QStringList p = a.split(',');
    if (p.size() != 2) return false;
    bool ok1 = false, ok2 = false;
    x = p[0].toDouble(&ok1); y = p[1].toDouble(&ok2);
    return ok1 && ok2;
}

const QStringList kAligns = {"tl", "t", "tr", "l", "c", "r", "bl", "b", "br"};

} // namespace

void drawTaskIn(QPainter& p, const DisplayTask& t, const QRectF& area, const HudContext& c, const QString& align, double maxScale,
                bool hudBackdrop) {
    p.save();
    if (t.design.isEmpty()) {   // a full-screen layer: viewport coordinates, clipped to its surface
        p.setClipRect(area);
        t.draw(p, c.size, c);
        p.restore();
        return;
    }
    const double s = std::min({area.width() / t.design.width(), area.height() / t.design.height(), maxScale});
    // On a screen a bleed task fills the glass whatever its shape: drawn at the scale that fits its layout, in a logical
    // area stretched to the glass's shape (the layouts anchor to the area's width and height)
    const bool fill = t.bleed && !hudBackdrop;
    const QSizeF sz = fill ? area.size() : t.design * s;
    double x = area.left() + (area.width() - sz.width()) / 2, y = area.top() + (area.height() - sz.height()) / 2;
    if (align.contains('l')) x = area.left();
    if (align.contains('r')) x = area.right() - sz.width();
    if (align.startsWith('t')) y = area.top();
    if (align.startsWith('b')) y = area.bottom() - sz.height();
    const QRectF box(QPointF(x, y), sz);
    if (hudBackdrop && t.panel) {
        p.setPen(QColor(39, 48, 58, 160));
        p.setBrush(QColor(8, 12, 16, 150));
        p.drawRoundedRect(box, 5, 5);
        p.setBrush(Qt::NoBrush);
    }
    p.setClipRect(box);
    p.translate(box.topLeft());
    p.scale(s, s);
    t.draw(p, fill ? sz / s : t.design, c);
    p.restore();
}

void drawTestPattern(QPainter& p, const QRectF& r, const QString& id, const QString& task, bool screen, int stack, bool grid) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (screen) p.fillRect(r, QColor(10, 14, 18));
    const int px = int(std::clamp(r.height() / 7, 10.0, 34.0));
    if (!grid) goto labels;
    // Corner-to-corner cross, a 10% grid and the edges: shows the area, its aspect and any stretching
    p.setPen(QPen(QColor(255, 0, 200, 90), 1));
    for (int i = 1; i < 10; ++i) {
        p.drawLine(QPointF(r.left() + r.width() * i / 10, r.top()), QPointF(r.left() + r.width() * i / 10, r.bottom()));
        p.drawLine(QPointF(r.left(), r.top() + r.height() * i / 10), QPointF(r.right(), r.top() + r.height() * i / 10));
    }
    p.setPen(QPen(QColor(255, 0, 200, 200), 2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r.adjusted(1, 1, -1, -1));
    p.drawLine(r.topLeft(), r.bottomRight());
    p.drawLine(r.topRight(), r.bottomLeft());
labels:
    const QRectF tr(r.center() - QPointF(r.width() / 2, px * 1.2) + QPointF(0, stack * px * 2.6), QSizeF(r.width(), px * 2.4));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 190));
    const double tw = std::min(r.width() - 8, px * 0.62 * std::max(id.size(), task.size() + 7) + 20);
    p.drawRect(QRectF(r.center().x() - tw / 2, tr.top(), tw, tr.height()));
    p.setFont(monoFont(px, true));
    p.setPen(QColor(255, 120, 230));
    p.drawText(QRectF(tr.left(), tr.top(), tr.width(), tr.height() / 2), Qt::AlignCenter, id);
    p.setFont(monoFont(int(px * 0.7)));
    p.setPen(QColor(230, 230, 230));
    p.drawText(QRectF(tr.left(), tr.center().y(), tr.width(), tr.height() / 2), Qt::AlignCenter, "task: " + (task.isEmpty() ? QString("none") : task));
    p.restore();
}

const char* powerName(Power p) { return p == Power::On ? "on" : p == Power::Off ? "off" : "hidden"; }

bool parsePower(const QString& s, Power& p) {
    if (s == "on") p = Power::On;
    else if (s == "off") p = Power::Off;
    else if (s == "hidden") p = Power::Hidden;
    else return false;
    return true;
}

namespace {
// What an "off" surface shows: the card a powered display shows with nothing running
void drawOffline(QPainter& p, const QRectF& r, bool screen) {
    p.save();
    if (!screen) {
        p.setPen(QColor(39, 48, 58, 160));
        p.setBrush(QColor(8, 12, 16, 150));
        p.drawRoundedRect(r, 5, 5);
    }
    const int px = int(std::clamp(r.height() / 6, 10.0, 28.0));
    p.setFont(monoFont(px, true));
    p.setPen(QColor(90, 104, 112));
    p.drawText(r, Qt::AlignCenter, "OFFLINE");
    p.restore();
}
} // namespace

void Surfaces::reset(const sj::asset::ShipDef* ship) {
    cockpit_ = defaultLayout(true);
    chase_ = defaultLayout(false);
    setScreens(ship);
    overrides_.clear();
}

void Surfaces::setScreens(const sj::asset::ShipDef* ship) {
    screens_.clear();
    if (ship)
        for (const sj::asset::ScreenDef& d : ship->screens) {
            ScreenSurface sc{d, d.task, d.opacity, d.brightness};
            parsePower(d.power, sc.power);
            screens_.push_back(sc);
        }
}

QString Surfaces::overrideText() const {
    if (overrides_.isEmpty()) return {};
    return "\n// Display layout (surface.reset drops these)\n" + overrides_.join('\n') + "\n";
}

std::vector<HudSurface>& Surfaces::layout(const QString& name, bool cockpitDefault) {
    if (name == "chase") return chase_;
    if (name == "cockpit") return cockpit_;
    return cockpitDefault ? cockpit_ : chase_;
}

QString Surfaces::push(const QStringList& a) {
    if (a.size() < 3) return "error: usage: surface.push <id> <x,y> <w,h> [task=..] [align=..] [scale=..] [opacity=..] [brightness=..] [margin=..] [layout=cockpit|chase]";
    HudSurface s;
    s.id = a[0];
    if (!s.id.startsWith("hud.")) return "error: HUD surface ids start with \"hud.\" (screens come from the ship)";
    if (!parsePair(a[1], s.x, s.y)) return "error: position is x,y (the centre, in viewport fractions: 0,0 is the middle, y up)";
    if (!parsePair(a[2], s.w, s.h) || s.w <= 0 || s.h <= 0) return "error: size is w,h (viewport fractions: 1,1 is the full view)";
    QString lay;
    for (int i = 3; i < a.size(); ++i) {
        QString k, v;
        if (!parseKv(a[i], k, v)) return "error: options are key=value: " + a[i];
        bool ok = true;
        if (k == "task") { if (v != "none" && !displayTask(v)) return "error: no display task \"" + v + "\" (display.tasks lists them)"; s.task = v == "none" ? QString() : v; }
        else if (k == "align") { if (!kAligns.contains(v)) return "error: align is one of " + kAligns.join(' '); s.align = v; }
        else if (k == "scale") s.scale = v.toDouble(&ok);
        else if (k == "opacity") s.opacity = std::clamp(v.toDouble(&ok), 0.0, 1.0);
        else if (k == "brightness") s.brightness = std::clamp(v.toDouble(&ok), 0.0, 4.0);
        else if (k == "margin") s.margin = v.toDouble(&ok);
        else if (k == "layout") { if (v != "cockpit" && v != "chase") return "error: layout is cockpit or chase"; lay = v; }
        else return "error: unknown option " + k;
        if (!ok) return "error: not a number: " + a[i];
    }
    std::vector<HudSurface>& L = layout(lay, cockpitView_);
    L.erase(std::remove_if(L.begin(), L.end(), [&](const HudSurface& e) { return e.id == s.id; }), L.end());   // re-pushing moves it to the top
    L.push_back(s);
    if (recording_) overrides_ << "surface.push " + a.join(' ') + (lay.isEmpty() ? " layout=" + QString(cockpitView_ ? "cockpit" : "chase") : QString());
    return {};
}

QString Surfaces::pop(const QStringList& a) {
    if (a.isEmpty()) return "error: usage: surface.pop <id> [layout=cockpit|chase]";
    QString lay;
    for (int i = 1; i < a.size(); ++i) { QString k, v; if (parseKv(a[i], k, v) && k == "layout") lay = v; }
    std::vector<HudSurface>& L = layout(lay, cockpitView_);
    const auto n = L.size();
    L.erase(std::remove_if(L.begin(), L.end(), [&](const HudSurface& e) { return e.id == a[0]; }), L.end());
    if (L.size() == n) {
        for (const ScreenSurface& s : screens_) if (s.def.id == a[0]) return "error: " + a[0] + " is a physical screen; it can't be popped (display.assign none " + a[0] + " blanks it)";
        return "error: no HUD surface " + a[0] + " in the " + QString(&L == &cockpit_ ? "cockpit" : "chase") + " layout";
    }
    if (recording_) overrides_ << "surface.pop " + a[0] + " layout=" + QString(&L == &cockpit_ ? "cockpit" : "chase");
    return {};
}

QString Surfaces::assign(const QStringList& a) {
    if (a.size() < 2) return "error: usage: display.assign <task|none> <surface> [surface...] [layout=cockpit|chase]";
    const QString task = a[0] == "none" ? QString() : a[0];
    if (!task.isEmpty() && !displayTask(task)) return "error: no display task \"" + task + "\" (display.tasks lists them)";
    QString lay;
    QStringList ids;
    for (int i = 1; i < a.size(); ++i) { QString k, v; if (parseKv(a[i], k, v) && k == "layout") lay = v; else ids << a[i]; }
    std::vector<HudSurface>& L = layout(lay, cockpitView_);
    for (const QString& id : ids) {
        bool found = false;
        if (HudSurface* s = find(L, id)) { s->task = task; found = true; }
        for (ScreenSurface& s : screens_)
            if (s.def.id == id) {
                if (!task.isEmpty() && displayTask(task)->design.isEmpty())   // it projects onto the view: meaningless on a screen
                    return "error: " + task + " is a full-screen HUD layer; it can't go on a cockpit screen";
                s.task = task;
                found = true;
            }
        if (!found) return "error: no surface " + id + " (surface.list shows them)";
    }
    if (recording_) overrides_ << "display.assign " + a[0] + " " + ids.join(' ') + " layout=" + QString(&L == &cockpit_ ? "cockpit" : "chase");
    return {};
}

namespace {
QString look(double opacity, double brightness) {
    QString t;
    if (opacity != 1) t += QString("  opacity %1").arg(opacity, 0, 'g', 3);
    if (brightness != 1) t += QString("  brightness %1").arg(brightness, 0, 'g', 3);
    return t;
}
} // namespace

QString Surfaces::set(const QStringList& a) {
    if (a.size() < 2) return "error: usage: surface.set <surface> [opacity=0-1] [brightness=0-4] [layout=cockpit|chase]";
    double opacity = -1, brightness = -1;
    QString lay;
    for (int i = 1; i < a.size(); ++i) {
        QString k, v;
        if (!parseKv(a[i], k, v)) return "error: options are key=value: " + a[i];
        bool ok = true;
        if (k == "opacity") opacity = std::clamp(v.toDouble(&ok), 0.0, 1.0);
        else if (k == "brightness") brightness = std::clamp(v.toDouble(&ok), 0.0, 4.0);
        else if (k == "layout") lay = v;
        else return "error: surface.set takes opacity and brightness (surface.push changes the rest)";
        if (!ok) return "error: not a number: " + a[i];
    }
    std::vector<HudSurface>& L = layout(lay, cockpitView_);
    bool found = false;
    if (HudSurface* s = find(L, a[0])) {
        if (opacity >= 0) s->opacity = opacity;
        if (brightness >= 0) s->brightness = brightness;
        found = true;
    }
    for (ScreenSurface& s : screens_)
        if (s.def.id == a[0]) {
            if (opacity >= 0) s.opacity = opacity;
            if (brightness >= 0) s.brightness = brightness;
            found = true;
        }
    if (!found) return "error: no surface " + a[0] + " (surface.list shows them)";
    QStringList rec{"surface.set", a[0]};
    if (opacity >= 0) rec << "opacity=" + QString::number(opacity);
    if (brightness >= 0) rec << "brightness=" + QString::number(brightness);
    if (recording_) overrides_ << rec.join(' ') + " layout=" + QString(&L == &cockpit_ ? "cockpit" : "chase");
    return {};
}

QString Surfaces::power(const QStringList& a) {
    if (a.size() < 2) return "error: usage: surface.power <surface>... on|off|hidden|toggle [layout=cockpit|chase]";
    QString lay, state;
    QStringList ids;
    for (const QString& x : a) {
        QString k, v;
        if (parseKv(x, k, v) && k == "layout") lay = v;
        else if (x == "on" || x == "off" || x == "hidden" || x == "toggle") state = x;
        else ids << x;
    }
    if (state.isEmpty() || ids.isEmpty()) return "error: usage: surface.power <surface>... on|off|hidden|toggle [layout=cockpit|chase]";
    std::vector<HudSurface>& L = layout(lay, cockpitView_);
    auto next = [&](Power cur) { Power p = cur; if (state == "toggle") p = cur == Power::On ? Power::Off : Power::On; else parsePower(state, p); return p; };
    for (const QString& id : ids) {
        bool found = false;
        if (HudSurface* s = find(L, id)) { s->power = next(s->power); found = true; }
        for (ScreenSurface& s : screens_) if (s.def.id == id) { s.power = next(s.power); found = true; }
        if (!found) return "error: no surface " + id + " (surface.list shows them)";
    }
    if (recording_) overrides_ << "surface.power " + ids.join(' ') + " " + state + " layout=" + QString(&L == &cockpit_ ? "cockpit" : "chase");
    return {};
}

QString Surfaces::list(bool cockpit) const {
    QStringList out;
    auto lay = [&](const char* name, const std::vector<HudSurface>& L, bool active) {
        out << QString("%1 HUD layout%2 (drawn in this order):").arg(name, active ? " (this view)" : "");
        for (const HudSurface& s : L)
            out << QString("  %1  at %2,%3  size %4,%5  align %6  task %7").arg(s.id, -12).arg(s.x, 0, 'g', 3).arg(s.y, 0, 'g', 3)
                       .arg(s.w, 0, 'g', 3).arg(s.h, 0, 'g', 3).arg(s.align, -2).arg(s.task.isEmpty() ? "none" : s.task) + look(s.opacity, s.brightness) +
                       (s.power != Power::On ? QString("  power %1").arg(powerName(s.power)) : QString());
    };
    lay("Cockpit", cockpit_, cockpit);
    lay("Chase", chase_, !cockpit);
    out << (screens_.empty() ? QString("This ship has no cockpit screens.") : QString("Cockpit screens (from the ship):"));
    for (const ScreenSurface& s : screens_)
        out << QString("  %1  display %2  %3x%4 px%5  task %6").arg(s.def.id, -16).arg(s.def.display).arg(s.def.width).arg(s.def.height)
                   .arg(s.def.transparent ? "  glass" : "").arg(s.task.isEmpty() ? "none" : s.task) + look(s.opacity, s.brightness) +
                   (s.power != Power::On ? QString("  power %1").arg(powerName(s.power)) : QString());
    return out.join('\n');
}

QString Surfaces::tasks() const {
    QStringList out{"Display tasks (display.assign <task> <surface>):"};
    for (const DisplayTask& t : displayTasks())
        out << QString("  %1 %2%3").arg(t.id, -12).arg(t.description).arg(t.design.isEmpty() ? "  [full screen]" : "");
    return out.join('\n');
}

void Surfaces::drawHud(QPainter& p, const HudContext& c) const {
    cockpitView_ = c.cockpit;
    const std::vector<HudSurface>& L = c.cockpit ? cockpit_ : chase_;
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    std::vector<QRectF> seen;
    for (const HudSurface& s : L) {
        const QRectF r = rectOf(s, QSizeF(c.size));
        if (identify) {
            int stack = 0;   // surfaces whose labels would land on this one's (same centre) step down
            for (const QRectF& e : seen) stack += QLineF(e.center(), r.center()).length() < 1;
            const bool grid = std::find(seen.begin(), seen.end(), r) == seen.end();
            seen.push_back(r);
            if (!grid && stack == 0) stack = 1;
            drawTestPattern(p, r.adjusted(2, 2, -2, -2), s.id, s.task + (s.power != Power::On ? QString(" (%1)").arg(powerName(s.power)) : QString()),
                            false, stack, grid);
            continue;
        }
        if (s.power == Power::Hidden) continue;   // nothing at all, and the task doesn't run
        const DisplayTask* t = s.task.isEmpty() ? nullptr : displayTask(s.task);
        if (!t) continue;
        const QRectF area = r.adjusted(s.margin, s.margin, -s.margin, -s.margin);
        if (s.power == Power::Off) {   // the card where the task would be (a full-screen layer: a small one in the middle)
            QRectF box = area;
            if (!t->design.isEmpty()) {
                const double k = std::min({area.width() / t->design.width(), area.height() / t->design.height(), s.scale});
                const QSizeF sz = t->design * k;
                double x = area.left() + (area.width() - sz.width()) / 2, y = area.top() + (area.height() - sz.height()) / 2;
                if (s.align.contains('l')) x = area.left();
                if (s.align.contains('r')) x = area.right() - sz.width();
                if (s.align.startsWith('t')) y = area.top();
                if (s.align.startsWith('b')) y = area.bottom() - sz.height();
                box = QRectF(QPointF(x, y), sz);
            } else {
                box = QRectF(area.center() - QPointF(90, 20), QSizeF(180, 40));
            }
            p.save();
            p.setOpacity(s.opacity);
            drawOffline(p, box, false);
            p.restore();
            continue;
        }
        if (s.opacity >= 1 && s.brightness == 1) { drawTaskIn(p, *t, area, c, s.align, s.scale, true); continue; }
        if (s.opacity <= 0) continue;
        // Opacity and brightness apply to the finished image, not to each stroke: draw it offscreen, then lay it down
        const double k = p.worldTransform().m11();   // logical to device pixels (the HUD scale)
        const QRect dev = QRectF(r.topLeft() * k, r.size() * k).toAlignedRect();
        QImage img(dev.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        {
            QPainter ip(&img);
            ip.setRenderHint(QPainter::Antialiasing);
            ip.setRenderHint(QPainter::TextAntialiasing);
            ip.translate(-dev.topLeft());
            ip.scale(k, k);
            drawTaskIn(ip, *t, area, c, s.align, s.scale, true);
        }
        applyBrightness(img, s.brightness);
        p.save();
        p.resetTransform();
        p.setOpacity(s.opacity);
        p.drawImage(dev.topLeft(), img);
        p.restore();
    }
}

void applyBrightness(QImage& img, double b) {
    if (b == 1 || img.format() != QImage::Format_ARGB32_Premultiplied) return;
    const int m = int(b * 256 + 0.5);
    for (int y = 0; y < img.height(); ++y) {
        QRgb* px = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const int a = qAlpha(px[x]);
            if (!a) continue;
            auto ch = [&](int v) { return std::min(a, (v * m) >> 8); };   // premultiplied: a channel can't exceed alpha
            px[x] = qRgba(ch(qRed(px[x])), ch(qGreen(px[x])), ch(qBlue(px[x])), a);
        }
    }
}

QImage Surfaces::drawScreen(const ScreenSurface& s, const HudContext& c) const {
    QImage img(s.def.width, s.def.height, QImage::Format_RGBA8888);
    img.fill(s.def.transparent ? QColor(0, 0, 0, 0) : QColor(4, 7, 10));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const QRectF r(0, 0, s.def.width, s.def.height);
    if (identify) { drawTestPattern(p, r, s.def.id, s.task + (s.power != Power::On ? QString(" (%1)").arg(powerName(s.power)) : QString()), true); return img; }
    const DisplayTask* t = s.task.isEmpty() ? nullptr : displayTask(s.task);
    const bool bleed = t && t->bleed && s.power == Power::On;   // it draws its own frame, right to the glass's edge
    if (!s.def.transparent && !bleed) {
        p.setPen(QPen(QColor(52, 66, 75), 3));
        p.drawRect(r.adjusted(4, 4, -4, -4));
    }
    if (s.power == Power::Off) { drawOffline(p, r, true); return img; }
    if (t) drawTaskIn(p, *t, bleed ? r : r.adjusted(6, 6, -6, -6), c, "c", 10, false);
    return img;
}
