#!/bin/sh
# Cockpit review shots for one hull, at 1024x768, from the pilot's seat:
#   default.png  the centred view with the HUD, at the default field of view (the contact-sheet shot), 5 s after spawn (notices gone)
#   clean.png    the same without the HUD
#   pan-*.png    head turned left/right 60, up 35, down 55, over the shoulder 110 (no HUD), so a reviewer sees the whole cockpit
#   combat.png   a staged fight: a drone locked ahead (target box, lead, NAVIGATION's combat rows) and one astern (radar)
#   pan.png      all of them on one sheet (the combat shot fills the ninth cell)
# Usage: tools/cockpit_shots.sh <hull> <out-dir>
set -e
hull=$1; out=$2
[ -n "$hull" ] && [ -n "$out" ] || { echo "usage: $0 <hull> <out-dir>"; exit 2; }
mkdir -p "$out"
bin=${SJ_BIN:-./build/jovian-skies}
tmp=$(mktemp -d)
shot() {   # name, extra args...
    name=$1; shift
    XDG_CONFIG_HOME=$tmp/cfg XDG_DATA_HOME=$tmp/data timeout 120 "$bin" --offline --no-drones --cockpit \
        --cmd "ship.hull $hull; time.warp 1${extra:+; $extra}" --window 1024x768 --frames ${SJ_FRAMES:-300} --screenshot "$out/$name.png" "$@" >/dev/null 2>&1
}
shot default
shot clean --no-hud
shot pan-left --no-hud --head-yaw 60
shot pan-right --no-hud --head-yaw -60
shot pan-up --no-hud --head-pitch -35
shot pan-down --no-hud --head-pitch 55
shot pan-left-back --no-hud --head-yaw 110
shot pan-right-back --no-hud --head-yaw -110
extra="drone.place 6 1800 -12; target.cycle; drone.place 150 2500 10" shot combat --passive-drones
rm -rf "$tmp"
python3 - "$out" <<'PY'
import sys
from PIL import Image, ImageDraw
d = sys.argv[1]
names = ["default", "clean", "pan-up", "pan-left", "pan-right", "pan-down", "pan-left-back", "pan-right-back", "combat"]
W, H = 512, 384
sheet = Image.new("RGB", (W * 3, H * 3), (20, 20, 20))
dr = ImageDraw.Draw(sheet)
for i, n in enumerate(names):
    im = Image.open(f"{d}/{n}.png").convert("RGB").resize((W, H))
    x, y = (i % 3) * W, (i // 3) * H
    sheet.paste(im, (x, y))
    dr.text((x + 8, y + 8), n, fill=(255, 255, 0))
sheet.save(f"{d}/pan.png")
PY
