#!/usr/bin/env python3
"""Draw the new Metis's arrangements to scale (stage 1), each with a hull designed for it, from above and from the front. Layouts from balance.py.
Finished parts are traced from their meshes. Prints what each hull fails to cover or clear. Writes 1-arrangements/<letter>.svg and sheet.svg/.png."""
import html, math, os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here + "/../../../../.claude/skills/part-design/scripts")
from outline import trace, path, curve, sample
from matplotlib.path import Path
K, W, H, CX = 30, 690, 730, 345
L = "stroke-linejoin:round;fill-rule:evenodd"
HULL = f"fill:#dfe5ec;stroke:#3c4a5a;stroke-width:2.2;{L}"; SEAM = "fill:none;stroke:#8492a3;stroke-width:1.3"; PLATE = f"fill:#c3cdd8;stroke:#8492a3;stroke-width:1;{L}"
ENGINE = f"fill:#e3d3f5;stroke:#7a35bd;stroke-width:1.1;{L}"; GUN = f"fill:#59616b;stroke:#22262b;stroke-width:1;{L}"; RING = f"fill:#aab2bb;stroke:#4d555e;stroke-width:1;{L}"
POD = f"fill:#d5efdd;stroke:#2f9a55;stroke-width:1.1;{L}"; RAD = f"fill:#cfeef2;stroke:#2c8f9c;stroke-width:1.1;{L}"; RCS = f"fill:#f5c542;stroke:#8a6a10;stroke-width:1;{L}"
G = "stroke-dasharray:4 2.5;fill-opacity:.3;stroke-width:1.2;" + L; G_ENGINE, G_WATER, G_CAGE = f"fill:#c9a8ee;stroke:#7a35bd;{G}", f"fill:#8fc1f3;stroke:#1f6fc0;{G}", f"fill:#fff;stroke:#d1462f;{G}"

def put(d, style): return f'<path d="{d}" style="{style}"/>'
def part(P, name, view, a, b, style, k=1, deg=0):      # k=-1: mirrored; deg: turned about the axis that points out of the page
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg)); return put(path(trace(name, view), lambda u, w: P(k * (a + u * c + w * s), b - u * s + w * c)), style)
def both(f): return f(1) + f(-1)
def flip(pts, k): return [(k * p[0], *p[1:]) for p in pts]
def capsule(a, b, r, l):      # its long way along b
    return [(a + r * math.cos(t), b + s * (l / 2 - r) + r * math.sin(t)) for s, ts in ((1, range(0, 181, 15)), (-1, range(180, 361, 15))) for t in map(math.radians, ts)]
def disc(a, b, r): return [(a + r * math.cos(t), b + r * math.sin(t)) for t in (i * math.pi / 18 for i in range(36))]
def tilted(px, pz, deg, w=.26, l=2.0):      # the boom's cage on the right arm, port first
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg)); return [(-(px + u * c + v * s), pz + u * s - v * c) for u, v in ((-w, 0), (w, 0), (w, l), (-w, l))]
def check(name, view, hull, inside, ring):
    s = sample(hull); p = Path(s + [s[0]]); near = min(math.hypot(*q) for q in s); miss = [n for n, pts in inside.items() if not all(p.contains_point(q, radius=0.0) for q in pts)]
    print(f"{name:3} {view:6} nearest the pod's middle {near:.2f} m{'  TOO CLOSE' if near < ring else ''}{'  NOT COVERED: ' + ', '.join(miss) if miss else ''}")

def radiators(T, F, rx, rz, ry=.48):
    t = both(lambda k: put(path([[(k * rx, rz - 1.7), (k * (rx + 4.5), rz - 1.7), (k * (rx + 4.5), rz + 1.7), (k * rx, rz + 1.7)]], T), "fill:#dff4f7;fill-opacity:.55;stroke:none") + part(T, "cooling/radiator-struts", "top", rx, rz, RAD, k) + part(T, "cooling/droplet-collector", "top", rx + 4.5, rz, RAD, k) + part(T, "cooling/droplet-emitter", "top", rx, rz, RAD, k))
    return t, both(lambda k: put(path([[(k * rx, ry - .035), (k * (rx + 4.5), ry - .035), (k * (rx + 4.5), ry + .035), (k * rx, ry + .035)]], F), RAD) + part(F, "cooling/droplet-emitter", "front", rx, ry, RAD, k) + part(F, "cooling/droplet-collector", "front", rx + 4.5, ry, RAD, k))
