#include "app/Net.h"

#include "app/Audio.h"
#include "core/Constants.h"

#include <QDataStream>
#include <QDateTime>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTimer>

using namespace sj;

// Wire format (QDataStream, single-precision floats):
//   header      : quint32 magic, quint8 type, quint64 sender instance
//   absolute pos: 3 x qint64 millimetres (Io-centred positions reach ~2e9 mm)
//   relative pos: 3 x float metres from a per-packet origin (sub-mm at combat ranges)
//   velocity    : 3 x float m/s;  attitude: 4 x float quaternion
//   world time  : qint64 microseconds
// Snapshots are split into chunks of up to kPlayersPerChunk pilots (~1 KB each) so 64 players
// fit in ordinary datagrams. Names ride along once a second (and on first sight).

namespace {

constexpr quint32 kMagic = 0x534A3136;   // "SJ16": a resupply boom's carriage; SJ15 resupply items as a list (Supply.h); SJ14 teleports carry their time; SJ13 ship-to-ship exchange; SJ12 resupply booms (each pilot's boom pose); SJ11 refuelling; SJ10 community ships
constexpr quint16 kDiscoveryPort = 47800;
constexpr quint16 kGamePortBase = 47801;
// Remote ships are interpolated a measured delay (Interp::target) behind the shared (host-synchronised) game clock, using the
// sender's own timestamps, so uneven packet arrival does not show up as jitter; then carried forward by their
// velocity to the present. Without that a ship in orbit (~1.7 km/s) was drawn ~200 m behind where it is.
constexpr double kAnnounceInterval = 5.0, kSendInterval = 1.0 / 30, kTimeout = 5.0;
constexpr double kInterpMin = 0.03, kInterpMax = 0.4;   // s: the bounds of a remote ship's interpolation delay
constexpr double kInterpEase = 0.05;                     // the delay changes by at most 5% of real time (no visible jumps)
#ifndef SJ_BUILD_ID
#define SJ_BUILD_ID "dev"
#endif
const QString kBuild = QStringLiteral(SJ_BUILD_ID);
constexpr double kAutoJoinWindow = 4.0, kRemoteExpiry = 1.5;
constexpr int kPlayersPerChunk = 8;

enum Msg : quint8 { Announce = 1, JoinReq = 2, JoinAck = 3, JoinDeny = 4, ShipState = 5, Snapshot = 6, Report = 7, Leave = 8, Shots = 9, HullRefused = 10,
                   HostNotice = 11, Removed = 12, HullApproved = 13, Teleport = 14,
                   Deal = 15, Debit = 16 };   // exchange: an offer, ask or answer (relayed by the host); what a giver must take off
constexpr quint32 kTcpMagic = 0x534A5058;   // "SJPX": one package request per TCP connection
constexpr qint64 kTcpMax = 40 << 20;        // bytes a request or reply may hold
enum TcpOp : quint8 { Upload = 1, Fetch = 2 };
constexpr int kShotsPerPacket = 16;

void writeAbs(QDataStream& s, const Vec3& v) { s << qint64(std::llround(v.x * 1000)) << qint64(std::llround(v.y * 1000)) << qint64(std::llround(v.z * 1000)); }
Vec3 readAbs(QDataStream& s) { qint64 x, y, z; s >> x >> y >> z; return {x / 1000.0, y / 1000.0, z / 1000.0}; }
void writeVec(QDataStream& s, const Vec3& v) { s << float(v.x) << float(v.y) << float(v.z); }
Vec3 readVec(QDataStream& s) { float x, y, z; s >> x >> y >> z; return {x, y, z}; }
void writeQuat(QDataStream& s, const Quat& q) { s << float(q.w) << float(q.x) << float(q.y) << float(q.z); }
Quat readQuat(QDataStream& s) { float w, x, y, z; s >> w >> x >> y >> z; return Quat{w, x, y, z}.normalized(); }
// A hull on the wire: its id and spec fingerprint. Players and the host must agree on both (design note "Every player
// and the host agree on ship specs"); an unknown or different hull is refused.
void writeHull(QDataStream& s, const ShipSpec& sp) { s << QString::fromStdString(sp.id) << quint64(sp.fingerprint); }
struct HullId { QString id; quint64 fp = 0; };
HullId readHull(QDataStream& s) { HullId h; s >> h.id >> h.fp; return h; }
// Our copy of that hull, or null with the reason, worded for the player who reads it: the host checking a guest's ship
// (atHost), or a player checking a ship the host accepted.
const ShipSpec* agreedHull(const HullId& h, QString& why, bool atHost) {
    if (const ShipSpec* both = findShipSpec(h.id.toStdString(), h.fp)) return both;   // ours, or a community hull we hold
    const ShipSpec* sp = findShipSpec(h.id.toStdString());
    if (!sp) { why = QString(atHost ? "the host doesn't have the ship \"%1\"" : "you don't have the ship \"%1\"").arg(h.id); return nullptr; }
    if (sp->fingerprint != h.fp) {
        why = QString(atHost ? "the ship \"%1\" differs from the host's copy (modified ship files?)" : "the ship \"%1\" differs from your copy (modified ship files?)").arg(h.id);
        return nullptr;
    }
    return sp;
}

// Amounts of each resupply item: a count, then each (a game with more items than ours ignores the rest; fewer: zero).
// negOk: -1 ("all of it") is allowed (requests and offers); otherwise amounts are at least zero.
void writeItems(QDataStream& s, const sj::Items& it) { s << quint8(sj::kItemCount); for (int i = 0; i < sj::kItemCount; ++i) s << it[i]; }
sj::Items readItems(QDataStream& s, bool negOk = false) {
    sj::Items it;
    quint8 n = 0;
    s >> n;
    for (int i = 0; i < n; ++i) {
        double v = 0;
        s >> v;
        if (!std::isfinite(v)) v = 0;
        if (i < sj::kItemCount) it[i] = negOk ? std::max(-1.0, v) : std::max(0.0, v);
    }
    return it;
}

void writeTime(QDataStream& s, double t) { s << qint64(std::llround(t * 1e6)); }
double readTime(QDataStream& s) { qint64 us; s >> us; return us / 1e6; }
void writeVis(QDataStream& s, const ShipVisual& v) {
    s << quint8((v.burning ? 1 : 0) | (v.firing ? 2 : 0) | (v.coilAligning ? 4 : 0) | (v.boomOn ? 8 : 0) | (v.wantsResupply ? 16 : 0))
      << v.throttle << v.radExt << v.exhaustVel << v.convergeRange << v.boom;
    for (unsigned char c : v.rcs) s << quint8(c);
    if (v.boomOn) {   // the resupply boom's pose, its phase and partner, and what its pilot has agreed to give (exchange)
        for (float c : v.boomCh) s << c;
        s << v.boomCarriage;
        s << quint8(v.boomPhase) << qint32(v.boomPartner) << qint32(v.giveTo);
        writeItems(s, v.give);
    }
}
ShipVisual readVis(QDataStream& s) {
    ShipVisual v;
    quint8 f;
    s >> f >> v.throttle >> v.radExt >> v.exhaustVel >> v.convergeRange >> v.boom;
    v.burning = f & 1; v.firing = f & 2; v.coilAligning = f & 4; v.boomOn = f & 8; v.wantsResupply = f & 16;
    for (unsigned char& c : v.rcs) { quint8 b; s >> b; c = b; }
    if (v.boomOn) {
        for (float& c : v.boomCh) { s >> c; if (!std::isfinite(c)) c = 0; }
        s >> v.boomCarriage;
        v.boomCarriage = std::isfinite(v.boomCarriage) ? std::clamp(v.boomCarriage, 0.0f, 1.0f) : 1.0f;
        quint8 ph; qint32 partner, to;
        s >> ph >> partner >> to;
        v.give = readItems(s);
        v.boomPhase = std::min<quint8>(ph, 3); v.boomPartner = partner; v.giveTo = to;
    }
    return v;
}
void writeShot(QDataStream& s, const ShotEvent& e) {
    s << qint32(e.owner) << quint32(e.seq) << quint8(e.kind);
    writeTime(s, e.time);
    writeAbs(s, e.origin);
    writeVec(s, e.vel);
    writeVec(s, e.originVel);
}
ShotEvent readShot(QDataStream& s) {
    ShotEvent e;
    qint32 owner; quint32 seq; quint8 kind;
    s >> owner >> seq >> kind;
    e.owner = owner; e.seq = seq; e.kind = Weapon(kind);
    e.time = readTime(s);
    e.origin = readAbs(s);
    e.vel = readVec(s);
    e.originVel = readVec(s);
    return e;
}
void prepare(QDataStream& s) {
    s.setVersion(QDataStream::Qt_6_5);
    s.setFloatingPointPrecision(QDataStream::SinglePrecision);
}

} // namespace

