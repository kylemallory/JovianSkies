#pragma once
// The ship bus: a local socket for companion apps and automation (see docs/ship-bus.md).
//
// One message per line. A line starting with '{' is a JSON request; anything else runs as console
// commands and gets plain-text output (so socat/nc work by hand). Clients subscribe to topics:
// sampled ones (ship state, radar...) arrive at the rate they ask for, event ones as they happen.
//
//   {"id":1,"cmd":"hangar.open carme"}              -> {"id":1,"ok":true,"output":""}
//   {"id":2,"describe":"video.msaa"}                -> {"id":2,"ok":true,"result":{...}}
//   {"id":3,"subscribe":["ship.state","events"],"hz":20}
//   ... {"topic":"ship.state","t":123.4,"data":{...}}

#include "cmd/Commands.h"

#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <vector>

class QIODevice;
class QLocalServer;
class QTcpServer;

namespace sj::bus {

inline constexpr int kProtocol = 2;   // 2: resupply items named by item ("coilgun_rounds", not "rounds")

struct Topic {
    QString name, description;
    double defaultHz = 0, maxHz = 0;            // 0: an event topic (published, not sampled)
    std::function<QJsonObject()> sample;        // sampled topics: the current data
};

class Bus : public QObject {
    Q_OBJECT
public:
    explicit Bus(sj::cmd::System& cmd, QObject* parent = nullptr);
    ~Bus() override;

    // Listen on a Unix socket (path empty: no socket) and optionally on localhost TCP (port 0: off).
    // Returns false if neither could be opened; error() says why.
    bool listen(const QString& socketPath, quint16 tcpPort = 0);
    void close();
    QString socketPath() const { return path_; }
    quint16 tcpPort() const;
    QString error() const { return error_; }
    int clientCount() const { return int(clients_.size()); }

    void addTopic(const Topic& t) { topics_[t.name] = t; }
    void setHello(std::function<QJsonObject()> f) { hello_ = std::move(f); }
    // Refuses flight inputs from apps (returns an error message), e.g. in shared games.
    void setFlightPolicy(std::function<QString()> f) { flightPolicy_ = std::move(f); }

    void publish(const QString& topic, const QJsonObject& data);   // event topics, to their subscribers
    void tick(double gameTime);                                     // send sampled topics that are due

    // Default socket location: $XDG_RUNTIME_DIR/jovian-skies/bus.sock (or a per-process name if taken).
    static QString defaultSocketPath();

private:
    struct Sub { double hz = 0, next = 0; };
    struct Client {
        QIODevice* dev = nullptr;
        QByteArray buf;
        std::map<QString, Sub> subs;
        QString name;
    };
    void accept(QIODevice* dev);
    void drop(QIODevice* dev);
    void onReadable(QIODevice* dev);
    void handleLine(Client& c, const QByteArray& line);
    QJsonObject handleJson(Client& c, const QJsonObject& req);
    QString runGuarded(const QString& text);
    void send(Client& c, const QJsonObject& msg);

    sj::cmd::System& cmd_;
    std::unique_ptr<QLocalServer> local_;
    std::unique_ptr<QTcpServer> tcp_;
    QString path_, error_;
    std::vector<std::unique_ptr<Client>> clients_;
    std::map<QString, Topic> topics_;
    std::function<QJsonObject()> hello_;
    std::function<QString()> flightPolicy_;
    double now_ = 0;
};

} // namespace sj::bus
