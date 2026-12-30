#!/bin/sh
# Cockpit review shots for one hull, at 1024x768, from the pilot's seat:
#   default.png  the centred view with the HUD, at the default field of view (the contact-sheet shot), 5 s after spawn (notices gone)
#   clean.png    the same without the HUD
#   pan-*.png    head turned left/right 78, over the shoulder 156, up and down 62 (no HUD). At the default 80 deg view (about
#                96 x 80 deg at 4:3) neighbouring shots overlap by about 18 deg, so nothing falls between them and
#                every part of the cockpit appears in two shots
#   combat.png   a staged fight: a drone locked ahead (target box, lead, NAVIGATION's combat rows) and one astern (radar)
#   combat-fired.png   the combat view just after a coilgun shot (charging); not on the contact sheet
#   combat-hot.png     the combat view with the heat sink at 85%; not on the contact sheet
#   combat-repeater.png  the combat view 0.6 s into a held repeater burst: the bolts and muzzle flash (weapons feedback)
#   combat-coil.png      the combat view 0.13 s after a coilgun shot, the slug still in flight
#   fov-narrow.png, fov-wide.png, combat-wide.png   the default and combat views at the narrowest and widest cockpit
#                field of view players use (SJ_FOV_NARROW, default 60; SJ_FOV_WIDE, default 120): what's readable in a
#                fight has to be readable at both, and wide views show geometry the default one hides
#   pan.png      all of them on one 4x3 sheet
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
shot pan-left --no-hud --head-yaw 78
shot pan-right --no-hud --head-yaw -78
shot pan-up --no-hud --head-pitch -62
shot pan-down --no-hud --head-pitch 62
shot pan-left-back --no-hud --head-yaw 156
shot pan-right-back --no-hud --head-yaw -156
fight="drone.place 6 1800 -12; target.cycle; drone.place 150 2500 10"
extra="$fight" shot combat --passive-drones
SJ_FRAMES=40 extra="$fight; coilgun.fire" shot combat-fired --passive-drones   # 0.6 s after a coilgun shot: the charging state (not on the sheet)
SJ_FRAMES=36 extra="$fight; +fire" shot combat-repeater --passive-drones     # mid-burst: is firing visible from the seat?
SJ_FRAMES=8 extra="$fight; coilgun.fire" shot combat-coil --passive-drones     # the slug in flight
SJ_FRAMES=40 extra="$fight; ship.set_heat 85" shot combat-hot --passive-drones     # the heat cues at 85% (not on the sheet)
extra="video.fov_cockpit ${SJ_FOV_NARROW:-60}" shot fov-narrow
extra="video.fov_cockpit ${SJ_FOV_WIDE:-120}" shot fov-wide
extra="video.fov_cockpit ${SJ_FOV_WIDE:-120}; $fight" shot combat-wide --passive-drones
rm -rf "$tmp"
python3 - "$out" <<'PY'
import sys
from PIL import Image, ImageDraw
d = sys.argv[1]
names = ["default", "fov-narrow", "fov-wide", "clean", "combat", "combat-wide",
         "pan-up", "pan-down", "pan-left", "pan-right", "pan-left-back", "pan-right-back"]
W, H = 512, 384
sheet = Image.new("RGB", (W * 3, H * 4), (20, 20, 20))
dr = ImageDraw.Draw(sheet)
for i, n in enumerate(names):
    im = Image.open(f"{d}/{n}.png").convert("RGB").resize((W, H))
    x, y = (i % 3) * W, (i // 3) * H
    sheet.paste(im, (x, y))
    dr.text((x + 8, y + 8), n, fill=(255, 255, 0))
sheet.save(f"{d}/pan.png")
PY