NetSession::NetSession(World& world, const QString& name, bool autoJoin, QObject* parent)
    : QObject(parent), w_(world), name_(name), autoJoin_(autoJoin) {
    instance_ = QRandomGenerator::system()->generate64();
    started_ = QDateTime::currentMSecsSinceEpoch();
    connect(&game_, &QUdpSocket::readyRead, this, &NetSession::onGameReadyRead);
    connect(&disco_, &QUdpSocket::readyRead, this, &NetSession::onDiscoveryReadyRead);
}

NetSession::~NetSession() {
    if (!online()) return;
    const QByteArray bye = header(Leave);
    if (role_ == Role::Guest || role_ == Role::Joining) send(bye, hostAddr_, hostPort_);
    else for (const auto& [id, g] : guests_) send(bye, g.addr, g.port);
    game_.flush();
}

void NetSession::start() {
    const quint16 base = firstPort ? firstPort : kGamePortBase;
    for (quint16 p = base; p < base + 20; ++p)
        if (game_.bind(QHostAddress::AnyIPv4, p)) { port_ = p; break; }
    disco_.bind(QHostAddress::AnyIPv4, kDiscoveryPort, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint);
    if (!port_) { notices_.push_back({"Network unavailable: no free UDP port", -1}); return; }
    qInfo("net: pilot \"%s\" hosting on UDP port %d (build %s)", qPrintable(name_), port_, qPrintable(kBuild));
    // Ship packages (community ships) come over TCP on the same port number
    if (tcp_.listen(QHostAddress::AnyIPv4, port_)) connect(&tcp_, &QTcpServer::newConnection, this, &NetSession::onTcpConnection);
    else qWarning("net: no TCP port %d for ship packages: %s", port_, qPrintable(tcp_.errorString()));
}

QByteArray NetSession::header(quint8 type) const {
    QByteArray d;
    QDataStream s(&d, QIODevice::WriteOnly);
    prepare(s);
    s << kMagic << type << instance_;
    return d;
}

void NetSession::send(const QByteArray& d, const QHostAddress& to, quint16 port) { game_.writeDatagram(d, to, port); }

std::vector<NetSession::Found> NetSession::found() const {
    std::vector<Found> v;
    for (const auto& [id, f] : found_) if (now_ - f.lastSeen < 12.0) v.push_back(f);
    return v;
}

void NetSession::announce() {
    QByteArray d = header(Announce);
    QDataStream s(&d, QIODevice::Append);
    prepare(s);
    s << name_ << port_ << quint8(1 + guests_.size()) << started_ << true << kBuild;
    game_.writeDatagram(d, QHostAddress::Broadcast, kDiscoveryPort);
    game_.writeDatagram(d, QHostAddress::LocalHost, kDiscoveryPort);   // other games on this machine
    for (const QNetworkInterface& ni : QNetworkInterface::allInterfaces()) {
        if (!(ni.flags() & QNetworkInterface::IsUp) || !(ni.flags() & QNetworkInterface::CanBroadcast)) continue;
        for (const QNetworkAddressEntry& e : ni.addressEntries())
            if (!e.broadcast().isNull()) game_.writeDatagram(d, e.broadcast(), kDiscoveryPort);
    }
}

void NetSession::join(const QHostAddress& addr, quint16 port) {
    if (!online()) return;
    if (role_ == Role::Host && !guests_.empty()) {
        notices_.push_back({"You are hosting other pilots; you cannot join another game", -1});
        return;
    }
    role_ = Role::Joining;
    uploaded_.clear();
    fetching_.clear();
    fetchFailed_.clear();
    hostAddr_ = addr;
    hostPort_ = port;
    joinTries_ = 0;
    joinSentAt_ = -100;
    notices_.push_back({QString("Joining %1:%2 ...").arg(addr.toString()).arg(port), -1});
}

void NetSession::leave() {
    if (role_ == Role::Host) return;
    send(header(Leave), hostAddr_, hostPort_);
    becomeHost("Left the game; hosting your own", -1);
}

// --- Community ships (roadmap item 1, phase 5c) ------------------------------------------------------

void NetSession::sendHullRefused(const QString& id, quint64 fp, const QString& why, const QHostAddress& to, quint16 port) {
    QByteArray r = header(HullRefused);
    QDataStream o(&r, QIODevice::Append); prepare(o);
    o << id << why << fp << bool(wantPackage && wantPackage(id, fp));
    send(r, to, port);
}

void NetSession::hullApproved(const QString& id, quint64 fp) {
    QByteArray d = header(HullApproved);
    QDataStream o(&d, QIODevice::Append); prepare(o);
    o << id << fp;
    for (const auto& [gid, g] : guests_) for (int k = 0; k < 2; ++k) send(d, g.addr, g.port);
}

bool NetSession::fetchHull(const QString& id, quint64 fp) {
    const QString key = id + "/" + QString::number(fp, 16);
    if (role_ != Role::Guest || fetchFailed_.count(key)) return false;
    if (fetching_.count(key)) return true;
    fetching_.insert(key);
    if (fromCache && fromCache(id, fp)) { qInfo("net: ship %s from the cache", qPrintable(id)); return true; }
    if (!install) { fetchFailed_.insert(key); return false; }
    tcpRequest(Fetch, id, fp, {}, [this, id, key](bool ok, QString msg, QByteArray pkg) {
        QString why = msg;
        const ShipSpec* sp = ok ? install(pkg, why) : nullptr;
        if (sp) notices_.push_back({QString("Received the %1 from the host").arg(QString::fromStdString(sp->name)), -1});
        else { fetching_.erase(key); fetchFailed_.insert(key); notices_.push_back({QString("Couldn't get the ship \"%1\" from the host: %2").arg(id, why), -1}); }
        qInfo("net: fetch ship %s: %s", qPrintable(id), sp ? "installed" : qPrintable(why));
    });
    return true;
}

// Host: one request per connection. Upload: a guest's package (they must be in our game). Fetch: an approved one.
void NetSession::onTcpConnection() {
    while (QTcpSocket* sock = tcp_.nextPendingConnection()) {
        sock->setParent(this);
        QTimer::singleShot(30000, sock, [sock] { sock->abort(); sock->deleteLater(); });
        connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        connect(sock, &QTcpSocket::readyRead, this, [this, sock] {
            if (sock->bytesAvailable() > kTcpMax) { sock->abort(); return; }
            QDataStream in(sock);
            prepare(in);
            in.startTransaction();
            quint32 magic = 0; quint8 op = 0; quint64 inst = 0; QString id; quint64 fp = 0; QByteArray pkg;
            in >> magic >> op >> inst >> id >> fp;
            if (op == Upload) in >> pkg;
            if (!in.commitTransaction()) return;   // not all here yet
            QByteArray reply;
            QDataStream out(&reply, QIODevice::WriteOnly);
            prepare(out);
            QString guest;
            for (const auto& [gid, g] : guests_) if (g.instance == inst && g.addr == QHostAddress(sock->peerAddress().toIPv4Address())) guest = g.name;
            if (magic != kTcpMagic || role_ != Role::Host || guest.isEmpty()) {
                out << quint8(1) << QString("not a pilot in this game") << QByteArray();
            } else if (op == Upload) {
                const QString st = offered ? offered(pkg, guest) : QString("this host doesn't take community ships");
                out << quint8(0) << st << QByteArray();
            } else {
                const QByteArray p = servePackage ? servePackage(id, fp) : QByteArray();
                out << quint8(p.isEmpty() ? 1 : 0) << QString(p.isEmpty() ? "the host has no approved ship \"" + id + "\"" : "ok") << p;
                if (!p.isEmpty()) qInfo("net: sent ship %s to %s (%lld KB)", qPrintable(id), qPrintable(guest), qint64(p.size() / 1024));
            }
            sock->write(reply);
            sock->disconnectFromHost();
        });
    }
}

void NetSession::tcpRequest(quint8 op, const QString& id, quint64 fp, const QByteArray& pkg, std::function<void(bool, QString, QByteArray)> done) {
    auto* sock = new QTcpSocket(this);
    auto finished = std::make_shared<bool>(false);
    auto finish = [sock, finished, done](bool ok, const QString& msg, const QByteArray& p) {
        if (*finished) return;
        *finished = true;
        done(ok, msg, p);
        sock->abort();
        sock->deleteLater();
    };
    connect(sock, &QTcpSocket::connected, this, [this, sock, op, id, fp, pkg] {
        QByteArray req;
        QDataStream o(&req, QIODevice::WriteOnly);
        prepare(o);
        o << kTcpMagic << op << instance_ << id << fp;
        if (op == Upload) o << pkg;
        sock->write(req);
    });
    connect(sock, &QTcpSocket::readyRead, this, [this, sock, finish] {
        if (sock->bytesAvailable() > kTcpMax) { finish(false, "reply too big", {}); return; }
        QDataStream in(sock);
        prepare(in);
        in.startTransaction();
        quint8 status = 1; QString msg; QByteArray p;
        in >> status >> msg >> p;
        if (!in.commitTransaction()) return;
        finish(status == 0, msg, p);
    });
    connect(sock, &QTcpSocket::errorOccurred, this, [sock, finish](QAbstractSocket::SocketError) { finish(false, sock->errorString(), {}); });
    QTimer::singleShot(60000, sock, [finish] { finish(false, "timed out", {}); });
    sock->connectToHost(hostAddr_, hostPort_);
}

