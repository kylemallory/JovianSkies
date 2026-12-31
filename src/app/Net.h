#pragma once
// LAN multiplayer session (UDP).
//
// Every game starts as a host and announces itself by UDP broadcast every 5 s. Joining another
// host makes you its guest. On startup a game automatically joins a host that started earlier
// ("first to host stays host"); otherwise games stay hosts until someone joins someone.
//
// Host: referees (health, kills, respawns) and flies the AI drones, relays everyone via 30 Hz snapshots.
// Guest: simulates its own ship, sends its state at 30 Hz, and sends damage reports
// (both hits it inflicts and hits it takes; each report is sent three times for redundancy).
// Remote ships are drawn 100 ms in the past, interpolated between received states.
//
// Transport is UDP for now; the message layer is independent of it so a TCP (or relayed)
// transport can be added for play across routers and VPNs.

#include "core/Conformance.h"
#include "core/World.h"

#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QUdpSocket>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

class NetSession : public QObject {
    Q_OBJECT
public:
    enum class Role { Host, Joining, Guest };
    struct Found {
        quint64 instance = 0;
        QString name;
        QHostAddress addr;
        quint16 port = 0;
        int players = 0;
        qint64 started = 0;
        double lastSeen = 0;
        QString build;
    };
    struct Notice { QString text; int voice = -1; };   // voice: VoiceLine as int, or -1

    static constexpr int kMaxPlayers = 64;   // 4 factions x 4 squadrons x 4 fighters

    NetSession(sj::World& world, const QString& name, bool autoJoin, QObject* parent = nullptr);
    ~NetSession() override;   // tells the other side we are leaving
    quint16 firstPort = 0;       // the UDP port to try first (0: 47801); set before start()
    bool announceOnLan = true;   // advertise the game on the LAN (off: join only by address, e.g. a test server)
    void start();
    void update(double now, double convergeRange);
    void join(const QHostAddress& addr, quint16 port);
    void leave();

    Role role() const { return role_; }
    QString hostName() const { return hostName_; }
    int guestCount() const { return int(guests_.size()); }
    quint16 port() const { return port_; }
    bool online() const { return port_ != 0; }
    std::vector<Found> found() const;
    std::vector<Notice> takeNotices() { std::vector<Notice> n; n.swap(notices_); return n; }

    // Host: conformance (roadmap item 1, phase 5). Every guest's flight is checked against their hull; a violation is shown
    // to everyone, and kStrikes of them within kStrikeWindow seconds lead to the policy's response.
    enum class Policy { Notify, Remove, Ban };
    static constexpr int kStrikes = 3;
    static constexpr double kStrikeWindow = 60.0;
    void setPolicy(Policy p) { policy_ = p; }
    // Host: disconnect a pilot (by name or id), optionally banning their name and address for this session.
    // Returns an error message, or empty.
    QString removePilot(const QString& who, const QString& reason, bool ban);
    // Host: move a pilot (or ourselves) to `where`: "near <pilot> [m]" (beside them on a parallel track, default 75 m),
    // "orbit <km>" (a circular orbit at that altitude over the same ground), or "at <x> <y> <z>" (km from Io's centre,
    // circular orbit). Returns an error, or empty.
    QString teleport(const QString& who, const QStringList& where);
    std::function<void()> onTeleported;   // our ship was moved (the app turns the autopilot off)
    QString unban(const QString& who);   // a name or address from bans()
    QStringList bans() const;
    QStringList pilots() const;          // host: "id name address", one per guest
    QStringList interpStats() const;   // each remote pilot's delay and lateness, for net.lag
    // Guest: seconds of game time to simulate beyond (or short of) the frame's own, to keep to the host's clock
    double takeClockDebt() { const double d = clockDebt_; clockDebt_ = 0; return d; }

