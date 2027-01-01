#!/usr/bin/env python3
"""Checks of the mockup, from the built meshes: the gaps between its pieces, how far round the pilot sees at eye level, and the balance with the shield.
usage: check.py <folder make.py wrote> [gaps | view | balance | armour]      with none named, all four side by side"""
import math, os, subprocess, sys
import numpy as np
from scipy.spatial import cKDTree
sys.dont_write_bytecode = True
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here + "/.."); out = os.path.abspath(sys.argv[1]); A = here + "/../../../../../assets/parts"
if len(sys.argv) < 3:
    for p in [subprocess.Popen([sys.executable, "-B", __file__, out, k]) for k in ("gaps", "view", "balance", "armour")]: p.wait()
    sys.exit()
what = sys.argv[2]
def mesh(n):
    v, t = [], []; f = f"{out}/parts/{n}/mesh.obj"
    for l in open(f if os.path.exists(f) else f"{A}/{n}/mesh.obj"):
        w = l.split()
        if w and w[0] == "v": v.append([float(q) for q in w[1:4]])
        elif w and w[0] == "f": i = [int(q.split("/")[0]) - 1 for q in w[1:]]; t += [(i[0], i[k], i[k + 1]) for k in range(1, len(i) - 1)]
    return np.array(v), np.array(t)
def cloud(n, pos=(0, 0, 0), deg=0, mirror=False, step=.03):      # points all over a part's surface, at most a step apart
    v, t = mesh(n); a = math.radians(deg); v = v @ np.array([[math.cos(a), 0, -math.sin(a)], [0, 1, 0], [math.sin(a), 0, math.cos(a)]]) + pos
    if mirror: v = v * [-1, 1, 1]
    p, q, r = (v[t[:, i]] for i in range(3)); area = np.linalg.norm(np.cross(q - p, r - p), axis=1) / 2; rng = np.random.default_rng(1)
    k = rng.choice(len(t), int(area.sum() / (step / 2) ** 2) + 1, p=area / area.sum()); u = rng.random((len(k), 2)); over = u.sum(1) > 1; u[over] = 1 - u[over]
    P = [v, p[k] + u[:, :1] * (q - p)[k] + u[:, 1:] * (r - p)[k]]      # scattered evenly by area, then every edge
    for a_, b_ in ((p, q), (q, r), (r, p)):
        n = np.maximum(1, (np.linalg.norm(b_ - a_, axis=1) / (step / 2)).astype(int)); w = np.repeat(np.arange(len(n)), n); s = np.concatenate([np.arange(m) / m for m in n]); P.append(a_[w] + s[:, None] * (b_ - a_)[w])
    return np.concatenate(P)
from make import E, EZ, TZ, TOOTH      # everything on the left arm; the boom's cage is mirrored over from the right one
if what == "gaps":
    c = {"hull": cloud("concept/metis-arm"), "boom arm": cloud("concept/metis-arm-boom"), "engine": cloud("fusion/spindle-core", (E, 0, EZ)), "nozzle": cloud("fusion/nozzle-small", (E, 0, EZ)), "shield": cloud("concept/metis-shield", (E, 0, 0)), "upper tank": cloud("concept/metis-tank", (2.6, .9, TZ)),
         "boom cage": cloud("carriage/small-cage", (-2.265, 0, 1.397), 10, True), "life support": cloud("concept/metis-life-support", (2.367, 0, .8), -10), "fittings": cloud("concept/metis-fittings"), "gun": cloud("weapons/coil-lance", (5.26, -.42, -.15)),
         "front thruster": cloud("rcs/reaction-pod", TOOTH), "radiator": cloud("cooling/droplet-emitter", (5.3, 0, -.05))}
    tree = {k: cKDTree(p) for k, p in c.items()}
    print("gaps, m (to about 0.03):")
    for x, y in (("shield", "engine"), ("shield", "upper tank"), ("shield", "boom cage"), ("shield", "life support"), ("shield", "hull"), ("engine", "hull"), ("nozzle", "hull"), ("nozzle", "upper tank"), ("upper tank", "boom cage"), ("upper tank", "hull"), ("boom cage", "boom arm"), ("life support", "hull"), ("boom cage", "fittings"), ("radiator", "front thruster"), ("gun", "front thruster"), ("gun", "radiator"), ("gun", "hull")):
        print(f"  {x} to {y}: {tree[y].query(c[x])[0].min():.3f}")
    print("nearest to the pod's middle (the rings sweep 2.05 or so):", ", ".join(f"{k} {np.linalg.norm(p, axis=1).min():.2f}" for k, p in c.items() if np.linalg.norm(p, axis=1).min() < 2.6))
    print("rings, farthest point from the middle:", ", ".join(f"{n} {np.linalg.norm(mesh('cockpit/gimbal/' + n)[0], axis=1).max():.2f}" for n in os.listdir(A + "/cockpit/gimbal") if n not in ("sight-ring", "yoke-post")))
    p = c["hull"]; print("hull: x %.2f to %.2f, y %.2f to %.2f, z %.2f to %.2f" % (*p[:, 0][[p[:, 0].argmin(), p[:, 0].argmax()]], p[:, 1].min(), p[:, 1].max(), p[:, 2].min(), p[:, 2].max()))
