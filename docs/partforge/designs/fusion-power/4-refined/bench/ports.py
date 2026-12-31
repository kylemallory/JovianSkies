#!/usr/bin/env python3
"""Check that coolant, power and data meet their own kind at every joint the fusion kit allows. Reads assets/parts/fusion.
usage: ports.py [assets folder]"""
import json, math, pathlib, sys
SERVICES = ("FusionCoolant", "FusionPower", "FusionData")
root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "assets") / "parts/fusion"

def turn(p, rot, back=False):   # about X, then Y, then Z; back undoes it
    for a in ((2, 1, 0) if back else (0, 1, 2)):
        t = math.radians(-rot[a] if back else rot[a]); u, v = (a + 1) % 3, (a + 2) % 3; q = list(p)
        q[u] = p[u] * math.cos(t) - p[v] * math.sin(t); q[v] = p[u] * math.sin(t) + p[v] * math.cos(t); p = q
    return p

def dots(mesh, pos, rot):   # service colours lying flat on a port's face: {service: centres}, in the port's own axes
    verts, mat, found = [], "", {}
    for line in open(mesh):
        w = line.split()
        if not w: continue
        if w[0] == "v": verts.append([float(x) for x in w[1:4]])
        elif w[0] == "usemtl": mat = w[1]
        elif w[0] == "f" and mat in SERVICES:
            c = [turn([a - b for a, b in zip(verts[int(i.split("/")[0]) - 1], pos)], rot, True) for i in w[1:]]
            if all(abs(p[2]) < 0.01 and 0.43 < math.hypot(p[0], p[1]) < 0.55 for p in c):
                m = [sum(p[k] for p in c) / len(c) for k in (0, 1)]
                found.setdefault(mat, set()).add(round(math.degrees(math.atan2(m[1], m[0])) % 360 / 45) * 45)
    return found

takes, joins = {}, {}
for d in sorted(root.iterdir()):
    part = json.load(open(d / "part.json"))
    if part.get("attach") == "fusion.plasma": joins[d.name] = dots(d / "mesh.obj", [0, 0, 0], [0, 0, 0])
    for s in part.get("sockets", []):
        if s["type"] == "fusion.plasma": takes[d.name + "." + s["id"]] = dots(d / "mesh.obj", s["pos"], s.get("rot", [0, 0, 0]))
bad = 0
for t, a in takes.items():
    for j, b in joins.items():
        ok = len(a) == 3 and a == b; bad += not ok
        print("ok " if ok else "BAD", t, "<-", j, "" if ok else f"{a} against {b}")
print(f"{len(takes) * len(joins)} joints, {bad} bad"); sys.exit(bad > 0)
