#pragma once
// The qualification course: one short flight (about a minute, at most two) that tests everything a ship can do, for any
// ShipSpec, including designs nobody here wrote. Every distance, speed and limit comes from the spec. Design note:
// "A qualification course for any ship".
//
// Legs, in order: settle, main drive, stop, yaw, pitch, roll, RCS translation (two axes), stop, aim tracking, weapons,
// station arrival. Motion is measured against a free-falling reference point that starts with the ship, so orbital
// gravity doesn't count as the ship's doing. Each leg records its numbers and a verdict; judge() gives the report card.

#include "core/Scenarios.h"

#include <memory>
#include <string>

namespace sj::scenario {

std::unique_ptr<Scenario> makeQualify(const std::string& hull);   // "" = the hull already flying

} // namespace sj::scenario
