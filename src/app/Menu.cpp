#include "app/Menu.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace {
const QColor kPanel(6, 9, 12, 238), kBorder(60, 72, 86), kText(220, 228, 235), kDim(130, 142, 152), kAccent(233, 168, 76),
    kCyan(120, 214, 255), kRowHover(255, 255, 255, 18), kRowFocus(233, 168, 76, 34), kTrack(40, 48, 58);
constexpr double kRowH = 40, kPad = 28;
QFont font(int px, bool bold = false) { QFont f; f.setPixelSize(px); f.setBold(bold); return f; }
}

Menu::Item Menu::Item::button(const QString& label, std::function<void()> f, const QString& hint) {
    Item i; i.kind = Button; i.label = label; i.activate = std::move(f); i.hint = hint; return i;
}
Menu::Item Menu::Item::toggle(const QString& label, std::function<bool()> get, std::function<void(bool)> set, const QString& hint) {
    Item i; i.kind = Toggle; i.label = label; i.getBool = std::move(get); i.setBool = std::move(set); i.hint = hint; return i;
}
Menu::Item Menu::Item::choice(const QString& label, std::function<QStringList()> opts, std::function<int()> get, std::function<void(int)> set,
                              const QString& hint) {
    Item i; i.kind = Choice; i.label = label; i.options = std::move(opts); i.getIndex = std::move(get); i.setIndex = std::move(set); i.hint = hint;
    return i;
}
Menu::Item Menu::Item::slider(const QString& label, double min, double max, double step, std::function<double()> get,
                              std::function<void(double)> set, std::function<QString(double)> fmt, const QString& hint) {
    Item i; i.kind = Slider; i.label = label; i.min = min; i.max = max; i.step = step;
    i.getValue = std::move(get); i.setValue = std::move(set); i.format = std::move(fmt); i.hint = hint;
    return i;
}
Menu::Item Menu::Item::info(const QString& label, std::function<QString()> text) {
    Item i; i.kind = Info; i.label = label; i.text = std::move(text); return i;
}

Menu::Item Menu::Item::var(sj::cmd::System& s, const QString& name, const QString& label, const QString& hint,
                           std::function<void(const QString&)> report) {
    using sj::cmd::Type;
    const sj::cmd::Var* v = s.var(name);
    if (!v) return info(label + ": no variable " + name);
    auto issue = [&s, name, report](const QString& value) {
        const QString out = s.execute(QString("set %1 \"%2\"").arg(name, value));
        if (!out.isEmpty() && report) report(out);
    };
    const QString h = hint.isEmpty() ? v->description : hint;
    switch (v->type) {
    case Type::Bool:
        return toggle(label, [&s, name] { const auto* x = s.var(name); return x && x->on(); }, [issue](bool b) { issue(b ? "1" : "0"); }, h);
    case Type::Choice:
        return choice(label,
                      [&s, name] { QStringList l; if (const auto* x = s.var(name); x && x->options) for (const auto& o : x->options()) l << (o.label.isEmpty() ? o.value : o.label); return l; },
                      [&s, name] {
                          const auto* x = s.var(name);
                          if (!x || !x->options) return -1;
                          const auto o = x->options();
                          for (int i = 0; i < o.size(); ++i) if (o[i].value == x->get()) return i;
                          return -1;
                      },
                      [&s, name, issue](int i) { if (const auto* x = s.var(name); x && x->options) { const auto o = x->options(); if (i >= 0 && i < o.size()) issue(o[i].value); } },
                      h);
    case Type::Int: case Type::Float: {
        const double scale = v->displayScale;
        const QString unit = v->unit;
        const int dec = v->type == Type::Int || v->step * scale >= 1 ? 0 : (v->step * scale >= 0.1 ? 1 : 2);
        return slider(label, v->min, v->max, v->step > 0 ? v->step : (v->max - v->min) / 100,
                      [&s, name] { const auto* x = s.var(name); return x ? x->number() : 0.0; },
                      [issue](double x) { issue(QString::number(x, 'g', 10)); },
                      [scale, unit, dec](double x) { return QString::number(x * scale, 'f', dec) + unit; }, h);
    }
    case Type::String: return info(label + ": " + v->get());
    }
    return info(label);
}

