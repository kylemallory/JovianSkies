#!/usr/bin/env python3
"""A4, the ship Kyle chose (stage 1, last round): A3 with slimmer arm roots, a closed nose over the engine and the radiators a little further aft.
Writes 4-chosen/sheet.svg and .png, and prints the numbers."""
import html, math, os, subprocess, sys
sys.dont_write_bytecode = True
import draw as d, balance as b
from draw import *
W, H = 900, 700; d.K, d.CX = 41, W / 2
SHOW_E = ENGINE.replace("1.1", "1.5"); SHOW_W = f"fill:#cfe4fa;stroke:#1f6fc0;stroke-width:1.5;{L}"; VIEW = math.degrees(math.atan(math.tan(math.radians(40)) * 16 / 9))      # the screen's edge at the usual zoom (80 degrees, 16:9)
LIFE = f"fill:#ffdcae;fill-opacity:.75;stroke:#c76a12;stroke-width:1.5;{L}"
TIP = [(1.82, 1.12, "c")]; OUT = (2.62, 1.262, "c")      # the inside front edge: in round the rings, and square to the boom's cage, which is turned 10 degrees
AFT = [(1.99, .7), (2.06, .3), (2.06, 0), (1.98, -.85), (1.86, -1.6), (1.62, -2.25), (1.32, -2.8, "c"), (1.38, -3.46, "c")]
LIP = [(1.83, .4, "c"), (2.2, .56), (2.7, .5), (2.9, 0), (2.7, -.5), (2.2, -.56), (1.83, -.4, "c"), (1.82, 0)]      # that edge from the front
def section(up): up = [(2.03, .76, "c")] + up; return [(2.2, 0), (2.15, .4)] + up + [(q[0], -q[1], *q[2:]) for q in up[::-1]] + [(2.15, -.4)]
def height(front, x):      # how high the hull stands at x
    q = [p for p in sample(front, n=40) if p[1] > .05]; return max((p[1] for p in q if abs(p[0] - x) < .03), default=0)
TY = .9; b.CAGE = TY - .5 - .04      # the tanks' middles above and below: 0.14 m clear of the boom's cage each side; balance.py works theirs out from CAGE
clips = [0]
def clipped(shape, region): clips[0] += 1; n = f"c{clips[0]}"; return f'<clipPath id="{n}"><path d="{region}"/></clipPath><g clip-path="url(#{n})">{shape}</g>'

def ship2(core, c, p, port, tz, top, up, seams, rad, gun, tooth, lid):
    T = lambda x, z: (d.CX + x * d.K, 50 + (z + 4.0) * d.K); F = lambda x, y: (d.CX + x * d.K, 495 - y * d.K); r, l = {"spindle": (.83, 3.74), "drum": (1.29, 1.17)}[core]
    rt, rf = radiators(T, F, *rad, 0); pt, pf = pod(T, F); st, sf = sight(T, F); cg = tilted(*port, 10); tank = capsule(2.6, tz, .5, 2.69); front = section(up); tip = up[-1][:2]; gx, gy, gz = gun
    R = 3.35 / math.cos(math.radians(VIEW)); w = math.radians(VIEW); fan = [(0, 0)] + [(R * math.sin(a), R * math.cos(a)) for a in (w * i / 12 for i in range(-12, 13))]
    t = put(path([[(x, min(z, 3.35)) for x, z in fan]], T), "fill:#fff3c4;fill-opacity:.65;stroke:#d9a520;stroke-width:1;stroke-dasharray:5 3") + rt
    t += both(lambda k: part(T, "fusion/nozzle-small", "top", c, p, ENGINE, k) + part(T, f"fusion/{core}-core", "top", c, p, SHOW_E, k) + part(T, "weapons/coil-lance", "top", gx, gz, GUN, k) + part(T, "cockpit/gimbal/yoke-post", "top", 2.55, 0, RING, k)) + st
    t += both(lambda k: put(curve(flip(top, k), T), HULL) + "".join(put(curve(flip(q, k), T, False), SEAM) for q in seams))
    xs = [c - r + 2 * r * i / 200 for i in range(201)]      # where the core stands higher than the hull
    out = [x for x in xs if math.sqrt(max(0, r * r - (x - c) ** 2)) > height(front, x)]; x0, x1 = min(out), max(out)
    t += both(lambda k: clipped(part(T, f"fusion/{core}-core", "top", c, p, SHOW_E, k), curve([(k * x0, lid[0], 'c'), (k * x1, lid[0], 'c'), (k * x1, lid[1], 'c'), (k * x0, lid[1], 'c')], T)) + (put(curve([(k * x0, lid[0], 'c'), (k * x1, lid[0], 'c'), (k * x1, lid[1], 'c'), (k * x0, lid[1], 'c')], T), 'fill:none;stroke:#3c4a5a;stroke-width:1.8') if lid[1] < 5 else '') + put(path([flip(tank, k)], T), SHOW_W) + "".join(put(path([[(k * 2.1, z - .05), (k * 3.1, z - .05), (k * 3.1, z + .05), (k * 2.1, z + .05)]], T), PLATE) for z in (tz - .62, tz + .62)))
    ls = [(-x, z) for x, z in tilted(port[0], port[1] - .06, 10, .25, 1.8)]; t += put(path([ls], T), LIFE + ';stroke-dasharray:4 2.5')
    t += put(path([cg], T), G_CAGE.replace("fill-opacity:.3", "fill-opacity:.15")) + '<path d="M%.1f %.1fL%.1f %.1f" style="stroke:#d1462f;stroke-width:6"/>' % (*T(*cg[0]), *T(*cg[1])) + both(lambda k: part(T, "rcs/reaction-pod", "top", *tooth, RCS, k)) + pt + put(path([disc(0, -.95, .13)], T), LIFE)
    f = both(lambda k: part(F, "fusion/nozzle-small", "front", c, 0, ENGINE, k)) + sf + rf + both(lambda k: part(F, f"fusion/{core}-core", "front", c, 0, SHOW_E, k) + "".join(put(path([disc(k * 2.6, s * TY, .5)], F), SHOW_W) for s in (1, -1)) + part(F, "weapons/coil-lance", "front", gx, gy, GUN, k))
    f += both(lambda k: put(curve(flip(front, k), F), HULL) + put(curve(flip([(2.2, 0), tip], k), F, False), SEAM) + part(F, f"fusion/{core}-core", "front", c, 0, G_ENGINE, k) + "".join(put(path([disc(k * 2.6, s * TY, .5)], F), G_WATER) for s in (1, -1)))
    f += both(lambda k: put(curve(flip(LIP, k), F), HULL)) + put(path([[(port[0] - .25, -.25), (port[0] + .25, -.25), (port[0] + .25, .25), (port[0] - .25, .25)]], F), LIFE)
    f += put(path([[(-port[0] - .26, -.26), (-port[0] + .26, -.26), (-port[0] + .26, .26), (-port[0] - .26, .26)]], F), "fill:#fbe3df;stroke:#d1462f;stroke-width:2.4") + both(lambda k: part(F, "rcs/reaction-pod", "front", tooth[0], 0, RCS, k)) + pf
    check(core, "above", top, {"boom cage": [(-x, z - .01) for x, z in cg], "life support": ls}, 2.04); check(core, "front", front, {}, 2.13)
    parts = b.side(core, c, p, *port, 10, 2.6, tz, .5, gz) + [(300, (2.45, 0, .3), (.5, .5, 1.8), 0, "")]; full, dry = b.total(parts), b.total(parts, 0)
    block = {"hull": min(math.degrees(math.atan2(x, z)) for x, z in sample(top)), "engine": math.degrees(math.atan2(c - r, p + l)), "gun": math.degrees(math.atan2(gx - .1, gz + 3.02)), "thruster": math.degrees(math.atan2(tooth[0] - .16, tooth[1] + .16))}
    print(f"{core}: balance {full[1][2]:+.2f} (sideways {full[1][0]:+.3f}, dry {dry[1][0]:+.3f}) full {dry[1][2]:+.2f} dry, pitch {full[2] / 1e3:.0f} yaw {full[3] / 1e3:.0f} roll {full[4] / 1e3:.0f}; screen edge {VIEW:.0f}; first in view: " + ", ".join(f"{k} {v:.0f}" for k, v in block.items()) + f"; hull {2 * max(q[1] for q in sample(front)):.2f} m tall, bare engine x {x0:.2f}-{x1:.2f}, {2 * (gx + .2):.1f} m wide without radiators")
    return t + f