// --- Host: conformance, removal and bans (roadmap item 1, phase 5) ----------------------------------

void NetSession::dropGuest(int id) {
    interp_.erase(id);
    seenReports_.erase(id);
    for (size_t i = 0; i < w_.remotes.size(); ++i) if (w_.remotes[i].id == id) { w_.remotes.erase(w_.remotes.begin() + long(i)); break; }
    guests_.erase(id);
}

void NetSession::broadcastNotice(const QString& text, int voice) {
    notices_.push_back({text, voice});
    QByteArray d = header(HostNotice);
    QDataStream o(&d, QIODevice::Append); prepare(o);
    o << ++noticeSeq_ << text << qint32(voice);
    for (const auto& [id, g] : guests_) for (int k = 0; k < 2; ++k) send(d, g.addr, g.port);   // twice: UDP may drop one
}

// One strike per message, however many checks it fails: a single glitch shows up in several checks at once.
void NetSession::flag(int id, const std::vector<sj::Violation>& bad, double now) {
    auto it = guests_.find(id);
    if (it == guests_.end()) return;
    Guest& g = it->second;
    QStringList what;
    for (const sj::Violation& v : bad) {
        what << QString::fromStdString(v.detail);
        w_.integrityLog.push_back("CONFORMANCE: " + g.name.toStdString() + ": " + v.detail);
    }
    qWarning("net: conformance: %s: %s", qPrintable(g.name), qPrintable(what.join("; ")));
    g.strikes.push_back(now);
    while (!g.strikes.empty() && g.strikes.front() < now - kStrikeWindow) g.strikes.pop_front();
    broadcastNotice(QString("%1 failed a ship check: %2").arg(g.name, what.join("; ")));
    if (policy_ != Policy::Notify && int(g.strikes.size()) >= kStrikes)
        removePilot(QString::number(id), QString("failed ship checks %1 times in a minute (last: %2)").arg(kStrikes).arg(sj::checkName(bad.back().check)),
                    policy_ == Policy::Ban);
}

QString NetSession::removePilot(const QString& who, const QString& reason, bool ban) {
    if (role_ != Role::Host) return "only the host can remove pilots";
    int id = 0;
    bool num = false;
    const int n = who.toInt(&num);
    for (const auto& [gid, g] : guests_)
        if ((num && gid == n) || g.name.compare(who, Qt::CaseInsensitive) == 0) id = gid;
    if (!id) return QString("no pilot \"%1\" (net.pilots lists them)").arg(who);
    const Guest g = guests_[id];
    QByteArray d = header(Removed);
    QDataStream o(&d, QIODevice::Append); prepare(o);
    o << (ban ? "banned: " + reason : reason);
    for (int k = 0; k < 3; ++k) send(d, g.addr, g.port);
    if (ban) bans_.push_back({g.name, g.addr});
    dropGuest(id);
    broadcastNotice(QString("%1 was %2: %3").arg(g.name, ban ? "banned" : "removed", reason), int(VoiceLine::PilotLeft));
    qWarning("net: %s %s (%s): %s", ban ? "banned" : "removed", qPrintable(g.name), qPrintable(g.addr.toString()), qPrintable(reason));
    return QString();
}

// --- Host: teleport -----------------------------------------------------------------------------------

bool NetSession::findPilot(const QString& who, PilotState& out) const {
    bool num = false;
    const int n = who.toInt(&num);
    if ((num && n == w_.localId) || who.compare("me", Qt::CaseInsensitive) == 0 || who.compare(name_, Qt::CaseInsensitive) == 0) {
        out = {w_.localId, name_, w_.ship.bodyOrigin(), w_.ship.vel, w_.ship.qPod};
        return true;
    }
    for (const auto& [gid, g] : guests_) {
        if (!((num && gid == n) || g.name.compare(who, Qt::CaseInsensitive) == 0)) continue;
        for (const RemoteShip& r : w_.remotes)
            if (r.id == gid) { out = {gid, g.name, r.at >= 0 ? r.pos + r.vel * (w_.time - r.at) : r.pos, r.vel, r.qPod}; return true; }   // now, not last frame
    }
    return false;
}

void NetSession::moveSelf(const Vec3& origin, const Vec3& vel, const Quat* att) {
    Ship& s = w_.ship;
    if (att) {   // staged for a coupling: turned, still, with the boom out
        s.q = s.qPod = *att; s.w = s.wPod = {};
        if (s.spec->boom.present()) { w_.boom = sj::BoomState{}; w_.boom.ch = s.spec->boom.out; w_.boom.extended = true; }
    }
    s.teleport(origin + s.q.rotate(s.mp.com), vel);
    ++w_.lives;   // a new history for the host's ship checks: the jump isn't flight
    if (onTeleported) onTeleported();
}

QString NetSession::teleport(const QString& who, const QStringList& where) {
    if (role_ == Role::Guest || role_ == Role::Joining) return "only the host can teleport pilots";
    PilotState p;
    if (!findPilot(who, p)) return QString("no pilot \"%1\" (net.pilots lists them)").arg(who);
    const QString kind = where.value(0).toLower();
    Vec3 pos, vel;
    Quat att; bool turned = false;
    // A circular orbit through `r`, in the plane of the pilot's present orbit (prograde)
    auto circular = [&](const Vec3& r) {
        const Vec3 up = normalized(r);
        Vec3 along = p.vel - up * dot(p.vel, up);
        if (norm(along) < 1) along = cross(Vec3{0, 0, 1}, up);
        if (norm(along) < 1e-6) along = cross(Vec3{1, 0, 0}, up);
        return normalized(along) * std::sqrt(env::kMuIo / norm(r));
    };
    if (kind == "near" && where.size() >= 2) {
        PilotState t;
        if (!findPilot(where[1], t)) return QString("no pilot \"%1\"").arg(where[1]);
        if (t.id == p.id) return "pick another pilot to go near";
        bool ok = true;
        const double d = where.size() > 2 ? where[2].toDouble(&ok) : 75;
        if (!ok || d < 20 || d > 100e3) return "distance: 20 m to 100 km";
        // Abeam, on a parallel track: offset along their orbit's normal, at their velocity, so the two fly side by side
        // (the orbits cross a quarter-orbit later, ~25 min at 300 km, closing at only ~d/1000 m/s)
        Vec3 side = cross(normalized(t.pos), t.vel);
        if (norm(side) < 1e-3) side = t.qPod.rotate({1, 0, 0});
        pos = t.pos + normalized(side) * d;
        vel = t.vel;
    } else if (kind == "coupling") {
        // Testing: their boom's coupling faces another pilot's (both out), m ahead of it, moving with it. The other pilot
        // is us, or the one named (a dedicated server has no ship: "coupling <pilot> [m]")
        const RemoteShip* r = w_.remote(p.id);
        if (p.id == w_.localId || !r || !r->spec) return "pick a guest pilot";
        int arg = 1;
        const sj::ShipSpec* ms = w_.spectator ? nullptr : w_.ship.spec;
        Vec3 mPos = w_.ship.bodyOrigin(), mVel = w_.ship.vel;
        Quat mQ = w_.ship.q;
        bool num = false;
        where.value(1).toDouble(&num);
        if (where.size() > 1 && !num) {
            PilotState o;
            if (!findPilot(where[1], o) || o.id == p.id) return QString("no other pilot \"%1\"").arg(where[1]);
            if (o.id != w_.localId) {
                const RemoteShip* ro = w_.remote(o.id);
                if (!ro || !ro->spec) return "that pilot's ship isn't known yet";
                ms = ro->spec; mPos = ro->at >= 0 ? ro->pos + ro->vel * (w_.time - ro->at) : ro->pos; mVel = ro->vel; mQ = ro->q;
            }
            arg = 2;
        }
        if (!ms) return "name the pilot to stage against: coupling <pilot> [m]";
        if (!ms->boom.present() || !r->spec->boom.present()) return "both ships need a resupply boom";
        bool ok = true;
        const double d = where.size() > arg ? where[arg].toDouble(&ok) : 2.0;
        if (!ok || d < 0.2 || d > 50) return "distance: 0.2 to 50 m";
        const sj::Frame mine = sj::boomFace(ms->boom, ms->boom.out), theirs = sj::boomFace(r->spec->boom, r->spec->boom.out);
        const Vec3 face = mPos + mQ.rotate(mine.p), fwd = mQ.rotate(mine.q.rotate({0, 0, 1}));
        att = mQ * mine.q * Quat::fromAxisAngle({0, 1, 0}, sj::kPi) * theirs.q.conj();
        turned = true;
        pos = face + fwd * d - att.rotate(theirs.p);   // their body origin
        vel = mVel;
    } else if (kind == "orbit" && where.size() == 2) {
        bool ok = false;
        const double km = where[1].toDouble(&ok);
        if (!ok || km < 5 || km > 50000) return "altitude: 5 to 50,000 km";
        pos = normalized(p.pos) * (env::kRIo + km * 1000);
        vel = circular(pos);
    } else if (kind == "at" && where.size() == 4) {
        bool a = false, b = false, c = false;
        pos = Vec3{where[1].toDouble(&a), where[2].toDouble(&b), where[3].toDouble(&c)} * 1000;
        if (!a || !b || !c) return "usage: at <x> <y> <z> (km from Io's centre)";
        if (norm(pos) < env::kRIo + 5000) return "that's under Io's surface (or within 5 km of it)";
        vel = circular(pos);
    } else {
        return "usage: net.teleport <pilot> near <pilot> [m] | coupling [<pilot>] [m] | orbit <km> | at <x> <y> <z>";
    }
    if (p.id == w_.localId) moveSelf(pos, vel);
    else {
        const Guest& g = guests_.at(p.id);
        QByteArray d = header(Teleport);
        QDataStream o(&d, QIODevice::Append); prepare(o);
        writeAbs(o, pos);
        writeVec(o, vel);
        writeTime(o, w_.time);   // the moment pos is for: the guest carries it to its own clock (a frame late is 13 m in orbit)
        o << turned;
        if (turned) writeQuat(o, att);
        for (int k = 0; k < 3; ++k) send(d, g.addr, g.port);   // the guest ignores repeats (same place)
    }
    qInfo("net: teleported %s to %s (altitude %.1f km, %.0f m/s)", qPrintable(p.name), qPrintable(where.join(' ')),
          (norm(pos) - env::kRIo) / 1000, norm(vel));
    return QString();
}