def pod(T, F):
    t = part(T, "cockpit/gimbal/outer-ring", "top", 0, 0, RING) + part(T, "cockpit/gimbal/yaw-yoke", "top", 0, 0, RING) + part(T, "cockpit/gimbal/pod", "top", 0, 0, POD) + both(lambda k: part(T, "weapons/plasma-claw", "top", .5, .3, GUN, k))
    f = part(F, "cockpit/gimbal/outer-ring", "front", 0, 0, RING) + part(F, "cockpit/gimbal/yaw-yoke", "front", 0, 0, RING) + part(F, "cockpit/gimbal/pod", "front", 0, 0, POD) + both(lambda k: part(F, "weapons/plasma-claw", "front", .5, -.98, GUN, k))
    return t, f
def sight(T, F, front=True):
    t = part(T, "cockpit/gimbal/sight-ring", "top", 0, -3.15, RING) + both(lambda k: part(T, "rcs/reaction-pod", "top", 1.7, -3.25, RCS, k)); return t, part(F, "cockpit/gimbal/sight-ring", "front", 0, 0, RING)
def places(dz, front): return (lambda x, z: (CX + x * K, 40 + (z + dz) * K)), (lambda x, y: (CX + x * K, front - y * K))

def ship(n, core, c, p, cage, tank, top, front, seams, fseams, plates, prow, gun, rad, dz=5.4, fy=495):
    """top, front: the left half's hull outline. seams, plates: lines and panels on it. The right half is its mirror, but for the boom's door."""
    T, F = places(dz, fy); r, l, cy = {"spindle": (.83, 3.74, 0), "drum": (1.29, 1.17, 0)}[core]; tx, tz, tr, tl = tank; ty = .30 + tr
    rt, rf = radiators(T, F, *rad); pt, pf = pod(T, F); st, sf = sight(T, F); cg = tilted(*cage); gx, gy, gz = gun
    t = rt + both(lambda k: part(T, "fusion/nozzle-small", "top", c, p, ENGINE, k) + part(T, "weapons/coil-lance", "top", gx, gz, GUN, k)) + both(lambda k: part(T, "cockpit/gimbal/yoke-post", "top", 2.55, 0, RING, k)) + st
    t += both(lambda k: put(curve(flip(top, k), T), HULL) + "".join(put(curve(flip(q, k), T), PLATE) for q in plates) + "".join(put(curve(flip(q, k), T, False), SEAM) for q in seams))
    t += both(lambda k: part(T, f"fusion/{core}-core", "top", c, p, G_ENGINE, k) + put(path([flip(capsule(tx, tz, tr, tl), k)], T), G_WATER)) + put(path([cg], T), G_CAGE)
    a, b = cg[0], cg[1]; t += '<path d="M%.1f %.1fL%.1f %.1f" style="stroke:#d1462f;stroke-width:5"/>' % (*T(*a), *T(*b)) + both(lambda k: part(T, "rcs/reaction-pod", "top", prow[0], prow[1], RCS, k)) + pt
    f = both(lambda k: part(F, "fusion/nozzle-small", "front", c, 0, ENGINE, k)) + sf + rf + both(lambda k: part(F, "weapons/coil-lance", "front", gx, gy, GUN, k)) + both(lambda k: part(F, "cockpit/gimbal/yoke-post", "front", 2.55, 0, RING, k))
    f += both(lambda k: put(curve(flip(front, k), F), HULL) + "".join(put(curve(flip(q, k), F, False), SEAM) for q in fseams) + part(F, f"fusion/{core}-core", "front", c, 0, G_ENGINE, k) + "".join(put(path([disc(k * tx, s * ty, tr)], F), G_WATER) for s in (1, -1)))
    f += put(path([[(-cage[0] - .26, -.26), (-cage[0] + .26, -.26), (-cage[0] + .26, .26), (-cage[0] - .26, .26)]], F), "fill:#fbe3df;stroke:#d1462f;stroke-width:2.4") + both(lambda k: part(F, "rcs/reaction-pod", "front", prow[0], 0, RCS, k)) + pf
    corebox = [(c - r, p), (c + r, p), (c + r, p + l), (c - r, p + l)]
    check(n, "above", top, {"core": corebox, "tanks": capsule(tx, tz, tr, tl), "boom cage": [(-x, z) for x, z in cg]}, 1.95)
    yy = {"spindle": .83, "drum": 1.45}[core]
    check(n, "front", front, {"core": [(c + r * math.cos(i * math.pi / 12), yy * math.sin(i * math.pi / 12)) for i in range(24)], "tanks": disc(tx, ty, tr) + disc(tx, -ty, tr), "boom cage": [(cage[0] + cage[1] * math.tan(math.radians(cage[2])) + u, v) for u in (-.26, .26) for v in (-.26, .26)]}, 2.13)
    return t + f