    // Community ships (phase 5c). Packages travel over TCP, on the same port number as the game's UDP; the host is the
    // trust root, so guests take packages only from it. The app does the packing, checking and approving:
    std::function<QByteArray(const QString& id, quint64 fp)> packageOf;            // guest: one of our hulls as a package
    std::function<bool(const QString& id, quint64 fp)> wantPackage;                // host: ask a guest for a hull we lack?
    std::function<QString(const QByteArray& pkg, const QString& from)> offered;    // host: a guest sent one; returns its status
    std::function<QByteArray(const QString& id, quint64 fp)> servePackage;         // host: an approved (or our own) hull
    std::function<const sj::ShipSpec*(const QString& id, quint64 fp)> fromCache;   // guest: a hull fetched before
    std::function<const sj::ShipSpec*(const QByteArray& pkg, QString& why)> install;   // guest: a package from the host
    void hullApproved(const QString& id, quint64 fp);   // host: tell guests (the one who brought it flies it next life)
    void broadcastNotice(const QString& text, int voice = -1);   // host: to everyone (and us)

private slots:
    void onGameReadyRead();
    void onDiscoveryReadyRead();

private:
    struct Sample { double t; sj::Vec3 pos, vel; sj::Quat q, qPod; };
    // A remote ship's samples, and how far behind the clock to draw it. The delay must cover how late samples arrive
    // (our clock minus their stamp: latency plus any clock offset) and the gap to the next one, so there are always
    // two to interpolate between. Estimated as TCP estimates its retransmit timer: a running mean plus 4 running
    // mean deviations, plus the mean gap.
    struct Interp {
        std::deque<Sample> s;
        double lateMean = 0, lateDev = 0, gapMean = 1.0 / 30;
        bool primed = false;
        double delay = 0.12;          // applied, s: eases toward target()
        double target() const;
        void record(const Sample& smp, double now);   // now: our game clock when it arrived
    };
    struct Guest {
        int id = 0;
        QString name;
        QHostAddress addr;
        quint16 port = 0;
        quint64 instance = 0;
        double lastHeard = 0;
        double lastRefused = -1e9;   // when we last told them their ship was refused
        std::shared_ptr<sj::Conformance> cf;   // their flight, checked against their hull
        std::deque<double> strikes;            // when they failed a check (host clock)
        double fuelUntil = 0;                  // on a fuel line until (host clock): snapshots go at 60 a second
        bool fuelLinked = false;
        int fuelSup = -1;                      // their link's supplier, and what they'd reported taken over it
        double fuelWater = 0;
        int fuelRounds = 0;
        double fuelO2 = 0;
    };
    // Ship-to-ship exchange: offers, asks and answers go three times (UDP may drop one; repeats are ignored by origin and
    // number); the host relays them. What a pilot took from another goes to the giver as running totals, so a lost packet
    // loses nothing.
    struct OutDeal { sj::World::DealMsg m; quint32 seq; int sendsLeft; };
    std::vector<OutDeal> outDeals_;
    quint32 dealSeq_ = 0;
    std::set<std::pair<int, quint32>> dealsSeen_;
    struct DebitBook { double water = 0, o2 = 0; int rounds = 0; sj::Vec3 force; double changed = -1e9; };
    std::map<std::pair<int, int>, DebitBook> debitBooks_;   // host: (giver, taker) totals taken
    std::map<int, DebitBook> debitsSeen_;                   // a giver: totals already taken off, by taker
    void flushExchange(double now);
    struct Ban { QString name; QHostAddress addr; };
    struct OutReport { sj::HitReport h; quint32 seq; int sendsLeft; };
    struct OutShot { sj::ShotEvent e; int sendsLeft; };

    void handle(const QByteArray& d, const QHostAddress& from, quint16 fromPort, double now);
    void send(const QByteArray& d, const QHostAddress& to, quint16 port);
    void announce();
    void becomeHost(const QString& why, int voice);
    void sendSnapshot();
    void sendShipState();
    void sendShots();
    void flag(int guestId, const std::vector<sj::Violation>& bad, double now);
    void sendHullRefused(const QString& id, quint64 fp, const QString& why, const QHostAddress& to, quint16 port);
    void onTcpConnection();
    // Guest: one request to the host over TCP (op 1 upload, 2 fetch); done(ok, message, package)
    void tcpRequest(quint8 op, const QString& id, quint64 fp, const QByteArray& pkg, std::function<void(bool, QString, QByteArray)> done);
    bool fetchHull(const QString& id, quint64 fp);
    struct PilotState { int id = -1; QString name; sj::Vec3 pos, vel; sj::Quat qPod; };   // pos: pod centre, world
    bool findPilot(const QString& who, PilotState& out) const;   // host: a guest, or ourselves (our name, "me" or 0)
    void moveSelf(const sj::Vec3& origin, const sj::Vec3& vel, const sj::Quat* att = nullptr);   // true while it's on its way (or arrived)
    void dropGuest(int guestId);
    void applyInterpolation(double now);
    static bool sample(const Interp& in, double t, Sample& out);
    QByteArray header(quint8 type) const;

    sj::World& w_;
    QString name_;
    bool autoJoin_;
    QUdpSocket game_, disco_;
    QTcpServer tcp_;
    quint16 port_ = 0;
    quint64 instance_ = 0;
    qint64 started_ = 0;
    double now_ = 0, startT_ = -1, lastAnnounce_ = -100, lastSend_ = 0;
    double convergeRange_ = 1500;
    Role role_ = Role::Host;

    // Host side
    std::map<int, Guest> guests_;
    int nextGuestId_ = 1;
    std::map<int, std::deque<quint32>> seenReports_;
    quint32 snapSeq_ = 0;
    Policy policy_ = Policy::Notify;
    std::vector<Ban> bans_;
    quint32 noticeSeq_ = 0;

    // Guest side
    QHostAddress hostAddr_;
    quint16 hostPort_ = 0;
    QString hostName_;
    double lastHostHeard_ = 0, joinSentAt_ = 0;
    int joinTries_ = 0;
    bool needSpawn_ = false;
    unsigned lastEventId_ = 0;
    quint32 stateSeq_ = 0, reportSeq_ = 0;
    std::vector<OutReport> outReports_;
    std::vector<OutShot> myShots_;   // guest: our shots, each sent in two state packets
    std::vector<OutShot> relay_;     // host: everyone's shots, each relayed twice
    std::set<quint64> removedFrom_;  // guest: hosts that removed us (never auto-joined again this session)
    std::set<QString> uploaded_, fetching_, fetchFailed_;   // guest: hulls ("id/fp") sent to or asked of this host
    const sj::ShipSpec* wantedHull_ = nullptr;
    double clockDebt_ = 0;   // guest: see takeClockDebt
    double lastInterp_ = 0;  // applyInterpolation's last call (now)   // guest: the hull the host refused, to fly once it's approved
    std::deque<quint32> seenNotices_;

    // Both
    std::map<int, Interp> interp_;   // remote ships (including drones, for guests)
    std::map<int, double> remoteSeen_;   // guest: last time each remote appeared in a snapshot chunk
    std::map<quint64, Found> found_;
    std::vector<Notice> notices_;
};
