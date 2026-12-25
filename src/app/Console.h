#pragma once
// Drop-down console (backquote): type commands, see their output. History (Up/Down), Tab completion,
// PgUp/PgDn scrollback, Ctrl+L clears. The game keeps running underneath.

#include "cmd/Commands.h"

#include <QSize>
#include <QString>
#include <QStringList>

class QKeyEvent;
class QPainter;

class Console {
public:
    explicit Console(sj::cmd::System& s);
    bool isOpen() const { return open_; }
    void setOpen(bool on) { open_ = on; scroll_ = 0; }
    void toggle() { setOpen(!open_); }
    void print(const QString& text);                // adds lines to the scrollback
    void key(QKeyEvent* e);                         // only while open
    void wheel(double steps) { scroll_ = std::max(0, scroll_ + int(steps * 3)); }
    void draw(QPainter& p, const QSize& size, double now);
    const QStringList& history() const { return history_; }

private:
    void submit();
    void completeInput();

    sj::cmd::System& s_;
    bool open_ = false;
    QStringList lines_, history_;
    QString input_, draft_;
    int cursor_ = 0, historyPos_ = -1, scroll_ = 0;
};