TANK = (2.6, .4, .5, 2.69)
IN = [(2.0, 1.0), (2.02, 0), (1.93, -.9), (1.72, -1.75), (1.35, -2.45), (1.0, -2.85, "c"), (1.2, -3.55, "c")]      # the inner edge wraps the rings, then takes hold of the sight ring
INF = [(2.22, 0), (2.12, .55), (1.96, 1.05)]      # the same face from the front: hollow, so the rings turn inside it
def A():      # mandibles: each side one tapering shell, engine outside, boom inside, drawn to a point past the engine's nose
    top = [(1.93, 2.02, "c")] + IN + [(1.85, -3.45), (2.3, -2.75), (2.62, -1.9), (2.86, -1.12, "c"), (4.74, -1.12, "c"), (4.88, -.1), (4.9, 1.1), (4.88, 2.2), (4.6, 3.05), (3.72, 4.0, "c"), (3.2, 3.4), (2.88, 2.8), (2.72, 2.05, "c")]
    up = [(1.72, 1.52, "c"), (2.3, 1.5), (2.95, 1.36), (3.7, 1.05), (4.4, .82), (5.0, .42, "c")]
    front = INF + up + [(4.82, -.1), (4.62, -.62), (3.9, -1.0), (2.95, -1.36), (2.3, -1.5), (1.72, -1.52, "c"), (1.96, -1.05), (2.12, -.55)]
    return ship("A", "spindle", 3.8, -1.0, (2.3, 1.85, 10), TANK, top, front, [[(1.3, -3.2), (2.0, -2.5), (2.75, -1.1), (3.2, .6), (3.4, 2.2), (3.72, 3.95)], [(2.02, 1.35), (2.5, 1.45), (3.28, 1.4)], [(3.36, 1.9), (4.1, 1.95), (4.84, 1.75)]],
                [[(2.35, 1.48), (2.9, .75), (3.0, 0), (2.9, -.75), (2.35, -1.48)]], [[(3.55, -.75, "c"), (4.55, -.75, "c"), (4.65, .3), (4.6, 1.3, "c"), (3.7, 1.3, "c"), (3.68, .3)]], (3.72, 4.05), (5.02, -.55, .7), (5.0, .8))
def B():      # manta: a broad wing root carries the engines out, the boom's bay runs through it
    top = [(1.93, 1.5, "c")] + IN + [(2.0, -3.45), (2.75, -2.95), (3.2, -2.1), (3.55, -.95, "c"), (5.45, -.95, "c"), (5.6, 0), (5.62, 1.2), (5.5, 2.4), (5.25, 3.25), (4.42, 4.1, "c"), (3.85, 3.55), (3.5, 3.05), (3.2, 2.4), (2.72, 1.9, "c")]
    front = INF + [(1.72, 1.52, "c"), (2.3, 1.5), (2.95, 1.34), (3.6, .98), (4.5, .98), (5.2, .8), (5.72, .42, "c"), (5.55, -.1), (5.3, -.65), (4.5, -.98), (3.6, -.98), (2.95, -1.34), (2.3, -1.5), (1.72, -1.52, "c"), (1.96, -1.05), (2.12, -.55)]
    return ship("B", "spindle", 4.5, -.8, (2.32, 1.62, 35), TANK, top, front, [[(1.3, -3.2), (2.4, -2.6), (3.35, -1.0), (3.6, .6), (3.75, 2.2), (4.42, 4.05)], [(2.02, .9), (2.9, 1.2), (3.66, 1.3)], [(3.75, 2.0), (4.6, 2.05), (5.54, 1.85)]],
                [[(2.35, 1.48), (2.95, .75), (3.25, 0), (2.95, -.75), (2.35, -1.48)]], [[(4.25, -.55, "c"), (5.25, -.55, "c"), (5.35, .5), (5.3, 1.5, "c"), (4.4, 1.5, "c"), (4.38, .5)]], (4.42, 4.15), (5.75, -.55, .7), (5.72, .8))