def spindles():
    top = TIP + AFT + [(1.72, -3.3), (2.05, -2.78), (2.42, -2.36), (2.8, -2.18, "c"), (3.75, -2.1), (4.7, -2.16, "c"), (4.9, -1.2), (4.96, .1), (4.95, 1.2), (4.84, 2.24, "c"), (4.62, 2.24, "c"), (3.9, 1.98), (3.15, 1.72), OUT]
    return ship2("spindle", 3.8, -2.0, (2.3, 1.2), -.12, top, [(2.6, .93), (3.3, 1.0), (4.1, .74), (4.94, .1, "c")], [[(1.45, -3.2), (1.85, -2.62), (2.4, -1.95), (3.3, -1.72), (4.84, -1.72)], [(3.3, -1.7), (3.36, -.3), (3.3, 1.1), (4.9, 1.1)]], (5.04, -.05), (5.06, -.42, -.15), (4.73, 2.3), (-1.98, 1.02))
S2 = [("A4. Mandibles", spindles, "Slimmer arm roots, a closed nose over each engine, and radiators clear of the front thrusters.")]
if __name__ == "__main__":
    cells = "".join(f'<g transform="translate(20 {60 + i * (H + 20)})"><rect width="{W}" height="{H}" rx="8" fill="#fff" stroke="#cfd5db"/>{f()}<text x="18" y="32" font-size="21" font-weight="bold">{html.escape(n)}</text><text x="18" y="{H - 24}" font-size="15">{html.escape(s)}</text></g>' for i, (n, f, s) in enumerate(S2))
    fw, fh = W + 40, 60 + (H + 20) + 40; key, x = "", 20
    for a, e, s in KEY + [("#ffdcae", "#c76a12", "life support"), ("#fff3c4", "#d9a520", "in view")]: key += f'<rect x="{x}" y="{fh - 34}" width="16" height="16" fill="{a}" stroke="{e}" stroke-width="1.5"/><text x="{x + 21}" y="{fh - 21}" font-size="13">{s}</text>'; x += 38 + 6.5 * len(s)
    out = here + "/4-chosen/sheet"
    open(out + ".svg", "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{fw}" height="{fh}" viewBox="0 0 {fw} {fh}"><style>text{{font-family:"Noto Sans",sans-serif;fill:#22262b}}</style><rect width="{fw}" height="{fh}" fill="#f4f6f8"/><text x="20" y="40" font-size="26" font-weight="bold">The new Metis, the chosen ship</text><text x="{fw - 20}" y="40" font-size="14" text-anchor="end">from above, nose down; then from the front. dashed: inside the hull</text>{cells}{key}</svg>\n')
    for cmd in (["rsvg-convert", "-z", "2", "-o", out + ".png", out + ".svg"], ["inkscape", out + ".svg", "-d", "192", "-o", out + ".png"]):
        try: subprocess.run(cmd, check=True, capture_output=True, timeout=60); print(out + ".png"); break
        except (OSError, subprocess.SubprocessError): continue
