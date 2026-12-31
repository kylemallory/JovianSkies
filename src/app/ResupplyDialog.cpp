#include "app/ResupplyDialog.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {
const QColor kPanel(6, 9, 12, 235), kBorder(60, 72, 86), kText(220, 228, 235), kDim(130, 142, 152), kAccent(233, 168, 76),
    kCyan(120, 214, 255), kWarn(255, 120, 90), kFaint(130, 142, 152, 90);
QFont font(int px, bool bold = false) { QFont f; f.setPixelSize(px); f.setBold(bold); return f; }
QFont mono(int px, bool bold = false) { QFont f = font(px, bold); f.setFamily("monospace"); f.setStyleHint(QFont::Monospace); return f; }
double pick(const sj::SupplyRequest& r, int i) { return r[i]; }
// To what a row shows (kg, 0.01 kg, rounds), down: a shortfall too small to show is nothing to ask for
// A row for each resupply item, from the item table (Supply.h)
std::array<ResupplyDialog::Row, sj::kItemCount> makeRows() {
    std::array<ResupplyDialog::Row, sj::kItemCount> rows{};
    for (int i = 0; i < sj::kItemCount; ++i) {
        const sj::ItemInfo& f = sj::itemInfo(i);
        rows[size_t(i)] = {f.label, f.unit, 0, 0, f.step, f.decimals};
    }
    return rows;
}
double shown(double v, int decimals) { const double s = std::pow(10.0, decimals); return std::floor(v * s + 1e-9) / s; }
}

void ResupplyDialog::compose(const QString& partner, bool pilot, const sj::SupplyRequest& shortOf, const sj::SupplyRequest& holding, Run run) {
    mode_ = Mode::Compose;
    offer_ = false;
    pilot_ = pilot;
    partner_ = partner;
    shortOf_ = shortOf;
    holding_ = holding;
    run_ = std::move(run);
    rows_ = makeRows();
    for (int i = 0; i < sj::kItemCount; ++i) rows_[size_t(i)].value = shown(std::max(0.0, pick(shortOf, i)), rows_[size_t(i)].decimals);   // what we're short of
    editing_ = -1;
}

void ResupplyDialog::incoming(const QString& partner, bool offer, const sj::SupplyRequest& items, double expiresAt, Run run) {
    mode_ = Mode::Incoming;
    offer_ = offer;
    partner_ = partner;
    expires_ = expiresAt;
    run_ = std::move(run);
    rows_ = makeRows();
    for (int i = 0; i < sj::kItemCount; ++i) rows_[size_t(i)].value = pick(items, i);   // -1: all they have (or all we have)
    editing_ = -1;
}

double ResupplyDialog::ceiling(int row) const {
    // Asking: no more than we can take. Offering: no more than we have.
    return shown(std::max(0.0, pick(offer_ ? holding_ : shortOf_, row)), rows_[size_t(row)].decimals);
}

QString ResupplyDialog::command() const {
    QStringList items;
    for (int i = 0; i < sj::kItemCount; ++i) {
        const Row& r = rows_[size_t(i)];
        if (shown(r.value, r.decimals) <= 0) continue;
        QString n = QString::number(r.value, 'f', r.decimals);
        if (r.decimals > 0) { while (n.endsWith('0')) n.chop(1); if (n.endsWith('.')) n.chop(1); }
        items << QString("%1 %2").arg(sj::itemInfo(i).id, n);
    }
    if (items.isEmpty()) return QString();
    return QString("resupply %1 %2").arg(offer_ ? "give" : "request", items.join(' '));
}

void ResupplyDialog::finish(const QString& command) {
    const Run run = run_;
    close();
    if (run && !command.isEmpty()) run(command);
}

void ResupplyDialog::submit() {
    if (mode_ == Mode::Incoming) { finish("resupply ack"); return; }
    commitTyping();
    const QString c = command();
    if (!c.isEmpty()) finish(c);   // nothing to ask for: stays open
}

void ResupplyDialog::backspaceTap() {
    if (mode_ == Mode::Incoming) finish("resupply nak");
    else close();
}

void ResupplyDialog::startTyping(int row) {
    if (mode_ != Mode::Compose) return;
    commitTyping();
    editing_ = row;
    typed_.clear();
}