def C():      # pauldrons: round shoulders over the drums, and nothing ahead of them
    top = [(2.1, 1.86, "c")] + IN + [(1.8, -3.4), (2.2, -2.7), (2.5, -1.9), (2.95, -.98), (3.16, -.45), (3.16, .02, "c"), (5.6, .02, "c"), (5.78, .7), (5.62, 1.5), (5.05, 2.1), (4.2, 2.35), (3.45, 2.2), (2.95, 1.9, "c")]
    front = INF + [(1.72, 1.52, "c"), (2.3, 1.55), (3.1, 1.68), (4.2, 1.82), (5.0, 1.52), (5.55, .95), (5.86, .42, "c"), (5.75, -.2), (5.45, -.9), (4.95, -1.42), (4.2, -1.62), (3.1, -1.55), (2.3, -1.5), (1.72, -1.52, "c"), (1.96, -1.05), (2.12, -.55)]
    return ship("C", "drum", 4.2, .2, (2.5, 1.85, 0), TANK, top, front, [[(1.3, -3.2), (2.1, -2.2), (2.75, -.5), (3.0, .8), (3.3, 1.9)], [(3.05, 1.2), (4.2, 1.55), (5.65, 1.2)]],
                [[(2.35, 1.5), (2.85, .8), (3.0, 0), (2.85, -.8), (2.35, -1.48)]], [disc(4.2, .8, .55)], (4.2, 2.4), (6.0, -.6, .7), (5.86, .2))
def E():      # comet: one body, a fork ahead for the pod and a tapering tail round the engine
    T, F = places(6.7, 535); tx, tz, tr, tl = 2.6, 0, .45, 3.2; ty = .75; rt, rf = radiators(T, F, 3.42, 0); pt, pf = pod(T, F); st, sf = sight(T, F)
    half = [(.9, -2.12), (1.55, -1.62), (1.92, -.85), (2.02, 0), (1.98, 1.0), (2.05, 1.85, "c"), (3.0, 1.85, "c"), (3.3, .8), (3.34, -.5), (3.1, -1.7), (2.55, -2.7), (1.95, -3.5), (1.6, -4.2), (1.42, -4.72, "c")]
    top = [(0, -2.28)] + half + flip(half[::-1], -1); front = INF + [(1.75, 1.4, "c"), (2.5, 1.36), (3.05, 1.0), (3.44, .42, "c"), (3.3, -.1), (3.05, -1.0), (2.5, -1.36), (1.75, -1.4, "c"), (1.96, -1.05), (2.12, -.55)]
    cg = tilted(2.42, 1.84, 0); gun = lambda P, v, b: both(lambda k: part(P, "weapons/coil-lance", v, 3.62, b, GUN, k))
    t = rt + part(T, "fusion/nozzle-small", "top", 0, -4.57, ENGINE) + gun(T, "top", .8) + both(lambda k: part(T, "cockpit/gimbal/yoke-post", "top", 2.55, 0, RING, k)) + put(curve(top, T), HULL)
    t += both(lambda k: "".join(put(curve(flip(q, k), T, False), SEAM) for q in ([(1.2, -4.6), (1.55, -3.4), (2.35, -2.0), (2.75, -.4), (2.6, 1.8)], [(2.02, 1.2), (2.6, 1.3), (3.22, 1.15)]))) + put(curve([(-1.55, -2.62, "c"), (0, -2.75), (1.55, -2.62, "c"), (1.2, -3.0), (0, -3.1), (-1.2, -3.0)], T), PLATE)
    t += part(T, "fusion/drum-core", "top", 0, -4.57, G_ENGINE) + part(T, "fusion/drum-core", "top", 0, -3.4, G_ENGINE) + both(lambda k: put(path([flip(capsule(tx, tz, tr, tl), k)], T), G_WATER)) + put(path([cg], T), G_CAGE) + '<path d="M%.1f %.1fL%.1f %.1f" style="stroke:#d1462f;stroke-width:5"/>' % (*T(*cg[0]), *T(*cg[1])) + st + both(lambda k: part(T, "rcs/reaction-pod", "top", 3.0, 1.85, RCS, k)) + pt
    f = put(curve([(0, 1.95), (1.4, 1.5), (2.0, .6), (2.05, 0), (2.0, -.6), (1.4, -1.5), (0, -1.8), (-1.4, -1.5), (-2.0, -.6), (-2.05, 0), (-2.0, .6), (-1.4, 1.5)], F), HULL) + sf + part(F, "fusion/drum-core", "front", 0, 0, G_ENGINE) + rf + gun(F, "front", -.55) + both(lambda k: part(F, "cockpit/gimbal/yoke-post", "front", 2.55, 0, RING, k) + put(curve(flip(front, k), F), HULL) + "".join(put(path([disc(k * tx, s * ty, tr)], F), G_WATER) for s in (1, -1)))
    f += put(path([[(-2.68, -.26), (-2.16, -.26), (-2.16, .26), (-2.68, .26)]], F), "fill:#fbe3df;stroke:#d1462f;stroke-width:2.4") + both(lambda k: part(F, "rcs/reaction-pod", "front", 3.0, 0, RCS, k)) + pf
    check("E", "above", top, {"cores": [(u, z) for u in (-1.29, 1.29) for z in (-4.57, -2.3)], "tanks": capsule(tx, tz, tr, tl), "boom cage": cg}, 1.95); check("E", "front", front, {"tanks": disc(tx, ty, tr) + disc(tx, -ty, tr)}, 2.13); return t + f
