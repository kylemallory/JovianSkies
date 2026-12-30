#include "app/BindCapture.h"

#include "cmd/Commands.h"

#include <QPainter>

#include <cmath>

namespace {
const QColor kPanel(6, 9, 12, 245), kBorder(60, 72, 86), kText(220, 228, 235), kDim(130, 142, 152), kAccent(233, 168, 76),
    kCyan(120, 214, 255), kWarn(255, 120, 90);
QFont font(int px, bool bold = false) { QFont f; f.setPixelSize(px); f.setBold(bold); return f; }
}

void BindCapture::start(const QString& what, Confirm onConfirm, Describe describe) {
    what_ = what;
    confirm_ = std::move(onConfirm);
    describe_ = std::move(describe);
    key_.clear(); notes_.clear(); refused_.clear(); loneMod_.clear();
    wheelX_ = wheelY_ = 0;
    state_ = State::Waiting;
}

void BindCapture::caughtKey(const QString& key) {
    key_ = key;
    notes_ = describe_ ? describe_(key) : QString();
    refused_.clear();
    loneMod_.clear();
    state_ = State::Caught;
}

void BindCapture::finish(bool confirm) {
    state_ = State::Off;
    if (confirm && confirm_) confirm_(key_);
}

void BindCapture::keyPress(const QString& key, int mods) {
    using namespace sj::cmd;
    if (state_ == State::Caught) {
        if (key == "ENTER" || key == "KP_ENTER") finish(true);
        else if (key == "BACKSPACE") { state_ = State::Waiting; key_.clear(); loneMod_.clear(); }
        else if (key == "ESCAPE") finish(false);
        return;
    }
    if (state_ != State::Waiting) return;
    if (key == "ESCAPE") { finish(false); return; }
    if (key.isEmpty()) { refused_ = "That key has no name here yet: try another"; return; }
    if (key == "`") { refused_ = "` opens the console and can't be bound"; return; }
    if (modOfKey(key)) { loneMod_ = key; return; }   // a combination's modifier, or the key itself if let go alone
    caughtKey(comboName(key, mods));
}

void BindCapture::keyRelease(const QString& key) {
    if (state_ == State::Waiting && !loneMod_.isEmpty() && key == loneMod_) caughtKey(key);
}

void BindCapture::mousePress(const QPointF& pos, const QString& button, int mods) {
    if (state_ == State::Caught) {
        if (button != "MOUSE1") return;
        if (okRect_.contains(pos)) finish(true);
        else if (retryRect_.contains(pos)) { state_ = State::Waiting; key_.clear(); }
        else if (cancelRect_.contains(pos)) finish(false);
        return;
    }
    if (state_ == State::Waiting && !button.isEmpty()) caughtKey(sj::cmd::comboName(button, mods));
}

void BindCapture::wheel(double dx, double dy, int mods) {
    if (state_ != State::Waiting) return;
    wheelX_ += dx; wheelY_ += dy;
    if (std::fabs(wheelY_) >= 1) caughtKey(sj::cmd::comboName(wheelY_ > 0 ? "MWHEELUP" : "MWHEELDOWN", mods));
    else if (std::fabs(wheelX_) >= 1) caughtKey(sj::cmd::comboName(wheelX_ > 0 ? "MWHEELLEFT" : "MWHEELRIGHT", mods));
}

void BindCapture::draw(QPainter& p, const QSizeF& size) {
    if (state_ == State::Off) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(QRectF(QPointF(0, 0), size), QColor(0, 0, 0, 110));   // the game (or the menu) behind, dimmed
    const double W = std::min(680.0, size.width() - 40), H = 300;
    const QRectF box(size.width() / 2 - W / 2, size.height() / 2 - H / 2, W, H);
    p.setPen(QPen(kBorder, 1.5));
    p.setBrush(kPanel);
    p.drawRoundedRect(box, 8, 8);
    const double L = box.left() + 28, R = box.right() - 28;
    p.setFont(font(14, true));
    p.setPen(kDim);
    p.drawText(QRectF(L, box.top() + 18, R - L, 20), Qt::AlignLeft | Qt::AlignVCenter, "BIND A KEY");
    p.setFont(font(20, true));
    p.setPen(kText);
    p.drawText(QRectF(L, box.top() + 42, R - L, 30), Qt::AlignLeft | Qt::AlignVCenter,
               p.fontMetrics().elidedText(what_, Qt::ElideRight, int(R - L)));
    if (state_ == State::Waiting) {
        p.setFont(font(26, true));
        p.setPen(kAccent);
        p.drawText(QRectF(L, box.top() + 100, R - L, 44), Qt::AlignCenter, "Press a key, mouse button or wheel");
        p.setFont(font(15));
        p.setPen(kDim);
        p.drawText(QRectF(L, box.top() + 150, R - L, 22), Qt::AlignCenter, "Hold Ctrl, Alt or Shift with it for a combination.");
        p.drawText(QRectF(L, box.top() + 174, R - L, 22), Qt::AlignCenter, "Esc cancels.");
        if (!refused_.isEmpty()) {
            p.setPen(kWarn);
            p.drawText(QRectF(L, box.top() + 210, R - L, 22), Qt::AlignCenter, refused_);
        }
        okRect_ = retryRect_ = cancelRect_ = QRectF();
    } else {
        // The key as the console names it (what "bind" and "binds" use), then the same in words
        QFont mono = font(30, true);
        mono.setFamily("monospace");
        mono.setStyleHint(QFont::Monospace);
        p.setFont(mono);
        p.setPen(kCyan);
        p.drawText(QRectF(L, box.top() + 80, R - L, 40), Qt::AlignCenter, key_);
        p.setFont(font(14));
        p.setPen(kText);
        if (const QString pretty = sj::cmd::prettyKey(key_); pretty.toUpper() != key_)
            p.drawText(QRectF(L, box.top() + 120, R - L, 20), Qt::AlignCenter, pretty);
        p.setPen(kDim);
        const QStringList lines = notes_.split('\n', Qt::SkipEmptyParts);
        for (int i = 0; i < lines.size() && i < 3; ++i)
            p.drawText(QRectF(L, box.top() + 146 + 20 * i, R - L, 20), Qt::AlignCenter,
                       p.fontMetrics().elidedText(lines[i], Qt::ElideRight, int(R - L)));
        const double bw = (R - L - 2 * 16) / 3, by = box.bottom() - 62;
        okRect_ = QRectF(L, by, bw, 40);
        retryRect_ = QRectF(L + bw + 16, by, bw, 40);
        cancelRect_ = QRectF(L + 2 * (bw + 16), by, bw, 40);
        auto button = [&](const QRectF& r, const QString& t, const QString& hint, bool primary) {
            p.setPen(QPen(primary ? kAccent : kBorder, 1.5));
            p.setBrush(primary ? QColor(233, 168, 76, 40) : QColor(255, 255, 255, 10));
            p.drawRoundedRect(r, 6, 6);
            p.setFont(font(16, true));
            p.setPen(primary ? kAccent : kText);
            p.drawText(r.adjusted(0, 2, 0, -14), Qt::AlignCenter, t);
            p.setFont(font(11));
            p.setPen(kDim);
            p.drawText(r.adjusted(0, 20, 0, -2), Qt::AlignCenter, hint);
        };
        button(okRect_, "Confirm", "Enter", true);
        button(retryRect_, "Retry", "Backspace", false);
        button(cancelRect_, "Cancel", "Esc", false);
    }
    p.restore();
}