elif what == "armour":      # how squarely a shot from dead ahead meets the hull, a tank, the engine or its shield: each 2 cm of the left arm's front, by the first surface it finds
    best = {}
    for n, pos in (("concept/metis-arm", (0, 0, 0)), ("concept/metis-tank", (2.6, .9, TZ)), ("concept/metis-tank", (2.6, -.9, TZ)), ("fusion/spindle-core", (E, 0, EZ)), ("concept/metis-shield", (E, 0, 0))):
        v, t = mesh(n); v = v + pos; p, q, r = (v[t[:, i]] for i in range(3)); c_ = np.cross(q - p, r - p); area = np.linalg.norm(c_, axis=1) / 2; nz = c_[:, 2] / np.maximum(1e-12, 2 * area); front = np.maximum(0, area * nz)
        k = np.random.default_rng(1).choice(len(t), int(front.sum() / .008 ** 2), p=front / front.sum()); u = np.random.default_rng(2).random((len(k), 2)); o = u.sum(1) > 1; u[o] = 1 - u[o]
        for (x, y, z), m in zip((p[k] + u[:, :1] * (q - p)[k] + u[:, 1:] * (r - p)[k]).tolist(), nz[k].tolist()):
            g = (int(x / .02), int(y / .02 + 1000))
            if g not in best or z > best[g][0]: best[g] = (z, m)
    a = np.degrees(np.arccos(np.clip([m for _, m in best.values()], 0, 1)))
    print(f"seen from ahead, one arm shows {len(best) * .0004:.2f} m2: {np.mean(a < 30):.0%} meets a shot nearly square (within 30 deg), {np.mean(a >= 45):.0%} turns it at 45 deg or more; middle value {np.median(a):.0f} deg")
elif what == "view":
    import view
    view.A = A; cut = lambda n, *q: view.cuts(n, *q, [0.0, .02])
    view.A = out + "/parts"; own = {"hull": cut("concept/metis-arm", 0, 0, 0)}; view.A = A
    view.round_view("today", view.today); view.round_view("mockup", {**own, "engine": cut("fusion/spindle-core", E, 0, EZ), "nozzle": cut("fusion/nozzle-small", E, 0, EZ), "gun": cut("weapons/coil-lance", 5.26, -.42, -.15), "thruster": cut("rcs/reaction-pod", *TOOTH), "sight ring": view.sight})
else:
    import balance as b
    b.CAGE = .36
    b.report("today", b.today(), [(1, 1)])
    for m in (0, 400, 800):
        q = b.side("spindle", E, EZ, 2.3, 1.2, 10, 2.6, TZ, .5, -.15) + [(300, (2.52, 0, -.1), (.5, .5, 1.8), 0, "")] + ([(m / 2, (3.3, 0, -.62), (.4, 1.9, 2.85), 1, "")] if m else [])
        full, dry = b.total(q), b.total(q, 0); print(f"shield {m} kg: {full[0] / 1e3:.1f} t full {dry[0] / 1e3:.1f} dry; balance {full[1][2]:+.2f} / {dry[1][2]:+.2f}, sideways {full[1][0]:+.3f} / {dry[1][0]:+.3f}; pitch {full[2] / 1e3:.0f} yaw {full[3] / 1e3:.0f} roll {full[4] / 1e3:.0f}")
