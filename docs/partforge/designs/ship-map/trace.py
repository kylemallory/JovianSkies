#!/usr/bin/env python3
"""The ship map's shapes, traced from the finished parts: writes metis.map.json. Body frame, metres, seen from above: each loop is [x, z] points, +x port, +z forward.
Everything is where it is on the ship, except what would hide something else: `moved` says what and why."""
import json, os, sys
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.abspath(here + "/../../../.."); sys.dont_write_bytecode = True
sys.path.insert(0, root + "/.claude/skills/part-design/scripts")
from outline import trace, _simplify

def shape(part, x=0, z=0, side=1, cell=.02, tol=.02, least=.03, sx=1, sz=1):
    out = []
    for l in trace(part, "top", cell):
        h = len(l) // 2; l = list(l); l = _simplify(l[:h + 1], tol)[:-1] + _simplify(l[h:] + l[:1], tol)[:-1]
        a = abs(sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(l, l[1:] + l[:1]))) / 2
        if a >= least and len(l) > 2: out.append((a, [[round(side * (x + sx * p[0]), 3), round(z + sz * p[1], 3)] for p in l]))
    return [l for _, l in sorted(out, key=lambda q: -q[0])]
def box(x, z, w, l, side=1): return [[[side * (x + a * w / 2), z + b * l / 2] for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]]
def capsule(x, z, w, l, side=1):
    c, h = .3 * w, .5 * w; q = l / 2
    return [[[round(side * (x + a), 3), round(z + b, 3)] for a, b in ((-c, -q), (c, -q), (h, c - q), (h, q - c), (c, q), (-c, q), (-h, q - c), (-h, c - q))]]
parts = []
def add(id, nodes, label, loops, moved=None): parts.append({"id": id, "nodes": nodes, "label": label, "loops": loops, **({"moved": moved} if moved else {})})
for k, s in (("L", 1), ("R", -1)):
    add("radiator_" + k, ["radiator_" + k, "radiator_struts_" + k, "radiator_collector_" + k], "RAD", box(6.2, -.05, 1.0, 3.5, s), "drawn 1 m wide; it reaches 4.7 m")
    add("nozzle_" + k, ["nozzle_" + k], "NOZZLE", shape("fusion/nozzle-small", 4, -2.25, s, least=.015))
    add("arm_" + k, ["arm_" + k], "HULL", shape("metis/hull-arm", 0, 0, s, least=.5)[:1])
    add("shield_" + k, ["shield_" + k], "SHIELD", shape("metis/engine-glass", 4, 0, s)[:1])
    add("core_" + k, ["nacelle_" + k], "CORE", shape("fusion/spindle-core", 4, -2.25, s, least=.015))
    add("tank_dorsal_" + k, ["tank_dorsal_" + k], "UP", capsule(2.84, -.7, .46, 2.5, s), "half width, beside the lower tank it hides")
    add("tank_ventral_" + k, ["tank_ventral_" + k], "LO", capsule(2.34, -.7, .46, 2.5, s), "half width, beside the upper tank")
    add("coilgun_" + k, ["coilgun_" + k], "COIL", shape("weapons/coil-lance", 5.3, -.15, s, least=.05)[:1])
    add("rcs_fore_" + k, ["rcs_fore_" + k], "RCS", box(4.72, 2.34, .42, .42, s), "drawn larger")
add("life_support", ["life_support_L"], "LIFE", box(2.56, 1.0, .92, .62), "ahead of the tanks; it lies under them")
add("boom", ["boom_cage", "boom_sled", "boom_mount", "boom_base_fork", "boom_tube_1", "boom_tube_2", "boom_tube_3", "boom_tube_4", "boom_tube_5", "boom_tip_fork", "boom_tip_tongue", "boom_coupling"], "BOOM",
    box(2.56, 1.0, .92, .62, -1), "ahead of the tanks; stowed, it lies under them")
add("sight_ring", ["sight_ring"], "RING", shape("cockpit/gimbal/sight-ring", 0, -3.15)[:1])
add("rcs_aft_top", ["rcs_mount_top", "rcs_aft_top"], "UP", box(.34, -3.95, .42, .42), "beside the lower one it hides")
add("rcs_aft_bottom", ["rcs_mount_bottom", "rcs_aft_bottom"], "LO", box(-.34, -3.95, .42, .42), "beside the upper one")
add("gimbal", ["gimbal_outer", "gimbal_yaw"], "GIMBAL", [[[-1.95, -.07], [1.95, -.07], [1.95, .07], [-1.95, .07]]])
add("pod", ["pod"], "POD", shape("cockpit/gimbal/pod", least=.5)[:1])
for k, s in (("L", 1), ("R", -1)): add("repeater_" + k, ["repeater_" + k], "PLASMA", shape("weapons/plasma-claw", .5, .3, s, least=.03)[:1])
KIND = {"radiator": "radiator", "nozzle": "drive", "arm": "structure", "shield": "shield", "core": "core", "tank": "tank", "coilgun": "gun", "repeater": "gun", "rcs": "rcs", "life": "life_support", "boom": "boom", "sight": "structure", "gimbal": "gimbal", "pod": "cockpit"}
for p in parts: p["kind"] = KIND[p["id"].split("_")[0]]
json.dump({"ship": "metis", "parts": parts}, open(here + "/metis.map.json", "w"))
if __name__ == "__main__":
    for p in parts:
        v = [q for l in p["loops"] for q in l]; print(f'{p["id"]:16}{len(p["loops"]):3} loops {len(v):4} points  x {min(q[0] for q in v):6.2f} {max(q[0] for q in v):6.2f}  z {min(q[1] for q in v):6.2f} {max(q[1] for q in v):6.2f}')
