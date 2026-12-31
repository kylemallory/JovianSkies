#!/usr/bin/env python3
"""Mass, balance, turning and clearance of the new Metis's arrangements, worked out as the game does (ShipSpecBuild.cpp): each part a solid box at
its middle, water as cylinders, the pod and its rings on the gimbal (mass, but no turning inertia). Metres, kilograms. x is out along the left arm;
everything is mirrored to the right one except the boom. Blocks are boxes and rounds, so clearances are a first look, not a check."""
import itertools, math
RING, CAGE, LONG = 2.15, 0.26, 2.0      # the gimbal rings' sweep with a little room; the boom cage's half width; its length

def total(parts, water=1.0):   # parts: (mass, (x, y, z), (sx, sy, sz), both sides?, kind)
    el = []
    for m, p, s, both, kind in parts:
        if kind == "water": m *= water
        for k in ((1, -1) if both else (1,)): el.append((m, (p[0] * k, p[1], p[2]), s, kind))
    M = sum(e[0] for e in el); c = [sum(e[0] * e[1][i] for e in el) / M for i in range(3)]
    rigid = [e for e in el if e[3] != "pod"]
    def I(a):
        u, v = (a + 1) % 3, (a + 2) % 3
        return sum(m * ((p[u] - c[u]) ** 2 + (p[v] - c[v]) ** 2 + (s[u] ** 2 + s[v] ** 2) / 12) for m, p, s, k in rigid)
    return M, c, I(0), I(1), I(2)

def fixed():   # what every arrangement keeps
    return [(400, (0, 0, 0), (4, 4, .3), 0, "pod"), (250, (0, 0, -.9), (.6, 3.5, 1.7), 0, "pod"), (1900, (0, 0, 0), (2.4, 2.4, 2.4), 0, "pod"), (600, (0, 0, 0), (2, 2, 2), 0, "pod"),
            (180, (0, -1, .9), (1, .2, 1.8), 0, "pod"), (900, (0, 0, -3.1), (3.7, 3.7, .8), 0, "")]
def tank_len(r): return (1.85 - 4 / 3 * math.pi * r ** 3) / (math.pi * r * r) + 2 * r      # overall, for 1,850 kg of water with round ends
def tanks(x, y, z, r=.45):
    s = (2 * r, 2 * r, tank_len(r)); return [(120, (x, k * y, z), s, 1, "") for k in (1, -1)] + [(1850, (x, k * y, z), s, 1, "water") for k in (1, -1)]
def boom(x, z, a): return [(97, (-(x + math.sin(a)), 0, z - math.cos(a)), (.5, .5, 2), 0, "")]

def today():
    return fixed() + tanks(2.95, .55, -.19) + [(950, (3.02, 0, -.88), (3.4, .8, 5.3), 1, ""), (1900, (3.9, 0, .25), (2.1, 2.1, 5.3), 1, ""), (650, (3.9, 0, -3.2), (2, 2, 1.5), 1, ""),
            (45, (3.9, 0, 3.05), (.3, .3, .3), 1, ""), (45, (1.7, 0, -3.25), (.3, .3, .3), 1, ""), (750, (4.7, -.15, 1.0), (.7, .54, 5.9), 1, ""), (440, (4.76, .48, 0), (.2, .1, 3.5), 1, ""),
            (60, (2.3, 0, 0), (.8, 1, 1.2), 1, ""), (60, (-2.75, 1.25, .6), (.2, .3, 1.6), 0, "")]

CORES = {"spindle": (1900, .83, 3.74, 1.9), "drum": (1900, 1.29, 1.17, .58)}     # mass, radius, length, middle ahead of its port
def side(core, c, p, px, pz, deg, tx, tz, tr, lz):
    """One core and a small nozzle at x = c with the port at z = p; the boom's port at (px, pz), its cage turned deg out."""
    m, r, l, mid = CORES[core]; a = math.radians(deg)
    lance = c + r + .25
    return fixed() + tanks(tx, CAGE + .04 + tr, tz, tr) + [(950, (tx + .3, 0, -.6), (1.6, .8, 5.0), 1, ""), (m, (c, 0, p + mid), (2 * r, 2 * r, l), 1, ""), (650, (c, 0, p - .87), (2.56, 2.56, 1.88), 1, ""),
            (45, (c if core == "spindle" else px, 0, max(pz, p + l) + .1), (.3, .3, .3), 1, ""), (45, (1.7, 0, -3.25), (.3, .3, .3), 1, ""), (750, (lance, -.15, lz), (.7, .54, 5.9), 1, ""),
            (440, (lance, .48, 0), (.2, .1, 3.5), 1, ""), (60, (2.3, 0, 0), (.8, 1, 1.2), 1, "")] + boom(px, pz, a)
