#!/usr/bin/env python3
"""Draw the new Metis's arrangements to scale (stage 1), from balance.py's layouts: every finished part in its true outline, traced from its mesh,
and a first idea of a hull as a curve. Then run concept_sheet.py on 1-arrangements."""
import math, os, re, sys
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here + "/../../../../.claude/skills/part-design/scripts")
from outline import trace, path, curve
K, CX, CY = 17.4, 218, 147
def top(x, z): return CX + z * K, CY - x * K      # from above: forward is right, the left arm is up
LINE = "stroke-width:1.2;stroke-linejoin:round;fill-rule:evenodd"
ENGINE = f"fill:#e3d3f5;stroke:#7a35bd;{LINE}"; WATER = f"fill:#cfe4fa;fill-opacity:.8;stroke:#2a7fd4;{LINE}"; GUN = f"fill:#59616b;stroke:#22262b;{LINE}"
RING = f"fill:#aab2bb;stroke:#4d555e;{LINE}"; POD = f"fill:#d5efdd;stroke:#2f9a55;{LINE}"; HULL = "fill:#f3e6cf;stroke:#a8772a;stroke-width:1.6;stroke-linejoin:round"; CAGE = f"fill:#fff;stroke:#22262b;{LINE}"

def part(name, x, y, style, k=1, deg=0, view="top", place=top):      # k=-1 mirrors it to the right side; deg turns it about the upright axis
    a = math.radians(deg)
    return f'<path d="{path(trace(name, view), lambda u, w: place(k * (x + u * math.cos(a) + w * math.sin(a)), y - u * math.sin(a) + w * math.cos(a)))}" style="{style}"/>'
def both(f): return f(1) + f(-1)
def hull(points): return both(lambda k: f'<path d="{curve([(k * p[0], *p[1:]) for p in points], top)}" style="{HULL}"/>')
def tank(x, z, r, l):
    n = [(x + r * math.cos(t), z + s * (l / 2 - r) + r * math.sin(t)) for s, ts in ((1, range(0, 181, 15)), (-1, range(180, 361, 15))) for t in map(math.radians, ts)]
    return both(lambda k: f'<path d="{path([[(k * u, w) for u, w in n]], top)}" style="{WATER}"/>')
def middle(): return part("cockpit/gimbal/sight-ring", 0, -3.15, RING) + part("cockpit/gimbal/outer-ring", 0, 0, RING) + part("cockpit/gimbal/pod", 0, 0, POD) + both(lambda k: part("weapons/plasma-claw", .5, .3, GUN, k))
def guns(x, z): return both(lambda k: part("weapons/coil-lance", x, z, GUN, k))
def cage(px, pz, deg):
    a = math.radians(deg); e = [top(-(px + s * .3 * math.cos(a)), pz + s * .3 * math.sin(a)) for s in (1, -1)]      # the right arm: its port faces ahead and a little inboard
    return part("carriage/small-cage", px, pz, CAGE, -1, -deg) + '<path d="M%.1f %.1fL%.1f %.1f" style="stroke:#d1462f;stroke-width:4"/>' % (*e[0], *e[1])
def engine(core, c, p): return both(lambda k: part("fusion/nozzle-small", c, p, ENGINE, k) + part(f"fusion/{core}-core", c, p, ENGINE, k))
def post(): return both(lambda k: part("cockpit/gimbal/yoke-post", 2.55, 0, RING, k))

now = both(lambda k: part("metis/crescent-arm", 0, 0, HULL, k)) + both(lambda k: part("thruster/fusion", 3.9, 0, ENGINE, k) + part("thruster/magnetic-nozzle", 3.9, -2.55, ENGINE, k)) + post() + tank(2.95, -.19, .45, 3.2) + guns(4.85, .9) + cage(2.25, 1.7, 35) + middle()
IN = [(2.27, .85), (2.3, 0), (2.17, -.95), (1.85, -1.85), (1.35, -2.65), (1.15, -3.0, "corner"), (1.45, -3.5, "corner")]      # the inner edge follows the rings; aft it meets the sight ring
A = hull([(2.0, 1.78, "corner")] + IN + [(2.15, -3.25), (2.6, -2.35), (2.95, -1.35), (3.45, -.75), (3.75, .1), (3.5, 1.05), (2.95, 1.65), (2.62, 1.88, "corner")]) + engine("spindle", 3.8, -1.0) + post() + tank(2.6, .4, .5, 2.69) + guns(4.95, .7) + cage(2.3, 1.8, 10) + middle()
B = hull([(2.02, 1.4, "corner")] + IN + [(2.3, -3.3), (3.0, -2.4), (3.55, -1.3), (4.2, -.6), (4.45, .2), (4.05, 1.05), (3.2, 1.6), (2.56, 1.8, "corner")]) + engine("spindle", 4.5, -.8) + post() + tank(2.6, .4, .5, 2.69) + guns(5.65, .7) + cage(2.3, 1.6, 35) + middle()
C = hull([(2.2, 1.42, "corner")] + IN + [(2.2, -3.25), (2.7, -2.3), (3.0, -1.4), (3.55, -.55), (4.1, .25), (4.05, .95), (3.3, 1.2), (2.82, 1.42, "corner")]) + engine("drum", 4.2, .2) + post() + tank(2.6, .4, .5, 2.69) + guns(5.8, .7) + cage(2.5, 1.4, 0) + middle()
E = hull([(2.12, 1.62, "corner"), (2.27, .85), (2.3, 0), (2.17, -.95), (1.75, -1.85), (1.3, -2.4), (1.25, -4.1), (1.5, -4.5), (2.0, -3.6), (2.75, -2.3), (3.15, -.9), (3.2, .5), (2.72, 1.62, "corner")]) + part("fusion/nozzle-small", 0, -4.57, ENGINE) + part("fusion/drum-core", 0, -4.57, ENGINE) + part("fusion/drum-core", 0, -3.4, ENGINE) \
    + post() + tank(2.6, 0, .45, 3.2) + guns(3.45, .8) + cage(2.42, 1.6, 0) + middle()