QString NetSession::unban(const QString& who) {
    const auto before = bans_.size();
    bans_.erase(std::remove_if(bans_.begin(), bans_.end(), [&](const Ban& b) {
        return b.name.compare(who, Qt::CaseInsensitive) == 0 || b.addr.toString() == who; }), bans_.end());
    return bans_.size() < before ? QString() : QString("no ban for \"%1\" (net.bans lists them)").arg(who);
}

QStringList NetSession::bans() const {
    QStringList l;
    for (const Ban& b : bans_) l << QString("%1  %2").arg(b.name, b.addr.toString());
    return l;
}

QStringList NetSession::pilots() const {
    QStringList l;
    for (const auto& [id, g] : guests_)
        l << QString("%1. %2  %3  %4 strikes in the last minute").arg(id).arg(g.name, g.addr.toString()).arg(g.strikes.size());
    return l;
}

void NetSession::becomeHost(const QString& why, int voice) {
    role_ = Role::Host;
    w_.authority = true;
    w_.localId = 0;
    w_.remotes.clear();
    w_.events.clear();
    w_.outReports.clear();
    interp_.clear();
    remoteSeen_.clear();
    guests_.clear();
    outReports_.clear();
    myShots_.clear();
    relay_.clear();
    hostName_.clear();
    // Taking over as host: rerun the wave that was in progress (its drones were the old host's).
    w_.drones.clear();
    w_.wave = std::max(-1, w_.wave - 1);
    w_.waveSpawnIn = 2.0;
    if (!w_.self.alive) w_.spawnLocal();
    lastAnnounce_ = -100;
    if (!why.isEmpty()) notices_.push_back({why, voice});
}

void NetSession::onDiscoveryReadyRead() {
    while (disco_.hasPendingDatagrams()) {
        const QNetworkDatagram dg = disco_.receiveDatagram();
        handle(dg.data(), dg.senderAddress(), quint16(dg.senderPort()), now_);
    }
}

void NetSession::onGameReadyRead() {
    while (game_.hasPendingDatagrams()) {
        const QNetworkDatagram dg = game_.receiveDatagram();
        handle(dg.data(), dg.senderAddress(), quint16(dg.senderPort()), now_);
    }
}

