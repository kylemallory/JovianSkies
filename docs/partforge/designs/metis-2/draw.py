#!/usr/bin/env python3
"""Draw the new Metis's arrangements to scale (stage 1), from balance.py's layouts. Then run concept_sheet.py on 1-arrangements."""
import math, os
here = os.path.dirname(os.path.abspath(__file__)); K, CX, CY = 19, 222, 147
def pt(x, z): return CX + z * K, CY - x * K      # seen from above: forward is right, the left arm is up
def box(x0, x1, z0, z1, style, rx=0): a, b = pt(x1, z0), pt(x0, z1); return f'<rect x="{a[0]:.1f}" y="{a[1]:.1f}" width="{b[0] - a[0]:.1f}" height="{b[1] - a[1]:.1f}" rx="{rx}" style="{style}"/>'
CORE = "fill:#e9dcf7;stroke:#8a3fd1;stroke-width:2"; TANK = "fill:#d6e8fa;fill-opacity:.75;stroke:#2a7fd4;stroke-width:2"; GREY = "fill:#e3e6ea;stroke:#8b949e;stroke-width:1.5"
GUN = "fill:#4d555e"; CAGE = "fill:#fff;stroke:#22262b;stroke-width:2"
def both(f): return f(1) + f(-1)
def sbox(k, x0, x1, *a): return box(*sorted((k * x0, k * x1)), *a)
def nozzle(x, p, r0=.75, r=1.28, l=1.81):
    q = [pt(x - r0, p), pt(x + r0, p), pt(x + r, p - l), pt(x - r, p - l)]; return f'<path d="M{"L".join(f"{a:.1f} {b:.1f}" for a, b in q)}z" style="fill:none;stroke:#8a3fd1;stroke-width:2"/>'
def cage(px, pz, deg):
    a, b = pt(-px, pz); return f'<g transform="translate({a:.1f} {b:.1f}) rotate({-deg})"><rect x="{-2 * K}" y="{-.26 * K:.1f}" width="{2 * K}" height="{.52 * K:.1f}" style="{CAGE}"/><path d="M0 {-.36 * K:.1f}V{.36 * K:.1f}" style="stroke:#d1462f;stroke-width:4"/></g>'
def middle(): a, b = pt(0, 0); return box(-1.86, 1.86, -3.46, -2.9, GREY) + f'<circle cx="{a}" cy="{b}" r="{2.1 * K:.1f}" class="hidden"/><circle cx="{a}" cy="{b}" r="{1.2 * K:.1f}" class="people"/>'
def lance(x, z=.8): return both(lambda k: sbox(k, x - .12, x + .12, z - 2.9, z + 2.9, GUN))
def ship(core, c, p, px, pz, deg, tx, tz, tr, tl):
    r, l = {"spindle": (.83, 3.74), "drum": (1.29, 1.17)}[core]
    return middle() + both(lambda k: sbox(k, 2.15, c, -2.4, max(pz - .15, .9), GREY, 6)) + both(lambda k: nozzle(k * c, p) + sbox(k, c - r, c + r, p, p + l, CORE, 4)) \
        + both(lambda k: sbox(k, tx - tr, tx + tr, tz - tl / 2, tz + tl / 2, TANK, 9)) + cage(px, pz, deg) + lance(c + r + .25)
now = middle() + both(lambda k: sbox(k, 2.15, 3.9, -3.2, 1.75, GREY, 6)) + both(lambda k: nozzle(k * 3.9, -2.45, .3, 1.03, 1.5) + sbox(k, 2.84, 4.96, -2.4, 2.9, CORE, 4) + sbox(k, 2.5, 3.4, -1.79, 1.41, TANK, 9)) + cage(2.25, 1.7, 35) + lance(4.7, 1)
astern = middle() + both(lambda k: sbox(k, 2.15, 3.2, -2.2, 1.45, GREY, 6)) + nozzle(0, -4.57) + box(-1.29, 1.29, -4.57, -3.4, CORE, 4) + box(-1.29, 1.29, -3.4, -2.23, CORE, 4) + both(lambda k: sbox(k, 2.15, 3.05, -1.6, 1.6, TANK, 9)) + cage(2.42, 1.6, 0) + lance(3.4)
def front():      # seen from the front
    s = f'<circle cx="{CX}" cy="{CY}" r="{2.1 * K * .8:.1f}" class="hidden"/><circle cx="{CX}" cy="{CY}" r="{1.2 * K * .8:.1f}" class="people"/>'; k = K * .8
    for v in (1, -1):
        s += f'<rect x="{CX - .5 * k:.1f}" y="{CY + v * 2.9 * k - .75 * k:.1f}" width="{k:.1f}" height="{1.5 * k:.1f}" style="{GREY}"/><circle cx="{CX}" cy="{CY + v * 4.0 * k:.1f}" r="{1.28 * k:.1f}" style="fill:none;stroke:#8a3fd1;stroke-width:2"/><circle cx="{CX}" cy="{CY + v * 4.0 * k:.1f}" r="{.83 * k:.1f}" style="{CORE}"/>'
        for u in (1, -1): s += f'<circle cx="{CX + u * .95 * k:.1f}" cy="{CY + v * 2.65 * k:.1f}" r="{.5 * k:.1f}" style="{TANK}"/>'
        s += f'<path class="hidden" d="M{CX + v * 2.3 * k:.1f} {CY}H{CX + v * 10 * k:.1f}"/><text class="note" x="{CX + v * 6.5 * k:.1f}" y="{CY - 8}" text-anchor="middle">radiator</text>'
    return s
S = {
 "A-spindles": ("Spindles, the boom straight ahead", "A spindle and small nozzle on each arm; the cage lies fore and aft.", "closest to today: turns a little faster, balances better", "the boom's cage can't slant; the arm is new", ship("spindle", 3.8, -1.0, 2.5, 2.0, 0, 2.6, .4, .5, 2.69)),
 "B-spindles-slanted": ("Spindles, the boom slanted 35 degrees", "As Kyle placed the cage. The engines move out to make room for it.", "the boom's place as Kyle marked it", "1.5 m wider; yaws about 10% more slowly", ship("spindle", 4.5, -.8, 2.3, 1.6, 35, 2.6, .4, .5, 2.69)),
 "C-drums": ("Drums on the arms", "Short, fat cores: the engine is 3 m long, not 7.", "most open view; pitches faster; room for a second drum", "1.8 m wider and 3.1 m tall", ship("drum", 4.2, .2, 2.5, 1.4, 0, 2.6, .4, .5, 2.69)),
 "D-over-and-under": ("Over and under, seen from the front", "The spindles go above and below the pod, not beside it.", "nothing at eye level to either side", "the gimbal turns on its side; pitch and yaw swap: full retune", front()),
 "E-one-engine": ("One engine astern", "Two stacked drums and one nozzle behind the pod.", "slimmest; one nozzle on the centreline", "balance 0.9 to 1.3 m behind the pilot, who then feels every turn", astern),
 "0-today": ("Today's Metis, with the carriage", "Purple engine, blue water, dark line gun, white boom cage, red its port.", "known: the autopilot is tuned on it", "7 m engines; the boom's cage runs 0.8 m into one", now),
}
for n, (title, text, plus, minus, shape) in S.items():
    open(f"{here}/1-arrangements/{n}.svg", "w").write(f"<!-- title: {title} -->\n<!-- text: {text} -->\n<!-- plus: {plus} -->\n<!-- minus: {minus} -->\n{shape}\n")
