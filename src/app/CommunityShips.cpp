#include "app/CommunityShips.h"

#include "assets/ShipPackage.h"

#include <QDir>
#include <QStandardPaths>

using namespace sj;

CommunityShips::CommunityShips(QString root)
    : root_(std::move(root)), cache_(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/ship-cache") {}

QString CommunityShips::cacheDir(const QString& id, quint64 fp) const {
    return cache_ + "/" + id + "-" + QString::number(fp, 16).rightJustified(16, '0');
}

bool CommunityShips::load(const QByteArray& pkg, const QString& id, quint64 fp, std::unique_ptr<asset::Library>& lib, ShipSpec& spec, QString& why) {
    asset::PackageInfo info;
    if (!pkg.isEmpty()) {
        if (!asset::readPackageInfo(pkg, info, why)) return false;
        if (info.shipId != id || info.fingerprint != fp) { why = "the package is for a different ship"; return false; }
    } else {
        info.shipId = id; info.fingerprint = fp;
    }
    // Ids become a folder name: keep them plain
    if (id.isEmpty() || id.size() > 64 || id.contains(QRegularExpression("[^A-Za-z0-9_.\\-]")) || id.startsWith('.')) { why = "bad ship id"; return false; }
    const QString dir = cacheDir(id, fp);
    lib = std::make_unique<asset::Library>();
    if (QDir(dir).exists()) {   // cached before: use it if it still loads to this fingerprint
        if (asset::loadPackage(root_, dir, info, *lib, spec, why)) return true;
        QDir(dir).removeRecursively();
        lib = std::make_unique<asset::Library>();
    }
    if (pkg.isEmpty()) { why = "not cached"; return false; }
    if (!asset::unpackShip(pkg, dir, info, why)) { QDir(dir).removeRecursively(); return false; }
    if (!asset::loadPackage(root_, dir, info, *lib, spec, why)) { QDir(dir).removeRecursively(); return false; }
    return true;
}

CommunityShips::Entry* CommunityShips::offer(const QByteArray& pkg, const QString& from, bool autoApprove, QString& why) {
    asset::PackageInfo info;
    if (!asset::readPackageInfo(pkg, info, why)) return nullptr;
    if (Entry* e = find(info.shipId, info.fingerprint)) return e;   // offered before: the same answer
    Entry e;
    if (!load(pkg, info.shipId, info.fingerprint, e.lib, e.spec, why)) return nullptr;
    const asset::ShipModel* m = e.lib->ship(info.shipId);
    e.n = next_++;
    e.id = info.shipId;
    e.fp = info.fingerprint;
    e.from = from;
    e.package = pkg;
    e.summary = asset::packageSummary(e.spec, *m, info.bytes);
    e.problems = asset::budgetProblems(e.spec, *m, info.bytes);
    if (!e.problems.isEmpty()) e.state = State::Rejected;
    entries_.push_back(std::move(e));
    Entry& added = entries_.back();
    if (added.state == State::Pending && autoApprove) approve(added);
    return &added;
}

CommunityShips::Entry* CommunityShips::entry(int n) {
    for (Entry& e : entries_) if (e.n == n) return &e;
    return nullptr;
}

CommunityShips::Entry* CommunityShips::find(const QString& id, quint64 fp) {
    for (Entry& e : entries_) if (e.id == id && e.fp == fp) return &e;
    return nullptr;
}

const ShipSpec* CommunityShips::approve(Entry& e) {
    if (e.state == State::Rejected && !e.problems.isEmpty()) return nullptr;   // over budget: never
    if (!e.registered) {
        e.registered = &registerForeignSpec(e.spec);
        if (onInstalled && e.registered->foreign) onInstalled(e.registered, e.lib.get(), e.lib->ship(e.id));
    }
    e.state = State::Approved;
    return e.registered;
}

QStringList CommunityShips::list() const {
    QStringList l;
    for (const Entry& e : entries_) {
        const char* st = e.state == State::Approved ? "approved" : e.state == State::Pending ? "waiting for you" : "rejected";
        l << QString("%1. %2 from %3, %4: %5").arg(e.n).arg(e.id, e.from, st, e.summary);
        for (const QString& p : e.problems) l << "     over budget: " + p;
    }
    return l;
}

const ShipSpec* CommunityShips::install(const QByteArray& pkg, QString& why) {
    asset::PackageInfo info;
    if (!asset::readPackageInfo(pkg, info, why)) return nullptr;
    if (const ShipSpec* known = findShipSpec(info.shipId.toStdString(), info.fingerprint)) return known;
    Entry e;
    if (!load(pkg, info.shipId, info.fingerprint, e.lib, e.spec, why)) return nullptr;
    e.n = next_++; e.id = info.shipId; e.fp = info.fingerprint; e.from = "host";
    entries_.push_back(std::move(e));
    return approve(entries_.back());
}

const ShipSpec* CommunityShips::fromCache(const QString& id, quint64 fp) {
    if (const ShipSpec* known = findShipSpec(id.toStdString(), fp)) return known;
    if (!QDir(cacheDir(id, fp)).exists()) return nullptr;
    Entry e;
    QString why;
    if (!load({}, id, fp, e.lib, e.spec, why)) return nullptr;
    e.n = next_++; e.id = id; e.fp = fp; e.from = "cache";
    entries_.push_back(std::move(e));
    return approve(entries_.back());
}