Menu::Item Menu::Item::keyBind(const QString& label, std::function<QString()> keys, std::function<void(const QString&)> set,
                               const QString& hint) {
    Item i; i.kind = KeyBind; i.label = label; i.text = std::move(keys); i.setKey = std::move(set); i.hint = hint; return i;
}

void Menu::open(const QString& id) {
    stack_.push_back(id);
    tab_ = 0;
    rebuild();
}

void Menu::back() {
    if (!stack_.empty()) stack_.pop_back();
    tab_ = 0;
    if (!stack_.empty()) rebuild();
}

void Menu::close() { stack_.clear(); drag_ = -1; }

void Menu::rebuild() {
    if (stack_.empty() || !builder_) return;
    page_ = builder_(stack_.back());
    if (page_.lists.empty()) page_.lists.emplace_back();
    tab_ = std::clamp(tab_, 0, int(page_.lists.size()) - 1);
    focus_ = -1;
    hover_ = drag_ = capture_ = -1;
    scroll_ = 0;
    moveFocus(+1);
}

void Menu::setTab(int t) {
    if (page_.lists.empty()) return;
    tab_ = std::clamp(t, 0, int(page_.lists.size()) - 1);
    focus_ = hover_ = capture_ = -1;
    scroll_ = 0;
    moveFocus(+1);
}

std::vector<Menu::Item>& Menu::items() { return page_.lists[size_t(tab_)]; }

bool Menu::usable(const Item& it) const { return it.kind != Item::Info && (!it.enabled || it.enabled()); }

void Menu::moveFocus(int dir) {
    auto& v = items();
    if (v.empty()) { focus_ = -1; return; }
    int i = focus_;
    for (size_t n = 0; n < v.size(); ++n) {
        i = (i + dir + int(v.size())) % int(v.size());
        if (usable(v[size_t(i)])) { focus_ = i; return; }
    }
    focus_ = -1;
}

void Menu::change(Item& it, int dir) {
    if (!usable(it)) return;
    switch (it.kind) {
    case Item::Toggle: it.setBool(!it.getBool()); break;
    case Item::Choice: {
        const int n = int(it.options().size());
        if (n > 0) it.setIndex((it.getIndex() + dir + n) % n);
        break;
    }
    case Item::Slider: it.setValue(std::clamp(it.getValue() + dir * it.step, it.min, it.max)); break;
    case Item::Button: if (dir > 0) { auto f = it.activate; f(); } break;   // a copy: the page may be rebuilt inside
    case Item::KeyBind: if (dir > 0) { if (onCaptureKey) { const Item row = it; onCaptureKey(row); } else capture_ = focus_; } break;
    case Item::Info: break;
    }
}

void Menu::sliderAt(Item& it, double x) {
    if (size_t(drag_) >= controls_.size()) return;
    const QRectF track = controls_[size_t(drag_)];
    const double f = std::clamp((x - track.left()) / track.width(), 0.0, 1.0);
    double v = it.min + f * (it.max - it.min);
    v = std::round(v / it.step) * it.step;
    it.setValue(std::clamp(v, it.min, it.max));
}

