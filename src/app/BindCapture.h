#pragma once
// Interactive binding: a prompt over the game that waits for the next key, mouse button, wheel notch or combination,
// shows what it caught (and what that key does now), and asks to confirm, retry or cancel. Started from the Keys tab or
// by "bind <command>" in the console. The window routes all input here while it's active.

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include <functional>

class QPainter;

class BindCapture {
public:
    using Confirm = std::function<void(const QString& key)>;
    using Describe = std::function<QString(const QString& key)>;   // notes on a caught key: what it does now (lines)

    void start(const QString& what, Confirm onConfirm, Describe describe);
    bool active() const { return state_ != State::Off; }
    bool caught() const { return state_ == State::Caught; }   // showing the key: the pointer is wanted for the buttons
    void cancel() { state_ = State::Off; }

    // Input (key names and mods as sj::cmd's: keyName(), Mod bits). Everything is consumed while active.
    void keyPress(const QString& key, int mods);   // key empty: one we have no name for
    void keyRelease(const QString& key);
    void mousePress(const QPointF& uiPos, const QString& button, int mods);
    void wheel(double dx, double dy, int mods);   // notches (120ths of Qt's angle delta)

    void draw(QPainter& p, const QSizeF& size);

private:
    enum class State { Off, Waiting, Caught } state_ = State::Off;
    void caughtKey(const QString& key);
    void finish(bool confirm);

    QString what_, key_, notes_, refused_;
    QString loneMod_;          // a modifier pressed on its own: it's the key if released before anything else
    double wheelX_ = 0, wheelY_ = 0;
    Confirm confirm_;
    Describe describe_;
    QRectF okRect_, retryRect_, cancelRect_;
};
