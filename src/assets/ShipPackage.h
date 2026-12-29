#pragma once
// Ship packages (roadmap item 1, phase 5c; design note "Ship agreement, phase 5"): one ship and everything it needs, in
// one blob, so a host can pass a community hull between players. A package holds the ship file, every part folder its
// nodes use, and the textures its file names; it loads over the built-in library, in a library of its own.
#include "assets/Assembly.h"
#include "core/ShipSpec.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace sj::asset {

struct PackageInfo {
    QString shipId;
    quint64 fingerprint = 0;   // the spec the sender built from it (checked again on loading)
    int files = 0;
    qint64 bytes = 0;          // unpacked
};

// Pack ship `shipId` from `lib` (its files may be on disk or in Qt resources). fingerprint: its spec's. Returns false
// with the reason.
bool packShip(const Library& lib, const QString& shipId, quint64 fingerprint, QByteArray& out, QString& why);

// Read a package's header and check every entry without writing anything.
bool readPackageInfo(const QByteArray& pkg, PackageInfo& info, QString& why);

// Unpack into `dir` (created; must be empty or absent). Only relative paths under parts/ or ships/ with known file
// types are accepted, within the size limits below.
bool unpackShip(const QByteArray& pkg, const QString& dir, PackageInfo& info, QString& why);

// Load an unpacked package over the built-in library `root` into `lib`, build its spec into `spec`, and check that its
// fingerprint is the one the package claims. Returns false with the reason.
bool loadPackage(const QString& root, const QString& dir, const PackageInfo& info, Library& lib, sj::ShipSpec& spec, QString& why);

// The limits a host holds a community hull to; empty if it fits. Every built-in hull fits.
QStringList budgetProblems(const sj::ShipSpec& spec, const ShipModel& model, qint64 bytes);
// One line for the host's approval prompt: name, class, mass, acceleration, weapons, size.
QString packageSummary(const sj::ShipSpec& spec, const ShipModel& model, qint64 bytes);

constexpr qint64 kPackageMaxBytes = 32 << 20;   // unpacked, all files
constexpr int kPackageMaxFiles = 1000;

} // namespace sj::asset