def over():      # from the front
    k = 15.6; f = lambda x, y: (CX + x * k, CY - y * k); s = ""
    crown = [(2.0, 1.35, "corner"), (1.6, 1.68), (.9, 2.15), (0, 2.32), (-.9, 2.15), (-1.6, 1.68), (-2.0, 1.35, "corner"), (-1.95, 2.0), (-1.45, 2.9), (-.85, 3.6), (0, 3.75), (.85, 3.6), (1.45, 2.9), (1.95, 2.0)]
    for v in (1, -1):
        g = lambda x, y, v=v: f(x, v * y)
        s += part("fusion/nozzle-small", 0, 4.0, ENGINE, view="front", place=g) + f'<path d="{curve(crown, g)}" style="{HULL}"/>' + part("fusion/spindle-core", 0, 4.0, ENGINE, view="front", place=g)
        for u in (1, -1): s += '<circle cx="%.1f" cy="%.1f" r="%.1f" style="%s"/>' % (*g(u * 1.0, 2.7), .5 * k, WATER)
        s += f'<path class="hidden" d="M{CX + v * 2.4 * k:.1f} {CY}H{CX + v * 10 * k:.1f}"/><text class="note" x="{CX + v * 6.5 * k:.1f}" y="{CY - 8}" text-anchor="middle">radiator</text>'
    return s + part("cockpit/gimbal/outer-ring", 0, 0, RING, view="front", place=f) + part("cockpit/gimbal/pod", 0, 0, POD, view="front", place=f)
S = {
 "0-today": ("Today's Metis, with the carriage", "Tan hull, purple engines, blue water, dark guns, boom cage (red port).", "known: the autopilot is tuned on it", "7 m engines; the boom's cage runs 0.8 m into one", now),
 "A-spindles": ("Spindles, the boom turned 10 degrees", "A spindle and small nozzle each side; the cage fits beside one.", "closest to today: turns a little faster, balances better", "the boom turns only 10 degrees, not 35", A),
 "B-spindles-slanted": ("Spindles, the boom slanted 35 degrees", "As Kyle placed the cage. The engines move out to make room for it.", "the boom's place as Kyle marked it", "1.5 m wider; yaws about 10% more slowly", B),
 "C-drums": ("Drums at the sides", "Short, fat cores: the engine is 3 m long, not 7.", "most open view; pitches faster; room for a second drum", "1.8 m wider and 3.1 m tall", C),
 "D-over-and-under": ("Over and under, seen from the front", "The spindles go above and below the pod, not beside it.", "nothing at eye level to either side", "the gimbal turns on its side; pitch and yaw swap: full retune", over()),
 "E-one-engine": ("One engine astern", "Two stacked drums and one nozzle behind the pod.", "slimmest; one nozzle on the centreline", "balance 0.9 to 1.3 m behind the pilot, who then feels every turn", E),
}
EDGE = "fill:none;stroke:#a8772a;stroke-width:1.6;stroke-dasharray:5 3"
for n, (title, text, plus, minus, shape) in S.items():
    shape += "".join(p.replace(HULL, EDGE) for p in re.findall(r"<path [^>]*/>", shape) if HULL in p)      # the hull's edge again, over what covers it
    open(f"{here}/1-arrangements/{n}.svg", "w").write(f"<!-- title: {title} -->\n<!-- text: {text} -->\n<!-- plus: {plus} -->\n<!-- minus: {minus} -->\n{shape}\n")
