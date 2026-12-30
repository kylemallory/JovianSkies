#!/usr/bin/env bash
# Build the concept models as bench ships in a folder and photograph them in the hangar.
# usage: shoot.sh <folder> [name ...]     then look at them live:
#   ./build/jovian-skies --assets assets --local-assets <folder> --offline --hangar --ship concept-drums-big
set -eu
out=$(realpath -m "$1"); shift
here=$(cd "$(dirname "$0")" && pwd); cd "$(git -C "$here" rev-parse --show-toplevel)"
mkdir -p "$out/ships"
./build/sj_partforge build "$here/kits.forge" --out "$out" --palette assets/palette.json --force >/dev/null
#   name           yaw pitch dist   x y z looked at
views='drums-loose   20 12 9.5 0.4 1.0 0
drums-small   55 14 7 0 1.2 0.8
drums-big   50 14 10.5 0.4 2.5 0.4
drums-back   140 12 11.5 0.4 2.5 0.4
spindles-loose   20 12 11.5 0 1.8 0
spindles-small   55 14 8.5 0 1.2 1.6
spindles-big   50 14 12 0.6 2.5 1
spindles-back   140 12 13 0.4 2.5 1
bricks-loose   20 12 9.5 0.4 1.0 0
bricks-small   55 14 7 0 1.2 0.7
bricks-big   50 14 12.5 0.6 2.8 0.6
bricks-back   140 12 13.5 0.4 2.8 0.6'
want=" $* "
echo "$views" | while read -r name view; do
  [ "$want" = "  " ] || [[ "$want" == *" $name "* ]] || continue
  part=${name/back/big}
  cat > "$out/ships/concept-$part.ship.json" <<J
{"format": "sj-ship/1", "id": "concept-$part", "name": "Concept $part", "class": "", "description": "", "flight": {"control": "station"}, "specs": {},
 "nodes": [{"id": "root"}, {"id": "model", "parent": "root", "part": "concept/$part"}], "channels": [], "skins": []}
J
  echo "$out/$name.png|concept-$part|$view"
done | SHOT_ARGS=--no-hud xargs -d '\n' -P 4 -I{} bash -c 'IFS="|" read -r png ship view <<<"$1"; .claude/skills/part-design/scripts/hangar_shot.sh "$png" "$ship" "$view" "$0" </dev/null' "$out" {}
