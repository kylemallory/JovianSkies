#!/usr/bin/env python3
"""Write the carriage's bench ships: the small boom on it, stowed, half way, and out and bent. Run from anywhere."""
import json, os
here = os.path.dirname(os.path.abspath(__file__)); os.makedirs(here + "/ships", exist_ok=True)
def j(kind, axis, ch, lo, hi, scale=1): return {"type": kind, "axis": axis, "channel": ch, "scale": scale, "min": lo, "max": hi}
X, Z = [1, 0, 0], [0, 0, 1]
nodes = [("cage", "root", "carriage/small-cage", "", None), ("sled", "cage", "carriage/small-sled", "sled", j("prismatic", Z, "boom.carriage", 0, 1.86, 1.86)),
         ("boom_mount", "sled", "boom/fighter-mount", "mount", None),
         ("boom_base_fork", "boom_mount", "boom/fighter-fork", "pivot", j("revolute", Z, "boom.base_swivel", -90, 90)),
         ("boom_tube_1", "boom_base_fork", "boom/fighter-tube-1", "", j("revolute", X, "boom.base_bend", -90, 90))]
nodes += [(f"boom_tube_{i}", f"boom_tube_{i - 1}", f"boom/fighter-tube-{i}", "", j("prismatic", Z, "boom.extension", 0, 0.85, 0.85)) for i in range(2, 6)]
nodes += [("boom_tip_fork", "boom_tube_5", "boom/tip-fork", "tip", j("revolute", Z, "boom.tip_swivel", -180, 180)),
          ("boom_tip_tongue", "boom_tip_fork", "boom/tip-tongue", "", j("revolute", X, "boom.tip_bend", -90, 90)),
          ("boom_coupling", "boom_tip_tongue", "boom/fighter-coupling", "coupling", j("revolute", Z, "boom.tip_roll", -60, 60))]
ranges = {"boom.carriage": (0, 1), "boom.base_swivel": (-90, 90), "boom.base_bend": (-90, 90), "boom.extension": (0, 1), "boom.tip_swivel": (-180, 180), "boom.tip_bend": (-90, 90), "boom.tip_roll": (-60, 60)}
def ship(name, title, pose):
    out = [{"id": "root"}]
    for i, parent, part, socket, joint in nodes:
        out.append({"id": i, "parent": parent, "part": part, **({"socket": socket} if socket else {}), **({"joint": joint} if joint else {})})
    ch = [{"name": k, "min": a, "max": b, "default": pose.get(k, 0)} for k, (a, b) in ranges.items()]
    json.dump({"format": "sj-ship/1", "id": name, "name": "Bench: " + title, "class": "", "description": "", "flight": {"control": "station"}, "specs": {},
               "nodes": out, "channels": ch, "skins": []}, open(f"{here}/ships/{name}.ship.json", "w"), indent=1)
ship("carriage-stowed", "carriage, stowed", {})
ship("carriage-half", "carriage, half way", {"boom.carriage": 0.5})
ship("carriage-out", "carriage, out, the boom at work", {"boom.carriage": 1, "boom.base_bend": 45, "boom.base_swivel": 60, "boom.extension": 0.15, "boom.tip_bend": 35})
ship("carriage-side", "carriage, out, the boom at its limit", {"boom.carriage": 1, "boom.base_bend": 90})
