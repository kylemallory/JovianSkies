#!/usr/bin/env python3
"""The refined Metis (stage 4): today's ship file with the new arms and all they carry, every piece on a socket. All its parts are in assets/.
usage: ship.py <folder>      writes <folder>/ships/metis-2 (for the hangar) and <folder>/fly/ships/metis (stands in for the game's Metis: --local-assets <folder>/fly)"""
import copy, json, os, sys
root = os.path.abspath(os.path.dirname(os.path.abspath(__file__)) + "/../../../../..")
BAY = 1.67, -3.46      # the back of each avionics bay on the sight ring: how far above and below the middle, and how far aft

def ship(src):
    s = copy.deepcopy(src); keep = {n["id"]: n for n in s["nodes"]}; out = []
    gone = ("arm_", "nacelle_", "nozzle_", "rcs_fore", "tank_", "coilgun_", "radiator_", "rcs_aft", "yoke_post", "fuel_probe")
    for n in s["nodes"]:
        if not n["id"].startswith(gone): out.append(n)
    new = []
    for k in "LR":
        a = f"arm_{k}"; new.append({"id": a, "parent": "body", "part": "metis/hull-arm" + ("-boom" if k == "R" else ""), **({"mirror": "x"} if k == "R" else {})})
        add = lambda i, part, sock: new.append({"id": f"{i}_{k}", "parent": a, "part": part, "socket": sock})
        add("shield", "metis/engine-glass", "shield"); add("nacelle", "fusion/spindle-core", "core"); add("nozzle", "fusion/nozzle-small", "nozzle")
        add("tank_dorsal", "fuel/water-tank-short", "tank_dorsal"); add("tank_ventral", "fuel/water-tank-short", "tank_ventral")
        add("coilgun", "weapons/coil-lance", "coilgun"); add("rcs_fore", "rcs/reaction-pod-four", "rcs"); add("radiator", "cooling/droplet-emitter", "radiator")
        if k == "L": add("life_support", "metis/life-support", "life_support")
        for i in ("struts", "collector"): n = copy.deepcopy(keep[f"radiator_{i}_{k}"]); new.append(n)
    for i, k in (("top", 1), ("bottom", -1)):
        new.append({"id": "rcs_mount_" + i, "parent": "body", "part": "metis/thruster-mount", "pos": [0, k * BAY[0], BAY[1]]})
        new.append({"id": "rcs_aft_" + i, "parent": "rcs_mount_" + i, "part": "rcs/reaction-pod", "socket": "rcs"})
    J = lambda i, p, part, sock="", pos=None: new.append({"id": i, "parent": p, "part": part, **({"socket": sock} if sock else {}), **({"pos": pos} if pos else {})})
    new.append({"id": "boom_cage", "parent": "body", "part": "carriage/small-cage", "pos": [-2.265, 0, 1.397], "rot": [0, 10, 0]})
    J("boom_sled", "boom_cage", "carriage/small-sled", "sled"); J("boom_mount", "boom_sled", "boom/fighter-mount", "mount"); J("boom_base_fork", "boom_mount", "boom/fighter-fork", "pivot"); J("boom_tube_1", "boom_base_fork", "boom/fighter-tube-1")
    for i in range(2, 6): J(f"boom_tube_{i}", f"boom_tube_{i - 1}", f"boom/fighter-tube-{i}")
    J("boom_tip_fork", "boom_tube_5", "boom/tip-fork", "tip"); J("boom_tip_tongue", "boom_tip_fork", "boom/tip-tongue"); J("boom_coupling", "boom_tip_tongue", "boom/fighter-coupling", "coupling")
    at = next(i for i, n in enumerate(out) if n["id"] == "body") + 1; s["nodes"] = out[:at] + new + out[at:]; return s

out = os.path.abspath(sys.argv[1]); src = json.load(open(root + "/assets/ships/metis.ship.json"))
for folder, i, name in (("", "metis-2", "SJ-2 Metis, new"), ("/fly", "metis", "SJ-2 Metis")):
    s = ship(src); s["id"] = i; s["name"] = name; s["skins"] = []; s.pop("shots", None)
    os.makedirs(out + folder + "/ships", exist_ok=True); json.dump(s, open(f"{out}{folder}/ships/{i}.ship.json", "w"), indent=1)
