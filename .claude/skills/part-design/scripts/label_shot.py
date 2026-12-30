#!/usr/bin/env python3
"""Write names on a picture, each with a line to the thing it names.

usage: label_shot.py in.png labels.txt out.png       labels.txt: one "x y  label_x label_y  text" on each line, in the picture's pixels
"""
import subprocess, sys

if len(sys.argv) != 4: sys.exit(__doc__)
draw, text = [], []
for line in open(sys.argv[2], encoding="utf-8"):
    if not line.strip() or line.startswith("#"): continue
    x, y, lx, ly, name = line.split(None, 4); x, y, lx, ly = map(int, (x, y, lx, ly)); name = name.strip().replace("'", "")
    w = len(name) * 10.2 + 18
    draw += ["-fill", "none", "-stroke", "#ffffffd0", "-strokewidth", "1.6", "-draw", f"line {x},{y} {lx},{ly}", "-fill", "#ffcf4a", "-stroke", "#000000", "-strokewidth", "1", "-draw", f"circle {x},{y} {x + 5},{y}"]
    text += ["-fill", "#101418e6", "-stroke", "#ffffff90", "-strokewidth", "1", "-draw", f"roundrectangle {lx - w / 2:.0f},{ly - 16} {lx + w / 2:.0f},{ly + 14} 6,6",
             "-stroke", "none", "-fill", "white", "-pointsize", "19", "-gravity", "NorthWest", "-draw", f"text {lx - w / 2 + 9:.0f},{ly - 13} '{name}'"]
subprocess.run(["convert", sys.argv[1], *draw, *text, sys.argv[3]], check=True)