def D():      # clam: a crown over the pod and a keel under it, from the side and from the front
    S = lambda z, y: (70 + (z + 3.5) * K, 350 - y * K); F = lambda x, y: (CX + 160 + x * K, 350 - y * K)
    side = [(2.05, 1.55, "c"), (1.2, 1.42), (0, 1.36), (-1.2, 1.42), (-2.3, 1.55), (-2.95, 1.72, "c"), (-3.45, 2.15, "c"), (-2.7, 2.42), (-1.9, 2.72), (-1.12, 3.08, "c"), (-1.12, 4.95, "c"), (0, 5.02), (1.3, 4.98), (2.4, 4.86), (3.2, 4.4), (3.8, 3.72, "c"), (3.0, 3.25), (2.15, 3.0, "c"), (2.08, 2.25, "c")]
    crown = [(1.95, 1.3, "c"), (1.62, 1.66), (.9, 2.1), (0, 2.27), (-.9, 2.1), (-1.62, 1.66), (-1.95, 1.3, "c"), (-1.98, 2.1), (-1.72, 3.0), (-1.18, 3.75), (-.98, 4.4), (-.55, 4.9), (0, 5.02), (.55, 4.9), (.98, 4.4), (1.18, 3.75), (1.72, 3.0), (1.98, 2.1)]
    s = part(S, "cockpit/gimbal/sight-ring", "side", -3.15, 0, RING); f = part(F, "cockpit/gimbal/sight-ring", "front", 0, 0, RING)
    for v in (1, -1):      # the radiators stand on the hull past the engines, as they do today, so the whole ship is on one axis
        up = lambda P, name, y, view, a=.8, v=v: put(path(trace(name, view), (lambda u, w: P(a + w, v * (y + u))) if view == "top" else (lambda u, w: P(w, v * (y + u)))), RAD)
        s += put(path([[(z, v * y) for z, y in ((-.9, 5.05), (2.5, 5.05), (2.5, 9.55), (-.9, 9.55))]], S), "fill:#dff4f7;fill-opacity:.55;stroke:none") + up(S, "cooling/radiator-struts", 5.05, "top") + up(S, "cooling/droplet-emitter", 5.05, "top") + up(S, "cooling/droplet-collector", 9.55, "top")
        f += put(path([[(x, v * y) for x, y in ((-.035, 5.05), (.035, 5.05), (.035, 9.55), (-.035, 9.55))]], F), RAD) + up(F, "cooling/droplet-emitter", 5.05, "front") + up(F, "cooling/droplet-collector", 9.55, "front")
        s += "".join(put(path(trace(nm, "side"), lambda u, w, v=v: S(-1.0 + u, v * (4.0 + w))), ENGINE) for nm in ("fusion/nozzle-small",)) + put(curve([(q[0], v * q[1], *q[2:]) for q in side], S), HULL) + put(curve([(-3.2, v * 2.05), (-1.6, v * 2.55), (.4, v * 2.85), (2.2, v * 3.1), (3.75, v * 3.7)], S, False), SEAM) + put(curve([(1.75, v * 1.5), (1.95, v * 3.2), (1.6, v * 4.93)], S, False), SEAM)
        s += put(path(trace("fusion/spindle-core", "side"), lambda u, w, v=v: S(-1.0 + u, v * (4.0 + w))), G_ENGINE) + put(path([[(z, y) for y, z in capsule(v * 2.65, .4, .5, 2.69)]], S), G_WATER)
        s += "".join(part(S, "rcs/reaction-pod", "side", z, v * y, RCS) for z, y in ((3.8, 3.72), (-3.4, 2.15)))
        f += part(F, "fusion/nozzle-small", "front", 0, v * 4.0, ENGINE) + put(curve([(q[0], v * q[1], *q[2:]) for q in crown], F), HULL) + put(curve([(-1.8, v * 1.9), (0, v * 3.05), (1.8, v * 1.9)], F, False), SEAM) + part(F, "fusion/spindle-core", "front", 0, v * 4.0, G_ENGINE)
        f += both(lambda k: put(path([disc(k * .95, v * 2.65, .5)], F), G_WATER)) + part(F, "rcs/reaction-pod", "front", 0, v * 3.72, RCS)
    s += put(path([[(2.0, 2.34), (2.0, 2.86), (0, 2.86), (0, 2.34)]], S), G_CAGE) + '<path d="M%.1f %.1fL%.1f %.1f" style="stroke:#d1462f;stroke-width:5"/>' % (*S(2.0, 2.3), *S(2.0, 2.9)) + put(path(trace("weapons/coil-lance", "side"), lambda u, w: S(.7 + u, -1.95 + w)), GUN)
    s += part(S, "cockpit/gimbal/outer-ring", "side", 0, 0, RING) + part(S, "cockpit/gimbal/yaw-yoke", "side", 0, 0, RING) + part(S, "cockpit/gimbal/pod", "side", 0, 0, POD) + put(path(trace("weapons/plasma-claw", "side"), lambda u, w: S(.3 + u, -.98 + w)), GUN)
    f += put(path([[(-.26, 2.34), (.26, 2.34), (.26, 2.86), (-.26, 2.86)]], F), "fill:#fbe3df;stroke:#d1462f;stroke-width:2.4") + both(lambda k: part(F, "weapons/coil-lance", "front", 2.3, -1.95, GUN, k)) + pod(F, F)[1]
    check("D", "front", crown, {"tanks": disc(.95, 2.65, .5), "core": disc(0, 4.0, .83), "boom cage": [(.26, 2.34), (.26, 2.86)]}, 2.13); check("D", "side", side, {"core": [(-1, 3.2), (2.7, 3.2), (2.7, 4.6), (-1, 4.8)], "tanks": [(z, y) for y, z in capsule(2.65, .4, .5, 2.69)], "boom cage": [(0, 2.34), (2, 2.34), (2, 2.86)]}, 1.3); return s + f
