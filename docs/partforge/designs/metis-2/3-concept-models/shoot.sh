#!/usr/bin/env bash
# Build the mockup and photograph it: six hangar views (two from the side), the opened left arm, and the view from the seat ahead (narrowest, usual and widest zoom) and behind.
# usage: shoot.sh <folder>     then look at it live:
#   ./build/jovian-skies --assets assets --local-assets <folder> --offline --hangar --ship metis-2
# or fly it in place of the Metis:  --local-assets <folder>/fly --offline
set -eu
out=$(realpath -m "$1"); here=$(cd "$(dirname "$0")" && pwd); cd "$(git -C "$here" rev-parse --show-toplevel)"; mkdir -p "$out/shots"
python3 -B "$here/make.py" "$out" >"$out/make.log" 2>&1 || { tail "$out/make.log"; exit 1; }
hangar() { SHOT_ARGS=--no-hud .claude/skills/part-design/scripts/hangar_shot.sh "$out/shots/$1.png" "$2" "$3" "$out" </dev/null >/dev/null; }
seat() { local x; x=$(mktemp -d); mkdir "$x"/{c,d,s}; XDG_CONFIG_HOME=$x/c XDG_DATA_HOME=$x/d XDG_STATE_HOME=$x/s timeout 100 ./build/jovian-skies --assets assets --local-assets "$out/$2" --offline --no-drones --no-hud \
    --window 1600x900 --screenshot "$out/shots/$1.png" --frames 60 --cmd "video.fov_cockpit $3" >"$out/shots/$1.log" 2>&1 </dev/null; rm -rf "$x"; }
hangar front metis-2 "32 20 10.5 0 0 0" & hangar above metis-2 "0 88 12 0 0 -.4" & hangar ahead metis-2 "0 2 10.5 0 0 0" & hangar rear metis-2 "148 24 11 0 0 -.8" & wait
hangar side metis-2-side "-90 0 12.5 0 0 -.5" & hangar inner metis-2-inner "-90 0 8.5 0 0 -.5" & wait
hangar open metis-2-open "-24 36 13 3.2 0 0" & hangar close metis-2 "-48 28 5.2 3.6 0 -.2" & seat seat-50 fly 50 & seat seat-80 fly 80 & wait
seat seat-120 fly 120 & seat seat-aft aft 100 & wait
