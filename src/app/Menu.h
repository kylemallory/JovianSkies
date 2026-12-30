#pragma once
// In-game menu: pages of items drawn with QPainter over the game, driven by mouse or keyboard.
// Items read and write their values through callbacks, so they always show live state.

#include "cmd/Commands.h"

#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

class QPainter;

class Menu {
public:
    struct Item {
        enum Kind { Button, Toggle, Choice, Slider, Info, KeyBind } kind = Button;
        QString label, hint;
        std::function<bool()> enabled;                                   // optional; default enabled
        std::function<void()> activate;                                  // Button
        std::function<bool()> getBool; std::function<void(bool)> setBool;  // Toggle
        std::function<QStringList()> options;                            // Choice
        std::function<int()> getIndex; std::function<void(int)> setIndex;
        double min = 0, max = 1, step = 0.05;                            // Slider
        std::function<double()> getValue; std::function<void(double)> setValue;
        std::function<QString(double)> format;
        std::function<QString()> text;                                   // Info (live text; label used if empty); KeyBind: the keys
        std::function<void(const QString& key)> setKey;                  // KeyBind: a key name ("W", "F6", "MOUSE2", "CTRL+T")
        QString bindCommand;                                             // KeyBind: the command it binds (for the capture's notes)

        static Item button(const QString& label, std::function<void()> f, const QString& hint = {});
        static Item toggle(const QString& label, std::function<bool()> get, std::function<void(bool)> set, const QString& hint = {});
        static Item choice(const QString& label, std::function<QStringList()> opts, std::function<int()> get, std::function<void(int)> set,
                           const QString& hint = {});
        static Item slider(const QString& label, double min, double max, double step, std::function<double()> get,
                           std::function<void(double)> set, std::function<QString(double)> fmt, const QString& hint = {});
        static Item info(const QString& label, std::function<QString()> text = {});
        // A row that shows an action's keys; Enter or a click waits for the next key or mouse button.
        static Item keyBind(const QString& label, std::function<QString()> keys, std::function<void(const QString&)> set,
                            const QString& hint = {});
        // A row for a console variable: its type picks the control (bool: toggle, choice: options, number:
        // slider with its limits and step), and every change is issued as a "set" command. Messages from
        // the command (errors, "takes effect next start") go to report.
        static Item var(sj::cmd::System& s, const QString& name, const QString& label, const QString& hint = {},
                        std::function<void(const QString&)> report = {});
    };
    struct Page {
        QString title;
        QStringList tabs;                        // empty: a single list
        std::vector<std::vector<Item>> lists;    // one per tab (or one)
        int width = 720;
    };
    using Builder = std::function<Page(const QString& id)>;

    void setBuilder(Builder b) { builder_ = std::move(b); }
    // KeyBind rows hand their capture to this (the window's press-to-bind prompt); unset, the row waits for one key itself
    std::function<void(const Item& row)> onCaptureKey;
    bool isOpen() const { return !stack_.empty(); }
    QString page() const { return stack_.empty() ? QString() : stack_.back(); }
    void open(const QString& id);    // push a page
    void back();                     // pop; closes after the last page
    void close();
    void rebuild();                  // after something changes which items exist
    void setTab(int t);
    // Overlay mode (shared games): a panel docked at the right, no dimming, and only navigation keys are
    // taken, so the rest still fly the ship. key() returns false for keys the menu leaves alone.
    void setOverlay(bool on) { overlay_ = on; }
    bool overlay() const { return overlay_; }

    void draw(QPainter& p, const QSize& size);
    bool key(int key, bool shift);   // true if consumed
    void mouseMove(const QPointF& pos);
    void mousePress(const QPointF& pos, int button = 1);   // Qt::MouseButton
    void mouseRelease();
    void wheel(double steps);

private:
    std::vector<Item>& items();
    bool usable(const Item& it) const;
    void moveFocus(int dir);
    void change(Item& it, int dir);
    void sliderAt(Item& it, double x);

    Builder builder_;
    std::vector<QString> stack_;
    Page page_;
    int tab_ = 0, focus_ = -1, hover_ = -1, drag_ = -1;
    bool overlay_ = false;
    int capture_ = -1;     // KeyBind row waiting for a key
    double scroll_ = 0;    // list scroll, pixels
    QRectF listArea_;
    // Hit areas from the last draw
    std::vector<QRectF> rows_, controls_, tabRects_;
    QRectF panel_;
};