def today():
    T, F = places(5.4, 495); rt, rf = radiators(T, F, 4.75, 0); pt, pf = pod(T, F); st, sf = sight(T, F); cg = tilted(2.25, 1.7, 35)
    old = lambda P, v, z=0: both(lambda k: part(P, "thruster/magnetic-nozzle", v, 3.9, -2.55 * z, ENGINE, k) + part(P, "thruster/fusion", v, 3.9, 0, ENGINE, k))
    t = rt + both(lambda k: part(T, "metis/crescent-arm", "top", 0, 0, HULL, k)) + old(T, "top", 1) + both(lambda k: part(T, "cockpit/gimbal/yoke-post", "top", 2.55, 0, RING, k) + put(path([flip(capsule(2.95, -.19, .45, 3.2), k)], T), G_WATER) + part(T, "weapons/coil-lance", "top", 4.85, .9, GUN, k) + part(T, "rcs/reaction-pod", "top", 3.9, 3.05, RCS, k)) + put(path([cg], T), G_CAGE) + '<path d="M%.1f %.1fL%.1f %.1f" style="stroke:#d1462f;stroke-width:5"/>' % (*T(*cg[0]), *T(*cg[1])) + st + pt
    f = sf + rf + old(F, "front") + both(lambda k: part(F, "metis/crescent-arm", "front", 0, 0, HULL, k) + part(F, "cockpit/gimbal/yoke-post", "front", 2.55, 0, RING, k) + "".join(put(path([disc(k * 2.95, s * .55, .45)], F), G_WATER) for s in (1, -1)) + part(F, "weapons/coil-lance", "front", 4.85, -.15, GUN, k)) + pf
    return t + f
