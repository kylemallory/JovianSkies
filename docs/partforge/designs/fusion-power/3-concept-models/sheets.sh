#!/usr/bin/env bash
# Label the opened views and lay out one sheet for each kit. usage: sheets.sh <folder that shoot.sh filled> <folder for the sheets>
set -eu
s=$(realpath "$1"); mkdir -p "$2"; o=$(realpath "$2"); here=$(cd "$(dirname "$0")" && pwd); cd "$(git -C "$here" rev-parse --show-toplevel)"
for n in drum-core spindle-core nozzle; do python3 .claude/skills/part-design/scripts/label_shot.py "$s/$n.png" "$here/$n.labels" "$s/$n-open.png" & done; wait
sheet() { montage -background '#101316' -fill white -pointsize 26 -title "$2" -label 'Built up on the big nozzle' "$s/$1s-big.png" -label 'One core, pulled open' "$s/$1-core-open.png" \
  -label 'On the small nozzle' "$s/$1s-small.png" -label 'From behind' "$s/$1s-back.png" -label 'The blocks' "$s/$1s-loose.png" -label 'The nozzle, pulled open' "$s/nozzle-open.png" \
  -tile 2x -geometry 1100x688+6+6 -quality 90 "$o/$1s.jpg"; }
sheet drum "Drums" & sheet spindle "Spindles" & wait