void NetSession::handle(const QByteArray& d, const QHostAddress& fromIn, quint16 fromPort, double now) {
    QDataStream s(d);
    prepare(s);
    quint32 magic; quint8 type; quint64 inst;
    s >> magic >> type >> inst;
    if (s.status() != QDataStream::Ok || magic != kMagic || inst == instance_) return;
    const QHostAddress from(fromIn.toIPv4Address());

    switch (type) {
    case Announce: {
        Found f;
        bool hosting;
        quint8 players;
        s >> f.name >> f.port >> players >> f.started >> hosting >> f.build;
        if (s.status() != QDataStream::Ok || !hosting) return;
        f.players = players;
        f.instance = inst;
        f.addr = from;
        f.lastSeen = now;
        found_[inst] = f;
        // First to host stays host: early on, join a host that started before us.
        const bool earlier = f.started < started_ || (f.started == started_ && inst < instance_);
        if (autoJoin_ && !removedFrom_.count(inst) && f.build == kBuild && role_ == Role::Host && guests_.empty() && startT_ >= 0 && now - startT_ < kAutoJoinWindow && earlier)
            join(f.addr, f.port);
        break;
    }
    case JoinReq: {
        QString name, build;
        s >> name >> build;
        const HullId hull = readHull(s);
        auto deny = [&](const QString& why) {
            QByteArray r = header(JoinDeny);
            QDataStream o(&r, QIODevice::Append); prepare(o);
            o << why;
            send(r, from, fromPort);
        };
        if (role_ != Role::Host) { deny("that game is not hosting"); return; }
        for (const Ban& b : bans_)
            if (b.addr == from || b.name.compare(name.left(24), Qt::CaseInsensitive) == 0) {
                deny("you are banned from this game");
                qInfo("net: refused %s (%s): banned", qPrintable(name), qPrintable(from.toString()));
                return;
            }
        if (build != kBuild) {
            deny(QString("different game versions (host %1, you %2): both players need the same build").arg(kBuild, build));
            notices_.push_back({QString("Refused %1: they run build %2, you run %3").arg(name, build, kBuild), -1});
            return;
        }
        QString why;
        const ShipSpec* hullSpec = agreedHull(hull, why, true);
        const bool refusedHull = !hullSpec;
        if (refusedHull) {   // they join flying the default hull, and we ask for theirs (community ships, phase 5c)
            notices_.push_back({QString("%1's ship refused: %2").arg(name, why), -1});
            qWarning("net: %s joins without their ship: %s", qPrintable(name), qPrintable(why));
            hullSpec = &defaultShipSpec();
        }
        int id = 0;
        for (auto& [gid, g] : guests_) if (g.instance == inst) id = gid;
        if (!id) {
            if (int(guests_.size()) + 1 >= kMaxPlayers) { deny(QString("the game is full (%1 pilots)").arg(kMaxPlayers)); return; }
            id = nextGuestId_++;
            Guest g;
            g.id = id; g.name = name.left(24); g.addr = from; g.port = fromPort; g.instance = inst; g.lastHeard = now;
            g.cf = std::make_shared<sj::Conformance>([this](const Vec3& p, double t) { return w_.gravityAt(p, t); });
            guests_[id] = g;
            RemoteShip r;
            r.id = id;
            r.name = g.name.toStdString();
            r.st.alive = false;           // appears when its first state arrives
            r.st.respawnIn = 1e9;
            r.spec = hullSpec;
            w_.remotes.push_back(r);
            notices_.push_back({QString("%1 joined").arg(g.name), int(VoiceLine::PilotJoined)});
        }
        guests_[id].lastHeard = now;
        QByteArray r = header(JoinAck);
        QDataStream o(&r, QIODevice::Append); prepare(o);
        o << qint32(id);
        writeTime(o, w_.time);
        o << name_;
        o << quint32(w_.terrainSeed) << w_.epochJD;   // everyone must agree where the ground is, and where the moons are
        send(r, from, fromPort);
        if (refusedHull) sendHullRefused(hull.id, hull.fp, why, from, fromPort);
        break;
    }
    case JoinAck: {
        if (role_ != Role::Joining) return;
        qint32 id;
        s >> id;
        const double hostTime = readTime(s);
        QString hostName;
        quint32 seed = 0;
        double epoch = 0;
        s >> hostName >> seed >> epoch;
        if (s.status() != QDataStream::Ok) return;
        role_ = Role::Guest;
        hostName_ = hostName;
        hostAddr_ = from;
        hostPort_ = fromPort;
        lastHostHeard_ = now;
        w_.authority = false;
        w_.localId = id;
        w_.remotes.clear();
        w_.drones.clear();
        w_.events.clear();
        w_.outReports.clear();
        w_.time = hostTime;
        clockDebt_ = 0;
        w_.terrainSeed = seed;
        if (epoch > 0) w_.epochJD = epoch;
        interp_.clear();
        remoteSeen_.clear();
        lastEventId_ = 0;
        needSpawn_ = true;
        notices_.push_back({QString("Connected to %1").arg(hostName), int(VoiceLine::Connected)});
        break;
    }
    case HullRefused: {
        if (role_ != Role::Guest || from != hostAddr_) return;
        QString id, why;
        quint64 fp = 0;
        bool want = false;
        s >> id >> why >> fp >> want;
        if (s.status() != QDataStream::Ok) return;
        // Offer it (once per host): the host checks it, its player approves it, and we fly it from our next life
        const QString key = id + "/" + QString::number(fp, 16);
        if (want && packageOf && !uploaded_.count(key)) {
            uploaded_.insert(key);
            const QByteArray pkg = packageOf(id, fp);
            if (!pkg.isEmpty()) {
                if (w_.hull && w_.hull->id == id.toStdString() && w_.hull->fingerprint == fp) wantedHull_ = w_.hull;
                notices_.push_back({QString("Sending your %1 to the host (%2 KB)").arg(id).arg(pkg.size() / 1024), -1});
                tcpRequest(Upload, id, fp, pkg, [this, id](bool ok, QString msg, QByteArray) {
                    notices_.push_back({ok ? QString("Your %1: %2").arg(id, msg) : QString("Couldn't send your %1: %2").arg(id, msg), -1});
                    qInfo("net: sent ship %s to the host: %s", qPrintable(id), qPrintable(msg));
                });
            }
        }
        // Fly the default hull meanwhile, which every build shares
        const ShipSpec& def = defaultShipSpec();
        w_.hull = &def;
        if (w_.ship.spec != &def) { w_.ship.setSpec(def); w_.ship.reset(w_.ship.pos, w_.ship.vel, w_.ship.q); }
        notices_.push_back({QString("Ship refused: %1. Flying the %2.").arg(why, QString::fromStdString(def.name)), -1});
        qWarning("net: host refused ship %s: %s", qPrintable(id), qPrintable(why));
        break;
    }
    case JoinDeny: {
        QString why;
        s >> why;
        if (role_ == Role::Joining) becomeHost("Join refused: " + why, -1);
        break;
    }
    case ShipState: {
        if (role_ != Role::Host) return;
        qint32 id; quint32 seq; Sample smp; bool alive; quint8 faction; quint32 life;
        s >> id >> seq;
        smp.t = readTime(s);   // the guest's (host-synchronised) game time when it sent this
        smp.pos = readAbs(s);
        smp.vel = readVec(s);
        smp.q = readQuat(s);
        smp.qPod = readQuat(s);
        const ShipVisual vis = readVis(s);
        s >> alive >> faction >> life;
        const HullId hull = readHull(s);
        qint32 focus = sj::kNoTarget;
        s >> focus;
        quint8 fuelSt;
        qint32 fuelSup = -1; quint8 fuelPort = 0; sj::Items fuelMoved; Vec3 fuelF;
        s >> fuelSt;
        if (fuelSt) { s >> fuelSup >> fuelPort; fuelMoved = readItems(s); fuelF = readVec(s); }
        quint8 nShots;
        s >> nShots;
        std::vector<ShotEvent> shots;
        for (int i = 0; i < nShots; ++i) shots.push_back(readShot(s));
        auto it = guests_.find(id);
        if (s.status() != QDataStream::Ok || it == guests_.end() || it->second.instance != inst) return;
        it->second.lastHeard = now;
        QString why;
        const ShipSpec* hullSpec = agreedHull(hull, why, true);
        if (!hullSpec) {   // a hull we don't share: it doesn't enter the game, and the pilot is told (at most once a second)
            if (now - it->second.lastRefused > 1.0) {
                it->second.lastRefused = now;
                sendHullRefused(hull.id, hull.fp, why, from, fromPort);
                w_.integrityLog.push_back("REFUSED SHIP: " + it->second.name.toStdString() + ": " + why.toStdString());
            }
            return;
        }
        {   // refuelling: take what moved from the supplier, give it the pull, and allow the line's pull and the water
            Guest& g = it->second;
            g.fuelUntil = fuelSt == 1 || fuelSt == 2 ? now + 0.5 : 0;
            const bool wasLinked = g.fuelLinked;
            g.fuelLinked = fuelSt == 2;
            if (g.fuelLinked && !wasLinked) qInfo("refuel: %s linked to %d", qPrintable(g.name), int(fuelSup));
            // A new link (another supplier, or totals starting again) starts the count afresh
            bool restart = !fuelSt || fuelSup != g.fuelSup;
            for (int i = 0; i < sj::kItemCount; ++i) restart = restart || fuelMoved[i] < g.fuelMoved[i] - 1e-9;
            if (restart) g.fuelMoved = sj::Items{};
            g.fuelSup = fuelSt ? fuelSup : -1;
            if ((fuelSt == 2 || fuelSt == 3) && std::isfinite(fuelF.x + fuelF.y + fuelF.z)) {
                sj::Items d;
                for (int i = 0; i < sj::kItemCount; ++i) d[i] = std::max(0.0, fuelMoved[i] - g.fuelMoved[i]);
                g.fuelMoved = fuelMoved;
                if (fuelSt == 2 || d.any()) w_.remoteFuel(id, fuelSup, fuelPort, fuelSt == 2 ? fuelF : Vec3{}, d);
                g.cf->refuelled(*hullSpec, d[sj::Item::Water]);
                if (fuelSt == 2) g.cf->tethered(smp.t, norm(fuelF));
            }
            if (wasLinked && !g.fuelLinked)
                qInfo("refuel: %s's link to %d ended after %s", qPrintable(g.name), g.fuelSup, sj::describeItems(g.fuelMoved).c_str());
        }
        std::vector<sj::Violation> bad = it->second.cf->state(*hullSpec, smp.t, smp.pos, smp.vel, smp.q, smp.qPod, alive, life);
        for (const ShotEvent& e : shots)
            if (e.owner == id) for (const sj::Violation& v : it->second.cf->shot(*hullSpec, e)) bad.push_back(v);
        if (!bad.empty()) flag(id, bad, now);
        if (!guests_.count(id)) return;   // removed for it
        for (const ShotEvent& e : shots) {
            if (e.owner != id) continue;   // a client may only fire its own shots
            const size_t before = w_.bolts.size();
            w_.addRemoteShot(e);
            if (w_.bolts.size() > before) relay_.push_back({e, 2});   // new to us: relay to the others
        }
        RemoteShip* r = w_.remote(id);
        if (!r) return;
        if (r->spec != hullSpec) qInfo("net: %s flies the %s", r->name.c_str(), hullSpec->name.c_str());
        r->spec = hullSpec;
        r->vis = vis;
        r->focus = focus;
        r->faction = std::min<int>(faction, kFactionCount - 1);
        if (r->st.respawnIn > 1e8) {   // first state: in the game
            r->st.alive = true; r->st.respawnIn = 0; r->st.spawnedAt = w_.time;
            r->pos = smp.pos; r->vel = smp.vel; r->q = smp.q; r->qPod = smp.qPod;
        }
        auto& in = interp_[id];
        auto& buf = in.s;
        if (!buf.empty() && smp.t <= buf.back().t) break;   // late or duplicate: keep samples in time order
        in.record(smp, w_.time);
        buf.push_back(smp);
        while (buf.size() > 32) buf.pop_front();
        break;
    }
    case Report: {
        if (role_ != Role::Host) return;
        qint32 sender; quint32 seq; qint32 shooter, victim; quint8 kind; HitReport h; bool fromVictim;
        quint32 shot;
        s >> sender >> seq >> shooter >> victim >> kind >> shot;
        h.point = readAbs(s);
        h.dir = readVec(s);
        s >> fromVictim;
        h.shot = shot;
        auto it = guests_.find(sender);
        if (s.status() != QDataStream::Ok || it == guests_.end() || it->second.instance != inst) return;
        auto& seen = seenReports_[sender];
        for (quint32 v : seen) if (v == seq) return;   // duplicate (reports are sent 3x)
        seen.push_back(seq);
        while (seen.size() > 256) seen.pop_front();
        h.shooter = shooter; h.victim = victim; h.kind = Weapon(kind); h.fromVictim = fromVictim;
        // A client may only claim hits it inflicted, or report damage to itself.
        if ((!fromVictim && shooter != sender) || (fromVictim && victim != sender)) {
            w_.integrityLog.push_back("REJECTED: " + it->second.name.toStdString() + " sent a report about other players");
            return;
        }
        w_.receiveReport(h);
        break;
    }
    case Snapshot: {
        if (role_ != Role::Guest || from != hostAddr_) return;
        lastHostHeard_ = now;
        const double hostTime = readTime(s);
        quint32 seq; quint8 chunk, chunks, n;
        s >> seq >> chunk >> chunks;
        const Vec3 origin = readAbs(s);
        s >> n;
        // Keep to the host's clock by simulating more or fewer steps (takeClockDebt), so our ship really moves with the
        // time we report: nudging the clock alone moves us off our own velocity, which the host's ship checks catch.
        // Only a large gap (a long stall) snaps.
        const double behind = hostTime - (w_.time + clockDebt_);
        if (std::fabs(behind) > 5.0) { w_.time = hostTime; clockDebt_ = 0; }
        else clockDebt_ += behind * 0.05;
        for (int i = 0; i < n; ++i) {
            qint32 id; quint8 flags, faction; QString name; Sample smp; float health; quint16 kills, deaths;
            s >> id >> flags >> faction;
            if (flags & 2) s >> name;
            smp.pos = origin + readVec(s);
            smp.vel = readVec(s);
            smp.q = readQuat(s);
            smp.qPod = readQuat(s);
            const ShipVisual vis = readVis(s);
            s >> health >> kills >> deaths;
            const HullId hull = readHull(s);
            sj::Items stock;
            if ((flags & 4) && faction == kNeutralFaction) stock = readItems(s);
            if (s.status() != QDataStream::Ok) return;
            const bool alive = flags & 1;
            if (id == w_.localId) {
                const bool was = w_.self.alive;
                w_.self.health = health;
                w_.self.kills = kills;
                w_.self.deaths = deaths;
                if (!needSpawn_) {
                    if (was && !alive) { w_.self.alive = false; w_.explode(w_.ship.bodyOrigin(), w_.ship.vel); }
                    else if (!was && alive) w_.spawnLocal();
                }
                continue;
            }
            remoteSeen_[id] = now;
            RemoteShip* r = w_.remote(id);
            if (!r) {
                RemoteShip nr;
                nr.id = id;
                nr.name = "pilot " + std::to_string(id);
                nr.pos = smp.pos; nr.vel = smp.vel; nr.q = smp.q; nr.qPod = smp.qPod;   // usable before interpolation
                nr.st.alive = alive;
                nr.drone = flags & 4;
                w_.remotes.push_back(nr);
                r = &w_.remotes.back();
            }
            if (flags & 2) r->name = name.toStdString();
            {   // the host accepted this hull; if our copy differs we draw and hit-test the default, and say so once
                QString why;
                const ShipSpec* sp = agreedHull(hull, why, false);
                // Not ours: fetch it (from the cache, or the host), and say so only if that fails
                const bool fetching = !sp && fetchHull(hull.id, hull.fp);
                if (!sp && !fetching && r->hullWarned != hull.id.toStdString()) {
                    r->hullWarned = hull.id.toStdString();
                    notices_.push_back({QString("%1's ship: %2").arg(QString::fromStdString(r->name), why), -1});
                }
                r->spec = sp ? sp : &defaultShipSpec();
            }
            r->vis = vis;
            r->faction = faction;
            r->drone = flags & 4;
            r->stock = stock;
            if (r->st.alive && !alive) w_.explode(r->pos, r->vel);
            r->st.health = health; r->st.alive = alive; r->st.kills = kills; r->st.deaths = deaths;
            smp.t = hostTime;
            static const bool debugInterp = qEnvironmentVariableIsSet("SJ_DEBUG_INTERP");
            if (debugInterp && !(flags & 4))
                qInfo("snap t=%.4f id=%d pos=%.3f %.3f %.3f vel=%.4f %.4f %.4f now=%.4f", hostTime, id, smp.pos.x, smp.pos.y, smp.pos.z,
                      smp.vel.x, smp.vel.y, smp.vel.z, w_.time);
            auto& in = interp_[id];
            auto& buf = in.s;
            if (!buf.empty() && smp.t <= buf.back().t) continue;
            in.record(smp, w_.time);
            buf.push_back(smp);
            while (buf.size() > 32) buf.pop_front();
        }
        if (chunk == 0) {
            qint16 wave; quint16 destroyed; bool zone;
            s >> wave >> destroyed >> zone;
            const Vec3 zp = origin + readVec(s), zv = readVec(s);
            if (s.status() != QDataStream::Ok) return;
            if (wave != w_.wave && wave >= 0) {
                ++w_.waveUps;
                if (waveLevel(wave) > w_.droneLevel) ++w_.levelUps;
                w_.droneLevel = waveLevel(wave);
            }
            w_.wave = wave;
            w_.dronesDestroyed = destroyed;
            w_.zoneActive = zone;
            w_.zonePos = zp;
            w_.zoneVel = zv;
            // Events (the last few, repeated every snapshot so losses do not drop them)
            quint8 ne;
            s >> ne;
            for (int i = 0; i < ne; ++i) {
                GameEvent e; quint32 id; quint8 etype, kind; qint32 shooter, victim;
                s >> id >> etype >> shooter >> victim >> kind;
                e.point = readAbs(s);
                e.dir = readVec(s);
                if (s.status() != QDataStream::Ok) break;
                if (id <= lastEventId_) continue;
                e.id = id; e.type = EventType(etype); e.shooter = shooter; e.victim = victim; e.kind = Weapon(kind);
                w_.events.push_back(e);
                lastEventId_ = id;
            }
            if (w_.events.size() > 64) w_.events.erase(w_.events.begin(), w_.events.begin() + long(w_.events.size() - 64));
            if (needSpawn_) { needSpawn_ = false; w_.spawnLocal(); }
        }
        break;
    }
    case Shots: {
        if (role_ != Role::Guest || from != hostAddr_) return;
        quint8 n;
        s >> n;
        for (int i = 0; i < n; ++i) {
            const ShotEvent e = readShot(s);
            if (s.status() != QDataStream::Ok) break;
            w_.addRemoteShot(e);
        }
        break;
    }
    case HostNotice: {   // host -> guests: something everyone should see (conformance flags, removals)
        if (role_ != Role::Guest || from != hostAddr_) return;
        quint32 seq; QString text; qint32 voice;
        s >> seq >> text >> voice;
        if (s.status() != QDataStream::Ok) return;
        for (quint32 v : seenNotices_) if (v == seq) return;   // sent twice
        seenNotices_.push_back(seq);
        while (seenNotices_.size() > 64) seenNotices_.pop_front();
        notices_.push_back({text, voice});
        qInfo("net: host notice: %s", qPrintable(text));
        break;
    }
    case HullApproved: {   // host -> guests: a community hull is approved; if it's the one we brought, fly it next life
        if (role_ != Role::Guest || from != hostAddr_) return;
        QString id; quint64 fp = 0;
        s >> id >> fp;
        if (s.status() != QDataStream::Ok) return;
        if (wantedHull_ && wantedHull_->id == id.toStdString() && wantedHull_->fingerprint == fp) {
            w_.hull = wantedHull_;
            wantedHull_ = nullptr;
            notices_.push_back({QString("The host approved your %1: you fly it from your next respawn").arg(QString::fromStdString(w_.hull->name)), -1});
        }
        break;
    }
    case Deal: {   // an exchange offer, ask or answer: to us, or (host) to relay to the guest it's for
        qint32 mfrom, mto; quint32 seq; quint8 kind;
        s >> mfrom >> mto >> seq >> kind;
        const sj::Items items = readItems(s, true);
        if (s.status() != QDataStream::Ok || kind > 4) return;
        if (role_ == Role::Guest && from != hostAddr_) return;
        if (role_ == Role::Host) {   // a guest may only speak for itself
            auto it = guests_.find(mfrom);
            if (it == guests_.end() || it->second.instance != inst) return;
        }
        if (!dealsSeen_.insert({int(mfrom), seq}).second) return;   // a repeat
        sj::World::DealMsg m;
        m.kind = sj::World::DealMsg::Kind(kind); m.from = mfrom; m.to = mto;
        m.items = items;
        if (mto == w_.localId) w_.receiveDeal(m);
        else if (role_ == Role::Host && guests_.count(mto)) outDeals_.push_back({m, seq, 3});
        break;
    }
    case Debit: {   // host -> a giving guest: totals another pilot has taken from us
        if (role_ != Role::Guest || from != hostAddr_) return;
        qint32 giver, taker;
        s >> giver >> taker;
        const sj::Items total = readItems(s);
        const Vec3 f = readVec(s);
        if (s.status() != QDataStream::Ok || giver != w_.localId || !std::isfinite(f.x + f.y + f.z)) return;
        DebitBook& seen = debitsSeen_[taker];
        // Totals only grow (the host keeps them for the session); smaller means a new host: take the new totals as they are
        bool fresh = false;
        for (int i = 0; i < sj::kItemCount; ++i) fresh = fresh || total[i] < seen.taken[i] - 1e-9;
        sj::World::Debit d{giver, taker, {}, f};
        for (int i = 0; i < sj::kItemCount; ++i) d.moved[i] = fresh ? total[i] : total[i] - seen.taken[i];
        seen.taken = total;
        w_.receiveDebit(d);
        break;
    }
    case Teleport: {   // host -> guest: you have been moved
        if (role_ != Role::Guest || from != hostAddr_) return;
        Vec3 pos = readAbs(s);
        const Vec3 vel = readVec(s);
        const double at = readTime(s);
        bool turned = false; Quat att;
        s >> turned;
        if (turned) att = readQuat(s);
        if (s.status() != QDataStream::Ok) return;
        if (std::fabs(w_.time - at) < 5) pos += vel * (w_.time - at);   // where that spot has got to by now
        if (norm(w_.ship.bodyOrigin() - pos) < 0.05 && norm(w_.ship.vel - vel) < 0.01) return;   // a repeat
        moveSelf(pos, vel, turned ? &att : nullptr);
        notices_.push_back({QString("The host moved you (altitude %1 km)").arg((norm(pos) - env::kRIo) / 1000, 0, 'f', 0), -1});
        qInfo("net: teleported by the host (altitude %.1f km, %.0f m/s)", (norm(pos) - env::kRIo) / 1000, norm(vel));
        break;
    }
    case Removed: {   // host -> guest: you have been disconnected
        if (role_ == Role::Host || from != hostAddr_) return;
        QString why;
        s >> why;
        if (s.status() != QDataStream::Ok) return;
        removedFrom_.insert(inst);
        qWarning("net: removed from the game by the host: %s", qPrintable(why));
        becomeHost("Removed from the game: " + why, int(VoiceLine::ConnectionLost));
        break;
    }
    case Leave: {
        if (role_ == Role::Host) {
            for (auto it = guests_.begin(); it != guests_.end(); ++it)
                if (it->second.instance == inst) {
                    notices_.push_back({QString("%1 left").arg(it->second.name), int(VoiceLine::PilotLeft)});
                    dropGuest(it->first);
                    break;
                }
        } else if (from == hostAddr_) {
            becomeHost("The host left; hosting your own game", int(VoiceLine::ConnectionLost));
        }
        break;
    }
    default: break;
    }
}

