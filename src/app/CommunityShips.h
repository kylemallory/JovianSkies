#pragma once
// Community ships (roadmap item 1, phase 5c; design note "Ship agreement, phase 5"): hulls other players bring, passed
// through the host. The host checks each package (it must build to the hull its sender flies, within the budgets) and
// its player approves it (or it's approved automatically within budgets); guests take packages only from their host,
// which is the trust root. Every package is cached by id and fingerprint under <app data>/ship-cache.
#include "assets/Assembly.h"
#include "core/ShipSpec.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <deque>
#include <functional>
#include <memory>

class CommunityShips {
public:
    enum class State { Pending, Approved, Rejected };
    struct Entry {
        int n = 0;                 // number for net.approve / net.reject
        QString id, from;          // ship id, who brought it
        quint64 fp = 0;
        State state = State::Pending;
        QString summary;           // asset::packageSummary
        QStringList problems;      // over budget: refused outright
        QByteArray package;        // as received (served to other guests once approved)
        std::unique_ptr<sj::asset::Library> lib;
        sj::ShipSpec spec;         // built, not registered until approved
        const sj::ShipSpec* registered = nullptr;
    };

    // root: the built-in assets (":/assets" or --assets); packages load over it
    explicit CommunityShips(QString root);

    // Called when a hull becomes flyable here (registered): the renderer gets its model
    std::function<void(const sj::ShipSpec*, const sj::asset::Library*, const sj::asset::ShipModel*)> onInstalled;

    // Host: a guest's package. Returns the entry (pending, approved if auto and within budgets, or rejected), or null
    // with the reason if it doesn't load.
    Entry* offer(const QByteArray& pkg, const QString& from, bool autoApprove, QString& why);
    Entry* entry(int n);
    Entry* find(const QString& id, quint64 fp);
    const sj::ShipSpec* approve(Entry& e);   // registers it; returns the spec
    void reject(Entry& e) { e.state = State::Rejected; }
    QStringList list() const;                // for net.ships

    // Guest: a package from our host (trusted: no budgets, no approval). Returns the registered spec, or null with why.
    const sj::ShipSpec* install(const QByteArray& pkg, QString& why);
    // Guest: a hull we fetched before, from the cache. Null if not cached (or the cached copy doesn't load).
    const sj::ShipSpec* fromCache(const QString& id, quint64 fp);

private:
    QString cacheDir(const QString& id, quint64 fp) const;
    // Unpack (or reuse the cached copy) and load; fills lib and spec
    bool load(const QByteArray& pkg, const QString& id, quint64 fp, std::unique_ptr<sj::asset::Library>& lib, sj::ShipSpec& spec, QString& why);

    QString root_, cache_;
    std::deque<Entry> entries_;   // host: offers; guest: installed (deque: pointers stay valid)
    int next_ = 1;
};
