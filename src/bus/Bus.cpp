#include "bus/Bus.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>

#include <algorithm>

namespace sj::bus {

Bus::Bus(sj::cmd::System& cmd, QObject* parent) : QObject(parent), cmd_(cmd) {
    // Push topics every client may want: command output, variable changes.
    topics_["events"] = {"events", "Game events as they happen: hits, kills, waves, toasts, voice callouts.", 0, 0, {}};
    topics_["settings"] = {"settings", "A variable changed: {name, value, display}.", 0, 0, {}};
    topics_["console"] = {"console", "Text printed by commands (key binds, the console, other apps).", 0, 0, {}};
    cmd_.addChangeListener([this](const sj::cmd::Var& v) {
        publish("settings", QJsonObject{{"name", v.name}, {"value", v.get()}, {"display", v.display()}});
    });
    cmd_.addListener([this](const QString& text) { publish("console", QJsonObject{{"text", text}}); });
}

Bus::~Bus() { close(); }

QString Bus::defaultSocketPath() {
#ifdef Q_OS_WIN
    return "jovian-skies-bus";   // a named pipe, \\.\pipe\jovian-skies-bus (Windows has no socket files)
#endif
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    return dir + "/jovian-skies/bus.sock";
}

bool Bus::listen(const QString& socketPath, quint16 tcpPort) {
    close();
    error_.clear();
    const bool isFile = socketPath.contains('/');   // a Unix socket file; a bare name is a Windows named pipe
    if (isFile && socketPath.toUtf8().size() > 100) {   // sockaddr_un holds ~107 bytes, and a per-process name may be longer
        error_ = "socket path too long for a Unix socket (keep it under 100 characters): " + socketPath;
    } else if (!socketPath.isEmpty()) {
        if (isFile) {
            QDir().mkpath(QFileInfo(socketPath).absolutePath());
            QFile::setPermissions(QFileInfo(socketPath).absolutePath(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        QString path = socketPath;
        // Another game already serving here? Use a per-process name. A stale file from a crash: replace it.
        {
            QLocalSocket probe;
            probe.connectToServer(path);
            if (probe.waitForConnected(100)) {
                probe.disconnectFromServer();
                path = isFile ? QFileInfo(path).absolutePath() + QString("/bus-%1.sock").arg(QCoreApplication::applicationPid())
                              : path + QString("-%1").arg(QCoreApplication::applicationPid());
            }
        }
        QLocalServer::removeServer(path);
        local_ = std::make_unique<QLocalServer>();
        local_->setSocketOptions(QLocalServer::UserAccessOption);
        if (local_->listen(path)) {
            path_ = local_->fullServerName();
            connect(local_.get(), &QLocalServer::newConnection, this, [this] {
                while (QLocalSocket* s = local_->nextPendingConnection()) accept(s);
            });
        } else {
            error_ = "socket " + path + ": " + local_->errorString();
            local_.reset();
        }
    }
    if (tcpPort) {
        tcp_ = std::make_unique<QTcpServer>();
        if (tcp_->listen(QHostAddress::LocalHost, tcpPort)) {
            connect(tcp_.get(), &QTcpServer::newConnection, this, [this] {
                while (QTcpSocket* s = tcp_->nextPendingConnection()) accept(s);
            });
        } else {
            error_ += (error_.isEmpty() ? "" : "; ") + QString("tcp port %1: %2").arg(tcpPort).arg(tcp_->errorString());
            tcp_.reset();
        }
    }
    return local_ || tcp_;
}

void Bus::close() {
    for (auto& c : clients_) { c->dev->disconnect(this); c->dev->close(); c->dev->deleteLater(); }
    clients_.clear();
    if (local_) { local_->close(); local_.reset(); }
    if (tcp_) { tcp_->close(); tcp_.reset(); }
    path_.clear();
}

quint16 Bus::tcpPort() const { return tcp_ ? tcp_->serverPort() : 0; }

void Bus::accept(QIODevice* dev) {
    auto c = std::make_unique<Client>();
    c->dev = dev;
    connect(dev, &QIODevice::readyRead, this, [this, dev] { onReadable(dev); });
    if (auto* l = qobject_cast<QLocalSocket*>(dev)) connect(l, &QLocalSocket::disconnected, this, [this, dev] { drop(dev); });
    if (auto* t = qobject_cast<QTcpSocket*>(dev)) connect(t, &QTcpSocket::disconnected, this, [this, dev] { drop(dev); });
    Client& ref = *c;
    clients_.push_back(std::move(c));
    QJsonObject hello{{"game", "Jovian Skies"}, {"protocol", kProtocol}};
    QJsonArray topics;
    for (const auto& [n, t] : topics_) topics.append(n);
    hello["topics"] = topics;
    if (hello_) {
        const QJsonObject extra = hello_();
        for (auto it = extra.begin(); it != extra.end(); ++it) hello[it.key()] = it.value();
    }
    send(ref, QJsonObject{{"topic", "hello"}, {"t", now_}, {"data", hello}});
}

void Bus::drop(QIODevice* dev) {
    auto it = std::find_if(clients_.begin(), clients_.end(), [dev](const auto& c) { return c->dev == dev; });
    if (it == clients_.end()) return;
    dev->deleteLater();
    clients_.erase(it);
}

void Bus::onReadable(QIODevice* dev) {
    auto it = std::find_if(clients_.begin(), clients_.end(), [dev](const auto& c) { return c->dev == dev; });
    if (it == clients_.end()) return;
    Client& c = **it;
    c.buf += dev->readAll();
    if (c.buf.size() > (1 << 20)) { drop(dev); return; }   // a line over 1 MB: not a well-behaved client
    int nl;
    while ((nl = c.buf.indexOf('\n')) >= 0) {
        const QByteArray line = c.buf.left(nl).trimmed();
        c.buf.remove(0, nl + 1);
        if (!line.isEmpty()) handleLine(c, line);
        // handleLine may have run "quit" etc.; the client list can change under us
        if (std::none_of(clients_.begin(), clients_.end(), [dev](const auto& x) { return x->dev == dev; })) return;
    }
}

QString Bus::runGuarded(const QString& text) {
    cmd_.setGuard([this](const QString& name) -> QString {
        if (!cmd_.isFlight(name) || !flightPolicy_) return {};
        return flightPolicy_();
    });
    const QString out = cmd_.execute(text);
    cmd_.setGuard({});
    return out;
}

void Bus::handleLine(Client& c, const QByteArray& line) {
    if (line.startsWith('{')) {
        QJsonParseError pe;
        const QJsonDocument d = QJsonDocument::fromJson(line, &pe);
        if (pe.error != QJsonParseError::NoError || !d.isObject()) {
            send(c, QJsonObject{{"ok", false}, {"error", "bad JSON: " + pe.errorString()}});
            return;
        }
        QJsonObject reply = handleJson(c, d.object());
        if (d.object().contains("id")) reply["id"] = d.object()["id"];
        send(c, reply);
        return;
    }
    const QString out = runGuarded(QString::fromUtf8(line));   // plain text: console commands, plain replies
    if (!out.isEmpty()) c.dev->write(out.toUtf8() + '\n');
}

QJsonObject Bus::handleJson(Client& c, const QJsonObject& req) {
    if (req.contains("cmd")) {
        const QString out = runGuarded(req["cmd"].toString());
        const bool ok = !out.startsWith("error");
        return QJsonObject{{"ok", ok}, {ok ? "output" : "error", out}};
    }
    if (req.contains("describe")) {
        const QJsonObject r = cmd_.describe(req["describe"].toString());
        return r.isEmpty() ? QJsonObject{{"ok", false}, {"error", "nothing called " + req["describe"].toString()}}
                           : QJsonObject{{"ok", true}, {"result", r}};
    }
    if (req.contains("list")) {
        const QString prefix = req["list"].toString();
        QJsonArray a;
        for (const QString& n : cmd_.names()) if (n.startsWith(prefix) || (n.startsWith('+') && n.mid(1).startsWith(prefix))) a.append(n);
        return QJsonObject{{"ok", true}, {"result", a}};
    }
    if (req.contains("complete")) return QJsonObject{{"ok", true}, {"result", QJsonArray::fromStringList(cmd_.complete(req["complete"].toString()))}};
    if (req.contains("topics")) {
        QJsonArray a;
        for (const auto& [n, t] : topics_)
            a.append(QJsonObject{{"name", n}, {"description", t.description}, {"kind", t.sample ? "sampled" : "event"},
                                 {"hz", t.defaultHz}, {"maxHz", t.maxHz}});
        return QJsonObject{{"ok", true}, {"result", a}};
    }
    auto names = [](const QJsonValue& v) {
        QStringList l;
        if (v.isString()) l << v.toString();
        else for (const QJsonValue& x : v.toArray()) l << x.toString();
        return l;
    };
    if (req.contains("subscribe")) {
        QStringList unknown;
        for (const QString& n : names(req["subscribe"])) {
            auto t = topics_.find(n);
            if (t == topics_.end()) { unknown << n; continue; }
            Sub s;
            if (t->second.sample) s.hz = std::clamp(req["hz"].toDouble(t->second.defaultHz), 0.1, t->second.maxHz);
            s.next = now_;   // first sample on the next tick
            c.subs[n] = s;
        }
        if (!unknown.isEmpty()) return QJsonObject{{"ok", false}, {"error", "unknown topic: " + unknown.join(", ")}};
        return QJsonObject{{"ok", true}};
    }
    if (req.contains("unsubscribe")) {
        for (const QString& n : names(req["unsubscribe"])) c.subs.erase(n);
        return QJsonObject{{"ok", true}};
    }
    if (req.contains("hello")) { c.name = req["hello"].toObject()["name"].toString(); return QJsonObject{{"ok", true}}; }
    return QJsonObject{{"ok", false}, {"error", "unknown request (cmd, describe, list, complete, topics, subscribe, unsubscribe, hello)"}};
}

void Bus::send(Client& c, const QJsonObject& msg) {
    c.dev->write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
}

void Bus::publish(const QString& topic, const QJsonObject& data) {
    if (clients_.empty()) return;
    const QJsonObject msg{{"topic", topic}, {"t", now_}, {"data", data}};
    const QByteArray line = QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n';
    for (auto& c : clients_) if (c->subs.count(topic)) c->dev->write(line);
}

void Bus::tick(double gameTime) {
    now_ = gameTime;
    if (clients_.empty()) return;
    std::map<QString, QByteArray> cache;   // each topic sampled at most once per tick
    for (auto& c : clients_) {
        for (auto& [name, sub] : c->subs) {
            auto t = topics_.find(name);
            if (t == topics_.end() || !t->second.sample || gameTime < sub.next) continue;
            sub.next = std::max(sub.next + 1.0 / sub.hz, gameTime);   // no burst catch-up after a stall
            auto it = cache.find(name);
            if (it == cache.end()) {
                const QJsonObject msg{{"topic", name}, {"t", gameTime}, {"data", t->second.sample()}};
                it = cache.emplace(name, QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n').first;
            }
            c->dev->write(it->second);
        }
        // A client that stops reading must not grow our memory without bound.
        if (c->dev->bytesToWrite() > (8 << 20)) { c->dev->close(); }
    }
}

} // namespace sj::bus