void NetSession::sendSnapshot() {
    ++snapSeq_;
    const bool names = snapSeq_ % 30 == 1;   // names once a second
    struct Entry { qint32 id; QString name; Vec3 pos, vel; Quat q, qPod; ShipVisual vis; double health; bool alive; int kills, deaths; int faction; bool drone; const ShipSpec* spec;
                   sj::Items stock = {}; };
    std::vector<Entry> all;
    const Ship& me = w_.ship;
    if (!w_.spectator)   // a dedicated server has no ship to show
        all.push_back({qint32(w_.localId), name_, me.bodyOrigin(), me.vel, me.q, me.qPod, w_.localVisual(convergeRange_),
                       w_.self.health, w_.self.alive, w_.self.kills, w_.self.deaths, w_.localFaction, false, me.spec});
    // A guest's mirror was last placed at r.at (the previous frame's interpolation), but the snapshot is stamped now: carry
    // it forward to now, or every frame that ran a different number of steps relays it a step (7 m in orbit) off
    for (const RemoteShip& r : w_.remotes)
        if (r.st.respawnIn < 1e8 || r.st.alive)
            all.push_back({qint32(r.id), QString::fromStdString(r.name), r.at >= 0 ? r.pos + r.vel * (w_.time - r.at) : r.pos, r.vel, r.q, r.qPod, r.vis,
                           r.st.health, r.st.alive, r.st.kills, r.st.deaths, r.faction, r.drone, r.spec, r.stock});
    // Positions go as float offsets from this origin: a dedicated server's unused ship may be anywhere, so it uses the
    // pilots' centre instead (floats are good to ~6 cm a thousand km out)
    Vec3 origin = me.bodyOrigin();
    if (w_.spectator && all.size() > 0) { origin = {}; for (const Entry& en : all) origin += en.pos; origin = origin * (1.0 / double(all.size())); }
    const int chunks = int((all.size() + kPlayersPerChunk - 1) / kPlayersPerChunk);
    for (int c = 0; c < chunks; ++c) {
        QByteArray d = header(Snapshot);
        QDataStream s(&d, QIODevice::Append);
        prepare(s);
        writeTime(s, w_.time);
        s << snapSeq_ << quint8(c) << quint8(chunks);
        writeAbs(s, origin);
        const size_t b = size_t(c) * kPlayersPerChunk, e = std::min(all.size(), b + kPlayersPerChunk);
        s << quint8(e - b);
        for (size_t i = b; i < e; ++i) {
            const Entry& en = all[i];
            s << en.id << quint8((en.alive ? 1 : 0) | (names ? 2 : 0) | (en.drone ? 4 : 0)) << quint8(en.faction);
            if (names) s << en.name;
            writeVec(s, en.pos - origin);
            writeVec(s, en.vel);
            writeQuat(s, en.q);
            writeQuat(s, en.qPod);
            writeVis(s, en.vis);
            s << float(en.health) << quint16(en.kills) << quint16(en.deaths);
            writeHull(s, *en.spec);
            if (en.drone && en.faction == kNeutralFaction) writeItems(s, en.stock);   // a supplier's stock
        }
        if (c == 0) {
            s << qint16(w_.wave) << quint16(w_.dronesDestroyed) << w_.zoneActive;
            writeVec(s, w_.zonePos - origin);
            writeVec(s, w_.zoneVel);
            const size_t ne = std::min<size_t>(w_.events.size(), 16);
            s << quint8(ne);
            for (size_t i = w_.events.size() - ne; i < w_.events.size(); ++i) {
                const GameEvent& ev = w_.events[i];
                s << quint32(ev.id) << quint8(ev.type) << qint32(ev.shooter) << qint32(ev.victim) << quint8(ev.kind);
                writeAbs(s, ev.point);
                writeVec(s, ev.dir);
            }
        }
        for (const auto& [id, g] : guests_) send(d, g.addr, g.port);
    }
}

