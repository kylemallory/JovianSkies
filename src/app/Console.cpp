#include "app/Console.h"

#include <QFont>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

Console::Console(sj::cmd::System& s) : s_(s) {
    lines_ << "Jovian Skies console. Type 'help', or 'list' to see everything. Tab completes; ` closes.";
}

void Console::print(const QString& text) {
    for (const QString& l : text.split('\n')) lines_ << l;
    if (lines_.size() > 2000) lines_ = lines_.mid(lines_.size() - 1500);
}

void Console::submit() {
    const QString line = input_.trimmed();
    input_.clear();
    cursor_ = 0;
    historyPos_ = -1;
    scroll_ = 0;
    if (line.isEmpty()) return;
    if (history_.isEmpty() || history_.last() != line) history_ << line;
    lines_ << "> " + line;
    qInfo("console> %s", qPrintable(line));
    print(s_.execute(line));
}

void Console::completeInput() {
    const QString head = input_.left(cursor_);
    const QStringList c = s_.complete(head);
    if (c.isEmpty()) return;
    // Replace the last word of the head with the completion (or the common prefix of several).
    int start = head.size();
    while (start > 0 && head[start - 1] != ' ' && head[start - 1] != ';') --start;
    const QString word = c.size() == 1 ? c[0] + " " : sj::cmd::System::commonPrefix(c);
    if (c.size() > 1) {
        QStringList shown = c.mid(0, 40);
        lines_ << shown.join("   ") + (c.size() > 40 ? QString("   (+%1 more)").arg(c.size() - 40) : QString());
    }
    if (word.size() >= cursor_ - start) {
        input_ = head.left(start) + word + input_.mid(cursor_);
        cursor_ = start + int(word.size());
    }
}

void Console::key(QKeyEvent* e) {
    const int k = e->key();
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    switch (k) {
    case Qt::Key_Escape: open_ = false; return;
    case Qt::Key_Return: case Qt::Key_Enter: submit(); return;
    case Qt::Key_Tab: completeInput(); return;
    case Qt::Key_Backspace: if (cursor_ > 0) { input_.remove(cursor_ - 1, 1); --cursor_; } return;
    case Qt::Key_Delete: if (cursor_ < input_.size()) input_.remove(cursor_, 1); return;
    case Qt::Key_Left: cursor_ = std::max(0, cursor_ - 1); return;
    case Qt::Key_Right: cursor_ = std::min(int(input_.size()), cursor_ + 1); return;
    case Qt::Key_Home: cursor_ = 0; return;
    case Qt::Key_End: cursor_ = int(input_.size()); return;
    case Qt::Key_PageUp: scroll_ += 10; return;
    case Qt::Key_PageDown: scroll_ = std::max(0, scroll_ - 10); return;
    case Qt::Key_Up:
        if (history_.isEmpty()) return;
        if (historyPos_ < 0) { draft_ = input_; historyPos_ = int(history_.size()); }
        historyPos_ = std::max(0, historyPos_ - 1);
        input_ = history_[historyPos_];
        cursor_ = int(input_.size());
        return;
    case Qt::Key_Down:
        if (historyPos_ < 0) return;
        if (++historyPos_ >= int(history_.size())) { historyPos_ = -1; input_ = draft_; }
        else input_ = history_[historyPos_];
        cursor_ = int(input_.size());
        return;
    default: break;
    }
    if (ctrl && k == Qt::Key_L) { lines_.clear(); return; }
    if (ctrl && k == Qt::Key_U) { input_.remove(0, cursor_); cursor_ = 0; return; }
    const QString t = e->text();
    if (!t.isEmpty() && t[0].isPrint() && !ctrl) {
        input_.insert(cursor_, t);
        cursor_ += int(t.size());
    }
}

void Console::draw(QPainter& p, const QSize& size, double now) {
    if (!open_) return;
    p.save();
    const int H = std::max(200, int(size.height() * 0.45));
    p.fillRect(QRect(0, 0, size.width(), H), QColor(4, 7, 10, 228));
    p.setPen(QColor(233, 168, 76, 160));
    p.drawLine(0, H, size.width(), H);
    QFont f;
    f.setFamilies({"DejaVu Sans Mono", "Menlo", "Consolas", "monospace"});   // Linux, macOS (DejaVu-derived), Windows
    f.setStyleHint(QFont::Monospace);
    f.setPixelSize(14);
    p.setFont(f);
    const QFontMetrics fm(f);
    const int lh = fm.height(), x = 12;
    // Input line
    const int iy = H - 10;
    p.setPen(QColor(233, 168, 76));
    p.drawText(x, iy, "> ");
    const int ix = x + fm.horizontalAdvance("> ");
    p.setPen(QColor(230, 236, 240));
    p.drawText(ix, iy, input_);
    if (std::fmod(now, 1.0) < 0.6) {   // caret
        const int cx = ix + fm.horizontalAdvance(input_.left(cursor_));
        p.fillRect(cx, iy - fm.ascent(), 2, fm.ascent() + 2, QColor(233, 168, 76));
    }
    // Scrollback, newest at the bottom; long lines wrap
    const int maxW = size.width() - 2 * x;
    const int last = std::max(0, int(lines_.size()) - 1 - scroll_);
    int y = iy - lh - 6;
    for (int i = last; i >= 0 && y > 0; --i) {
        const QString& l = lines_[i];
        QStringList parts;
        QString rest = l;
        while (!rest.isEmpty()) {
            int n = int(rest.size());
            while (n > 1 && fm.horizontalAdvance(rest.left(n)) > maxW) n = n * 9 / 10;
            parts << rest.left(n);
            rest = rest.mid(n);
        }
        if (parts.isEmpty()) parts << QString();
        p.setPen(l.startsWith("> ") ? QColor(233, 168, 76) : l.startsWith("error") ? QColor(255, 120, 100) : QColor(180, 192, 200));
        for (int k = int(parts.size()) - 1; k >= 0 && y > 0; --k, y -= lh) p.drawText(x, y, parts[k]);
    }
    if (scroll_ > 0) {
        p.setPen(QColor(130, 142, 152));
        p.drawText(size.width() - 200, 18, QString("scrolled back %1 (PgDn)").arg(scroll_));
    }
    p.restore();
}
