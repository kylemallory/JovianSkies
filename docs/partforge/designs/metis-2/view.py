#!/usr/bin/env python3
"""How far round the pilot sees at eye level before the ship gets in the way. Looks out from the pod's middle through a full turn; finished parts are cut from
their meshes, hulls from the sketches' outlines. The pod's own frame and the gimbal rings, which turn with it, are left out. A first look, not a cockpit check."""
import contextlib, io, math, os, sys
sys.dont_write_bytecode = True
import draw as d, draw3, draw4
A = os.path.join(d.here, "../../../../assets/parts")
def mesh(n):
    v, t = [], []
    for l in open(f"{A}/{n}/mesh.obj"):
        w = l.split()
        if w and w[0] == "v": v.append(tuple(map(float, w[1:4])))
        elif w and w[0] == "f":
            f = [int(i.split("/")[0]) - 1 for i in w[1:]]; t += [(f[0], f[i], f[i + 1]) for i in range(1, len(f) - 1)]
    return v, t
def cuts(n, x, y, z, band):      # where the part crosses heights within the band round eye level, as segments (x, z)
    v, t = mesh(n); s = []
    for h in band:
        for q in t:
            p = [(v[i][0] + x, v[i][1] + y - h, v[i][2] + z) for i in q]; e = [(a, b) for a, b in ((p[0], p[1]), (p[1], p[2]), (p[2], p[0])) if (a[1] < 0) != (b[1] < 0)]
            if len(e) == 2: s.append(tuple((a[0] + (b[0] - a[0]) * a[1] / (a[1] - b[1]), a[2] + (b[2] - a[2]) * a[1] / (a[1] - b[1])) for a, b in e))
    return s
def round_view(name, things):      # things: name -> segments for the left side; the ship is the same on the right
    hit = [None] * 1800      # tenths of a degree from straight ahead to straight behind
    for n, segs in things.items():
        for (x0, z0), (x1, z1) in segs:
            for i in range(41):
                x, z = x0 + (x1 - x0) * i / 40, z0 + (z1 - z0) * i / 40; a = math.degrees(math.atan2(abs(x), z)); k = min(1799, int(a * 10)); r = math.hypot(x, z)
                for j in range(max(0, k - 1), min(1800, k + 2)):
                    if hit[j] is None or r < hit[j][0]: hit[j] = (r, n)
    ahead = next(i for i, h in enumerate(hit) if h); aft = next(i for i, h in enumerate(hit[::-1]) if h); open_ = sum(h is None for h in hit)
    print(f"{name:6} ahead {ahead / 5:.0f} deg in all ({hit[ahead][1]}), aft {aft / 5:.0f} ({hit[1799 - aft][1]}), clear altogether {open_ / 5:.0f} of 360")
    return hit
def outline(pts): s = d.sample(pts, n=30); return list(zip(s, s[1:] + s[:1]))
BAND = [0.0]
sight = cuts("cockpit/gimbal/sight-ring", 0, 0, -3.15, BAND) + cuts("rcs/reaction-pod", 1.7, 0, -3.25, BAND)
today = {"hull": cuts("metis/crescent-arm", 0, 0, 0, BAND), "engine": cuts("thruster/fusion", 3.9, 0, 0, BAND), "nozzle": cuts("thruster/magnetic-nozzle", 3.9, 0, -2.55, BAND), "gun": cuts("weapons/coil-lance", 4.85, -.15, .9, BAND), "sight ring": sight}
if __name__ == "__main__": round_view("today", today)
def ship(m, fn, core, c, p):
    got = {}; old = m.ship2
    def grab(core_, c_, p_, port, tz, top, up, seams, rad, gun, tooth, lid): got.update(top=top, gun=gun, tooth=tooth); return ""
    m.ship2 = grab; fn(); m.ship2 = old; g, t = got["gun"], got["tooth"]
    return {"hull": outline(got["top"]), "engine": cuts(f"fusion/{core}-core", c, 0, p, BAND), "nozzle": cuts("fusion/nozzle-small", c, 0, p, BAND), "gun": cuts("weapons/coil-lance", *g, BAND), "thruster": cuts("rcs/reaction-pod", t[0], 0, t[1], BAND), "sight ring": sight}
for n, a in () if __name__ != "__main__" else (("A3", (draw3, draw3.spindles, "spindle", 3.8, -2.0)), ("C3", (draw3, draw3.drums, "drum", 4.3, -.4)), ("A4", (draw4, draw4.spindles, "spindle", 3.8, -2.0))):
    th = ship(*a); round_view(n, th); round_view(n + " no hull", {k: v for k, v in th.items() if k != "hull"})
