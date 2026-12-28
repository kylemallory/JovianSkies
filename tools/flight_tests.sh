#!/bin/sh
# The flight test tier: the autopilot scenarios (src/core/Scenarios.cpp).
# With a display, they're flown in the game, on screen, so they can be watched; without one, headless at 240 Hz.
#   tools/flight_tests.sh <build dir> [scenario ids, comma-separated; default all]
build=${1:-build}
ids=${2:-all}
if [ -n "$DISPLAY$WAYLAND_DISPLAY" ] && [ -z "$SJ_HEADLESS" ]; then
    mkdir -p logs
    log="logs/flight-$(date +%Y%m%d-%H%M%S).log"
    echo "Flying scenarios on screen ($ids); log: $log"
    "$build/jovian-skies" --scenario "$ids" > "$log" 2>&1
    rc=$?
    grep -E "scenario|scenarios:" "$log"
    exit $rc
fi
echo "No display: flying scenarios headless ($ids)"
if [ "$ids" = all ]; then exec "$build/sj_core_tests" flight; fi
exec "$build/sj_core_tests" $(echo "$ids" | tr ',' ' ')
