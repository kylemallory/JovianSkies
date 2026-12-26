#!/bin/sh
# Generates the cockpit voice callouts with espeak-ng (a build-time tool only; the clips are
# embedded in the game, so players need nothing installed). Female US voice, crisp and level.
# Re-run cmake after generating so the clips get embedded. The game applies an intercom filter.
set -eu
cd "$(dirname "$0")/.."
command -v espeak-ng >/dev/null || { echo "espeak-ng not found (e.g. sudo apt install espeak-ng)"; exit 1; }
mkdir -p assets/voice
VOICE="${SJ_VOICE:-en-us+f3}"
# -s 188: brisk cockpit-callout pace (25% faster than espeak's default 150). -a 100: headroom (louder settings clip and garble).
say() { espeak-ng -v "$VOICE" -s 188 -p 52 -a 100 -g 1 -w "assets/voice/$1.wav" "$2"; echo "  $1: $2"; }
say target_detected     "Target detected."
say target_acquired     "Target acquired."
say target_destroyed    "Target destroyed."
say ship_destroyed      "Ship destroyed."
say hull_damage         "Hull damage."
say hull_critical       "Warning. Hull critical."
say heat_warning        "Heat warning."
say heat_critical       "Warning. Heat critical."
say propellant_low      "Propellant low."
say propellant_critical "Warning. Propellant critical."
say altitude_warning    "Altitude. Altitude."
say radiators_deployed  "Radiators deployed."
say radiators_stowed    "Radiators stowed."
say incoming_fire       "Incoming fire."
say coilgun_empty       "Coilgun empty."
say pilot_joined        "Pilot joined."
say pilot_left          "Pilot left."
say connected           "Connection established."
say connection_lost     "Connection lost."
say drone_level_up      "Caution. Drone threat increasing."
say friendly_fire       "Check fire. Friendly."
say drones_inbound      "Drones inbound."
say autopilot_off       "Autopilot disengaged. You have control."
say autopilot_on        "Autopilot engaged."
say off_course          "Off course."
echo "Wrote assets/voice/*.wav"
