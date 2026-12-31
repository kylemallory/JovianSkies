#!/usr/bin/env bash
# Photograph a ship in the hangar, with temporary settings folders so the user's own are untouched.
# SHOT_ARGS adds options for the game, e.g. SHOT_ARGS=--no-hud leaves out the text panel
# usage: hangar_shot.sh out.png <ship> "<yaw> <pitch> <dist> [x y z | node]" [local-assets folder]
set -eu
[ $# -ge 3 ] || { sed -n 2,4p "$0"; exit 2; }
out=$(realpath -m "$1"); local=(); [ $# -ge 4 ] && local=(--local-assets "$(realpath "$4")")
cd "$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; mkdir "$tmp"/{c,d,s}; mkdir -p "$(dirname "$out")"; rm -f "$out"
XDG_CONFIG_HOME=$tmp/c XDG_DATA_HOME=$tmp/d XDG_STATE_HOME=$tmp/s timeout 100 ./build/jovian-skies --assets assets "${local[@]}" \
  --offline --hangar --ship "$2" --window 1280x800 --screenshot "$out" --frames 60 \
  --cmd "hangar.animate 0; hangar.spin 0; hangar.camera $3" ${SHOT_ARGS:-} >"$tmp/log" 2>&1 </dev/null || true
[ -f "$out" ] && echo "$out" || { tail -5 "$tmp/log"; exit 1; }
