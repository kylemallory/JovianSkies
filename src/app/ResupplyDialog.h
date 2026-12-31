#pragma once
// The resupply dialog (design note "The resupply dialog"): a builder for the resupply command, so a pilot can ask for, offer
// and answer without taking a hand off the mouse. "resupply" alone opens it to ask for what we're short of; an offer or ask
// from another pilot opens it to accept or refuse. It runs the same console commands a player could type (shown faintly in
// a corner). The flight keys keep flying the ship while it's open; it takes the pointer, Enter, Esc and the digits it's
// typing into. Backspace is the eject key's tap (GameWindow sends it here as cancel or refuse).

#include "core/FuelLink.h"

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include <array>
#include <functional>
#include <utility>
#include <vector>

class QPainter;

class ResupplyDialog {
public:
    enum class Mode { Off, Compose, Incoming };
    using Run = std::function<void(const QString& command)>;

    // Compose: ask (or offer) the partner. shortOf is what we can take (the request's starting amounts), holding what we have
    // (an offer's ceiling). pilot: the partner is another pilot (only a pilot can be offered to).
    void compose(const QString& partner, bool pilot, const sj::SupplyRequest& shortOf, const sj::SupplyRequest& holding, Run run);
    // Incoming: their offer (offer true) or ask, waiting for our answer until expiresAt (world time, s).
    void incoming(const QString& partner, bool offer, const sj::SupplyRequest& items, double expiresAt, Run run);
    void close() { mode_ = Mode::Off; editing_ = -1; }
    bool active() const { return mode_ != Mode::Off; }
    Mode mode() const { return mode_; }
    bool editing() const { return editing_ >= 0; }

    // Input. keyPress returns true when it used the key (Enter, keypad Enter, Esc, Tab, and while typing an amount: digits,
    // a point and Backspace); anything else goes on to the binds, so the ship still flies.
    bool keyPress(const QString& key);
    void backspaceTap();                                    // the eject key tapped: cancel, or refuse what's waiting
    bool mousePress(const QPointF& uiPos, const QString& button);   // true when it was on the dialog
    bool wheel(const QPointF& uiPos, double notches);       // true when it was over a row
    void mouseMove(const QPointF& uiPos) { hover_ = uiPos; }

    // coupled: a Release button (lets go of the partner; Cancel never does). now: world time, for the countdown.
    void draw(QPainter& p, const QSizeF& size, double now, bool coupled);

    // For the bus (tests and agents): whether it offers, the amounts, what Enter would run, and where each button was drawn
    bool offering() const { return offer_; }
    double amount(int row) const { return rows_[size_t(row)].value; }
    QString enterCommand() const { return mode_ == Mode::Incoming ? QString("resupply ack") : command(); }
    std::vector<std::pair<QString, QRectF>> hitAreas() const;

    struct Row { const char* name; const char* unit; double value = 0, max = 0, step = 1; int decimals = 0; };

private:
    void submit();
    void finish(const QString& command);
    void startTyping(int row);
    void commitTyping();
    void step(int row, double notches);
    QString command() const;   // what Submit would run
    double ceiling(int row) const;

    Mode mode_ = Mode::Off;
    bool offer_ = false;            // compose: offering (give) rather than asking (request); incoming: theirs is an offer
    bool pilot_ = false;
    QString partner_;
    double expires_ = 0;
    std::array<Row, sj::kItemCount> rows_{};
    sj::SupplyRequest shortOf_, holding_;
    int editing_ = -1;
    QString typed_;
    Run run_;
    QPointF hover_;
    // Hit areas, set as it draws (UI pixels)
    QRectF box_, kindRect_, submitRect_, cancelRect_, releaseRect_;
    std::array<QRectF, sj::kItemCount> minusRect_{}, plusRect_{}, valueRect_{}, maxRect_{}, rowRect_{};
};