def clear(core, c, p, px, pz, deg, tx, tz, tr):     # the smallest gap, m: cage and tanks to the rings, the core and the nozzle
    m, r, l, mid = CORES[core]; a = math.radians(deg); g = []
    for i in range(21):
        for k in (-1, 1):      # the cage's two long edges
            t = LONG * i / 20; x = px + t * math.sin(a) + k * CAGE * math.cos(a); z = pz - t * math.cos(a) + k * CAGE * math.sin(a)
            g.append(math.hypot(x, z) - RING); 
            for R, a0, a1 in ((r, p, p + l), (1.28, p - 1.81, p)): dx, dz = c - R - x, max(a0 - z, z - a1); g.append(max(dx, dz) if dx < 0 or dz < 0 else math.hypot(dx, dz))
    ty, h = CAGE + .04 + tr, tank_len(tr) / 2; g.append(math.hypot(tx, ty) - tr - RING)
    for R, a0, a1 in ((r, p, p + l), (1.28, p - 1.81, p)):
        g.append(max(math.hypot(c - tx, ty) - tr - R, a0 - (tz + h), (tz - h) - a1))
    return min(g)
def view(points): return min(math.degrees(math.atan2(x, z)) for x, z in points)

def report(name, parts, front):
    M, c, ix, iy, iz = total(parts); d = total(parts, 0)
    print(f"{name:30} {M / 1000:5.1f} t full  balance {c[2]:+.2f} full {d[1][2]:+.2f} dry (x {c[0]:+.3f})  pitch {ix / 1e3:5.0f}  yaw {iy / 1e3:5.0f}  roll {iz / 1e3:5.0f} t m2  open ahead {view(front):3.0f} deg each side")

TANKS = [(x, z, r) for r in (.45, .5, .6) for x in (2.4, 2.5, 2.6, 2.8) for z in (0, .2, .4)]
def best(core, degs):
    out = []
    for deg, c, px, pz in itertools.product(degs, [3.5 + .15 * i for i in range(12)], [2.3, 2.42, 2.5], [1.4 + .2 * i for i in range(9)]):
        for p in [-3.2 + .2 * i for i in range(18)]:
            for tx, tz, tr in TANKS:
                if clear(core, c, p, px, pz, deg, tx, tz, tr) < .02: continue
                parts = side(core, c, p, px, pz, deg, tx, tz, tr, .8); M, cm, ix, iy, iz = total(parts, 0)
                if abs(cm[2]) > .36: continue      # today's is 0.35 m behind the pod
                r, l = CORES[core][1:3]; v = view([(px - CAGE, pz), (c - r, p + l), (c + r - .1, 3.8)])
                out.append((iy / 1e3 + ix / 1e3 - 4 * v + 200 * abs(cm[2]), deg, c, p, px, pz, tx, tz, tr))
    return min(out) if out else None

if __name__ == "__main__":
    report("today", today(), [(2.13, 1.75), (4.36, 3.92), (3.75, 3.21)])
    import multiprocessing
    cases = [("spindle", [0]), ("spindle", [10]), ("spindle", [15]), ("spindle", [35]), ("drum", [0]), ("drum", [35])]
    with multiprocessing.Pool(6) as pool: found = pool.starmap(best, cases)
    for (core, degs), b in zip(cases, found):
        if not b: print(f"{core}, cage at {degs[0]}: no layout both balances and clears"); continue
        _, deg, c, p, px, pz, tx, tz, tr = b; r, l = CORES[core][1:3]
        report(f"{core}, cage at {deg}", side(core, c, p, px, pz, deg, tx, tz, tr, .8), [(px - CAGE, pz), (c - r, p + l), (c + r - .1, 3.8)])
        print(f"{'':30} core at x {c:.1f}, port z {p:.1f}, front {p + l:.1f}; nozzle ends {p - 1.81:.1f}; boom port ({px:.2f}, {pz:.1f}); tanks {2 * tr:.1f} x {tank_len(tr):.2f} at x {tx:.2f} z {tz:.1f}; gap {clear(core, c, p, px, pz, deg, tx, tz, tr):.2f}; {2 * (c + r + .4):.1f} m wide without radiators")
    # One engine on the centreline: two drums and one nozzle behind the rings
    p = [e for e in fixed()] + tanks(2.6, .75, 0) + [(950, (2.9, 0, 0), (1.6, .8, 4), 1, ""), (3800, (0, 0, -3.4), (2.6, 2.6, 2.3), 0, ""), (650, (0, 0, -5.4), (2.56, 2.56, 1.88), 0, ""),
         (45, (2.6, 0, 1.9), (.3,) * 3, 1, ""), (45, (1.7, 0, -3.25), (.3,) * 3, 1, ""), (750, (3.4, -.15, .8), (.7, .54, 5.9), 1, ""), (440, (3.4, .48, 0), (.2, .1, 3.5), 1, ""), (60, (2.3, 0, 0), (.8, 1, 1.2), 1, "")] + boom(2.42, 1.6, 0)
    report("one engine astern", p, [(2.16, 1.6), (3.1, 3.8)])