bool Menu::key(int k, bool shift) {
    if (!isOpen()) return false;
    if (capture_ >= 0) {   // waiting for a key for a KeyBind row
        auto& v = items();
        const int row = capture_;
        capture_ = -1;
        if (k == Qt::Key_Escape) return true;
        const QString name = sj::cmd::keyName(k);
        if (!name.isEmpty() && name != "`" && size_t(row) < v.size() && v[size_t(row)].setKey) v[size_t(row)].setKey(name);
        return true;
    }
    auto& v = items();
    Item* f = focus_ >= 0 && size_t(focus_) < v.size() ? &v[size_t(focus_)] : nullptr;
    if (overlay_ && (k == Qt::Key_W || k == Qt::Key_S || k == Qt::Key_A || k == Qt::Key_D || k == Qt::Key_Space || k == Qt::Key_Backspace))
        return false;   // in flight these belong to the ship
    switch (k) {
    case Qt::Key_Escape: case Qt::Key_Backspace: back(); return true;
    case Qt::Key_Up: case Qt::Key_W: moveFocus(-1); return true;
    case Qt::Key_Down: case Qt::Key_S: moveFocus(+1); return true;
    case Qt::Key_Left: case Qt::Key_A: if (f && f->kind != Item::Button) change(*f, -1); return true;
    case Qt::Key_Right: case Qt::Key_D: if (f && f->kind != Item::Button) change(*f, +1); return true;
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space:
        if (f) change(*f, +1);
        return true;
    case Qt::Key_Tab: case Qt::Key_Backtab: case Qt::Key_PageUp: case Qt::Key_PageDown:
        if (page_.lists.size() > 1) {
            const int dir = (k == Qt::Key_Backtab || k == Qt::Key_PageUp || shift) ? -1 : 1;
            tab_ = (tab_ + dir + int(page_.lists.size())) % int(page_.lists.size());
            focus_ = -1; hover_ = -1; capture_ = -1; scroll_ = 0;
            moveFocus(+1);
        }
        return true;
    default: return !overlay_;   // a full menu has the keyboard; an overlay passes other keys on
    }
}

void Menu::mouseMove(const QPointF& pos) {
    if (!isOpen()) return;
    if (drag_ >= 0 && size_t(drag_) < items().size()) { sliderAt(items()[size_t(drag_)], pos.x()); return; }
    hover_ = -1;
    for (size_t i = 0; i < rows_.size() && i < items().size(); ++i)
        if (rows_[i].contains(pos) && usable(items()[i])) { hover_ = int(i); focus_ = int(i); }
}

void Menu::mousePress(const QPointF& pos, int button) {
    if (!isOpen()) return;
    if (capture_ >= 0) {   // a mouse button for a KeyBind row
        auto& v = items();
        const int row = capture_;
        capture_ = -1;
        const QString name = sj::cmd::mouseButtonName(button);
        if (!name.isEmpty() && size_t(row) < v.size() && v[size_t(row)].setKey) v[size_t(row)].setKey(name);
        return;
    }
    if (button != Qt::LeftButton) return;
    for (size_t t = 0; t < tabRects_.size(); ++t)
        if (tabRects_[t].contains(pos)) { tab_ = int(t); focus_ = hover_ = capture_ = -1; scroll_ = 0; moveFocus(+1); return; }
    for (size_t i = 0; i < rows_.size() && i < items().size(); ++i) {
        Item& it = items()[i];
        if (!rows_[i].contains(pos) || !usable(it)) continue;
        focus_ = int(i);
        const QRectF c = controls_[i];
        switch (it.kind) {
        case Item::Button: { auto f = it.activate; f(); return; }   // a copy: the page may be rebuilt inside
        case Item::Toggle: it.setBool(!it.getBool()); return;
        case Item::Choice: change(it, pos.x() < c.center().x() ? -1 : +1); return;
        case Item::Slider:
            if (c.adjusted(-8, -10, 8, 10).contains(pos)) { drag_ = int(i); sliderAt(it, pos.x()); }
            return;
        case Item::KeyBind: if (onCaptureKey) { const Item row = it; onCaptureKey(row); } else capture_ = int(i); return;
        case Item::Info: return;
        }
    }
}

void Menu::mouseRelease() { drag_ = -1; }

void Menu::wheel(double steps) {
    if (!isOpen()) return;
    if (hover_ >= 0 && size_t(hover_) < items().size()) {
        Item& it = items()[size_t(hover_)];
        if (it.kind == Item::Slider || it.kind == Item::Choice) { change(it, steps > 0 ? +1 : -1); return; }
    }
    scroll_ = std::max(0.0, scroll_ - steps * kRowH * 2);   // clamped when drawn
}