void ResupplyDialog::commitTyping() {
    if (editing_ < 0) return;
    Row& r = rows_[size_t(editing_)];
    bool ok = false;
    const double v = typed_.toDouble(&ok);
    if (ok) r.value = std::clamp(v, 0.0, ceiling(editing_));
    editing_ = -1;
    typed_.clear();
}

void ResupplyDialog::step(int row, double notches) {
    if (mode_ != Mode::Compose) return;
    Row& r = rows_[size_t(row)];
    const double v = std::round((r.value + notches * r.step) / r.step) * r.step;   // onto the step's grid
    r.value = std::clamp(v, 0.0, ceiling(row));
}

bool ResupplyDialog::keyPress(const QString& key) {
    if (mode_ == Mode::Off) return false;
    if (editing_ >= 0) {
        if (key == "ENTER" || key == "KP_ENTER") { commitTyping(); return true; }
        if (key == "ESCAPE") { editing_ = -1; typed_.clear(); return true; }
        if (key == "BACKSPACE") { typed_.chop(1); return true; }
        QString k = key;
        if (k.startsWith("KP_")) k = k.mid(3);
        if (k.size() == 1 && (k[0].isDigit() || (k == "." && !typed_.contains('.')))) { typed_ += k; return true; }
        if (k == "PERIOD" || k == "KP_DEL") { if (!typed_.contains('.')) typed_ += '.'; return true; }
        return false;
    }
    if (key == "ENTER" || key == "KP_ENTER") { submit(); return true; }
    if (key == "ESCAPE") { close(); return true; }   // put away; an offer or ask still waits (Enter on the RESUPPLY line)
    if (key == "TAB" && mode_ == Mode::Compose) {
        if (pilot_) {
            offer_ = !offer_;
            for (int i = 0; i < sj::kItemCount; ++i) rows_[size_t(i)].value = offer_ ? 0.0 : ceiling(i);
        }
        return true;
    }
    return false;
}

bool ResupplyDialog::mousePress(const QPointF& pos, const QString& button) {
    if (mode_ == Mode::Off || !box_.contains(pos)) return false;
    if (button != "MOUSE1") return true;
    if (submitRect_.contains(pos)) { submit(); return true; }
    if (cancelRect_.contains(pos)) { backspaceTap(); return true; }
    if (!releaseRect_.isNull() && releaseRect_.contains(pos)) { finish("resupply retract"); return true; }
    if (mode_ != Mode::Compose) return true;
    if (kindRect_.contains(pos)) { keyPress("TAB"); return true; }
    for (int i = 0; i < sj::kItemCount; ++i) {
        const size_t k = size_t(i);
        if (minusRect_[k].contains(pos)) { commitTyping(); step(i, -1); return true; }
        if (plusRect_[k].contains(pos)) { commitTyping(); step(i, 1); return true; }
        if (maxRect_[k].contains(pos)) { commitTyping(); rows_[k].value = ceiling(i); return true; }
        if (valueRect_[k].contains(pos)) { startTyping(i); return true; }
    }
    commitTyping();
    return true;
}

bool ResupplyDialog::wheel(const QPointF& pos, double notches) {
    if (mode_ != Mode::Compose || !box_.contains(pos)) return mode_ != Mode::Off && box_.contains(pos);
    for (int i = 0; i < sj::kItemCount; ++i)
        if (rowRect_[size_t(i)].contains(pos)) { commitTyping(); step(i, notches); return true; }
    return true;
}

std::vector<std::pair<QString, QRectF>> ResupplyDialog::hitAreas() const {
    std::vector<std::pair<QString, QRectF>> h;
    if (mode_ == Mode::Off) return h;
    h.push_back({"box", box_});
    h.push_back({mode_ == Mode::Incoming ? "accept" : "submit", submitRect_});
    h.push_back({mode_ == Mode::Incoming ? "refuse" : "cancel", cancelRect_});
    if (!releaseRect_.isNull()) h.push_back({"release", releaseRect_});
    if (mode_ == Mode::Compose) {
        h.push_back({"kind", kindRect_});
        for (int i = 0; i < sj::kItemCount; ++i) {
            const size_t k = size_t(i);
            h.push_back({QString("%1.minus").arg(sj::itemInfo(i).id), minusRect_[k]});
            h.push_back({QString("%1.plus").arg(sj::itemInfo(i).id), plusRect_[k]});
            h.push_back({QString("%1.value").arg(sj::itemInfo(i).id), valueRect_[k]});
            h.push_back({QString("%1.max").arg(sj::itemInfo(i).id), maxRect_[k]});
        }
    }
    return h;
}

