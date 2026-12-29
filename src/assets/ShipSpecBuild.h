#pragma once
// Builds a ShipSpec (core/ShipSpec.h) from an assembled ship: the standard part specs (docs/ship-parts.md,
// "Part specs"), the node transforms and the ship's "flight" block. The core never reads JSON; this does.

#include "assets/Assembly.h"
#include "core/ShipSpec.h"

#include <QStringList>

namespace sj::asset {

// Returns false (with reasons in `problems`) if the ship can't fly: no mass, no drives, no cockpit. `out` is
// filled in either way.
// `problems` also collects warnings about missing or unknown figures.
bool buildShipSpec(const Library& lib, const ShipModel& model, ShipSpec& out, QStringList& problems);

} // namespace sj::asset