void NetSession::sendShots() {
    if (relay_.empty()) return;
    for (size_t b = 0; b < relay_.size(); b += kShotsPerPacket) {
        const size_t e = std::min(relay_.size(), b + kShotsPerPacket);
        QByteArray d = header(Shots);
        QDataStream s(&d, QIODevice::Append);
        prepare(s);
        s << quint8(e - b);
        for (size_t i = b; i < e; ++i) { writeShot(s, relay_[i].e); --relay_[i].sendsLeft; }
        for (const auto& [id, g] : guests_) send(d, g.addr, g.port);
    }
    relay_.erase(std::remove_if(relay_.begin(), relay_.end(), [](const OutShot& o) { return o.sendsLeft <= 0; }), relay_.end());
}

void NetSession::flushExchange(double now) {
    for (const sj::World::DealMsg& m : w_.dealOutbox) outDeals_.push_back({m, ++dealSeq_, 3});
    w_.dealOutbox.clear();
    for (OutDeal& o : outDeals_) {
        QByteArray d = header(Deal);
        QDataStream s(&d, QIODevice::Append); prepare(s);
        s << qint32(o.m.from) << qint32(o.m.to) << o.seq << quint8(o.m.kind);
        writeItems(s, o.m.items);
        if (role_ == Role::Guest) send(d, hostAddr_, hostPort_);
        else if (auto it = guests_.find(o.m.to); it != guests_.end()) send(d, it->second.addr, it->second.port);
        --o.sendsLeft;
    }
    outDeals_.erase(std::remove_if(outDeals_.begin(), outDeals_.end(), [](const OutDeal& o) { return o.sendsLeft <= 0; }), outDeals_.end());
    if (role_ != Role::Host) { w_.debitOutbox.clear(); return; }
    for (const sj::World::Debit& e : w_.debitOutbox) {
        DebitBook& b = debitBooks_[{e.giver, e.taker}];
        for (int i = 0; i < sj::kItemCount; ++i) b.taken[i] += e.moved[i];
        b.force = e.force; b.changed = now;
    }
    w_.debitOutbox.clear();
    for (const auto& [key, b] : debitBooks_) {   // for two seconds after the last change (a lost packet is made good by the next)
        if (now - b.changed > 2.0) continue;
        auto it = guests_.find(key.first);
        if (it == guests_.end()) continue;
        QByteArray d = header(Debit);
        QDataStream s(&d, QIODevice::Append); prepare(s);
        s << qint32(key.first) << qint32(key.second);
        writeItems(s, b.taken);
        writeVec(s, now - b.changed < 0.3 ? b.force : Vec3{});
        send(d, it->second.addr, it->second.port);
    }
}