void ResupplyDialog::draw(QPainter& p, const QSizeF& size, double now, bool coupled) {
    if (mode_ == Mode::Off) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    // Below the middle, so the reticule and what's ahead stay in view (the ship is still flying)
    const double rowH = 42, W = std::min(480.0, size.width() - 40), H = 192 + rowH * sj::kItemCount;
    box_ = QRectF(size.width() / 2 - W / 2, std::min(size.height() * 0.56, size.height() - H - 20), W, H);
    p.setPen(QPen(mode_ == Mode::Incoming ? kAccent : kBorder, 1.5));
    p.setBrush(kPanel);
    p.drawRoundedRect(box_, 8, 8);
    const double L = box_.left() + 24, R = box_.right() - 24;
    const QString who = partner_.isEmpty() ? QString("SUPPLIER") : partner_.toUpper();
    // Header: what this is, and whom it's with
    p.setFont(font(13, true));
    p.setPen(kDim);
    p.drawText(QRectF(L, box_.top() + 14, R - L, 18), Qt::AlignLeft | Qt::AlignVCenter, "RESUPPLY");
    p.setFont(font(20, true));
    p.setPen(kText);
    QString title;
    if (mode_ == Mode::Incoming) title = who + (offer_ ? " OFFERS" : " ASKS FOR");
    else title = (offer_ ? "OFFER " : "ASK ") + who;
    p.drawText(QRectF(L, box_.top() + 34, R - L, 28), Qt::AlignLeft | Qt::AlignVCenter, title);
    kindRect_ = QRectF();
    if (mode_ == Mode::Compose) {   // ASK | OFFER (Tab); offering is to another pilot only
        const double sw = 70, sh = 24, sx = R - 2 * sw, sy = box_.top() + 36;
        kindRect_ = QRectF(sx, sy, 2 * sw, sh);
        for (int i = 0; i < 2; ++i) {
            const QRectF r(sx + i * sw, sy, sw, sh);
            const bool on = (i == 1) == offer_, can = i == 0 || pilot_;
            p.setPen(QPen(on ? kAccent : kBorder, 1.2));
            p.setBrush(on ? QColor(233, 168, 76, 40) : QColor(255, 255, 255, 8));
            p.drawRoundedRect(r.adjusted(1, 0, -1, 0), 4, 4);
            p.setFont(font(12, true));
            p.setPen(on ? kAccent : can ? kText : kFaint);
            p.drawText(r, Qt::AlignCenter, i == 0 ? "ASK" : "OFFER");
        }
    } else {   // how long they'll wait
        p.setFont(mono(14, true));
        p.setPen(kAccent);
        p.drawText(QRectF(L, box_.top() + 34, R - L, 28), Qt::AlignRight | Qt::AlignVCenter, QString("%1 s").arg(std::max(0, int(std::ceil(expires_ - now)))));
    }
    // The items
    const double ry0 = box_.top() + 76;
    for (int i = 0; i < sj::kItemCount; ++i) {
        const size_t k = size_t(i);
        const Row& r = rows_[k];
        const QRectF row(L, ry0 + i * rowH, R - L, rowH - 6);
        rowRect_[k] = row;
        const bool hot = row.contains(hover_) && mode_ == Mode::Compose;
        p.setPen(Qt::NoPen);
        p.setBrush(hot ? QColor(255, 255, 255, 14) : QColor(255, 255, 255, 6));
        p.drawRoundedRect(row, 4, 4);
        p.setFont(font(14, true));
        p.setPen(r.value != 0 ? kText : kDim);
        p.drawText(row.adjusted(12, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, r.name);
        QString val;
        if (r.value < 0) val = "ALL";
        else val = QString::number(r.value, 'f', r.decimals) + (r.unit[0] ? QString(" ") + r.unit : QString());
        if (mode_ == Mode::Incoming) {
            minusRect_[k] = plusRect_[k] = valueRect_[k] = maxRect_[k] = QRectF();
            p.setFont(mono(16, true));
            p.setPen(r.value != 0 ? kCyan : kDim);
            p.drawText(row.adjusted(0, 0, -12, 0), Qt::AlignRight | Qt::AlignVCenter, r.value == 0 ? QString("—") : val);
            continue;
        }
        // − value + MAX
        const double bh = row.height() - 10, by = row.top() + 5, bw = 30, mw = 48, vw = 130;
        maxRect_[k] = QRectF(row.right() - 8 - mw, by, mw, bh);
        plusRect_[k] = QRectF(maxRect_[k].left() - 8 - bw, by, bw, bh);
        valueRect_[k] = QRectF(plusRect_[k].left() - 4 - vw, by, vw, bh);
        minusRect_[k] = QRectF(valueRect_[k].left() - 4 - bw, by, bw, bh);
        auto small = [&](const QRectF& b, const QString& t) {
            p.setPen(QPen(b.contains(hover_) ? kAccent : kBorder, 1.2));
            p.setBrush(QColor(255, 255, 255, 10));
            p.drawRoundedRect(b, 4, 4);
            p.setFont(font(t.size() > 1 ? 11 : 16, true));
            p.setPen(kText);
            p.drawText(b, Qt::AlignCenter, t);
        };
        small(minusRect_[k], "−");
        small(plusRect_[k], "+");
        small(maxRect_[k], offer_ ? "ALL" : "MAX");
        const bool typing = editing_ == i;
        p.setPen(QPen(typing ? kAccent : QColor(0, 0, 0, 0), 1.2));
        p.setBrush(typing ? QColor(233, 168, 76, 25) : Qt::NoBrush);
        p.drawRoundedRect(valueRect_[k], 4, 4);
        p.setFont(mono(16, true));
        p.setPen(r.value > 0 || typing ? kCyan : kDim);
        p.drawText(valueRect_[k].adjusted(0, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter, typing ? typed_ + "_" : val);
    }
    // Buttons: the main one (Enter), the other (Backspace), and letting go of the partner (only by mouse)
    const double by = box_.bottom() - 74, bhh = 42;
    const bool canSubmit = mode_ == Mode::Incoming || !command().isEmpty();
    const double gap = 12, nb = coupled ? 3 : 2, bw = (R - L - gap * (nb - 1)) / nb;
    submitRect_ = QRectF(L, by, bw, bhh);
    cancelRect_ = QRectF(L + bw + gap, by, bw, bhh);
    releaseRect_ = coupled ? QRectF(L + 2 * (bw + gap), by, bw, bhh) : QRectF();
    auto button = [&](const QRectF& r, const QString& t, const QString& hint, const QColor& edge, bool enabled) {
        const bool hot = enabled && r.contains(hover_);
        p.setPen(QPen(enabled ? edge : kBorder, hot ? 2.2 : 1.5));
        p.setBrush(edge == kAccent && enabled ? QColor(233, 168, 76, hot ? 60 : 40) : QColor(255, 255, 255, hot ? 20 : 10));
        p.drawRoundedRect(r, 6, 6);
        p.setFont(font(16, true));
        p.setPen(!enabled ? kFaint : edge == kBorder ? kText : edge);
        p.drawText(r.adjusted(0, 2, 0, -14), Qt::AlignCenter, t);
        p.setFont(font(11));
        p.setPen(kDim);
        p.drawText(r.adjusted(0, 20, 0, -2), Qt::AlignCenter, hint);
    };
    if (mode_ == Mode::Incoming) {
        button(submitRect_, "Accept", "Enter", kAccent, true);
        button(cancelRect_, "Refuse", "Backspace", kBorder, true);
    } else {
        button(submitRect_, offer_ ? "Offer" : "Ask", "Enter", kAccent, canSubmit);
        button(cancelRect_, "Cancel", "Backspace", kBorder, true);
    }
    if (coupled) button(releaseRect_, "Release", "lets go", kWarn, true);
    // What it will run, faint, in the corner: a convenience, not a lesson
    const QString c = mode_ == Mode::Incoming ? QString("resupply ack  /  resupply nak") : command();
    p.setFont(mono(10));
    p.setPen(kFaint);
    p.drawText(QRectF(L, box_.bottom() - 24, R - L, 16), Qt::AlignRight | Qt::AlignVCenter, p.fontMetrics().elidedText(c, Qt::ElideLeft, int(R - L)));
    p.restore();
}