S = {
 "0-today": ("0. Today's Metis, with the carriage", "For comparison. The carriage's cage runs 0.8 m into the engine.", "known: the autopilot is tuned on it", "the hull is a bracket: engines, tanks and guns hang off it", today),
 "A-mandibles": ("A. Mandibles", "Each side is one shell, drawn to a point past a slim spindle engine. The boom's door is in its inner tip.", "today's width; turns a little faster; tanks and engines covered", "long prows either side of the view; the boom's bay turns only 10 degrees", A),
 "B-manta": ("B. Manta", "A broad wing root carries the spindles out. The boom's bay runs through it at Kyle's 35 degrees.", "the boom where Kyle marked it; room inside for more", "1.5 m wider; yaws about 10% more slowly; the largest hull", B),
 "C-pauldrons": ("C. Pauldrons", "Round shoulders over two short, fat drum engines, with only the guns reaching ahead.", "the most open view; pitches faster", "1.8 m wider, and deep at the shoulders", C),
 "D-clam": ("D. Clam, from the side and the front", "A crown over the pod and a keel under it, each with an engine and, beyond it, a radiator.", "clear to both sides; the most unusual shape", "10 m tall, 19 m with its radiators out; the gimbal turns on its side; the autopilot needs a full retune", D),
 "E-comet": ("E. Comet", "One body: a fork holds the pod, and a tapering tail wraps a single engine.", "the slimmest and simplest hull; one nozzle", "balance 0.9 to 1.3 m behind the pilot, who then feels every turn", E),
}
KEY = [("#dfe5ec", "#3c4a5a", "hull"), ("#c9a8ee", "#7a35bd", "engine"), ("#8fc1f3", "#1f6fc0", "water"), ("#fbe3df", "#d1462f", "boom, stowed"), ("#cfeef2", "#2c8f9c", "radiator"), ("#59616b", "#22262b", "gun"), ("#f5c542", "#8a6a10", "manoeuvring thruster"), ("#d5efdd", "#2f9a55", "pod")]
def sheet():
    os.makedirs(here + "/1-arrangements", exist_ok=True); cells = []
    head = '<style>text{font-family:"Noto Sans",sans-serif;fill:#22262b}</style>'
    for i, (n, (title, text, plus, minus, f)) in enumerate(S.items()):
        lines = "".join(f'<text x="18" y="{H - 62 + 21 * j}" font-size="13.5">{html.escape(s)}</text>' for j, s in enumerate((text, "+ " + plus, "\u2212 " + minus)))
        g = f'<rect width="{W}" height="{H}" rx="8" fill="#fff" stroke="#cfd5db"/>{f()}<text x="18" y="30" font-size="20" font-weight="bold">{html.escape(title)}</text>{lines}'
        open(f"{here}/1-arrangements/{n}.svg", "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">{head}{g}</svg>\n'); cells.append(f'<g transform="translate({20 + i % 2 * (W + 20)} {60 + i // 2 * (H + 20)})">{g}</g>')
    fw, fh = 2 * W + 60, 60 + 3 * (H + 20) + 40; key, x = "", 20
    for a, b, s in KEY: key += f'<rect x="{x}" y="{fh - 34}" width="16" height="16" fill="{a}" stroke="{b}" stroke-width="1.5"/><text x="{x + 23}" y="{fh - 21}" font-size="14">{s}</text>'; x += 60 + 8 * len(s)
    out = here + "/1-arrangements/sheet"
    open(out + ".svg", "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{fw}" height="{fh}" viewBox="0 0 {fw} {fh}">{head}<rect width="{fw}" height="{fh}" fill="#f4f6f8"/><text x="20" y="40" font-size="26" font-weight="bold">A new Metis: five ships, to scale</text><text x="{fw - 20}" y="40" font-size="14" text-anchor="end">above: from above, nose down. below: from the front. dashed: inside the hull</text>{"".join(cells)}{key}</svg>\n')
    for cmd in (["rsvg-convert", "-z", "1.5", "-o", out + ".png", out + ".svg"], ["inkscape", out + ".svg", "-d", "144", "-o", out + ".png"]):
        try: subprocess.run(cmd, check=True, capture_output=True, timeout=60); print(out + ".png"); break
        except (OSError, subprocess.SubprocessError): continue


if __name__ == "__main__":
    sheet()