void NetSession::sendShipState() {
    QByteArray d = header(ShipState);
    QDataStream s(&d, QIODevice::Append);
    prepare(s);
    const Ship& me = w_.ship;
    s << qint32(w_.localId) << ++stateSeq_;
    writeTime(s, w_.time);
    writeAbs(s, me.bodyOrigin());
    writeVec(s, me.vel);
    writeQuat(s, me.q);
    writeQuat(s, me.qPod);
    writeVis(s, w_.localVisual(convergeRange_));
    s << w_.self.alive << quint8(w_.localFaction) << quint32(w_.lives);
    writeHull(s, *me.spec);
    s << qint32(w_.focusId);   // our target: a supplier we have targeted close by presents its boom
    {   // our fuel link: the host keeps the supplier's books and gives it the line's pull
        const sj::FuelLink& fl = w_.fuel;
        // 3: ended, with its final totals (what moved in the step it ended is otherwise never reported)
        const quint8 st = fl.state == sj::FuelLink::State::Linked ? 2 : fl.state == sj::FuelLink::State::Linking ? 1
                        : fl.supplier >= 0 && fl.ended != sj::FuelLink::End::None ? 3 : 0;
        s << st;
        if (st) {
            s << qint32(fl.supplier) << quint8(fl.supplierPort);
            writeItems(s, fl.moved);
            writeVec(s, w_.fuelForce);
        }
    }
    const size_t n = std::min<size_t>(myShots_.size(), 24);
    s << quint8(n);
    for (size_t i = 0; i < n; ++i) { writeShot(s, myShots_[i].e); --myShots_[i].sendsLeft; }
    myShots_.erase(std::remove_if(myShots_.begin(), myShots_.end(), [](const OutShot& o) { return o.sendsLeft <= 0; }), myShots_.end());
    send(d, hostAddr_, hostPort_);
    for (OutReport& o : outReports_) {
        QByteArray r = header(Report);
        QDataStream rs(&r, QIODevice::Append);
        prepare(rs);
        rs << qint32(w_.localId) << o.seq << qint32(o.h.shooter) << qint32(o.h.victim) << quint8(o.h.kind) << quint32(o.h.shot);
        writeAbs(rs, o.h.point);
        writeVec(rs, o.h.dir);
        rs << o.h.fromVictim;
        send(r, hostAddr_, hostPort_);
        --o.sendsLeft;
    }
    outReports_.erase(std::remove_if(outReports_.begin(), outReports_.end(), [](const OutReport& o) { return o.sendsLeft <= 0; }), outReports_.end());
}

void NetSession::Interp::record(const Sample& smp, double now) {
    const double late = now - smp.t;
    if (std::fabs(late) > 2) return;   // a clock snap, not latency
    if (!primed) { lateMean = late; lateDev = 0.01; primed = true; }
    else {
        const double err = late - lateMean;
        lateMean += err / 8;
        lateDev += (std::fabs(err) - lateDev) / 4;
    }
    if (!s.empty()) gapMean += (std::min(0.5, smp.t - s.back().t) - gapMean) / 8;
}

double NetSession::Interp::target() const {
    return std::clamp(lateMean + 4 * lateDev + gapMean, kInterpMin, kInterpMax);
}

QStringList NetSession::interpStats() const {
    QStringList l;
    for (const RemoteShip& r : w_.remotes) {
        auto it = interp_.find(r.id);
        if (it == interp_.end() || r.drone) continue;
        const Interp& in = it->second;
        l << QString("%1: drawn %2 ms behind (aiming for %3); updates arrive %4 ms late ± %5, every %6 ms")
                 .arg(QString::fromStdString(r.name)).arg(in.delay * 1000, 0, 'f', 0).arg(in.target() * 1000, 0, 'f', 0)
                 .arg(in.lateMean * 1000, 0, 'f', 1).arg(in.lateDev * 1000, 0, 'f', 1).arg(in.gapMean * 1000, 0, 'f', 0);
    }
    return l;
}

bool NetSession::sample(const Interp& in, double t, Sample& out) {
    const auto& s = in.s;
    if (s.empty()) return false;
    if (t <= s.front().t) { out = s.front(); return true; }
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i].t >= t) {
            const Sample& a = s[i - 1];
            const Sample& b = s[i];
            const double span = std::max(1e-6, b.t - a.t), u = (t - a.t) / span;
            // Cubic Hermite on position using the velocities; normalised blend on attitudes.
            const double u2 = u * u, u3 = u2 * u;
            out.pos = a.pos * (2 * u3 - 3 * u2 + 1) + a.vel * ((u3 - 2 * u2 + u) * span) + b.pos * (-2 * u3 + 3 * u2) + b.vel * ((u3 - u2) * span);
            out.vel = a.vel * (1 - u) + b.vel * u;
            auto blend = [u](Quat qa, Quat qb) {
                if (qdot(qa, qb) < 0) qb = -qb;
                return Quat{qa.w * (1 - u) + qb.w * u, qa.x * (1 - u) + qb.x * u, qa.y * (1 - u) + qb.y * u, qa.z * (1 - u) + qb.z * u}.normalized();
            };
            out.q = blend(a.q, b.q);
            out.qPod = blend(a.qPod, b.qPod);
            out.t = t;
            return true;
        }
    }
    out = s.back();   // past the newest sample: extrapolate briefly
    const double dt = std::min(0.5, t - out.t);
    out.pos += out.vel * dt;
    out.t += dt;
    return true;
}

void NetSession::applyInterpolation(double now) {
    const double dt = std::clamp(now - lastInterp_, 0.0, 0.1);
    lastInterp_ = now;
    for (RemoteShip& r : w_.remotes) {
        Sample smp;
        auto it = interp_.find(r.id);
        if (it == interp_.end()) continue;
        Interp& in = it->second;
        in.delay += std::clamp(in.target() - in.delay, -kInterpEase * dt, kInterpEase * dt);
        const double t = w_.time - in.delay;   // shared game clock, not packet arrival time
        // Carried forward on its own velocity: what it does in those 0.12 s isn't known yet (a 7 g burn: 0.5 m)
        if (sample(in, t, smp)) { r.pos = smp.pos + smp.vel * (w_.time - smp.t); r.vel = smp.vel; r.q = smp.q; r.qPod = smp.qPod; r.at = w_.time; }
    }
    if (role_ == Role::Guest) {
        // Pilots no longer in snapshots have left the game.
        for (size_t i = 0; i < w_.remotes.size();) {
            const auto seen = remoteSeen_.find(w_.remotes[i].id);
            if (seen == remoteSeen_.end() || now - seen->second > kRemoteExpiry) {
                interp_.erase(w_.remotes[i].id);
                remoteSeen_.erase(w_.remotes[i].id);
                w_.remotes.erase(w_.remotes.begin() + long(i));
            } else {
                ++i;
            }
        }
    }
}

void NetSession::update(double now, double convergeRange) {
    now_ = now;
    convergeRange_ = convergeRange;
    if (!online()) return;
    if (startT_ < 0) startT_ = now;

    // Drain our new shots: guests send them to the host, the host relays them to everyone.
    for (const ShotEvent& e : w_.outShots) {
        if (role_ == Role::Guest) myShots_.push_back({e, 2});
        else if (role_ == Role::Host && !guests_.empty()) relay_.push_back({e, 2});
    }
    w_.outShots.clear();
    if (myShots_.size() > 64) myShots_.erase(myShots_.begin(), myShots_.begin() + long(myShots_.size() - 64));
    if (relay_.size() > 512) relay_.erase(relay_.begin(), relay_.begin() + long(relay_.size() - 512));
    // Drain locally detected damage reports
    if (!w_.outReports.empty()) {
        for (const HitReport& h : w_.outReports) if (role_ == Role::Guest) outReports_.push_back({h, ++reportSeq_, 3});
        w_.outReports.clear();
    }
    switch (role_) {
    case Role::Host:
        if (announceOnLan && now - lastAnnounce_ >= kAnnounceInterval) { lastAnnounce_ = now; announce(); }
        for (auto it = guests_.begin(); it != guests_.end();) {
            if (now - it->second.lastHeard > kTimeout) {
                notices_.push_back({QString("%1 lost connection").arg(it->second.name), int(VoiceLine::PilotLeft)});
                const int id = it->first;
                ++it;
                dropGuest(id);
            } else {
                ++it;
            }
        }
        {   // 60 a second while any guest is on a fuel line (its mirror of the tanker stays fresh), else 30
            bool fuelling = false;
            for (const auto& [id, g] : guests_) fuelling |= g.fuelUntil > now;
            if (now - lastSend_ >= (fuelling ? kSendInterval / 2 : kSendInterval)) {
                lastSend_ = now;
                if (!guests_.empty()) { sendSnapshot(); sendShots(); flushExchange(now); }
                else { relay_.clear(); w_.dealOutbox.clear(); w_.debitOutbox.clear(); outDeals_.clear(); }
            }
        }
        break;
    case Role::Joining:
        if (now - joinSentAt_ > 0.5) {
            if (++joinTries_ > 10) { becomeHost("No answer from that game", -1); break; }
            joinSentAt_ = now;
            QByteArray d = header(JoinReq);
            QDataStream s(&d, QIODevice::Append); prepare(s);
            s << name_ << kBuild;
            writeHull(s, w_.hull ? *w_.hull : *w_.ship.spec);
            send(d, hostAddr_, hostPort_);
        }
        break;
    case Role::Guest:
        if (now - lastHostHeard_ > kTimeout) { becomeHost("Connection to the host lost; hosting your own game", int(VoiceLine::ConnectionLost)); break; }
        if (now - lastSend_ >= (w_.fuel.active() ? kSendInterval / 2 : kSendInterval)) { lastSend_ = now; sendShipState(); flushExchange(now); }   // 60 a second on a fuel line
        break;
    }
    applyInterpolation(now);
}
