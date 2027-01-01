#!/usr/bin/env python3
"""The refined Metis (stage 4): today's ship file with the new arms and all they carry, every piece on a socket. All its parts are in assets/.
usage: ship.py <folder>      writes <folder>/ships/metis-2 (for the hangar) and <folder>/fly/ships/metis (stands in for the game's Metis: --local-assets <folder>/fly)"""
import copy, json, os, sys
root = os.path.abspath(os.path.dirname(os.path.abspath(__file__)) + "/../../../../..")
BAY = 1.67, -3.46      # the back of each avionics bay on the sight ring: how far above and below the middle, and how far aft
BOOM = {"carriage": (0, 1, "its carriage, 0 in the hull to 1 out"), "base_swivel": (-180, 180, "base hinge swivel, deg"), "base_bend": (-60, 60, "base hinge bend, deg (0: straight out of the port)"),
        "extension": (0, 1, "telescope, 0 retracted to 1 extended"), "tip_swivel": (-180, 180, "tip hinge swivel, deg"), "tip_bend": (-90, 90, "tip hinge bend, deg"), "tip_roll": (-60, 60, "the coupling's roll on its neck, deg")}

def skins(s):      # today's two, with the wear carried on to what the new ship adds. The engines are worn in both, never painted
    T = "skins/wear.png"; m = lambda name, color, metal, rough: {"name": name, "color": color, "metal": metal, "rough": rough, "texture": T}
    bare = {"Pipe": m("PipeWorn", "#6d7279", .6, .6), "Foil": m("FoilWorn", "#9b9c9a", .6, .5), "FusionShell": m("FusionShellWorn", "#5d636b", .35, .7),
            "FusionPanel": m("FusionPanelWorn", "#8f9296", .3, .7), "RcsShell": m("RcsShellWorn", "#73777b", .4, .5), "GunArmor": m("GunArmorWorn", "#434850", .35, .7)}
    for k in s["skins"]:
        have = {x["name"] for x in k["materials"]}
        for old, new in bare.items():
            k["swap"][old] = new["name"]
            if new["name"] not in have: k["materials"].append(new)

def components(s):      # the ship map (docs/partforge/designs/ship-map): what each part is, its nodes, and its outline from above. In drawing order, lowest first
    at = {n["id"]: n for n in s["nodes"]}; out = []
    for p in json.load(open(root + "/docs/partforge/designs/ship-map/metis.map.json"))["parts"]: out.append({"id": p["id"], "kind": p["kind"], "nodes": list(p["nodes"]), "damageable": True, "outline": p["loops"]})
    taken = {n for c in out for n in c["nodes"]}; pod = next(c for c in out if c["id"] == "pod")
    for n in s["nodes"]:      # whatever rides in the pod is part of the cockpit
        up = n
        while up and up["id"] not in taken: up = at.get(up.get("parent"))
        if n["id"] not in taken and "part" in n and up and up["id"] in pod["nodes"]: pod["nodes"].append(n["id"])
    left = [n["id"] for n in s["nodes"] if "part" in n and not any(n["id"] in c["nodes"] for c in out)]
    assert not left, f"on no component: {left}"
    s["components"] = out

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
    X, Z = [1, 0, 0], [0, 0, 1]
    def J(i, p, part, sock="", joint=None):
        n = {"id": i, "parent": p, "part": part}
        if sock: n["socket"] = sock
        if joint: kind, axis, ch, scale, lo, hi = joint; n["joint"] = {"type": kind, "axis": axis, "channel": "boom." + ch, "scale": scale, "min": lo, "max": hi}
        new.append(n)
    new.append({"id": "boom_cage", "parent": "body", "part": "carriage/small-cage", "pos": [-2.265, 0, 1.397], "rot": [0, 10, 0], "note": "The resupply boom, on its carriage inside the right arm"})
    J("boom_sled", "boom_cage", "carriage/small-sled", "sled", ("prismatic", Z, "carriage", 1.86, 0, 1.86)); J("boom_mount", "boom_sled", "boom/fighter-mount", "mount")
    J("boom_base_fork", "boom_mount", "boom/fighter-fork", "pivot", ("revolute", Z, "base_swivel", 1, *BOOM["base_swivel"][:2]))
    J("boom_tube_1", "boom_base_fork", "boom/fighter-tube-1", "", ("revolute", X, "base_bend", 1, *BOOM["base_bend"][:2]))
    for i in range(2, 6): J(f"boom_tube_{i}", f"boom_tube_{i - 1}", f"boom/fighter-tube-{i}", "", ("prismatic", Z, "extension", 0.85, 0, 0.85))
    J("boom_tip_fork", "boom_tube_5", "boom/tip-fork", "tip", ("revolute", Z, "tip_swivel", 1, -180, 180)); J("boom_tip_tongue", "boom_tip_fork", "boom/tip-tongue", "", ("revolute", X, "tip_bend", 1, -90, 90))
    J("boom_coupling", "boom_tip_tongue", "boom/fighter-coupling", "coupling", ("revolute", Z, "tip_roll", 1, -60, 60))
    s["channels"] = [c for c in s["channels"] if not c["name"].startswith("boom.")] + [{"name": "boom." + k, "min": a, "max": b, "default": 0, "note": "Resupply boom: " + note} for k, (a, b, note) in BOOM.items()]
    s["flight"]["resupply_boom"] = {"stowed": {}, "out": {"boom.base_swivel": -67.14, "boom.base_bend": -44.71, "boom.extension": 0.445, "boom.tip_swivel": 175.22, "boom.tip_bend": -54.04, "boom.tip_roll": 19.4}}      # stowed: straight, inside the arm. Out: the coupling at (0, 0.8, 3.5), ahead of the cockpit and facing forward (solved by the flight session)
    at = next(i for i, n in enumerate(out) if n["id"] == "body") + 1; s["nodes"] = out[:at] + new + out[at:]; return s

out = os.path.abspath(sys.argv[1]); src = json.load(open(root + "/assets/ships/metis.ship.json"))
for folder, i, name in (("", "metis-2", "SJ-2 Metis, new"), ("/fly", "metis", "SJ-2 Metis")):
    s = ship(src); s["id"] = i; s["name"] = name; s.pop("shots", None); skins(s); components(s)
    os.makedirs(out + folder + "/ships", exist_ok=True); json.dump(s, open(f"{out}{folder}/ships/{i}.ship.json", "w"), indent=1)