void Menu::draw(QPainter& p, const QSize& size) {
    if (!isOpen()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (!overlay_) p.fillRect(QRect(QPoint(0, 0), size), QColor(0, 0, 0, 110));
    auto& v = items();
    // Panel height from its content
    double contentH = 0;
    for (const Item& it : v) contentH += it.kind == Item::Info ? 30 : kRowH;
    const double W = std::min<double>(page_.width, size.width() - 32);
    const double H = std::min<double>(size.height() - 32, 70 + (page_.tabs.isEmpty() ? 0 : 46) + contentH + 86);
    panel_ = overlay_ ? QRectF(size.width() - W - 24, std::min(70.0, (size.height() - H) / 2), W, H)
                      : QRectF((size.width() - W) / 2, (size.height() - H) / 2, W, H);
    p.setPen(kBorder);
    p.setBrush(kPanel);
    p.drawRoundedRect(panel_, 10, 10);
    double y = panel_.top() + 22;
    p.setFont(font(22, true));
    p.setPen(kText);
    p.drawText(QRectF(panel_.left() + kPad, y, W - 2 * kPad, 30), Qt::AlignLeft | Qt::AlignVCenter, page_.title);
    y += 44;
    tabRects_.clear();
    if (!page_.tabs.isEmpty()) {
        double x = panel_.left() + kPad;
        p.setFont(font(15, true));
        for (int t = 0; t < page_.tabs.size(); ++t) {
            const double tw = p.fontMetrics().horizontalAdvance(page_.tabs[t]) + 28;
            const QRectF r(x, y, tw, 32);
            tabRects_.push_back(r);
            if (t == tab_) { p.setPen(Qt::NoPen); p.setBrush(QColor(233, 168, 76, 40)); p.drawRoundedRect(r, 6, 6); }
            p.setPen(t == tab_ ? kAccent : kDim);
            p.drawText(r, Qt::AlignCenter, page_.tabs[t]);
            x += tw + 8;
        }
        p.setPen(kBorder);
        p.drawLine(QPointF(panel_.left() + kPad, y + 38), QPointF(panel_.right() - kPad, y + 38));
        y += 46;
    }
    rows_.assign(v.size(), QRectF());
    controls_.assign(v.size(), QRectF());
    const double left = panel_.left() + kPad, right = panel_.right() - kPad, ctlW = std::min(300.0, W * 0.45);
    // Scrolling: a list taller than the panel scrolls, keeping the focused row in view.
    listArea_ = QRectF(panel_.left(), y, panel_.width(), panel_.bottom() - 86 - y);
    const double maxScroll = std::max(0.0, contentH - listArea_.height());
    if (focus_ >= 0 && size_t(focus_) < v.size()) {
        double fy = 0;
        for (int i = 0; i < focus_; ++i) fy += v[size_t(i)].kind == Item::Info ? 30 : kRowH;
        if (fy < scroll_) scroll_ = fy;
        if (fy + kRowH > scroll_ + listArea_.height()) scroll_ = fy + kRowH - listArea_.height();
    }
    scroll_ = std::clamp(scroll_, 0.0, maxScroll);
    y -= scroll_;
    p.save();
    p.setClipRect(listArea_);
    for (size_t i = 0; i < v.size(); ++i) {
        const Item& it = v[i];
        const bool on = usable(it);
        if (y + kRowH < listArea_.top() || y > listArea_.bottom()) {   // scrolled out of view: no hit area
            y += it.kind == Item::Info ? 30 : kRowH;
            continue;
        }
        if (it.kind == Item::Info) {
            p.setFont(font(13));
            p.setPen(kDim);
            const QString t = it.text ? it.text() : it.label;
            p.drawText(QRectF(left, y, right - left, 30), Qt::AlignLeft | Qt::AlignVCenter, t);
            y += 30;
            continue;
        }
        const QRectF row(left - 10, y + 2, right - left + 20, kRowH - 4);
        rows_[i] = row;
        if (int(i) == focus_) { p.setPen(Qt::NoPen); p.setBrush(kRowFocus); p.drawRoundedRect(row, 6, 6); }
        else if (int(i) == hover_) { p.setPen(Qt::NoPen); p.setBrush(kRowHover); p.drawRoundedRect(row, 6, 6); }
        p.setFont(font(16, it.kind == Item::Button));
        p.setPen(on ? kText : kDim);
        p.drawText(QRectF(left, y, right - left - ctlW, kRowH), Qt::AlignLeft | Qt::AlignVCenter, it.label);
        const QRectF ctl(right - ctlW, y + 8, ctlW, kRowH - 16);
        controls_[i] = ctl;
        p.setFont(font(15));
        switch (it.kind) {
        case Item::Button:
            p.setPen(on ? kAccent : kDim);
            p.drawText(ctl, Qt::AlignRight | Qt::AlignVCenter, "›");
            break;
        case Item::Toggle: {
            const bool b = it.getBool();
            const QRectF pill(ctl.right() - 64, ctl.top(), 64, ctl.height());
            p.setPen(Qt::NoPen);
            p.setBrush(b && on ? QColor(233, 168, 76, 200) : kTrack);
            p.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
            p.setPen(b && on ? QColor(10, 10, 10) : kDim);
            p.drawText(pill, Qt::AlignCenter, b ? "On" : "Off");
            break;
        }
        case Item::Choice: {
            const QStringList o = it.options();
            const int idx = it.getIndex();
            const QString val = idx >= 0 && idx < o.size() ? o[idx] : QString("—");
            p.setPen(on ? kCyan : kDim);
            p.drawText(ctl, Qt::AlignLeft | Qt::AlignVCenter, "‹");
            p.drawText(ctl, Qt::AlignRight | Qt::AlignVCenter, "›");
            p.setPen(on ? kText : kDim);
            p.drawText(ctl.adjusted(18, 0, -18, 0), Qt::AlignCenter, p.fontMetrics().elidedText(val, Qt::ElideRight, int(ctl.width() - 40)));
            break;
        }
        case Item::Slider: {
            const double val = it.getValue();
            const double f = std::clamp((val - it.min) / (it.max - it.min), 0.0, 1.0);
            const QRectF track(ctl.left(), ctl.center().y() - 3, ctl.width() - 76, 6);
            controls_[i] = QRectF(track.left(), ctl.top(), track.width(), ctl.height());
            p.setPen(Qt::NoPen);
            p.setBrush(kTrack);
            p.drawRoundedRect(track, 3, 3);
            p.setBrush(on ? kAccent : kDim);
            p.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * f, track.height()), 3, 3);
            p.drawEllipse(QPointF(track.left() + track.width() * f, track.center().y()), 8, 8);
            p.setPen(on ? kText : kDim);
            p.drawText(QRectF(ctl.right() - 66, ctl.top(), 66, ctl.height()), Qt::AlignRight | Qt::AlignVCenter,
                       it.format ? it.format(val) : QString::number(val, 'f', 2));
            break;
        }
        case Item::KeyBind: {
            const bool waiting = int(i) == capture_;
            p.setPen(waiting ? kAccent : (on ? kCyan : kDim));
            p.drawText(ctl, Qt::AlignRight | Qt::AlignVCenter,
                       waiting ? QStringLiteral("Press a key or button… (Esc cancels)")
                               : p.fontMetrics().elidedText(it.text ? it.text() : QString(), Qt::ElideLeft, int(ctl.width())));
            break;
        }
        case Item::Info: break;
        }
        y += kRowH;
    }
    p.restore();
    if (maxScroll > 0) {   // scroll bar
        const QRectF track(panel_.right() - 8, listArea_.top(), 3, listArea_.height());
        const double h = track.height() * listArea_.height() / contentH;
        p.fillRect(track, kTrack);
        p.fillRect(QRectF(track.left(), track.top() + (track.height() - h) * scroll_ / maxScroll, 3, h), kAccent);
    }
    // Hint for the focused item, then key help
    const Item* f = focus_ >= 0 && size_t(focus_) < v.size() ? &v[size_t(focus_)] : nullptr;
    p.setFont(font(13));
    p.setPen(kDim);
    if (f && !f->hint.isEmpty())
        p.drawText(QRectF(left, panel_.bottom() - 74, right - left, 36), Qt::AlignLeft | Qt::TextWordWrap, f->hint);
    p.drawText(QRectF(left, panel_.bottom() - 32, right - left, 20), Qt::AlignLeft | Qt::AlignVCenter,
               page_.tabs.isEmpty() ? "↑↓ select   Enter choose   ←→ change   Esc back"
                                    : "↑↓ select   ←→ change   Tab next tab   Esc back");
    p.restore();
}
